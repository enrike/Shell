// WireSampler — model (message thread): the eight shapes, the sequence, the buffers, the selection, sessions and the
// bridge to the engine. Lives in the AudioProcessor, so it survives closing the editor (docs/DESIGN.md §4).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ixi/look/BackImage.h"
#include <JuceHeader.h>

#include <set>

#include "dsp/ShellEngine.h"
#include "ixi/session/SessionStore.h"
#include "StateText.h"

namespace shell
{

// ---------------------------------------------------------------- parameters (automatable, APVTS)
struct ParamDef
{
    const char* id;
    const char* name;
    float min, max, def, step;
    const char* unit;
    enum Kind { Float, Int, Bool, Choice } kind;
};

inline constexpr ParamDef PARAMS[] = {
    { "play",         "Play",            0.0f,    1.0f,    0.0f,   1.0f, "",    ParamDef::Bool },
    { "sampling",     "Sampling",        0.0f,    1.0f,    0.0f,   1.0f, "",    ParamDef::Bool },
    { "masterVolume", "Master Volume",   MIN_DB,  MAX_DB,  0.0f,   0.1f, "dB",  ParamDef::Float },
    { "bpm",          "BPM",             MIN_BPM, MAX_BPM, DEFAULT_BPM, 1.0f, "bpm", ParamDef::Float },
    { "syncToHost",   "Sync to Host",    0.0f,    1.0f,    1.0f,   1.0f, "",    ParamDef::Bool },
    { "pitchMin",     "Pitch Range Min", -36.0f,  36.0f,   -12.0f, 1.0f, "st",  ParamDef::Int },
    { "pitchMax",     "Pitch Range Max", -36.0f,  36.0f,   12.0f,  1.0f, "st",  ParamDef::Int },
    { "pitchGrid",    "Pitch Grid",      0.0f,    (float) (kNumPitchGrids - 1), 0.0f, 1.0f, "", ParamDef::Choice },
    { "scale",        "Scale",           0.0f,    (float) (kNumScales - 1), (float) kDefaultScale, 1.0f, "", ParamDef::Choice },
    { "pitchOn",      "Pitch",           0.0f,    1.0f,    1.0f,   1.0f, "",    ParamDef::Bool },
    { "limiter",      "Limiter",         0.0f,    1.0f,    1.0f,   1.0f, "",    ParamDef::Bool },
    { "overdub",      "Overdub",         0.0f,    1.0f,    0.0f,   1.0f, "",    ParamDef::Bool },
    { "smoothLoops",  "Smooth Loops",    0.0f,    1.0f,    1.0f,   1.0f, "",    ParamDef::Bool },
};

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
juce::StringArray choiceNames (const char* paramId);

// ---------------------------------------------------------------- constants
inline const juce::Colour DEFAULT_BACKGROUND { 0xffffffff };   // the original's white stage
/** The original's shape colours: black, red, green, blue, grey, orange, sea green, violet. */
inline const juce::Colour SHAPE_COLOURS[NUM_SHAPES] = {
    juce::Colour (0xff000000), juce::Colour (0xffff0000), juce::Colour (0xff00ff00), juce::Colour (0xff0000ff),
    juce::Colour (0xff505050), juce::Colour (0xffdc8c50), juce::Colour (0xff50dc8c), juce::Colour (0xff8c50dc) };
/** A shape's colour on the field: on a dark field the black and grey shapes are drawn light, or they would vanish. */
inline juce::Colour shapeColourOn (int i, bool darkField)
{
    if (! darkField || (i != 0 && i != 4)) return SHAPE_COLOURS[i];
    return i == 0 ? juce::Colour (0xfff2f2f2) : juce::Colour (0xffa8a8a8);
}
inline constexpr const char* SHAPE_COLOUR_NAMES[NUM_SHAPES] = { "black", "red", "green", "blue", "grey", "orange", "sea green", "violet" };
constexpr int NUM_PEAKS = 240;
constexpr double MAX_IMPORT_S = 120.0;   // longer files are cut (memory: every buffer is kept in RAM)

juce::String formatDb (float db);
juce::String formatPitch (double st);
juce::String formatSeconds (double s);

struct Shape
{
    int index = 0;                      // 0..7: buffer, slot and colour
    float x = 0.5f, y = 0.5f;           // 0..1: left -> right (pan), bottom -> top (pitch)
    float volume = DEFAULT_VOLUME;      // 0..1, drawn as the shape's size (gain = volume³)
    juce::Colour fill { 0x00000000 };   // the polygon's inside: lightness -> tone, saturation -> drive, scaled by alpha
    float rotation = 0.0f;              // degrees, MIN_ROTATION..MAX_ROTATION: its points, turned (pointsOf)
    float chance = 1.0f;                // how many of the passes of each point sound, at random
    float detune = 0.0f;                // random detune, +/- semitones (up to DETUNE_MAX_ST), new at every pass of the loop
    float moveSpeed = 1.0f;             // 0..MAX_MOVE_SPEED: how fast its movements replay (field and vertices)
    // its points (0 to 4), copies of the loop: x1 y1 .. x4 y4 in the edit square, before the rotation; which there are (their numbers and colours stay when others go); their volumes
    std::array<float, 8> quad { START_X, START_Y, START_X, START_Y, START_X, START_Y, START_X, START_Y };
    std::array<bool, 4> on {};
    std::array<float, 4> pointVolume { 1, 1, 1, 1 };
    int freePoint() const { for (int k = 0; k < 4; ++k) if (! on[(size_t) k]) return k; return -1; }
    bool mute = false, reverse = false, mirror = false, lock = false;   // reverse, mirror (there and back): one at most
    enum class Way { Forward, Back, Mirror };
    Way way() const { return mirror ? Way::Mirror : reverse ? Way::Back : Way::Forward; }
    enum class Start { Free, Beat, Bar };
    Start start = Start::Free;          // when each pass of the loop begins: as the one before ends, or on a beat or a bar (silence until then)
    float regionStart = 0.0f, regionEnd = 1.0f;
    PathData movePath;                  // empty = still
    std::array<PathData, 4> vertexPaths;
    std::array<PathData, 4> stoppedVertexPaths;   // the last stopped one, for the vertex menu's Start (not saved)
    bool moving() const { return movePath.valid(); }
    bool vertexMoving() const { for (auto& p : vertexPaths) if (p.valid()) return true; return false; }
};

/** What the model knows about a shape's buffer: its name and the file that holds exactly this content. */
struct BufferInfo
{
    juce::String name;                  // file name, "recorded", "copy of 3"...
    juce::File file;                    // a file with this content (imported, loaded or written), if `bufferId` / `version` still match
    juce::String builtIn;               // or a sound inside the app ("newset0_3"), under the same condition
    uint64_t bufferId = 0;              // BufferData::id (0 = none)
    juce::String nameBefore;            // of the sound that a recording has replaced (Undo), and its id
    uint64_t idBefore = 0;
    uint32_t version = 0;
    int peaksKey = 0;
    std::vector<float> peaks;
    uint64_t peaksId = 0;
    uint32_t peaksVersion = 0xffffffffu;
};

constexpr int NUM_SCENES = 8;
constexpr float MAX_SCENE_SECONDS = 300.0f, DEFAULT_SCENE_SECONDS = 2.0f;
juce::String formatSceneTime (float seconds);   // "at once", "2.5 s", "45 s", "2m 30s"

class Model : private juce::Timer
{
public:
    Model (ShellEngine& engine, juce::AudioProcessorValueTreeState& apvts);
    ~Model() override;

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void shapesChanged() {}         // moved, quad, mute, reverse, lock, region, paths
        virtual void selectionChanged() {}
        virtual void sequenceChanged() {}       // slots
        virtual void buffersChanged() {}        // a buffer was imported, copied, cleared, loaded or recorded
        virtual void settingsChanged() {}
        virtual void sessionsChanged() {}
        virtual void samplingChanged() {}       // source, Gain
        virtual void scenesChanged() {}         // one written or emptied, another chosen, the time
        virtual void toast (const juce::String&, bool /*isError*/) {}
    };
    void addListener (Listener* l) { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    // ---- data ----
    std::array<Shape, NUM_SHAPES> shapes;
    std::array<int, NUM_SHAPES> beats {};    // slot lengths, in beats or in bars
    bool slotBars = false;                   // the slots count bars of BEATS_PER_BAR (owner)
    int slotUnit() const { return slotBars ? BEATS_PER_BAR : 1; }
    std::array<bool, NUM_SHAPES> slotOn {};
    std::array<BufferInfo, NUM_SHAPES> info;
    std::set<int> selected;
    bool solo = false;                       // only the shapes in soloed are heard (all of them when it is empty). Never saved
    std::set<int> soloed;                    // the last ones selected since Isolate (`solo`) went on: clearing the selection changes nothing (owner)
    int shown = 0;                           // the shape in the SHAPE card (the last one clicked)
    juce::Colour background = DEFAULT_BACKGROUND;
    /** The background image (guide §3, SETTINGS): a score, a graphic score, a map or a photo to play over. Only seen,
        never heard. Sessions link it (path and name, like the samples); older ones carry a copy (`data`). */
    struct BackgroundImage
    {
        juce::String name, path;    // linked; the path stays when the file is not there
        juce::String data;          // a session saved with the copy inside (data URL, no path): kept as it was
        juce::String id;            // which picture (link and date of the file, or hash of the copy); empty = none
        juce::Image image;          // what is seen: invalid while it is read, or when it was not found
        float amount = ixi::BackImage::kDefaultAmount;   // mixed with the background colour, 0..1
        float brightness = 1.0f, cover = 1.0f;           // of the picture, for the ink on top (BackImage::Picture)
        bool crop = false;          // Fit: Stretch (false) | Crop
        bool valid() const { return image.isValid(); }
        bool has() const { return id.isNotEmpty(); }     // set, even if not found (the row shows its name and x)
    } bgImage;
    static constexpr float kDefaultImageAmount = ixi::BackImage::kDefaultAmount;
    static bool isImageFile (const juce::File& f) { return ! f.isDirectory() && f.hasFileExtension (ixi::BackImage::kExtensions); }
    /** Reads it on the loader's thread; a toast when it cannot be read (the image there was stays). */
    void loadBackgroundImage (const juce::File&);
    void clearBackgroundImage();
    void setBackgroundImageAmount (float);
    void setBackgroundImageCrop (bool);
    bool isLoadingImage() const { return imageJobs > 0; }
    /** The field reads as dark (the colour and the image together): light ink on it. */
    bool isFieldDark() const;
    bool guidesVisible = true;
    bool editPaths = false;                 // Edit Paths (E): the paths of the selected shapes, with points to drag; not saved
    bool squareVisible = true;               // Hide Square (Q): the window with the shown shape's square, over the field
    bool sequenceVisible = true;             // Hide Sequence (S): the bar is neither drawn nor clickable
    /** The folding cards (guide §3): open or closed, kept in the plugin state, not in sessions. SAMPLING never folds;
        SETTINGS starts closed in WireSampler (owner, 2026-12-24: the panel fits at 1280 x 960 with the background image rows). */
    bool sessionsOpen = false, settingsOpen = false, shapeOpen = true, scenesOpen = true;
    static constexpr juce::Point<float> OWN_PLACE { -1.0f, -1.0f };
    juce::Point<float> squareAt = OWN_PLACE; // where the user has put the points' window, 0..1 of the room in the field (plugin state)
    struct NoteGlide { float given = -1.0f, from = 0.0f, to = 0.0f; double start = 0.0; };
    mutable std::array<NoteGlide, NUM_SHAPES> glides;   // message thread; looked at when a shape's place is asked for, so that a host's automation of the grid counts too
    juce::StringArray cardOrder;             // the panel's cards as the user put them (plugin state); empty = the app's order

    Shape* getShape (int i) { return i >= 0 && i < NUM_SHAPES ? &shapes[(size_t) i] : nullptr; }

    // ---- parameters ----
    float param (const char* id) const;
    bool flag (const char* id) const { return param (id) >= 0.5f; }
    void setParam (const char* id, float value);   // with a gesture, as a user edit
    void toggleParam (const char* id) { setParam (id, flag (id) ? 0.0f : 1.0f); }
    Params engineParams() const;                   // for ShellEngine::pitchFor
    double pitchOf (float y) const;                // semitones a shape there plays (grid applied)
    float snapY (float y, int centsStep = 10) const;   // where a dragged shape sticks for the pitch grid
    float bpmNow() const;                          // the tempo in use (the host's when synced)

    // ---- shapes ----
    juce::Point<float> positionOf (int i) const;   // where it is seen now (on its path: where the engine moved it; still: at its note)
    /** A still shape is seen at the height of the note that it plays (Grid: Scale, Harmonic), and goes there in NOTE_GLIDE_MS when the note changes. `Shape::y` stays the height that the user
        gave, which is what the engine and the sessions have: trying scales does not carry a shape away, and without a grid it is back. */
    static constexpr double NOTE_GLIDE_MS = 150.0;
    float noteHeight (float y) const;              // of the note that a shape given that height plays; without such a grid, the height itself
    bool gliding() const;                          // one is on its way to its note
    double pitchOfShape (int i) const;             // semitones it plays now (not those it passes on its way)
    std::array<float, 8> quadOf (int i) const;     // its quad now (with vertex paths: as the engine moves it)
    /** And where they are, as the shape is turned: what is seen and heard. */
    std::array<float, 8> pointsOf (int i) const 
    {
        auto q = turned (quadOf (i), shapes[(size_t) i].rotation);
        for (size_t k = 0; k < 4; ++k) ShellEngine::keepInside (q[2 * k], q[2 * k + 1]);
        return q;
    }
    static std::array<float, 8> turned (std::array<float, 8> quad, float degrees);
    void setSolo (bool on);
    /** Not muted, and not left out by Solo. */
    bool heard (int i) const { return ! shapes[(size_t) i].mute && (! solo || soloed.empty() || soloed.count (i) > 0); }
    void selectOnly (int i);
    void toggleSelected (int i);
    void setSelection (std::set<int> indices);
    void selectAll();
    void clearSelection();
    void show (int i);
    /** To where they are to be seen; `given`: these are the heights that the user gave, before the grid (Esc puts them back). */
    void moveShapes (const std::vector<std::pair<int, juce::Point<float>>>& positions, bool given = false);
    void nudgeSelected (float dx, float dy);       // normalised, clamped to the field
    void setPoints (int i, const std::array<float, 8>& q, const std::array<bool, 4>& on);
    void movePoint (int i, int k, float x, float y, bool onBeats = true);   // across, to the nearest place of the beat; to a place of the window, its shape turned or not; makes it if there is none
    void removePoint (int i, int k);                   // with its movement
    void removePoints (int i);                         // the loop alone
    void randomPoints (int i);
    void randomFill (int i);                           // a colour and an opacity that are heard
    void setPointVolume (int i, int k, float volume);  // 0..1
    /** The points of a square with its vertices pulled in from their corners (sessions from before the points): the ones that were in theirs, none. */
    static std::array<bool, 4> pulledIn (const std::array<float, 8>& square);
    void setMute (int i, bool on);
    void setWay (int i, Shape::Way w);
    void setLoopStart (int i, Shape::Start s);
    void setReverse (int i, bool on) { setWay (i, on ? Shape::Way::Back : Shape::Way::Forward); }
    void setLock (int i, bool on) { setLocks ({ i }, on); }
    /** Protect in the UI: sampling skips these shapes. One always stays without it, or sampling would have nowhere to go: false (and a toast) if not. */
    bool setLocks (const std::set<int>& targets, bool on);
    void setVolume (int i, float volume);              // 0..1
    float volumeOf (int i) const { return shapes[(size_t) i].volume; }
    /** How long its sound is in beats, at its own pitch: the region; 0 = none. */
    double soundBeats (int i) const { return soundBeats (i, shapes[(size_t) i]); }
    double soundBeats (int i, const Shape& s) const;   // with the region that s says (a scene's)
    /** What the points' window measures, in beats, and the places across are parts of: the sound (Free, and with Mirror, that goes there and back over it), or a whole repetition
        with its silence (Beat, Bar). 0 = no sound. */
    double windowBeats (int i) const { return windowBeats (shapes[(size_t) i], soundBeats (i)); }
    static double windowBeats (const Shape& s, double sound);
    float passPosOf (int i) const { return engine.status.passPos[(size_t) i].load (std::memory_order_relaxed); }   // where its loop is in that window, 0..1; -1: nowhere
    /** What vertex k's copy is now, "+7 st  1/2 beat"; "off" if there is no such point. */
    juce::String copyText (int i, int k) const;
    void setFill (int i, juce::Colour c);              // transparent = no fill
    void setRotation (int i, float degrees);           // past an end it goes on round: -60 is 300
    static float wholeTurn (float degrees) { return degrees < MIN_ROTATION || degrees > MAX_ROTATION ? degrees - 360.0f * std::floor (degrees / 360.0f) : degrees; }
    void setChance (int i, float v);                   // 0..1: how many of the passes of its points sound
    void setDetune (int i, float semitones);           // clamped to 0..DETUNE_MAX_ST
    void setMoveSpeed (int i, float speed);            // clamped to 0..MAX_MOVE_SPEED
    float rotationOf (int i) const { return shapes[(size_t) i].rotation; }
    /** The targets of an edit in the SHAPE card or the wheel over shape i: every selected shape when i is one of them. */
    std::set<int> targetsFor (int i) const { return selected.count (i) > 0 ? selected : std::set<int> { i }; }
    /** What the SHAPE card acts on (guide §3): the selected shapes, or all eight when none is selected. */
    std::set<int> cardTargets() const
    {
        if (! selected.empty()) return selected;
        std::set<int> all;
        for (int k = 0; k < NUM_SHAPES; ++k) all.insert (k);
        return all;
    }
    /** The card acts on every shape (none selected, or all of them): its badge says ALL SHAPES in amber. */
    bool cardActsOnAll() const { return selected.empty() || (int) selected.size() == NUM_SHAPES; }
    void setRegion (int i, float start, float end);
    void snapToPitch0 (int i);
    void randomPlaces();
    void setMovePath (int i, PathData p);
    void changeMovePath (int i, PathData p);   // edited while it plays: it goes on from where it is
    void setMovePaths (std::vector<std::pair<int, PathData>> group);   // they start together
    void stopMovement (int i);                     // stays where it is now
    void setVertexPath (int i, int vertex, PathData p);
    void stopVertexPaths (int i);
    void stopVertexPath (int i, int vertex);
    /** Starts the vertex's stopped path again (the vertex menu's Start). */
    void startVertexPath (int i, int vertex);
    void stopAllPaths();
    void pushShape (int i);                        // writes the engine table

    // ---- sequence ----
    void setBeats (int slot, int b);
    void setSlotBars (bool bars);
    void setSlotOn (int slot, bool on);

    // ---- play and sampling ----
    static constexpr int START = 4;                // for pointStarts: the starting point, which is the loop itself
    uint32_t pointStarts (int shape, int point) const { return point == START ? engine.status.loopStarts[(size_t) shape].load (std::memory_order_relaxed) : engine.status.pointStarts[(size_t) shape][(size_t) point].load (std::memory_order_relaxed); }   // each time it begins to sound
    bool isPlaying() const;                        // as the engine plays (the host's transport when synced)
    void setPlaying (bool on);                     // Stop also stops sampling
    void togglePlay() { setPlaying (! flag ("play")); }
    std::atomic<int> recordingCut { 0 };   // set by prepareToPlay: another sample rate ended Rec WAV (1) or a slot (2)
    float takeReductionDb() { return engine.takeReductionDb(); }   // the limiter; read by the panel only
    void pressPlay();   // the Play / Stop button, Space and the field menu: synced to the host, only a toast
    bool isSampling() const { return flag ("sampling"); }
    void setSampling (bool on);                    // on: Play on too
    void toggleSampling() { setSampling (! isSampling()); }
    RecSource recSource() const { return (RecSource) source.load(); }
    void setRecSource (RecSource s);
    std::atomic<int> source { (int) RecSource::Input12 };
    /** SAMPLING's Gain, one per source (dB, kRecGainMinDb..kRecGainMaxDb, 0.1 steps; defaults kRecGainDefaultDb). */
    float recGainDb (RecSource s) const { return recGains[(size_t) juce::jlimit (0, kNumRecSources - 1, (int) s)].load(); }
    float recGainDb() const { return recGainDb (recSource()); }
    void setRecGainDb (RecSource s, float db);
    std::array<std::atomic<float>, kNumRecSources> recGains { { { kRecGainDefaultDb[0] }, { kRecGainDefaultDb[1] }, { kRecGainDefaultDb[2] },
                                                                { kRecGainDefaultDb[3] }, { kRecGainDefaultDb[4] } } };
    std::atomic<int> numInputs { 2 };              // set by the processor

    // ---- engine read-back (UI) ----
    void readScope (int i, float* dst, int n) const { engine.readScope (i, dst, n); }   // what the shape sounds like now
    float levelOf (int i) const { return engine.status.level[(size_t) i].load (std::memory_order_relaxed); }
    float playPosOf (int i) const { return engine.status.playPos[(size_t) i].load (std::memory_order_relaxed); }
    SamplerState samplerState() const { return (SamplerState) engine.status.samplerState.load(); }
    int recSlot() const { return engine.status.recSlot.load(); }
    int recFrom (int i) const { return engine.status.recFrom[(size_t) i].load(); }   // the slot whose recording shape i got last
    float recProgress() const { return engine.status.recProgress.load(); }
    int recBeats() const { return engine.status.recBeats.load(); }             // how many beats it records
    double beatNow() const { return engine.status.beat.load(); }              // the position in beats, while it plays
    int lastRecorded() const { return engine.status.lastRecorded.load(); }
    uint32_t placed (int i) const { return engine.status.placed[(size_t) i].load(); }   // +1 each time it gets a recording
    void takePeaks (float& l, float& r);
    void takeInputPeaks (float& l, float& r);
    double bufferSeconds (int i) const;            // 0 = empty
    uint64_t bufferId (int i) const { const auto* b = pool.bufferOf (i); return b != nullptr ? b->id : 0; }
    /** The last recording goes, and the shape has the sound of before again; then the one before it, in another shape (one for each). */
    void undoRecording();
    bool canUndo() const { return ! recordedIn.empty(); }
    void lookAtRecordings();                       // what the audio thread has recorded meanwhile (the timer does it)
    const std::vector<float>& peaksOf (int i);     // for the Region editor (updated while it records)

    // ---- buffers ----
    void importInto (std::set<int> targets, const juce::File& file);
    /** A shape's sound (its buffer, region and reverse; not its place, volume or pitch) into other shapes, with a
        toast (guide §3). */
    void copySound (int from, std::set<int> to);
    /** Copy all (guide §3): the sound and what makes it, without the place on the field nor its movement (the two shapes
        would lie on top of each other): volume, fill, rotation, the vertices and their movements. The other one
        keeps its place, colour, mute, lock and selection. From an empty shape: all but the sound. */
    void copyAll (int from, std::set<int> to);
    void copySound (int from, int to) { copySound (from, std::set<int> { to }); }
    /** Who gets the sound of a right-button drag from `from` dropped on `over` (guide §3): a selected shape = the
        whole selection but the source; another shape = it alone; empty space or the source = nobody. */
    std::set<int> soundTargets (int from, int over) const;
    void clearAllBuffers();
    void clearSound (const std::set<int>& targets);   // empties their buffers; the rest of each shape stays
    bool anySound (const std::set<int>& targets) const;
    bool bufferIsBuiltIn (int i) const;            // its sound is one of those inside the app, not recorded over
    bool isLoading() const { return loadingJobs > 0; }

    // ---- scenes ----
    /** How the eight shapes are: place, points, volume, mute, colour, region, movements... Not their sounds, nor Protect, which is about sampling. */
    struct Scene { bool used = false; std::array<Shape, NUM_SHAPES> shapes; };
    std::array<Scene, NUM_SCENES> scenes;          // in the sessions
    int scene = 0;                                 // the one chosen, that Load and Save act on
    float sceneSeconds = DEFAULT_SCENE_SECONDS;    // how long the shapes take to get there; 0 = at once
    void chooseScene (int n);
    void saveScene (int n);                        // writes how the shapes are now over it
    void emptyScene (int n);
    void setSceneSeconds (float seconds);
    /** The shapes go to scene n in sceneSeconds. What moves the same way in it goes on moving; the other movements stop now, and the scene's start together at the end.
        What the user changes on the way stays as the user puts it. */
    void loadScene (int n);
    /** 0..1 while the shapes are on their way; < 0: they are not. */
    float sceneProgress() const;
    int sceneBound() const { return sceneGoal; }   // for which
    void stepScene();                              // the timer does it, 30 times a second, or 15 in the long ones

    // ---- sessions (ixi::SessionStore) and plugin state ----
    ixi::SessionStore store { "WireSampler" };
    juce::var toSessionJson (const juce::File& bufferDir = {}, const juce::String& bufferPrefix = {}, bool background = false);
    bool applySessionJson (const juce::var& data, const juce::File& sessionFile);
    juce::String saveSessionTo (const juce::File& f);   // writes the buffers next to it; returns the toast message
    juce::String selectSession (int index);
    juce::String lastSessionNote;
    bool lastSessionMisses = false;   // the last session applied had buffers (or its image) that were not found
    juce::String missingImage;       // the background image of the last session applied, when not found
    int imageRequest = 0, imageJobs = 0;   // only the last image asked for is shown
    void readImage (std::function<ixi::BackImage::Picture()> read, std::function<void (ixi::BackImage::Picture)> done);
    void setImage (const ixi::BackImage::Picture&);
    void imageFromJson (const juce::var&, const juce::File& sessionFile);
    juce::var imageToJson() const;
    void newSession();
    void resetToDefault();
    juce::ValueTree toValueTree (StateText& text, bool forHost);   // its long pieces are in `text`
    /** The recordings that the last state written names: files that only WireSampler knows of until it is given to someone. */
    const juce::StringArray& filesInState() const { return stateFiles; }
    void keepFiles (const juce::StringArray& given);    // in a state that the host has: never deleted from here on
    void dropFiles (const juce::StringArray& named);    // the recordings written and replaced since, that nobody has been given; not those named
    void fromValueTree (const juce::ValueTree& v);
    juce::File stateFolder() const;                // Music/WireSampler/state
    bool inStateFolder (const juce::File&) const;
    juce::File oldStateFolder;                     // empty = Music/Shell/state (tests use another)
    juce::File stateDir;                           // empty = Music/WireSampler/state (tests use another)
    juce::String instanceId = juce::Uuid().toString();
    /** The app on its own: its recordings have a folder apart (state/standalone), of which only its last state knows, so that the ones it no longer names can go to the trash as it opens;
        and so can the ones that a session has replaced. In a host nothing is tidied: a project that WireSampler does not know of may be using them (owner, 2027-01-01). */
    void setStandalone();
    bool isStandalone() const { return standaloneLock != nullptr; }
    std::function<bool (const juce::File&)> toTrash = [] (const juce::File& f) { return f.moveToTrash(); };   // false: it stays where it was (the tests use another)

    void notifyShapes()    { listeners.call ([] (Listener& l) { l.shapesChanged(); }); }
    void pushMutes();   // Mute and Solo, to the engine
    void notifySelection() { pushMutes(); listeners.call ([] (Listener& l) { l.selectionChanged(); }); }
    void notifySequence()  { listeners.call ([] (Listener& l) { l.sequenceChanged(); }); }
    void notifyBuffers()   { listeners.call ([] (Listener& l) { l.buffersChanged(); }); }
    void notifySettings()  { listeners.call ([] (Listener& l) { l.settingsChanged(); }); }
    void notifySessions()  { listeners.call ([] (Listener& l) { l.sessionsChanged(); }); }
    void notifyScenes()    { listeners.call ([] (Listener& l) { l.scenesChanged(); }); }
    void notifySampling()  { listeners.call ([] (Listener& l) { l.samplingChanged(); }); }
    /** isError: something could not be done or found (a red toast for 5 s, guide §3). */
    void notifyToast (const juce::String& s, bool isError = false) { listeners.call ([&] (Listener& l) { l.toast (s, isError); }); }

    /** An error found while there may be no window yet (the app opens with its last state): then it waits for one. */
    void notifyProblem (const juce::String& s) { if (listeners.isEmpty()) waitingProblem = s; else notifyToast (s, true); }
    juce::String takeProblem() { return std::exchange (waitingProblem, {}); }

    juce::AudioFormatManager formats;
    BufferPool pool;

    /** Another sound for shape i's buffer (message thread). */
    void publishBuffer (int i, std::unique_ptr<BufferData> b, const juce::String& name, const juce::File& file, const juce::String& builtIn = {});

private:
    bool copyBuffer (int from, const std::set<int>& to);   // the buffer, region and reverse; false: no memory
    void timerCallback() override;
    void pushSequence();
    void ensureCapacities();
    void resetShapes (bool randomPlaces);
    std::unique_ptr<BufferData> readAudio (juce::AudioFormatReader& reader, const juce::String& name, juce::String& error) const;
    std::unique_ptr<BufferData> readBuiltIn (const juce::String& name, juce::String& error) const;   // nullptr: no such sound
    void loadBuiltInSounds();                      // the first time: the eight of the original
    bool bufferHasFile (int i) const;
    /** What a session says of each shape's sound, `{ path, name }`; the recordings without a file get one in `dir`, if it is given. */
    using SoundLinks = std::array<juce::var, NUM_SHAPES>;
    struct SoundsTo { juce::File dir; juce::String prefix; bool background = false, evenIfItFailed = true; };
    SoundLinks linkSounds (const SoundsTo& to, juce::StringArray* failed = nullptr, juce::Array<juce::File>* made = nullptr);
    juce::var sessionJson (const SoundLinks& sounds, StateText* text = nullptr) const;
    bool isLost (int i) const;
    std::unique_ptr<BufferData> readFile (const juce::File& f, juce::String& error) const;
    /** A buffer recorded since `info` last described it is now "recorded" (called before `info` takes it on). */
    void nameIfRecorded (int i, const BufferData* b);
    void seeRecordings();
    std::vector<int> recordedIn;                          // the shapes whose last sound is a recording, the last one at the end (Undo)
    std::array<uint32_t, NUM_SHAPES> seenPlaced {};
    std::unique_ptr<juce::InterProcessLock> standaloneLock;   // while it lives, no other WireSampler tidies its folder
    bool tidyWhenLoaded = false;
    void tidyStandalone();
    juce::Array<juce::File> soundsInUse() const;
    int tidySession (const juce::File& session, const juce::var& old, const juce::var& now);
    juce::File ownStateFolder() const;
    juce::var sessionWithFiles();                  // for save with sounds: every recording has its file, which stays
    void writeLater (const BufferData& b, int len, const juce::File& f);
    void wroteLater (bool ok);
    struct Written { juce::File file; uint64_t id = 0; uint32_t version = 0; bool given = false; };
    std::vector<Written> written;                  // the files of this WireSampler's state that may still be deleted, or be of use again (Undo)
    juce::StringArray stateFiles;
    juce::uint32 writeFailedAt = 0;                // 0: the last one went well
    juce::String waitingProblem;
    void applySettingsJson (const juce::var& settings, bool keepImage = false, const juce::File& sessionFile = {});
    void scenesFromJson (const juce::var& data);
    void stopScene();                              // the shapes stay where they are on the way
    /** One thing of a shape on its way to a scene: another value than the last one written is the user's, and it is left alone. */
    struct SceneGlide { Shape from, to, last; bool place = false, volume = false, fill = false, rotation = false, detune = false, chance = false, speed = false, region = false; std::array<bool, 4> point {}; };
    std::array<SceneGlide, NUM_SHAPES> sceneGlides;
    double sceneStart = 0.0, sceneMs = 0.0;
    bool sceneOn = false;
    int sceneGoal = 0;
    struct SceneTimer : juce::Timer { std::function<void()> tick; void timerCallback() override { tick(); } } sceneTimer;
    bool pointsAreOld = false;                     // a session from before the points' window measured the sound: put right when its sounds are there
    void renewPoints();
    void applyLook (const juce::var& settings, bool keepImage = false, const juce::File& sessionFile = {});

    ShellEngine& engine;
    juce::AudioProcessorValueTreeState& apvts;
    juce::ListenerList<Listener> listeners;
    juce::Random rng;
    bool restoringState = false;
    int loadingJobs = 0;
    /** What a session has asked for and is still being read: the file, or the sound inside the app. A state written meanwhile names it, whatever the buffer has. */
    struct Coming { juce::File file; juce::String builtIn; bool any() const { return file != juce::File() || builtIn.isNotEmpty(); } };
    std::array<Coming, NUM_SHAPES> coming;
    /** What a session has asked for and was not there, or could not be read: the shape is empty, and until it gets another sound its link stays in what is saved. */
    struct Lost { juce::var link; uint64_t id = 0; };   // BufferData::id of the empty one
    std::array<Lost, NUM_SHAPES> lost;
    void loseSound (int i, const juce::var& link);
    int lastLoad = 0;   // the sounds of a session that another one has replaced are not used
    int nextPeaksKey = 1;
    std::array<uint32_t, NUM_SHAPES> shownVersions {};
    std::array<uint64_t, NUM_SHAPES> shownIds {};   // BufferData::id with the version: a new buffer can have the same version

    juce::ThreadPool loader { juce::ThreadPoolOptions {}.withNumberOfThreads (1).withThreadName ("WireSampler loader") };
    juce::ThreadPool writer { juce::ThreadPoolOptions {}.withNumberOfThreads (1).withThreadName ("WireSampler writer") };   // the recordings of a state (FilesOnTheWay)

    JUCE_DECLARE_WEAK_REFERENCEABLE (Model)
    JUCE_DECLARE_NON_COPYABLE (Model)
};

} // namespace shell
