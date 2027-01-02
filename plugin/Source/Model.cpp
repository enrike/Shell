// WireSampler — model. SPDX-License-Identifier: GPL-3.0-or-later
#include "Model.h"
#include "BinaryData.h"
#include "WholeFiles.h"

#include <cmath>

namespace shell
{

using namespace juce;

static constexpr auto relaxed = std::memory_order_relaxed;
static const char* SESSION_APP_ID = "WireSampler";
static const char* OLD_NAME = "Shell";   // until 2027-01-02: its sessions open, and its recordings are this app's
static constexpr int SESSION_VERSION = 1;
static const String DOT = String::fromUTF8 (" \xc2\xb7 ");

static StringArray& livingStandalones() { static StringArray ids; return ids; }   // in this process, where the lock does not stop them

/** The WAV files of a state that are still being written, in every instance: another one can be given that state at once (a track duplicated in a DAW), and waits for them. */
class FilesOnTheWay
{
public:
    static bool has (const File& f) { const ScopedLock sl (lock()); return files().contains (f.getFullPathName()); }
    static void waitFor (const File& f)   // on a loader's thread
    {
        for (int k = 0; k < 2000 && has (f); ++k)
        {
            if (auto* job = ThreadPoolJob::getCurrentThreadPoolJob(); job != nullptr && job->shouldExit()) return;
            Thread::sleep (5);
        }
    }
    /** From when the state is made until the file is there, or its job is gone. */
    struct Mark
    {
        explicit Mark (const File& f) : path (f.getFullPathName()) { const ScopedLock sl (lock()); files().add (path); }
        ~Mark() { const ScopedLock sl (lock()); files().remove (files().indexOf (path)); }
        const String path;
        JUCE_DECLARE_NON_COPYABLE (Mark)
    };
private:
    static CriticalSection& lock() { static CriticalSection l; return l; }
    static StringArray& files() { static StringArray f; return f; }   // twice if it is written twice
};

// ================================================================ parameters
AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& d : PARAMS)
    {
        const ParameterID pid { d.id, 1 };
        switch (d.kind)
        {
            case ParamDef::Float:
            {
                const bool isDb = String (d.unit) == "dB";
                layout.add (std::make_unique<AudioParameterFloat> (pid, d.name, NormalisableRange<float> (d.min, d.max, d.step), d.def,
                    AudioParameterFloatAttributes().withLabel (d.unit)
                        .withStringFromValueFunction ([isDb] (float v, int) { return isDb && v <= MIN_DB ? String ("-inf") : String (v, 1); })));
                break;
            }
            case ParamDef::Int:
                layout.add (std::make_unique<AudioParameterInt> (pid, d.name, (int) d.min, (int) d.max, (int) d.def,
                                                                 AudioParameterIntAttributes().withLabel (d.unit)));
                break;
            case ParamDef::Bool:
                layout.add (std::make_unique<AudioParameterBool> (pid, d.name, d.def > 0.5f));
                break;
            case ParamDef::Choice:
                layout.add (std::make_unique<AudioParameterChoice> (pid, d.name, choiceNames (d.id), (int) d.def));
                break;
        }
    }
    return layout;
}

StringArray choiceNames (const char* paramId)
{
    StringArray names;
    if (String (paramId) == "pitchGrid") for (auto* n : kPitchGridNames) names.add (n);
    if (String (paramId) == "scale")     for (const auto& sc : kScales) names.add (sc.name);
    return names;
}

// ================================================================ formats
String formatDb (float db)
{
    if (db <= MIN_DB) return String::fromUTF8 ("-\xe2\x88\x9e dB");
    return (db > 0.05f ? "+" : "") + String (db, 1) + " dB";
}

String formatPitch (double st)
{
    const int cents = (int) std::lround (st * 100.0);
    return (st > 0.005 ? "+" : "") + String (st, 2) + " st (" + (cents > 0 ? "+" : "") + String (cents) + " ct)";
}

String formatSeconds (double s) { return String (s, 2) + " s"; }

static String colourToHex (Colour c) { return "#" + c.toDisplayString (false).toLowerCase(); }
static Colour hexToColour (const String& s, Colour fallback)
{
    auto t = s.trim().toLowerCase();
    if (t.startsWithChar ('#')) t = t.substring (1);
    if (t.length() != 6 || ! t.containsOnly ("0123456789abcdef")) return fallback;
    return Colour::fromString ("ff" + t);
}

/** "#aarrggbb" (or "#rrggbb", opaque) -> colour. */
static Colour argbHexToColour (const String& s, Colour fallback)
{
    auto t = s.trim().toLowerCase();
    if (t.startsWithChar ('#')) t = t.substring (1);
    if (! t.containsOnly ("0123456789abcdef")) return fallback;
    if (t.length() == 6) return Colour::fromString ("ff" + t);
    if (t.length() == 8) return Colour::fromString (t);
    return fallback;
}

static double num (const var& v, double lo, double hi, double fallback)
{
    if (! (v.isDouble() || v.isInt() || v.isInt64() || v.isBool())) return fallback;
    const double n = (double) v;
    return std::isfinite (n) ? jlimit (lo, hi, n) : fallback;
}

/** A number from the plugin state: a ValueTree read back from XML holds its properties as text. */
static double stateNum (const var& v, double lo, double hi, double fallback)
{
    if (v.isString())
    {
        const auto t = v.toString().trim();
        if (t.isEmpty() || ! t.containsOnly ("0123456789.-+eE")) return fallback;
        const double n = t.getDoubleValue();
        return std::isfinite (n) ? jlimit (lo, hi, n) : fallback;
    }
    return num (v, lo, hi, fallback);
}

// ---------------------------------------------------------------- background image (guide §3)
bool Model::isFieldDark() const
{
    // WireSampler's threshold for the colour (r + g + b < 300), with the image's brightness mixed in by Amount
    const float mix = bgImage.valid() ? bgImage.amount * bgImage.cover : 0.0f;
    const float colour = (background.getFloatRed() + background.getFloatGreen() + background.getFloatBlue()) / 3.0f;
    return colour * (1.0f - mix) + bgImage.brightness * mix < 300.0f / 765.0f;
}

/** Decoding and scaling are slow: on the loader's thread. Only the last request counts. */
void Model::readImage (std::function<ixi::BackImage::Picture()> read, std::function<void (ixi::BackImage::Picture)> done)
{
    WeakReference<Model> weak (this);
    const int request = ++imageRequest;
    ++imageJobs;
    loader.addJob ([weak, request, read, done]
    {
        auto picture = read();
        MessageManager::callAsync ([weak, request, done, picture]
        {
            auto* m = weak.get();
            if (m == nullptr) return;
            --m->imageJobs;
            if (request == m->imageRequest) done (picture);
        });
    });
}

/** Changes when the file does, so that a corrected score is read again. */
static String linkId (const File& f) { return f.getFullPathName() + "|" + String (f.getLastModificationTime().toMilliseconds()); }
/** The same for the copy inside an older session. */
static String copyId (const String& data) { return "i" + String::toHexString (data.hashCode64()); }

void Model::setImage (const ixi::BackImage::Picture& p)
{
    bgImage.image = p.image;
    bgImage.brightness = p.brightness;
    bgImage.cover = p.cover;
    notifySettings();
}

void Model::loadBackgroundImage (const File& file)
{
    readImage ([file] { return ixi::BackImage::load (file); },
               [this, file] (ixi::BackImage::Picture p)
               {
                   if (! p.ok())
                   {
                       notifyToast ("Could not read \"" + file.getFileName() + "\" as an image (PNG or JPG)"
                                    + String (bgImage.valid() ? ": the background image stays." : "."), true);
                       return;
                   }
                   bgImage.name = file.getFileName();
                   bgImage.path = file.getFullPathName();
                   bgImage.data = {};
                   bgImage.id = linkId (file);
                   setImage (p);
                   notifyToast ("Background image: \"" + file.getFileName() + "\" (only seen: it does not change the sound). Amount and Fit are in SETTINGS.");
               });
}

void Model::clearBackgroundImage()
{
    ++imageRequest;   // one still being read does not come back
    const float amount = bgImage.amount;
    const bool crop = bgImage.crop;
    bgImage = {};
    bgImage.amount = amount;   // Amount and Fit stay for the next image
    bgImage.crop = crop;
    notifySettings();
}

void Model::setBackgroundImageAmount (float a)
{
    bgImage.amount = jlimit (0.0f, 1.0f, a);
    notifySettings();
}

void Model::setBackgroundImageCrop (bool c)
{
    bgImage.crop = c;
    notifySettings();
}

var Model::imageToJson() const
{
    auto* o = new DynamicObject();
    var v (o);
    if (bgImage.data.isEmpty()) o->setProperty ("path", bgImage.path);
    o->setProperty ("name", bgImage.name);
    o->setProperty ("amount", std::round (bgImage.amount * 10000.0) / 10000.0);
    o->setProperty ("fit", bgImage.crop ? "crop" : "stretch");
    if (bgImage.data.isNotEmpty()) o->setProperty ("data", bgImage.data);   // an older session's copy, as it was
    return v;
}

void Model::imageFromJson (const var& v, const File& sessionFile)
{
    ++imageRequest;
    missingImage = {};
    String name;
    const File file = ixi::SessionStore::resolveFile (v, sessionFile, name);
    const String path = v["path"].toString(), data = path.isEmpty() ? v["data"].toString() : String();
    if (! v.isObject() || (name.isEmpty() && data.isEmpty()))
    {
        const float amount = bgImage.amount;
        const bool crop = bgImage.crop;
        bgImage = {};
        bgImage.amount = amount;
        bgImage.crop = crop;
        return;
    }
    const bool found = data.isNotEmpty() || file != File();
    const String id = data.isNotEmpty() ? copyId (data) : found ? linkId (file) : "missing|" + path + "|" + name;
    if (bgImage.id != id) bgImage.image = {};
    bgImage.id = id;
    bgImage.name = name;
    bgImage.path = data.isEmpty() && found ? file.getFullPathName() : path;
    bgImage.data = data;
    bgImage.amount = (float) num (v["amount"], 0, 1, kDefaultImageAmount);
    bgImage.crop = v["fit"].toString() == "crop";
    if (! found) { missingImage = name; return; }   // the plain colour; the link stays
    if (bgImage.image.isValid()) return;
    readImage ([data, file] { return data.isNotEmpty() ? ixi::BackImage::unpack (data) : ixi::BackImage::load (file); },
               [this, name] (ixi::BackImage::Picture p)
               {
                   if (p.ok()) setImage (p);
                   else notifyToast ("Could not read the background image \"" + name + "\".", true);
               });
}

static var pathToVar (const PathData& p)
{
    if (! p.valid()) return {};
    auto o = std::make_unique<DynamicObject>();
    Array<var> t, x, y;
    for (size_t i = 0; i < p.t.size(); ++i)
    {
        t.add (std::round (p.t[i] * 1000.0) / 1000.0);
        x.add (std::round (p.x[i] * 10000.0) / 10000.0);
        y.add (std::round (p.y[i] * 10000.0) / 10000.0);
    }
    o->setProperty ("t", t);
    o->setProperty ("x", x);
    o->setProperty ("y", y);
    o->setProperty ("duration", std::round (p.duration * 1000.0) / 1000.0);
    return var (o.release());
}

static PathData varToPath (const var& v, double lo, double hi)
{
    PathData p;
    const auto* t = v["t"].getArray();
    const auto* x = v["x"].getArray();
    const auto* y = v["y"].getArray();
    if (t == nullptr || x == nullptr || y == nullptr || t->size() != x->size() || t->size() != y->size() || t->isEmpty()) return {};
    float last = -1;
    for (int i = 0; i < t->size(); ++i)
    {
        const float ti = (float) num ((*t)[i], 0, 3600, -1);
        if (ti < last) return {};   // times must not go back
        last = ti;
        p.t.push_back (ti);
        p.x.push_back ((float) num ((*x)[i], lo, hi, 0));
        p.y.push_back ((float) num ((*y)[i], lo, hi, 0));
    }
    p.duration = num (v["duration"], 0, 3600, 0);
    if (p.duration <= p.t.back()) p.duration = p.t.back() + 1.0 / 30.0;
    return p;
}

// ================================================================ Model
Model::Model (ShellEngine& e, AudioProcessorValueTreeState& a) : pool (e), engine (e), apvts (a)
{
    formats.registerBasicFormats();
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        shapes[(size_t) i].index = i;
        beats[(size_t) i] = DEFAULT_BEATS;
        slotOn[(size_t) i] = true;
    }
    resetShapes (true);
    pushSequence();
    store.snapshot = [this] { return toSessionJson(); };
    store.snapshotWithFiles = [this] { return sessionWithFiles(); };
    store.apply = [this] (const var& data, const File& f) { return applySessionJson (data, f); };
    store.looksValid = [] (const var& v) { return v["shapes"].isArray(); };
    store.olderNames = { OLD_NAME };
    // the four presets (guide §5 "Presets"): sessions without buffers, so every shape keeps its sound
    store.addPreset ("1 Calm.json", BinaryData::_1_Calm_json, BinaryData::_1_Calm_jsonSize);
    store.addPreset ("2 Rhythm.json", BinaryData::_2_Rhythm_json, BinaryData::_2_Rhythm_jsonSize);
    store.addPreset ("3 Melody.json", BinaryData::_3_Melody_json, BinaryData::_3_Melody_jsonSize);
    store.addPreset ("4 Extreme.json", BinaryData::_4_Extreme_json, BinaryData::_4_Extreme_jsonSize);
    loadBuiltInSounds();
    startTimerHz (15);
}

