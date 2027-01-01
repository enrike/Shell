// Shell — sound engine. SPDX-License-Identifier: GPL-3.0-or-later
//
// Eight shapes, each with its own stereo buffer. A buffer loops all the time while Shell plays: the shape's x sets
// its pan, its y its pitch, its size its volume and its points (0 to 4, pulled out of a starting point) as many
// copies of the loop, later and at other pitches. The sampler goes round the slots of the sequence bar that are on, each for as many beats as
// it is long, records them into memory and gives each recording, once complete, to the next shape that is not locked, in order (docs/ORIGINAL.md §3, docs/DESIGN.md §2-3). Recorded movement paths replay here too, so
// everything works with the editor closed and when a host renders offline.
//
// Does not depend on JUCE: it is tested with a plain executable (plugin/tests/engine_tests.cpp).
//
// Control rate: every CONTROL_N samples, counted from prepare() (not from the block start), the engine moves the
// shapes that replay a path and sets every buffer's targets (rate, gain, copies, tone). Per sample the values glide to
// their targets. So the output does not depend on the block size.
//
// Threads:
//  - audio thread: process(). Never allocates, locks or frees memory. prepare() allocates (call it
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
#include "Stereo.h"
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
constexpr float MIN_ROTATION = 0.0f, MAX_ROTATION = 360.0f;   // degrees, clockwise
constexpr float DETUNE_MAX_ST = 1.0f;     // random detune: up to +/- 100 cents (as Lauki)
constexpr float MAX_MOVE_SPEED = 2.0f;    // how fast a shape's movements replay: 0 (still) .. 2, 1 as recorded

/** What a shape's points do (owner, 2026-12-31): a shape has 0 to 4, pulled out of its starting point, at the middle of the left edge of its square, which
    is the loop itself. Each one is a copy of the loop: across = how late, up / down = its pitch. */
constexpr float START_X = 0.0f, START_Y = EDIT_SIZE * 0.5f;
constexpr float POINT_MIN = -0.2072f * EDIT_SIZE, POINT_MAX = 1.2072f * EDIT_SIZE;   // a point before its shape is turned: the circle through the square's corners
constexpr double EARLY_BEATS = 1.0 / 16.0;   // loops in time: a sound this little longer than its beats is cut
constexpr double NO_SOUND_BEATS = 2.0;    // what the points' window measures while the shape has no sound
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
    std::array<std::atomic<float>, NUM_SHAPES> tone {}, drive {};           // from the fill colour (fillSound)
    std::array<std::atomic<float>, NUM_SHAPES> stereo {};                   // from the fill's hue (stereoFor): -1..1 x pi
    std::array<std::atomic<float>, NUM_SHAPES> peak {}, peakAt {};          // from the fill's hue (fillPeak): how much of its resonance, and where (0..1)
    std::array<std::atomic<float>, NUM_SHAPES> detune {};                   // 0..DETUNE_MAX_ST: +/- semitones, drawn at every pass of the loop
    std::array<std::atomic<float>, NUM_SHAPES> chance;              // 0..1: how many of the passes of each of its points sound, drawn at random; the loop itself always does
    std::array<std::atomic<float>, NUM_SHAPES> rotation {};                 // degrees: its points, turned round the middle of the square (turnPoint)
    std::array<std::atomic<float>, NUM_SHAPES> moveSpeed {};                // 0..MAX_MOVE_SPEED: its paths (field and vertices); 1 as recorded
    std::array<std::array<std::atomic<float>, 8>, NUM_SHAPES> quad {};      // x1 y1 x2 y2 x3 y3 x4 y4: the points (edit square)
    std::array<std::array<std::atomic<float>, 4>, NUM_SHAPES> pointVolume {};   // 0..1 as a shape's; 0 = there is no such point
    std::array<std::atomic<uint8_t>, NUM_SHAPES> mute {}, reverse {}, mirror {}, locked {};   // mirror: there and back (reverse does not count then)
    std::array<std::atomic<float>, NUM_SHAPES> regionStart {}, regionEnd {};// fractions of the buffer
    std::array<std::atomic<int32_t>, NUM_SHAPES> beats {};                  // slot length, MIN_BEATS..MAX_BEATS
    std::array<std::atomic<uint8_t>, NUM_SHAPES> loopStart {};               // 0: one pass after the other; else each begins on a beat (1) or a bar (BEATS_PER_BAR), in beats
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
    std::array<std::atomic<BufferData*>, NUM_SHAPES> previous {};   // both ways: the sound that the last recording took the place of (Undo)
    std::array<std::atomic<BufferData*>, NUM_SHAPES> current {};    // audio -> message: the buffer in use (end of block)
    std::atomic<uint32_t> blockSeq { 0 };                           // odd while the audio thread is in process()
};

