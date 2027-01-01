// Shell — engine tests (no JUCE). Usage: shell_engine_tests <sampleRate>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/ShellEngine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <map>
#include <vector>

// Counts allocations, to check that process() never allocates.
#if defined(__GNUC__) && ! defined(__clang__)
 #pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
static std::atomic<long> gAllocs { 0 };
static bool gTrap = false;   // SHELL_TRAP_ALLOC=1: abort at the allocation (debugging)
void* operator new (std::size_t n)
{
    gAllocs.fetch_add (1, std::memory_order_relaxed);
    if (gTrap && std::getenv ("SHELL_TRAP_ALLOC") != nullptr) std::abort();
    if (void* p = std::malloc (n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

using namespace shell;

namespace
{
int failures = 0, checks = 0;
double SR = 44100.0;

void check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok) { ++failures; std::printf ("FAIL: %s\n", what.c_str()); }
}

bool near (double a, double b, double tol) { return std::abs (a - b) <= tol; }

std::unique_ptr<BufferData> makeBuffer (int len, double sr, std::function<float (int)> f)
{
    auto b = std::make_unique<BufferData> (len, sr);
    for (int i = 0; i < len; ++i) b->L[(size_t) i] = b->R[(size_t) i] = f (i);
    b->len = len;
    return b;
}

/** Engine + pool + helpers. Every shape starts muted with no buffer; Play on; pitch and effects as asked. */
struct Rig
{
    std::unique_ptr<ShellEngine> e = std::make_unique<ShellEngine>();
    BufferPool pool { *e };
    Params p;
    std::vector<float> L, R, inL, inR;
    std::function<float (long)> input = [] (long) { return 0.0f; };   // input sample at absolute frame
    long frame = 0;

    Rig()
    {
        e->prepare (SR);
        for (int n = 0; n < NUM_SHAPES; ++n) e->shapes.mute[(size_t) n] = 1;
        p.play = true;
        p.pitchOn = true;
        p.pitchMin = -12; p.pitchMax = 12;
        p.syncToHost = false;
        p.lowCut = false;   // many tests follow a constant level
        p.numInputs = 2;
    }

    /** A shape at pitch position `py` (its height) with volume `vol`, in the middle (pan centre) unless `px` says. */
    void shape (int n, float py, float vol, std::unique_ptr<BufferData> b, float px = 0.5f)
    {
        e->shapes.x[(size_t) n] = px;
        e->shapes.y[(size_t) n] = py;
        e->shapes.volume[(size_t) n] = vol;
        e->shapes.mute[(size_t) n] = 0;
        if (b != nullptr) pool.publish (n, std::move (b));
    }

    int frames (double s) const { return (int) std::lround (s * SR); }

    /** Runs n frames in blocks; appends the output. A hook runs before each block. */
    void run (int n, int block = 256, std::function<void (long)> before = {})
    {
        const size_t start = L.size();
        L.resize (start + (size_t) n);
        R.resize (start + (size_t) n);
        inL.assign ((size_t) std::max (block, 1), 0.0f);
        inR.assign ((size_t) std::max (block, 1), 0.0f);
        for (int done = 0; done < n;)
        {
            const int m = std::min (block, n - done);
            if (before) before (frame);
            for (int i = 0; i < m; ++i) inL[(size_t) i] = inR[(size_t) i] = input (frame + i);
            e->process (inL.data(), inR.data(), L.data() + start + done, R.data() + start + done, m, p);
            done += m;
            frame += m;
        }
    }

    float peak (size_t from, size_t to) const
    {
        float m = 0;
        for (size_t i = from; i < std::min (to, L.size()); ++i) m = std::max (m, std::abs (L[i]));
        return m;
    }
    float minAbs (size_t from, size_t to) const
    {
        float m = 1e9f;
        for (size_t i = from; i < std::min (to, L.size()); ++i) m = std::min (m, std::abs (L[i]));
        return m;
    }
};

/** Shape n with these points, or only the first of them. */
void setPoints (Rig& r, int n, const float* xy, int count = 4)
{
    for (int k = 0; k < 2 * count; ++k) r.e->shapes.quad[(size_t) n][(size_t) k] = xy[k];
    for (int k = 0; k < 4; ++k) r.e->shapes.pointVolume[(size_t) n][(size_t) k] = k < count ? 1.0f : 0.0f;
}

void testHelpers()
{
    check (ShellEngine::copyLevel (START_X, START_Y, 1) == 0 && near (ShellEngine::copyLevel (START_X, 0, 1), 1, 1e-6) && near (ShellEngine::copyLevel (EDIT_SIZE, START_Y, 0.5f), 0.125, 1e-6)
               && ShellEngine::copyLevel (EDIT_SIZE, 0, 0) == 0, "a point: silent on the starting point, else as loud as its volume says, wherever it is");

    check (ShellEngine::slotSamples (2, 120, SR) == (int) std::lround (SR), "2 beats at 120 bpm = 1 s");
    check (ShellEngine::slotSamples (1, 60, SR) == (int) std::lround (SR), "1 beat at 60 bpm = 1 s");
    check (ShellEngine::slotSamples (99, 120, SR) == ShellEngine::slotSamples (MAX_BEATS, 120, SR), "beats clamped");
    check (ShellEngine::slotSamples (5, 120, SR, BEATS_PER_BAR) == (int) std::lround (SR * 10), "5 bars at 120 bpm = 10 s");

    Params p;
    p.pitchMin = -12; p.pitchMax = 12;
    check (near (ShellEngine::pitchFor (1.0f, p), 12, 1e-9) && near (ShellEngine::pitchFor (0.0f, p), -12, 1e-9)
               && near (ShellEngine::pitchFor (0.5f, p), 0, 1e-9),
           "x -> semitones, linear over the pitch range");
    check (near (ShellEngine::yForPitch (6, p), 0.75, 1e-6), "pitch -> y");
    {
        float l = 0, r = 0;
        ShellEngine::panFor (0.5f, l, r);
        const bool mid = near (l, 1, 1e-6) && near (r, 1, 1e-6);
        ShellEngine::panFor (1.0f, l, r);
        const bool right = near (l, 0, 1e-6) && near (r, 1, 1e-6);
        ShellEngine::panFor (0.25f, l, r);
        const bool leftish = near (l, 1, 1e-6) && near (r, 1.4142136 * std::sin (0.25 * 1.5707963), 1e-5);
        check (mid && right && leftish, "balance from x: both sides in the middle, the far side fades out");
    }
    p.pitchOn = false;
    check (ShellEngine::pitchFor (0.9f, p) == 0, "Pitch off: 0 st everywhere");
    p.pitchOn = true;
    p.pitchGrid = PitchGrid::Scale;
    p.scale = 0;   // chromatic
    check (near (ShellEngine::pitchFor (0.53f, p), 1, 1e-9), "Scale grid quantises the pitch");

    check (ShellEngine::gainFor (1) == 1 && near (ShellEngine::gainFor (0.5f), 0.125, 1e-7) && ShellEngine::gainFor (0) == 0,
           "y -> gain = y cubed");

    PathData path;
    path.t = { 0.0f, 1.0f };
    path.x = { 0.0f, 1.0f };
    path.y = { 0.2f, 0.4f };
    path.duration = 1.5;
    float x = -1, y = -1;
    ShellEngine::pathAt (path, 0.25, x, y);
    check (near (x, 0.25, 1e-6) && near (y, 0.25, 1e-6), "path interpolated between points");
    ShellEngine::pathAt (path, 1.25, x, y);
    check (near (x, 1.0, 1e-6), "path holds its last point until the loop ends");
    ShellEngine::pathAt (path, 1.75, x, y);
    check (near (x, 0.25, 1e-6), "path loops");
    // a time just below the last point, which rounds up to it as a float (read past the path before the fix)
    PathData three = path;
    three.t = { 0.0f, 0.5f, 1.0f };
    three.x = { 0.0f, 0.5f, 1.0f };
    three.y = { 0.0f, 0.0f, 0.0f };
    ShellEngine::pathAt (three, 1.0 - 1.0e-12, x, y);
    check (near (x, 1.0, 1e-6), "path: a time that rounds up to the last point stays inside the path");
}

void testStoppedSilent()
{
    Rig r;
    r.p.play = false;
    r.shape (0, 0.5f, 1.0f, makeBuffer (r.frames (0.5), SR, [] (int) { return 0.5f; }));
    r.run (r.frames (0.2));
    check (r.peak (0, r.L.size()) == 0.0f, "stopped: silence");
}

void testDryUnityAndGain()
{
    Rig r;
    r.shape (0, 0.5f, 1.0f, makeBuffer (r.frames (0.5), SR, [] (int) { return 0.5f; }));
    r.run (r.frames (0.4));
    const size_t from = (size_t) r.frames (0.2);
    // master: sum x 0.5; untouched square: dry at unity
    check (near (r.peak (from, r.L.size()), 0.25, 1e-3) && near (r.minAbs (from, r.L.size()), 0.25, 1e-3),
           "full volume, untouched square: the buffer at unity (x 0.5 master)");
    check (near (r.R[(size_t) r.frames (0.2)], 0.25, 1e-3), "stereo: right too");

    Rig h;
    h.shape (0, 0.5f, 0.5f, makeBuffer (h.frames (0.5), SR, [] (int) { return 0.5f; }));
    h.run (h.frames (0.3));
    check (near (h.L[(size_t) h.frames (0.25)], 0.25 * 0.125, 1e-3), "volume 0.5: gain 1/8");

    Rig pr;
    pr.shape (0, 0.5f, 1.0f, makeBuffer (pr.frames (0.5), SR, [] (int) { return 0.5f; }), 1.0f);
    pr.run (pr.frames (0.3));
    check (std::abs (pr.L[(size_t) pr.frames (0.25)]) < 1e-4f && near (pr.R[(size_t) pr.frames (0.25)], 0.25, 1e-3),
           "x at the right: only the right channel, at unity");

    Rig m;
    m.shape (0, 0.5f, 1.0f, makeBuffer (m.frames (0.5), SR, [] (int) { return 0.5f; }));
    m.e->shapes.mute[0] = 1;
    m.run (m.frames (0.3));
    check (m.peak ((size_t) m.frames (0.15), m.L.size()) < 1e-4f, "muted: silent");

    Rig v;
    v.p.masterDb = -6.0206f;
    v.shape (0, 0.5f, 1.0f, makeBuffer (v.frames (0.5), SR, [] (int) { return 0.5f; }));
    v.run (v.frames (0.3));
    check (near (v.L[(size_t) v.frames (0.25)], 0.125, 1e-3), "master volume in dB");
    float pl = v.e->status.peakL.exchange (0);
    check (near (pl, 0.125, 0.01), "output peak meter");

    // the master volume settles exactly on its target (no glide left once it stops moving)
    const size_t tail = v.L.size() - (size_t) v.frames (0.05);
    check (v.peak (tail, v.L.size()) - v.minAbs (tail, v.L.size()) < 1.0e-7f, "master volume: settled, constant");

    // a mono output (Params::monoOut): the downmix on the left, metered as heard (guide §6)
    Rig mo;
    mo.p.monoOut = true;
    mo.shape (0, 0.5f, 1.0f, makeBuffer (mo.frames (0.5), SR, [] (int) { return 0.5f; }), 1.0f);   // x at the right
    mo.run (mo.frames (0.3));
    const size_t at = (size_t) mo.frames (0.25);
    check (near (mo.L[at], 0.125, 1e-3) && near (mo.R[at], 0.125, 1e-3), "mono output: the downmix (right-only shape at half level)");
    check (near (mo.e->status.peakL.exchange (0), 0.125, 0.01) && near (mo.e->status.peakR.exchange (0), 0.125, 0.01), "mono output: metered as heard");
}

/** Mean step between consecutive output samples of a ramp buffer (= rate x slope x 0.5). */
double meanStep (const Rig& r, size_t from, size_t to)
{
    double sum = 0;
    int cnt = 0;
    for (size_t i = from + 1; i < to; ++i)
    {
        const double d = r.L[i] - r.L[i - 1];
        if (std::abs (d) < 0.01) { sum += d; ++cnt; }   // skip the loop jumps
    }
    return cnt > 0 ? sum / cnt : 0;
}

void testMirror()
{
    const int len = (int) (SR * 1.0);
    auto ramp = [len] (int i) { return (float) i / (float) len; };
    // there and back: a ramp is a triangle, twice as long, that turns at the two ends of the region without a step
    for (const auto& c : { std::array<float, 3> { 0, 1, 0.5f }, std::array<float, 3> { 0.25f, 0.5f, 1.0f } })
    {
        const double rate = c[2] > 0.9f ? 2.0 : 1.0, from = c[0] * len, S = (c[1] - c[0]) * len - 1.0;
        Rig r;
        r.shape (0, c[2], 1.0f, makeBuffer (len, SR, ramp));
        r.e->shapes.regionStart[0] = c[0];
        r.e->shapes.regionEnd[0] = c[1];
        r.e->shapes.mirror[0] = 1;
        r.run (r.frames (4.3));
        // the scale and the delay of the output, from the plain loop's first half second
        double worst = 0, step = 0;
        const size_t a = (size_t) r.frames (0.3);
        int late = 0;
        double best = 1e9;
        auto want = [&] (double t) { double q = std::fmod (t * rate, 2 * S); return 0.5 * (from + (q > S ? 2 * S - q : q)) / len; };
        for (int d = 0; d < 400; ++d) { double e = 0; for (int k = 0; k < 20; ++k) { const size_t i = a + (size_t) (k * r.frames (0.15)); e += std::abs (r.L[i] - want ((double) i - d)); } if (e < best) { best = e; late = d; } }
        for (size_t i = a; i < r.L.size(); ++i) { worst = std::max (worst, std::abs (r.L[i] - want ((double) i - late))); step = std::max (step, (double) std::abs (r.L[i] - r.L[i - 1])); }
        check (worst < 0.002 && step < 3.0 * rate * 0.5 / len, "mirror: there and back, twice as long, no step at the turns (off by " + std::to_string (worst) + ", step " + std::to_string (step * len) + ", late " + std::to_string (late) + ")");
        check (r.e->status.playPos[0].load() >= c[0] - 1e-3f && r.e->status.playPos[0].load() <= c[1] + 1e-3f, "mirror: the playhead stays in the region");
    }
    {
        // the playhead that is seen: up to the end of the region and back down, no jump to its start
        Rig r;
        r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, ramp));
        r.e->shapes.regionStart[0] = 0.2f;
        r.e->shapes.regionEnd[0] = 0.6f;
        r.e->shapes.mirror[0] = 1;
        float last = -1, lo = 1, hi = 0, jump = 0;
        int turns = 0, way = 1;
        for (int k = 0; k < 400; ++k)   // 4 s: five passes there and back of 0.8 s
        {
            r.run (r.frames (0.01));
            const float at = r.e->status.playPos[0].load();
            if (last >= 0)
            {
                jump = std::max (jump, std::abs (at - last));
                if (const int now = at > last ? 1 : -1; now != way) { way = now; ++turns; }
            }
            last = at; lo = std::min (lo, at); hi = std::max (hi, at);
        }
        check (jump < 0.012f && turns >= 9 && turns <= 10 && near (lo, 0.2, 0.011) && near (hi, 0.6, 0.011), "mirror: the playhead goes there and back (" + std::to_string (turns) + " turns, " + std::to_string (lo) + " to " + std::to_string (hi) + ", biggest step " + std::to_string (jump) + ")");
    }
    // on and off, the region dragged, copies, high and low, reversed before: no clicks, and never out of the region
    {
        Rig r;
        r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [] (int i) { return 0.5f * (float) std::sin (2.0 * 3.14159265358979 * 110.0 * i / SR); }));
        r.run (r.frames (0.4));
        const float loud = r.peak ((size_t) r.frames (0.2), r.L.size());
        double plain = 0;
        for (size_t i = (size_t) r.frames (0.2); i < r.L.size(); ++i) plain = std::max (plain, (double) std::abs (r.L[i] - r.L[i - 1]));
        const size_t from = r.L.size();
        for (int k = 0; k < 60; ++k)
        {
            r.e->shapes.mirror[0] = k % 3 == 0 ? 0 : 1;
            r.e->shapes.reverse[0] = k % 2 == 0 ? 1 : 0;
            r.e->shapes.regionEnd[0] = 1.0f - 0.01f * (float) (k % 40);
            r.run (r.frames (0.037));
        }
        double step = 0;
        for (size_t i = from; i < r.L.size(); ++i) step = std::max (step, (double) std::abs (r.L[i] - r.L[i - 1]));
        check (step < 4.0 * plain && r.peak (from, r.L.size()) < 1.3f * loud, "mirror: on, off and the region dragged without clicks (" + std::to_string (step / plain) + " times a plain step)");
    }
    {
        // a copy an octave over a loop there and back
        Rig r;
        r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [] (int i) { return 0.5f * (float) std::sin (2.0 * 3.14159265358979 * 300.0 * i / SR); }));
        const float q[8] = { 60, 0, EDIT_SIZE, 0, EDIT_SIZE, EDIT_SIZE, 0, EDIT_SIZE };
        setPoints (r, 0, q);
        r.e->shapes.mirror[0] = 1;
        r.run (r.frames (5.0));
        bool finite = true;
        for (float x : r.L) finite = finite && std::isfinite (x);
        check (finite && r.peak ((size_t) r.frames (3.0), r.L.size()) > 0.1f && r.peak (0, r.L.size()) < 1.5f, "mirror: with copies");
    }
}

