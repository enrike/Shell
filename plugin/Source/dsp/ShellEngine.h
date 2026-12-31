// Shell — sound engine. SPDX-License-Identifier: GPL-3.0-or-later
//
// Eight shapes, each with its own stereo buffer. A buffer loops all the time while Shell plays: the shape's x sets
// its pan, its y its pitch, its size its volume and its quad (the four vertices pulled in from the corners of a square) a flanger and
// a tremolo. The sampler goes round the slots of the sequence bar that are on, each for as many beats as
// it is long, records them into memory and gives each recording, once complete, to the next shape that is not locked, in order (docs/ORIGINAL.md §3, docs/DESIGN.md §2-3). Recorded movement paths replay here too, so
// everything works with the editor closed and when a host renders offline.
//
// Does not depend on JUCE: it is tested with a plain executable (plugin/tests/engine_tests.cpp).
//
// Control rate: every CONTROL_N samples, counted from prepare() (not from the block start), the engine moves the
// shapes that replay a path and sets every buffer's targets (rate, gain, effects). Per sample the values glide to
// their targets. So the output does not depend on the block size.
//
// Threads:
//  - audio thread: process(). Never allocates, locks or frees memory. prepare() allocates the delay lines (call it
//    from prepareToPlay, not from the audio callback).
//  - message thread: writes the shape and slot tables (atomics), hands buffers and paths over through the atomics
//    below (BufferPool owns them and frees them once the audio thread no longer uses them) and reads the Status.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "CopyReader.h"
#include "../ixi/source/CleanReader.h"
#include "../ixi/source/LoopEnds.h"
#include "Oversampler.h"
#include "../ixi/snippets/PitchGrid.h"
#include "../ixi/source/Limiter.h"