Model::~Model()
{
    stopTimer();
    sceneTimer.stopTimer();
    for (int k = 0; k < 2000 && writer.getNumJobs() > 0; ++k) Thread::sleep (5);   // a state that has been handed over names these files
    writer.removeAllJobs (true, 10000);
    loader.removeAllJobs (true, 10000);
    livingStandalones().removeString (instanceId);
}

void Model::resetShapes (bool random)
{
    for (auto& s : shapes)
    {
        const int i = s.index;
        // the original's start: random places (kept below the sequence bar), no points
        s.x = random ? 0.06f + 0.88f * rng.nextFloat() : 0.1f + 0.8f * (float) i / (NUM_SHAPES - 1);
        s.y = random ? 0.08f + 0.6f * rng.nextFloat() : 0.4f;
        s.volume = DEFAULT_VOLUME;
        s.fill = Colour (0x00000000);
        s.rotation = 0;
        s.moveSpeed = 1.0f;
        s.detune = 0;
        s.chance = 1.0f;
        s.start = Shape::Start::Free;
        s.quad = Shape().quad;
        s.on = {};
        s.pointVolume = Shape().pointVolume;
        s.mute = s.reverse = s.mirror = s.lock = false;
        s.regionStart = 0;
        s.regionEnd = 1;
        s.movePath = {};
        for (auto& p : s.vertexPaths) p = {};
        pool.setMovePath (i, nullptr);
        for (int k = 0; k < 4; ++k) pool.setVertexPath (i, k, nullptr);
        pushShape (i);
    }
}

// ---------------------------------------------------------------- parameters
float Model::param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