void testPitchAndReverse()
{
    const int len = (int) (SR * 1.0);
    auto ramp = [len] (int i) { return (float) i / (float) len; };
    const double slope = 0.5 / len;   // per buffer sample, after the master's 0.5

    Rig a;
    a.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, ramp));
    a.run (a.frames (0.5));
    check (near (meanStep (a, (size_t) a.frames (0.2), a.L.size()) / slope, 1.0, 0.01), "x = middle: rate 1");

    Rig b;
    b.shape (0, 1.0f, 1.0f, makeBuffer (len, SR, ramp));
    b.run (b.frames (0.3));
    check (near (meanStep (b, (size_t) b.frames (0.1), b.L.size()) / slope, 2.0, 0.02), "x = right: +12 st plays twice as fast");

    Rig c;
    c.shape (0, 0.0f, 1.0f, makeBuffer (len, SR, ramp));
    c.run (c.frames (0.5));
    check (near (meanStep (c, (size_t) c.frames (0.2), c.L.size()) / slope, 0.5, 0.01), "x = left: -12 st half speed");

    Rig d;
    d.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, ramp));
    d.e->shapes.reverse[0] = 1;
    d.run (d.frames (0.5));
    check (near (meanStep (d, (size_t) d.frames (0.2), d.L.size()) / slope, -1.0, 0.01), "reverse plays backwards");

    Rig f;   // a file at half the output rate plays at half the speed in buffer samples
    f.shape (0, 0.5f, 1.0f, makeBuffer (len, SR * 0.5, ramp));
    f.run (f.frames (0.5));
    check (near (meanStep (f, (size_t) f.frames (0.2), f.L.size()) / slope, 0.5, 0.01), "rate follows the buffer's sample rate");
}

void testRegionLoop()
{
    const int len = (int) (SR * 0.2);
    Rig r;
    r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [len] (int i) { return (float) i / (float) len; }));
    r.e->shapes.regionStart[0] = 0.25f;
    r.e->shapes.regionEnd[0] = 0.5f;
    r.run (r.frames (0.6));
    // values inside the region (x 0.5 master), apart from the 5 ms crossfades
    int outside = 0, total = 0;
    for (size_t i = (size_t) r.frames (0.05); i < r.L.size(); ++i)
    {
        ++total;
        const float v = r.L[i] / 0.5f;
        if (v < 0.24f || v > 0.51f) ++outside;
    }
    check (outside < total / 20, "plays only its region");
    // several loops in 0.6 s: region = 0.05 s
    int jumps = 0;   // falls back to the start (crossfaded over 5 ms)
    bool falling = false;
    const size_t w = (size_t) r.frames (0.003);
    for (size_t i = w; i < r.L.size(); ++i)
    {
        const float d = r.L[i] - r.L[i - w];
        if (d < -0.02f && ! falling) { ++jumps; falling = true; }
        if (d > 0) falling = false;
    }
    check (jumps >= 10, "loops over the region");
}

void testLoopSeamless()
{
    const int len = (int) (SR * 0.05);
    Rig r;
    r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [] (int i) { return 0.5f * (float) std::sin (i * 0.0371); }));
    r.run (r.frames (0.5));
    float maxJump = 0;
    for (size_t i = (size_t) r.frames (0.1) + 1; i < r.L.size(); ++i)
        maxJump = std::max (maxJump, std::abs (r.L[i] - r.L[i - 1]));
    check (r.peak ((size_t) r.frames (0.1), r.L.size()) > 0.2f, "loop keeps sounding");
    check (maxJump < 0.05f, "no click at the loop point (crossfade)");
}

/** The time of a pass: a loop with one bump in the middle, timed by the bump's centre in the first pass and `passes` later. */
double passSamples (int passes, float y, bool reverse, float from, float to, double fileRate, double expected)
{
    const int len = (int) (SR * 0.1);
    const double mid = len * 0.5 * (from + to), wide = len * 0.02;
    Rig r;
    r.shape (0, y, 1.0f, makeBuffer (len, fileRate, [=] (int i) { const double d = (i - mid) / wide; return (float) (0.8 * std::exp (-d * d)); }));
    r.e->shapes.reverse[0] = reverse ? 1 : 0;
    r.e->shapes.regionStart[0] = from;
    r.e->shapes.regionEnd[0] = to;
    r.run ((int) (expected * (passes + 1.0)) + 1000);
    auto centre = [&] (double around)
    {
        double sum = 0, at = 0;
        for (long i = std::max (0L, (long) (around - expected / 2)); i < std::min ((long) r.L.size(), (long) (around + expected / 2)); ++i)
        {
            sum += r.L[(size_t) i];
            at += r.L[(size_t) i] * (double) i;
        }
        return sum > 0 ? at / sum : -1.0;
    };
    const double first = r.e->latency() + expected / 2;
    return (centre (first + expected * passes) - centre (first + expected)) / (passes - 1);
}

void testLoopLength()
{
    // whole beats stay on the beat however many passes (owner, 2026-12-29); each pass lasts the region divided by the rate
    const int len = (int) (SR * 0.1), passes = 121;
    struct Case { const char* name; float y; bool reverse; float from, to; double fileRate, rate; };
    const Case cases[] = {
        { "forward", 0.5f, false, 0, 1, SR, 1 },          { "reverse", 0.5f, true, 0, 1, SR, 1 },
        { "+12 st", 1.0f, false, 0, 1, SR, 2 },           { "-12 st", 0.0f, false, 0, 1, SR, 0.5 },
        { "+6 st reversed", 0.75f, true, 0, 1, SR, std::exp2 (0.5) },
        { "a region", 0.5f, false, 0.25f, 0.75f, SR, 1 }, { "a region reversed, +12 st", 1.0f, true, 0.25f, 0.75f, SR, 2 },
        { "a file at another rate", 0.5f, false, 0, 1, SR * 0.75, 0.75 } };
    for (const auto& c : cases)
    {
        const double span = std::ceil ((double) c.to * len) - std::floor ((double) c.from * len), want = span / c.rate;
        const double got = passSamples (passes, c.y, c.reverse, c.from, c.to, c.fileRate, want);
        check (std::abs (got - want) * passes < 0.5, std::string ("a loop's pass, ") + c.name + ": " + std::to_string (got) + " samples for " + std::to_string (want));
    }
    // sample for sample: two beats at 120, the pass 150 the same as the pass 1
    Rig r;
    const int two = ShellEngine::slotSamples (1, 120, SR);
    r.shape (0, 0.5f, 1.0f, makeBuffer (two, SR, [] (int i) { return 0.5f * (float) std::sin (i * 0.0371) * (float) std::cos (i * 0.00093); }));
    r.run (two * 151 + 1000);
    bool same = true;
    const size_t at = (size_t) (two + r.e->latency());
    for (size_t i = 0; i < (size_t) two; ++i) same = same && std::abs (r.L[at + i] - r.L[at + i + (size_t) two * 149]) < 1e-6f;
    check (same, "a loop of a beat is still on the beat 150 passes later, sample for sample");
}

/** Sampler rig: the input is the frame number scaled, so each buffer shows which frames it took. */
struct SamplerRig : Rig
{
    double bpm;
    explicit SamplerRig (double b = 120) : bpm (b)
    {
        p.bpm = (float) bpm;
        input = [] (long f) { return (float) (f + 1) * 1e-6f; };
    }
    void prepareBuffers()
    {
        int longest = 0;
        for (auto& b : e->shapes.beats) longest = std::max (longest, b.load());
        pool.ensureBlanks (ShellEngine::slotSamples (longest, bpm, SR), SR);
    }
    long firstFrame (int n) const   // the input frame its buffer starts with
    {
        const auto* b = pool.bufferOf (n);
        if (b == nullptr || b->len.load() == 0) return -1;
        return std::lround (b->L[0] * 1e6) - 1;
    }
    bool contiguous (int n) const
    {
        const auto* b = pool.bufferOf (n);
        const int len = b->len.load();
        for (int i = 1; i < len; ++i)
            if (std::lround (b->L[(size_t) i] * 1e6) != std::lround (b->L[(size_t) i - 1] * 1e6) + 1) return false;
        return true;
    }
};

void testDetune()
{
    // a ramp per pass: its slope is that pass's rate. Another one at every pass, constant within it, inside +/- the detune
    const int len = (int) (SR * 0.1);
    auto rates = [len] (float detune, bool pitchOn, bool reverse)
    {
        Rig r;
        r.p.pitchOn = pitchOn;
        r.e->shapes.detune[0] = detune;
        r.e->shapes.reverse[0] = reverse ? 1 : 0;
        r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [len] (int i) { return (float) i / (float) len; }));
        r.run (r.frames (8.0));
        std::vector<double> cents;
        const float sign = reverse ? -1.0f : 1.0f;
        const int w = len / 4;
        for (size_t i = (size_t) (5 * len); i + (size_t) len < r.L.size();)   // the volume has settled
        {
            // the middle of the pass, away from the loop point
            const float v = r.L[i] * 2.0f;
            if ((reverse ? 1.0f - v : v) > 0.3f && (reverse ? 1.0f - v : v) < 0.32f)
            {
                const double a = (double) (r.L[i + (size_t) w] - r.L[i]) * sign, b = (double) (r.L[i + (size_t) (2 * w)] - r.L[i + (size_t) w]) * sign;
                const double unit = 0.5 * w / len;
                if (a > 0 && b > 0 && std::abs (a - b) < 0.002 * unit)
                {
                    cents.push_back (1200.0 * std::log2 ((a + b) / (2 * unit)));
                    i += (size_t) (len / 2);
                }
                else ++i;   // the fall of the crossfade
            }
            else ++i;
        }
        return cents;
    };
    for (bool reverse : { false, true })
    {
        const auto c = rates (0.5f, true, reverse);
        const auto lo = std::min_element (c.begin(), c.end()), hi = std::max_element (c.begin(), c.end());
        int same = 0;
        for (size_t i = 1; i < c.size(); ++i) if (std::abs (c[i] - c[i - 1]) < 0.01) ++same;
        check (c.size() > 60 && *lo >= -51 && *hi <= 51 && *lo < -30 && *hi > 30 && same < 3,
               std::string ("detune +/-50 ct") + (reverse ? ", reversed: " : ": ") + std::to_string (c.size()) + " passes, " + (c.empty() ? "" : std::to_string (*lo) + " to " + std::to_string (*hi)) + " ct, a new one each");
    }
    for (double x : rates (0.0f, true, false)) if (std::abs (x) > 0.5) { check (false, "detune off: the pitch as it is"); break; }
    const auto off = rates (1.0f, false, false);
    bool flat = ! off.empty();
    for (double x : off) flat = flat && std::abs (x) < 0.5;
    check (flat, "Pitch off: no detune either");
}

/** The biggest step from one sample to the next, after the start. */
float maxStep (const Rig& r, double fromS)
{
    float m = 0;
    for (size_t i = (size_t) r.frames (fromS) + 1; i < r.L.size(); ++i) m = std::max (m, std::abs (r.L[i] - r.L[i - 1]));
    return m;
}

void testLoopClick()
{
    // the worst case: a sound that is loud at both ends, with opposite signs (a step of 0.9 without the crossfade)
    struct Case { const char* name; float y; bool reverse; float from, to; };
    const Case cases[] = { { "forward", 0.5f, false, 0, 1 }, { "reverse", 0.5f, true, 0, 1 }, { "+7 st", 0.79f, false, 0, 1 },
                           { "-5 st reversed", 0.29f, true, 0, 1 }, { "a region", 0.5f, false, 0.2f, 0.7f }, { "+12 st, a region reversed", 1.0f, true, 0.2f, 0.7f } };
    for (const auto& c : cases)
    {
        const int len = (int) (SR * 0.1);
        Rig r;
        r.shape (0, c.y, 1.0f, makeBuffer (len, SR, [len] (int i) { return 0.9f - 1.8f * (float) i / (float) len; }));
        r.e->shapes.reverse[0] = c.reverse ? 1 : 0;
        r.e->shapes.regionStart[0] = c.from;
        r.e->shapes.regionEnd[0] = c.to;
        if (c.from > 0) r.e->shapes.detune[0] = 1.0f;   // and with another pitch at each pass
        r.run (r.frames (1.0));
        const float step = maxStep (r, 0.05);
        check (step < 0.9 / (LOOP_XFADE_S * SR) * 1.5, std::string ("no click at the loop point, ") + c.name + " (" + std::to_string (step) + ")");
    }
    // a slot recorded again over itself, in step with its loop: another sound, no click where the write head comes behind
    SamplerRig s;
    for (int n = 0; n < NUM_SHAPES; ++n) { s.e->shapes.beats[(size_t) n] = 1; s.e->shapes.slotOn[(size_t) n] = n == 0 ? 1 : 0; s.e->shapes.locked[(size_t) n] = n == 0 ? 0 : 1; }
    s.prepareBuffers();
    s.shape (0, 0.5f, 1.0f, nullptr);
    const long one = ShellEngine::slotSamples (1, 120, SR);
    s.input = [one] (long f) { return f / one % 2 == 0 ? 0.5f : -0.5f; };
    s.p.sampling = true;
    s.run ((int) one * 9);
    const float step = maxStep (s, 1.02);
    check (s.peak ((size_t) one * 4, s.L.size()) > 0.2f && step < 0.01f * (float) (44100.0 / SR), "no click when a slot is recorded again in step with its loop (" + std::to_string (step) + ")");
}

void testLoopKnock()
{
    // a low tone in a loop that does not hold whole cycles, up to the end of the sound (owner: a knock near +36 st): the sharpest bend of the
    // wave at the loop point against the tone's own. Read back as in a mirror it was up to 4 times what is allowed here
    struct Case { const char* name; float st; bool reverse; };
    for (const auto& c : { Case { "no pitch", 0, false }, Case { "+12 st", 12, false }, Case { "+36 st", 36, false }, Case { "+36 st reversed", 36, true } })
        for (double part : { 0.2, 0.35, 0.5, 0.8 })
        {
            const double hz = 47.0, w = 6.283185307179586 * hz / SR * std::exp2 (c.st / 12.0);
            Rig r;
            r.p.pitchMin = -36;
            r.p.pitchMax = 36;
            r.p.limiter = false;
            r.e->shapes.reverse[0] = c.reverse ? 1 : 0;
            r.shape (0, (c.st + 36.0f) / 72.0f, 1.0f, makeBuffer ((int) (SR / hz * (40 + part)), SR, [hz] (int i) { return 0.5f * (float) std::sin (6.283185307179586 * hz / SR * i); }));
            r.run (r.frames (c.st > 20 ? 0.8 : 2.0));
            double bend = 0;
            float top = 0;
            const int d = std::max (1, (int) (SR / 8000.0));
            for (size_t i = (size_t) r.frames (0.2); i + (size_t) d < r.L.size(); ++i)
            {
                bend = std::max (bend, (double) std::abs (r.L[i + (size_t) d] - 2 * r.L[i] + r.L[i - (size_t) d]));
                top = std::max (top, std::abs (r.L[i]));
            }
            // the crossfade itself has two corners, of up to 2 / its length
            const double own = 0.25 * (w * w * d * d + 2.0 * d / (LOOP_XFADE_S * SR));
            if (part == 0.35) std::printf ("  loop of a low tone, %s: bend %.2f of what is allowed\n", c.name, bend / own);
            check (bend < own * 1.2 && top < 0.27f, std::string ("no knock at the end of a sound that loops, ") + c.name + ", " + std::to_string (part) + " (" + std::to_string (bend / own) + ", " + std::to_string (top) + ")");
        }
    // and the level: in the middle of a wave, the two passes nearly cancelled each other in the crossfade (owner's recording). The lowest and the
    // highest level of a wave, all along; and the pass lasts its exact length all the same
    for (const auto& c : { Case { "no pitch", 0, false }, Case { "+12 st", 12, false }, Case { "+36 st", 36, false }, Case { "+36 st reversed", 36, true }, Case { "-12 st", -12, false } })
        for (double part : { 0.2, 0.35, 0.5, 0.8 })
            for (bool inside : { false, true })   // to the end of the sound, or a region inside it
            {
                const double hz = 47.0, now = hz * std::exp2 (c.st / 12.0);
                const int one = (int) (SR / hz * (50 + part));
                Rig r;
                r.p.pitchMin = -36;
                r.p.pitchMax = 36;
                r.p.limiter = false;
                r.e->shapes.reverse[0] = c.reverse ? 1 : 0;
                if (inside) { r.e->shapes.regionStart[0] = 0.25f; r.e->shapes.regionEnd[0] = 0.75f; }
                r.shape (0, (c.st + 36.0f) / 72.0f, 1.0f, makeBuffer (inside ? 2 * one : one, SR, [hz] (int i) { return 0.5f * (float) std::sin (6.283185307179586 * hz / SR * i); }));
                r.run (r.frames (c.st > 20 ? 1.0 : c.st < 0 ? 5.0 : 2.5));
                const size_t wave = (size_t) std::lround (SR / now);
                double lowest = 1e9, highest = 0;
                for (size_t i = (size_t) r.frames (0.2); i + wave < r.L.size(); i += std::max ((size_t) 1, wave / 8))
                {
                    double e = 0;
                    for (size_t k = 0; k < wave; ++k) e += (double) r.L[i + k] * r.L[i + k];
                    lowest = std::min (lowest, e);
                    highest = std::max (highest, e);
                }
                const double dip = 10.0 * std::log10 (highest / lowest);
                check (dip < 0.7, std::string ("a tone in a loop keeps its level where it ends, ") + c.name + (inside ? ", a region, " : ", ") + std::to_string (part) + " (" + std::to_string (dip) + " dB)");
            }
    {
        // the switch: off, the tone keeps its exact pitch and is cut where the loop ends; on, it goes on
        auto dip = [] (bool smooth)
        {
            Rig r;
            r.p.smoothLoops = smooth;
            r.shape (0, 1.0f, 1.0f, makeBuffer ((int) (SR / 188.0 * 200.5), SR, [] (int i) { return 0.5f * (float) std::sin (6.283185307179586 * 188.0 / SR * i); }));
            r.run (r.frames (2.0));
            const size_t wave = (size_t) std::lround (SR / 376.0);
            double lowest = 1e9, highest = 0;
            for (size_t i = (size_t) r.frames (0.2); i + wave < r.L.size(); i += wave / 8)
            {
                double e = 0;
                for (size_t k = 0; k < wave; ++k) e += (double) r.L[i + k] * r.L[i + k];
                lowest = std::min (lowest, e);
                highest = std::max (highest, e);
            }
            return 10.0 * std::log10 (highest / lowest);
        };
        const double on = dip (true), off = dip (false);
        check (on < 0.7 && off > 3, "Smooth loops: on " + std::to_string (on) + " dB, off " + std::to_string (off) + " dB");
    }
    {
        // a low tone with a bump: stretched, and 100 passes later still on time
        const int len = (int) (SR / 47.0 * 40.5), passes = 100;
        Rig r;
        r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [len] (int i) { const double d = (i - len * 0.5) / (SR * 0.0005); return (float) (0.3 * std::sin (6.283185307179586 * 47.0 / SR * i) + 0.6 * std::exp (-d * d)); }));
        r.run (len * (passes + 2));
        auto peak = [&] (int pass) { const auto a = r.L.begin() + (long) len * pass + len / 4; return (double) (std::max_element (a, a + len / 2) - r.L.begin()); };
        const double off = peak (passes + 1) - peak (1) - (double) len * passes;
        check (std::abs (off) <= 1, "and a pass still lasts its exact length (" + std::to_string (off) + " samples off after 100)");
    }
    // how long it takes: it is done in the audio thread when a recording is complete
    auto b = makeBuffer ((int) SR * 2, SR, [] (int i) { return (float) std::sin (i * 0.0067); });
    const auto from = std::chrono::steady_clock::now();
    for (int k = 0; k < 50; ++k) b->ends.make (b->L.data(), b->R.data(), b->len.load(), b->sr);
    const auto half = std::chrono::steady_clock::now();
    int sum = 0;
    for (int k = 0; k < 50; ++k) sum += b->ends.stretch (b->L.data(), b->R.data(), b->len.load(), k, b->len.load(), false, b->sr);
    const auto end = std::chrono::steady_clock::now();
    std::printf ("  the ends of a sound: %.0f us; a loop's stretch: %.0f us (%d)\n", std::chrono::duration<double, std::micro> (half - from).count() / 50, std::chrono::duration<double, std::micro> (end - half).count() / 50, sum);
}