namespace shell
{
// the guide's pitch grid (templates/snippets/PitchGrid.h, namespace ixi), used here as Shell's own names
using ixi::PitchGrid;
using ixi::kNumPitchGrids;
using ixi::kPitchGridIds;
using ixi::kPitchGridNames;
using ixi::ScaleDef;
using ixi::kScales;
using ixi::kNumScales;
using ixi::kDefaultScale;
using ixi::kMaxHarmonic;
using ixi::pitchGridFromIndex;
using ixi::clampScale;
using ixi::forEachScaleNote;
using ixi::snapToScale;
using ixi::harmonicSemitones;
using ixi::harmonicCount;
using ixi::snapToHarmonic;
using ixi::pitchLabelStepCents;
using ixi::quantisePitch;

constexpr int NUM_SHAPES = 8;          // as the original (decision 2)
constexpr int CONTROL_N = 32;          // control period in samples

constexpr float FIELD_H = 600.0f;      // field height in units (the original's stage height)
constexpr float SHAPE_UNITS = 32.0f;   // shape width on the field at the default volume (the original's 24 px, a little larger)
constexpr float DEFAULT_VOLUME = 0.8f; // a shape's volume 0..1 (gain = volume³: -5.8 dB)
/** A shape's size on the field from its volume, in SHAPE_UNITS: 0.4 when silent, 1 at the default, 1.15 at full. */
inline float shapeScaleFor (float volume) noexcept { return 0.4f + 0.75f * volume; }
constexpr float EDIT_SIZE = 199.0f;    // the quad's square: corners (0,0) .. (199,199), as the original's edit area

constexpr float MIN_BPM = 30.0f, MAX_BPM = 300.0f, DEFAULT_BPM = 120.0f;
constexpr int MIN_BEATS = 1, MAX_BEATS = 12, DEFAULT_BEATS = 2;
constexpr int BEATS_PER_BAR = 4;

constexpr double LOOP_XFADE_S = 0.005; // crossfade after the loop point (it takes no time from the pass)
constexpr double GLIDE_S = 0.020;      // gain and pitch glide (time constant)
constexpr double FX_GLIDE_S = 0.100;   // effect parameters glide (the original's 100 ms line~)
constexpr double STOP_S = 0.030;       // stop: 30 ms fade-out (ixi-juce-guide §6)
constexpr double START_S = 0.005;      // play: fade-in
constexpr double TAU_MASTER = 0.015;   // master volume smoothing
constexpr double MAX_DELAY_S = 0.1;    // flanger delay line (the quad gives at most ~60 ms)
constexpr double HISTORY_S = 2.2;      // per voice: the delay line of Filter + Delay / the grains' history (1 beat at 30 bpm)
constexpr double STUTTER_S = 1.1;      // per voice: the slice a stutter repeats (half a beat at 30 bpm)
constexpr int MAX_GRAINS = 12;
constexpr float MIN_ROTATION = -180.0f, MAX_ROTATION = 180.0f;   // degrees
constexpr float DETUNE_MAX_ST = 1.0f;     // random detune: up to +/- 100 cents (as Lauki)
constexpr float MAX_MOVE_SPEED = 2.0f;    // how fast a shape's movements replay: 0 (still) .. 2, 1 as recorded

/** The effect a shape's quad drives: three modes, eight values each (owner, 2026-12-18). Copies (2026-12-31, being tried):
    each vertex is a copy of the loop, louder the farther from its corner; across = how late, up / down = its pitch. */
enum class EffectMode { FlangerTremolo = 0, FilterDelay = 1, GranularStutter = 2, Copies = 3 };
constexpr int kNumEffects = 4;
inline constexpr const char* kEffectNames[kNumEffects] = { "Flanger + Tremolo", "Filter + Delay", "Granular / Stutter", "Copies (test)" };
inline constexpr const char* kEffectIds[kNumEffects] = { "flanger", "filterdelay", "granular", "copies" };
/** What each of the quad's values (1H 1V 2H 2V 3H 3V 4H 4V) does in each mode. */
inline constexpr const char* kEffectParamNames[kNumEffects][8] = {
    { "tremolo rate", "tremolo depth", "flanger delay", "flanger feedback", "flanger depth", "flanger speed", "flanger level", "nothing (as the original)" },
    { "low-pass", "resonance", "high-pass", "filter LFO depth", "filter LFO speed", "delay time (beats)", "delay level", "delay feedback (ping-pong)" },
    { "stutter length (beats)", "stutter amount", "grain size", "grain density", "grain position spread", "grain pitch spread", "grain level", "reversed grains" },
    { "copy 1 later", "copy 1 pitch", "copy 2 later", "copy 2 pitch", "copy 3 later", "copy 3 pitch", "copy 4 later", "copy 4 pitch" } };

constexpr double COPY_MAX_BEATS = 2.0;    // Copies: how late a copy of the loop can be, in quarters of a beat
constexpr double COPY_MAX_ST = 12.0;      // and how far its pitch, up and down

constexpr float MIN_DB = -60.0f, MAX_DB = 6.0f;   // volumes in dB, as the other apps; MIN_DB = silence

enum class RecSource { Input1 = 0, Input2 = 1, Input12 = 2, Output = 3, InputPlusOutput = 4 };
constexpr int kNumRecSources = 5;
inline constexpr const char* kRecSourceNames[kNumRecSources] = {
    "Input 1", "Input 2", "Input 1+2 (stereo)", "Shell output", "Input + Shell output" };
inline constexpr const char* kRecSourceIds[kNumRecSources] = { "in1", "in2", "in12", "out", "inout" };
/** SAMPLING's Gain (dB), one value per source, applied before the meter (owner, 2026-12-24, from
    Circles). The output's default makes up what a shape loses when it plays a buffer at the default volume in the
    middle: the mix x 0.5 (-6.0 dB) and 0.8³ (-5.8 dB), so sampling the output again and again keeps the level. */
constexpr float kRecGainMinDb = -24.0f, kRecGainMaxDb = 24.0f;
constexpr float kRecGainOutputDb = 11.8f;
inline constexpr float kRecGainDefaultDb[kNumRecSources] = { 0.0f, 0.0f, 0.0f, kRecGainOutputDb, kRecGainOutputDb };   // by RecSource

float dbToGain (float db) noexcept;

/** A shape's sound. Created and freed on the message thread (BufferPool). The audio thread writes only into a blank one, which no
    shape plays; complete, it takes the place of a shape's buffer, and the replaced one can be the blank of a later recording. */
struct BufferData
{
    BufferData() = default;
    BufferData (int capacity, double sampleRate);           // silent, len 0
    std::vector<float> L, R;                               // `capacity` samples each
    int capacity = 0;
    double sr = 44100.0;
    std::atomic<int> len { 0 };                            // samples in use
    ixi::LoopEnds ends;                                    // how it goes on past its ends: made when it is complete or published
    std::atomic<bool> imported { false };                  // from a file (keeps its length); false once recorded
    std::atomic<bool> fromState { false };                 // read from a session / state file, unchanged since
    std::atomic<uint32_t> version { 0 };                   // +1 when a recording into it starts and ends (odd: being written)
    /** Unique for the process (from 1): a freed buffer's address can come back in a new one with the same version,
        so the message thread tells buffers apart by id + version, never by pointer. */
    const uint64_t id = nextId();

private:
    static uint64_t nextId() noexcept { static std::atomic<uint64_t> n { 0 }; return ++n; }
};

/** A recorded movement: points with time stamps (seconds from the first one), replayed in a loop. For a shape,
    x / y are normalised field positions; for a vertex, edit-square coordinates (0..199). Immutable. */
struct PathData
{
    std::vector<float> t, x, y;
    double duration = 0;                                   // loop length (> last t)
    uint32_t id = 0;   // given by BufferPool: a new path starts from its beginning, also when its memory is an old one's
    bool valid() const noexcept { return ! t.empty() && duration > 0 && x.size() == t.size() && y.size() == t.size(); }
};

/** Shape and sequence tables: written by the message thread, read by the audio thread. */
struct ShapeTable
{
    std::array<std::atomic<float>, NUM_SHAPES> x {}, y {};                  // 0..1: left -> right (pan), bottom -> top (pitch)
    std::array<std::atomic<float>, NUM_SHAPES> volume {};                   // 0..1 (drawn as the shape's size), gain = volume³
    std::array<std::atomic<int32_t>, NUM_SHAPES> effect {};                 // EffectMode
    std::array<std::atomic<float>, NUM_SHAPES> tone {}, drive {};           // from the fill colour (fillSound)
    std::array<std::atomic<float>, NUM_SHAPES> stereo {};                   // from the fill's hue (stereoFor): -1..1 x pi
    std::array<std::atomic<float>, NUM_SHAPES> detune {};                   // 0..DETUNE_MAX_ST: +/- semitones, drawn at every pass of the loop
    std::array<std::atomic<float>, NUM_SHAPES> moveSpeed {};                // 0..MAX_MOVE_SPEED: its paths (field and vertices); 1 as recorded
    std::array<std::atomic<float>, NUM_SHAPES> rotation {};                 // degrees, MIN_ROTATION..MAX_ROTATION
    std::array<std::array<std::atomic<float>, 8>, NUM_SHAPES> quad {};      // x1 y1 x2 y2 x3 y3 x4 y4 (edit square)
    std::array<std::atomic<uint8_t>, NUM_SHAPES> mute {}, reverse {}, locked {};
    std::array<std::atomic<float>, NUM_SHAPES> regionStart {}, regionEnd {};// fractions of the buffer
    std::array<std::atomic<int32_t>, NUM_SHAPES> beats {};                  // slot length, MIN_BEATS..MAX_BEATS
    std::atomic<int32_t> slotUnit { 1 };                                    // what `beats` counts, in beats: 1, or BEATS_PER_BAR
    std::array<std::atomic<uint8_t>, NUM_SHAPES> slotOn {};
    std::array<std::atomic<const PathData*>, NUM_SHAPES> movePath {};       // nullptr = stays at x, y
    std::array<std::array<std::atomic<const PathData*>, 4>, NUM_SHAPES> vertexPath {};
};

/** Buffers handed over between the threads (see BufferPool). */
struct BufferSlots
{
    std::array<std::atomic<BufferData*>, NUM_SHAPES> incoming {};   // message -> audio: replaces the buffer
    static constexpr int NUM_BLANKS = NUM_SHAPES + 3;
    std::array<std::atomic<BufferData*>, NUM_BLANKS> blank {};      // both ways: buffers for the next recordings; nullptr = no one there
    std::atomic<int> blankSize { 0 };                               // the capacity that they need
    std::atomic<BufferData*> recording { nullptr };                 // the audio thread has it: the recording that goes on (end of block)
    std::array<std::atomic<BufferData*>, NUM_SHAPES> fading {};     // and the replaced ones, while they fade out (end of block)
    std::array<std::atomic<BufferData*>, NUM_SHAPES> current {};    // audio -> message: the buffer in use (end of block)
    std::atomic<uint32_t> blockSeq { 0 };                           // odd while the audio thread is in process()
};

struct Params
{
    bool play = false;                 // Play / Stop (Space)
    bool sampling = false;             // sample -> (R)
    float bpm = DEFAULT_BPM;
    bool syncToHost = true;
    bool hostValid = false;            // the host gave a tempo and a position for this block
    double hostBpm = 120.0, hostPpq = 0.0;
    bool hostPlaying = false;
    float masterDb = 0.0f;
    float pitchMin = -12.0f, pitchMax = 12.0f;
    PitchGrid pitchGrid = PitchGrid::Off;
    int scale = kDefaultScale;
    bool pitchOn = true, effectsOn = true;
    RecSource source = RecSource::Input12;
    float recGainDb = 0.0f;                     // the source's Gain (kRecGainDefaultDb...)
    int numInputs = 2;                 // input channels the host / sound card gives (0, 1 or 2)
    bool smoothLoops = true;           // the end of a loop meets its beginning in step (LoopEnds::stretch)
    bool limiter = true;               // the limiter at the output (its delay is there also when it is off)
    bool lowCut = true;                // nothing under 20 Hz at the output: it is not heard and takes the room of what is
    bool monoOut = false;              // a mono output: outL gets the downmix (also metered); outR is scratch
};

enum class SamplerState { Idle = 0, WaitingBeat = 1, Recording = 2 };

/** Published by the audio thread at the end of every block. */
struct Status
{
    std::array<std::atomic<float>, NUM_SHAPES> x {}, y {};                  // where each shape is (also on a path)
    std::array<std::array<std::atomic<float>, 8>, NUM_SHAPES> quad {};      // its quad now (also with vertex paths)
    std::array<std::atomic<float>, NUM_SHAPES> level {};                    // 0..1 gain now (drawing)
    std::array<std::atomic<float>, NUM_SHAPES> playPos {};                  // 0..1 in the buffer
    std::array<std::atomic<uint32_t>, NUM_SHAPES> placed {};                // +1 when shape n gets a recording
    std::atomic<int32_t> samplerState { 0 };                                // SamplerState
    std::array<std::atomic<int32_t>, NUM_SHAPES> recFrom {};                // the slot whose recording shape n got last
    std::atomic<int32_t> recSlot { -1 };                                    // the slot being recorded, -1 = none
    std::atomic<float> recProgress { 0 };                                   // 0..1 of that recording
    std::atomic<int32_t> recBeats { 0 };                                    // its length in beats (the slot can change meanwhile)
    std::atomic<int32_t> lastRecorded { -1 };                               // the slot that has just recorded
    std::atomic<uint8_t> playing { 0 };
    std::atomic<uint8_t> synced { 0 };                                      // tempo and transport from the host
    std::atomic<float> bpm { DEFAULT_BPM };                                 // the tempo in use (host or own)
    std::atomic<double> beat { 0 };                                         // beat position
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };                      // max since the last read (post-master)
    std::atomic<float> inPeakL { 0.0f }, inPeakR { 0.0f };                  // SAMPLING source, max since the last read
    std::atomic<int64_t> frames { 0 };                                      // frames processed since prepare()
    /** What each shape sounds like now (its effects and volume in, before its pan and the master), for the line under it: a ring of
        SCOPE_SIZE points, SCOPE_RATE a second. */
    static constexpr int SCOPE_SIZE = 1024;
    static constexpr double SCOPE_RATE = 11025.0;
    std::array<std::array<std::atomic<float>, SCOPE_SIZE>, NUM_SHAPES> scope {};
    std::atomic<uint32_t> scopeWrite { 0 };                                 // points written; the next one goes to scopeWrite % SCOPE_SIZE
};