void Model::setParam (const char* id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

Params Model::engineParams() const
{
    Params p;
    p.play = flag ("play");
    p.sampling = flag ("sampling");
    p.bpm = param ("bpm");
    p.syncToHost = flag ("syncToHost");
    p.masterDb = param ("masterVolume");
    p.pitchMin = param ("pitchMin");
    p.pitchMax = std::max (param ("pitchMax"), p.pitchMin + 1.0f);
    p.pitchGrid = pitchGridFromIndex ((int) std::lround (param ("pitchGrid")));
    p.scale = clampScale ((int) std::lround (param ("scale")));
    p.pitchOn = flag ("pitchOn");
    p.limiter = flag ("limiter");
    p.smoothLoops = flag ("smoothLoops");
    p.overdub = flag ("overdub");
    p.source = recSource();
    p.recGainDb = recGainDb();
    p.numInputs = numInputs.load();
    return p;
}

double Model::pitchOf (float y) const { return ShellEngine::pitchFor (y, engineParams()); }

float Model::snapY (float y, int centsStep) const
{
    const auto p = engineParams();
    if (! p.pitchOn || p.pitchGrid == PitchGrid::Off) return y;
    const double lo = p.pitchMin, hi = p.pitchMax, st = lo + y * (hi - lo);
    double snapped = st;
    if (p.pitchGrid == PitchGrid::Cents) snapped = std::round (st * 100.0 / centsStep) * centsStep / 100.0;
    else snapped = quantisePitch (p.pitchGrid, p.scale, st, lo, hi);
    return (float) jlimit (0.0, 1.0, (snapped - lo) / (hi - lo));
}

float Model::bpmNow() const
{
    return engine.status.synced.load() != 0 ? engine.status.bpm.load() : param ("bpm");
}

// ---------------------------------------------------------------- shapes
Point<float> Model::positionOf (int i) const
{
    const auto& s = shapes[(size_t) i];
    if (! s.moving())
    {
        auto& gl = glides[(size_t) i];
        const float to = noteHeight (s.y);
        const double now = Time::getMillisecondCounterHiRes();
        auto at = [&gl, now]
        {
            const float t = (float) jlimit (0.0, 1.0, (now - gl.start) / NOTE_GLIDE_MS);
            return gl.from + (gl.to - gl.from) * t * t * (3.0f - 2.0f * t);
        };
        if (! exactlyEqual (gl.given, s.y)) gl = { s.y, to, to, 0.0 };      // it has been placed: there at once
        else if (! exactlyEqual (gl.to, to)) gl = { s.y, at(), to, now };   // the note has changed
        return { s.x, at() };
    }
    return { engine.status.x[(size_t) i].load (relaxed), engine.status.y[(size_t) i].load (relaxed) };
}

float Model::noteHeight (float y) const
{
    const auto p = engineParams();
    if (! p.pitchOn || (p.pitchGrid != PitchGrid::Scale && p.pitchGrid != PitchGrid::Harmonic)) return y;   // Cents: a drag sticks to it, the sound stays as placed
    return ShellEngine::yForPitch (ShellEngine::pitchFor (y, p), p);
}

bool Model::gliding() const
{
    const double now = Time::getMillisecondCounterHiRes();
    bool any = false;
    for (int i = 0; i < NUM_SHAPES; ++i)   // all of them: being asked is what makes them set off
    {
        if (shapes[(size_t) i].moving()) continue;
        positionOf (i);
        any = any || now - glides[(size_t) i].start < NOTE_GLIDE_MS;
    }
    return any;
}

double Model::pitchOfShape (int i) const
{
    const auto& s = shapes[(size_t) i];
    return pitchOf (s.moving() ? positionOf (i).y : s.y);
}

std::array<float, 8> Model::turned (std::array<float, 8> q, float degrees)
{
    for (size_t k = 0; k < 4; ++k) ShellEngine::turnPoint (q[2 * k], q[2 * k + 1], degrees);
    return q;
}

std::array<float, 8> Model::quadOf (int i) const
{
    const auto& s = shapes[(size_t) i];
    if (! s.vertexMoving()) return s.quad;
    std::array<float, 8> q = s.quad;
    for (int k = 0; k < 4; ++k)
        if (s.vertexPaths[(size_t) k].valid())
        {
            q[(size_t) (2 * k)] = engine.status.quad[(size_t) i][(size_t) (2 * k)].load (relaxed);
            q[(size_t) (2 * k + 1)] = engine.status.quad[(size_t) i][(size_t) (2 * k + 1)].load (relaxed);
        }
    return q;
}

void Model::pushShape (int i)
{
    const auto& s = shapes[(size_t) i];
    auto& t = engine.shapes;
    const auto n = (size_t) i;
    t.x[n].store (s.x, relaxed);
    t.y[n].store (s.y, relaxed);
    t.volume[n].store (s.volume, relaxed);
    float tone = 0, drive = 0;
    ShellEngine::fillSound (s.fill.getLightness(), s.fill.getSaturationHSL(), s.fill.getFloatAlpha(), tone, drive);
    t.tone[n].store (tone, relaxed);
    t.drive[n].store (drive, relaxed);
    t.stereo[n].store (ShellEngine::stereoFor (s.fill.getHue(), s.fill.getSaturationHSL(), s.fill.getFloatAlpha()), relaxed);
    float peak = 0, peakAt = 0;
    ShellEngine::fillPeak (s.fill.getHue(), s.fill.getSaturationHSL(), s.fill.getFloatAlpha(), peak, peakAt);
    t.peak[n].store (peak, relaxed);
    t.peakAt[n].store (peakAt, relaxed);
    t.chance[n].store (jlimit (0.0f, 1.0f, s.chance), relaxed);
    t.detune[n].store (jlimit (0.0f, DETUNE_MAX_ST, s.detune), relaxed);
    t.rotation[n].store (s.rotation, relaxed);
    t.moveSpeed[n].store (jlimit (0.0f, MAX_MOVE_SPEED, s.moveSpeed), relaxed);
    for (size_t k = 0; k < 8; ++k) t.quad[n][k].store (s.quad[k], relaxed);
    for (size_t k = 0; k < 4; ++k) t.pointVolume[n][k].store (s.on[k] ? s.pointVolume[k] : 0.0f, relaxed);
    t.mute[n].store (heard (i) ? 0 : 1, relaxed);
    t.reverse[n].store (s.reverse ? 1 : 0, relaxed);
    t.mirror[n].store (s.mirror ? 1 : 0, relaxed);
    t.loopStart[n].store ((uint8_t) (s.start == Shape::Start::Bar ? BEATS_PER_BAR : s.start == Shape::Start::Beat ? 1 : 0), relaxed);
    t.locked[n].store (s.lock ? 1 : 0, relaxed);
    t.regionStart[n].store (s.regionStart, relaxed);
    t.regionEnd[n].store (s.regionEnd, relaxed);
}

void Model::pushMutes()
{
    if (! solo) soloed.clear();
    else if (! selected.empty()) soloed = selected;
    for (int i = 0; i < NUM_SHAPES; ++i) engine.shapes.mute[(size_t) i].store (heard (i) ? 0 : 1, relaxed);
}

void Model::setSolo (bool on)
{
    if (on == solo) return;
    solo = on;
    if (on) notifyToast (selected.empty() ? "Isolate: select a shape to hear it alone." : "Isolate: only the selected shapes are heard.");
    notifySelection();
}

void Model::pushSequence()
{
    engine.shapes.slotUnit.store (slotUnit(), relaxed);
    for (size_t n = 0; n < (size_t) NUM_SHAPES; ++n)
    {
        engine.shapes.beats[n].store (beats[n], relaxed);
        engine.shapes.slotOn[n].store (slotOn[n] ? 1 : 0, relaxed);
    }
}

void Model::selectOnly (int i)
{
    if (i < 0 || i >= NUM_SHAPES) return;
    selected = { i };
    shown = i;
    notifySelection();
}

void Model::toggleSelected (int i)
{
    if (i < 0 || i >= NUM_SHAPES) return;
    if (selected.count (i))
    {
        selected.erase (i);
        if (i == shown && ! selected.empty()) shown = *selected.begin();   // the card shows one of those it acts on
    }
    else { selected.insert (i); shown = i; }
    notifySelection();
}

void Model::setSelection (std::set<int> indices)
{
    if (indices == selected) return;
    selected = std::move (indices);
    if (! selected.empty() && selected.count (shown) == 0) shown = *selected.begin();   // the card shows one it acts on
    notifySelection();
}

void Model::selectAll()
{
    std::set<int> all;
    for (int i = 0; i < NUM_SHAPES; ++i) all.insert (i);
    setSelection (all);   // sets, not toggles (fixes ORIGINAL.md §6.15)
}

void Model::clearSelection() { setSelection ({}); }

void Model::show (int i)
{
    if (i < 0 || i >= NUM_SHAPES || i == shown) return;
    shown = i;
    notifySelection();
}

void Model::moveShapes (const std::vector<std::pair<int, Point<float>>>& positions, bool given)
{
    for (auto& [i, p] : positions)
    {
        auto* s = getShape (i);
        if (s == nullptr) continue;
        s->x = jlimit (0.0f, 1.0f, p.x);
        const float y = jlimit (0.0f, 1.0f, p.y);
        if (given || std::abs (y - noteHeight (s->y)) > 1e-5f) s->y = y;   // only moved sideways: the height that it was given stays
        pushShape (i);
    }
    notifyShapes();
}

void Model::nudgeSelected (float dx, float dy)
{
    if (selected.empty()) return;
    // the group moves together and stops at the edges (fixes ORIGINAL.md §6.14)
    for (int i : selected)
    {
        if (shapes[(size_t) i].moving()) stopMovement (i);
        const auto p = positionOf (i);
        dx = jlimit (-p.x, 1.0f - p.x, dx);
        dy = jlimit (-p.y, 1.0f - p.y, dy);
    }
    std::vector<std::pair<int, Point<float>>> pos;
    for (int i : selected)
    {
        const auto& s = shapes[(size_t) i];
        const float from = noteHeight (s.y);   // not from where it is on its way to its note
        float y = from + dy;
        if (std::abs (dy) > 1e-7f)
        {
            // with notes: to the next one that way at least, or a small step would always fall back onto its own
            while (std::abs (noteHeight (y) - from) < 1e-5f && y > 0 && y < 1) y += dy > 0 ? 0.002f : -0.002f;
            y = noteHeight (jlimit (0.0f, 1.0f, y));
        }
        pos.push_back ({ i, { s.x + dx, y } });
    }
    moveShapes (pos);
}

void Model::setPoints (int i, const std::array<float, 8>& q, const std::array<bool, 4>& on)
{
    if (auto* s = getShape (i)) { s->quad = q; s->on = on; pushShape (i); notifyShapes(); }
}

double Model::soundBeats (int i, const Shape& s) const
{
    const auto* b = pool.bufferOf (i);
    if (b == nullptr || b->len.load() < 2 || ! (b->sr > 0)) return 0;
    return (double) b->len.load() / b->sr * (double) (s.regionEnd - s.regionStart) * (double) bpmNow() / 60.0;
}

double Model::windowBeats (const Shape& s, double sound)
{
    if (s.start == Shape::Start::Free || s.mirror || ! (sound > 0)) return sound;
    return ShellEngine::cycleBeats (sound, s.start == Shape::Start::Bar ? BEATS_PER_BAR : 1);
}

void Model::movePoint (int i, int k, float x, float y, bool onBeats)
{
    auto* s = getShape (i);
    if (s == nullptr || k < 0 || k >= 4) return;
    if (! s->on[(size_t) k]) s->pointVolume[(size_t) k] = 1.0f;   // a new one
    s->on[(size_t) k] = true;
    x = jlimit (0.0f, EDIT_SIZE, x);
    if (onBeats) x = ShellEngine::snapAcross (x, windowBeats (i));
    y = jlimit (0.0f, EDIT_SIZE, y);
    ShellEngine::turnPoint (x, y, -s->rotation);
    s->quad[(size_t) (2 * k)] = x;
    s->quad[(size_t) (2 * k + 1)] = y;
    pushShape (i);
    notifyShapes();
}

void Model::removePoint (int i, int k)
{
    auto* s = getShape (i);
    if (s == nullptr || k < 0 || k >= 4) return;
    stopVertexPath (i, k);   // it stays where it was: it fades out there
    s->stoppedVertexPaths[(size_t) k] = {};
    s->on[(size_t) k] = false;
    pushShape (i);
    notifyShapes();
}

void Model::removePoints (int i) { for (int k = 0; k < 4; ++k) removePoint (i, k); }

void Model::randomPoints (int i)
{
    auto* s = getShape (i);
    if (s == nullptr) return;
    removePoints (i);
    const int n = 1 + rng.nextInt (4);
    for (int k = 0; k < n; ++k) movePoint (i, k, EDIT_SIZE * (0.05f + 0.95f * rng.nextFloat()), EDIT_SIZE * rng.nextFloat());
}

void Model::randomFill (int i)
{
    const float hue = rng.nextFloat(), saturation = rng.nextFloat(), lightness = 0.15f + 0.7f * rng.nextFloat(), alpha = 0.4f + 0.6f * rng.nextFloat();
    setFill (i, Colour::fromHSL (hue, saturation, lightness, alpha));
}

void Model::setPointVolume (int i, int k, float v)
{
    auto* s = getShape (i);
    if (s == nullptr || k < 0 || k >= 4) return;
    s->pointVolume[(size_t) k] = jlimit (0.0f, 1.0f, v);
    pushShape (i);
    notifyShapes();
}

std::array<bool, 4> Model::pulledIn (const std::array<float, 8>& q)
{
    static const float corner[8] = { 0, 0, EDIT_SIZE, 0, EDIT_SIZE, EDIT_SIZE, 0, EDIT_SIZE };
    std::array<bool, 4> on {};
    for (int k = 0; k < 8; ++k) if (std::abs (q[(size_t) k] - corner[k]) > 1.0f) on[(size_t) (k / 2)] = true;
    return on;
}

void Model::setMute (int i, bool on)    { if (auto* s = getShape (i)) { s->mute = on; pushShape (i); notifyShapes(); } }
void Model::setWay (int i, Shape::Way w)
{
    if (auto* s = getShape (i))
    {
        s->reverse = w == Shape::Way::Back;
        s->mirror = w == Shape::Way::Mirror;
        pushShape (i);
        notifyShapes();
    }
}
bool Model::setLocks (const std::set<int>& targets, bool on)
{
    if (on)
    {
        bool oneLeft = false;
        for (const auto& s : shapes) oneLeft = oneLeft || (! s.lock && targets.count (s.index) == 0);
        if (! oneLeft) { notifyToast ("One shape at least must stay unprotected, or sampling has nowhere to go.", true); return false; }
    }
    for (int i : targets) if (auto* s = getShape (i)) { s->lock = on; pushShape (i); }
    notifyShapes();
    return true;
}
void Model::setVolume (int i, float v)  { if (auto* s = getShape (i)) { s->volume = jlimit (0.0f, 1.0f, v); pushShape (i); notifyShapes(); } }

String Model::copyText (int i, int k) const
{
    const auto q = pointsOf (i);
    if (! shapes[(size_t) i].on[(size_t) k]) return "off";
    const auto p = engineParams();
    const double st = ShellEngine::copyInterval (q[(size_t) (2 * k + 1)], pitchOfShape (i), p);
    const double sound = windowBeats (i), across = sound > 0 ? sound : NO_SOUND_BEATS;
    const auto& s = shapes[(size_t) i];
    float x = q[(size_t) (2 * k)];
    if (s.vertexPaths[(size_t) k].valid() || std::abs (s.rotation) > 1.0e-3f) x = ShellEngine::snapAcross (x, across);   // as the engine
    const double shift = ShellEngine::copyShift (x), at = shift > 0.9999 ? 0.0 : shift * across;   // a whole pass late is with the next one
    const int quarters = roundToInt (at * 4.0);
    static const char* const parts[4] = { "", "1/4", "1/2", "3/4" };
    String late = quarters >= 4 ? String (quarters / 4) : String();
    if (quarters % 4 != 0) late << (late.isEmpty() ? "" : " ") << parts[quarters % 4];
    if (std::abs (at * 4.0 - quarters) > 0.04) late = String (at, 2);
    const bool whole = std::abs (st - std::round (st)) < 0.005;
    return (st > 0.004 ? "+" : "") + (whole ? String (roundToInt (st)) : String (st, 1)) + " st  " + (at < 0.005 ? String ("on time") : late + " beat");
}

void Model::setFill (int i, Colour c)    { if (auto* s = getShape (i)) { s->fill = c; pushShape (i); notifyShapes(); } }
void Model::setRotation (int i, float d) { if (auto* s = getShape (i)) { s->rotation = wholeTurn (d); pushShape (i); notifyShapes(); } }

void Model::setLoopStart (int i, Shape::Start w) { if (auto* s = getShape (i)) { s->start = w; pushShape (i); notifyShapes(); } }
void Model::setChance (int i, float v) { if (auto* s = getShape (i)) { s->chance = jlimit (0.0f, 1.0f, v); pushShape (i); notifyShapes(); } }
void Model::setDetune (int i, float st) { if (auto* s = getShape (i)) { s->detune = jlimit (0.0f, DETUNE_MAX_ST, st); pushShape (i); notifyShapes(); } }
void Model::setMoveSpeed (int i, float v) { if (auto* s = getShape (i)) { s->moveSpeed = jlimit (0.0f, MAX_MOVE_SPEED, v); pushShape (i); notifyShapes(); } }

void Model::setRegion (int i, float start, float end)
{
    if (auto* s = getShape (i))
    {
        s->regionStart = jlimit (0.0f, 1.0f, std::min (start, end));
        s->regionEnd = jlimit (0.0f, 1.0f, std::max (start, end));
        pushShape (i);
        notifyShapes();
    }
}

void Model::snapToPitch0 (int i)
{
    auto* s = getShape (i);
    if (s == nullptr) return;
    if (s->moving()) stopMovement (i);
    s->y = ShellEngine::yForPitch (0.0, engineParams());
    pushShape (i);
    notifyShapes();
}

void Model::randomPlaces()
{
    for (auto& s : shapes)
    {
        if (s.moving()) stopMovement (s.index);
        s.x = 0.06f + 0.88f * rng.nextFloat();
        s.y = 0.08f + 0.6f * rng.nextFloat();
        pushShape (s.index);
    }
    notifyShapes();
}

void Model::setMovePath (int i, PathData p)
{
    auto* s = getShape (i);
    if (s == nullptr) return;
    if (! p.valid()) { stopMovement (i); return; }
    s->x = p.x.front();
    s->y = p.y.front();
    pushShape (i);
    s->movePath = p;
    pool.setMovePath (i, std::make_unique<PathData> (std::move (p)));
    notifyShapes();
}

void Model::changeMovePath (int i, PathData p)
{
    auto* s = getShape (i);
    if (s == nullptr || ! s->moving() || ! p.valid()) return;
    s->x = p.x.front();
    s->y = p.y.front();
    pushShape (i);
    s->movePath = p;
    pool.changeMovePath (i, std::make_unique<PathData> (std::move (p)));
    notifyShapes();
}

void Model::setMovePaths (std::vector<std::pair<int, PathData>> group)
{
    // the engine gets them one after the other with nothing in between: told one by one, the drawing of each delays the next
    std::vector<std::pair<int, std::unique_ptr<PathData>>> ready;
    for (auto& [i, p] : group)
    {
        auto* s = getShape (i);
        if (s == nullptr || ! p.valid()) continue;
        s->x = p.x.front();
        s->y = p.y.front();
        pushShape (i);
        s->movePath = p;
        ready.push_back ({ i, std::make_unique<PathData> (std::move (p)) });
    }
    for (auto& [i, p] : ready) pool.setMovePath (i, std::move (p));
    notifyShapes();
}

void Model::stopMovement (int i)
{
    auto* s = getShape (i);
    if (s == nullptr || ! s->moving()) return;
    const auto now = positionOf (i);
    s->movePath = {};
    pool.setMovePath (i, nullptr);
    s->x = now.x;
    s->y = now.y;
    glides[(size_t) i] = { now.y, now.y, now.y, 0.0 };   // still now: from here to its note
    pushShape (i);
    notifyShapes();
}

void Model::setVertexPath (int i, int k, PathData p)
{
    auto* s = getShape (i);
    if (s == nullptr || k < 0 || k >= 4) return;
    if (! p.valid()) { stopVertexPath (i, k); return; }
    s->on[(size_t) k] = true;
    s->quad[(size_t) (2 * k)] = p.x.front();
    s->quad[(size_t) (2 * k + 1)] = p.y.front();
    pushShape (i);
    s->vertexPaths[(size_t) k] = p;
    pool.setVertexPath (i, k, std::make_unique<PathData> (std::move (p)));
    notifyShapes();
}

void Model::stopVertexPath (int i, int k)
{
    auto* s = getShape (i);
    if (s == nullptr || k < 0 || k >= 4 || ! s->vertexPaths[(size_t) k].valid()) return;
    const auto q = quadOf (i);
    s->stoppedVertexPaths[(size_t) k] = s->vertexPaths[(size_t) k];
    s->vertexPaths[(size_t) k] = {};
    pool.setVertexPath (i, k, nullptr);
    s->quad[(size_t) (2 * k)] = q[(size_t) (2 * k)];
    s->quad[(size_t) (2 * k + 1)] = q[(size_t) (2 * k + 1)];
    pushShape (i);
    notifyShapes();
}

void Model::stopVertexPaths (int i) { for (int k = 0; k < 4; ++k) stopVertexPath (i, k); }

void Model::startVertexPath (int i, int k)
{
    auto* s = getShape (i);
    if (s == nullptr || k < 0 || k >= 4 || ! s->stoppedVertexPaths[(size_t) k].valid()) return;
    setVertexPath (i, k, s->stoppedVertexPaths[(size_t) k]);
}

void Model::stopAllPaths()
{
    for (int i = 0; i < NUM_SHAPES; ++i) { stopMovement (i); stopVertexPaths (i); }
}

// ---------------------------------------------------------------- sequence
void Model::setBeats (int slot, int b)
{
    if (slot < 0 || slot >= NUM_SHAPES) return;
    b = jlimit (MIN_BEATS, MAX_BEATS, b);
    if (beats[(size_t) slot] == b) return;
    beats[(size_t) slot] = b;
    pushSequence();
    ensureCapacities();
    notifySequence();
}

void Model::setSlotBars (bool bars)
{
    if (slotBars == bars) return;
    slotBars = bars;
    pushSequence();
    ensureCapacities();
    notifySequence();
}

void Model::setSlotOn (int slot, bool on)
{
    if (slot < 0 || slot >= NUM_SHAPES) return;
    if (! on && slotOn[(size_t) slot] && std::count (slotOn.begin(), slotOn.end(), true) == 1)
    {
        notifyToast ("One slot at least must stay on.", true);
        return;
    }
    slotOn[(size_t) slot] = on;
    pushSequence();
    ensureCapacities();
    notifySequence();
}

// ---------------------------------------------------------------- play and sampling
bool Model::isPlaying() const
{
    if (engine.status.synced.load() != 0) return engine.status.playing.load() != 0;
    return flag ("play");
}

void Model::pressPlay()
{
    if (engine.status.synced.load() != 0) notifyToast ("Play follows the host's transport (Sync to host in SETTINGS).");
    else togglePlay();
}

void Model::setPlaying (bool on)
{
    setParam ("play", on ? 1.0f : 0.0f);
    if (! on && isSampling()) setParam ("sampling", 0.0f);
    notifySampling();
}

void Model::setSampling (bool on)
{
    if (on)
    {
        const auto src = recSource();
        if (src != RecSource::Output && numInputs.load() == 0)
        {
            notifyToast (String ("No audio input: enable one in Options > Audio/MIDI Settings (in a plugin, give WireSampler an input in the host)")
                         + (src == RecSource::InputPlusOutput ? ": sampling the WireSampler output only." : ", or sample the WireSampler output."),
                         src != RecSource::InputPlusOutput);   // an error when nothing can be sampled
            if (src != RecSource::InputPlusOutput) { setParam ("sampling", 0.0f); notifySampling(); return; }   // silence would take the place of the loops
        }
        if (! flag ("play") && engine.status.synced.load() == 0) setParam ("play", 1.0f);
    }
    setParam ("sampling", on ? 1.0f : 0.0f);
    ensureCapacities();
    notifySampling();
}

void Model::setRecSource (RecSource s)
{
    source = jlimit (0, kNumRecSources - 1, (int) s);
    notifySampling();
}

void Model::setRecGainDb (RecSource s, float db)
{
    const int i = jlimit (0, kNumRecSources - 1, (int) s);
    recGains[(size_t) i] = jlimit (kRecGainMinDb, kRecGainMaxDb, db);   // as the slider gives it (guide §3: pixel by pixel)
    notifySampling();
}

void Model::takePeaks (float& l, float& r)
{
    l = engine.status.peakL.exchange (0.0f);
    r = engine.status.peakR.exchange (0.0f);
}

void Model::takeInputPeaks (float& l, float& r)
{
    l = engine.status.inPeakL.exchange (0.0f);
    r = engine.status.inPeakR.exchange (0.0f);
}

double Model::bufferSeconds (int i) const
{
    const auto* b = pool.bufferOf (i);
    if (b == nullptr || b->sr <= 0) return 0;
    return (double) b->len.load() / b->sr;
}

const std::vector<float>& Model::peaksOf (int i)
{
    auto& in = info[(size_t) i];
    const auto* b = pool.bufferOf (i);
    const uint32_t v = b != nullptr ? b->version.load() : 0;
    const uint64_t id = b != nullptr ? b->id : 0;
    if (id != in.peaksId || v != in.peaksVersion)
    {
        in.peaksId = id;
        in.peaksVersion = v;
        in.peaksKey = nextPeaksKey++;
        in.peaks.clear();
        const int len = b != nullptr ? b->len.load() : 0;
        if (len > 0)
        {
            in.peaks.assign (NUM_PEAKS, 0.0f);
            for (int k = 0; k < NUM_PEAKS; ++k)
            {
                const int a = (int) ((int64) k * len / NUM_PEAKS), e = std::max (a + 1, (int) ((int64) (k + 1) * len / NUM_PEAKS));
                float m = 0;
                for (int j = a; j < e && j < b->capacity; j += std::max (1, (e - a) / 64))
                    m = std::max (m, std::max (std::abs (b->L[(size_t) j]), std::abs (b->R[(size_t) j])));
                in.peaks[(size_t) k] = std::min (1.0f, m);
            }
        }
    }
    return in.peaks;
}

// ---------------------------------------------------------------- timer: buffers
void Model::ensureCapacities()
{
    const double sr = engine.sampleRate();
    const double bpmA = param ("bpm"), bpmB = engine.status.bpm.load();
    // the recordings go to memory first: blank buffers with room for the longest slot
    int longest = 0;
    for (int k = 0; k < NUM_SHAPES; ++k) if (slotOn[(size_t) k]) longest = std::max (longest, beats[(size_t) k]);
    if (longest == 0) return;
    int need = ShellEngine::slotSamples (longest, bpmA, sr, slotUnit());
    if (engine.status.synced.load() != 0) need = std::max (need, ShellEngine::slotSamples (longest, bpmB, sr, slotUnit()));
    pool.ensureBlanks (need, sr);
}

void Model::timerCallback()
{
    if (const int cut = recordingCut.exchange (0); cut != 0)
    {
        if ((cut & 2) != 0) { setParam ("sampling", 0.0f); notifySampling(); }
        notifyToast (cut == 1 ? "The sample rate changed: Rec WAV ended, the file holds what came before."
                              : cut == 2 ? "The sample rate changed: sampling ended." : "The sample rate changed: Rec WAV and sampling ended.", true);
    }
    // switched on by the host, or the input has gone: the engine does not sample (canSample)
    if (isSampling() && ! canSample (recSource(), numInputs.load()))
    {
        setParam ("sampling", 0.0f);
        notifySampling();
        notifyToast ("No audio input: sampling ended.", true);
    }
    if (tidyWhenLoaded && ! isLoading()) { tidyWhenLoaded = false; tidyStandalone(); }
    lookAtRecordings();
}

void Model::lookAtRecordings()
{
    pool.collect();
    ensureCapacities();
    // a recording that has finished: the buffer is now "recorded" (its file, if any, no longer matches)
    seeRecordings();
    bool changed = false;
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        const auto* b = pool.bufferOf (i);
        const uint32_t v = b != nullptr ? b->version.load() : 0;
        const uint64_t id = b != nullptr ? b->id : 0;
        if (v != shownVersions[(size_t) i] || id != shownIds[(size_t) i])
        {
            shownVersions[(size_t) i] = v;
            shownIds[(size_t) i] = id;
            nameIfRecorded (i, b);
            changed = true;
        }
    }
    if (changed) notifyBuffers();
}