float rmsOf (const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0;
    size_t n = 0;
    for (size_t i = from; i < std::min (to, x.size()); ++i) { s += x[i] * x[i]; ++n; }
    return (float) std::sqrt (s / std::max<size_t> (1, n));
}

void testRotation()
{
    auto near2 = [] (float x, float y, float a, float b) { return std::abs (x - a) < 0.01f && std::abs (y - b) < 0.01f; };
    float x = 150, y = 60;
    ShellEngine::turnPoint (x, y, 90);
    const bool quarter = near2 (x, y, EDIT_SIZE - 60, 150);
    ShellEngine::turnPoint (x, y, -90);
    bool back = near2 (x, y, 150, 60), circle = true;
    const float half = EDIT_SIZE * 0.5f;
    for (int d = 0; d <= 360; d += 7)
        for (const auto& p : { std::pair<float, float> { 0, 0 }, { EDIT_SIZE, 30 }, { 120, 90 } })
        {
            float a = p.first, b = p.second;
            ShellEngine::turnPoint (a, b, (float) d);
            circle = circle && std::abs (std::hypot (a - half, b - half) - std::hypot (p.first - half, p.second - half)) < 0.05f && a > POINT_MIN - 0.1f && b < POINT_MAX + 0.1f;
            ShellEngine::turnPoint (a, b, (float) -d);
            back = back && std::abs (a - p.first) < 0.05f && std::abs (b - p.second) < 0.05f;
        }
    check (quarter && back && circle, "a point turned: on a circle round the middle, and it comes back");

    // it sounds as the points moved there by hand
    auto tone = [] (int i) { return 0.3f * (float) std::sin (i * 0.031) * (float) std::sin (i * 0.0004); };
    auto play = [&] (float degrees, bool byHand)
    {
        Rig r;
        r.shape (0, 0.5f, 0.5f, makeBuffer (r.frames (1.5), SR, tone));
        float q[4] = { 60, 30, 150, 140 };
        if (byHand) for (int k = 0; k < 2; ++k) { ShellEngine::turnPoint (q[2 * k], q[2 * k + 1], degrees); ShellEngine::keepInside (q[2 * k], q[2 * k + 1]); q[2 * k] = ShellEngine::snapAcross (q[2 * k], 3.0); }   // what is turned goes on the quarters of a beat
        else r.e->shapes.rotation[0] = degrees;
        setPoints (r, 0, q, 2);
        r.run (r.frames (3.0));
        return r.L;
    };
    const auto turned = play (130, false), hand = play (130, true), still = play (0, false);
    float same = 0, other = 0;
    for (size_t i = 0; i < turned.size(); ++i) { same = std::max (same, std::abs (turned[i] - hand[i])); other = std::max (other, std::abs (turned[i] - still[i])); }
    check (same < 1e-6f && other > 0.005f, "the rotation: as the points moved by hand, and another sound (" + std::to_string (same) + ", " + std::to_string (other) + ")");
}

void testCopies()
{
    Params p;
    p.pitchMin = -12; p.pitchMax = 12;
    auto snap = [] (double part, double beats) { return ShellEngine::snapAcross ((float) part * EDIT_SIZE, beats) / EDIT_SIZE * beats; };
    check (ShellEngine::copyShift (0) == 0 && ShellEngine::copyShift (EDIT_SIZE) == 1.0 && near (snap (0.26, 2), 0.5, 1e-5) && near (snap (0.51, 4), 2, 1e-5) && near (snap (0.5, 3.5), 1.75, 1e-5)
               && near (snap (0.99, 3.4), 3.4, 1e-5) && near (snap (0.95, 3.4), 3.25, 1e-5) && near (snap (0.3, 0.5), 0.125, 1e-5), "copies: across, a part of the sound, on the quarters of its beats or at its end");
    check (ShellEngine::copyInterval (0, 0, p) == 12.0 && ShellEngine::copyInterval (EDIT_SIZE, 0, p) == -12.0 && ShellEngine::copyInterval (EDIT_SIZE * 0.5f, 3.3, p) == 0.0, "copies: up and down, an octave each way");
    p.pitchGrid = PitchGrid::Scale;
    bool notes = true;
    for (float y = 0; y <= EDIT_SIZE; y += 7.0f)
        for (double st : { -12.0, 0.0, 12.0 })
        {
            const double to = st + ShellEngine::copyInterval (y, st, p);
            notes = notes && near (quantisePitch (p.pitchGrid, p.scale, to, -40, 40), to, 1e-6);
        }
    check (notes, "copies: with a scale, always one of its notes");

    // a click at the start of a loop of a beat and a half; vertex 1 to (x, y) in the area
    const int beat = (int) std::lround (0.5 * SR), len = 3 * beat / 2;
    auto run = [&] (float x, float y, bool reverse, double seconds, std::function<float (int)> sound, const std::function<void (Rig&)>& set = {})
    {
        auto r = std::make_unique<Rig>();
        r->p.smoothLoops = false;
        r->shape (0, 0.5f, 1.0f, makeBuffer (len, SR, std::move (sound)));
        r->e->shapes.reverse[0] = reverse ? 1 : 0;
        r->e->shapes.quad[0][0] = x;
        r->e->shapes.quad[0][1] = y;
        r->e->shapes.pointVolume[0][0] = x > 0 || y > 0 ? 1.0f : 0.0f;
        if (set) set (*r);
        r->run (r->frames (seconds));
        return r;
    };
    const int w = (int) (0.004 * SR), in = (int) (0.02 * SR);
    auto blip = [&] (int i) { return i >= in && i < in + w ? 0.5f : 0.0f; };
    const float mid = EDIT_SIZE * 0.5f;
    {
        // in the first pass it is heard only when its time comes; then it keeps its place in the loop
        const auto r = run (EDIT_SIZE * 2.0f / 3.0f, mid, false, 6.0, blip);
        auto at = [&] (int pass, int offset) { const size_t f = (size_t) (pass * len + offset + in); return r->peak (f, f + (size_t) w); };
        bool place = true, only = true;
        for (int k = 1; k < 7; ++k)
        {
            place = place && at (k, beat) > 0.02f && at (k, 0) > 0.05f;
            const size_t a = (size_t) (k * len + in + 2 * w), b = (size_t) (k * len + beat + in - w);
            only = only && r->peak (a, b) < 1e-4f;
        }
        check (place && only && at (0, beat) > 0.005f, "copies: a beat later, in every pass, and nothing in between");
    }
    {
        // in the middle: half the sound, at any pitch and tempo; and at the end, with the next pass
        for (const float y : { 0.5f, 0.75f, 0.3f })
            for (const float bpm : { 120.0f, 77.0f })
            {
                const auto r = run (EDIT_SIZE * 0.5f, mid, false, 6.0, blip, [&] (Rig& g) { g.p.bpm = bpm; g.e->shapes.y[0] = y; });
                const double speed = std::exp2 (ShellEngine::pitchFor (y, r->p) / 12.0), pass = len / speed, at = 4.5 * pass + in / speed + r->e->latency();
                check (r->peak ((size_t) at, (size_t) (at + w / speed)) > 0.02f && r->peak ((size_t) (at + 2 * w / speed), (size_t) (at + 4 * w / speed)) < 1e-3f, "copies: in the middle, half the sound later (at " + std::to_string (y) + ", " + std::to_string (bpm) + " bpm)");
            }
        const auto r = run (EDIT_SIZE, mid, false, 6.0, blip), dry = run (0, 0, false, 6.0, blip);
        const size_t f = (size_t) (4 * len + in + r->e->latency());
        check (r->peak (f, f + (size_t) w) > 0.1f && r->peak (f + (size_t) (3 * w), f + (size_t) (len - 2 * w)) < 1e-3f, "copies: at the end of the sound, with the loop");
    }
    // its pitch: a tone of 300 Hz, and the copy a fifth over it, also reversed
    auto power = [] (const std::vector<float>& x, size_t from, size_t n, double hz)
    {
        double re = 0, im = 0;
        for (size_t i = 0; i < n; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (2 * 3.14159265358979 * (double) i / (double) n), a = 2 * 3.14159265358979 * hz * (double) i / SR;
            re += win * x[from + i] * std::cos (a);
            im += win * x[from + i] * std::sin (a);
        }
        return std::hypot (re, im) * 4.0 / (double) n;
    };
    auto tone = [] (int i) { return 0.5f * (float) std::sin (2 * 3.14159265358979 * 300.0 * i / SR); };
    const float fifth = EDIT_SIZE * (float) (0.5 - 7.0 / 24.0);
    for (bool reverse : { false, true })
    {
        const auto r = run (0.6f * EDIT_SIZE, fifth, reverse, 4.0, tone);
        const size_t from = (size_t) r->frames (2.0), n = (size_t) r->frames (1.5);
        const double main = power (r->L, from, n, 300.0), high = power (r->L, from, n, 300.0 * std::exp2 (7.0 / 12.0)), other = power (r->L, from, n, 360.0);
        check (main > 0.1 && high > 0.05 && other < 0.01, std::string ("copies: a fifth over the loop") + (reverse ? ", reversed (" : " (") + std::to_string (main) + ", " + std::to_string (high) + ", " + std::to_string (other) + ")");
    }
    {
        // an octave over a loop that is 24 st up, so 8 times faster: a tone that fits in neither, against one that does
        auto level = [&] (double hz)
        {
            const auto r = run (0.6f * EDIT_SIZE, 0.0f, false, 1.5, [hz] (int i) { return 0.5f * (float) std::sin (2 * 3.14159265358979 * hz * i / SR); },
                                [] (Rig& g) { g.p.pitchMin = -36; g.p.pitchMax = 36; g.e->shapes.y[0] = 60.0f / 72.0f; });
            double sum = 0;
            const size_t from = (size_t) r->frames (0.4);
            for (size_t i = from; i < r->L.size(); ++i) sum += (double) r->L[i] * r->L[i];
            return std::sqrt (sum / (double) (r->L.size() - from));
        };
        const double fits = level (300.0);
        const double none = level (SR * 0.16);
        check (none < fits * 0.01, "copies: hardly any aliasing (" + std::to_string (20.0 * std::log10 (none / fits)) + " dB)");
    }
    for (bool reverse : { false, true })
    {
        // the region: 300 Hz inside, 1000 Hz before and after it. The copies, an octave over and an octave under, stay in it too
        auto two = [&] (int i) { return 0.5f * (float) std::sin (2 * 3.14159265358979 * (i > len / 4 && i < 3 * len / 4 ? 300.0 : 1000.0) * i / SR); };
        const auto r = run (0.6f * EDIT_SIZE, 0.0f, reverse, 4.0, two, [] (Rig& g)
        {
            g.e->shapes.regionStart[0] = 0.3f;
            g.e->shapes.regionEnd[0] = 0.7f;
            g.e->shapes.quad[0][4] = 0.3f * EDIT_SIZE;   // point 3, at the bottom
            g.e->shapes.quad[0][5] = EDIT_SIZE;
            g.e->shapes.pointVolume[0][2] = 1.0f;
        });
        const size_t from = (size_t) r->frames (2.0), n = (size_t) r->frames (1.5);
        const double in1 = power (r->L, from, n, 300.0), up = power (r->L, from, n, 600.0), down = power (r->L, from, n, 150.0);
        const double out = std::max ({ power (r->L, from, n, 1000.0), power (r->L, from, n, 2000.0), power (r->L, from, n, 500.0) });
        check (in1 > 0.05 && up > 0.02 && down > 0.02 && out < 0.002, std::string ("copies: only the region is read") + (reverse ? ", reversed (" : " (")
                   + std::to_string (in1) + ", " + std::to_string (up) + ", " + std::to_string (down) + "; outside " + std::to_string (out) + ")");
    }
    for (bool copy : { true, false })
    {
        // and the region moved while it plays: no click, with copies and with the loop alone
        auto r = run (copy ? 0.7f * EDIT_SIZE : 0.0f, copy ? 0.2f * EDIT_SIZE : 0.0f, false, 1.0, [] (int) { return 0.4f; });
        r->run (r->frames (3.0), 256, [&] (long f)
        {
            r->e->shapes.regionStart[0] = 0.25f + 0.2f * (float) std::sin ((double) f / SR * 4.0);
            r->e->shapes.regionEnd[0] = 0.75f + 0.2f * (float) std::sin ((double) f / SR * 7.0);
        });
        float step = 0;
        for (size_t i = (size_t) r->frames (0.2); i < r->L.size(); ++i) step = std::max (step, std::abs (r->L[i] - r->L[i - 1]));
        check (step < 0.004f, std::string (copy ? "copies" : "the loop alone") + ": no click while the region is dragged (" + std::to_string (step) + ")");
    }
    {
        // no click: a steady level through the passes, however the copy is cut, moved or the shape's pitch glides
        auto r = run (0.7f * EDIT_SIZE, 0.2f * EDIT_SIZE, false, 1.0, [] (int) { return 0.4f; });
        r->run (r->frames (4.0), 256, [&] (long f)
        {
            r->e->shapes.y[0] = 0.5f + 0.4f * (float) std::sin ((double) f / SR * 3.0);
            r->e->shapes.pointVolume[0][1] = 1.0f;
            r->e->shapes.quad[0][2] = EDIT_SIZE * (0.5f + 0.5f * (float) std::sin ((double) f / SR * 2.0));
            r->e->shapes.quad[0][3] = EDIT_SIZE * (0.5f + 0.5f * (float) std::cos ((double) f / SR * 5.0));
        });
        float step = 0;
        for (size_t i = (size_t) r->frames (0.2); i < r->L.size(); ++i) step = std::max (step, std::abs (r->L[i] - r->L[i - 1]));
        check (step < 0.004f && r->peak ((size_t) r->frames (1.0), r->L.size()) < 0.5f, "copies: no click while everything moves (" + std::to_string (step) + ")");
    }
    {
        // the sound replaced by a recording: the copies fade out with it
        auto r = run (0.7f * EDIT_SIZE, mid, false, 0.0, [] (int) { return 0.4f; });
        r->p.sampling = true;
        r->p.source = RecSource::Input12;
        r->input = [] (long) { return 0.0f; };
        r->pool.ensureBlanks (r->frames (3.0), SR);
        for (int n = 1; n < NUM_SHAPES; ++n) r->e->shapes.locked[(size_t) n] = 1;
        r->run (r->frames (5.0));
        float step = 0;
        for (size_t i = (size_t) r->frames (0.2); i < r->L.size(); ++i) step = std::max (step, std::abs (r->L[i] - r->L[i - 1]));
        check (step < 0.004f && r->peak ((size_t) r->frames (0.9), (size_t) r->frames (1.0)) > 0.05f && r->peak (r->L.size() - 1000, r->L.size()) < 1e-4f, "copies: no click when a recording takes the shape (" + std::to_string (step) + ")");
    }
    {
        // the cost at the worst: eight shapes at the top with four copies an octave over
        Rig r;
        r.p.pitchMin = -36; r.p.pitchMax = 36;
        for (int n = 0; n < NUM_SHAPES; ++n)
        {
            r.shape (n, 1.0f, 0.5f, makeBuffer (r.frames (2.0), SR, tone));
            const float q[8] = { 60, 0, 120, 0, 30, 0, 90, 0 };
            setPoints (r, n, q);
        }
        r.run (r.frames (0.3));
        auto load = [&r] { const auto a = std::chrono::steady_clock::now(); r.run (r.frames (1.0), 64); return 100.0 * std::chrono::duration<double> (std::chrono::steady_clock::now() - a).count(); };
        const double worst = load();
        for (int n = 0; n < NUM_SHAPES; ++n) r.e->shapes.y[(size_t) n] = 0.5f;
        r.run (r.frames (0.3));
        std::printf ("  copies, eight shapes with four each: %.0f %% of a core at +36 st and an octave over, %.0f %% at 0 st\n", worst, load());
    }
}

