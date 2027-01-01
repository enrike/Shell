// Shell — sound engine. SPDX-License-Identifier: GPL-3.0-or-later
#include "ShellEngine.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace shell
{

namespace
{
constexpr double kTwoPi = 6.283185307179586;
constexpr double kPi = 3.141592653589793;

constexpr float PEAK_WIDTH = 0.5f, PEAK_REST = 0.78f, PEAK_GAIN = 1.5f;   // the fill's resonance: 1 / Q, what the rest loses, what the band gets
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

void ShellEngine::turnPoint (float& x, float& y, float degrees) noexcept
{
    constexpr double half = EDIT_SIZE * 0.5;
    const double turns = degrees / 360.0;
    if (turns == std::floor (turns)) return;
    const double a = turns * 2.0 * 3.14159265358979323846, c = std::cos (a), s = std::sin (a), dx = x - half, dy = y - half;
    x = (float) (half + dx * c - dy * s);
    y = (float) (half + dx * s + dy * c);
}

void ShellEngine::keepInside (float& x, float& y) noexcept { x = clampf (x, 0.0f, EDIT_SIZE); y = clampf (y, 0.0f, EDIT_SIZE); }

float ShellEngine::copyLevel (float x, float y, float volume) noexcept
{
    return gainFor (volume) * clampf (std::hypot (x - START_X, y - START_Y) / (EDIT_SIZE * 0.06f), 0.0f, 1.0f);
}

double ShellEngine::copyShift (float x) noexcept { return ! std::isfinite (x) ? 0.0 : (double) clampf (x / EDIT_SIZE, 0.0f, 1.0f); }

double ShellEngine::stepFor (double beats) noexcept
{
    double step = 0.25;
    while (beats < 3.9 * step && step > 1.0e-3) step *= 0.5;   // four places at least
    return step;
}

double ShellEngine::cycleBeats (double sound, int grid) noexcept
{
    const double g = std::max (1, grid);
    return g * std::max (1.0, std::ceil ((sound - EARLY_BEATS) / g));
}

float ShellEngine::snapAcross (float x, double beats) noexcept
{
    const double at = copyShift (x);
    if (! (beats > 0)) return (float) at * EDIT_SIZE;
    const double step = stepFor (beats) / beats, near = std::round (at / step) * step;
    return (float) (near > 1.0 - 1.0e-3 || 1.0 - at < std::abs (at - near) ? 1.0 : near) * EDIT_SIZE;
}

double ShellEngine::copyInterval (float y, double shapeSt, const Params& p) noexcept
{
    if (! p.pitchOn) return 0.0;
    const double st = std::round ((1.0 - 2.0 * (double) clampf (y / EDIT_SIZE, 0.0f, 1.0f)) * COPY_MAX_ST);
    if (p.pitchGrid != PitchGrid::Scale) return st;
    const double lo = p.pitchMin - COPY_MAX_ST - 1.0, hi = p.pitchMax + COPY_MAX_ST + 1.0;   // out of the range too: always a note of the scale
    return quantisePitch (p.pitchGrid, p.scale, shapeSt + st, lo, hi) - shapeSt;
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

void ShellEngine::fillPeak (float hue, float saturation, float alpha, float& amount, float& at) noexcept
{
    constexpr float violet = 0.75f;
    const float h = hue - std::floor (hue);
    amount = clampf (saturation, 0.0f, 1.0f) * clampf (alpha, 0.0f, 1.0f);
    at = clampf (h <= violet ? h / violet : (1.0f - h) / (1.0f - violet), 0.0f, 1.0f);
}

float ShellEngine::peakHz (float at) noexcept { return 180.0f * std::pow (4500.0f / 180.0f, clampf (at, 0.0f, 1.0f)); }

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
        shapes.chance[(size_t) n] = 1.0f;
        for (int k = 0; k < 8; ++k) shapes.quad[(size_t) n][(size_t) k] = status.quad[(size_t) n][(size_t) k] = k % 2 == 0 ? START_X : START_Y;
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
        std::fill (std::begin (v.level), std::end (v.level), 0.0f);
        std::fill (std::begin (v.levelT), std::end (v.levelT), 0.0f);
        v.tone = v.toneT = v.drive = v.driveT = v.stereo = v.stereoT = 0;
        v.peak = v.peakT = v.peakAt = v.peakAtT = 0;
        v.fillTone.clear();
        v.fillPeak.clear();
        clearCopies (v);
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
    over = nullptr;
    overShape = -1;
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
        leave (v, false);   // an import, a copy, emptied, or undone: nothing to go back to any more
        giveBack (buffers.previous[(size_t) n].exchange (nullptr));
        v.fadeIn = v.oldMain.on;
        v.buf = b;
        v.started = false;
        v.startAhead = 0;
    }
}

void ShellEngine::overAt (int k, float& l, float& r) const noexcept
{
    // shorter than the slot, it goes round: with 3 ms down and up where it begins again, as its end need not fit its beginning
    const int i = k % overLen, edge = std::max (1, std::min ((int) (0.003 * srD), overLen / 2));
    float g = OVERDUB_KEEP;
    if (k >= overLen && i < edge) g *= (float) i / (float) edge;
    if (overLen < recLen && k / overLen < (recLen - 1) / overLen && i >= overLen - edge) g *= (float) (overLen - 1 - i) / (float) edge;
    const int len = over->len.load (std::memory_order_relaxed);
    const double at = (double) i * overRate;
    const int a = std::min ((int) at, len - 1);
    const float t = (float) (at - a);
    if (t < 1.0e-6f) { l = g * over->L[(size_t) a]; r = g * over->R[(size_t) a]; return; }
    const int p = std::max (0, a - 1), b = std::min (len - 1, a + 1), c = std::min (len - 1, a + 2);
    l = g * hermite (over->L[(size_t) p], over->L[(size_t) a], over->L[(size_t) b], over->L[(size_t) c], t);
    r = g * hermite (over->R[(size_t) p], over->R[(size_t) a], over->R[(size_t) b], over->R[(size_t) c], t);
}

bool ShellEngine::startRecording (const Params& p, double bpm) noexcept
{
    // the slot gives the length, the next buffer that is not locked gets the sound: eight slots can fill one buffer, or two slots the eight
    int slot = -1;
    for (int k = 0; k < NUM_SHAPES && slot < 0; ++k)
        if (const int s = (nextSlot + k) % NUM_SHAPES; shapes.slotOn[(size_t) s].load (std::memory_order_relaxed) != 0) slot = s;
    if (slot < 0) return false;
    const int slotBeats = shapes.beats[(size_t) slot].load (std::memory_order_relaxed);
    const int need = slotSamples (slotBeats, bpm, srD, shapes.slotUnit.load (std::memory_order_relaxed));
    over = nullptr;
    overShape = -1;
    overLen = 0;
    if (p.overdub)
        for (int k = 0; k < NUM_SHAPES && overShape < 0; ++k)
            if (const int s = (nextShape + k) % NUM_SHAPES; shapes.locked[(size_t) s].load (std::memory_order_relaxed) == 0) overShape = s;
    if (overShape >= 0)
        if (const auto* was = voice[(size_t) overShape].buf; was != nullptr && was->len.load (std::memory_order_relaxed) >= 2)
        {
            over = was;
            overRate = sameRate (was->sr, srD) ? 1.0 : was->sr / srD;
            overLen = std::max (2, (int) ((double) was->len.load (std::memory_order_relaxed) / overRate));
        }
    // a blank buffer: one with room, else the biggest (the sound is cut, the slot still lasts what it says)
    int best = -1, room = 1;
    for (int k = 0; k < BufferSlots::NUM_BLANKS; ++k)
        if (const auto* b = buffers.blank[(size_t) k].load(); b != nullptr && sameRate (b->sr, srD) && b->capacity > room && room < need) { best = k; room = b->capacity; }
    BufferData* b = best >= 0 ? buffers.blank[(size_t) best].exchange (nullptr) : nullptr;
    // none (a render faster than real time, the message thread has not made more): one of those kept for Undo, the oldest first
    for (int k = 0; k < NUM_SHAPES && b == nullptr; ++k)
    {
        const auto s = (size_t) ((nextShape + k) % NUM_SHAPES);
        if (auto* kept = buffers.previous[s].load(); kept == nullptr || kept == over || ! sameRate (kept->sr, srD) || kept->capacity < need) continue;
        b = buffers.previous[s].exchange (nullptr);
        if (b != nullptr) status.hadBefore[s].store (2, std::memory_order_relaxed);
    }
    if (b == nullptr || ! sameRate (b->sr, srD) || b->capacity < 2) return false;   // the message thread may have changed it: at the next beat
    b->version.fetch_add (1, std::memory_order_relaxed);
    b->len.store (0, std::memory_order_relaxed);
    b->imported.store (false, std::memory_order_relaxed);
    b->fromState.store (false, std::memory_order_relaxed);
    recBuf = b;
    recSlot = slot;
    recPos = 0;
    recLen = need;
    recBpm = bpm;
    {
        const double at = beatPos - (double) lateL.size() * bpm / 60.0 / srD, beat = std::round (at);
        recEnd = (std::abs (at - beat) < 0.05 ? beat : at) + std::clamp (slotBeats, MIN_BEATS, MAX_BEATS) * shapes.slotUnit.load (std::memory_order_relaxed);
    }
    status.recBeats.store (slotBeats, std::memory_order_relaxed);
    sState = SamplerState::Recording;
    return true;
}

/** At the start of a block: another tempo while a slot records, and it goes on until its last beat, which now comes sooner or later. `jump`: how far the host has moved from where it
    was going. A big one is its loop or the user: the slot lasts what was left of it. */
void ShellEngine::followTempo (double bpm, double bps, double jump) noexcept
{
    if (sState != SamplerState::Recording || recBuf == nullptr) return;
    const bool moved = std::abs (jump) > 0.25;
    if (moved) recEnd += jump;
    if (std::abs (bpm - recBpm) < 1.0e-4 && (moved || std::abs (jump) < 1.0e-3)) return;
    recBpm = bpm;
    const double left = (recEnd - beatPos) / bps;   // the sampler is `latency` late: with less than nothing left, its last beat has gone by and only has to get here
    if (left > 0) recLen = (int) std::clamp (recPos + left + (double) lateL.size(), recPos + 1.0, 2.0e9);
}

/** The sample after this one, for the sampler: the first one of a beat, or close enough after it. Close before it, it waits for it. */
bool ShellEngine::onLateBeat() const noexcept
{
    if (lateEdge[latePos] != 0 || lateEdge[(latePos + 1) % lateEdge.size()] != 0) return true;
    for (const auto e : lateEdge) if (e != 0) return false;
    return sinceLateBeat <= (int) (LATE_BEAT_S * srD);
}

void ShellEngine::leave (Voice& v, bool keep) noexcept
{
    retire (v);   // two within a few ms: the first one is cut
    v.old = v.buf;
    v.oldMain = v.started ? v.main : Head {};
    v.oldTail = v.started ? v.tail : Head {};
    v.oldMain.rate = v.rate;
    v.oldMain.on = v.started;
    v.keepOld = keep;
    status.hadBefore[(size_t) (&v - voice.data())].store (keep && v.old != nullptr ? 1 : 0, std::memory_order_relaxed);
    v.oldMain.amp *= v.copyNorm;
    v.oldTail.amp *= v.copyNorm;
    v.oldMain.step = v.oldTail.step = (float) (-1.0 / xfadeN);
    for (int c = 0; c < 4; ++c)
        for (int t = 0; t < 2; ++t)
        {
            auto& h = v.oldCopies[(size_t) (2 * c + t)];
            h = t == 0 ? v.copies[(size_t) c].head : v.copies[(size_t) c].tail;
            h.on = h.on && v.started;
            h.amp *= v.level[c] * v.copyNorm;
            h.step = (float) (-h.amp / xfadeN);
        }
}

void ShellEngine::retire (Voice& v) noexcept
{
    const auto n = (size_t) (&v - voice.data());
    if (v.keepOld) giveBack (buffers.previous[n].exchange (v.old));
    else giveBack (v.old);
    v.old = nullptr;
    v.keepOld = false;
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
        const int n = k == 0 && overShape >= 0 ? overShape : (nextShape + k) % NUM_SHAPES;   // the one whose sound is in it, unless it has been locked
        if (shapes.locked[(size_t) n].load (std::memory_order_relaxed) != 0) continue;
        auto& v = voice[(size_t) n];
        leave (v, true);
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
    over = nullptr;
    overShape = -1;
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
        double soundBeats = 0;
        if (v.buf != nullptr)
        {
            int s0 = 0, s1 = 0;
            region (v, v.buf->len.load (std::memory_order_relaxed), s0, s1);
            soundBeats = (double) (s1 - s0) / v.buf->sr * curBpm / 60.0;
            // in time it is the repetition that is measured, with its silence; with mirror, always the sound: the loop goes there and back over it
            if (const int grid = (int) shapes.loopStart[i].load (std::memory_order_relaxed); grid > 0)
            {
                v.cycle = cycleBeats (soundBeats, grid);
                if (shapes.mirror[i].load (std::memory_order_relaxed) == 0) soundBeats = v.cycle;
            }
        }
        const float turned = shapes.rotation[i].load (std::memory_order_relaxed);
        for (int k = 0; k < 4; ++k)
        {
            float x = v.quad[2 * k], y = v.quad[2 * k + 1];
            if (std::isfinite (turned)) turnPoint (x, y, turned);
            keepInside (x, y);
            // what moves, or is turned, goes from one place of the beat to the next; what stands still is where it was put, also at another tempo
            const PathData* vp = shapes.vertexPath[i][(size_t) k].load (std::memory_order_acquire);
            v.copyMoves[k] = vp != nullptr && vp->valid();
            v.copyAt[k] = copyShift (v.copyMoves[k] || std::abs (turned) > 1.0e-3f ? snapAcross (x, soundBeats) : x);
            v.copySt[k] = copyInterval (y, st, p);
            v.levelT[k] = copyLevel (x, y, shapes.pointVolume[i][(size_t) k].load (std::memory_order_relaxed));
        }
        const double bufSr = v.buf != nullptr ? v.buf->sr : srD;
        double rate = std::exp2 (st / 12.0) * bufSr / srD;
        if (shapes.reverse[i].load (std::memory_order_relaxed) != 0 && shapes.mirror[i].load (std::memory_order_relaxed) == 0) rate = -rate;
        v.baseRate = rate;
        v.detune = p.pitchOn ? clampf (shapes.detune[i].load (std::memory_order_relaxed), 0.0f, DETUNE_MAX_ST) : 0.0f;   // after the grid
        v.rateT = detuned (v);
        v.gT = shapes.mute[i].load (std::memory_order_relaxed) != 0 ? 0.0f : gainFor (shapes.volume[i].load (std::memory_order_relaxed));
        panFor (v.px, v.plT, v.prT);

        smoothLoops = p.smoothLoops;
        v.toneT = shapes.tone[i].load (std::memory_order_relaxed);
        v.driveT = shapes.drive[i].load (std::memory_order_relaxed);
        v.stereoT = clampf (shapes.stereo[i].load (std::memory_order_relaxed), -1.0f, 1.0f);

        // coefficients at control rate, from the gliding values
        const float nyq = (float) (0.45 * srD);
        auto gOf = [&] (float hz) { return (float) std::tan (3.141592653589793 * (double) clampf (hz, 10.0f, nyq) / srD); };
        v.toneLow = v.tone < 0;
        v.toneG = gOf (v.toneLow ? 20000.0f * std::pow (300.0f / 20000.0f, -v.tone) : 20.0f * std::pow (3000.0f / 20.0f, v.tone));
        v.toneK = 1.414f;
        v.peakT = clampf (shapes.peak[i].load (std::memory_order_relaxed), 0.0f, 1.0f);
        if (v.peakT > 0) v.peakAtT = clampf (shapes.peakAt[i].load (std::memory_order_relaxed), 0.0f, 1.0f);   // while it goes away it stays where it is
        if (v.peak <= 1.0e-4f) v.peakAt = v.peakAtT;
        v.peakG = gOf (peakHz (v.peakAt));
        v.toneMix = clampf (std::abs (v.tone) * 50.0f, 0.0f, 1.0f);
    }
}