void Model::nameIfRecorded (int i, const BufferData* b)
{
    auto& in = info[(size_t) i];
    if (b != nullptr && (b->id != in.bufferId || b->version.load() != in.version) && ! b->imported.load() && ! b->fromState.load())
    {
        if (in.name != "recorded") { in.nameBefore = in.name; in.idBefore = in.bufferId; }
        in.name = "recorded";
    }
}

static String shapeLabel (int i);

void Model::seeRecordings()
{
    for (int i = 0; i < NUM_SHAPES; ++i)
        if (const uint32_t placed = engine.status.placed[(size_t) i].load(); placed != std::exchange (seenPlaced[(size_t) i], placed))
        {
            recordedIn.erase (std::remove (recordedIn.begin(), recordedIn.end(), i), recordedIn.end());
            recordedIn.push_back (i);
        }
}

void Model::undoRecording()
{
    seeRecordings();
    if (recordedIn.empty()) { notifyToast ("No recording to undo."); return; }
    const int i = recordedIn.back();
    const auto* b = pool.undo (i);
    const int had = engine.status.hadBefore[(size_t) i].load();
    if (b == nullptr && had == 1) return;   // it is fading out, for some ms: press again
    recordedIn.pop_back();
    if (b == nullptr && had == 2) { notifyToast ("The sound of before is no longer kept.", true); return; }
    if (b != nullptr)
    {
        auto& in = info[(size_t) i];
        in.name = b->len.load() == 0 ? String() : b->id == in.idBefore && in.nameBefore.isNotEmpty() ? in.nameBefore : String ("recorded");
        shownIds[(size_t) i] = 0;   // look at it again, whatever it was
        ensureCapacities();
    }
    else if (const var link = lost[(size_t) i].link; ! link.isVoid()) loseSound (i, link);   // there was nothing before, for its file was not found
    else publishBuffer (i, std::make_unique<BufferData> (0, engine.sampleRate()), {}, {});   // there was nothing before
    notifyBuffers();
    notifyToast ("Undone: the last recording in " + shapeLabel (i) + ".");
}

// ---------------------------------------------------------------- buffers
std::unique_ptr<BufferData> Model::readFile (const File& f, String& error) const
{
    std::unique_ptr<AudioFormatReader> reader (const_cast<AudioFormatManager&> (formats).createReaderFor (f));
    if (reader == nullptr) { error = "cannot read " + f.getFileName(); return nullptr; }
    return readAudio (*reader, f.getFileName(), error);
}

std::unique_ptr<BufferData> Model::readAudio (AudioFormatReader& reader, const String& name, String& error) const
{
    const double sr = reader.sampleRate > 0 ? reader.sampleRate : 44100.0;
    const int64 maxLen = (int64) (MAX_IMPORT_S * sr);
    const int len = (int) jlimit ((int64) 0, maxLen, reader.lengthInSamples);
    if (len <= 0) { error = name + " is empty"; return nullptr; }
    // longer files are cut (MAX_IMPORT_S), so a damaged header claiming hours never decodes more than that
    if (reader.lengthInSamples > maxLen) error = name + " cut to " + String ((int) MAX_IMPORT_S) + " s";
    // an exception on the loader thread would end the app (or the host): out of memory is a message instead
    try
    {
        auto b = std::make_unique<BufferData> (len, sr);
        // read in 1M-frame chunks; stop between chunks when the model is going away (removeAllJobs)
        constexpr int chunk = 1 << 20;
        AudioBuffer<float> tmp (2, std::min (len, chunk));
        for (int pos = 0; pos < len; pos += chunk)
        {
            if (auto* job = ThreadPoolJob::getCurrentThreadPoolJob(); job != nullptr && job->shouldExit())
            {
                error = "cancelled";
                return nullptr;
            }
            const int k = std::min (chunk, len - pos);
            tmp.clear();
            reader.read (&tmp, 0, k, pos, true, true);
            const float* l = tmp.getReadPointer (0);
            const float* r = reader.numChannels == 1 ? l : tmp.getReadPointer (1);
            std::copy (l, l + k, b->L.begin() + pos);
            std::copy (r, r + k, b->R.begin() + pos);
        }
        b->len = len;
        return b;
    }
    catch (const std::bad_alloc&)
    {
        error = "not enough memory for " + name;
        return nullptr;
    }
}

// ---------------------------------------------------------------- the sounds inside the app (guide §4)
static const String BUILT_IN_PREFIX { "builtin:" };   // their path in the sessions, with the name: do not change either after a release

std::unique_ptr<BufferData> Model::readBuiltIn (const String& name, String& error) const
{
    int size = 0;
    const char* bytes = BinaryData::getNamedResource ((name + "_flac").toRawUTF8(), size);
    if (bytes == nullptr) { error = "no sound " + name; return nullptr; }
    std::unique_ptr<AudioFormatReader> reader (const_cast<AudioFormatManager&> (formats).createReaderFor (std::make_unique<MemoryInputStream> (bytes, (size_t) size, false)));
    if (reader == nullptr) { error = "cannot read " + name; return nullptr; }
    auto b = readAudio (*reader, name, error);
    // they peak at 0 dBFS and the eight sound at once: 6 dB less, a moderate level for the first Play
    if (b != nullptr) for (auto* ch : { &b->L, &b->R }) for (float& v : *ch) v *= 0.5f;
    return b;
}

void Model::loadBuiltInSounds()
{
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        const String name = "newset0_" + String (i);
        String error;
        auto b = readBuiltIn (name, error);
        jassert (b != nullptr);
        if (b == nullptr) continue;
        b->imported = true;
        publishBuffer (i, std::move (b), name, {}, name);
    }
}

bool Model::bufferIsBuiltIn (int i) const
{
    const auto* b = pool.bufferOf (i);
    const auto& in = info[(size_t) i];
    return b != nullptr && b->len.load() > 0 && in.builtIn.isNotEmpty() && in.bufferId == b->id && b->version.load() == in.version;
}

// ---------------------------------------------------------------- the files of the recordings (docs/DESIGN.md §7)
/** A name for a new recording: when it was made, and never the name of a file that there is, nor one given before (it may still have to be written). A file is not
    written over: a project, another session or another instance may be naming it. */
static File newSoundFile (const File& dir, const String& prefix, int shape)
{
    static std::set<String> names;   // message thread
    const String stem = prefix + "buffer" + String (shape + 1) + Time::getCurrentTime().formatted ("-%Y%m%d-%H%M%S");
    auto f = dir.getChildFile (stem + ".wav");
    for (int k = 2; f.exists() || names.count (f.getFullPathName()) > 0; ++k) f = dir.getChildFile (stem + "-" + String (k) + ".wav");
    names.insert (f.getFullPathName());
    return f;
}

void Model::writeLater (const BufferData& b, int len, const File& f)
{
    auto copy = std::make_shared<BufferData> (len, b.sr);
    std::copy (b.L.begin(), b.L.begin() + len, copy->L.begin());
    std::copy (b.R.begin(), b.R.begin() + len, copy->R.begin());
    WeakReference<Model> weak (this);
    writer.addJob ([weak, copy, len, f, mark = std::make_shared<FilesOnTheWay::Mark> (f)]
    {
        const bool ok = whole::writeWav (f, copy->L.data(), copy->R.data(), len, copy->sr);
        MessageManager::callAsync ([weak, ok] { if (auto* m = weak.get()) m->wroteLater (ok); });
    });
}

void Model::wroteLater (bool ok)
{
    if (ok)
    {
        if (std::exchange (writeFailedAt, (uint32) 0) != 0) waitingProblem = {};
        return;
    }
    const bool first = writeFailedAt == 0;
    writeFailedAt = std::max ((uint32) 1, Time::getMillisecondCounter());
    if (first) notifyProblem ("The recordings could not be written in " + stateFolder().getFullPathName() + ". Is the disk full?");
}

File Model::stateFolder() const
{
    return stateDir != File() ? stateDir : File::getSpecialLocation (File::userMusicDirectory).getChildFile ("WireSampler").getChildFile ("state");
}

/** In the state's folder, or in the one that it had when the app was called Shell: a session does not depend on a file there, it gets its own. */
bool Model::inStateFolder (const File& f) const
{
    return f.isAChildOf (stateFolder()) || f.isAChildOf (oldStateFolder != File() ? oldStateFolder : File::getSpecialLocation (File::userMusicDirectory).getChildFile (OLD_NAME).getChildFile ("state"));
}

File Model::ownStateFolder() const { return (isStandalone() ? stateFolder().getChildFile ("standalone") : stateFolder()).getChildFile (instanceId); }

var Model::sessionWithFiles()
{
    const auto sounds = linkSounds ({ ownStateFolder(), {}, true, true });
    StringArray paths;
    for (auto& link : sounds)
        if (const auto path = link["path"].toString(); File::isAbsolutePath (path)) { FilesOnTheWay::waitFor (File (path)); paths.add (path); }
    keepFiles (paths);   // the session of the list names them
    return sessionJson (sounds);
}

static String lockName (const String& id) { return "ixi-shell-" + id; }

void Model::setStandalone()
{
    if (isStandalone()) return;
    standaloneLock = std::make_unique<InterProcessLock> (lockName (instanceId));
    standaloneLock->enter (0);
    livingStandalones().add (instanceId);
}

static Array<File> soundsOf (const var& session, const File& folder = {})   // the files that it names; with a folder, also looked for there by name
{
    Array<File> files;
    if (const auto* shapes = session["shapes"].getArray())
        for (const auto& s : *shapes)
        {
            const auto path = s["buffer"]["path"].toString(), name = s["buffer"]["name"].toString();
            if (File::isAbsolutePath (path)) files.addIfNotAlreadyThere (File (path));
            if (folder != File() && name.isNotEmpty()) files.addIfNotAlreadyThere (folder.getChildFile (File::createLegalFileName (name)));
        }
    return files;
}