void testFill()
{
    // a shape without points is the dry sound at unity, also with a spread
    {
        Rig r;
        r.shape (0, 0.5f, 1.0f, makeBuffer (r.frames (0.5), SR, [] (int) { return 0.5f; }));
        r.e->shapes.stereo[0] = 1.0f;
        r.run (r.frames (0.4));
        const size_t from = (size_t) r.frames (0.2);
        check (near (r.peak (from, r.L.size()), 0.25, 1e-3) && near (r.minAbs (from, r.L.size()), 0.25, 1e-3) && near (rmsOf (r.R, from, r.R.size()), 0.25, 1e-3), "no points: dry at unity");
    }
    // the fill: none or mid grey = nothing, dark = low-pass, light = high-pass, saturated = drive
    {
        float t, d;
        ShellEngine::fillSound (0.2f, 0.7f, 0.0f, t, d);
        const bool none = t == 0 && d == 0;
        ShellEngine::fillSound (0.5f, 0.0f, 1.0f, t, d);
        const bool grey = t == 0 && d == 0;
        ShellEngine::fillSound (0.0f, 1.0f, 0.5f, t, d);
        check (none && grey && near (t, -0.5, 1e-6) && near (d, 0.5, 1e-6), "fill: lightness -> tone, saturation -> drive, scaled by the opacity");
    }
    auto sineRms = [] (double hz, float tone, float drive, float amp)
    {
        Rig r;
        const double w = 2 * 3.141592653589793 * hz / SR;
        const int len = (int) std::lround (std::round (0.5 * hz) / hz * SR);   // whole cycles: a seamless loop
        r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [w, amp] (int i) { return amp * (float) std::sin (w * i); }));
        r.e->shapes.tone[0] = tone;
        r.e->shapes.drive[0] = drive;
        r.run (r.frames (0.6));
        return rmsOf (r.L, (size_t) r.frames (0.3), r.L.size());
    };
    const float hiDry = sineRms (8000, 0, 0, 0.5f), hiDark = sineRms (8000, -1, 0, 0.5f);
    const float loDry = sineRms (100, 0, 0, 0.5f), loLight = sineRms (100, 1, 0, 0.5f);
    check (hiDark < hiDry * 0.05f && loLight < loDry * 0.1f, "dark fill cuts the highs, light fill the lows");
    const float quiet = sineRms (200, 0, 0, 0.1f), driven = sineRms (200, 0, 1, 0.1f), loud = sineRms (200, 0, 1, 1.0f);
    check (driven > quiet * 2 && loud < 0.5f, "drive: louder when quiet, never above full scale when loud (" + std::to_string (quiet) + " -> "
                                                   + std::to_string (driven) + ", " + std::to_string (loud) + ")");
}

/** The fill's hue: a resonance, low at red and high at violet. */
void testHue()
{
    auto of = [] (float hue, float s, float a) { float amount = 0, at = 0; ShellEngine::fillPeak (hue, s, a, amount, at); return std::pair<float, float> { amount, at }; };
    check (near (of (0, 1, 1).second, 0, 1e-6) && near (of (0.75f, 1, 1).second, 1, 1e-6) && of (1 / 3.0f, 1, 1).second > 0.4f && of (0.999f, 1, 1).second < 0.01f
               && near (of (0.3f, 0, 1).first, 0, 1e-6) && near (of (0.3f, 0.5f, 0.5f).first, 0.25, 1e-6),
           "hue: red low, violet high, no jump round the circle; saturation x opacity scale it");
    auto level = [] (double hz, float amount, float at)
    {
        Rig r;
        const double w = 2 * 3.141592653589793 * hz / SR;
        const int len = (int) std::lround (std::round (0.5 * hz) / hz * SR);
        r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [w] (int i) { return 0.2f * (float) std::sin (w * i); }));
        r.e->shapes.peak[0] = amount;
        r.e->shapes.peakAt[0] = at;
        r.run (r.frames (0.6));
        return rmsOf (r.L, (size_t) r.frames (0.3), r.L.size());
    };
    const float at = of (1 / 3.0f, 1, 1).second;   // green
    const float mid = ShellEngine::peakHz (at), low = 180, dryLow = level (low, 0, 0), dryMid = level (mid, 0, 0);
    const float redLow = level (low, 1, 0) / dryLow, redMid = level (mid, 1, 0) / dryMid, greenLow = level (low, 1, at) / dryLow, greenMid = level (mid, 1, at) / dryMid;
    check (redLow > 1.6f && redMid < 0.5f && greenMid > 1.6f && greenLow < 0.5f,
           "hue: red brings the lows forward, green the middle (red " + std::to_string (redLow) + ", " + std::to_string (redMid) + "; green " + std::to_string (greenLow) + ", " + std::to_string (greenMid) + ")");
}

/** The numbered pitch references: at least three in view in any range (guide §3, 2026-12-22). */
void testPitchLabels()
{
    const double h = 900.0;
    auto step = [h] (double lo, double hi) { return pitchLabelStepCents (lo, hi, 16.0 / (h / (hi - lo))); };
    check (step (-12, 12) == 600 && step (-24, 24) == 1200 && step (1, 8) == 100 && step (0, 2) == 50 && step (4, 5) == 10
               && step (-36, 36) == 1200 && pitchLabelStepCents (4.0, 4.05, 0.0) == 10,
           "pitch labels: +-12 every 6 st, +-24 every 12, +1..+8 every semitone, 0..2 every half, +4..+5 every 10 cents");
    // whatever the range, at least three labels fit (down to the 1-semitone minimum)
    bool three = true;
    for (double lo = -36; lo < 36; lo += 0.7)
        for (double span = 1; lo + span <= 36; span += 1.3)
        {
            const double hi = lo + span, m = 16.0 / (h / span);
            const int st = pitchLabelStepCents (lo, hi, m);
            const double n = std::floor ((hi - m) * 100.0 / st) - std::ceil ((lo + m) * 100.0 / st) + 1;
            three = three && n >= 3;
        }
    check (three, "pitch labels: at least three in view in every range");
}

/** The fill's hue: how far apart the copies are, left and right. */
void testSpread()
{
    check (near (ShellEngine::stereoFor (0.0f, 1.0f, 1.0f), 0, 1e-6) && near (ShellEngine::stereoFor (1.0f, 1.0f, 1.0f), 0, 1e-6)
               && near (std::abs (ShellEngine::stereoFor (0.5f, 1.0f, 1.0f)), 1, 1e-6) && near (ShellEngine::stereoFor (0.25f, 1.0f, 1.0f), 0.5, 1e-6)
               && near (ShellEngine::stereoFor (0.75f, 1.0f, 1.0f), -0.5, 1e-6) && near (ShellEngine::stereoFor (0.3f, 0.0f, 1.0f), 0, 1e-6)
               && near (ShellEngine::stereoFor (0.3f, 1.0f, 0.0f), 0, 1e-6) && near (ShellEngine::stereoFor (0.25f, 0.5f, 0.5f), 0.125, 1e-6),
           "stereoFor: red 0, cyan +-1, yellow-green +0.5, blue-violet -0.5; saturation x opacity scale it; grey / transparent 0");

    auto run = [] (float stereo)
    {
        auto r = std::make_unique<Rig>();
        r->shape (0, 0.5f, 1.0f, makeBuffer (r->frames (1.0), SR, [] (int i) { return 0.4f * (float) std::sin (i * 0.02); }));
        const float q[4] = { 60, 40, 130, 170 };
        setPoints (*r, 0, q, 2);
        r->e->shapes.stereo[0] = stereo;
        r->run (r->frames (1.5));
        float d = 0;
        for (size_t i = (size_t) r->frames (0.5); i < r->L.size(); ++i) d = std::max (d, std::abs (r->L[i] - r->R[i]));
        return d;
    };
    check (run (0.0f) <= 0.0f && run (1.0f) > 0.05f, "the hue spreads the copies: none = left and right the same, cyan = apart");
}

void testBlockSizeIndependence()
{
    std::vector<std::vector<float>> outs;
    for (int block : { 1, 64, 333, 1024 })
    {
        Rig r;
        r.shape (0, 0.3f, 0.8f, makeBuffer (r.frames (0.3), SR, [] (int i) { return 0.4f * (float) std::sin (i * 0.01); }));
        r.shape (1, 0.8f, 0.6f, makeBuffer (r.frames (0.2), SR, [] (int i) { return (float) (i % 100) / 200.0f; }));
        const float q[8] = { 30, 60, EDIT_SIZE - 20, 40, EDIT_SIZE - 30, EDIT_SIZE - 50, 60, EDIT_SIZE };
        setPoints (r, 1, q);
        r.e->shapes.reverse[0] = 1;
        // more copies and a fill
        r.shape (2, 0.5f, 0.8f, makeBuffer (r.frames (0.4), SR, [] (int i) { return 0.3f * (float) std::sin (i * 0.003); }));
        const float qg[8] = { 120, 199, 100, 199, 100, 100, 199, 120 };
        setPoints (r, 2, qg);
        r.shape (3, 0.4f, 0.8f, makeBuffer (r.frames (0.25), SR, [] (int i) { return 0.3f * (float) std::sin (i * 0.05); }));
        const float qf[8] = { 90, 60, 150, 80, 100, 120, 199, 50 };
        setPoints (r, 3, qf);
        r.e->shapes.tone[3] = -0.4f;
        r.e->shapes.drive[3] = 0.5f;
        r.e->shapes.peak[3] = 0.5f;
        r.e->shapes.peakAt[3] = 0.6f;
        r.p.sampling = true;
        r.input = [] (long f) { return 0.3f * (float) std::sin ((double) f * 0.02); };
        r.pool.ensureBlanks (ShellEngine::slotSamples (DEFAULT_BEATS, 120, SR), SR);
        r.run (r.frames (2.5), block);
        outs.push_back (r.L);
    }
    bool same = true;
    for (size_t k = 1; k < outs.size(); ++k)
        for (size_t i = 0; i < outs[0].size() && same; ++i)
            if (std::abs (outs[k][i] - outs[0][i]) > 1e-6f) same = false;
    check (same, "output independent of the block size");
}

/** SAMPLING's Gain (owner, 2026-12-24): sampling Shell's output again and again keeps the level. Round k: shape k
    (default volume, centred, untouched square, no fill) plays buffer k, slot k + 1 records the output into buffer k + 1. */
float roundTripDb (float gainDb, int rounds)
{
    Rig r;
    r.p.bpm = 120;
    r.p.source = RecSource::Output;
    r.p.recGainDb = gainDb;
    const double w = 2 * 3.141592653589793 * 220.0 / SR;
    const int len = (int) std::lround (110.0 / 220.0 * SR);   // one beat, whole cycles
    r.shape (0, 0.5f, DEFAULT_VOLUME, makeBuffer (len, SR, [w] (int i) { return 0.5f * (float) std::sin (w * i); }));
    for (int n = 0; n < NUM_SHAPES; ++n) { r.e->shapes.beats[(size_t) n] = 1; r.e->shapes.slotOn[(size_t) n] = 0; }
    auto rms = [] (const BufferData* b)
    {
        double s = 0;
        const int n = b != nullptr ? b->len.load() : 0;
        for (int i = n / 5; i < n * 4 / 5; ++i) s += (double) b->L[(size_t) i] * b->L[(size_t) i];
        return std::sqrt (s / std::max (1, n * 3 / 5));
    };
    const double first = rms (r.pool.bufferOf (0));
    for (int k = 0; k < rounds; ++k)
    {
        for (int n = 0; n < NUM_SHAPES; ++n) { r.e->shapes.mute[(size_t) n] = n == k ? 0 : 1; r.e->shapes.slotOn[(size_t) n] = r.e->shapes.locked[(size_t) n] = 0; if (n == k + 1) r.e->shapes.slotOn[(size_t) n] = 1; else r.e->shapes.locked[(size_t) n] = 1; }
        r.e->shapes.x[(size_t) k] = 0.5f;
        r.e->shapes.y[(size_t) k] = 0.5f;
        r.e->shapes.volume[(size_t) k] = DEFAULT_VOLUME;
        r.pool.ensureBlanks (ShellEngine::slotSamples (1, 120, SR), SR);
        r.p.sampling = true;
        r.run (r.frames (1.6), 256, [&] (long) { r.pool.collect(); });
        r.p.sampling = false;
        r.run (r.frames (0.6));
    }
    const double last = rms (r.pool.bufferOf (rounds));
    return (float) (20.0 * std::log10 (std::max (1e-12, last) / first));
}

void testSamplingGain()
{
    const float plain = roundTripDb (0.0f, 1), kept = roundTripDb (kRecGainOutputDb, 4);
    std::printf ("  sampling the output: %.2f dB per round without Gain, %.2f dB after four rounds with %.1f dB\n", plain, kept, kRecGainOutputDb);
    check (near (plain, -kRecGainOutputDb, 0.3), "sampling the output: a round trip loses " + std::to_string (plain) + " dB without Gain");
    check (std::abs (kept) <= 1.0f, "sampling the output four times with the default Gain: " + std::to_string (kept) + " dB (within 1 dB)");
    check (near (kRecGainDefaultDb[(int) RecSource::Input12], 0, 1e-9) && near (kRecGainDefaultDb[(int) RecSource::InputPlusOutput], kRecGainOutputDb, 1e-9),
           "Gain defaults: 0 dB on the inputs, the output's loss where the output is sampled");
    // before the meter: +6 dB on an input at 0.25 = a peak of 0.5
    {
        SamplerRig r;
        r.p.source = RecSource::Input12;
        r.p.recGainDb = 6.0206f;
        r.input = [] (long) { return 0.25f; };
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (r.frames (0.05));
        check (near (r.e->status.inPeakL.load(), 0.5, 1e-3),
               "Gain comes before the meter (peak " + std::to_string (r.e->status.inPeakL.load()) + ")");
    }
}

/** Overdub: shape 0 alone gets every recording. */
void testOverdub()
{
    const int beat = (int) std::lround (SR * 0.5);
    struct Case { const char* name; int beats; double oldBeats; double oldSr; };
    for (const auto& c : { Case { "the same length", 2, 2, SR }, Case { "a longer sound", 1, 2.5, SR }, Case { "a shorter sound", 4, 1.5, SR }, Case { "a file at another rate", 2, 3, SR * 0.5 } })
    {
        SamplerRig r;
        for (int n = 0; n < 8; ++n) { r.e->shapes.beats[(size_t) n] = c.beats; r.e->shapes.locked[(size_t) n] = n == 0 ? 0 : 1; }
        const int oldLen = (int) (c.oldBeats * 0.5 * c.oldSr);
        r.shape (0, 0.5f, 0.0f, makeBuffer (oldLen, c.oldSr, [] (int) { return 0.4f; }));
        r.pool.ensureBlanks (beat * 6, SR);
        r.input = [] (long) { return 0.1f; };
        r.p.overdub = true;
        r.p.sampling = true;
        r.run (r.e->latency() + 10 + beat * c.beats, 256, [&] (long) { r.pool.collect(); });
        const auto* b = r.pool.bufferOf (0);
        const int slot = beat * c.beats, was = (int) (c.oldBeats * beat), want = slot, len = b->len.load(), edge = (int) (0.0032 * SR);
        bool sums = len == want;
        float step = 0;
        for (int i = 0; i < len; ++i)
        {
            const bool seam = was < slot && (i % was < edge || i % was > was - edge);
            const float expect = OVERDUB_KEEP * 0.4f + 0.1f;
            if (! seam && std::abs (b->L[(size_t) i] - expect) > 1e-4f) sums = false;
            if (i > 0) step = std::max (step, std::abs (b->L[(size_t) i] - b->L[(size_t) i - 1]));
        }
        check (sums && step < 0.02f && r.e->status.placed[0].load() == 1, std::string ("overdub, ") + c.name + ": the new one on top of the old one, as long as the slot (" + std::to_string (len) + ", wanted " + std::to_string (want) + "; step " + std::to_string (step) + ")");
    }
    {   // round after round it builds up, and stays bounded; off, it replaces; an empty shape is a plain recording
        SamplerRig r;
        for (int n = 0; n < 8; ++n) { r.e->shapes.beats[(size_t) n] = 1; r.e->shapes.locked[(size_t) n] = n == 0 ? 0 : 1; }
        r.pool.ensureBlanks (beat * 2, SR);
        r.input = [] (long) { return 0.1f; };
        r.p.overdub = true;
        r.p.sampling = true;
        auto at = [&] { return r.pool.bufferOf (0)->L[(size_t) (beat / 2)]; };
        r.run (r.e->latency() + 10 + beat, 256, [&] (long) { r.pool.collect(); });
        const float one = at();
        r.run (beat, 256, [&] (long) { r.pool.collect(); });
        const float two = at();
        r.run (beat * 40, 256, [&] (long) { r.pool.collect(); });
        const float many = at();
        check (near (one, 0.1, 1e-5) && near (two, 0.185, 1e-5) && near (many, 0.1 / (1.0 - OVERDUB_KEEP), 0.002), "overdub: it builds up and stays bounded (" + std::to_string (one) + ", " + std::to_string (two) + ", " + std::to_string (many) + ")");
        r.p.overdub = false;
        r.run (beat * 2, 256, [&] (long) { r.pool.collect(); });
        check (near (at(), 0.1, 1e-5), "overdub off: a recording replaces the sound");
    }
    {   // the sound changed in the middle (an import, emptied, undone): the slot begins again at the next beat, on top of the new one; nothing freed is read
        SamplerRig r;
        for (int n = 0; n < 8; ++n) { r.e->shapes.beats[(size_t) n] = 2; r.e->shapes.locked[(size_t) n] = n == 0 ? 0 : 1; }
        r.shape (0, 0.5f, 0.0f, makeBuffer (beat * 3, SR, [] (int) { return 0.4f; }));
        r.pool.ensureBlanks (beat * 4, SR);
        r.input = [] (long) { return 0.1f; };
        r.p.overdub = true;
        r.p.sampling = true;
        auto collect = [&] (long) { r.pool.collect(); };
        r.run (beat / 2, 256, collect);
        r.shape (0, 0.5f, 0.0f, makeBuffer (beat, SR, [] (int) { return 0.2f; }));
        r.run (beat * 2, 256, collect);   // without the change it would have ended
        const bool not_yet = r.e->status.placed[0].load() == 0;
        r.run (beat / 2 + r.e->latency() + 10, 256, collect);
        const auto* b = r.pool.bufferOf (0);
        check (not_yet && r.e->status.placed[0].load() == 1 && b->len.load() == beat * 2 && near (b->L[(size_t) (beat / 2)], 0.1 + 0.2 * OVERDUB_KEEP, 1e-5) && near (b->L[10], 0.1 + 0.2 * OVERDUB_KEEP, 1e-5),
               "overdub: the sound changed meanwhile, the slot begins again on top of the new one");
    }
}