class ShellEngine
{
public:
    ShellEngine();

    // --- message thread ---
    ShapeTable shapes;
    BufferSlots buffers;
    Status status;
    double sampleRate() const noexcept { return sr.load (std::memory_order_relaxed); }
    /** The last n points (up to SCOPE_SIZE / 2) of shape i's sound, the oldest first. */
    void readScope (int i, float* dst, int n) const noexcept;
    /** How late the output is, in samples: the limiter's 3 ms. */
    int latency() const noexcept { return ixi::Limiter::latency (sampleRate()); }
    /** How much the limiter has turned the output down since the last call, in dB (0 or less). One reader. */
    float takeReductionDb() noexcept { return limiter.takeReductionDb(); }

    // --- audio thread ---
    /** Allocates the delay lines: call from prepareToPlay. True if another sample rate cut a slot that was being recorded:
        sampling then waits until it is switched off and on again. */
    bool prepare (double sampleRate);
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const Params& p) noexcept;
    void reset() noexcept;              // silence, positions back to the start (no fade)

    // --- shared with the UI and the tests ---
    /** Semitones a shape at height y (0..1) plays with these parameters (grid applied; 0 with Pitch off). */
    static double pitchFor (float y, const Params& p) noexcept;
    /** The height y (0..1) of a pitch in semitones in the range. */
    static float yForPitch (double st, const Params& p) noexcept;
    /** Gain of a shape's volume (0..1): volume cubed. */
    static float gainFor (float volume) noexcept { return ! (volume > 0) ? 0.0f : (volume >= 1 ? 1.0f : volume * volume * volume); }
    /** Balance of a shape at x (0..1) that keeps the stereo image: both 1 in the middle, the far side fades out. */
    static void panFor (float x, float& left, float& right) noexcept;
    /** The eight values of a quad (1H 1V 2H 2V 3H 3V 4H 4V): each vertex's distance inward from its own corner. */
    static std::array<float, 8> quadValues (const float* quad) noexcept;
    /** The flanger and tremolo settings of a quad (docs/DESIGN.md §3). */
    struct Fx { float tremRate, tremDepth, flBaseMs, flFeedback, flDepthMs, flRate, flWet; };
    static Fx fxFor (const std::array<float, 8>& v) noexcept;
    /** The sound of a fill colour (HSL lightness and saturation, 0..1, and its opacity): tone -1 (dark: low-pass)
        .. 0 (none or mid grey) .. +1 (light: high-pass), drive 0..1 (saturated: soft clipping). */
    static void fillSound (float lightness, float saturation, float alpha, float& tone, float& drive) noexcept;
    /** The stereo phase of a fill colour (hue 0..1, HSL saturation, opacity), -1..1 (x pi): how far the right
        channel's effect movement (flanger, tremolo, filter LFO) is from the left one's; in Granular, how far apart
        the grains spread. Red = 0 (together), cyan = +-1 (opposite), yellow-green +0.5, blue-violet -0.5; the hue is
        a circle, so the amount (saturation x opacity) scales the offset: grey or no fill = 0 (owner, 2026-12-21). */
    static float stereoFor (float hue, float saturation, float alpha) noexcept;
    /** How a rotation (degrees) speeds the effect's movement: x 0.25 at -180, x 1 at 0, x 4 at +180. */
    static float speedFor (float rotation) noexcept;
    /** Filter + Delay's delay time in beats for its value 0..1 (1/16 to 1 beat in eight steps). */
    static double delayBeatsFor (float n) noexcept;
    /** Copies, from where a vertex is in the edit area: its level 0..1 (0 in its corner), how late in beats, and its pitch against the shape's, which
        is at `shapeSt`: in semitones, or on the notes of the Scale grid. */
    static float copyLevel (const float* quad, int vertex) noexcept;
    static double copyBeats (float x) noexcept;
    static double copyInterval (float y, double shapeSt, const Params& p) noexcept;
    /** Granular / Stutter's slice in beats for its value 0..1 (0 = off, then 1/32 to 1/2 beat). */
    static double stutterBeatsFor (float n) noexcept;
    /** Samples of one slot recording at this tempo. */
    static int slotSamples (int beats, double bpm, double sampleRate, int unit = 1) noexcept;   // unit: beats in each
    /** Position (x, y) of a path at time t (seconds, looped). */
    static void pathAt (const PathData& path, double t, float& x, float& y) noexcept;