Array<File> Model::soundsInUse() const
{
    Array<File> files;
    for (auto& in : info) files.addIfNotAlreadyThere (in.file);
    for (auto& path : stateFiles) if (File::isAbsolutePath (path)) files.addIfNotAlreadyThere (File (path));
    for (auto& l : lost) if (File::isAbsolutePath (l.link["path"].toString())) files.addIfNotAlreadyThere (File (l.link["path"].toString()));
    const ScopedLock sl (store.lock);
    for (auto& [key, e] : store.sessions) files.addArray (soundsOf (e.data));
    return files;
}

/** The recordings of the times before that the last state does not name. Only in its own folder, and not those of another WireSampler that is open. */
void Model::tidyStandalone()
{
    const auto used = soundsInUse();
    for (const auto& folder : stateFolder().getChildFile ("standalone").findChildFiles (File::findDirectories, false))
    {
        const auto id = folder.getFileName();
        if (id == instanceId || livingStandalones().contains (id)) continue;
        InterProcessLock other (lockName (id));
        if (! other.enter (0)) continue;
        for (const auto& f : folder.findChildFiles (File::findFiles, false, "*.wav;*.part")) if (! used.contains (f)) toTrash (f);
        if (folder.getNumberOfChildFiles (File::findFilesAndDirectories) == 0) folder.deleteFile();   // an empty folder
    }
}

/** A session saved over itself: the recordings that it named and no longer does, if they are beside it and no other session there, nor this WireSampler, uses them. Returns how many. */
int Model::tidySession (const File& session, const var& old, const var& now)
{
    const auto folder = session.getParentDirectory();
    const String prefix = session.getFileNameWithoutExtension() + "-buffer";
    Array<File> replaced;
    for (auto& f : soundsOf (old, folder))
        if (f.getParentDirectory() == folder && f.getFileName().startsWith (prefix) && f.hasFileExtension ("wav") && f.existsAsFile()) replaced.addIfNotAlreadyThere (f);
    auto keep = soundsInUse();
    keep.addArray (soundsOf (now, folder));
    for (const auto& other : folder.findChildFiles (File::findFiles, false, "*.json;*.JSON"))
    {
        if (other == session || replaced.isEmpty()) continue;
        const auto data = JSON::parse (other);
        if (! data.isObject()) return 0;   // it cannot be read: who knows what it uses
        keep.addArray (soundsOf (data, folder));
    }
    int gone = 0;
    for (auto& f : replaced) if (! keep.contains (f) && toTrash (f)) ++gone;
    return gone;
}

void Model::keepFiles (const StringArray& given)
{
    for (auto& w : written) if (given.contains (w.file.getFullPathName())) w.given = true;
}

void Model::dropFiles (const StringArray& named)
{
    auto needed = [&] (const Written& w)
    {
        if (named.contains (w.file.getFullPathName())) return true;
        for (int i = 0; i < NUM_SHAPES; ++i)
            if (const auto* b = pool.bufferOf (i); b != nullptr && info[(size_t) i].file == w.file && info[(size_t) i].bufferId == b->id && info[(size_t) i].version == b->version.load()) return true;
        return false;
    };
    for (auto it = written.begin(); it != written.end();)
    {
        if (needed (*it)) { ++it; continue; }
        if (! it->given) writer.addJob ([f = it->file] { f.deleteFile(); });   // after its own writing, if it still waits
        it = written.erase (it);
    }
}

void Model::publishBuffer (int i, std::unique_ptr<BufferData> b, const String& name, const File& file, const String& builtIn)
{
    auto& in = info[(size_t) i];
    recordedIn.erase (std::remove (recordedIn.begin(), recordedIn.end(), i), recordedIn.end());
    seenPlaced[(size_t) i] = engine.status.placed[(size_t) i].load();
    coming[(size_t) i] = {};
    lost[(size_t) i] = {};
    in.name = name;
    in.file = file;
    in.builtIn = builtIn;
    in.bufferId = b->id;
    in.version = b->version.load();
    pool.publish (i, std::move (b));
    ensureCapacities();
}

bool Model::bufferHasFile (int i) const
{
    const auto* b = pool.bufferOf (i);
    const auto& in = info[(size_t) i];
    return b != nullptr && b->len.load() > 0 && in.file != File() && in.bufferId == b->id && b->version.load() == in.version
        && (in.file.existsAsFile() || FilesOnTheWay::has (in.file));
}

void Model::loseSound (int i, const var& link)
{
    publishBuffer (i, std::make_unique<BufferData> (0, engine.sampleRate()), {}, {});
    lost[(size_t) i] = { link, info[(size_t) i].bufferId };
}

bool Model::isLost (int i) const
{
    const auto* b = pool.bufferOf (i);
    return b != nullptr && ! lost[(size_t) i].link.isVoid() && b->id == lost[(size_t) i].id && b->len.load() == 0;
}

void Model::importInto (std::set<int> targets, const File& file)
{
    if (targets.empty()) targets = cardTargets();
    ++loadingJobs;
    WeakReference<Model> weak (this);
    loader.addJob ([weak, targets, file, this]
    {
        String error;
        std::shared_ptr<BufferData> data (readFile (file, error).release());
        MessageManager::callAsync ([weak, targets, file, data, error]
        {
            auto* m = weak.get();
            if (m == nullptr) return;
            --m->loadingJobs;
            if (data == nullptr) { m->notifyToast ("Could not import: " + error + ".", true); return; }
            const bool cut = error.isNotEmpty();
            int left = (int) targets.size();
            for (int i : targets)
            {
                try
                {
                    auto b = std::make_unique<BufferData> (0, data->sr);
                    b->capacity = data->capacity;
                    if (--left == 0) { b->L = std::move (data->L); b->R = std::move (data->R); }   // the last one takes it
                    else { b->L = data->L; b->R = data->R; }
                    b->len = data->len.load();
                    b->imported = true;
                    m->publishBuffer (i, std::move (b), file.getFileName(), cut ? File() : file);
                }
                catch (const std::bad_alloc&) { m->notifyToast ("Not enough memory to import into every shape.", true); break; }
            }
            m->notifyBuffers();
            String who;
            for (int i : targets) who << (who.isEmpty() ? "" : ", ") << SHAPE_COLOUR_NAMES[i];
            m->notifyToast ("Imported \"" + file.getFileName() + "\" (" + String ((double) data->len.load() / data->sr, 2) + " s) into "
                            + (targets.size() == 1 ? "shape " : "shapes ") + who + (cut ? DOT + error : String()) + ".");
        });
    });
}

static String shapeLabel (int i) { return "shape " + String (i + 1) + " (" + SHAPE_COLOUR_NAMES[jlimit (0, NUM_SHAPES - 1, i)] + ")"; }

static std::set<int> copyTargets (int from, std::set<int> to)
{
    if (from < 0 || from >= NUM_SHAPES) return {};
    to.erase (from);
    for (auto it = to.begin(); it != to.end();) it = (*it < 0 || *it >= NUM_SHAPES) ? to.erase (it) : std::next (it);
    return to;
}

bool Model::copyBuffer (int from, const std::set<int>& to)
{
    const auto* src = pool.bufferOf (from);
    if (src == nullptr || src->len.load() <= 0) return true;   // nothing recorded: the other ones keep their sound
    const int len = src->len.load();
    const File f = bufferHasFile (from) ? info[(size_t) from].file : File();
    const String builtIn = bufferIsBuiltIn (from) ? info[(size_t) from].builtIn : String();
    const String name = info[(size_t) from].name.isNotEmpty() ? info[(size_t) from].name : String ("copy");
    const auto& s = shapes[(size_t) from];
    for (int k : to)
    {
        try
        {
            auto b = std::make_unique<BufferData> (len, src->sr);
            std::copy (src->L.begin(), src->L.begin() + len, b->L.begin());
            std::copy (src->R.begin(), src->R.begin() + len, b->R.begin());
            b->len = len;
            publishBuffer (k, std::move (b), name, f, builtIn);
        }
        catch (const std::bad_alloc&) { notifyToast ("Not enough memory to copy the sound.", true); return false; }
        auto& t = shapes[(size_t) k];
        t.regionStart = s.regionStart;
        t.regionEnd = s.regionEnd;
        t.reverse = s.reverse;
        t.mirror = s.mirror;
        pushShape (k);
    }
    return true;
}

static String copiedTo (const std::set<int>& to)
{
    return " copied to " + (to.size() == 1 ? shapeLabel (*to.begin()) : String ((int) to.size()) + " shapes") + ".";
}

void Model::copySound (int from, std::set<int> to)
{
    to = copyTargets (from, std::move (to));
    if (to.empty()) return;
    if (bufferSeconds (from) <= 0) { notifyToast ("Nothing to copy: that shape's buffer is empty.", true); return; }
    const bool ok = copyBuffer (from, to);
    notifyShapes();
    notifyBuffers();
    if (ok) notifyToast ("Sound of " + shapeLabel (from) + copiedTo (to));
}

void Model::copyAll (int from, std::set<int> to)
{
    to = copyTargets (from, std::move (to));
    if (to.empty()) return;
    const bool ok = copyBuffer (from, to);
    const Shape s = shapes[(size_t) from];
    for (int k : to)
    {
        stopVertexPaths (k);
        auto& t = shapes[(size_t) k];
        t.volume = s.volume;
        t.fill = s.fill;
        t.rotation = s.rotation;
        t.moveSpeed = s.moveSpeed;
        t.detune = s.detune;
        t.chance = s.chance;
        t.start = s.start;
        t.regionStart = s.regionStart;
        t.regionEnd = s.regionEnd;
        t.reverse = s.reverse;
        t.mirror = s.mirror;
        t.quad = s.quad;
        t.on = s.on;
        t.pointVolume = s.pointVolume;
        pushShape (k);
        for (int v = 0; v < 4; ++v)
            if (s.vertexPaths[(size_t) v].valid()) setVertexPath (k, v, s.vertexPaths[(size_t) v]);
        t.stoppedVertexPaths = s.stoppedVertexPaths;
    }
    notifyShapes();
    notifyBuffers();
    if (ok) notifyToast (shapeLabel (from).replaceSection (0, 1, "S") + copiedTo (to));
}

std::set<int> Model::soundTargets (int from, int over) const
{
    if (over < 0 || over >= NUM_SHAPES || over == from) return {};
    if (selected.count (over) == 0) return { over };
    auto t = selected;
    t.erase (from);
    return t;
}

bool Model::anySound (const std::set<int>& targets) const
{
    for (int i : targets) if (bufferSeconds (i) > 0 || isLost (i)) return true;   // clearing it forgets the file that was not found
    return false;
}

void Model::clearSound (const std::set<int>& targets)
{
    if (! anySound (targets)) return;
    if ((int) targets.size() == NUM_SHAPES) { clearAllBuffers(); return; }
    for (int i : targets) publishBuffer (i, std::make_unique<BufferData> (0, engine.sampleRate()), {}, {});
    notifyBuffers();
    notifyToast ("Cleared the sound of " + (targets.size() == 1 ? shapeLabel (*targets.begin()) : String ((int) targets.size()) + " shapes") + ".");
}

void Model::clearAllBuffers()
{
    for (int i = 0; i < NUM_SHAPES; ++i) publishBuffer (i, std::make_unique<BufferData> (0, engine.sampleRate()), {}, {});
    notifyBuffers();
    notifyToast ("Cleared all buffers.");
}

/** A shape without its sound, for the sessions and the scenes. */
static void shapeToJson (DynamicObject& object, const Shape& s, StateText* text = nullptr)
{
    auto* o = &object;
    auto r4 = [] (double v) { return std::round (v * 10000.0) / 10000.0; };
    o->setProperty ("x", r4 (s.x));
    o->setProperty ("y", r4 (s.y));   // the height given, not its note's
    Array<var> points;   // one entry for each of the four: null = no such point
    for (size_t k = 0; k < 4; ++k)
    {
        if (! s.on[k]) { points.add (var()); continue; }
        auto pt = std::make_unique<DynamicObject>();
        pt->setProperty ("x", std::round (s.quad[2 * k] * 100.0) / 100.0);
        pt->setProperty ("y", std::round (s.quad[2 * k + 1] * 100.0) / 100.0);
        pt->setProperty ("volume", r4 (s.pointVolume[k]));
        points.add (var (pt.release()));
    }
    o->setProperty ("points", points);
    o->setProperty ("volume", r4 (s.volume));
    o->setProperty ("fill", "#" + s.fill.toDisplayString (true).toLowerCase());   // #aarrggbb
    o->setProperty ("rotation", std::round (s.rotation * 10.0) / 10.0);
    o->setProperty ("detune", r4 (s.detune));
    if (s.chance < 1.0f) o->setProperty ("chance", r4 (s.chance));   // not when it says nothing, as `mirror`
    if (s.start != Shape::Start::Free) o->setProperty ("loopStart", s.start == Shape::Start::Bar ? "bar" : "beat");
    o->setProperty ("moveSpeed", r4 (s.moveSpeed));
    o->setProperty ("mute", s.mute);
    o->setProperty ("reverse", s.reverse);
    if (s.mirror) o->setProperty ("mirror", true);   // not when it says nothing: the older ones stay as they are
    o->setProperty ("lock", s.lock);
    o->setProperty ("regionStart", r4 (s.regionStart));
    o->setProperty ("regionEnd", r4 (s.regionEnd));
    auto toVar = [text] (const PathData& p) { return text != nullptr ? text->path (p, pathToVar) : pathToVar (p); };
    o->setProperty ("path", toVar (s.movePath));
    Array<var> vp;
    for (auto& p : s.vertexPaths) vp.add (toVar (p));
    o->setProperty ("vertexPaths", vp);
}