/** Undo: the sound that the last recording took the place of comes back, without a click. */
void testUndo()
{
    const int beat = (int) std::lround (SR * 0.5);
    for (bool overdub : { false, true })
    {
        SamplerRig r;
        for (int n = 0; n < 8; ++n) { r.e->shapes.beats[(size_t) n] = 1; r.e->shapes.locked[(size_t) n] = n == 0 ? 0 : 1; }
        auto first = makeBuffer (beat, SR, [] (int i) { return 0.3f * (float) std::sin (2.0 * 3.14159265358979 * 40.0 * i / SR); });
        const auto id = first->id;
        r.shape (0, 0.5f, 1.0f, std::move (first));
        r.pool.ensureBlanks (beat, SR);
        r.input = [] (long f) { return 0.3f * (float) std::sin (2.0 * 3.14159265358979 * 120.0 * (double) f / SR); };
        r.p.overdub = overdub;
        auto keep = [&] (long) { r.pool.collect(); r.pool.ensureBlanks (beat, SR); };
        r.run (beat / 2, 64, keep);
        check (r.pool.undo (0) == nullptr, "undo: nothing recorded, nothing to undo");
        r.p.sampling = true;
        r.run (beat + beat / 2 + r.e->latency() + r.frames (0.02), 64, keep);
        const auto recorded = r.pool.bufferOf (0)->id;
        r.p.sampling = false;
        const auto* back = r.pool.undo (0);
        const bool same = back != nullptr && back->id == id;
        r.run (beat * 3, 64, keep);
        check (r.e->status.placed[0].load() >= 1 && recorded != id && same && (overdub || r.e->status.placed[0].load() == 2 || r.pool.bufferOf (0)->id == id), std::string ("undo: the sound of before comes back") + (overdub ? ", overdub" : ""));
        check (r.pool.undo (0) == nullptr || r.e->status.placed[0].load() == 2, "undo: once for each recording");
        const float step = maxStep (r, 0.1);
        check (step < 0.05f, "undo: no click (" + std::to_string (step) + ")");
        check (r.pool.ownedBuffers() <= 13, "undo: the sounds kept do not pile up (" + std::to_string (r.pool.ownedBuffers()) + ")");
    }
}

/** Loops in time: each pass begins on a beat or a bar, once, and there is silence until the next. */
void testLoopsInTime()
{
    const int beat = (int) std::lround (SR * 0.5);   // 120
    auto level = [] (const Rig& r, double at) { return r.peak ((size_t) (at - SR * 0.004), (size_t) (at + SR * 0.004)); };
    auto lat = [] (const Rig& r) { return (double) r.e->latency(); };
    for (const int grid : { 1, 4 })
        for (const double length : { 0.5, 1.0, 1.05, 1.5 })   // in beats
        {
            Rig r;
            r.p.bpm = 120;
            r.e->shapes.loopStart[0] = (uint8_t) grid;
            r.shape (0, 0.5f, 1.0f, makeBuffer ((int) (beat * length), SR, [] (int) { return 0.4f; }));
            r.run (beat * 12);
            const int every = grid == 4 ? 4 : length > 1.1 ? 2 : 1;
            bool right = true;
            for (int q = 1; q < 48; ++q)   // in the middle of each quarter of a beat
            {
                const double at = (q + 0.5) * 0.25, in = std::fmod (at, (double) every);
                right = right && (level (r, at * beat + lat (r)) > 0.1f) == (in < length);
            }
            check (right, "in time: " + std::to_string (length) + " beats every " + std::to_string (every));
            if (length < 1.0) check (r.peak ((size_t) (every * beat + lat (r) - SR * 0.01), (size_t) (every * beat + lat (r) - 2)) < 1e-4f && level (r, every * beat + lat (r) + SR * 0.005) > 0.1f, "in time: it begins on the beat");
        }
    {
        // clicks: reverse, mirror, a copy late and higher, chance and the switches while it plays
        Rig r;
        r.p.bpm = 120;
        r.e->shapes.loopStart[0] = 1;
        r.shape (0, 0.5f, 1.0f, makeBuffer ((int) (beat * 0.7), SR, [] (int i) { return 0.3f * (float) std::cos (2.0 * 3.14159265358979 * 50.0 * i / SR); }));
        r.e->shapes.quad[0][0] = 150.0f;
        r.e->shapes.quad[0][1] = 60.0f;
        r.e->shapes.pointVolume[0][0] = 1.0f;
        const int part = beat * 3 + 1234;
        for (int k = 0; k < 9; ++k)
        {
            r.e->shapes.reverse[0] = k % 3 == 1;
            r.e->shapes.mirror[0] = k % 3 == 2;
            r.e->shapes.loopStart[0] = (uint8_t) (k == 4 ? 0 : k == 6 ? 4 : 1);
            r.e->shapes.chance[0] = k == 7 ? 0.5f : 1.0f;
            r.run (part);
        }
        const float step = maxStep (r, 0.05);
        check (step < 0.02f, "in time: no clicks (" + std::to_string (step) + ")");
    }
    {
        // a point in the silence: the window is the repetition. Two beats and a half... into a bar, whatever the pitch of the shape
        for (const float y : { 0.5f, 0.8f })
        {
            Rig b;
            b.p.bpm = 120;
            b.e->shapes.loopStart[0] = 4;
            b.shape (0, y, 1.0f, makeBuffer ((int) (beat * 0.2), SR, [] (int) { return 0.4f; }));
            b.e->shapes.quad[0][0] = EDIT_SIZE * 2.5f / 4.0f;
            b.e->shapes.quad[0][1] = EDIT_SIZE * 0.5f;
            b.e->shapes.pointVolume[0][0] = 1.0f;
            b.run (beat * 12);
            bool right = true;
            for (int q = 1; q < 48; ++q)
            {
                const double at = q * 0.25 + 0.05, in = std::fmod (at, 4.0);
                right = right && (level (b, at * beat + lat (b)) > 0.05f) == (in < 0.1 || (in > 2.5 && in < 2.6));
            }
            check (right, "in time: a point in the silence of a bar, on its beat (" + std::to_string (y) + ")");
        }
        // a point a fifth of a beat late, at the end of a sound as long
        Rig r;
        r.p.bpm = 120;
        r.e->shapes.loopStart[0] = 1;
        r.shape (0, 0.5f, 1.0f, makeBuffer ((int) (beat * 0.2), SR, [] (int) { return 0.4f; }));
        r.e->shapes.quad[0][0] = EDIT_SIZE * 0.2f;
        r.e->shapes.quad[0][1] = EDIT_SIZE * 0.5f;
        r.e->shapes.pointVolume[0][0] = 1.0f;
        r.run (beat * 8);
        auto on = [&] (double at) { return level (r, at * beat + lat (r)) > 0.05f; };
        check (on (0.1) && on (0.3) && ! on (0.5) && on (1.1) && on (1.3) && ! on (1.7) && on (5.1) && on (5.3) && ! on (5.6), "in time: a point comes late, once in each pass");
    }
    {
        // chance: the loop on every beat; its point, as it ends, in some
        Rig r;
        r.p.bpm = 120;
        r.e->shapes.loopStart[0] = 1;
        r.e->shapes.chance[0] = 0.5f;
        r.shape (0, 0.5f, 1.0f, makeBuffer ((int) (beat * 0.3), SR, [] (int) { return 0.4f; }));
        r.e->shapes.quad[0][0] = EDIT_SIZE * 0.3f;
        r.e->shapes.quad[0][1] = EDIT_SIZE * 0.5f;
        r.e->shapes.pointVolume[0][0] = 1.0f;
        r.run (beat * 61);
        int loop = 0, point = 0;
        for (int k = 0; k < 60; ++k) { loop += level (r, (k + 0.15) * beat + lat (r)) > 0.1f; point += level (r, (k + 0.45) * beat + lat (r)) > 0.05f; }
        check ((int) r.e->status.pointStarts[0][0].load() == point || (int) r.e->status.pointStarts[0][0].load() == point + 1, "in time: a start is told for each time the point sounds");
        check (loop == 60 && point > 15 && point < 45, "in time: chance leaves out the point, never the loop (" + std::to_string (loop) + " and " + std::to_string (point) + " of 60)");
    }
    {
        // what is sampled goes on at once from its beat, without a hole
        SamplerRig r;
        for (int n = 0; n < 8; ++n) { r.e->shapes.beats[(size_t) n] = 1; r.e->shapes.locked[(size_t) n] = n == 0 ? 0 : 1; }
        r.e->shapes.loopStart[0] = 1;
        r.shape (0, 0.5f, 1.0f, nullptr);
        r.prepareBuffers();
        r.input = [] (long) { return 0.3f; };
        r.p.sampling = true;
        r.run (beat + r.e->latency() + r.frames (0.02));
        r.p.sampling = false;
        r.run (beat * 4);
        const size_t from = (size_t) (beat + 2 * r.e->latency() + r.frames (0.01));
        check (r.minAbs (from, from + (size_t) (beat * 3)) > 0.05f, "in time: a slot of one beat goes on without holes (" + std::to_string (r.minAbs (from, from + (size_t) (beat * 3))) + ")");
    }
}

/** As many sounds in each pass as points, and one more, the loop's (owner: more were heard); and a point that is dragged changes nothing of what sounds (owner: glitches). */
void testVoicesOnce()
{
    const int len = (int) (1.5 * SR), in = (int) (0.01 * SR), w = (int) (0.004 * SR);
    auto rig = [&] (std::function<float (int)> sound)
    {
        auto r = std::make_unique<Rig>();
        r->p.smoothLoops = false;
        r->shape (0, 0.5f, 1.0f, makeBuffer (len, SR, std::move (sound)));
        const float places[8] = { 0.2f, 0.0f, 0.35f, 0.5f - 7.0f / 24.0f, 0.5f, 0.5f, 0.65f, 1.0f };   // +12, +7, 0 and -12 st
        for (int k = 0; k < 8; ++k) r->e->shapes.quad[0][(size_t) k] = places[k] * EDIT_SIZE;
        for (auto& v : r->e->shapes.pointVolume[0]) v = 1.0f;
        return r;
    };
    const double ratio[5] = { 1, 2, std::exp2 (7.0 / 12.0), 1, 0.5 };
    /** What is heard in pass n: how many sounds there are, and whether they are where the points say. */
    auto heard = [&] (const Rig& r, int n, double moved, int& count)
    {
        const double at[5] = { 0, 0.2 + moved, 0.35 + moved, 0.5 + moved, 0.65 + moved };
        const size_t from = (size_t) (n * len + r.e->latency());
        bool all = true;
        for (int k = 0; k < 5; ++k) { const double t = (double) from + at[k] * len + in / ratio[k]; all = all && r.peak ((size_t) (t - 20), (size_t) (t + w / ratio[k] + 20)) > 0.02f; }
        count = 0;
        int quiet = 1000000;
        for (size_t i = from; i < from + (size_t) len && i < r.L.size(); ++i)
        {
            if (std::abs (r.L[i]) < 0.01f) { ++quiet; continue; }
            if (quiet > (int) (0.02 * SR)) ++count;
            quiet = 0;
        }
        return all;
    };
    auto blip = [&] (int i) { return i >= in && i < in + w ? 0.5f : 0.0f; };
    {
        const auto r = rig (blip);
        r->run (len * 8);
        int first = 0, later = 0;
        const bool a = heard (*r, 0, 0, first), b = heard (*r, 5, 0, later);
        check (a && b && first == 5 && later == 5, "voices: four points and the loop, five sounds in each pass, the first one too (" + std::to_string (first) + ", " + std::to_string (later) + ")");
        // all of them to the right, at once, while it plays; then back
        bool right = true;
        int most = 0, least = 99;
        for (const double to : { 0.3, 0.05 })
        {
            const double was = r->e->shapes.quad[0][0] / EDIT_SIZE - 0.2;
            const long start = r->frame;
            r->run (len * 3, 64, [&] (long f)
            {
                const double t = std::min (1.0, (double) (f - start) / (0.4 * SR)), x = was + (to - was) * std::round (t * 12) / 12;
                const double base[4] = { 0.2, 0.35, 0.5, 0.65 };
                for (int k = 0; k < 4; ++k) r->e->shapes.quad[0][(size_t) (2 * k)] = (float) (base[k] + x) * EDIT_SIZE;
            });
            r->run (len * 3);
            int n = 0;
            for (int pass = (int) (r->frame / len) - 3; pass < (int) (r->frame / len) - 1; ++pass) { right = heard (*r, pass, to, n) && right; most = std::max (most, n); least = std::min (least, n); }
        }
        check (right && most == 5 && least == 5, "voices: all the points moved at once, each sounds in its new place and nowhere else (" + std::to_string (least) + " to " + std::to_string (most) + " in a pass)");
    }
    {
        // dragged across while it sounds, behind the loop: what is heard is the same as if it had been left alone
        auto wave = [] (int i) { return 0.4f * (float) std::sin (i * 0.02) * (float) std::cos (i * 0.00031); };
        auto play = [&] (bool drag)
        {
            auto r = rig (wave);
            for (int k = 1; k < 4; ++k) r->e->shapes.pointVolume[0][(size_t) k] = 0.0f;
            r->e->shapes.quad[0][1] = EDIT_SIZE;   // an octave under: it sounds the whole pass
            r->run (len * 3 + len / 2);
            const double start = (double) r->frame;
            r->run (len * 2 / 5, 64, [&] (long f) { if (drag) r->e->shapes.quad[0][0] = ShellEngine::snapAcross ((float) (0.25 + 0.125 * std::sin ((f - start) / SR * 12.0)) * EDIT_SIZE, 8); });
            r->e->shapes.quad[0][0] = 0.2f * EDIT_SIZE;
            r->run (len * 2);
            return r;
        };
        const auto still = play (false), dragged = play (true);
        float other = 0;
        for (size_t i = 0; i < still->L.size(); ++i) other = std::max (other, std::abs (still->L[i] - dragged->L[i]));
        check (other < 1e-6f, "voices: a point dragged across while it sounds does not touch what sounds (" + std::to_string (other) + ")");
        // and all of them every way: as many starts as times the loop passes by them
        const auto r = rig (wave);
        r->run (len * 3);
        uint32_t before = 0, after = 0;
        for (auto& n : r->e->status.pointStarts[0]) before += n.load();
        r->run (len * 4, 64, [&] (long f)
        {
            const double base[4] = { 0.1, 0.3, 0.5, 0.6 };
            for (int k = 0; k < 4; ++k)
            {
                r->e->shapes.quad[0][(size_t) (2 * k)] = ShellEngine::snapAcross ((float) (base[k] + 0.2 + 0.1 * std::sin ((double) f / SR * 9.0)) * EDIT_SIZE, 8);
                r->e->shapes.quad[0][(size_t) (2 * k + 1)] = EDIT_SIZE * (0.5f + 0.5f * (float) std::cos ((double) f / SR * 7.0));
            }
        });
        for (auto& n : r->e->status.pointStarts[0]) after += n.load();
        check (after - before <= 24 && maxStep (*r, 0.1) < 0.05f, "voices: dragged every way while they sound (" + std::to_string (after - before) + " starts in four passes, step " + std::to_string (maxStep (*r, 0.1)) + ")");
    }
}