void ShellEngine::clearCopies (Voice& v) noexcept
{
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
    if (i >= 1 && i + 2 < len)   // nearly always
    {
        const float *x = b.L.data() + i, *y = b.R.data() + i;
        l = hermite (x[-1], x[0], x[1], x[2], t);
        r = hermite (y[-1], y[0], y[1], y[2], t);
        if (clean > 0) { l += (cl - l) * clean; r += (cr - r) * clean; }
        return;
    }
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

bool ShellEngine::drawChance (Voice& v) noexcept
{
    const float chance = shapes.chance[(size_t) (&v - voice.data())].load (std::memory_order_relaxed);
    return chance >= 1.0f || nextRandom (v) < chance;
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

void ShellEngine::refold (Voice& v, const Fold& f, int s0, int s1) noexcept
{
    // mirror on or off, or its region dragged: the loop goes on from the same place of the sound, and the same way, under a crossfade
    if (v.tail.on && v.main.amp < 1.0f) return;   // the one before ends first
    const double at = std::clamp (v.main.fold.at (v.main.pos), (double) s0, (double) s1 - 1.0);
    const bool back = v.main.fold.goingBack (v.main.pos) || (! (v.main.fold.span > 0) && v.rate < 0);
    const double fade = std::max (1.0, std::min (xfadeN, 0.5 * (double) (s1 - s0) / std::max (1.0e-6, std::abs (v.rate))));
    v.tail = v.main;
    v.tail.rate = v.rate;
    v.tail.step = -v.tail.amp / (float) fade;
    v.tail.on = v.tail.amp > 0;
    v.main.fold = f;
    v.rate = f.span > 0 ? std::abs (v.rate) : v.rateT;   // the way is in the fold now, or in the rate again: no glide through zero
    v.main.pos = f.span > 0 && back ? f.from + 2.0 * f.span - (at - f.from) : at;
    v.main.amp = 0;
    v.main.step = (float) (1.0 / fade);
    v.stretch = 0;
    v.stretchOf = nullptr;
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

bool ShellEngine::timeVoice (Voice& v, int s0, int s1, const Fold& fold, int grid) noexcept
{
    if (! v.timed)
    {
        v.timed = true;
        v.resting = false;
        for (auto& c : v.copies) { c.due.fill (NOT_DUE); c.dueBack.fill (NOT_DUE); }
    }
    const double speed = std::max (1.0e-6, std::abs (v.rate));
    auto endMain = [&]
    {
        v.tail = v.main;
        v.tail.rate = v.rate;
        v.tail.step = -v.tail.amp / (float) xfadeN;
        v.tail.on = v.tail.amp > 0;
        v.main.amp = 0;
        v.main.pos = v.rate >= 0 ? (double) s0 : (double) s1 - 1.0;   // the playhead waits at the beginning
        v.resting = true;
    };
    const double left = v.rate < 0 ? v.main.pos - s0 : s1 - v.main.pos;
    const bool inside = v.main.pos >= s0 && v.main.pos < s1;
    if (v.started && ! v.resting && ! inside && ! (v.tail.on && v.main.amp < 1.0f)) endMain();

    bool begin = beatEdge && onGrid (grid);
    double ahead = 0;
    if (! v.started)
    {
        // a recording comes `latency` after its beat
        if (! begin && v.startAhead > 0 && onGrid (grid)) { begin = true; ahead = (double) v.startAhead; }
        v.startAhead = 0;
    }
    else if (! v.resting) begin = begin && left / speed * beatStep < EARLY_BEATS;
    if (! begin) return v.started;

    if (! v.started)
    {
        v.rate = v.rateT;
        v.copies = {};
        for (auto& c : v.copies) { c.due.fill (NOT_DUE); c.dueBack.fill (NOT_DUE); }
        v.tail.on = false;
        v.main = {};
        v.resting = true;
        v.started = true;
        v.fadeIn = false;
    }
    else if (! v.resting) endMain();

    drawDetune (v);
    const double late = ahead * std::abs (v.rate);
    v.passBeat = beatNow - ahead * beatStep;
    status.loopStarts[(size_t) (&v - voice.data())].fetch_add (1, std::memory_order_relaxed);
    for (int k = 0; k < 4; ++k)
    {
        auto add = [this, &v] (std::array<double, 4>& to, double beats) { for (auto& due : to) if (due >= NOT_DUE) { due = v.passBeat + beats; return; } };
        auto& c = v.copies[(size_t) k];
        const double way = 0.5 * (double) (s1 - s0) / speed * beatStep, at = v.copyAt[k];   // there, or back
        if (! (fold.span > 0)) add (c.due, at * v.cycle);
        else
        {
            add (c.due, at * way);
            if (twice (at)) add (c.dueBack, (2.0 - at) * way);
        }
    }
    if (late >= (double) (s1 - s0)) return true;
    v.main = {};
    v.main.fold = fold;
    v.main.pos = v.rate >= 0 ? (double) s0 + late : (double) s1 - 1.0 - late;
    v.main.step = (float) (1.0 / (v.tail.on ? xfadeN : 0.4 * xfadeN));   // out of silence: 2 ms, for what strikes
    v.main.on = true;
    v.resting = false;
    return true;
}

/** A point's voice begins: the sound from its beginning, once. */
void ShellEngine::startCopy (Voice& v, int k, int s0, int s1, double late, bool back) noexcept
{
    auto& c = v.copies[(size_t) k];
    auto& h = c.head;
    if (h.on && h.amp < 1.0f) return;   // it has just begun: the point has been taken across the end of the pass
    if (! drawChance (v)) return;   // left out, it does not begin: the one before goes on to its end
    if (h.on) endCopy (c);   // lower than the loop, it may not have ended
    status.pointStarts[(size_t) (&v - voice.data())][(size_t) k].fetch_add (1, std::memory_order_relaxed);
    c.st = v.copySt[k];
    c.ratio = std::exp2 (c.st / 12.0);
    c.fade = std::max (1.0, std::min (xfadeN, 0.25 * (s1 - s0) / std::max (1.0e-6, std::abs (v.rate) * c.ratio)));   // shorter in a sound of some ms, or two would meet
    h = {};
    h.fold = v.main.fold;
    h.rate = v.rate * c.ratio;
    h.pos = (back ? h.fold.from + h.fold.span : v.rate >= 0 ? (double) s0 : (double) s1 - 1.0) + late * c.ratio * (v.rate >= 0 ? 1.0 : -1.0);
    h.step = (float) (1.0 / (c.tail.on ? c.fade : 0.4 * c.fade));   // out of silence: 2 ms, for what strikes
    h.on = true;
}

void ShellEngine::endCopy (Copy& c) noexcept
{
    c.tail = c.head;
    c.tail.step = (float) (-1.0 / c.fade);
    c.head.on = false;
}

/** What sounds goes on by itself, at the pitch that its point has now, and ends with the sound: it never jumps, wherever the point is taken meanwhile. */
void ShellEngine::followCopy (Voice& v, int k, int s0, int s1, double speed) noexcept
{
    auto& c = v.copies[(size_t) k];
    auto& h = c.head;
    if (! (v.level[k] >= 1.0e-4f || v.levelT[k] >= 1.0e-4f)) h.on = c.tail.on = false;
    if (! h.on) return;
    if (! (std::abs (c.st - v.copySt[k]) <= 1.0e-9)) { c.st = v.copySt[k]; c.ratio = std::exp2 (c.st / 12.0); }
    h.rate = v.rate * speed * c.ratio;
    // mirror switched meanwhile: it ends as it began
    double from = s0, to = s1;
    if (h.fold.span > 0) { from = h.fold.from; to = from + 2.0 * h.fold.span; }
    else if (v.main.fold.span > 0) { from = v.main.fold.from; to = from + v.main.fold.span + 1.0; }
    else if (v.rate < 0) from -= v.stretch;
    else to += v.stretch;
    if (! (h.pos >= from && h.pos < to)) endCopy (c);
}

void ShellEngine::timeCopies (Voice& v, int s0, int s1) noexcept
{
    const bool mirrored = v.main.fold.span > 0;
    v.passWas = v.resting ? 1.0 : std::clamp ((v.rate < 0 ? s1 - 1.0 - v.main.pos : v.main.pos - s0) / (double) (s1 - s0), 0.0, 1.0);   // for when it is free again
    for (int k = 0; k < 4; ++k)
    {
        auto& c = v.copies[(size_t) k];
        followCopy (v, k, s0, s1, 1.0);
        for (auto& due : c.due)
        {
            if (due >= NOT_DUE || due - beatNow > 0.5 * beatStep) continue;
            due = NOT_DUE;
            if (v.level[k] >= 1.0e-4f || v.levelT[k] >= 1.0e-4f) startCopy (v, k, s0, s1, 0);
        }
        for (auto& due : c.dueBack)
        {
            if (due >= NOT_DUE || due - beatNow > 0.5 * beatStep) continue;
            due = NOT_DUE;
            if (mirrored && (v.level[k] >= 1.0e-4f || v.levelT[k] >= 1.0e-4f)) startCopy (v, k, s0, s1, 0, true);
        }
    }
}

/** Mirror: does the loop go by a point once more as it comes back? Not at the two ends, where it turns. */
bool ShellEngine::twice (double at) noexcept { return at > 1.0e-3 && at < 1.0 - 1.0e-3; }

/** Free: a point's voice begins when the loop passes by it, once in each pass (there and back: once each way) (owner: no more sounds than points), as the playhead of its window shows it. Higher than the loop it ends before,
    and there is silence until the next pass; lower, the next one takes its place. */
void ShellEngine::placeCopies (Voice& v, int s0, int s1) noexcept
{
    const double span = (double) (s1 - s0), reach = span + v.stretch;
    const double now = std::clamp ((v.rate < 0 ? s1 - 1.0 - v.main.pos : v.main.pos - s0) / reach, 0.0, 1.0);   // how far the loop is in this pass
    const double was = std::exchange (v.passWas, now);
    const bool again = now < was - 0.5;
    if (again || was < 0) status.loopStarts[(size_t) (&v - voice.data())].fetch_add (1, std::memory_order_relaxed);
    for (int k = 0; k < 4; ++k)
    {
        followCopy (v, k, s0, s1, reach / span);
        if (! (v.level[k] >= 1.0e-4f || v.levelT[k] >= 1.0e-4f)) continue;
        auto pass = [&] (double at, bool back)
        {
            if (again ? at > was || at <= now : at > was && at <= now) startCopy (v, k, s0, s1, (again && at > was ? now + 1.0 - at : now - at) * reach, back);
        };
        const double at = v.copyAt[k], before = std::exchange (v.copyWas[k], at);
        if (v.copyMoves[k] && ! again && at < before)
        {
            // it goes against the loop, a quarter of a beat at a time: they can have met in between, and neither has gone by the other
            const bool twoWays = v.main.fold.span > 0;
            const double going = twoWays ? 0.5 * at : at, goingBefore = twoWays ? 0.5 * before : before;
            if (was < goingBefore && was >= going) { startCopy (v, k, s0, s1, 0); continue; }
        }
        else if (v.copyMoves[k] && ! again && at > before && v.main.fold.span > 0 && was < 1.0 - 0.5 * before && was >= 1.0 - 0.5 * at) { startCopy (v, k, s0, s1, 0, true); continue; }
        if (! (v.main.fold.span > 0)) { pass (at, false); continue; }
        pass (0.5 * at, false);   // the pass is there and back
        if (twice (at)) pass (1.0 - 0.5 * at, true);
    }
}

void ShellEngine::renderCopies (Voice& v, const BufferData& b, int s0, int s1, float& outL, float& outR) noexcept
{
    // whether the loop has passed by one is looked at every 8 samples: in between they go on by themselves
    if (v.timed) timeCopies (v, s0, s1);
    else if (frameCounter % 8 == 0 || v.passWas < 0) placeCopies (v, s0, s1);
    float power = 1;   // also with those that are left out: the loop keeps its level
    for (int k = 0; k < 4; ++k)
    {
        auto& c = v.copies[(size_t) k];
        const float level = v.level[k];
        power += level * level;
        if (! c.head.on && ! c.tail.on) continue;
        // the fill's stereo phase opens them: 1 and 3 to one side, 2 and 4 to the other
        const float pan = v.stereo * (k % 2 == 0 ? -1.0f : 1.0f), gL = std::min (1.0f, 1.0f - pan) * level, gR = std::min (1.0f, 1.0f + pan) * level;
        for (Head* p : { &c.head, &c.tail })
        {
            if (! p->on) continue;
            float l = 0, r = 0;
            readHead (b, *p, p->rate, l, r, true);
            outL += l * p->amp * gL;
            outR += r * p->amp * gR;
            p->pos += p->rate;
            p->amp = std::min (1.0f, p->amp + p->step);
            if (p->amp <= 0) p->on = false;
        }
    }
    v.copyNorm = power > 1.0f ? 1.0f / std::sqrt (power) : 1.0f;   // as loud with four copies as with none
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
        const int grid = (int) shapes.loopStart[(size_t) n].load (std::memory_order_relaxed);
        Fold fold;
        if (shapes.mirror[(size_t) n].load (std::memory_order_relaxed) != 0) fold = { (double) s0, (double) (s1 - 1 - s0) };
        if (v.started && ! (v.main.fold == fold)) refold (v, fold, s0, s1);
        if (v.started) fold = v.main.fold;   // the one before, while its crossfade lasts
        if (fold.span > 0)
        {
            // it meets itself at both ends: nothing to fit
            s0 = (int) fold.from;
            s1 = s0 + 2 * (int) fold.span;
            v.stretch = 0;
            v.stretchOf = nullptr;
        }
        else if (grid > 0) { v.stretch = 0; v.stretchOf = nullptr; }   // nothing follows its end
        else
        {
            if (v.stretchOf != b) v.stretch = 0;
            fitLoop (v, *b, s0, s1);
        }
        const bool playing = grid <= 0 || timeVoice (v, s0, s1, fold, grid);
        if (frameCounter % CONTROL_N == 0)
        {
            const double pass = v.resting ? 0.0 : std::clamp ((v.rate < 0 ? s1 - v.main.pos : v.main.pos - s0) / (double) (s1 - s0 + v.stretch), 0.0, 1.0);
            const double repetition = (beatNow - v.passBeat) / v.cycle;
            v.passAt = ! playing ? -1.0 : fold.span > 0 ? 1.0 - std::abs (1.0 - 2.0 * pass) : grid <= 0 ? pass : repetition >= 0 && repetition <= 1.0 ? repetition : -1.0;
        }
        if (grid <= 0 && v.timed)
        {
            // in time no more: if it was waiting, it begins now
            v.timed = false;
            if (v.started && v.resting)
            {
                v.main = {};
                v.main.fold = fold;
                v.main.pos = v.rate >= 0 ? (double) s0 : (double) s1 - 1.0;
                v.main.step = (float) (1.0 / xfadeN);
                v.main.on = true;
            }
            v.resting = false;
        }
        if (! v.started && grid <= 0)
        {
            v.rate = v.rateT;   // a pass starts at its pitch (no glide from the last one)
            drawDetune (v);
            v.main = {};
            v.main.fold = fold;
            const double ahead = std::fmod ((double) v.startAhead * std::abs (v.rate), (double) std::max (1, s1 - s0));
            v.main.pos = v.rate >= 0 ? (double) s0 + ahead : (double) s1 - 1.0 - ahead;
            v.startAhead = 0;
            v.main.amp = v.fadeIn ? 0.0f : 1.0f;
            v.main.step = (float) (1.0 / xfadeN);
            v.fadeIn = false;
            v.main.on = true;
            v.tail.on = false;
            v.started = true;
            v.copies = {};
            v.passWas = -1;
        }
        if (grid <= 0) wrap (v, s0, s1);
        float cL = 0, cR = 0;
        if (playing) renderCopies (v, *b, s0, s1, cL, cR);

        float aL = 0, aR = 0, l = 0, r = 0;
        if (playing && ! v.resting)
        {
            readHead (*b, v.main, v.rate, aL, aR);
            aL *= v.main.amp;
            aR *= v.main.amp;
            if (v.main.amp < 1.0f) v.main.amp = std::min (1.0f, v.main.amp + v.main.step);
            v.main.pos += v.rate * (double) (s1 - s0 + v.stretch) / (double) (s1 - s0);
        }
        if (v.tail.on)
        {
            readHead (*b, v.tail, v.tail.rate, l, r);
            aL += l * v.tail.amp;
            aR += r * v.tail.amp;
            v.tail.pos += v.tail.rate;
            v.tail.amp += v.tail.step;
            if (v.tail.amp <= 0) v.tail.on = false;
        }
        const float g = v.g * env * v.copyNorm;
        xL = (aL + cL) * g;
        xR = (aR + cR) * g;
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
            readHead (*v.old, *h, h->rate, l, r);
            xL += l * g;
            xR += r * g;
            h->pos += h->rate;
            h->amp += h->step;
            any = true;
        }
        if (! any) retire (v);
    }

    for (int k = 0; k < 4; ++k) v.level[k] += (v.levelT[k] - v.level[k]) * kFx;
    v.tone += (v.toneT - v.tone) * kFx;
    v.drive += (v.driveT - v.drive) * kFx;
    v.stereo += (v.stereoT - v.stereo) * kFx;
    v.peak += (v.peakT - v.peak) * kFx;
    v.peakAt += (v.peakAtT - v.peakAt) * kFx;
    float yL = xL, yR = xR;

    // the fill colour: tone (dark = low-pass, light = high-pass) drive (saturated = soft clipping) and a resonance (hue: red = low, violet = high)
    if (v.toneMix > 0 || v.drive > 1.0e-4f || v.peak > 1.0e-4f)
    {
        Stereo y (yL, yR);   // both channels at once
        if (v.toneMix > 0)
        {
            Stereo lo, hi;
            v.fillTone.run (y, v.toneG, v.toneK, lo, hi);
            y = y + Stereo (v.toneMix) * ((v.toneLow ? lo : hi) - y);
        }
        if (v.drive > 1.0e-4f)
        {
            // at four times the rate, or its harmonics fold back; it comes in over the first 2 % of the drive (it is a few samples late)
            if (! v.driving) { v.over.clear(); v.driving = true; }
            if (v.drive != v.bentAt)
            {
                v.bentAt = v.drive;
                v.bentK = 1.0f + 5.0f * v.drive;
                v.bentNorm = v.drive / std::tanh (v.bentK);
            }
            const Stereo dry (1.0f - v.drive), k (v.bentK), wet (v.bentNorm);
            y = y + Stereo (std::min (1.0f, v.drive * 50.0f)) * (v.over.process (y, [&] (Stereo x) { return dry * x + wet * quickTanh (k * x); }) - y);
        }
        if (v.peak > 1.0e-4f)
        {
            // after the drive, whose harmonics it chooses from: the band comes forward and the rest goes back, so that the whole stays about as loud
            Stereo lo, hi, band;
            v.fillPeak.run (y, v.peakG, PEAK_WIDTH, lo, hi, &band);
            y = Stereo (1.0f - PEAK_REST * v.peak) * y + Stereo (PEAK_GAIN * v.peak) * band;
        }
        else v.fillPeak.clear();
        yL = y.left();
        yR = y.right();
    }
    if (! (v.drive > 1.0e-4f)) v.driving = false;

    outL = yL * v.pl;
    outR = yR * v.pr;
    if (! std::isfinite (outL + outR)) { recover (v); outL = outR = 0; }
    else v.scopeSum += 0.5f * (yL + yR);
}

void ShellEngine::readScope (int i, float* dst, int n) const noexcept
{
    const uint32_t end = status.scopeWrite.load (std::memory_order_acquire);
    const auto& ring = status.scope[(size_t) i];
    for (int k = 0; k < n; ++k) dst[k] = ring[(size_t) ((end - (uint32_t) (n - k)) % (uint32_t) Status::SCOPE_SIZE)].load (std::memory_order_relaxed);
}

void ShellEngine::recover (Voice& v) noexcept
{
    clearCopies (v);
    v.driving = false;   // its filters are cleared when it comes back
    v.fillTone.clear();
    v.fillPeak.clear();
    std::copy (std::begin (v.levelT), std::end (v.levelT), std::begin (v.level));
    v.g = v.gT; v.pl = v.plT; v.pr = v.prT;
    v.tone = v.toneT; v.drive = v.driveT; v.stereo = v.stereoT; v.peak = v.peakT; v.peakAt = v.peakAtT;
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
    if (over != nullptr && voice[(size_t) overShape].buf != over)
    {
        // an import, emptied, or undone: what is being recorded has the sound of before in it, so the slot begins again at the next beat
        discardRecording();
        sState = SamplerState::WaitingBeat;
    }

    const bool synced = p.syncToHost && p.hostValid;
    const double bpm = synced ? std::clamp (p.hostBpm, 1.0, 999.0) : (double) clampf (p.bpm, MIN_BPM, MAX_BPM);
    const bool playing = synced ? p.hostPlaying : p.play;
    const double bps = bpm / 60.0 / srD;   // beats per sample

    const double jump = synced && playing && wasPlaying ? p.hostPpq - beatPos : 0.0;
    if (synced && playing) beatPos = p.hostPpq;
    followTempo (bpm, bps, jump);
    curBpm = bpm;
    if (playing && ! wasPlaying)
    {
        if (! synced) beatPos = 0;
        for (auto& v : voice) if (env <= 0) v.started = false;
    }
    if (playing)
    {
        if (beatPos < blockBeat - 1.0e-6) for (auto& v : voice) for (auto& c : v.copies) { c.due.fill (NOT_DUE); c.dueBack.fill (NOT_DUE); }
        blockBeat = beatPos;
    }
    // beat edges: on the first sample if Play starts on a beat; a host that jumps back starts counting again
    if (playing && (! wasPlaying || beatPos < lastBeat)) lastBeat = std::ceil (beatPos - 1e-9) - 1.0;
    wasPlaying = playing;

    if (! p.sampling) samplingHeld = false;
    const bool canRecord = canSample (p.source, p.numInputs);
    const bool samplingOn = p.sampling && playing && ! samplingHeld && canRecord;
    if (! playing || ! canRecord) discardRecording();   // Stop also stops sampling: a recording that is not complete goes to no shape
    if (! playing || ! canRecord) sState = SamplerState::Idle;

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
            beatNow = beatPos;
            beatPos += bps;
        }
        beatEdge = edge;
        beatStep = bps;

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
        sinceLateBeat = lateBeat ? 0 : std::min (sinceLateBeat + 1, 1 << 30);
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
                float wasL = 0, wasR = 0;
                if (over != nullptr) overAt (recPos, wasL, wasR);
                recBuf->L[(size_t) recPos] = sL + wasL;
                recBuf->R[(size_t) recPos] = sR + wasR;
            }
            if (++recPos >= recLen)
            {
                finishRecording();
                sState = SamplerState::WaitingBeat;
                if (! samplingOn) sState = SamplerState::Idle;
                else if (onLateBeat()) startRecording (p, bpm);   // the next slot follows at once; if not, it waits for its beat (the host has jumped)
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
        status.playPos[i].store (len > 0 && vo.started ? clampf ((float) (vo.main.fold.at (vo.main.pos) / len), 0.0f, 1.0f) : 0.0f, std::memory_order_relaxed);
        status.passPos[i].store (len > 0 && vo.started && env > 0 ? (float) vo.passAt : -1.0f, std::memory_order_relaxed);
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

const BufferData* BufferPool::undo (int n)
{
    if (n < 0 || n >= NUM_SHAPES) return nullptr;
    BufferData* b = engine.buffers.previous[(size_t) n].exchange (nullptr);
    if (b != nullptr) engine.buffers.incoming[(size_t) n].exchange (b);
    return b;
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
        if (engine.buffers.incoming[(size_t) n].load() == b || engine.buffers.current[(size_t) n].load() == b || engine.buffers.fading[(size_t) n].load() == b
            || engine.buffers.previous[(size_t) n].load() == b)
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