static void shapeFromJson (Shape& s, const var& v)
{
    s.x = (float) num (v["x"], 0, 1, s.x);
    s.y = (float) num (v["y"], 0, 1, s.y);
    s.quad = Shape().quad;
    s.on = {};
    s.pointVolume = Shape().pointVolume;
    if (const auto* points = v["points"].getArray())
        for (size_t k = 0; k < 4 && (int) k < points->size(); ++k)
        {
            const var& pt = points->getReference ((int) k);
            if (! pt.isObject()) continue;
            s.on[k] = true;
            s.quad[2 * k] = (float) num (pt["x"], POINT_MIN, POINT_MAX, START_X);
            s.quad[2 * k + 1] = (float) num (pt["y"], POINT_MIN, POINT_MAX, START_Y);
            s.pointVolume[k] = (float) num (pt["volume"], 0, 1, 1);
        }
    else if (const auto* q = v["quad"].getArray(); q != nullptr && q->size() == 8)   // from before the points
    {
        static const float corner[8] = { 0, 0, EDIT_SIZE, 0, EDIT_SIZE, EDIT_SIZE, 0, EDIT_SIZE };
        for (int k = 0; k < 8; ++k) s.quad[(size_t) k] = (float) num ((*q)[k], 0, EDIT_SIZE, corner[k]);
        s.on = Model::pulledIn (s.quad);
    }
    s.volume = (float) num (v["volume"], 0, 1, DEFAULT_VOLUME);
    s.fill = argbHexToColour (v["fill"].toString(), Colour (0x00000000));
    s.rotation = Model::wholeTurn ((float) num (v["rotation"], -360, 360, 0));   // -180..180 in older ones
    s.detune = (float) num (v["detune"], 0, DETUNE_MAX_ST, 0);
    s.chance = (float) num (v["chance"], 0, 1, 1);
    s.start = v["loopStart"].toString() == "bar" ? Shape::Start::Bar : v["loopStart"].toString() == "beat" ? Shape::Start::Beat : Shape::Start::Free;
    s.moveSpeed = (float) num (v["moveSpeed"], 0, MAX_MOVE_SPEED, 1);   // an older session: as recorded
    s.mute = (bool) v["mute"];
    s.mirror = (bool) v["mirror"];
    s.reverse = (bool) v["reverse"] && ! s.mirror;
    s.lock = (bool) v["lock"];
    s.regionStart = (float) num (v["regionStart"], 0, 1, 0);
    s.regionEnd = (float) num (v["regionEnd"], 0, 1, 1);
    if (s.regionEnd - s.regionStart < 0.001f) { s.regionStart = 0; s.regionEnd = 1; }
    s.movePath = varToPath (v["path"], 0, 1);
    s.stoppedVertexPaths = {};
    const auto* vp = v["vertexPaths"].getArray();
    for (int k = 0; k < 4; ++k)
    {
        s.vertexPaths[(size_t) k] = vp != nullptr && k < vp->size() ? varToPath ((*vp)[k], -400, 600) : PathData();
        if (s.vertexPaths[(size_t) k].valid()) s.on[(size_t) k] = true;
    }
}

// ---------------------------------------------------------------- scenes
String formatSceneTime (float seconds)
{
    if (seconds < 0.05f) return "at once";
    if (seconds < 9.95f) return String (seconds, 1) + " s";
    const int whole = roundToInt (seconds);
    if (whole < 60) return String (whole) + " s";
    return String (whole / 60) + "m " + String (whole % 60).paddedLeft ('0', 2) + "s";
}

void Model::chooseScene (int n)
{
    if (n < 0 || n >= NUM_SCENES || n == scene) return;
    scene = n;
    notifyScenes();
}

void Model::saveScene (int n)
{
    if (n < 0 || n >= NUM_SCENES) return;
    scenes[(size_t) n] = { true, shapes };
    scene = n;
    notifyScenes();
    notifyToast ("Saved in scene " + String (n + 1) + ".");
}

void Model::emptyScene (int n)
{
    if (n < 0 || n >= NUM_SCENES || ! scenes[(size_t) n].used) return;
    scenes[(size_t) n] = {};
    notifyScenes();
    notifyToast ("Scene " + String (n + 1) + " is empty.");
}

void Model::setSceneSeconds (float seconds)
{
    sceneSeconds = jlimit (0.0f, MAX_SCENE_SECONDS, seconds);
    notifyScenes();
}

static bool samePath (const PathData& a, const PathData& b)
{
    return a.valid() && b.valid() && exactlyEqual (a.duration, b.duration) && a.t == b.t && a.x == b.x && a.y == b.y;
}

void Model::loadScene (int n)
{
    if (n < 0 || n >= NUM_SCENES) return;
    chooseScene (n);
    if (! scenes[(size_t) n].used) { notifyToast ("Scene " + String (n + 1) + " is empty: Save writes the shapes in it.", true); return; }
    sceneOn = false;
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        auto& s = shapes[(size_t) i];
        auto& g = sceneGlides[(size_t) i];
        g = {};
        g.to = scenes[(size_t) n].shapes[(size_t) i];
        auto& to = g.to;
        g.place = ! samePath (s.movePath, to.movePath);
        if (g.place) stopMovement (i);   // from where it is now
        if (to.moving()) { to.x = to.movePath.x.front(); to.y = to.movePath.y.front(); }
        for (size_t k = 0; k < 4; ++k)
        {
            g.point[k] = ! samePath (s.vertexPaths[k], to.vertexPaths[k]);
            if (g.point[k]) stopVertexPath (i, (int) k);
            if (to.vertexPaths[k].valid()) { to.quad[2 * k] = to.vertexPaths[k].x.front(); to.quad[2 * k + 1] = to.vertexPaths[k].y.front(); }
            // a point that appears comes out of the starting point, and one that goes away returns to it
            if (! to.on[k]) { to.quad[2 * k] = START_X; to.quad[2 * k + 1] = START_Y; }
            if (g.point[k] && ! s.on[k])
            {
                s.quad[2 * k] = START_X;
                s.quad[2 * k + 1] = START_Y;
                s.pointVolume[k] = 0.0f;
                s.on[k] = to.on[k];
            }
        }
        g.volume = g.fill = g.rotation = g.detune = g.chance = g.speed = g.region = true;
        // mute: its volume goes down to silence, or comes up from it
        if (s.mute && ! to.mute) { s.mute = false; s.volume = 0.0f; }
        s.reverse = to.reverse;
        s.mirror = to.mirror;
        s.start = to.start;
        g.from = g.last = s;
        pushShape (i);
    }
    sceneGoal = n;
    sceneStart = Time::getMillisecondCounterHiRes();
    sceneMs = sceneSeconds * 1000.0;
    sceneOn = true;
    sceneTimer.tick = [this] { stepScene(); };
    sceneTimer.startTimerHz (sceneSeconds > 10.0f ? 15 : 30);   // each step is small in a long one: half the drawing
    stepScene();
}

float Model::sceneProgress() const
{
    if (! sceneOn) return -1.0f;
    return sceneMs <= 0 ? 1.0f : (float) jlimit (0.0, 1.0, (Time::getMillisecondCounterHiRes() - sceneStart) / sceneMs);
}

void Model::stopScene()
{
    sceneOn = false;
    sceneTimer.stopTimer();
}

void Model::stepScene()
{
    if (! sceneOn) return;
    const float p = sceneProgress();
    const bool end = p >= 1.0f;
    const float t = end ? 1.0f : p * p * (3.0f - 2.0f * p);
    auto mix = [t, end] (float a, float b) { return end ? b : a + (b - a) * t; };
    auto same = [] (float a, float b) { return exactlyEqual (a, b); };
    if (end) stopScene();   // before anyone is told
    std::vector<std::pair<int, PathData>> start;
    std::vector<std::pair<int, int>> startPoints;
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        auto& s = shapes[(size_t) i];
        auto& g = sceneGlides[(size_t) i];
        const auto &a = g.from, &b = g.to, &was = g.last;
        // what is no longer as it was left here: the user has it
        g.place = g.place && ! s.moving() && same (s.x, was.x) && same (s.y, was.y);
        g.fill = g.fill && s.fill == was.fill;
        g.rotation = g.rotation && same (s.rotation, was.rotation);
        g.detune = g.detune && same (s.detune, was.detune);
        g.chance = g.chance && same (s.chance, was.chance);
        g.speed = g.speed && same (s.moveSpeed, was.moveSpeed);
        g.region = g.region && same (s.regionStart, was.regionStart) && same (s.regionEnd, was.regionEnd);
        if (g.volume && s.mute != was.mute) { s.volume = b.volume; g.volume = false; }   // Mute pressed: not left half way down
        g.volume = g.volume && same (s.volume, was.volume);
        for (size_t k = 0; k < 4; ++k)
            g.point[k] = g.point[k] && ! s.vertexPaths[k].valid() && s.on[k] == was.on[k] && same (s.quad[2 * k], was.quad[2 * k]) && same (s.quad[2 * k + 1], was.quad[2 * k + 1]) && same (s.pointVolume[k], was.pointVolume[k]);

        if (g.place)
        {
            s.x = mix (a.x, b.x);
            s.y = mix (a.y, b.y);
            if (end && b.moving()) start.push_back ({ i, b.movePath });
        }
        if (g.volume)
        {
            s.volume = end ? b.volume : mix (a.volume, b.mute && ! a.mute ? 0.0f : b.volume);
            if (end) s.mute = b.mute;
        }
        if (g.fill) s.fill = end ? b.fill : a.fill.interpolatedWith (b.fill, t);
        if (g.rotation)
        {
            float d = b.rotation - a.rotation;   // the short way round
            if (d > 180.0f) d -= 360.0f; else if (d < -180.0f) d += 360.0f;
            s.rotation = end ? b.rotation : wholeTurn (a.rotation + d * t);
        }
        if (g.detune) s.detune = mix (a.detune, b.detune);
        if (g.chance) s.chance = mix (a.chance, b.chance);
        if (g.speed) s.moveSpeed = mix (a.moveSpeed, b.moveSpeed);
        if (g.region) { s.regionStart = mix (a.regionStart, b.regionStart); s.regionEnd = mix (a.regionEnd, b.regionEnd); }
        for (size_t k = 0; k < 4; ++k)
        {
            if (! g.point[k]) continue;
            s.quad[2 * k] = mix (a.quad[2 * k], b.quad[2 * k]);
            s.quad[2 * k + 1] = mix (a.quad[2 * k + 1], b.quad[2 * k + 1]);
            s.pointVolume[k] = end ? b.pointVolume[k] : mix (a.pointVolume[k], b.on[k] ? b.pointVolume[k] : 0.0f);
            if (end) s.on[k] = b.on[k];
            if (end && b.vertexPaths[k].valid()) startPoints.push_back ({ i, (int) k });
        }
        g.last = s;
        pushShape (i);
    }
    for (auto& [i, k] : startPoints)
    {
        shapes[(size_t) i].vertexPaths[(size_t) k] = sceneGlides[(size_t) i].to.vertexPaths[(size_t) k];
        pool.setVertexPath (i, k, std::make_unique<PathData> (sceneGlides[(size_t) i].to.vertexPaths[(size_t) k]));
    }
    if (! start.empty()) setMovePaths (std::move (start));   // it tells them
    else notifyShapes();
    if (end) notifyScenes();
}

void Model::scenesFromJson (const var& data)
{
    scenes = {};
    scene = (int) num (data["scene"], 0, NUM_SCENES - 1, 0);
    sceneSeconds = (float) num (data["sceneSeconds"], 0, MAX_SCENE_SECONDS, DEFAULT_SCENE_SECONDS);
    if (const auto* arr = data["scenes"].getArray())
        for (int n = 0; n < std::min (NUM_SCENES, arr->size()); ++n)
            if (const auto* each = (*arr)[n].getArray(); each != nullptr && each->size() == NUM_SHAPES)
            {
                auto& sc = scenes[(size_t) n];
                sc.used = true;
                for (int i = 0; i < NUM_SHAPES; ++i) { sc.shapes[(size_t) i].index = i; shapeFromJson (sc.shapes[(size_t) i], (*each)[i]); }
            }
}

/** In a session from before, across was 0 to 2 beats, whatever the sound and its pitch. Each point goes to the place of its sound where it is heard at the same time as then. */
void Model::renewPoints()
{
    if (! std::exchange (pointsAreOld, false)) return;
    const auto p = engineParams();
    auto renew = [&] (int i, Shape& s)
    {
        const double sound = soundBeats (i, s);
        if (! (sound > 0)) return;
        double across = windowBeats (s, sound);   // in time, in beats as then
        if ((s.start == Shape::Start::Free || s.mirror) && ! s.moving()) across /= std::exp2 (ShellEngine::pitchFor (s.y, p) / 12.0);
        for (size_t k = 0; k < 4; ++k)
        {
            if (! s.on[k]) continue;
            if (auto& path = s.vertexPaths[k]; path.valid())
            {
                for (auto& x : path.x) x = (float) std::min ((double) EDIT_SIZE, x * 2.0 / across);
                s.quad[2 * k] = path.x.front();
                continue;
            }
            float x = s.quad[2 * k], y = s.quad[2 * k + 1];
            ShellEngine::turnPoint (x, y, s.rotation);
            ShellEngine::keepInside (x, y);
            double at = std::round (x / EDIT_SIZE * 8.0) / 4.0 / across;
            if (at > 1.0) at -= std::floor (at);   // later than the sound is long, it went round
            x = (float) at * EDIT_SIZE;
            ShellEngine::turnPoint (x, y, -s.rotation);
            s.quad[2 * k] = x;
            s.quad[2 * k + 1] = y;
        }
    };
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        auto& s = shapes[(size_t) i];
        renew (i, s);
        for (int k = 0; k < 4; ++k) if (s.vertexPaths[(size_t) k].valid()) pool.setVertexPath (i, k, std::make_unique<PathData> (s.vertexPaths[(size_t) k]));
        pushShape (i);
        for (auto& sc : scenes) if (sc.used) renew (i, sc.shapes[(size_t) i]);
    }
    notifyShapes();
}

