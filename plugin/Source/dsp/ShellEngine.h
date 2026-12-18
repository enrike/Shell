// Shell — sound engine. SPDX-License-Identifier: GPL-3.0-or-later
//
// Eight shapes, each with its own stereo buffer. A buffer loops all the time while Shell plays: the shape's x sets
// its pitch, its y its volume and its quad (the four vertices pulled in from the corners of a square) a flanger and
// a tremolo. The sampler records the input round the eight buffers, each for as many beats as its slot in the
// sequence bar is long (docs/ORIGINAL.md §3, docs/DESIGN.md §2-3). Recorded movement paths replay here too, so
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

#include "PitchGrid.h"

namespace shell
{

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

constexpr double LOOP_XFADE_S = 0.005; // crossfade at the loop point
constexpr double GLIDE_S = 0.020;      // gain and pitch glide (time constant)
constexpr double FX_GLIDE_S = 0.100;   // effect parameters glide (the original's 100 ms line~)
constexpr double STOP_S = 0.030;       // stop: 30 ms fade-out (ixi-juce-guide §6)
constexpr double START_S = 0.005;      // play: fade-in
constexpr double TAU_MASTER = 0.015;   // master volume smoothing
constexpr double MAX_DELAY_S = 0.1;    // flanger delay line (the quad gives at most ~60 ms)

constexpr float MIN_DB = -60.0f, MAX_DB = 6.0f;   // volumes in dB, as the other apps; MIN_DB = silence

enum class RecSource { Input1 = 0, Input2 = 1, Input12 = 2, Output = 3, InputPlusOutput = 4 };
constexpr int kNumRecSources = 5;
inline constexpr const char* kRecSourceNames[kNumRecSources] = {
    "Input 1", "Input 2", "Input 1+2 (stereo)", "Shell output", "Input + Shell output" };
inline constexpr const char* kRecSourceIds[kNumRecSources] = { "in1", "in2", "in12", "out", "inout" };
constexpr float kRecThresholdOff = -61.0f;   // "Start at" slider minimum = off (start on the next beat)

float dbToGain (float db) noexcept;

/** A shape's sound. Created and freed on the message thread (BufferPool); the audio thread writes into it while
    it records (in place: the buffer keeps looping and the new sound is heard as the write head passes). */
struct BufferData
{
    BufferData() = default;
    BufferData (int capacity, double sampleRate);           // silent, len 0
    std::vector<float> L, R;                               // `capacity` samples each
    int capacity = 0;
    double sr = 44100.0;
    std::atomic<int> len { 0 };                            // samples in use
    std::atomic<bool> imported { false };                  // from a file (keeps its length); false once recorded
    std::atomic<bool> fromState { false };                 // read from a session / state file, unchanged since
    std::atomic<uint32_t> version { 0 };                   // +1 when a recording into it starts and ends
};

/** A recorded movement: points with time stamps (seconds from the first one), replayed in a loop. For a shape,
    x / y are normalised field positions; for a vertex, edit-square coordinates (0..199). Immutable. */
struct PathData
{
    std::vector<float> t, x, y;
    double duration = 0;                                   // loop length (> last t)
    bool valid() const noexcept { return ! t.empty() && duration > 0 && x.size() == t.size() && y.size() == t.size(); }
};

/** Shape and sequence tables: written by the message thread, read by the audio thread. */
struct ShapeTable
{
    std::array<std::atomic<float>, NUM_SHAPES> x {}, y {};                  // 0..1: left -> right (pan), bottom -> top (pitch)
    std::array<std::atomic<float>, NUM_SHAPES> volume {};                   // 0..1 (drawn as the shape's size), gain = volume³
    std::array<std::array<std::atomic<float>, 8>, NUM_SHAPES> quad {};      // x1 y1 x2 y2 x3 y3 x4 y4 (edit square)
    std::array<std::atomic<uint8_t>, NUM_SHAPES> mute {}, reverse {}, locked {};
    std::array<std::atomic<float>, NUM_SHAPES> regionStart {}, regionEnd {};// fractions of the buffer
    std::array<std::atomic<int32_t>, NUM_SHAPES> beats {};                  // slot length, MIN_BEATS..MAX_BEATS
    std::array<std::atomic<uint8_t>, NUM_SHAPES> slotOn {};
    std::array<std::atomic<const PathData*>, NUM_SHAPES> movePath {};       // nullptr = stays at x, y
    std::array<std::array<std::atomic<const PathData*>, 4>, NUM_SHAPES> vertexPath {};
};

/** Buffers handed over between the threads (see BufferPool). */
struct BufferSlots
{
    std::array<std::atomic<BufferData*>, NUM_SHAPES> incoming {};   // message -> audio: replaces the buffer
    std::array<std::atomic<BufferData*>, NUM_SHAPES> spare {};      // message -> audio: empty buffer for the next recording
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
    float thresholdDb = kRecThresholdOff;
    int numInputs = 2;                 // input channels the host / sound card gives (0, 1 or 2)
};

enum class SamplerState { Idle = 0, WaitingInput = 1, WaitingBeat = 2, Recording = 3 };

/** Published by the audio thread at the end of every block. */
struct Status
{
    std::array<std::atomic<float>, NUM_SHAPES> x {}, y {};                  // where each shape is (also on a path)
    std::array<std::array<std::atomic<float>, 8>, NUM_SHAPES> quad {};      // its quad now (also with vertex paths)
    std::array<std::atomic<float>, NUM_SHAPES> level {};                    // 0..1 gain now (drawing)
    std::array<std::atomic<float>, NUM_SHAPES> playPos {};                  // 0..1 in the buffer
    std::array<std::atomic<uint32_t>, NUM_SHAPES> recStarts {};             // +1 when a recording into buffer n starts
    std::atomic<int32_t> samplerState { 0 };                                // SamplerState
    std::atomic<int32_t> recSlot { -1 };                                    // slot / buffer being recorded
    std::atomic<float> recProgress { 0 };                                   // 0..1 of that recording
    std::atomic<int32_t> lastRecorded { -1 };                               // the slot that has just recorded
    std::atomic<uint8_t> playing { 0 };
    std::atomic<uint8_t> synced { 0 };                                      // tempo and transport from the host
    std::atomic<float> bpm { DEFAULT_BPM };                                 // the tempo in use (host or own)
    std::atomic<double> beat { 0 };                                         // beat position
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f };                      // max since the last read (post-master)
    std::atomic<float> inPeakL { 0.0f }, inPeakR { 0.0f };                  // SAMPLING source, max since the last read
    std::atomic<int64_t> frames { 0 };                                      // frames processed since prepare()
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