/** Overdub: what was there goes down this much at every recording over it, so that it can go on for ever without ending up too loud. */
constexpr float OVERDUB_KEEP = 0.85f;

/** Without an audio input there is only Shell's own output to sample: silence would take the place of the loops, one after another. */
inline bool canSample (RecSource source, int numInputs) noexcept { return numInputs > 0 || source == RecSource::Output || source == RecSource::InputPlusOutput; }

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
    bool pitchOn = true;
    RecSource source = RecSource::Input12;
    float recGainDb = 0.0f;                     // the source's Gain (kRecGainDefaultDb...)
    int numInputs = 2;                 // input channels the host / sound card gives (0, 1 or 2)
    bool overdub = false;              // a recording is added to the sound of its shape instead of replacing it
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
    std::array<std::atomic<float>, NUM_SHAPES> passPos {};                  // where the loop is in the points' window, 0..1: of the sound (there and back: it goes back), or of the repetition of a loop in time; -1: silent
    std::array<std::atomic<uint32_t>, NUM_SHAPES> placed {};                // +1 when shape n gets a recording
    std::array<std::atomic<uint8_t>, NUM_SHAPES> hadBefore {};              // 1: it took the place of a sound, which BufferSlots::previous has once it has faded out; 2: no longer
    std::atomic<int32_t> samplerState { 0 };                                // SamplerState
    std::array<std::atomic<int32_t>, NUM_SHAPES> recFrom {};                // the slot whose recording shape n got last
    std::atomic<int32_t> recSlot { -1 };                                    // the slot being recorded, -1 = none
    std::atomic<float> recProgress { 0 };                                   // 0..1 of that recording
    std::atomic<int32_t> recBeats { 0 };                                    // its length in beats (the slot can change meanwhile)
    std::atomic<int32_t> lastRecorded { -1 };                               // the slot that has just recorded
    std::array<std::array<std::atomic<uint32_t>, 4>, NUM_SHAPES> pointStarts {};   // goes up each time a point of a shape begins to sound (not in the passes that chance leaves out)
    std::array<std::atomic<uint32_t>, NUM_SHAPES> loopStarts {};            // and each time the loop itself does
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
    /** Allocates: call from prepareToPlay. True if another sample rate cut a slot that was being recorded:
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
    /** The sound of a fill colour (HSL lightness and saturation, 0..1, and its opacity): tone -1 (dark: low-pass)
        .. 0 (none or mid grey) .. +1 (light: high-pass), drive 0..1 (saturated: soft clipping). */
    static void fillSound (float lightness, float saturation, float alpha, float& tone, float& drive) noexcept;
    /** How far a fill colour (hue 0..1, HSL saturation, opacity) spreads the copies left and right, -1..1: red = 0 (all in the middle), cyan = +-1 (points
        1 and 3 to one side, 2 and 4 to the other), yellow-green +0.5, blue-violet -0.5 (the sides swapped); saturation x opacity
        scales it: grey or no fill = 0 (owner, 2026-12-21, then the phase of the effects). */
    static float stereoFor (float hue, float saturation, float alpha) noexcept;
    /** The fill's resonance: how much (0..1, saturation x opacity) and where, 0..1 on a logarithmic scale: red = 0 (low), up through yellow, green and blue to violet = 1 (high);
        the magentas come back down to red, so that there is no jump round the circle. */
    static void fillPeak (float hue, float saturation, float alpha, float& amount, float& at) noexcept;
    static float peakHz (float at) noexcept;
    /** A point turned with its shape (clockwise), on a circle round the middle of the edit square; by -degrees, back. One from near a corner can go out of the square: where it is
        seen and heard is then its edge (keepInside), and the place before the rotation can be outside (POINT_MIN..POINT_MAX). */
    static void turnPoint (float& x, float& y, float degrees) noexcept;
    static void keepInside (float& x, float& y) noexcept;
    /** Copies, from where a point is in the edit area: its gain (from its volume; it fades out close to the starting point), how late in beats, and its pitch against the shape's, which
        is at `shapeSt`: in semitones, or on the notes of the Scale grid. Late: 0 to 1 of a pass, so that the middle is half the sound whatever its length, its pitch and the tempo. */
    static float copyLevel (float x, float y, float volume) noexcept;
    static double copyShift (float x) noexcept;
    /** The nearest place across on the beats of a sound that lasts `beats` (at the shape's own pitch 0): in quarters of a beat, or less in a short one; or its end. */
    static float snapAcross (float x, double beats) noexcept;
    static double stepFor (double beats) noexcept;
    /** Loops in time: the beats from one repetition to the next, of a sound that lasts `sound` (grid: 1 beat, or a bar). What is left is silence. */
    static double cycleBeats (double sound, int grid) noexcept;
    static double copyInterval (float y, double shapeSt, const Params& p) noexcept;
    /** Samples of one slot recording at this tempo. */
    static int slotSamples (int beats, double bpm, double sampleRate, int unit = 1) noexcept;   // unit: beats in each
    /** Position (x, y) of a path at time t (seconds, looped). */
    static void pathAt (const PathData& path, double t, float& x, float& y) noexcept;