// ---------------------------------------------------------------- sessions
var Model::toSessionJson (const File& bufferDir, const String& prefix, bool backgroundWrite)
{
    return sessionJson (linkSounds ({ bufferDir, prefix, backgroundWrite }));
}

static var soundLink (const String& path, const String& name)
{
    auto o = std::make_unique<DynamicObject>();
    o->setProperty ("path", path);
    o->setProperty ("name", name);
    return var (o.release());
}

Model::SoundLinks Model::linkSounds (const SoundsTo& to, StringArray* failed, Array<File>* made)
{
    SoundLinks links;
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        auto& link = links[(size_t) i];
        const auto* b = pool.bufferOf (i);
        auto& in = info[(size_t) i];
        const int len = b != nullptr ? b->len.load() : 0;
        if (const auto& next = coming[(size_t) i]; next.any())
        {
            link = next.builtIn.isNotEmpty() ? soundLink (BUILT_IN_PREFIX + next.builtIn, next.builtIn) : soundLink (next.file.getFullPathName(), next.file.getFileName());
            continue;
        }
        if (isLost (i)) { link = lost[(size_t) i].link; continue; }
        if (len <= 0) continue;
        if (bufferIsBuiltIn (i)) { link = soundLink (BUILT_IN_PREFIX + in.builtIn, in.builtIn); continue; }

        // a file with exactly its content; if there is none, a new one
        const uint32_t version = b->version.load();
        File f = bufferHasFile (i) ? in.file : File();
        if (f == File() && to.dir != File() && (version & 1u) == 0)   // odd: being recorded
        {
            auto own = [&] (const Written& w) { return w.id == b->id && w.version == version; };
            if (to.background)   // one that it has had: the sound of before an Undo, or one that could not be written
                if (const auto it = std::find_if (written.begin(), written.end(), own); it != written.end()) f = it->file;
            const bool again = f != File();
            if (! again) f = newSoundFile (to.dir, to.prefix, i);
            if (to.background)
            {
                if (! again) written.push_back ({ f, b->id, version, false });
                const bool wait = writeFailedAt != 0 && ! to.evenIfItFailed && Time::getMillisecondCounter() - writeFailedAt < 10000;   // not every second
                if (! wait && ! f.existsAsFile() && ! FilesOnTheWay::has (f)) writeLater (*b, len, f);
            }
            else if (whole::writeWav (f, b->L.data(), b->R.data(), len, b->sr)) { if (made != nullptr) made->add (f); }
            else
            {
                if (failed != nullptr) failed->add (shapeLabel (i));
                f = File();
            }
            if (f != File())
            {
                nameIfRecorded (i, b);
                in.file = f;
                in.builtIn = {};   // it may have been recorded over a sound inside the app
                in.bufferId = b->id;
                in.version = version;
            }
        }
        link = soundLink (f.getFullPathName(), f != File() ? f.getFileName() : in.name);
    }
    return links;
}

var Model::sessionJson (const SoundLinks& sounds, StateText* text) const
{
    auto r4 = [] (double v) { return std::round (v * 10000.0) / 10000.0; };
    auto root = std::make_unique<DynamicObject>();
    root->setProperty ("app", SESSION_APP_ID);
    root->setProperty ("version", SESSION_VERSION);
    root->setProperty ("savedAt", Time::getCurrentTime().toISO8601 (true));
    if (! pointsAreOld) root->setProperty ("pointsAcross", "sound");   // 0..199 is the whole sound; without it, two beats (renewPoints)

    auto settings = std::make_unique<DynamicObject>();
    settings->setProperty ("masterVolumeDb", std::round (param ("masterVolume") * 10.0f) / 10.0f);
    settings->setProperty ("bpm", std::round (param ("bpm")));
    settings->setProperty ("syncToHost", flag ("syncToHost"));
    settings->setProperty ("pitchMin", (int) std::lround (param ("pitchMin")));
    settings->setProperty ("pitchMax", (int) std::lround (param ("pitchMax")));
    settings->setProperty ("pitchGrid", kPitchGridIds[(int) pitchGridFromIndex ((int) std::lround (param ("pitchGrid")))]);
    settings->setProperty ("scale", kScales[clampScale ((int) std::lround (param ("scale")))].id);
    settings->setProperty ("pitchOn", flag ("pitchOn"));
    settings->setProperty ("limiter", flag ("limiter"));
    settings->setProperty ("smoothLoops", flag ("smoothLoops"));
    settings->setProperty ("backgroundColor", colourToHex (background));
    if (bgImage.has()) settings->setProperty ("image", imageToJson());   // linked, like the buffers (guide §3)
    settings->setProperty ("guides", guidesVisible);
    settings->setProperty ("sequenceVisible", sequenceVisible);
    if (! squareVisible) settings->setProperty ("squareVisible", false);   // shown when it says nothing
    root->setProperty ("settings", var (settings.release()));

    Array<var> arr, seq, sel;
    for (auto& s : shapes)
    {
        const int i = s.index;
        auto o = std::make_unique<DynamicObject>();
        shapeToJson (*o, s, text);

        o->setProperty ("buffer", sounds[(size_t) i]);
        arr.add (var (o.release()));

        auto so = std::make_unique<DynamicObject>();
        so->setProperty ("beats", beats[(size_t) i]);
        so->setProperty ("on", slotOn[(size_t) i]);
        seq.add (var (so.release()));
    }
    for (int i : selected) sel.add (i);
    root->setProperty ("shapes", arr);
    root->setProperty ("sequence", seq);
    if (slotBars) root->setProperty ("sequenceUnit", "bar");   // beats when it says nothing
    if (std::any_of (scenes.begin(), scenes.end(), [] (const Scene& sc) { return sc.used; }))   // not when there are none, as `mirror`
    {
        Array<var> list;   // one entry for each of the eight: null = empty
        for (auto& sc : scenes)
        {
            if (! sc.used) { list.add (var()); continue; }
            Array<var> each;
            for (auto& sh : sc.shapes)
            {
                auto o = std::make_unique<DynamicObject>();
                shapeToJson (*o, sh, text);
                o->removeProperty ("lock");   // Protect is not in them
                each.add (var (o.release()));
            }
            list.add (each);
        }
        root->setProperty ("scenes", list);
        root->setProperty ("scene", scene);
    }
    if (! exactlyEqual (sceneSeconds, DEFAULT_SCENE_SECONDS)) root->setProperty ("sceneSeconds", r4 (sceneSeconds));
    root->setProperty ("selected", sel);
    root->setProperty ("shown", shown);
    return var (root.release());
}

void Model::applyLook (const var& g, bool keepImage, const File& sessionFile)
{
    background = hexToColour (g["backgroundColor"].toString(), DEFAULT_BACKGROUND);
    if (! (keepImage && ! g.hasProperty ("image")))   // a preset without an image leaves the user's (guide §5)
        imageFromJson (g["image"], sessionFile);
    guidesVisible = g.hasProperty ("guides") ? (bool) g["guides"] : true;
    sequenceVisible = g.hasProperty ("sequenceVisible") ? (bool) g["sequenceVisible"] : true;
    squareVisible = g.hasProperty ("squareVisible") ? (bool) g["squareVisible"] : true;
}

void Model::applySettingsJson (const var& g, bool keepImage, const File& sessionFile)
{
    setParam ("masterVolume", (float) num (g["masterVolumeDb"], MIN_DB, MAX_DB, 0));
    setParam ("bpm", (float) num (g["bpm"], MIN_BPM, MAX_BPM, DEFAULT_BPM));
    setParam ("syncToHost", g["syncToHost"].isVoid() || (bool) g["syncToHost"] ? 1.0f : 0.0f);
    int lo = (int) std::lround (num (g["pitchMin"], -36, 36, -12)), hi = (int) std::lround (num (g["pitchMax"], -36, 36, 12));
    if (lo >= hi) { lo = -12; hi = 12; }
    setParam ("pitchMin", (float) lo);
    setParam ("pitchMax", (float) hi);
    int grid = 0;
    for (int i = 0; i < kNumPitchGrids; ++i) if (g["pitchGrid"].toString() == kPitchGridIds[i]) grid = i;
    setParam ("pitchGrid", (float) grid);
    int scale = kDefaultScale;
    for (int i = 0; i < kNumScales; ++i) if (g["scale"].toString() == kScales[i].id) scale = i;
    setParam ("scale", (float) scale);
    setParam ("pitchOn", g["pitchOn"].isVoid() || (bool) g["pitchOn"] ? 1.0f : 0.0f);
    setParam ("limiter", g["limiter"].isVoid() || (bool) g["limiter"] ? 1.0f : 0.0f);   // an older session: on
    setParam ("smoothLoops", g["smoothLoops"].isVoid() || (bool) g["smoothLoops"] ? 1.0f : 0.0f);
    applyLook (g, keepImage, sessionFile);
}