/** A recorded movement across: the point sounds when it meets the loop, also one that goes against it in steps (some never sounded). */
void testVoicesMoving()
{
    for (const double seconds : { 1.5, 0.7, 4.0 })
        for (const bool mirror : { false, true })
        {
            Rig r;
            r.p.bpm = 120;
            r.e->shapes.mirror[0] = mirror ? 1 : 0;
            r.shape (0, 0.5f, 1.0f, makeBuffer (r.frames (2.0), SR, [] (int i) { return 0.3f * (float) std::sin (i * 0.03); }));
            r.e->shapes.pointVolume[0][0] = 1.0f;
            auto path = std::make_unique<PathData>();
            for (int k = 0; k < 60; ++k) { path->t.push_back ((float) (seconds * k / 60)); path->x.push_back (100.0f + 70.0f * (float) std::sin (6.2832 * k / 60)); path->y.push_back (30.0f); }
            path->duration = seconds;
            r.pool.setVertexPath (0, 0, std::move (path));
            r.run (r.frames (24.0), 64);
            const auto loops = r.e->status.loopStarts[0].load(), starts = r.e->status.pointStarts[0][0].load();
            const int passes = mirror ? 6 : 12;
            check ((int) loops >= passes && (int) loops <= passes + 1 && (int) starts >= passes - 2, "voices that move across in " + std::to_string (seconds) + " s" + (mirror ? ", mirror" : "") + ": they sound (" + std::to_string (starts) + " times in " + std::to_string (loops) + " passes)");
        }
}

/** The region with every way and every start of a loop, at several heights (owner asked): a point sounds when the loop is seen to go by it, as many times as it should, and only the region is heard. */
void testVoicesRegion()
{
    const int len = (int) (4 * SR);   // 8 beats at 120
    std::string wrong;
    int cases = 0;
    for (const auto& reg : { std::pair<float, float> { 0.0f, 1.0f }, { 0.25f, 0.75f }, { 0.3f, 0.4375f }, { 0.9f, 1.0f }, { 0.5f, 0.505f } })
        for (const int grid : { 0, 1, 4 })
            for (const int way : { 0, 1, 2 })   // forward, reverse, mirror
                for (const float y : { 0.5f, 0.8f, 0.0f })
                {
                    ++cases;
                    Rig r;
                    r.p.bpm = 120;
                    r.e->shapes.loopStart[0] = (uint8_t) grid;
                    r.e->shapes.reverse[0] = way == 1;
                    r.e->shapes.mirror[0] = way == 2;
                    r.e->shapes.regionStart[0] = reg.first;
                    r.e->shapes.regionEnd[0] = reg.second;
                    const int a = (int) (reg.first * len), b = (int) (reg.second * len);
                    // loud outside the region: nothing of it is to be heard
                    r.shape (0, y, 1.0f, makeBuffer (len, SR, [a, b, len] (int i) { return i >= a - 2 && i <= b + 2 ? 0.1f * (float) std::sin (i * 0.05) : i < a - (int) (0.02 * len) || i > b + (int) (0.02 * len) ? 20.0f : 0.1f; }));
                    const float place = 0.5f;
                    r.e->shapes.quad[0][0] = place * EDIT_SIZE;
                    r.e->shapes.quad[0][1] = 0.5f * EDIT_SIZE;
                    r.e->shapes.pointVolume[0][0] = 1.0f;
                    const double sound = (reg.second - reg.first) * 8, speed = std::exp2 (ShellEngine::pitchFor (y, r.p) / 12.0), real = sound / speed * (way == 2 ? 2 : 1);
                    const double every = grid == 0 ? real : ShellEngine::cycleBeats (real, grid), window = ShellEngine::cycleBeats (sound, grid == 0 ? 1 : grid);
                    const double seconds = std::min (60.0, std::max (4.0, every * 0.5 * 6.2));
                    uint32_t starts = 0;
                    double off = 0;
                    const double step = 32.0 / SR * 2 / (grid > 0 && way != 2 ? window : sound / speed);   // how far the playhead goes in a block
                    r.run (r.frames (seconds), 32, [&] (long)
                    {
                        const auto now = r.e->status.pointStarts[0][0].load();
                        if (now == starts) return;
                        starts = now;
                        const float at = r.e->status.passPos[0].load();
                        if (every * 1.001 >= window || grid == 0 || way == 2) off = std::max (off, std::abs ((double) at - place) - 3 * step);   // higher, in time, it can be over before: then the point comes in the next one
                    });
                    const double passes = seconds * 2 / every;
                    const double wanted = passes * (way == 2 ? 2 : 1);
                    bool finite = true;
                    for (float v : r.L) finite = finite && std::isfinite (v);
                    const std::string name = " [" + std::to_string (reg.first).substr (0, 4) + "-" + std::to_string (reg.second).substr (0, 5) + (grid == 0 ? " free" : grid == 1 ? " beat" : " bar") + (way == 0 ? " forward" : way == 1 ? " reverse" : " mirror") + " " + std::to_string (y).substr (0, 3) + "]";
                    if (! finite || r.peak (0, r.L.size()) > 0.6f) wrong += name + " heard outside " + std::to_string (r.peak (0, r.L.size()));
                    if (off > 0.03) wrong += name + " off by " + std::to_string (off);
                    if (std::abs ((double) starts - wanted) > 2.1 + 0.01 * wanted) wrong += name + " " + std::to_string (starts) + " starts, not " + std::to_string (wanted);
                }
    check (wrong.empty(), "voices: the region, in " + std::to_string (cases) + " cases:" + wrong);

    // and dragged while it plays, with everything else too
    std::string bad;
    for (const int grid : { 0, 1, 4 })
        for (const int way : { 0, 1, 2 })
        {
            Rig r;
            r.p.bpm = 120;
            r.e->shapes.loopStart[0] = (uint8_t) grid;
            r.e->shapes.reverse[0] = way == 1;
            r.e->shapes.mirror[0] = way == 2;
            r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [] (int i) { return 0.3f * (float) std::sin (i * 0.01); }));
            const float places[8] = { 0.2f, 0.3f, 0.5f, 0.5f, 0.8f, 0.7f, 1.0f, 0.4f };
            for (int k = 0; k < 8; ++k) r.e->shapes.quad[0][(size_t) k] = places[k] * EDIT_SIZE;
            for (auto& v : r.e->shapes.pointVolume[0]) v = 1.0f;
            r.run (r.frames (16.0), 64, [&] (long f)
            {
                const double t = (double) f / SR;
                r.e->shapes.regionStart[0] = (float) (0.3 + 0.29 * std::sin (t * 2.1));
                r.e->shapes.regionEnd[0] = (float) (0.7 + 0.29 * std::sin (t * 3.7));
            });
            r.e->shapes.regionStart[0] = 0.0f;
            r.e->shapes.regionEnd[0] = 0.25f;   // two beats
            r.run (r.frames (8.0));
            uint32_t before = 0, after = 0;
            for (auto& n : r.e->status.pointStarts[0]) before += n.load();
            r.run (r.frames (8.0));
            for (auto& n : r.e->status.pointStarts[0]) after += n.load();
            const double passes = 16.0 / (way == 2 ? 4 : grid == 4 ? 4 : 2), wanted = passes * (way == 2 ? 7 : 4);   // mirror: the one at the end, once
            const float step = maxStep (r, 0.1);
            if (step > 0.05f) bad += " step " + std::to_string (step) + " (" + std::to_string (grid) + ", " + std::to_string (way) + ")";
            if (std::abs (after - before - wanted) > 4) bad += " " + std::to_string (after - before) + " starts after it, not " + std::to_string (wanted) + " (" + std::to_string (grid) + ", " + std::to_string (way) + ")";
        }
    check (bad.empty(), "voices: the region dragged while it plays, no clicks and all right after it:" + bad);
}

/** Mirror: the loop goes by each point twice, there and back, and each time the point sounds the way that the loop goes. */
void testVoicesMirror()
{
    const int beat = (int) std::lround (SR * 0.5), len = 2 * beat, in = (int) (0.01 * SR), w = (int) (0.004 * SR);
    for (const int grid : { 0, 1 })
    {
        Rig r;
        r.p.smoothLoops = false;
        r.p.bpm = 120;
        r.e->shapes.mirror[0] = 1;
        r.e->shapes.loopStart[0] = (uint8_t) grid;
        r.shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [&] (int i) { return i >= in && i < in + w ? 0.5f : 0.0f; }));   // a click at its beginning
        r.e->shapes.quad[0][0] = EDIT_SIZE * 0.75f;
        r.e->shapes.quad[0][1] = EDIT_SIZE * 0.5f;
        r.e->shapes.pointVolume[0][0] = 1.0f;
        r.run (len * 2 * 6);
        // the third pass: the loop's click going and coming, and the point's: it begins at three quarters of the sound, and as the loop comes back, from the end backwards: its click is one sound later, in the next pass
        const double from = 2.0 * 2 * (len - 1) * (grid > 0 ? (double) len / (len - 1) : 1.0) + r.e->latency();
        auto at = [&] (double sounds, double offset) { const double t = from + sounds * len + offset; return r.peak ((size_t) (t - w), (size_t) (t + 2 * w)); };
        const bool loop = at (0, in) > 0.1f && at (2, -in) > 0.1f, going = at (0.75, in) > 0.1f, coming = at (0.25, -in) > 0.1f;
        const uint32_t starts = r.e->status.pointStarts[0][0].load();
        check (loop && going && coming && starts >= 11 && starts <= 12, std::string ("voices with mirror") + (grid > 0 ? ", in time" : "") + ": a point sounds as the loop goes and as it comes back (" + std::to_string ((int) loop) + std::to_string ((int) going) + std::to_string ((int) coming) + ", " + std::to_string (starts) + " starts in six passes)");
        check (maxStep (r, 0.05) < 0.5f, "voices with mirror: no more than the clicks of the sound");
    }
}

/** Chance: the loop always sounds; in each pass, each point sounds whole or not at all, on its own, as often as it says. */
void testChance()
{
    const int len = (int) (SR * 0.05);   // ten passes in a beat: a point at the end of the sound begins with the loop
    auto rig = [&] (float chance)
    {
        auto r = std::make_unique<Rig>();
        r->p.bpm = 120;
        r->shape (0, 0.5f, 1.0f, makeBuffer (len, SR, [] (int) { return 0.3f; }));
        for (int k = 0; k < 2; ++k)
        {
            r->e->shapes.quad[0][(size_t) (2 * k)] = EDIT_SIZE;
            r->e->shapes.quad[0][(size_t) (2 * k + 1)] = EDIT_SIZE * 0.5f;
            r->e->shapes.pointVolume[0][(size_t) k] = k == 0 ? 1.0f : 0.5f;
        }
        r->e->shapes.chance[0] = chance;
        r->run (len * 400);
        return r;
    };
    auto at = [&] (Rig& r, int k) { return std::abs (r.L[(size_t) (k * len - len / 3)]); };   // well after the glide of its beginning
    const auto none = rig (0.0f), all = rig (1.0f);
    const float base = at (*none, 200), full = at (*all, 200);
    check (base > 0.05f && full > 1.5f * base, "chance 0: the loop sounds without its points (" + std::to_string (base) + ", with them " + std::to_string (full) + ")");
    bool steady = true;
    for (int k = 20; k < 400; ++k) steady = steady && std::abs (at (*none, k) - base) < 0.002f && std::abs (at (*all, k) - full) < 0.002f;
    check (steady, "chance 0 and 100 %: every pass the same");
    for (const float chance : { 0.33f, 0.7f })
    {
        const auto r = rig (chance);
        std::map<int, int> levels;
        double mean = 0;
        for (int k = 20; k < 400; ++k)
        {
            const double d = (at (*r, k) - base) / (full - base);
            mean += d / 380.0;
            ++levels[(int) std::lround (d * 50.0)];
        }
        int often = 0, lowest = 99;
        for (auto& [level, n] : levels) { often += n > 10; lowest = std::min (lowest, level); }
        const double told = (double) r->e->status.pointStarts[0][0].load() / 400.0;
        check (std::abs (told - chance) < 0.1 && r->e->status.pointStarts[0][2].load() == 0, "chance: the starts that are told are those that sound (" + std::to_string (told) + ")");
        check (levels.size() == 4 && often == 4 && lowest == 0, "chance " + std::to_string (chance) + ": none, one, the other or both points, never by halves (" + std::to_string (levels.size()) + " levels)");
        check (std::abs (mean - chance) < 0.1, "chance " + std::to_string (chance) + ": as often as it says (" + std::to_string (mean) + ")");
        check (maxStep (*r, 0.1) < 0.02f, "chance: no click when a point is left out");
        r->e->shapes.chance[0] = 1.0f;
        r->run (r->frames (0.03));
        check (std::abs (std::abs (r->L.back()) - full) < 0.01f, "chance back to 100 %: the points sound at once");
    }
}

void testSampler()
{
    const int beat = (int) std::lround (SR * 0.5);   // 120 bpm
    {
        SamplerRig r;
        const int beats[8] = { 1, 1, 4, 6, 3, 3, 1, 1 };   // the original's saved sequence
        for (int n = 0; n < 8; ++n) r.e->shapes.beats[(size_t) n] = beats[n];
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (beat * 20 + r.e->latency() + 10, 256, [&] (long) { r.pool.collect(); });   // the 20 beats of one round
        long expect = 0;
        bool ok = true, lens = true, cont = true;
        for (int n = 0; n < 8; ++n)
        {
            ok = ok && r.firstFrame (n) == expect;
            lens = lens && r.pool.bufferOf (n)->len.load() == ShellEngine::slotSamples (beats[n], 120, SR);
            cont = cont && r.contiguous (n);
            expect += ShellEngine::slotSamples (beats[n], 120, SR);
        }
        check (ok, "all on, none locked: shape n gets the recording of slot n, one after the other from the first beat");
        check (lens, "each buffer as long as its slot");
        check (cont, "recordings without gaps");
        check (r.e->status.placed[0].load() == 1 && r.e->status.recSlot.load() == 0, "round the eight: slot 1 again");
        check (r.e->status.lastRecorded.load() == 7, "the slot that has just recorded");
        check (r.e->status.recBeats.load() == beats[0], "the beats of the recording, for the countdown");
        r.e->shapes.beats[0] = beats[0] + 5;
        r.run (256);
        check (r.e->status.recBeats.load() == beats[0], "a slot changed while it records: its recording counts the beats it began with");
    }
    {   // the slots and the buffers go round on their own (owner, as the original): eight slots, one buffer that is not locked
        SamplerRig r;
        const int beats[8] = { 1, 2, 1, 3, 1, 1, 2, 1 };
        for (int n = 0; n < 8; ++n) { r.e->shapes.beats[(size_t) n] = beats[n]; r.e->shapes.locked[(size_t) n] = n == 4 ? 0 : 1; }
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (r.e->latency() + 10);
        long at = 0;
        bool ok = true;
        for (int n = 0; n < 8; ++n)
        {
            ok = ok && r.e->status.recSlot.load() == n && r.e->status.placed[4].load() == (uint32_t) n;   // nothing reaches it until the slot ends
            r.run (beat * beats[n]);
            ok = ok && r.firstFrame (4) == at && r.pool.bufferOf (4)->len.load() == beat * beats[n] && r.contiguous (4);
            at += (long) beat * beats[n];
        }
        check (ok && r.e->status.placed[4].load() == 8 && r.e->status.placed[2].load() == 0, "eight slots and one shape: it gets each recording when the slot ends, with its own length");
    }
    for (float y : { 0.5f, 0.62f, 0.3f })
    {   // the same with a steady tone, at several pitches: no click when the next slot is longer or shorter
        SamplerRig r;
        const int beats[8] = { 2, 1, 3, 1, 2, 4, 1, 2 };
        for (int n = 0; n < 8; ++n) { r.e->shapes.beats[(size_t) n] = beats[n]; r.e->shapes.locked[(size_t) n] = n == 0 ? 0 : 1; }
        r.prepareBuffers();
        r.shape (0, 0.5f, y, nullptr);
        r.input = [] (long f) { return 0.3f * (float) std::sin (2.0 * 3.14159265358979 * 40.0 * (double) f / SR); };   // whole cycles in a beat
        r.p.sampling = true;
        r.run (beat * 34);
        const float step = maxStep (r, 0.2);
        check (step < 0.6 / (LOOP_XFADE_S * SR) * 2.0, "one buffer, slots of several lengths: no click (" + std::to_string (step) + ")");
    }
    {   // two slots, eight buffers
        SamplerRig r;
        for (int n = 0; n < 8; ++n) { r.e->shapes.beats[(size_t) n] = n == 5 ? 2 : 1; r.e->shapes.slotOn[(size_t) n] = n == 2 || n == 5 ? 1 : 0; }
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (beat * 12 + r.e->latency() + 10, 256, [&] (long) { r.pool.collect(); });
        bool ok = r.e->status.placed[0].load() == 1;
        for (int n = 0; n < 8; ++n)
            ok = ok && r.firstFrame (n) == (long) beat * (3 * (n / 2) + n % 2) && r.pool.bufferOf (n)->len.load() == beat * (n % 2 == 0 ? 1 : 2)
                 && r.e->status.recFrom[(size_t) n].load() == (n % 2 == 0 ? 2 : 5) && r.contiguous (n);
        check (ok, "two slots and eight buffers: they fill the eight in turn");
    }
    {   // the slots in bars
        SamplerRig r;
        r.e->shapes.slotUnit = BEATS_PER_BAR;
        r.e->shapes.beats[0] = 2;
        r.e->shapes.beats[1] = 1;
        r.pool.ensureBlanks (beat * 8, SR);
        r.p.sampling = true;
        r.run (beat * 12 + r.e->latency() + 10);
        check (r.pool.bufferOf (0)->len.load() == beat * 8 && r.contiguous (0) && r.pool.bufferOf (1)->len.load() == beat * 4 && r.firstFrame (1) == beat * 8,
               "slots in bars: four beats each");
    }
    {   // everything locked (the model does not let it): no shape gets anything; one unlocked while a slot records gets it at the end
        SamplerRig r;
        for (auto& l : r.e->shapes.locked) l = 1;
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (beat * 3);
        bool none = true;
        for (int n = 0; n < NUM_SHAPES; ++n) none = none && r.firstFrame (n) == -1;
        r.e->shapes.locked[6] = 0;
        r.run (beat * 2);
        check (none && r.firstFrame (6) == beat * 2, "all locked: no shape gets anything, until one is not");
    }
    {   // off slots and locked buffers are skipped without taking time
        SamplerRig r;
        r.e->shapes.slotOn[1] = 0;
        r.e->shapes.locked[2] = 1;
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (beat * 6 + r.e->latency() + 10);
        check (r.firstFrame (0) == 0 && r.firstFrame (1) == beat * 2 && r.firstFrame (3) == beat * 4, "off slots and locked buffers skipped");
        check (r.firstFrame (2) == -1, "a locked buffer untouched");
    }
    {   // sampling off: the slot being recorded finishes, then nothing
        SamplerRig r;
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (beat);
        r.p.sampling = false;
        r.run (beat * 4);
        check (r.pool.bufferOf (0)->len.load() == beat * 2 && r.contiguous (0), "the slot being recorded finishes");
        check (r.firstFrame (1) == -1, "then sampling stops");
        check (r.e->status.samplerState.load() == (int) SamplerState::Idle, "sampler idle");
    }
    {   // sampling switched on while playing waits for the next beat
        SamplerRig r;
        r.prepareBuffers();
        r.run (beat / 3);
        r.p.sampling = true;
        r.run (beat * 3);
        check (r.firstFrame (0) == beat, "starts on the next beat");
    }
    {   // a longer slot or a slower tempo: the next recording has its length
        SamplerRig r (60);
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (100 + r.e->latency());   // a slot starts that late, with the input from its beat on
        r.e->shapes.beats[1] = 5;   // grows before its turn
        r.prepareBuffers();
        r.run ((int) SR * 7);
        check (r.pool.bufferOf (0)->len.load() == ShellEngine::slotSamples (2, 60, SR), "length at 60 bpm");
        check (r.pool.bufferOf (1)->len.load() == ShellEngine::slotSamples (5, 60, SR), "a slot made longer records its new length");
    }
    {   // the shape keeps its sound until the slot ends, then the new one; the region is kept
        SamplerRig r;
        r.prepareBuffers();
        r.shape (0, 0.5f, 1.0f, makeBuffer (beat * 2, SR, [] (int) { return 0.5f; }));
        r.e->shapes.regionStart[0] = 0.5f;
        r.run (beat / 2);
        r.p.sampling = true;
        r.run (beat * 5 / 2 + r.e->latency() - 200);   // from beat 1, two beats
        const bool kept = r.pool.bufferOf (0)->L[10] == 0.5f && r.peak ((size_t) beat, r.L.size()) > 0.05f && r.e->status.placed[0].load() == 0;
        r.run (400);
        check (kept && r.firstFrame (0) == beat && r.e->status.placed[0].load() == 1, "a shape keeps its sound while a slot records, and gets the new one when it ends");
        check (r.e->shapes.regionStart[0].load() == 0.5f, "a re-recording keeps the region");
    }
    {   // Stop also stops sampling
        SamplerRig r;
        r.prepareBuffers();
        r.p.sampling = true;
        r.run (beat / 2);
        r.p.play = false;
        r.run (beat);
        check (r.e->status.samplerState.load() == (int) SamplerState::Idle && r.e->status.recSlot.load() == -1 && r.firstFrame (0) == -1, "Stop ends sampling; a recording that is not complete goes to no shape");
    }
}