    // --- audio thread ---
    void prepare (double sampleRate);   // allocates the delay lines: call from prepareToPlay
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const Params& p) noexcept;
    void reset() noexcept;              // silence, positions back to the start (no fade)

    // --- shared with the UI and the tests ---
    /** Semitones a shape at height y (0..1) plays with these parameters (grid applied; 0 with Pitch off). */
    static double pitchFor (float y, const Params& p) noexcept;
    /** The height y (0..1) of a pitch in semitones in the range. */
    static float yForPitch (double st, const Params& p) noexcept;
    /** Gain of a shape's volume (0..1): volume cubed. */
    static float gainFor (float volume) noexcept { return volume <= 0 ? 0.0f : (volume >= 1 ? 1.0f : volume * volume * volume); }
    /** Balance of a shape at x (0..1) that keeps the stereo image: both 1 in the middle, the far side fades out. */
    static void panFor (float x, float& left, float& right) noexcept;
    /** The eight values of a quad (1H 1V 2H 2V 3H 3V 4H 4V): each vertex's distance inward from its own corner. */
    static std::array<float, 8> quadValues (const float* quad) noexcept;
    /** The flanger and tremolo settings of a quad (docs/DESIGN.md §3). */
    struct Fx { float tremRate, tremDepth, flBaseMs, flFeedback, flDepthMs, flRate, flWet; };
    static Fx fxFor (const std::array<float, 8>& v) noexcept;
    /** Samples of one slot recording at this tempo. */
    static int slotSamples (int beats, double bpm, double sampleRate) noexcept;
    /** Position (x, y) of a path at time t (seconds, looped). */
    static void pathAt (const PathData& path, double t, float& x, float& y) noexcept;

private:
    struct Head { double pos = 0; float amp = 0, step = 0; bool on = false; };
    struct Voice
    {
        BufferData* buf = nullptr;
        Head main, tail;                // tail: the previous pass, fading out after the loop point
        bool started = false;           // positioned at the start of the region
        float g = 0, gT = 0;            // volume and mute, glides to gT
        float pl = 1, pr = 1, plT = 1, prT = 1;   // balance (x), glides to plT / prT
        double rate = 1, rateT = 1;
        float fx[7] {}, fxT[7] {};      // Fx fields, glide to their targets
        double flPhase = 0, trPhase = 0;
        std::vector<float> dL, dR;      // flanger delay lines
        int dPos = 0;
        const PathData* lastMove = nullptr;
        const PathData* lastVertex[4] {};
        double moveT = 0, vertexT[4] {};
        float px = 0.5f, py = 0.5f;     // position now
        float quad[8] {};
    };

    void control (const Params& p) noexcept;
    void takeBuffers() noexcept;
    bool startRecording (const Params& p, double bpm) noexcept;
    void renderVoice (int v, float& l, float& r) noexcept;
    float readAt (const BufferData& b, const std::vector<float>& ch, double pos) const noexcept;
    void wrap (Voice& v, int s0, int s1) noexcept;
    void region (const Voice& v, int s, int& s0, int& s1) const noexcept;

    std::array<Voice, NUM_SHAPES> voice {};

    std::atomic<double> sr { 44100.0 };
    double srD = 44100.0;
    float kGlide = 0, kFx = 0, kMaster = 0, mGain = 1.0f;
    float env = 0, startStep = 0, stopStep = 0;
    bool wasPlaying = false;
    double xfadeN = 220;
    int64_t frameCounter = 0;
    int delayLen = 0;

    // clock and sampler
    double beatPos = 0, lastBeat = -1;   // lastBeat: the last beat whose edge was seen
    bool wasSyncedPlaying = false;
    SamplerState sState = SamplerState::Idle;
    int nextSlot = 0, recSlot = -1, recPos = 0, recLen = 0;
    BufferData* recBuf = nullptr;
    float inPkL = 0, inPkR = 0;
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
    /** Keeps a spare buffer ready when the next recording of shape n does not fit in its buffer. */
    void ensureCapacity (int n, int samplesNeeded, double sampleRate);

    /** Replaces a path (nullptr stops it). */
    void setMovePath (int n, std::unique_ptr<PathData> p);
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
};

} // namespace shell