bool Model::applySessionJson (const var& data, const File& sessionFile)
{
    if (! data.isObject()) return false;
    if (data["app"].isString() && ! data["app"].toString().equalsIgnoreCase (SESSION_APP_ID) && ! data["app"].toString().equalsIgnoreCase (OLD_NAME)) return false;
    const auto* arr = data["shapes"].getArray();
    if (arr == nullptr) return false;
    // a preset (guide §5): its shapes have no `buffer` key (WireSampler's own sessions always write it, null when empty),
    // so every shape keeps its sound, and without `image` the background image stays
    bool preset = true;
    for (const auto& v : *arr) preset = preset && ! v.hasProperty ("buffer");
    if (restoringState) applyLook (data["settings"], preset, sessionFile);   // the parameters come from the APVTS part of the plugin state
    else applySettingsJson (data["settings"], preset, sessionFile);

    stopScene();
    if (! preset || data.hasProperty ("scenes")) scenesFromJson (data);   // a preset keeps the user's, as the sounds

    struct Load { int shape; File file; String builtIn; };
    std::vector<Load> toLoad;
    StringArray missing;
    for (auto& s : shapes)
    {
        const int i = s.index;
        const var v = i < arr->size() ? (*arr)[i] : var();
        const bool lockWas = s.lock;
        shapeFromJson (s, v);
        if (preset) s.lock = lockWas;   // Protect goes with the sound, which a preset leaves as it is
        pool.setMovePath (i, s.movePath.valid() ? std::make_unique<PathData> (s.movePath) : nullptr);
        for (int k = 0; k < 4; ++k) pool.setVertexPath (i, k, s.vertexPaths[(size_t) k].valid() ? std::make_unique<PathData> (s.vertexPaths[(size_t) k]) : nullptr);
        pushShape (i);

        // its buffer: by path, else the same name next to the session file; none in a preset: it keeps its sound
        if (! v.hasProperty ("buffer")) continue;
        const var buf = v["buffer"];
        const String path = buf["path"].toString();
        String name;
        if (path.startsWith (BUILT_IN_PREFIX))
        {
            // a sound inside the app
            name = path.substring (BUILT_IN_PREFIX.length());
            int size = 0;
            if (BinaryData::getNamedResource ((name + "_flac").toRawUTF8(), size) != nullptr) { toLoad.push_back ({ i, {}, name }); continue; }
            missing.add (name);
            loseSound (i, buf);
            continue;
        }
        File f = buf.isObject() ? ixi::SessionStore::resolveFile (buf, sessionFile, name) : File();
        if (f == File() && File::isAbsolutePath (path) && FilesOnTheWay::has (File (path))) f = File (path);
        if (f != File()) toLoad.push_back ({ i, f, {} });
        else
        {
            if (name.isNotEmpty() || path.isNotEmpty())
            {
                missing.add (name.isNotEmpty() ? name : path);
                loseSound (i, buf);
            }
            else publishBuffer (i, std::make_unique<BufferData> (0, engine.sampleRate()), {}, {});
        }
    }
    const auto* sq = data["sequence"].getArray();
    slotBars = data["sequenceUnit"].toString() == "bar";
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        const var v = sq != nullptr && i < sq->size() ? (*sq)[i] : var();
        beats[(size_t) i] = (int) num (v["beats"], MIN_BEATS, MAX_BEATS, DEFAULT_BEATS);
        slotOn[(size_t) i] = v["on"].isVoid() || (bool) v["on"];
    }
    // always one slot on and one shape unprotected, also from a file that says otherwise
    if (std::count (slotOn.begin(), slotOn.end(), true) == 0) slotOn[0] = true;
    if (std::all_of (shapes.begin(), shapes.end(), [] (const Shape& s) { return s.lock; })) { shapes[0].lock = false; pushShape (0); }
    pushSequence();
    selected.clear();
    solo = false;   // or only what was selected would be heard
    if (const auto* sel = data["selected"].getArray())
        for (const auto& v : *sel)
        {
            const int i = (int) num (v, -1, NUM_SHAPES, -1);
            if (i >= 0 && i < NUM_SHAPES) selected.insert (i);
        }
    shown = (int) num (data["shown"], 0, NUM_SHAPES - 1, 0);

    if (! preset)
    {
        ++lastLoad;
        pointsAreOld = data["pointsAcross"].toString() != "sound";
    }
    for (auto& l : toLoad)
    {
        // opening the app, the sound starts before these have been read: silence until then, not the sounds that it is born with.
        // A session opened while it plays: the ones of before go on until the new ones come
        if (restoringState) publishBuffer (l.shape, std::make_unique<BufferData> (0, engine.sampleRate()), {}, {});
        coming[(size_t) l.shape] = { l.file, l.builtIn };
    }
    if (! toLoad.empty())
    {
        ++loadingJobs;
        WeakReference<Model> weak (this);
        loader.addJob ([weak, toLoad, this, load = lastLoad]
        {
            struct Got { int shape; File file; String builtIn; std::shared_ptr<BufferData> data; String error; };
            auto got = std::make_shared<std::vector<Got>>();
            for (auto& l : toLoad)
            {
                if (auto* job = ThreadPoolJob::getCurrentThreadPoolJob(); job != nullptr && job->shouldExit()) return;   // the model is going away
                String error;
                if (l.builtIn.isEmpty()) FilesOnTheWay::waitFor (l.file);
                std::shared_ptr<BufferData> d ((l.builtIn.isNotEmpty() ? readBuiltIn (l.builtIn, error) : readFile (l.file, error)).release());
                got->push_back ({ l.shape, l.file, l.builtIn, d, error });
            }
            MessageManager::callAsync ([weak, got, load]
            {
                auto* m = weak.get();
                if (m == nullptr) return;
                --m->loadingJobs;
                if (load != m->lastLoad) return;
                StringArray bad;
                for (auto& g : *got)
                {
                    if (! m->coming[(size_t) g.shape].any()) continue;   // imported or emptied meanwhile: the user's
                    m->coming[(size_t) g.shape] = {};
                    if (g.data == nullptr)
                    {
                        const bool inside = g.builtIn.isNotEmpty();
                        bad.add (inside ? g.builtIn : g.file.getFileName());
                        m->loseSound (g.shape, inside ? soundLink (BUILT_IN_PREFIX + g.builtIn, g.builtIn) : soundLink (g.file.getFullPathName(), g.file.getFileName()));
                        continue;
                    }
                    auto b = std::make_unique<BufferData> (0, g.data->sr);   // takes the loaded samples (no copy)
                    b->capacity = g.data->capacity;
                    b->L = std::move (g.data->L);
                    b->R = std::move (g.data->R);
                    b->len = g.data->len.load();
                    b->fromState = true;
                    String name = g.builtIn.isNotEmpty() ? g.builtIn : g.file.getFileName();
                    if (name.containsIgnoreCase ("buffer") && g.file.hasFileExtension ("wav;flac")) name = "recorded";   // flac: out of an .ixisession
                    m->publishBuffer (g.shape, std::move (b), name, g.error.isEmpty() ? g.file : File(), g.builtIn);
                }
                m->renewPoints();
                m->notifyBuffers();
                if (! bad.isEmpty()) m->notifyProblem ("Could not read: " + bad.joinIntoString (", ") + ".");
            });
        });
    }
    if (toLoad.empty()) renewPoints();
    notifyShapes();
    notifySequence();
    notifySelection();
    notifySettings();
    notifySampling();
    notifyScenes();
    String note;
    if (! toLoad.empty()) note << "loading " << (int) toLoad.size() << " buffer" << (toLoad.size() == 1 ? "" : "s");
    if (! missing.isEmpty()) note << (note.isEmpty() ? "" : DOT) << "missing: " << missing.joinIntoString (", ");
    if (missingImage.isNotEmpty()) note << (note.isEmpty() ? "" : DOT) << "background image not found: " << missingImage;
    if (restoringState && (! missing.isEmpty() || missingImage.isNotEmpty()))
    {
        // a project, or the app as it was: nobody has asked for it, so it says it by itself. The links stay in it
        StringArray all;
        if (! missing.isEmpty()) all.add ((missing.size() == 1 ? "Sound not found: " : "Sounds not found: ") + missing.joinIntoString (", ") + ".");
        if (missingImage.isNotEmpty()) all.add ("Background image not found: \"" + missingImage + "\".");
        notifyProblem (all.joinIntoString (" "));
    }
    lastSessionNote = note;
    lastSessionMisses = ! missing.isEmpty() || missingImage.isNotEmpty();
    return true;
}

String Model::saveSessionTo (const File& target)
{
    const File f = target.hasFileExtension ("json") ? target : target.getSiblingFile (target.getFileName() + ".json");   // "live 1.2" and "live 1.3" are two sessions
    const var old = f.existsAsFile() ? JSON::parse (f) : var();
    // buffers that only exist in memory go next to the session: <session>-buffer<n>-<date>-<time>.wav, each recording in a file of its own
    const String prefix = f.getFileNameWithoutExtension() + "-";
    const auto before = info;
    // buffers kept only in the plugin state's folder are written next to the session too
    for (auto& in : info)
        if (inStateFolder (in.file)) in.file = File();
    StringArray failed;
    Array<File> made;
    const auto data = sessionJson (linkSounds ({ f.getParentDirectory(), prefix }, &failed, &made));
    store.messageIsError = ! failed.isEmpty() || ! whole::writeText (f, JSON::toString (data));
    if (store.messageIsError)
    {
        // the session that was there stays as it was, and nothing of this one beside it
        for (auto& wav : made) wav.deleteFile();
        info = before;
        return "Not saved: " + (failed.isEmpty() ? "\"" + f.getFileName() + "\"" : "the sound of " + failed.joinIntoString (", "))
               + " could not be written in " + f.getParentDirectory().getFullPathName() + ". Is the disk full?";
    }
    int beside = 0;
    for (int i = 0; i < NUM_SHAPES; ++i)
        if (info[(size_t) i].file.getFileName().startsWith (prefix) && info[(size_t) i].file.getParentDirectory() == f.getParentDirectory()) ++beside;
    {
        const ScopedLock sl (store.lock);
        store.sessions[f.getFileName()] = { f, data };
        store.selected = f.getFileName();
    }
    notifySessions();
    const int gone = isStandalone() ? tidySession (f, old, data) : 0;
    return "Saved \"" + f.getFileName() + "\"" + (beside > 0 ? DOT + String (beside) + " buffer" + (beside == 1 ? "" : "s") + " as WAV next to it" : String())
           + (gone > 0 ? DOT + String (gone) + " replaced recording" + (gone == 1 ? "" : "s") + " to the trash" : String()) + ".";
}

String Model::selectSession (int index)
{
    lastSessionNote = {};
    lastSessionMisses = false;
    String msg = store.select (index);
    if (lastSessionMisses) store.messageIsError = true;   // a buffer not found (the note below names it)
    if (lastSessionNote.isNotEmpty()) msg = msg.upToLastOccurrenceOf (".", false, false) + DOT + lastSessionNote + ".";
    bool preset = false;
    {
        const ScopedLock sl (store.lock);
        const auto it = store.sessions.find (store.keyAt (index));
        preset = it != store.sessions.end() && it->second.preset && store.selected == it->first;
    }
    if (preset)
    {
        // the guide's words for a preset (§5)
        msg = "Preset \"" + ixi::SessionStore::niceName (store.keyAt (index)) + "\" loaded.";
        bool anySound = false;
        for (int i = 0; i < NUM_SHAPES; ++i) anySound = anySound || bufferSeconds (i) > 0;
        if (! anySound) msg << " Load a sample to hear it.";
    }
    notifySessions();
    return msg;
}

void Model::newSession()
{
    // empty buffers, shapes at random places without points, default settings (as the original's start)
    const bool wasPlaying = flag ("play");
    for (const auto& d : PARAMS)
        if (auto* p = apvts.getParameter (d.id); p != nullptr && String (d.id) != "play")
        { p->beginChangeGesture(); p->setValueNotifyingHost (p->getDefaultValue()); p->endChangeGesture(); }
    setParam ("play", wasPlaying ? 1.0f : 0.0f);
    ++lastLoad;
    pointsAreOld = false;
    stopScene();
    scenesFromJson ({});
    resetShapes (true);
    slotBars = false;
    for (int i = 0; i < NUM_SHAPES; ++i)
    {
        beats[(size_t) i] = DEFAULT_BEATS;
        slotOn[(size_t) i] = true;
        publishBuffer (i, std::make_unique<BufferData> (0, engine.sampleRate()), {}, {});
    }
    pushSequence();
    selected.clear();
    solo = false;   // or only what was selected would be heard
    shown = 0;
    background = DEFAULT_BACKGROUND;
    ++imageRequest;
    bgImage = {};   // as the background colour (guide)
    guidesVisible = true;
    sequenceVisible = true;
    squareVisible = true;
    {
        const ScopedLock sl (store.lock);
        store.selected = {};
    }
    notifyShapes();
    notifySequence();
    notifyBuffers();
    notifySelection();
    notifySettings();
    notifySessions();
    notifySampling();
    notifyScenes();
    notifyToast ("New session: empty buffers, shapes at random places, default settings.");
}

void Model::resetToDefault()
{
    const bool wasPlaying = flag ("play"), wasSampling = flag ("sampling");
    for (const auto& d : PARAMS)
        if (auto* p = apvts.getParameter (d.id)) { p->beginChangeGesture(); p->setValueNotifyingHost (p->getDefaultValue()); p->endChangeGesture(); }
    setParam ("play", wasPlaying ? 1.0f : 0.0f);
    setParam ("sampling", wasSampling ? 1.0f : 0.0f);
    background = DEFAULT_BACKGROUND;
    ++imageRequest;
    bgImage = {};
    guidesVisible = true;
    sequenceVisible = true;
    squareVisible = true;
    cardOrder.clear();
    squareAt = OWN_PLACE;
    shapeOpen = scenesOpen = true;
    setSceneSeconds (DEFAULT_SCENE_SECONDS);
    sessionsOpen = settingsOpen = false;
    notifySettings();
    notifyShapes();
    setSolo (false);
    notifyToast ("Reset to default: every setting (shapes, buffers and sessions kept).");
}

// ---------------------------------------------------------------- plugin state
ValueTree Model::toValueTree (StateText& text, bool forHost)
{
    ValueTree v ("MODEL");
    // buffers that only exist in memory are written in the background to Music/WireSampler/state/<instance>/buffer<n>-<date>-<time>.wav
    const auto sounds = linkSounds ({ ownStateFolder(), {}, true, forHost });
    stateFiles.clear();
    for (auto& link : sounds) if (link.isObject()) stateFiles.add (link["path"].toString());
    v.setProperty ("session", JSON::toString (sessionJson (sounds, &text), true), nullptr);   // the image linked, no data
    // the SAMPLING card's settings are plugin state, not session data (guide)
    v.setProperty ("recSource", kRecSourceIds[(int) recSource()], nullptr);
    for (int i = 0; i < kNumRecSources; ++i) v.setProperty (String ("recGainDb_") + kRecSourceIds[i], recGainDb ((RecSource) i), nullptr);
    v.setProperty ("sessionsOpen", sessionsOpen ? 1 : 0, nullptr);   // the folding cards (UI state, not session data)
    v.setProperty ("settingsOpen", settingsOpen ? 1 : 0, nullptr);
    v.setProperty ("shapeOpen", shapeOpen ? 1 : 0, nullptr);
    v.setProperty ("scenesOpen", scenesOpen ? 1 : 0, nullptr);
    if (squareAt.x >= 0)
    {
        v.setProperty ("pointsWindowX", squareAt.x, nullptr);
        v.setProperty ("pointsWindowY", squareAt.y, nullptr);
    }
    if (! cardOrder.isEmpty()) v.setProperty ("cardOrder", cardOrder.joinIntoString (","), nullptr);
    text.sessions (store, v);
    return v;
}

void Model::fromValueTree (const ValueTree& v)
{
    if (! v.hasType ("MODEL")) return;
    for (int i = 0; i < kNumRecSources; ++i)
        if (v.getProperty ("recSource").toString() == kRecSourceIds[i]) setRecSource ((RecSource) i);
    for (int i = 0; i < kNumRecSources; ++i)
        setRecGainDb ((RecSource) i, (float) stateNum (v.getProperty (String ("recGainDb_") + kRecSourceIds[i], kRecGainDefaultDb[i]),
                                                  kRecGainMinDb, kRecGainMaxDb, kRecGainDefaultDb[i]));
    sessionsOpen = stateNum (v.getProperty ("sessionsOpen", 0), 0, 1, 0) >= 0.5;
    settingsOpen = stateNum (v.getProperty ("settingsOpen", 0), 0, 1, 0) >= 0.5;
    shapeOpen = stateNum (v.getProperty ("shapeOpen", 1), 0, 1, 1) >= 0.5;
    scenesOpen = stateNum (v.getProperty ("scenesOpen", 1), 0, 1, 1) >= 0.5;
    squareAt = OWN_PLACE;
    if (v.hasProperty ("pointsWindowX"))
        squareAt = { (float) stateNum (v["pointsWindowX"], 0, 1, 0), (float) stateNum (v["pointsWindowY"], 0, 1, 0) };
    cardOrder = StringArray::fromTokens (v.getProperty ("cardOrder").toString(), ",", {});
    store.fromState (v);
    notifySessions();
    const var data = JSON::parse (v.getProperty ("session").toString());
    if (data.isObject() && data["shapes"].isArray())
    {
        restoringState = true;
        if (applySessionJson (data, {})) tidyWhenLoaded = isStandalone();   // only with a state that has been understood
        restoringState = false;
    }
}

} // namespace shell