void testHostSync()
{
    // the host at 60 bpm, half way into a beat: the first recording starts at the next beat; Play follows the host
    SamplerRig r (60);
    r.p.syncToHost = true;
    r.p.hostValid = true;
    r.p.hostBpm = 60;
    r.p.hostPlaying = true;
    r.p.play = false;
    r.p.sampling = true;
    r.prepareBuffers();
    const double startPpq = 0.5;
    r.run ((int) SR * 4, 512, [&] (long f) { r.p.hostPpq = startPpq + (double) f / SR; });
    check (r.firstFrame (0) == (long) std::lround (SR * 0.5) || r.firstFrame (0) == (long) std::lround (SR * 0.5) - 1
               || r.firstFrame (0) == (long) std::lround (SR * 0.5) + 1,
           "synced: first slot on the host's next beat");
    check (r.pool.bufferOf (0)->len.load() == ShellEngine::slotSamples (2, 60, SR), "synced: length at the host tempo");
    check (near (r.e->status.bpm.load(), 60, 1e-3), "tempo from the host");

    Rig s;   // host stopped: no sound even with Play on
    s.p.syncToHost = true;
    s.p.hostValid = true;
    s.p.hostPlaying = false;
    s.shape (0, 0.5f, 1.0f, makeBuffer (s.frames (0.5), SR, [] (int) { return 0.5f; }));
    s.run (s.frames (0.2));
    check (s.peak (0, s.L.size()) == 0.0f, "synced: Play follows the host's transport");
}

/** Every recording begins on a beat and has its beats, whatever the tempo does meanwhile (docs/AUDIT.md, 7). */
void testSamplingFollowsTempo()
{
    struct Take { double beat; int len; double beats; };   // where it begins and how long it is, by the beat of each frame
    /** Samples with slots of `slot` beats and blocks of 32: `tempo` sets r.p before each block. The input says which frame it is, so each recording tells where it comes from. */
    auto sample = [] (int slot, double seconds, std::function<void (Rig&, long)> tempo, bool blanks = true)
    {
        Rig r;
        r.p.source = RecSource::Input12;
        r.p.recGainDb = 0;
        r.input = [] (long f) { return (float) (f + 1) / 8388608.0f; };   // exact in a float
        for (int n = 0; n < NUM_SHAPES; ++n) r.e->shapes.beats[(size_t) n] = slot;
        r.p.bpm = 120;
        r.pool.ensureBlanks (ShellEngine::slotSamples (slot, 120, SR), SR);
        r.p.sampling = true;
        std::vector<double> beatAt;
        std::vector<Take> takes;
        uint32_t placed[NUM_SHAPES] {};
        r.run (r.frames (seconds), 32, [&] (long f)
        {
            if (blanks) r.pool.ensureBlanks (ShellEngine::slotSamples (slot, r.p.syncToHost ? r.p.hostBpm : (double) r.p.bpm, SR), SR);
            r.pool.collect();
            tempo (r, f);
            const double bpm = r.p.syncToHost ? r.p.hostBpm : (double) r.p.bpm, at = r.p.syncToHost ? r.p.hostPpq : (beatAt.empty() ? 0.0 : beatAt.back());
            if (r.p.syncToHost) beatAt.resize ((size_t) f);
            else if (beatAt.empty()) beatAt.push_back (0.0);
            for (int i = 1; i <= 32; ++i) beatAt.push_back (at + (r.p.syncToHost ? i - 1 : i) * bpm / 60.0 / SR);
            for (int n = 0; n < NUM_SHAPES; ++n)
                if (const auto now = r.e->status.placed[(size_t) n].load(); now != placed[n])
                {
                    placed[n] = now;
                    const auto* b = r.pool.bufferOf (n);
                    const long from = std::lround (b->L[0] * 8388608.0) - 1;
                    const int len = b->len.load();
                    takes.push_back ({ beatAt[(size_t) from], len, beatAt[(size_t) std::min ((long) beatAt.size() - 1, from + len)] - beatAt[(size_t) from] });
                }
        });
        return takes;
    };
    /** How far from a beat the worst of them begins, in beats; and from its length in beats. */
    auto worst = [] (const std::vector<Take>& takes, double slot, double& length)
    {
        double w = 0;
        length = 0;
        for (auto& t : takes) { w = std::max (w, std::abs (t.beat - std::round (t.beat))); length = std::max (length, std::abs (t.beats - slot)); }
        return w;
    };
    const double ms = 0.001 * 140 / 60;   // in beats
    double length = 0;
    {
        const auto t = sample (2, 14, [] (Rig& r, long f) { if (f >= (long) (3.4 * SR)) r.p.bpm = 97; });
        const double w = worst (t, 2, length);
        check (t.size() >= 10 && w < ms && length < ms, "the tempo changed while sampling: every recording begins on a beat and has its beats (" + std::to_string (w) + ", " + std::to_string (length) + " off, " + std::to_string (t.size()) + " of them)");
    }
    {
        double beat = 0;
        const auto t = sample (2, 20, [&] (Rig& r, long f)
        {
            r.p.syncToHost = r.p.hostValid = r.p.hostPlaying = true;
            r.p.hostPpq = beat;
            r.p.hostBpm = 120 + 20 * std::min (1.0, (double) f / SR / 16);
            beat += 32 * r.p.hostBpm / 60 / SR;
        });
        const double w = worst (t, 2, length);
        check (t.size() >= 19 && w < ms && length < ms, "a host's tempo that goes up little by little: the same (" + std::to_string (w) + ", " + std::to_string (length) + " off, " + std::to_string (t.size()) + " of them)");
    }
    {
        const auto t = sample (2, 20, [] (Rig& r, long f) { if (f >= (long) (0.5 * SR)) r.p.bpm = 30; }, false);   // no buffer has room for it
        const double w = worst (t, 2, length);
        check (t.size() >= 4 && w < 2 * ms, "much slower than the buffers have room for: cut, and the next one on its beat (" + std::to_string (w) + " off, " + std::to_string (t.size()) + " of them)");
    }
    {
        double beat = 0;
        const auto t = sample (2, 20, [&] (Rig& r, long)
        {
            r.p.syncToHost = r.p.hostValid = r.p.hostPlaying = true;
            r.p.hostPpq = beat;
            r.p.hostBpm = 120;
            beat += 32 * 2 / SR;
            if (beat >= 7.5) beat -= 7.5;   // a loop of the host that is not a whole number of beats
        });
        const double w = worst (t, 2, length);
        check (t.size() >= 12 && w < ms, "a host's loop of seven beats and a half: every recording begins on a beat (" + std::to_string (w) + " off, " + std::to_string (t.size()) + " of them)");
    }
    {
        const auto t = sample (1, 45, [] (Rig& r, long) { r.p.bpm = 97; });
        bool lens = true;
        for (auto& each : t) lens = lens && each.len == ShellEngine::slotSamples (1, 97, SR);
        const double w = worst (t, 1, length);
        check (lens && t.size() >= 71 && w < ms, "a tempo that stays: one after the other, all of them with exactly the same length (" + std::to_string (t.size()) + ")");
    }
}

void testPaths()
{
    Rig r;
    r.shape (0, 0.9f, 0.9f, makeBuffer (r.frames (0.5), SR, [] (int) { return 0.5f; }), 0.1f);
    auto path = std::make_unique<PathData>();
    path->t = { 0.0f, 1.0f };
    path->x = { 0.0f, 1.0f };
    path->y = { 0.5f, 0.5f };
    path->duration = 2.0;
    r.pool.setMovePath (0, std::move (path));
    r.run (r.frames (0.5));
    check (near (r.e->status.x[0].load(), 0.5, 0.01), "move path replayed in real time");
    check (near (r.e->status.y[0].load(), 0.5, 1e-6), "path y");
    r.run (r.frames (1.75));
    check (near (r.e->status.x[0].load(), 0.25, 0.01), "move path loops");
    r.pool.setMovePath (0, nullptr);
    r.run (64);
    check (near (r.e->status.x[0].load(), 0.1, 1e-6), "stopped path: back to the table position");

    auto vp = std::make_unique<PathData>();
    vp->t = { 0.0f, 1.0f };
    vp->x = { 0.0f, 100.0f };
    vp->y = { 0.0f, 0.0f };
    vp->duration = 1.0;
    r.pool.setVertexPath (0, 0, std::move (vp));
    r.run (r.frames (0.5));
    check (near (r.e->status.quad[0][0].load(), 50, 1.0), "vertex path replayed");

    // Speed: the paths of the field and of the vertices, 0 (still) to 2
    auto speedRig = [] (float speed, double seconds)
    {
        auto s = std::make_unique<Rig>();
        s->shape (0, 0.9f, 0.9f, makeBuffer (s->frames (0.5), SR, [] (int) { return 0.5f; }), 0.1f);
        auto a = std::make_unique<PathData>(), b = std::make_unique<PathData>();
        a->t = b->t = { 0.0f, 4.0f };
        a->x = { 0.0f, 1.0f };
        b->x = { 0.0f, 100.0f };
        a->y = { 0.5f, 0.5f };
        b->y = { 0.0f, 0.0f };
        a->duration = b->duration = 5.0;
        s->pool.setMovePath (0, std::move (a));
        s->pool.setVertexPath (0, 0, std::move (b));
        s->e->shapes.moveSpeed[0] = speed;
        s->run (s->frames (seconds));
        return s;
    };
    struct Case { float speed; double seconds, at; };
    for (const Case c : { Case { 1, 2, 0.5 }, Case { 0.25f, 2, 0.125 }, Case { 2, 1, 0.5 }, Case { 2, 3.5, 0.5 }, Case { 0, 1, 0 }, Case { 50, 1, 0.5 } })
    {
        const auto s = speedRig (c.speed, c.seconds);
        check (near (s->e->status.x[0].load(), c.at, 0.01) && near (s->e->status.quad[0][0].load(), 100 * c.at, 1.0),
               "movement at x" + std::to_string (c.speed) + ": " + std::to_string (s->e->status.x[0].load()) + " for " + std::to_string (c.at));
    }
    const auto held = speedRig (1, 2);   // still at once where it was, and on from there
    const float was = held->e->status.x[0].load();
    held->e->shapes.moveSpeed[0] = 0;
    held->run (held->frames (1.0));
    const float stays = held->e->status.x[0].load();
    held->e->shapes.moveSpeed[0] = 1;
    held->run (held->frames (0.4));
    check (near (stays, was, 0.001) && near (held->e->status.x[0].load(), was + 0.1, 0.005), "movement at x0 holds its place, and goes on from there");
}

void testAliasing()
{
    // a tone at `part` of the sample rate, in a loop at +st: its level at the output, against a low one
    auto level = [] (double part, float st)
    {
        Rig r;
        r.p.limiter = false;
        r.p.pitchMin = -36;
        r.p.pitchMax = 36;
        r.shape (0, (st + 36.0f) / 72.0f, DEFAULT_VOLUME, makeBuffer (r.frames (8.0), SR, [part] (int i) { return 0.5f * (float) std::sin (6.283185307179586 * part * i); }));
        r.run (r.frames (0.6));
        double s = 0;
        const size_t from = (size_t) r.frames (0.1);
        for (size_t i = from; i < r.L.size(); ++i) s += (double) r.L[i] * r.L[i];
        return 10.0 * std::log10 (s / (double) (r.L.size() - from) + 1e-20);
    };
    const double low = level (0.002, 12);
    const double folds = level (0.31, 12) - low, high = level (0.17, 12) - low, three = level (0.2, 36) - low, same = level (0.31, 0) - low;
    std::printf ("  +12 st: what does not fit %.1f dB, a high tone that fits %.2f dB; +36 st: %.1f dB; no pitch: %.2f dB\n", folds, high, three, same);
    check (folds < -50 && three < -50, "no aliasing: what does not fit when the pitch goes up is not heard");
    check (std::abs (high) < 0.5 && std::abs (same) < 0.5, "and what fits keeps its level");

    // the drive: two tones, a low one and one at 0.45 of the sample rate, whose harmonics have no room. The level at `at` (part of the rate)
    auto driven = [] (float drive, double at)
    {
        Rig r;
        r.p.limiter = false;
        r.e->shapes.drive[0] = drive;
        r.shape (0, 0.5f, DEFAULT_VOLUME, makeBuffer (r.frames (4.0), SR, [] (int i)
            { return 0.6f * (float) std::sin (6.283185307179586 * 0.0078125 * i) + 0.3f * (float) std::sin (6.283185307179586 * 0.40625 * i); }));
        r.run (r.frames (0.2) + 16384);
        double re = 0, im = 0;
        const size_t n = 16384, from = r.L.size() - n;
        for (size_t i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (6.283185307179586 * (double) i / (double) n), a = 6.283185307179586 * at * (double) i;
            re += w * r.L[from + i] * std::cos (a);
            im += w * r.L[from + i] * std::sin (a);
        }
        return 20.0 * std::log10 (4.0 * std::sqrt (re * re + im * im) / (double) n + 1e-10);
    };
    // the third order product 2 x 0.40625 +/- 0.0078125 folds to 0.1796875 (and 0.1953125); 3 x the low tone is a harmonic that belongs
    const double tone = driven (1, 0.40625), fold = std::max (driven (1, 0.1796875), driven (1, 0.1953125)), third = driven (1, 0.0234375);
    std::printf ("  drive: high tone %.1f dB, what folds %.1f dB, its own third harmonic %.1f dB\n", tone, fold, third);
    check (fold < tone - 45 && third > -45, "drive: its harmonics do not fold back, the ones that fit are there");

    // under 20 Hz
    auto low20 = [] (double hz, bool cut)
    {
        Rig r;
        r.p.limiter = false;
        r.p.lowCut = cut;
        r.shape (0, 0.5f, DEFAULT_VOLUME, makeBuffer (r.frames (4.0), SR, [hz] (int i) { return 0.5f * (float) std::sin (6.283185307179586 * hz * i / SR); }));
        r.run (r.frames (3.0));
        double s2 = 0;
        for (size_t i = (size_t) r.frames (1.0); i < r.L.size(); ++i) s2 += (double) r.L[i] * r.L[i];
        return 10.0 * std::log10 (s2);
    };
    const double six = low20 (6, true) - low20 (6, false), sixty = low20 (60, true) - low20 (60, false);
    check (six < -20 && std::abs (sixty) < 0.1, "nothing under 20 Hz at the output (" + std::to_string (six) + " dB at 6 Hz, " + std::to_string (sixty) + " at 60)");
}

