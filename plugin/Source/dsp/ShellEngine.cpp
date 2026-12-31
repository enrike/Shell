// Shell — sound engine. SPDX-License-Identifier: GPL-3.0-or-later
#include "ShellEngine.h"

#include <algorithm>
#include <cmath>

namespace shell
{

namespace
{
constexpr double kTwoPi = 6.283185307179586;
constexpr double kPi = 3.141592653589793;

float clampf (float v, float lo, float hi) noexcept { return ! (v >= lo) ? lo   /* also NaN */ : (v > hi ? hi : v); }

float hermite (float xm1, float x0, float x1, float x2, float t) noexcept
{
    const float c = (x1 - xm1) * 0.5f;
    const float v = x0 - x1;
    const float w = c + v;
    const float a = w + v + (x2 - x0) * 0.5f;
    const float b = w + a;
    return ((a * t - b) * t + c) * t + x0;
}

void raisePeak (std::atomic<float>& a, float v) noexcept
{
    if (v > a.load (std::memory_order_relaxed)) a.store (v, std::memory_order_relaxed);
}

bool sameRate (double a, double b) noexcept { return std::abs (a - b) < 1e-6; }
} // namespace

float dbToGain (float db) noexcept { return db <= MIN_DB ? 0.0f : std::pow (10.0f, db / 20.0f); }

BufferData::BufferData (int cap, double sampleRate)
    : L ((size_t) std::max (0, cap), 0.0f), R ((size_t) std::max (0, cap), 0.0f), capacity (std::max (0, cap)), sr (sampleRate)
{
}

// ---------------------------------------------------------------- static helpers
double ShellEngine::pitchFor (float y, const Params& p) noexcept
{
    if (! p.pitchOn) return 0.0;
    const double lo = p.pitchMin, hi = std::max ((double) p.pitchMax, lo + 1.0);
    const double st = lo + (double) clampf (y, 0.0f, 1.0f) * (hi - lo);
    return quantisePitch (p.pitchGrid, p.scale, st, lo, hi);
}

void ShellEngine::panFor (float x, float& left, float& right) noexcept
{
    const float a = clampf (x, 0.0f, 1.0f) * 1.5707963f;   // 0..pi/2
    left = std::min (1.0f, 1.4142136f * std::cos (a));
    right = std::min (1.0f, 1.4142136f * std::sin (a));
}

float ShellEngine::yForPitch (double st, const Params& p) noexcept
{
    const double lo = p.pitchMin, hi = std::max ((double) p.pitchMax, lo + 1.0);
    return clampf ((float) ((st - lo) / (hi - lo)), 0.0f, 1.0f);
}

std::array<float, 8> ShellEngine::quadValues (const float* q) noexcept
{
    const float E = EDIT_SIZE;
    return { std::abs (q[0]),     std::abs (q[1]),       // 1H 1V: vertex 1 from the top left corner
             std::abs (E - q[2]), std::abs (q[3]),       // 2H 2V: vertex 2 from the top right corner
             std::abs (E - q[4]), std::abs (E - q[5]),   // 3H 3V: vertex 3 from the bottom right corner
             std::abs (q[6]),     std::abs (E - q[7]) }; // 4H 4V: vertex 4 from the bottom left corner (4V unused)
}

float ShellEngine::copyLevel (const float* quad, int k) noexcept
{
    const auto v = quadValues (quad);
    return clampf (std::hypot (v[(size_t) (2 * k)], v[(size_t) (2 * k + 1)]) / EDIT_SIZE, 0.0f, 1.0f);
}

double ShellEngine::copyBeats (float x) noexcept { return std::round (clampf (x / EDIT_SIZE, 0.0f, 1.0f) * COPY_MAX_BEATS * 4.0) / 4.0; }

double ShellEngine::copyInterval (float y, double shapeSt, const Params& p) noexcept
{
    if (! p.pitchOn) return 0.0;
    const double st = std::round ((1.0 - 2.0 * (double) clampf (y / EDIT_SIZE, 0.0f, 1.0f)) * COPY_MAX_ST);
    if (p.pitchGrid != PitchGrid::Scale) return st;
    const double lo = p.pitchMin - COPY_MAX_ST - 1.0, hi = p.pitchMax + COPY_MAX_ST + 1.0;   // out of the range too: always a note of the scale
    return quantisePitch (p.pitchGrid, p.scale, shapeSt + st, lo, hi) - shapeSt;
}

ShellEngine::Fx ShellEngine::fxFor (const std::array<float, 8>& v) noexcept
{
    Fx f;
    f.tremRate   = 0.1f * v[0];                          // Hz
    f.tremDepth  = clampf (v[1] / 200.0f, 0.0f, 1.0f);
    f.flBaseMs   = 0.15f * v[2];
    f.flFeedback = clampf (v[3] / 200.0f, 0.0f, 0.9f);   // below 1, so it never runs away
    f.flDepthMs  = 0.15f * v[4];
    f.flRate     = 0.15f * v[5];                         // Hz
    f.flWet      = clampf (v[6] / 200.0f, 0.0f, 1.0f);
    return f;
}

void ShellEngine::fillSound (float lightness, float saturation, float alpha, float& tone, float& drive) noexcept
{
    const float a = clampf (alpha, 0.0f, 1.0f);
    tone = clampf ((lightness - 0.5f) * 2.0f, -1.0f, 1.0f) * a;
    drive = clampf (saturation, 0.0f, 1.0f) * a;
}

float ShellEngine::stereoFor (float hue, float saturation, float alpha) noexcept
{
    float h = hue - std::floor (hue);   // 0..1, red = 0
    if (h > 0.5f) h -= 1.0f;            // -0.5..0.5: the circle round red
    return clampf (2.0f * h, -1.0f, 1.0f) * clampf (saturation, 0.0f, 1.0f) * clampf (alpha, 0.0f, 1.0f);
}

float ShellEngine::speedFor (float rotation) noexcept
{
    return std::pow (4.0f, clampf (rotation, MIN_ROTATION, MAX_ROTATION) / 180.0f);
}

double ShellEngine::delayBeatsFor (float n) noexcept
{
    static constexpr double steps[8] = { 1.0 / 16, 1.0 / 8, 3.0 / 16, 1.0 / 4, 3.0 / 8, 1.0 / 2, 3.0 / 4, 1.0 };
    return steps[std::clamp ((int) std::lround (clampf (n, 0.0f, 1.0f) * 7.0f), 0, 7)];
}

double ShellEngine::stutterBeatsFor (float n) noexcept
{
    static constexpr double steps[5] = { 1.0 / 32, 1.0 / 16, 1.0 / 8, 1.0 / 4, 1.0 / 2 };
    if (n < 0.1f) return 0.0;
    return steps[std::clamp ((int) ((clampf (n, 0.1f, 1.0f) - 0.1f) / 0.9f * 5.0f), 0, 4)];
}

int ShellEngine::slotSamples (int beats, double bpm, double sampleRate, int unit) noexcept
{
    beats = std::clamp (beats, MIN_BEATS, MAX_BEATS);
    bpm = std::max (1.0, bpm);
    return (int) std::lround ((double) beats * (double) std::clamp (unit, 1, BEATS_PER_BAR) * 60.0 / bpm * sampleRate);
}

void ShellEngine::pathAt (const PathData& path, double t, float& x, float& y) noexcept
{
    if (! path.valid()) return;
    t = std::fmod (t, path.duration);
    if (t < 0) t += path.duration;
    const auto& T = path.t;
    const size_t n = T.size();
    // every comparison on the same float: a double just below the last time can round up to it, and then
    // upper_bound would return the end (a read past the path, found by AddressSanitizer)
    const float tf = (float) t;
    if (n == 1 || tf <= T[0]) { x = path.x[0]; y = path.y[0]; return; }
    if (tf >= T[n - 1]) { x = path.x[n - 1]; y = path.y[n - 1]; return; }
    const size_t i = (size_t) (std::upper_bound (T.begin(), T.end(), tf) - T.begin());   // T[i-1] <= tf < T[i], 1 <= i <= n-1
    const size_t a = i - 1;
    const float span = T[i] - T[a];
    const float f = span > 0 ? (tf - T[a]) / span : 0.0f;
    x = path.x[a] + (path.x[i] - path.x[a]) * f;
    y = path.y[a] + (path.y[i] - path.y[a]) * f;
}

// ---------------------------------------------------------------- engine
ShellEngine::ShellEngine()
{
    for (int n = 0; n < NUM_SHAPES; ++n)
    {
        shapes.x[(size_t) n] = 0.5f;
        shapes.y[(size_t) n] = 0.5f;
        shapes.volume[(size_t) n] = DEFAULT_VOLUME;
        shapes.moveSpeed[(size_t) n] = 1.0f;
        const float sq[8] = { 0, 0, EDIT_SIZE, 0, EDIT_SIZE, EDIT_SIZE, 0, EDIT_SIZE };
        for (int k = 0; k < 8; ++k) { shapes.quad[(size_t) n][(size_t) k] = sq[k]; status.quad[(size_t) n][(size_t) k] = sq[k]; }
        shapes.regionStart[(size_t) n] = 0.0f;
        shapes.regionEnd[(size_t) n] = 1.0f;
        shapes.beats[(size_t) n] = DEFAULT_BEATS;
        shapes.slotOn[(size_t) n] = 1;
        status.x[(size_t) n] = 0.5f;
        status.y[(size_t) n] = 0.5f;
    }
}

bool ShellEngine::prepare (double sampleRate)
{
    const double newRate = sampleRate > 0 && std::isfinite (sampleRate) ? sampleRate : 44100.0;
    const bool recording = sState == SamplerState::Recording && recBuf != nullptr;
    if (recording) discardRecording();
    const bool cut = recording && ! sameRate (newRate, srD);
    if (cut) samplingHeld = true;
    srD = newRate;
    sr.store (srD);
    kGlide = (float) (1.0 - std::exp (-1.0 / (GLIDE_S * srD)));
    kFx = (float) (1.0 - std::exp (-1.0 / (FX_GLIDE_S * srD)));
    kMaster = (float) (1.0 - std::exp (-1.0 / (TAU_MASTER * srD)));
    startStep = (float) (1.0 / (START_S * srD));
    stopStep = (float) (1.0 / (STOP_S * srD));
    xfadeN = std::max (1.0, LOOP_XFADE_S * srD);
    delayLen = (int) (MAX_DELAY_S * srD) + 4;
    histLen = (int) (HISTORY_S * srD) + 4;
    stutLen = (int) (STUTTER_S * srD) + 4;
    swStep = (float) (1.0 / (0.005 * srD));
    for (auto& v : voice)
    {
        v.dL.assign ((size_t) delayLen, 0.0f);
        v.dR.assign ((size_t) delayLen, 0.0f);
        v.hL.assign ((size_t) histLen, 0.0f);
        v.hR.assign ((size_t) histLen, 0.0f);
        v.stL.assign ((size_t) stutLen, 0.0f);
        v.stR.assign ((size_t) stutLen, 0.0f);
    }
    const auto late = (size_t) std::max (1, latency());
    lateL.assign (late, 0.0f);
    lateR.assign (late, 0.0f);
    lateEdge.assign (late, (uint8_t) 0);
    frameCounter = 0;
    status.frames = 0;
    reset();
    return cut;
}

void ShellEngine::reset() noexcept
{
    for (auto& v : voice)
    {
        v.main = {};
        v.tail = v.oldMain = v.oldTail = {};
        v.oldCopies = {};
        v.old = nullptr;
        v.fadeIn = false;
        v.started = false;
        v.g = v.gT = 0;
        v.pl = v.pr = v.plT = v.prT = 1;
        std::fill (std::begin (v.fx), std::end (v.fx), 0.0f);
        std::fill (std::begin (v.fxT), std::end (v.fxT), 0.0f);
        v.flPhase = v.trPhase = 0;
        std::fill (v.dL.begin(), v.dL.end(), 0.0f);
        std::fill (v.dR.begin(), v.dR.end(), 0.0f);
        v.dPos = 0;
        v.tone = v.toneT = v.drive = v.driveT = v.stereo = v.stereoT = 0;
        v.speed = v.speedT = 1;
        v.toneL.clear();
        v.toneR.clear();
        v.sw = 1;
        clearEffect (v);
        v.rng = 0x9e3779b9u * (uint32_t) (&v - voice.data() + 1);
    }
    limiter.prepare (srD);
    cutL.prepare (srD);
    cutR.prepare (srD);
    std::fill (lateL.begin(), lateL.end(), 0.0f);
    std::fill (lateR.begin(), lateR.end(), 0.0f);
    std::fill (lateEdge.begin(), lateEdge.end(), (uint8_t) 0);
    latePos = 0;
    env = 0;
    wasPlaying = false;
    beatPos = 0;
    sState = SamplerState::Idle;
    recSlot = -1;
    recBuf = nullptr;
    recPos = recLen = 0;
    scopeCount = 0;
    scopeEvery = std::max (1, (int) std::lround (srD / Status::SCOPE_RATE));
    for (auto& v : voice) v.scopeSum = 0;
    for (auto& ring : status.scope) for (auto& point : ring) point.store (0.0f, std::memory_order_relaxed);
    nextSlot = nextShape = 0;
    status.samplerState = 0;
    status.recSlot = -1;
}

void ShellEngine::LowCut::prepare (double sampleRate) noexcept
{
    const double w = std::tan (kPi * LOW_CUT_HZ / sampleRate), d = 1.0 + std::sqrt (2.0) * w + w * w;
    b = 1.0 / d;
    a1 = 2.0 * (w * w - 1.0) / d;
    a2 = (1.0 - std::sqrt (2.0) * w + w * w) / d;
    z1 = z2 = 0;
}

void ShellEngine::takeBuffers() noexcept
{
    for (int n = 0; n < NUM_SHAPES; ++n)
    {
        BufferData* b = buffers.incoming[(size_t) n].exchange (nullptr);
        if (b == nullptr) continue;
        auto& v = voice[(size_t) n];
        v.buf = b;
        v.started = false;
        v.startAhead = 0;
    }
}

bool ShellEngine::startRecording (const Params&, double bpm) noexcept
{
    // the slot gives the length, the next buffer that is not locked gets the sound: eight slots can fill one buffer, or two slots the eight
    int slot = -1;
    for (int k = 0; k < NUM_SHAPES && slot < 0; ++k)
        if (const int s = (nextSlot + k) % NUM_SHAPES; shapes.slotOn[(size_t) s].load (std::memory_order_relaxed) != 0) slot = s;
    if (slot < 0) return false;
    const int slotBeats = shapes.beats[(size_t) slot].load (std::memory_order_relaxed);
    const int need = slotSamples (slotBeats, bpm, srD, shapes.slotUnit.load (std::memory_order_relaxed));
    // a blank buffer: one with room, else the biggest (the sound is cut, the slot still lasts what it says)
    int best = -1, room = 1;
    for (int k = 0; k < BufferSlots::NUM_BLANKS; ++k)
        if (const auto* b = buffers.blank[(size_t) k].load(); b != nullptr && sameRate (b->sr, srD) && b->capacity > room && room < need) { best = k; room = b->capacity; }
    BufferData* b = best >= 0 ? buffers.blank[(size_t) best].exchange (nullptr) : nullptr;
    if (b == nullptr || ! sameRate (b->sr, srD) || b->capacity < 2) return false;   // the message thread may have changed it: at the next beat
    b->version.fetch_add (1, std::memory_order_relaxed);
    b->len.store (0, std::memory_order_relaxed);
    b->imported.store (false, std::memory_order_relaxed);
    b->fromState.store (false, std::memory_order_relaxed);
    recBuf = b;
    recSlot = slot;
    recPos = 0;
    recLen = need;
    status.recBeats.store (slotBeats, std::memory_order_relaxed);
    sState = SamplerState::Recording;
    return true;
}

void ShellEngine::finishRecording() noexcept
{
    BufferData* b = recBuf;
    const int slot = recSlot;
    recBuf = nullptr;
    recSlot = -1;
    nextSlot = (slot + 1) % NUM_SHAPES;
    b->len.store (std::min (recLen, b->capacity), std::memory_order_relaxed);
    b->ends.make (b->L.data(), b->R.data(), b->len.load (std::memory_order_relaxed), b->sr);
    b->version.fetch_add (1, std::memory_order_relaxed);
    status.lastRecorded.store (slot, std::memory_order_relaxed);

    for (int k = 0; k < NUM_SHAPES; ++k)
    {
        const int n = (nextShape + k) % NUM_SHAPES;
        if (shapes.locked[(size_t) n].load (std::memory_order_relaxed) != 0) continue;
        auto& v = voice[(size_t) n];
        giveBack (v.old);   // two recordings within a few ms: not with slots of a beat
        v.old = v.buf;
        v.oldMain = v.started ? v.main : Head {};
        v.oldTail = v.started ? v.tail : Head {};
        v.oldMain.rate = v.rate;
        v.oldMain.on = v.started;
        v.oldMain.amp *= v.copyNorm;
        v.oldTail.amp *= v.copyNorm;
        v.oldMain.step = v.oldTail.step = (float) (-1.0 / xfadeN);
        for (int c = 0; c < 4; ++c)
            for (int t = 0; t < 2; ++t)
            {
                auto& h = v.oldCopies[(size_t) (2 * c + t)];
                h = t == 0 ? v.copies[(size_t) c].head : v.copies[(size_t) c].tail;
                h.on = h.on && v.started;
                h.amp *= v.fx[c] * v.copyNorm;
                h.step = (float) (-h.amp / xfadeN);
            }
        v.buf = b;
        v.started = false;
        v.startAhead = latency();   // its beat was that long ago
        v.fadeIn = true;
        nextShape = (n + 1) % NUM_SHAPES;
        status.recFrom[(size_t) n].store (slot, std::memory_order_relaxed);
        status.placed[(size_t) n].fetch_add (1, std::memory_order_relaxed);
        return;
    }
    giveBack (b);   // every shape is locked (the model always leaves one)
}

void ShellEngine::discardRecording() noexcept
{
    if (recBuf == nullptr) return;
    recBuf->version.fetch_add (1, std::memory_order_relaxed);
    giveBack (recBuf);
    recBuf = nullptr;
    recSlot = -1;
}

void ShellEngine::giveBack (BufferData* b) noexcept
{
    if (b == nullptr) return;
    const int size = buffers.blankSize.load (std::memory_order_relaxed);
    if (! sameRate (b->sr, srD) || b->capacity < size || b->capacity / 4 > size) return;   // of no use, or too big to keep: collect() frees it
    for (auto& place : buffers.blank)
        if (BufferData* none = nullptr; place.compare_exchange_strong (none, b)) return;
}

void ShellEngine::control (const Params& p) noexcept
{
    const double dt = (double) CONTROL_N / srD;
    for (int n = 0; n < NUM_SHAPES; ++n)
    {
        auto& v = voice[(size_t) n];
        const size_t i = (size_t) n;

        float px = shapes.x[i].load (std::memory_order_relaxed), py = shapes.y[i].load (std::memory_order_relaxed);
        const double step = dt * (double) clampf (shapes.moveSpeed[i].load (std::memory_order_relaxed), 0.0f, MAX_MOVE_SPEED);
        const PathData* mp = shapes.movePath[i].load (std::memory_order_acquire);
        if (const uint32_t id = mp != nullptr ? mp->id : 0; id != v.lastMove) { v.lastMove = id; v.moveT = 0; }
        if (mp != nullptr && mp->valid())
        {
            pathAt (*mp, v.moveT, px, py);
            v.moveT = std::fmod (v.moveT + step, mp->duration);
        }
        v.px = clampf (px, 0.0f, 1.0f);
        v.py = clampf (py, 0.0f, 1.0f);

        for (int k = 0; k < 4; ++k)
        {
            float qx = shapes.quad[i][(size_t) (2 * k)].load (std::memory_order_relaxed);
            float qy = shapes.quad[i][(size_t) (2 * k + 1)].load (std::memory_order_relaxed);
            const PathData* vp = shapes.vertexPath[i][(size_t) k].load (std::memory_order_acquire);
            if (const uint32_t id = vp != nullptr ? vp->id : 0; id != v.lastVertex[k]) { v.lastVertex[k] = id; v.vertexT[k] = 0; }
            if (vp != nullptr && vp->valid())
            {
                pathAt (*vp, v.vertexT[k], qx, qy);
                v.vertexT[k] = std::fmod (v.vertexT[k] + step, vp->duration);
            }
            v.quad[2 * k] = qx;
            v.quad[2 * k + 1] = qy;
        }

        const double st = pitchFor (v.py, p);
        for (int k = 0; k < 4; ++k)
        {
            v.copyBeats[k] = copyBeats (v.quad[2 * k]);
            v.copySt[k] = copyInterval (v.quad[2 * k + 1], st, p);
        }
        const double bufSr = v.buf != nullptr ? v.buf->sr : srD;
        double rate = std::exp2 (st / 12.0) * bufSr / srD;
        if (shapes.reverse[i].load (std::memory_order_relaxed) != 0) rate = -rate;
        v.baseRate = rate;
        v.detune = p.pitchOn ? clampf (shapes.detune[i].load (std::memory_order_relaxed), 0.0f, DETUNE_MAX_ST) : 0.0f;   // after the grid
        v.rateT = detuned (v);
        v.gT = shapes.mute[i].load (std::memory_order_relaxed) != 0 ? 0.0f : gainFor (shapes.volume[i].load (std::memory_order_relaxed));
        panFor (v.px, v.plT, v.prT);

        v.modeT = std::clamp ((int) shapes.effect[i].load (std::memory_order_relaxed), 0, kNumEffects - 1);
        effectsOn = p.effectsOn;
        smoothLoops = p.smoothLoops;
        fxTargets (v, n);
        v.speedT = speedFor (shapes.rotation[i].load (std::memory_order_relaxed));
        v.toneT = p.effectsOn ? shapes.tone[i].load (std::memory_order_relaxed) : 0.0f;
        v.driveT = p.effectsOn ? shapes.drive[i].load (std::memory_order_relaxed) : 0.0f;
        v.stereoT = p.effectsOn ? clampf (shapes.stereo[i].load (std::memory_order_relaxed), -1.0f, 1.0f) : 0.0f;

        // coefficients at control rate, from the gliding values
        const float nyq = (float) (0.45 * srD);
        auto gOf = [&] (float hz) { return (float) std::tan (3.141592653589793 * (double) clampf (hz, 10.0f, nyq) / srD); };
        if (v.mode == (int) EffectMode::FilterDelay)
        {
            const float lfo = (float) std::sin (v.lfoPhase) * v.fx[3] * 3.0f;   // octaves
            // the right channel's LFO at the fill's stereo phase
            const bool split = std::abs (v.stereo) > 1.0e-4f;
            const float lfoR = split ? (float) std::sin (v.lfoPhase + kPi * (double) v.stereo) * v.fx[3] * 3.0f : lfo;
            v.lfoPhase += kTwoPi * (0.05 * std::pow (200.0, (double) v.fx[4])) * (double) v.speed * dt;
            if (v.lfoPhase >= kTwoPi) v.lfoPhase -= kTwoPi;
            const float lpHz = 20000.0f * std::pow (150.0f / 20000.0f, v.fx[0]);
            const float hpHz = 20.0f * std::pow (4000.0f / 20.0f, v.fx[2]);
            const float q = 0.707f + 9.3f * v.fx[1] * v.fx[1];
            v.lpG = gOf (lpHz * std::exp2 (lfo));
            v.hpG = gOf (hpHz * std::exp2 (lfo));
            v.lpGR = split ? gOf (lpHz * std::exp2 (lfoR)) : v.lpG;
            v.hpGR = split ? gOf (hpHz * std::exp2 (lfoR)) : v.hpG;
            v.lpK = v.hpK = 1.0f / q;
            v.filtMix = clampf (std::max ({ v.fx[0], v.fx[1], v.fx[2], v.fx[3] }) * 50.0f, 0.0f, 1.0f);
            v.dTimeT = (float) clampf ((float) (delayBeatsFor (v.fxT[5]) * 60.0 / std::max (1.0, curBpm) * srD), 1.0f, (float) histLen - 4.0f);
        }
        v.toneLow = v.tone < 0;
        v.toneG = gOf (v.toneLow ? 20000.0f * std::pow (300.0f / 20000.0f, -v.tone) : 20.0f * std::pow (3000.0f / 20.0f, v.tone));
        v.toneK = 1.414f;
        v.toneMix = clampf (std::abs (v.tone) * 50.0f, 0.0f, 1.0f);
    }
}

void ShellEngine::fxTargets (Voice& v, int n) noexcept
{
    if (! effectsOn) { std::fill (std::begin (v.fxT), std::end (v.fxT), 0.0f); return; }
    const auto vals = quadValues (v.quad);
    if (v.mode == (int) EffectMode::FlangerTremolo)
    {
        const Fx f = fxFor (vals);
        const float t[8] = { f.tremRate, f.tremDepth, f.flBaseMs, f.flFeedback, f.flDepthMs, f.flRate, f.flWet, 0.0f };
        std::copy (std::begin (t), std::end (t), std::begin (v.fxT));
    }
    else if (v.mode == (int) EffectMode::Copies)
        for (int k = 0; k < 8; ++k) v.fxT[k] = k < 4 ? copyLevel (v.quad, k) : 0.0f;
    else
        for (int k = 0; k < 8; ++k) v.fxT[k] = clampf (vals[(size_t) k] / EDIT_SIZE, 0.0f, 1.0f);
    (void) n;
}

void ShellEngine::clearEffect (Voice& v) noexcept
{
    v.lpL.clear(); v.lpR.clear(); v.hpL.clear(); v.hpR.clear();
    v.filtMix = 0;
    v.lfoPhase = 0;
    std::fill (v.hL.begin(), v.hL.end(), 0.0f);
    std::fill (v.hR.begin(), v.hR.end(), 0.0f);
    v.hPos = 0;
    v.sliceIdx = -1;
    v.repeating = false;
    v.slicePhase = 0;
    v.repeats = v.written = 0;
    v.stG = 0;
    for (auto& gr : v.grains) gr.on = false;
    v.grainWait = 0;
    std::fill (v.dL.begin(), v.dL.end(), 0.0f);
    std::fill (v.dR.begin(), v.dR.end(), 0.0f);
    v.flPhase = v.trPhase = 0;
    v.copies = {};
    v.copyNorm = 1;
}

float ShellEngine::nextRandom (Voice& v) noexcept
{
    uint32_t x = v.rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    v.rng = x;
    return (float) (x >> 8) * (1.0f / 16777216.0f);
}

void ShellEngine::effectFilterDelay (Voice& v, float& l, float& r) noexcept
{
    // low-pass then high-pass (both with the resonance), then a tempo-synced ping-pong delay
    float yL = l, yR = r;
    if (v.filtMix > 0)
    {
        float lo, hi, lo2, hi2;
        v.lpL.run (l, v.lpG, v.lpK, lo, hi);
        v.hpL.run (lo, v.hpG, v.hpK, lo2, hi2);
        yL = l + v.filtMix * (hi2 - l);
        v.lpR.run (r, v.lpGR, v.lpK, lo, hi);
        v.hpR.run (lo, v.hpGR, v.hpK, lo2, hi2);
        yR = r + v.filtMix * (hi2 - r);
    }
    v.dTime += (v.dTimeT - v.dTime) * kFx;
    double rp = (double) v.hPos - (double) v.dTime;
    while (rp < 0) rp += histLen;
    const int i0 = (int) rp % histLen, i1 = (i0 + 1) % histLen;
    const float fr = (float) (rp - std::floor (rp));
    const float dL = v.hL[(size_t) i0] + (v.hL[(size_t) i1] - v.hL[(size_t) i0]) * fr;
    const float dR = v.hR[(size_t) i0] + (v.hR[(size_t) i1] - v.hR[(size_t) i0]) * fr;
    const float fb = v.fx[7] * 0.9f;
    v.hL[(size_t) v.hPos] = yL + fb * dR;   // ping-pong: each side feeds the other
    v.hR[(size_t) v.hPos] = yR + fb * dL;
    if (++v.hPos >= histLen) v.hPos = 0;
    l = yL + v.fx[6] * dL;
    r = yR + v.fx[6] * dR;
}

void ShellEngine::effectGranular (Voice& v, float& l, float& r) noexcept
{
    // the live sound goes into the history; the stutter repeats the last slice on the beat grid; grains read the history
    v.hL[(size_t) v.hPos] = l;
    v.hR[(size_t) v.hPos] = r;
    if (v.written < histLen) ++v.written;

    const double sliceBeats = stutterBeatsFor (v.fxT[0]);
    if (sliceBeats > 0 && beatRunning)
    {
        const auto idx = (int64_t) std::floor (curBeat / sliceBeats);
        if (idx != v.sliceIdx)
        {
            v.sliceIdx = idx;
            // a beat repeat: a slice repeats for at most one beat, then a live slice plays (and can be caught next)
            const int len = std::clamp ((int) std::lround (sliceBeats * 60.0 / std::max (1.0, curBpm) * srD), 16, stutLen - 1);
            const int maxRepeats = std::max (1, (int) std::lround (1.0 / sliceBeats) - 1);
            bool rep = nextRandom (v) < v.fx[1] && v.written >= len;
            if (v.repeating && v.repeats >= maxRepeats) rep = false;
            v.repeats = rep && v.repeating ? v.repeats + 1 : 0;
            if (rep && ! v.repeating)
            {
                // keep the slice that has just played
                v.sliceLen = len;
                for (int k = 0; k < v.sliceLen; ++k)
                {
                    int h = v.hPos - v.sliceLen + k;
                    while (h < 0) h += histLen;
                    v.stL[(size_t) k] = v.hL[(size_t) h];
                    v.stR[(size_t) k] = v.hR[(size_t) h];
                }
            }
            v.repeating = rep;
            v.slicePhase = 0;
        }
    }
    else
        v.repeating = false;
    const float stStep = (float) (1.0 / (0.003 * srD));
    v.stG = v.repeating ? std::min (1.0f, v.stG + stStep) : std::max (0.0f, v.stG - stStep);
    float yL = l, yR = r;
    if (v.stG > 0)
    {
        const int k = v.slicePhase % std::max (1, v.sliceLen);
        yL = l + v.stG * (v.stL[(size_t) k] - l);
        yR = r + v.stG * (v.stR[(size_t) k] - r);
    }
    if (++v.slicePhase >= v.sliceLen) v.slicePhase = 0;

    // grains
    const float density = v.fx[3] > 0.002f ? std::pow (60.0f, v.fx[3]) * v.speed : 0.0f;   // grains per second
    const float sizeS = 0.010f * std::pow (25.0f, v.fx[2]);                                 // 10 .. 250 ms
    if (density > 0 && --v.grainWait <= 0)
    {
        v.grainWait = std::max (1, (int) (srD / density * (0.5 + nextRandom (v))));
        for (auto& gr : v.grains)
            if (! gr.on)
            {
                gr.len = std::max (16, (int) (sizeS * srD));
                const float st = (nextRandom (v) * 2.0f - 1.0f) * 12.0f * v.fx[5];
                gr.rate = std::exp2 (st / 12.0) * (nextRandom (v) < v.fx[7] ? -1.0 : 1.0);
                const double back = (double) nextRandom (v) * v.fx[4] * srD + gr.len * std::max (1.0, std::abs (gr.rate)) + 16.0;
                gr.pos = (double) v.hPos - std::min (back, (double) histLen - 8.0);
                if (gr.pos < 0) gr.pos += histLen;
                gr.age = 0;
                gr.on = true;
                // the fill's stereo phase spreads the grains: each one somewhere in +-|stereo| (balance)
                const float spread = std::abs (v.stereo);
                const float pan = spread > 1.0e-4f ? (nextRandom (v) * 2.0f - 1.0f) * spread : 0.0f;
                gr.gL = std::min (1.0f, 1.0f - pan);
                gr.gR = std::min (1.0f, 1.0f + pan);
                break;
            }
    }
    float gL = 0, gR = 0;
    for (auto& gr : v.grains)
    {
        if (! gr.on) continue;
        const float w = 0.5f - 0.5f * (float) std::cos (kTwoPi * gr.age / gr.len);
        const int i0 = (int) gr.pos, i1 = (i0 + 1) % histLen;
        const float fr = (float) (gr.pos - i0);
        gL += (v.hL[(size_t) i0] + (v.hL[(size_t) i1] - v.hL[(size_t) i0]) * fr) * w * gr.gL;
        gR += (v.hR[(size_t) i0] + (v.hR[(size_t) i1] - v.hR[(size_t) i0]) * fr) * w * gr.gR;
        gr.pos += gr.rate;
        if (gr.pos >= histLen) gr.pos -= histLen;
        if (gr.pos < 0) gr.pos += histLen;
        if (++gr.age >= gr.len) gr.on = false;
    }
    const float norm = 1.0f / std::sqrt (std::max (1.0f, density * sizeS * 0.5f));
    if (++v.hPos >= histLen) v.hPos = 0;
    l = yL + v.fx[6] * gL * norm;
    r = yR + v.fx[6] * gR * norm;
}

void ShellEngine::readAt (const BufferData& b, double pos, double rate, float& l, float& r, bool copy) const noexcept
{
    const int len = b.len.load (std::memory_order_relaxed);
    // past an end the sound goes on with its last period (LoopEnds.h): the pass that ends fades out over that, without a knock
    auto outside = [&b, len] (int k, float& x, float& y) { b.ends.sample (b.L.data(), b.R.data(), len, k, x, y); };
    // faster than recorded: without aliasing (CleanReader.h)
    const float clean = ixi::CleanReader::mix (rate);
    float cl = 0, cr = 0;
    if (clean > 0 && copy) copyReader.read (b.L.data(), b.R.data(), len, pos, rate, cl, cr, outside);
    else if (clean > 0) cleanReader.read (b.L.data(), b.R.data(), len, pos, rate, cl, cr, outside);
    if (clean >= 1.0f) { l = cl; r = cr; return; }

    const int i = (int) std::floor (pos);
    const float t = (float) (pos - i);
    float x[4], y[4];
    for (int n = 0; n < 4; ++n)
    {
        const int k = i - 1 + n;
        if (k >= 0 && k < len) { x[n] = b.L[(size_t) k]; y[n] = b.R[(size_t) k]; }
        else outside (k, x[n], y[n]);
    }
    l = hermite (x[0], x[1], x[2], x[3], t);
    r = hermite (y[0], y[1], y[2], y[3], t);
    if (clean > 0) { l += (cl - l) * clean; r += (cr - r) * clean; }
}

void ShellEngine::region (const Voice& v, int len, int& s0, int& s1) const noexcept
{
    const size_t n = (size_t) (&v - voice.data());
    float a = clampf (shapes.regionStart[n].load (std::memory_order_relaxed), 0.0f, 1.0f);
    float b = clampf (shapes.regionEnd[n].load (std::memory_order_relaxed), 0.0f, 1.0f);
    if (b < a) std::swap (a, b);
    s0 = (int) std::floor ((double) a * len);
    s1 = (int) std::ceil ((double) b * len);
    s0 = std::clamp (s0, 0, len);
    s1 = std::clamp (s1, 0, len);
    if (s1 - s0 < 2) { s0 = 0; s1 = len; }
}

double ShellEngine::detuned (const Voice& v) noexcept
{
    return v.detune > 0 ? v.baseRate * std::exp2 ((double) (v.detuneDraw * v.detune) / 12.0) : v.baseRate;
}

void ShellEngine::drawDetune (Voice& v) noexcept
{
    if (v.detune <= 0) return;
    v.detuneDraw = nextRandom (v) * 2.0f - 1.0f;
    v.rate = v.rateT = detuned (v);
}

void ShellEngine::fitLoop (Voice& v, const BufferData& b, int s0, int s1) noexcept
{
    if (! smoothLoops) { v.stretch = 0; v.stretchOf = nullptr; return; }
    const uint32_t version = b.version.load (std::memory_order_relaxed);
    const bool back = v.rate < 0;
    if (v.stretchOf == &b && v.stretchVersion == version && v.stretchFrom == s0 && v.stretchTo == s1 && v.stretchBack == back) return;
    if (stretchDone) return;   // in one of the next control periods, not eight at once
    stretchDone = true;
    v.stretch = b.ends.stretch (b.L.data(), b.R.data(), b.len.load (std::memory_order_relaxed), s0, s1, back, b.sr);
    v.stretchOf = &b;
    v.stretchVersion = version;
    v.stretchFrom = s0;
    v.stretchTo = s1;
    v.stretchBack = back;
}

void ShellEngine::wrap (Voice& v, int s0, int s1) noexcept
{
    const double span = (double) (s1 - s0), pos = v.main.pos;
    const double lo = v.rate < 0 ? s0 - v.stretch : s0, hi = v.rate < 0 ? s1 : s1 + v.stretch;
    if (pos >= lo && pos < hi) return;
    if (v.tail.on && v.main.amp < 1.0f) return;   // the region dragged over it twice in 5 ms: the first crossfade ends before, or it is cut with a click
    // The end of a pass (or the region or the buffer changed). The next one starts exactly there, so a pass lasts the region
    // divided by the rate; the one that ends fades out under it over what comes after its end (readAt).
    double fade = std::min (xfadeN, 0.5 * span / std::max (1.0e-6, std::abs (v.rate)));   // over before the next end
    fade = std::max (1.0, fade);
    v.tail = v.main;
    v.tail.rate = v.rate * (span + v.stretch) / span;   // it ends at its own pitch
    v.tail.step = -v.tail.amp / (float) fade;
    v.tail.on = v.tail.amp > 0;
    v.main.pos = pos >= hi ? s0 + std::fmod (pos - hi, span) : std::max ((double) s0, s1 - std::max (1.0e-9, std::fmod (lo - pos, span)));
    v.main.amp = 0;
    v.main.step = (float) (1.0 / fade);
    drawDetune (v);
}

void ShellEngine::renderCopies (Voice& v, const BufferData& b, int s0, int s1, float& outL, float& outR) noexcept
{
    const double span = (double) (s1 - s0), reach = span + v.stretch, speed = std::max (1.0e-6, std::abs (v.rate));
    const double pass = span / speed;   // samples of output
    const bool back = v.rate < 0;
    const double now = std::clamp ((back ? s1 - v.main.pos : v.main.pos - s0) / reach, 0.0, 1.0);   // how far the loop is in this pass
    float power = 1;
    for (int k = 0; k < 4; ++k)
    {
        auto& c = v.copies[(size_t) k];
        const float level = v.fx[k];
        power += level * level;
        if (level < 1.0e-4f && v.fxT[k] < 1.0e-4f) { c.head.on = c.tail.on = false; c.waiting = false; continue; }

        // How late it is counts from the start of its own pass, so that it holds while the pitch of the shape glides
        auto phase = [&] { const double u = now - c.shift; return u < 0 ? u + 1.0 : u; };
        double u = phase();
        const bool again = u < c.last - 0.5;
        if (again || c.beats != v.copyBeats[k] || ! c.head.on)
        {
            c.beats = v.copyBeats[k];
            c.shift = std::fmod (c.beats * 60.0 / std::max (1.0, curBpm) * srD / pass, 1.0);
            u = phase();
        }
        c.last = u;
        if (c.waiting)
        {
            if (! again && c.shift > 0) continue;
            c.waiting = false;
        }

        // Higher than the loop it gets to the end before, and begins again; lower, it is cut: either way it starts with the loop's next pass
        const double ratio = std::exp2 (v.copySt[k] / 12.0), at = std::fmod (u * ratio, 1.0) * reach;
        const double target = back ? s1 - at : s0 + at, step = v.rate * reach / span * ratio;
        const double fade = std::max (1.0, std::min (xfadeN, 0.25 * pass / std::max (1.0, ratio)));
        auto& h = c.head;
        if (! h.on || (std::abs (target - h.pos) > 32.0 + 2.0 * std::abs (step) && ! c.tail.on && h.amp >= 1.0f))
        {
            if (h.on)
            {
                c.tail = h;
                c.tail.step = (float) (-1.0 / fade);
            }
            h.pos = target;
            h.amp = 0;
            h.step = (float) (1.0 / fade);
            h.on = true;
        }
        h.rate = step;
        // the fill's stereo phase opens them: the copies of the left corners to one side, the others to the other
        const float pan = v.stereo * (k == 0 || k == 3 ? -1.0f : 1.0f), gL = std::min (1.0f, 1.0f - pan) * level, gR = std::min (1.0f, 1.0f + pan) * level;
        for (Head* p : { &h, &c.tail })
        {
            if (! p->on) continue;
            float l = 0, r = 0;
            readAt (b, p->pos, p->rate, l, r, true);
            outL += l * p->amp * gL;
            outR += r * p->amp * gR;
            p->pos += p->rate;
            p->amp = std::min (1.0f, p->amp + p->step);
            if (p->amp <= 0) p->on = false;
        }
    }
    v.copyNorm = 1.0f / std::sqrt (power);   // as loud with four copies as with none
}

void ShellEngine::renderVoice (int n, float& outL, float& outR) noexcept
{
    auto& v = voice[(size_t) n];
    float xL = 0, xR = 0;

    v.g += (v.gT - v.g) * kGlide;
    v.pl += (v.plT - v.pl) * kGlide;
    v.pr += (v.prT - v.pr) * kGlide;
    v.rate += (v.rateT - v.rate) * (double) kGlide;

    BufferData* b = v.buf;
    const int len = b != nullptr ? b->len.load (std::memory_order_relaxed) : 0;
    if (len >= 2 && env > 0)
    {
        int s0 = 0, s1 = len;
        region (v, len, s0, s1);
        if (v.stretchOf != b) v.stretch = 0;
        fitLoop (v, *b, s0, s1);
        if (! v.started)
        {
            v.rate = v.rateT;   // a pass starts at its pitch (no glide from the last one)
            drawDetune (v);
            v.main = {};
            const double ahead = std::fmod ((double) v.startAhead * std::abs (v.rate), (double) std::max (1, s1 - s0));
            v.main.pos = v.rate >= 0 ? (double) s0 + ahead : (double) s1 - 1.0 - ahead;
            v.startAhead = 0;
            v.main.amp = v.fadeIn ? 0.0f : 1.0f;
            v.main.step = (float) (1.0 / xfadeN);
            v.fadeIn = false;
            v.main.on = true;
            v.tail.on = false;
            v.started = true;
            for (auto& c : v.copies) { c = {}; c.waiting = true; }
        }
        wrap (v, s0, s1);
        float cL = 0, cR = 0;
        const bool copying = v.mode == (int) EffectMode::Copies;
        if (copying) renderCopies (v, *b, s0, s1, cL, cR);

        float aL = 0, aR = 0, l = 0, r = 0;
        readAt (*b, v.main.pos, v.rate, aL, aR);
        aL *= v.main.amp;
        aR *= v.main.amp;
        if (v.main.amp < 1.0f) v.main.amp = std::min (1.0f, v.main.amp + v.main.step);
        v.main.pos += v.rate * (double) (s1 - s0 + v.stretch) / (double) (s1 - s0);
        if (v.tail.on)
        {
            readAt (*b, v.tail.pos, v.tail.rate, l, r);
            aL += l * v.tail.amp;
            aR += r * v.tail.amp;
            v.tail.pos += v.tail.rate;
            v.tail.amp += v.tail.step;
            if (v.tail.amp <= 0) v.tail.on = false;
        }
        if (copying) { aL = (aL + cL) * v.copyNorm; aR = (aR + cR) * v.copyNorm; }
        const float g = v.g * env;
        xL = aL * g;
        xR = aR * g;
    }
    else if (env <= 0)
        v.started = false;   // next Play starts from the beginning of the region
    if (v.old != nullptr)
    {
        // the sound that a recording has replaced ends under the new one
        bool any = false;
        for (int k = 0; k < 10; ++k)
        {
            Head* h = k == 0 ? &v.oldMain : k == 1 ? &v.oldTail : &v.oldCopies[(size_t) (k - 2)];
            if (! h->on || h->amp <= 0 || env <= 0 || v.old->len.load (std::memory_order_relaxed) < 2) { h->on = false; continue; }
            const float g = h->amp * v.g * env;
            float l = 0, r = 0;
            readAt (*v.old, h->pos, h->rate, l, r);
            xL += l * g;
            xR += r * g;
            h->pos += h->rate;
            h->amp += h->step;
            any = true;
        }
        if (! any) { giveBack (v.old); v.old = nullptr; }
    }

    // the effect of the shape's mode; a mode change fades the voice out, switches and fades it in
    for (int k = 0; k < 8; ++k) v.fx[k] += (v.fxT[k] - v.fx[k]) * kFx;
    v.tone += (v.toneT - v.tone) * kFx;
    v.drive += (v.driveT - v.drive) * kFx;
    v.speed += (v.speedT - v.speed) * kFx;
    v.stereo += (v.stereoT - v.stereo) * kFx;
    if (v.modeT != v.mode)
    {
        v.sw -= swStep;
        if (v.sw <= 0)
        {
            v.sw = 0;
            v.mode = v.modeT;
            clearEffect (v);
            fxTargets (v, n);
            std::copy (std::begin (v.fxT), std::end (v.fxT), std::begin (v.fx));
        }
    }
    else if (v.sw < 1)
        v.sw = std::min (1.0f, v.sw + swStep);

    float yL = xL, yR = xR;
    if (v.mode == (int) EffectMode::FilterDelay)
        effectFilterDelay (v, yL, yR);
    else if (v.mode == (int) EffectMode::GranularStutter)
        effectGranular (v, yL, yR);
    else if (v.mode == (int) EffectMode::FlangerTremolo)
    {
        // y = tremolo (x + flanger (x)), normalised so the untouched square gives x (docs/DESIGN.md §3); the
        // rotation speeds both LFOs
        const float tremRate = v.fx[0] * v.speed, tremDepth = v.fx[1], flBase = v.fx[2], flFb = v.fx[3], flDepth = v.fx[4],
                    flRate = v.fx[5] * v.speed, flWet = v.fx[6];
        // the fill's stereo phase: the right channel's LFOs that far from the left ones (none: the same)
        const bool split = std::abs (v.stereo) > 1.0e-4f;
        const double off = kPi * (double) v.stereo;
        auto delayFor = [&] (double phase)
        {
            const double delayMs = (double) flBase + (double) flDepth * std::cos (phase);
            return std::clamp (delayMs * 0.001 * srD, 1.0, (double) delayLen - 3.0);
        };
        auto readDelay = [&] (const std::vector<float>& line, double d)
        {
            double rp = (double) v.dPos - d;
            if (rp < 0) rp += delayLen;
            const int i0 = (int) rp;
            const float fr = (float) (rp - i0);
            const int i1 = (i0 + 1) % delayLen;
            return line[(size_t) i0] + (line[(size_t) i1] - line[(size_t) i0]) * fr;
        };
        const double dLeft = delayFor (v.flPhase);
        const float wL = readDelay (v.dL, dLeft);
        const float wR = readDelay (v.dR, split ? delayFor (v.flPhase + off) : dLeft);
        v.dL[(size_t) v.dPos] = xL + flFb * wL;
        v.dR[(size_t) v.dPos] = xR + flFb * wR;
        if (++v.dPos >= delayLen) v.dPos = 0;
        v.flPhase += kTwoPi * (double) flRate / srD;
        if (v.flPhase >= kTwoPi) v.flPhase -= kTwoPi;

        const float m = (1.0f + tremDepth * (float) std::cos (v.trPhase)) / (1.0f + tremDepth);
        const float mR = split ? (1.0f + tremDepth * (float) std::cos (v.trPhase + off)) / (1.0f + tremDepth) : m;
        v.trPhase += kTwoPi * (double) tremRate / srD;
        if (v.trPhase >= kTwoPi) v.trPhase -= kTwoPi;
        yL = (xL + flWet * wL) * m;
        yR = (xR + flWet * wR) * mR;
    }

    // the fill colour: tone (dark = low-pass, light = high-pass) and drive (saturated = soft clipping)
    if (v.toneMix > 0)
    {
        float lo, hi;
        v.toneL.run (yL, v.toneG, v.toneK, lo, hi);
        yL += v.toneMix * ((v.toneLow ? lo : hi) - yL);
        v.toneR.run (yR, v.toneG, v.toneK, lo, hi);
        yR += v.toneMix * ((v.toneLow ? lo : hi) - yR);
    }
    if (v.drive > 1.0e-4f)
    {
        // at four times the rate, or its harmonics fold back; it comes in over the first 2 % of the drive (it is a few samples late)
        if (! v.driving) { v.overL.clear(); v.overR.clear(); v.driving = true; }
        const float k = 1.0f + 5.0f * v.drive, norm = 1.0f / std::tanh (k), in = std::min (1.0f, v.drive * 50.0f);
        auto bend = [&v, k, norm] (float x) { return (1.0f - v.drive) * x + v.drive * std::tanh (k * x) * norm; };
        yL += in * (v.overL.process (yL, bend) - yL);
        yR += in * (v.overR.process (yR, bend) - yR);
    }
    else v.driving = false;

    outL = yL * v.sw * v.pl;
    outR = yR * v.sw * v.pr;
    if (! std::isfinite (outL + outR)) { recover (v); outL = outR = 0; }
    else v.scopeSum += 0.5f * (yL + yR) * v.sw;
}

void ShellEngine::readScope (int i, float* dst, int n) const noexcept
{
    const uint32_t end = status.scopeWrite.load (std::memory_order_acquire);
    const auto& ring = status.scope[(size_t) i];
    for (int k = 0; k < n; ++k) dst[k] = ring[(size_t) ((end - (uint32_t) (n - k)) % (uint32_t) Status::SCOPE_SIZE)].load (std::memory_order_relaxed);
}

void ShellEngine::recover (Voice& v) noexcept
{
    clearEffect (v);
    v.driving = false;   // its filters are cleared when it comes back
    std::fill (v.dL.begin(), v.dL.end(), 0.0f);
    std::fill (v.dR.begin(), v.dR.end(), 0.0f);
    v.flPhase = v.trPhase = v.lfoPhase = 0;
    v.toneL.clear();
    v.toneR.clear();
    std::copy (std::begin (v.fxT), std::end (v.fxT), std::begin (v.fx));
    v.g = v.gT; v.pl = v.plT; v.pr = v.prT;
    v.tone = v.toneT; v.drive = v.driveT; v.speed = v.speedT; v.stereo = v.stereoT;
    v.started = false;   // it starts again at its pitch
}

void ShellEngine::process (const float* inL, const float* inR, float* outL, float* outR, int n, const Params& given) noexcept
{
    buffers.blockSeq.fetch_add (1);   // odd: in process()
    // a value that is not a number would stay in what glides or counts for ever (guide §10)
    Params p = given;
    const Params normal;
    for (float Params::* f : { &Params::bpm, &Params::masterDb, &Params::pitchMin, &Params::pitchMax, &Params::recGainDb })
        if (! std::isfinite (p.*f)) p.*f = normal.*f;
    if (! std::isfinite (p.hostBpm) || ! std::isfinite (p.hostPpq)) p.hostValid = false;
    limiter.on.store (p.limiter, std::memory_order_relaxed);
    takeBuffers();

    const bool synced = p.syncToHost && p.hostValid;
    const double bpm = synced ? std::clamp (p.hostBpm, 1.0, 999.0) : (double) clampf (p.bpm, MIN_BPM, MAX_BPM);
    const bool playing = synced ? p.hostPlaying : p.play;
    const double bps = bpm / 60.0 / srD;   // beats per sample

    if (synced && playing) beatPos = p.hostPpq;
    curBpm = bpm;
    beatRunning = playing;
    if (playing && ! wasPlaying)
    {
        if (! synced) beatPos = 0;
        for (auto& v : voice) if (env <= 0) v.started = false;
    }
    // beat edges: on the first sample if Play starts on a beat; a host that jumps back starts counting again
    if (playing && (! wasPlaying || beatPos < lastBeat)) lastBeat = std::ceil (beatPos - 1e-9) - 1.0;
    wasPlaying = playing;

    if (! p.sampling) samplingHeld = false;
    const bool samplingOn = p.sampling && playing && ! samplingHeld;
    if (! playing) discardRecording();   // Stop also stops sampling: a recording that is not complete goes to no shape
    if (! playing) sState = SamplerState::Idle;

    const float mT = dbToGain (p.masterDb);
    const float rgT = dbToGain (std::clamp (p.recGainDb, kRecGainMinDb, kRecGainMaxDb));
    const float* in0 = inL;
    const float* in1 = p.numInputs >= 2 && inR != nullptr ? inR : inL;
    float pkL = 0, pkR = 0;

    for (int i = 0; i < n; ++i)
    {
        if (frameCounter % CONTROL_N == 0) { control (p); stretchDone = false; }
        ++frameCounter;

        if (playing) env = std::min (1.0f, env + startStep);
        else env = std::max (0.0f, env - stopStep);

        bool edge = false;
        if (playing)
        {
            const double fb = std::floor (beatPos + 1e-9);
            if (fb > lastBeat) { edge = true; lastBeat = fb; }
            beatPos += bps;
        }
        curBeat = beatPos;

        float l = 0, r = 0;
        for (int v = 0; v < NUM_SHAPES; ++v)
        {
            float vl, vr;
            renderVoice (v, vl, vr);
            l += vl;
            r += vr;
        }
        if (++scopeCount >= scopeEvery)
        {
            const uint32_t w = status.scopeWrite.load (std::memory_order_relaxed);
            for (int v = 0; v < NUM_SHAPES; ++v)
            {
                auto& sum = voice[(size_t) v].scopeSum;
                status.scope[(size_t) v][(size_t) (w % (uint32_t) Status::SCOPE_SIZE)].store (sum / (float) scopeCount, std::memory_order_relaxed);
                sum = 0;
            }
            status.scopeWrite.store (w + 1, std::memory_order_release);
            scopeCount = 0;
        }
        // the master volume glides only while it moves; once settled it stays exactly on its target
        if (std::abs (mT - mGain) > 1.0e-6f) mGain += (mT - mGain) * kMaster;
        else mGain = mT;
        l *= 0.5f * mGain;
        r *= 0.5f * mGain;
        if (p.lowCut) { l = cutL.run (l); r = cutR.run (r); }
        limiter.process (&l, &r, 1);   // `latency` late from here on, limited or not
        // a mono output carries the downmix, metered as heard (the sampler keeps Shell's stereo output)
        const float oL = p.monoOut ? 0.5f * (l + r) : l, oR = p.monoOut ? oL : r;
        outL[i] = oL;
        outR[i] = oR;
        pkL = std::max (pkL, std::abs (oL));
        pkR = std::max (pkR, std::abs (oR));

        // ---- the sampler's source
        const float x0 = in0 != nullptr && p.numInputs > 0 ? in0[i] : 0.0f;
        const float x1 = in1 != nullptr && p.numInputs > 0 ? in1[i] : 0.0f;
        const float a0 = lateL[latePos], a1 = lateR[latePos];   // the input and the beat as late as the output
        const bool lateBeat = lateEdge[latePos] != 0;
        lateL[latePos] = std::isfinite (x0) ? x0 : 0.0f;
        lateR[latePos] = std::isfinite (x1) ? x1 : 0.0f;
        lateEdge[latePos] = edge ? 1 : 0;
        if (++latePos >= lateL.size()) latePos = 0;
        float sL = 0, sR = 0;
        switch (p.source)
        {
            case RecSource::Input1:  sL = sR = a0; break;
            case RecSource::Input2:  sL = sR = a1; break;
            case RecSource::Input12: sL = a0; sR = a1; break;
            case RecSource::Output:  sL = l; sR = r; break;
            case RecSource::InputPlusOutput: sL = a0 + l; sR = a1 + r; break;
        }
        // the source's Gain, before the meter: what it shows is what is recorded
        if (recG < 0 || std::abs (rgT - recG) <= 1.0e-6f) recG = rgT;   // the first block starts on it
        else recG += (rgT - recG) * kMaster;
        sL *= recG;
        sR *= recG;
        inPkL = std::max (inPkL, std::abs (sL));
        inPkR = std::max (inPkR, std::abs (sR));

        // ---- the sampler (docs/DESIGN.md §3): each slot that is on records its beats, and the next shape that is not locked gets them
        switch (sState)
        {
            case SamplerState::Idle:
                if (samplingOn)
                {
                    nextSlot = nextShape = 0;
                    sState = SamplerState::WaitingBeat;
                    if (lateBeat) startRecording (p, bpm);
                }
                break;
            case SamplerState::WaitingBeat:
                if (! samplingOn) sState = SamplerState::Idle;
                else if (lateBeat) startRecording (p, bpm);
                break;
            case SamplerState::Recording:
                break;
        }
        if (sState == SamplerState::Recording && recBuf != nullptr)
        {
            if (recPos < recBuf->capacity)
            {
                recBuf->L[(size_t) recPos] = sL;
                recBuf->R[(size_t) recPos] = sR;
            }
            if (++recPos >= recLen)
            {
                finishRecording();
                sState = SamplerState::WaitingBeat;
                if (! samplingOn) sState = SamplerState::Idle;
                else startRecording (p, bpm);   // the next slot follows at once (on the beat)
            }
        }
    }

    // ---- status
    for (int v = 0; v < NUM_SHAPES; ++v)
    {
        const auto& vo = voice[(size_t) v];
        const size_t i = (size_t) v;
        status.x[i].store (vo.px, std::memory_order_relaxed);
        status.y[i].store (vo.py, std::memory_order_relaxed);
        for (int k = 0; k < 8; ++k) status.quad[i][(size_t) k].store (vo.quad[k], std::memory_order_relaxed);
        status.level[i].store (vo.g * env, std::memory_order_relaxed);
        const int len = vo.buf != nullptr ? vo.buf->len.load (std::memory_order_relaxed) : 0;
        status.playPos[i].store (len > 0 && vo.started ? clampf ((float) (vo.main.pos / len), 0.0f, 1.0f) : 0.0f, std::memory_order_relaxed);
        buffers.current[i].store (vo.buf, std::memory_order_release);
        buffers.fading[i].store (vo.old, std::memory_order_release);
    }
    buffers.recording.store (recBuf, std::memory_order_release);
    status.samplerState.store ((int32_t) sState, std::memory_order_relaxed);
    status.recSlot.store (sState == SamplerState::Recording ? recSlot : -1, std::memory_order_relaxed);
    status.recProgress.store (sState == SamplerState::Recording && recLen > 0 ? (float) recPos / (float) recLen : 0.0f,
                              std::memory_order_relaxed);
    status.playing.store (playing ? 1 : 0, std::memory_order_relaxed);
    status.synced.store (synced ? 1 : 0, std::memory_order_relaxed);
    status.bpm.store ((float) bpm, std::memory_order_relaxed);
    status.beat.store (beatPos, std::memory_order_relaxed);
    raisePeak (status.peakL, pkL);
    raisePeak (status.peakR, pkR);
    raisePeak (status.inPeakL, inPkL);
    raisePeak (status.inPeakR, inPkR);
    inPkL = inPkR = 0;
    status.frames.fetch_add (n, std::memory_order_relaxed);

    buffers.blockSeq.fetch_add (1);   // even: out of process()
}

// ---------------------------------------------------------------- BufferPool (message thread)
void BufferPool::publish (int n, std::unique_ptr<BufferData> b)
{
    if (n < 0 || n >= NUM_SHAPES || b == nullptr) return;
    BufferData* raw = b.get();
    raw->ends.make (raw->L.data(), raw->R.data(), raw->len.load(), raw->sr);
    buffers.push_back (std::move (b));
    engine.buffers.incoming[(size_t) n].exchange (raw);   // a buffer still waiting there was never taken
    collect();
}

const BufferData* BufferPool::bufferOf (int n) const noexcept
{
    if (n < 0 || n >= NUM_SHAPES) return nullptr;
    if (auto* p = engine.buffers.incoming[(size_t) n].load()) return p;
    return engine.buffers.current[(size_t) n].load();
}

BufferData* BufferPool::bufferOf (int n) noexcept
{
    return const_cast<BufferData*> (static_cast<const BufferPool*> (this)->bufferOf (n));
}

void BufferPool::ensureBlanks (int need, double sampleRate)
{
    if (need <= 0) return;
    auto fits = [&] (const BufferData* b) { return b != nullptr && sameRate (b->sr, sampleRate) && b->capacity >= need; };
    auto& table = engine.buffers;
    table.blankSize = need;
    // two at hand, and one more for each shape whose own buffer cannot be used again: then a render faster than real time never
    // waits for this thread
    int wanted = 2;
    for (int n = 0; n < NUM_SHAPES; ++n) if (! fits (bufferOf (n))) ++wanted;
    int have = 0;
    for (auto& place : table.blank)
    {
        if (fits (place.load())) { if (++have > wanted) place.exchange (nullptr); }   // not needed (freed by collect)
        else place.exchange (nullptr);
    }
    for (auto& place : table.blank)
    {
        if (have >= wanted) break;
        if (place.load() != nullptr) continue;
        buffers.push_back (std::make_unique<BufferData> (need + need / 4, sampleRate));   // some room, so a slow BPM drag does not reallocate each step
        place.exchange (buffers.back().get());
        ++have;
    }
}

void BufferPool::setMovePath (int n, std::unique_ptr<PathData> p)
{
    if (n < 0 || n >= NUM_SHAPES) return;
    const PathData* raw = p.get();
    if (p != nullptr) { p->id = nextPathId++; paths.push_back (std::move (p)); }
    engine.shapes.movePath[(size_t) n].exchange (raw);
    collect();
}

void BufferPool::changeMovePath (int n, std::unique_ptr<PathData> p)
{
    if (n < 0 || n >= NUM_SHAPES || p == nullptr) return;
    const PathData* now = engine.shapes.movePath[(size_t) n].load();
    p->id = now != nullptr ? now->id : nextPathId++;   // the engine tells a new path by its id
    const PathData* raw = p.get();
    paths.push_back (std::move (p));
    engine.shapes.movePath[(size_t) n].exchange (raw);
    collect();
}

void BufferPool::setVertexPath (int n, int vertex, std::unique_ptr<PathData> p)
{
    if (n < 0 || n >= NUM_SHAPES || vertex < 0 || vertex >= 4) return;
    const PathData* raw = p.get();
    if (p != nullptr) { p->id = nextPathId++; paths.push_back (std::move (p)); }
    engine.shapes.vertexPath[(size_t) n][(size_t) vertex].exchange (raw);
    collect();
}

bool BufferPool::referenced (const BufferData* b) const noexcept
{
    for (int n = 0; n < NUM_SHAPES; ++n)
        if (engine.buffers.incoming[(size_t) n].load() == b || engine.buffers.current[(size_t) n].load() == b || engine.buffers.fading[(size_t) n].load() == b)
            return true;
    for (auto& place : engine.buffers.blank) if (place.load() == b) return true;
    return engine.buffers.recording.load() == b;
}

bool BufferPool::referenced (const PathData* p) const noexcept
{
    for (int n = 0; n < NUM_SHAPES; ++n)
    {
        if (engine.shapes.movePath[(size_t) n].load() == p) return true;
        for (int k = 0; k < 4; ++k)
            if (engine.shapes.vertexPath[(size_t) n][(size_t) k].load() == p) return true;
    }
    return false;
}

void BufferPool::collect()
{
    // Frees what no table refers to, if the audio thread was not inside process() while we looked (between two
    // blocks it only holds what `current`, `fading` and `recording` show).
    const uint32_t seq1 = engine.buffers.blockSeq.load();
    if ((seq1 & 1u) != 0) return;
    std::vector<size_t> deadB, deadP;
    for (size_t i = 0; i < buffers.size(); ++i)
        if (! referenced (buffers[i].get())) deadB.push_back (i);
    for (size_t i = 0; i < paths.size(); ++i)
        if (! referenced (paths[i].get())) deadP.push_back (i);
    if (engine.buffers.blockSeq.load() != seq1) return;
    for (auto it = deadB.rbegin(); it != deadB.rend(); ++it) buffers.erase (buffers.begin() + (std::ptrdiff_t) *it);
    for (auto it = deadP.rbegin(); it != deadP.rend(); ++it) paths.erase (paths.begin() + (std::ptrdiff_t) *it);
}

} // namespace shell