private:
    /** There and back (mirror): a head goes on and on forwards over twice the sound, and what it reads is folded at the two ends. So a pass is there and back, and the copies, the
        crossfades and the detune are the same as in a plain loop. span 0: not folded. */
    struct Fold
    {
        double from = 0, span = 0;
        bool operator== (const Fold& o) const noexcept { return ! (from < o.from || from > o.from || span < o.span || span > o.span); }
        double turn (double pos) const noexcept { const double t = std::fmod (pos - from, 2.0 * span); return t < 0 ? t + 2.0 * span : t; }   // 0..2 spans
        bool goingBack (double pos) const noexcept { return span > 0 && turn (pos) > span; }
        double at (double pos) const noexcept
        {
            if (! (span > 0)) return pos;
            const double t = turn (pos);
            return from + (t > span ? 2.0 * span - t : t);
        }
    };
    struct Head { double pos = 0, rate = 0; float amp = 0, step = 0; bool on = false; Fold fold; };
    /** State-variable filter (TPT): low-pass, high-pass and band-pass outputs. */
    struct Svf
    {
        Stereo ic1, ic2;
        void run (Stereo x, float g, float k, Stereo& lp, Stereo& hp, Stereo* bp = nullptr) noexcept
        {
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const Stereo v3 = x - ic2, v1 = Stereo (a1) * ic1 + Stereo (a2) * v3, v2 = ic2 + Stereo (a2) * ic1 + Stereo (a3) * v3;
            ic1 = v1 + v1 - ic1;
            ic2 = v2 + v2 - ic2;
            lp = v2;
            hp = x - Stereo (k) * v1 - v2;
            if (bp != nullptr) *bp = Stereo (k) * v1;   // 1 at its middle
        }
        void clear() noexcept { ic1 = ic2 = Stereo(); }
    };
    /** The voice of a point: one more play head on the sound, that begins once in each pass of the loop. */
    struct Copy
    {
        Head head, tail;
        double st = 0;                  // the interval of `ratio`
        double ratio = 1;
        double fade = 1;                // of its crossfades, in samples
        std::array<double, 4> due {}, dueBack {};   // loops in time: the beats where its next plays begin (NOT_DUE: none); back: as the loop comes back (mirror)
    };
    static constexpr double NOT_DUE = 1.0e18;
    struct Voice
    {
        std::array<Copy, 4> copies {};
        std::array<Head, 8> oldCopies {};   // in `old`, as oldMain
        double copyAt[4] {}, copySt[4] {};   // where they are across, 0..1: of the sound, or of the repetition of a loop in time
        double copyWas[4] { -1, -1, -1, -1 };   // and where they were when the loop was looked at last
        bool copyMoves[4] {};           // they replay a movement
        double cycle = 1;               // how long that is, in beats (cycleBeats)
        double passBeat = 0;            // where this repetition began
        double passAt = -1;             // where the loop is across, as copyAt; -1: nowhere
        double passWas = -1;            // where the loop was in its pass when the copies were looked at last; -1: it has just started

        float level[4] {}, levelT[4] {};    // glides to levelT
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
        bool keepOld = false;           // a recording took its place: it can come back (Undo)
        bool fadeIn = false;            // the new one starts under it
        bool timed = false;             // its passes wait for the beat (loopStart)
        bool resting = false;           // and now it does
        bool started = false;           // positioned at the start of the region
        float scopeSum = 0;             // the samples of the scope's next point
        int startAhead = 0;             // samples it should have played already when it starts (a slot starts `latency` late)
        float g = 0, gT = 0;            // volume and mute, glides to gT
        float pl = 1, pr = 1, plT = 1, prT = 1;   // balance (x), glides to plT / prT
        double rate = 1, rateT = 1;     // rateT = baseRate with this pass's detune
        double baseRate = 1;            // the pitch on the grid; negative: reversed
        float detune = 0, detuneDraw = 0;   // semitones, and what this pass got of them (-1..1)
        float tone = 0, toneT = 0, drive = 0, driveT = 0, stereo = 0, stereoT = 0;
        float peak = 0, peakT = 0, peakAt = 0, peakAtT = 0, peakG = 0.01f;   // the fill's resonance
        Svf fillPeak;
        // the fill's tone filter and drive
        ixi::OversamplerOf<Stereo> over;
        bool driving = false;
        float bentAt = -1, bentK = 1, bentNorm = 1;   // the curve of a drive of `bentAt`
        Svf fillTone;
        float toneG = 1, toneK = 1.414f, toneMix = 0;
        bool toneLow = true;
        uint32_t rng = 1;
        uint32_t lastMove = 0;
        uint32_t lastVertex[4] {};   // their ids
        double moveT = 0, vertexT[4] {};
        float px = 0.5f, py = 0.5f;     // position now
        float quad[8] {};
    };

    /** What a head reads where it is now. */
    void readHead (const BufferData& b, const Head& h, double rate, float& l, float& r, bool copy = false) const noexcept { readAt (b, h.fold.at (h.pos), rate, l, r, copy); }
    bool drawChance (Voice& v) noexcept;   // does this pass of a point sound?
    void leave (Voice& v, bool keep) noexcept;    // its sound begins to fade out, as another comes
    void retire (Voice& v) noexcept;   // and is over
    void refold (Voice& v, const Fold& f, int s0, int s1) noexcept;
    void control (const Params& p) noexcept;
    static double detuned (const Voice& v) noexcept;   // baseRate with this pass's detune
    void drawDetune (Voice& v) noexcept;               // a new pass: another detune, at once (no glide)
    void recover (Voice& v) noexcept;               // after a NaN or an infinite: back to silence, or it would stay for ever
    void clearCopies (Voice& v) noexcept;
    void placeCopies (Voice&, int s0, int s1) noexcept;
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
    /** Loops in time: a pass begins only on a beat or a bar, sounds once, and there is silence until the next. One that would end less than EARLY_BEATS after the beat is cut there, so that a
        sound of one beat goes on every beat although its detune or its rounding makes it a little longer. True while there is something to play. */
    bool timeVoice (Voice& v, int s0, int s1, const Fold& fold, int grid) noexcept;
    void timeCopies (Voice& v, int s0, int s1) noexcept;
    void startCopy (Voice& v, int k, int s0, int s1, double late, bool back = false) noexcept;   // late: how much of the sound has gone by already; back: from its end, as the loop comes back
    void endCopy (Copy& c) noexcept;
    static bool twice (double at) noexcept;
    void followCopy (Voice& v, int k, int s0, int s1, double speed) noexcept;
    bool onGrid (int grid) const noexcept { return grid <= 1 || ! (std::abs (lastBeat - (double) grid * std::floor (lastBeat / (double) grid)) > 0.5); }   // the last beat seen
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
    bool smoothLoops = true;
    double curBpm = DEFAULT_BPM;       // for how late the copies are

    // clock and sampler
    double beatPos = 0, lastBeat = -1;   // lastBeat: the last beat whose edge was seen
    double blockBeat = 0;                // where the block before began: when it goes back, the copies that were to come in time go
    bool beatEdge = false;               // this sample is the first one of a beat
    double beatNow = 0, beatStep = 0;    // where this sample is, in beats, and how far to the next one
    bool wasSyncedPlaying = false;
    SamplerState sState = SamplerState::Idle;
    int nextSlot = 0, recSlot = -1;      // two rounds, each at its own pace (as the original): the slots that are on...
    int nextShape = 0;                   // ...and the shapes that are not locked
    // Overdub: the sound under the recording is added to it sample by sample as it goes, not all at once when it ends. The slot says how long the result is
    int overShape = -1;                 // whose sound it is, and who gets the recording
    const BufferData* over = nullptr;   // nullptr: a plain recording, or the sound was changed meanwhile
    double overRate = 1;                // of that sound, in samples of it per sample here
    int overLen = 0;                    // its length here
    void overAt (int k, float& l, float& r) const noexcept;
    int recPos = 0, recLen = 0;
    double recBpm = 0, recEnd = 0;       // the tempo that recLen was worked out with, and the beat where the slot ends
    int sinceLateBeat = 0;               // samples since the last beat came to the sampler
    static constexpr double LATE_BEAT_S = 0.02;   // a slot that ends this little after a beat has ended on it: each length is rounded to a sample, and they add up
    void followTempo (double bpm, double bps, double jump) noexcept;
    bool onLateBeat() const noexcept;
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
    /** Gives shape n back the sound that its last recording took the place of; nullptr: there is none. */
    const BufferData* undo (int n);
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