private:
    struct Head { double pos = 0, rate = 0; float amp = 0, step = 0; bool on = false; };
    /** State-variable filter (TPT): low-pass and high-pass outputs. */
    struct Svf
    {
        float ic1 = 0, ic2 = 0;
        void run (float x, float g, float k, float& lp, float& hp) noexcept
        {
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            lp = v2;
            hp = x - k * v1 - v2;
        }
        void clear() noexcept { ic1 = ic2 = 0; }
    };
    struct Grain { double pos = 0, rate = 1; int len = 0, age = 0; bool on = false; float gL = 1, gR = 1; };   // gL / gR: its place in the stereo
    /** Copies: one more play head on the loop, tied to the main one: it starts again with every pass, `shift` of a pass later. */
    struct Copy
    {
        Head head, tail;
        bool waiting = false;           // the loop has just started: its first pass has not come yet
        double shift = 0, last = 0;     // both 0..1 of a pass
        double beats = 0;
    };
    struct Voice
    {
        std::array<Copy, 4> copies {};
        std::array<Head, 8> oldCopies {};   // in `old`, as oldMain
        double copyBeats[4] {}, copySt[4] {};
        float copyNorm = 1;
        BufferData* buf = nullptr;
        Head main, tail;                // tail: the previous pass, fading out after the loop point
        BufferData* old = nullptr;      // the buffer that a recording has just replaced, while its heads fade out
        Head oldMain, oldTail;
        // how much more of the sound a pass reads, so that its end meets its beginning in step (LoopEnds::stretch), and for what it was worked out
        int stretch = 0, stretchFrom = -1, stretchTo = -1;
        const BufferData* stretchOf = nullptr;
        uint32_t stretchVersion = 0;
        bool stretchBack = false;
        bool fadeIn = false;            // the new one starts under it
        bool started = false;           // positioned at the start of the region
        float scopeSum = 0;             // the samples of the scope's next point
        int startAhead = 0;             // samples it should have played already when it starts (a slot starts `latency` late)
        float g = 0, gT = 0;            // volume and mute, glides to gT
        float pl = 1, pr = 1, plT = 1, prT = 1;   // balance (x), glides to plT / prT
        double rate = 1, rateT = 1;     // rateT = baseRate with this pass's detune
        double baseRate = 1;            // the pitch on the grid; negative: reversed
        float detune = 0, detuneDraw = 0;   // semitones, and what this pass got of them (-1..1)
        int mode = 0, modeT = 0;        // EffectMode now / wanted (the switch fades out and in)
        float sw = 1;                   // the switch's fade
        float fx[8] {}, fxT[8] {};      // Flanger + Tremolo: the Fx fields; the others: the quad's values 0..1
        float tone = 0, toneT = 0, drive = 0, driveT = 0, speed = 1, speedT = 1, stereo = 0, stereoT = 0;
        // Filter + Delay (coefficients at control rate)
        Svf lpL, lpR, hpL, hpR;
        float lpG = 1, lpK = 1.414f, hpG = 0.001f, hpK = 1.414f, filtMix = 0;
        float lpGR = 1, hpGR = 0.001f;  // the right channel's (its LFO at the stereo phase)
        double lfoPhase = 0;
        float dTime = 1, dTimeT = 1;    // delay in samples
        // the fill's tone filter and drive
        ixi::Oversampler overL, overR;
        bool driving = false;
        Svf toneL, toneR;
        float toneG = 1, toneK = 1.414f, toneMix = 0;
        bool toneLow = true;
        // delay line / grain history, and the stutter's slice
        std::vector<float> hL, hR, stL, stR;
        int hPos = 0;
        int64_t sliceIdx = -1;
        bool repeating = false;
        int sliceLen = 1, slicePhase = 0, repeats = 0, written = 0;
        float stG = 0;
        std::array<Grain, MAX_GRAINS> grains {};
        int grainWait = 0;
        uint32_t rng = 1;
        double flPhase = 0, trPhase = 0;
        std::vector<float> dL, dR;      // flanger delay lines
        int dPos = 0;
        uint32_t lastMove = 0;
        uint32_t lastVertex[4] {};   // their ids
        double moveT = 0, vertexT[4] {};
        float px = 0.5f, py = 0.5f;     // position now
        float quad[8] {};
    };

    void control (const Params& p) noexcept;
    void fxTargets (Voice& v, int n) noexcept;      // the targets of v's current mode
    void clearEffect (Voice& v) noexcept;           // effect state back to silence (mode switch)
    static double detuned (const Voice& v) noexcept;   // baseRate with this pass's detune
    void drawDetune (Voice& v) noexcept;               // a new pass: another detune, at once (no glide)
    void recover (Voice& v) noexcept;               // after a NaN or an infinite: back to silence, or it would stay for ever
    void effectFilterDelay (Voice& v, float& l, float& r) noexcept;
    void effectGranular (Voice& v, float& l, float& r) noexcept;
    void renderCopies (Voice& v, const BufferData& b, int s0, int s1, float& l, float& r) noexcept;   // on the main head's sample, before it goes on
    float nextRandom (Voice& v) noexcept;           // 0..1
    void takeBuffers() noexcept;
    void finishRecording() noexcept;                // the recording is complete: the next shape that is not locked gets it
    void discardRecording() noexcept;               // Stop, another sample rate: no shape gets it
    void giveBack (BufferData* b) noexcept;         // a buffer that nobody plays any more: a blank again, if it is of use
    bool startRecording (const Params& p, double bpm) noexcept;
    void renderVoice (int v, float& l, float& r) noexcept;
    void readAt (const BufferData& b, double pos, double rate, float& l, float& r, bool copy = false) const noexcept;
    ixi::CleanReader cleanReader;
    CopyReader copyReader;
    void fitLoop (Voice& v, const BufferData& b, int s0, int s1) noexcept;
    void wrap (Voice& v, int s0, int s1) noexcept;
    void region (const Voice& v, int s, int& s0, int& s1) const noexcept;

    std::array<Voice, NUM_SHAPES> voice {};

    std::atomic<double> sr { 44100.0 };
    double srD = 44100.0;
    float kGlide = 0, kFx = 0, kMaster = 0, mGain = 1.0f;
    float env = 0, startStep = 0, stopStep = 0;
    bool wasPlaying = false;
    double xfadeN = 220;
    bool stretchDone = false;   // one voice in each control period works out its stretch
    int64_t frameCounter = 0;
    int delayLen = 0, histLen = 0, stutLen = 0;
    bool smoothLoops = true;
    bool effectsOn = true;
    double curBeat = 0, curBpm = DEFAULT_BPM;       // for the tempo-synced effects
    bool beatRunning = false;
    float swStep = 0.01f;

    // clock and sampler
    double beatPos = 0, lastBeat = -1;   // lastBeat: the last beat whose edge was seen
    bool wasSyncedPlaying = false;
    SamplerState sState = SamplerState::Idle;
    int nextSlot = 0, recSlot = -1;      // two rounds, each at its own pace (as the original): the slots that are on...
    int nextShape = 0;                   // ...and the shapes that are not locked
    int recPos = 0, recLen = 0;
    int scopeCount = 0, scopeEvery = 4;  // samples in the scope's next point, and how many make one
    BufferData* recBuf = nullptr;
    float inPkL = 0, inPkR = 0;
    // The limiter gives the output `latency` samples late, so the sampler works that much late with everything: the input and
    // the beats wait here as long. Each slot then holds the same as without a limiter, from its beat on.
    ixi::Limiter limiter;
    /** Second order high-pass (Butterworth) at LOW_CUT_HZ. */
    struct LowCut
    {
        double b = 1, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void prepare (double sampleRate) noexcept;
        float run (float x) noexcept
        {
            const double v = (double) x * b, y = v + z1;
            z1 = -2.0 * v - a1 * y + z2;
            z2 = v - a2 * y;
            return (float) y;
        }
    };
    static constexpr double LOW_CUT_HZ = 20.0;
    LowCut cutL, cutR;
    std::vector<float> lateL, lateR;
    std::vector<uint8_t> lateEdge;
    size_t latePos = 0;
    bool samplingHeld = false;          // a slot was cut by another sample rate: until sampling is switched off
    float recG = -1.0f;                 // the sampler source's gain, gliding to Params::recGainDb (< 0: not set yet)
};