void testScope()
{
    Rig r;
    r.shape (0, 0.5f, 1.0f, makeBuffer (r.frames (1.0), SR, [] (int i) { return 0.5f * (float) std::sin (2 * 3.141592653589793 * 200.0 * i / SR); }));
    r.shape (1, 0.5f, 0.5f, makeBuffer (r.frames (1.0), SR, [] (int i) { return 0.5f * (float) std::sin (2 * 3.141592653589793 * 200.0 * i / SR); }));
    r.shape (2, 0.5f, 1.0f, makeBuffer (r.frames (1.0), SR, [] (int) { return 0.5f; }));
    r.e->shapes.mute[2] = 1;
    r.run (r.frames (0.5));
    std::array<float, 512> p {};
    auto most = [&] (int i) { r.e->readScope (i, p.data(), (int) p.size()); float m = 0; for (float v : p) m = std::max (m, std::abs (v)); return m; };
    const float quiet = most (1), muted = most (2), loud = most (0);
    int rises = 0;
    for (size_t k = 1; k < p.size(); ++k) if (p[k - 1] <= 0 && p[k] > 0) ++rises;
    const double rate = SR / std::max (1.0, (double) std::lround (SR / Status::SCOPE_RATE));
    check (std::abs (rises - 200.0 * 512 / rate) <= 1.01, "scope: the wave of the shape, " + std::to_string (rises) + " cycles of 200 Hz");
    check (near (quiet / loud, 0.125, 0.005) && loud > 0.1f && muted < 1e-4f, "scope: with the shape's volume, flat when muted");
    r.p.play = false;
    r.run (r.frames (0.6));
    check (most (0) < 1e-4f, "scope: flat after Stop");
}

void testPool()
{
    Rig r;
    r.shape (0, 0.5f, 1.0f, makeBuffer (1000, SR, [] (int) { return 0.1f; }));
    r.run (r.frames (0.01));   // longer than the crossfade
    r.pool.publish (0, makeBuffer (1000, SR, [] (int) { return 0.2f; }));
    r.pool.publish (0, makeBuffer (1000, SR, [] (int) { return 0.3f; }));   // the previous one was never taken
    r.pool.collect();
    check (r.pool.ownedBuffers() == 2, "a buffer never taken is freed at once");
    r.run (r.frames (0.01));   // longer than the crossfade
    r.pool.collect();
    check (r.pool.ownedBuffers() == 1 && r.pool.bufferOf (0)->L[0] == 0.3f, "the replaced buffer is freed once it has faded out");
    auto blanks = [&] { int n = 0; for (auto& b : r.e->buffers.blank) n += b.load() != nullptr ? 1 : 0; return n; };
    r.pool.ensureBlanks (500, SR);
    check (blanks() == 9, "blanks: two, and one for each shape whose buffer cannot be used again (" + std::to_string (blanks()) + ")");
    r.pool.ensureBlanks (5000, SR);
    r.pool.collect();
    bool room = true;
    for (auto& b : r.e->buffers.blank) if (auto* p = b.load()) room = room && p->capacity >= 5000;
    check (room && blanks() == 10 && r.pool.ownedBuffers() == 11, "longer ones when they are needed, the others freed");
    for (int n = 0; n < NUM_SHAPES; ++n) r.pool.publish (n, std::make_unique<BufferData> (6000, SR));
    r.run (r.frames (0.01));   // longer than the crossfade
    r.pool.ensureBlanks (5000, SR);
    r.pool.collect();
    check (blanks() == 2 && r.pool.ownedBuffers() == 10, "the ones that are not needed are freed");

    // sampling for a long time uses the same buffers again and again
    SamplerRig s;
    for (auto& b : s.e->shapes.beats) b = 1;
    s.prepareBuffers();
    s.p.sampling = true;
    size_t most = 0;
    s.run (s.frames (20.0), 256, [&] (long f) { if (f % 2560 == 0) { s.pool.collect(); s.prepareBuffers(); most = std::max (most, s.pool.ownedBuffers()); } });
    check (most <= 20 && s.e->status.placed[0].load() >= 4, "forty recordings: at most " + std::to_string (most) + " buffers");
    // (eight that play, eight kept for Undo, the one that records, two blanks and one that goes)
    // and without the message thread (a render faster than real time) none is lost
    SamplerRig q;
    for (auto& b : q.e->shapes.beats) b = 1;
    q.prepareBuffers();
    q.p.sampling = true;
    q.run (q.frames (12.0));
    uint32_t all = 0;
    for (auto& p : q.e->status.placed) all += p.load();
    check (all == 23, "a render without the message thread: every recording gets its buffer (" + std::to_string (all) + ")");
}

void testNoAllocation()
{
    SamplerRig r;
    r.prepareBuffers();
    r.shape (0, 0.2f, 0.7f, makeBuffer (r.frames (0.3), SR, [] (int i) { return 0.3f * (float) std::sin (i * 0.03); }));
    for (int k = 0; k < 8; ++k) r.e->shapes.quad[0][(size_t) k] = (k % 2 == 0 ? 120.0f : 199.0f) - (float) k * 9.0f;
    for (auto& v : r.e->shapes.pointVolume[0]) v = 1.0f;
    r.e->shapes.tone[0] = 0.5f;
    r.e->shapes.drive[0] = 0.5f;
    auto path = std::make_unique<PathData>();
    path->t = { 0.0f, 0.5f };
    path->x = { 0.1f, 0.9f };
    path->y = { 0.4f, 0.6f };
    path->duration = 1.0;
    r.pool.setMovePath (0, std::move (path));
    r.p.sampling = true;
    std::vector<float> l (512), rr (512), in (512, 0.1f);
    r.e->process (in.data(), in.data(), l.data(), rr.data(), 512, r.p);   // warm up
    const long before = gAllocs.load();
    gTrap = true;
    for (int k = 0; k < (int) (SR * 3 / 512); ++k)
    {
        for (int n = 0; n < 8; ++n) r.e->shapes.quad[0][(size_t) n] = (float) ((k * 7 + n * 50) % 200);   // copies that come, go and jump
        for (int n = 0; n < 4; ++n) r.e->shapes.pointVolume[0][(size_t) n] = (float) ((k / 20 + n) % 3) * 0.5f;
        r.e->process (in.data(), in.data(), l.data(), rr.data(), 512, r.p);
    }
    gTrap = false;
    const long after = gAllocs.load();
    check (after == before, "process() never allocates");
}

void testLimiter()
{
    // the same sound with it on and off while nothing goes over 0 dBFS, `latency` late, and never over 0 dBFS when it is on
    auto rig = [] (bool on, float level)
    {
        auto r = std::make_unique<Rig>();
        r->p.limiter = on;
        r->shape (0, 0.5f, 1.0f, makeBuffer (r->frames (0.5), SR, [level] (int i) { return level * (float) std::sin (i * 0.05); }));
        r->run (r->frames (0.8));
        return r;
    };
    const auto a = rig (true, 0.9f), b = rig (false, 0.9f), loud = rig (true, 6.0f), open = rig (false, 6.0f);
    bool same = true;
    for (size_t i = 0; i < a->L.size(); ++i) same = same && a->L[i] == b->L[i];
    check (same, "limiter: under 0 dBFS on = off, sample for sample");
    check (a->e->latency() == ixi::Limiter::latency (SR) && a->peak (0, (size_t) a->e->latency()) == 0.0f && a->e->latency() > 100,
           "limiter: its 3 ms of latency (" + std::to_string (a->e->latency()) + ")");
    check (loud->peak (0, loud->L.size()) <= 1.0001f && open->peak (0, open->L.size()) > 2.0f, "limiter: never over 0 dBFS, off it is");
    check (loud->e->takeReductionDb() < -6.0f && open->e->takeReductionDb() == 0.0f && a->e->takeReductionDb() == 0.0f, "limiter: says how much it takes off");
    check (loud->e->status.peakL.load() <= 1.0001f, "limiter: before the meters");
    loud->p.play = false;
    loud->run (loud->frames (1.0));
    loud->e->takeReductionDb();
    loud->run (loud->frames (0.2));
    check (loud->e->takeReductionDb() == 0.0f, "limiter: in silence it says nothing, soon after many peaks");

    // the slots hold the same as without the delay (testSampler: from the beat's own frame), and what is recorded plays on the beat
    SamplerRig r;
    r.prepareBuffers();
    for (int n = 1; n < NUM_SHAPES; ++n) { r.e->shapes.slotOn[(size_t) n] = 0; r.e->shapes.locked[(size_t) n] = 1; }
    r.shape (0, 0.5f, 1.0f, nullptr);
    r.p.sampling = true;
    const int len = ShellEngine::slotSamples (2, 120, SR);
    r.run (10 + r.e->latency());
    r.p.sampling = false;
    r.run (len * 4);
    const size_t round = (size_t) (len * 3 + r.e->latency() + len / 2);
    const float want = r.pool.bufferOf (0)->L[(size_t) (len / 2)];
    check (r.firstFrame (0) == 0 && near (r.L[round], 0.5 * want, 2e-6),
           "limiter: a recorded slot plays on the beat (" + std::to_string (r.L[round] * 2e6) + " for " + std::to_string (want * 1e6) + ")");

    // the output recorded from the beat: sample for sample what the shape plays from the beat on
    Rig o;
    o.p.source = RecSource::Output;
    o.p.recGainDb = 0;
    const int one = ShellEngine::slotSamples (1, 120, SR);
    o.shape (0, 0.5f, 1.0f, makeBuffer (one, SR, [] (int i) { return (float) (i + 1) * 1e-5f; }));
    for (int n = 0; n < NUM_SHAPES; ++n) { o.e->shapes.beats[(size_t) n] = 1; o.e->shapes.slotOn[(size_t) n] = n == 1 ? 1 : 0; o.e->shapes.locked[(size_t) n] = n == 1 ? 0 : 1; }
    o.pool.ensureBlanks (one, SR);
    o.run (one / 2);
    o.p.sampling = true;
    o.run (one * 2);
    const auto* rec = o.pool.bufferOf (1);
    check (near (rec->L[(size_t) one / 2], 0.5e-5 * (one / 2 + 1), 2e-5), "limiter: the output is sampled from the beat, without delay ("
           + std::to_string (rec->L[(size_t) one / 2] * 2e5) + " for " + std::to_string (one / 2 + 1) + ")");

    // a broken file, with absurd values: never over 0 dBFS, and the sound comes back
    Rig bad;
    bad.p.limiter = true;
    bad.shape (0, 0.5f, 1.0f, makeBuffer (bad.frames (4.0), SR, [] (int i) { return i == 1000 ? 1.0e30f : i == 1010 ? 12345.0f : 0.5f * (float) std::sin (i * 0.05); }));
    bad.run (bad.frames (3.5));
    const float top = bad.peak (0, bad.L.size()), after = bad.peak (bad.L.size() - (size_t) bad.frames (0.2), bad.L.size());
    check (std::isfinite (top) && top <= 1.00001f && after > 0.1f, "limiter: a file with absurd values never goes over 0 dBFS (peak " + std::to_string (top) + "), and it sounds afterwards (" + std::to_string (after) + ")");
}

void testNotANumber()
{
    const float nan = std::nanf ("");
    Rig r;
    r.shape (0, 0.5f, 1.0f, makeBuffer (r.frames (0.3), SR, [] (int i) { return 0.5f * (float) std::sin (i * 0.05); }));
    r.e->shapes.quad[0][0] = EDIT_SIZE;
    r.e->shapes.pointVolume[0][0] = 1.0f;
    const Params good = r.p;
    r.p.bpm = r.p.masterDb = r.p.pitchMin = r.p.pitchMax = r.p.recGainDb = nan;
    r.p.syncToHost = r.p.hostValid = r.p.hostPlaying = true;
    r.p.hostBpm = r.p.hostPpq = (double) nan;
    r.e->shapes.volume[0] = nan;
    r.e->shapes.y[0] = nan;
    r.e->shapes.tone[0] = r.e->shapes.drive[0] = r.e->shapes.stereo[0] = r.e->shapes.peak[0] = r.e->shapes.peakAt[0] = nan;
    r.e->shapes.quad[0][0] = r.e->shapes.quad[0][3] = r.e->shapes.pointVolume[0][1] = nan;
    r.input = [nan] (long) { return nan; };
    r.run (r.frames (0.3));
    r.p = good;
    r.e->shapes.volume[0] = 1.0f;
    r.e->shapes.y[0] = 0.5f;
    r.e->shapes.tone[0] = r.e->shapes.drive[0] = r.e->shapes.stereo[0] = r.e->shapes.peak[0] = r.e->shapes.peakAt[0] = 0.0f;
    r.e->shapes.quad[0][0] = EDIT_SIZE;
    r.e->shapes.quad[0][3] = 0.0f;
    r.e->shapes.pointVolume[0][1] = 0.0f;
    r.run (r.frames (0.6));
    bool finite = true;
    for (float v : r.L) finite = finite && std::isfinite (v);
    check (finite && r.peak ((size_t) r.frames (0.6), r.L.size()) > 0.1f, "not a number in every value: no NaN comes out and it sounds again after");

    Rig h;   // a float WAV with values like 1e30, then a normal one
    h.shape (0, 0.5f, 1.0f, makeBuffer (h.frames (0.2), SR, [] (int i) { return i % 2 ? 1e30f : -3e38f; }));
    for (auto& v : h.e->shapes.pointVolume[0]) v = 1.0f;
    h.e->shapes.quad[0][0] = 150;
    h.e->shapes.quad[0][3] = 150;
    h.e->shapes.quad[0][6] = 150;
    h.run (h.frames (0.4));
    h.pool.publish (0, makeBuffer (h.frames (0.3), SR, [] (int i) { return 0.5f * (float) std::sin (i * 0.05); }));
    h.run (h.frames (8.0));
    finite = true;
    for (float v : h.L) finite = finite && std::isfinite (v);
    const float after = h.peak ((size_t) h.frames (7.5), h.L.size());
    check (finite && after > 0.05f && after <= 1.0001f, "a sound with values of 1e30: finite, and a normal one sounds after it (" + std::to_string (after) + ")");

    Rig z;
    z.e->prepare (0.0);
    z.run (1000);
    check (z.peak (0, z.L.size()) == 0.0f && near (z.e->sampleRate(), 44100, 1e-9), "prepare with 0 Hz");
}

void testRateChange()
{
    SamplerRig r;
    r.prepareBuffers();
    r.p.sampling = true;
    r.run ((int) SR / 4);
    check (r.e->status.recSlot.load() == 0 && r.e->prepare (SR * 2), "another sample rate cuts the slot being recorded, and says so");
    check (r.firstFrame (0) == -1 && r.e->status.recSlot.load() == -1, "the cut slot goes to no shape");
    r.pool.ensureBlanks (ShellEngine::slotSamples (2, 120, SR * 2), SR * 2);
    r.run ((int) SR * 2);
    check (r.e->status.placed[0].load() == 0 && r.e->status.samplerState.load() == (int) SamplerState::Idle, "sampling waits, it does not record over the slots");
    r.p.sampling = false;
    r.run (512);
    r.p.sampling = true;
    r.run ((int) SR * 4);   // the next beat and one second, at twice the rate
    check (r.e->status.placed[0].load() == 1, "switched off and on, it samples again");
    check (! r.e->prepare (SR * 2), "the same rate again is not a cut");
}

void testStress()
{
    Rig r;
    for (int n = 0; n < NUM_SHAPES; ++n)
    {
        r.shape (n, (float) n / 7.0f, 1.0f, makeBuffer (r.frames (0.1 + 0.05 * n), SR * (n % 2 ? 0.5 : 1.0),
                                                       [n] (int i) { return 0.9f * (float) std::sin (i * 0.01 * (n + 1)); }));
        const float q[8] = { 199, 199, 0, 199, 0, 0, 199, 0 };   // every vertex at the opposite corner: the strongest effects
        setPoints (r, n, q);
    }
    r.run (r.frames (3.0));
    bool finite = true;
    for (float v : r.L) finite = finite && std::isfinite (v);
    check (finite && r.peak (0, r.L.size()) < 100.0f, "strongest effects on all eight: finite and bounded");
}

} // namespace

int main (int argc, char** argv)
{
    if (argc > 1) SR = std::atof (argv[1]);
    if (SR <= 0) SR = 44100.0;
    testHelpers();
    testStoppedSilent();
    testDryUnityAndGain();
    testPitchAndReverse();
    testMirror();
    testRegionLoop();
    testLoopSeamless();
    testLoopLength();
    testLoopClick();
    testLoopKnock();
    testDetune();
    testFill();
    testHue();
    testRotation();
    testCopies();
    testSpread();
    testPitchLabels();
    testSamplingGain();
    testBlockSizeIndependence();
    testSampler();
    testOverdub();
    testUndo();
    testVoicesOnce();
    testVoicesMirror();
    testVoicesMoving();
    testVoicesRegion();
    testChance();
    testLoopsInTime();
    testHostSync();
    testSamplingFollowsTempo();
    testPaths();
    testAliasing();
    testScope();
    testPool();
    testNoAllocation();
    testLimiter();
    testNotANumber();
    testRateChange();
    testStress();
    std::printf ("%s: %d checks, %d failures (%.0f Hz)\n", failures ? "FAILED" : "OK", checks, failures, SR);
    return failures ? 1 : 0;
}