/** Message thread: owns every buffer and path handed to the engine and frees them once the audio thread cannot be
    using them any more. Call collect() from a timer. */
class BufferPool
{
public:
    explicit BufferPool (ShellEngine& e) : engine (e) {}
    ~BufferPool() = default;   // the engine must not run any more

    /** Replaces shape n's buffer (import, copy, clear, load). */
    void publish (int n, std::unique_ptr<BufferData> b);
    /** The buffer shape n plays (or will play once the audio thread takes it). */
    const BufferData* bufferOf (int n) const noexcept;
    BufferData* bufferOf (int n) noexcept;
    /** Keeps blank buffers of this size ready for the next recordings. */
    void ensureBlanks (int samplesNeeded, double sampleRate);

    /** Replaces a path (nullptr stops it). */
    void setMovePath (int n, std::unique_ptr<PathData> p);
    /** The path edited while it plays: the shape goes on from where it is in it. */
    void changeMovePath (int n, std::unique_ptr<PathData> p);
    void setVertexPath (int n, int vertex, std::unique_ptr<PathData> p);

    void collect();
    size_t ownedBuffers() const noexcept { return buffers.size(); }
    size_t ownedPaths() const noexcept { return paths.size(); }

private:
    bool referenced (const BufferData* b) const noexcept;
    bool referenced (const PathData* p) const noexcept;
    ShellEngine& engine;
    std::vector<std::unique_ptr<BufferData>> buffers;
    std::vector<std::unique_ptr<PathData>> paths;
    uint32_t nextPathId = 1;
};

} // namespace shell
