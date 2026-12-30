// What a recorded sound would go on like past its two ends. SPDX-License-Identifier: GPL-3.0-or-later
//
// A loop that keeps its exact length crosses its end with its beginning after the loop point, over samples that come after the end; at the end of
// the sound there are none. Read back from there, as in a mirror, the wave folds: a low tone gives a knock, however long the crossfade is. Here the
// sound goes on with its own last period, the one that is most like what comes before the end, again and again; the little step
// where it joins is spread over 2 ms.
//
// And a tone that does not fit the loop a whole number of times is cut in the middle of a wave: in the crossfade the two nearly cancel, and that knocks
// too. stretch() says how much more (or less) of the sound a pass has to read so that the end meets the beginning in step; read that much faster (or
// slower), the pass lasts the same. A few cents at most, and nothing when the two are not alike (a rhythm).
//
// No JUCE and no other file of the app; nothing is allocated. make() once the sound is complete (some 0.1 ms), sample() from then on.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace ixi
{
class LoopEnds
{
public:
    void clear() noexcept { *this = {}; }

    void make (const float* L, const float* R, int len, double sampleRate) noexcept
    {
        before = find (L, R, len, sampleRate, false);
        after = find (L, R, len, sampleRate, true);
    }

    /** The sample at k, under 0 or from len on. */
    void sample (const float* L, const float* R, int len, int k, float& l, float& r) const noexcept
    {
        const bool end = k >= len;
        const Side& s = end ? after : before;
        const int past = end ? k - len + 1 : -k;   // 1: the first one outside
        if (s.period <= 0 || s.period >= len)      // too short, or make() has not run: as in a mirror
        {
            if (len < 1) { l = r = 0; return; }
            const int turn = std::max (1, 2 * (len - 1));
            int m = past % turn;
            if (m >= len) m = turn - m;
            const int i = end ? len - 1 - m : m;
            l = L[i];
            r = R[i];
            return;
        }
        const int j = (past - 1) % s.period + 1, i = end ? len - 1 - (s.period - j) : s.period - j;
        const float w = std::max (0.0f, 1.0f - (float) j / (float) s.join);
        l = L[i] + s.stepL * w;
        r = R[i] + s.stepR * w;
    }

    static constexpr double MOST = 0.015;   // of the loop: 26 cents

    /** Samples to add to a pass over from..to - 1 (reverse: it goes from the end to the beginning). Some 0.05 ms. */
    int stretch (const float* L, const float* R, int len, int from, int to, bool reverse, double sampleRate) const noexcept
    {
        const int most = std::min ((int) (0.5 * LONGEST_S * sampleRate), (int) (MOST * (to - from))), width = std::min ((int) (LONGEST_S * sampleRate), (to - from) / 2);
        if (most < 1 || width < 64) return 0;
        // where it has to go past the end of the sound, only if that end is a wave: a slope has nothing to be in step with
        if (reverse ? from - most - width < 0 && ! before.wave : to + most + width > len && ! after.wave) return 0;
        auto at = [&] (int k)
        {
            if (k >= 0 && k < len) return L[k] + R[k];
            float l, r;
            sample (L, R, len, k, l, r);
            return l + r;
        };
        auto first = [&] (int i) { return at (reverse ? to - i : from + i); };
        auto next = [&] (int i) { return at (reverse ? from - i : to + i); };

        const int step = std::max (1, std::max ((int) (sampleRate / 6000.0), (width + 2 * most) / COARSE + 1));
        const int side = most / step, w = width / step;
        std::array<float, (size_t) COARSE> a {}, b {};
        for (int i = 0; i < w; ++i) for (int k = 0; k < step; ++k) a[(size_t) i] += first (i * step + k);
        for (int i = 0; i < w + 2 * side; ++i) for (int k = 0; k < step; ++k) b[(size_t) i] += next ((i - side) * step + k);
        auto alike = [] (int count, int stride, auto&& x, auto&& y)
        {
            // without their mean: a constant is not a wave
            double xy = 0, xx = 0, yy = 0, mx = 0, my = 0, n = 0;
            for (int i = 0; i < count; i += stride) { const double u = x (i), v = y (i); xy += u * v; xx += u * u; yy += v * v; mx += u; my += v; ++n; }
            xy -= mx * my / n;
            xx -= mx * mx / n;
            yy -= my * my / n;
            const double floor = 1.0e-10 * n;   // silence is like nothing
            return xx > floor && yy > floor ? (float) (xy / std::sqrt (xx * yy)) : 0.0f;
        };
        float top = 0;
        int found = 0;
        for (int d = -side; d <= side; ++d)
        {
            // of several as good, the shortest way
            const float c = alike (w, 1, [&] (int i) { return a[(size_t) i]; }, [&] (int i) { return b[(size_t) (i + side + d)]; }) - 0.05f * (float) std::abs (d) / (float) (side + 1);
            if (c > top) { top = c; found = d; }
        }
        if (top < 0.6f || found == 0) return 0;
        if (alike (w, 1, [&] (int i) { return a[(size_t) i]; }, [&] (int i) { return b[(size_t) (i + side)]; }) > top - 0.05f) return 0;   // as good as it is
        const int rough = found * step;
        top = -2;
        for (int d = std::max (-most, rough - step); d <= std::min (most, rough + step); ++d)
            if (const float c = alike (width, std::max (1, (int) (sampleRate / 11000.0)), first, [&] (int i) { return next (i + d); }); c > top) { top = c; found = d; }
        return found;
    }

private:
    struct Side { int period = 0, join = 1; float stepL = 0, stepR = 0; bool wave = false; };   // wave: it goes up and down with that period
    Side before, after;

    static constexpr double SHORTEST_S = 0.002, LONGEST_S = 0.03;   // of the period, and what is compared
    static constexpr int COARSE = 400;

    static Side find (const float* L, const float* R, int len, double sampleRate, bool end) noexcept
    {
        // i samples in from the end (or from the beginning), both channels
        auto at = [&] (int i) { const int k = end ? len - 1 - i : i; return L[k] + R[k]; };
        const int lo = std::max (8, (int) (SHORTEST_S * sampleRate)), hi = std::min ((int) (LONGEST_S * sampleRate), len / 2), width = hi;
        if (hi < 2 * lo) return {};

        // first with averages of a few samples, then every period round the best one
        const int step = std::max (1, std::max ((int) (sampleRate / 6000.0), (hi + width) / COARSE + 1));
        std::array<float, (size_t) COARSE> mean {};
        const int n = std::min (COARSE, (hi + width) / step);
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < step; ++k) mean[(size_t) i] += at (i * step + k);
            mean[(size_t) i] /= (float) step;
        }
        float top = 0, bottom = 0;
        auto best = [&top, &bottom] (int from, int to, int count, auto&& value, int stride)
        {
            top = -2.0f;
            bottom = 2.0f;
            int found = from;
            for (int p = from; p <= to; ++p)
            {
                float ab = 0, aa = 1.0e-9f, bb = 1.0e-9f;
                for (int i = 0; i < count; i += stride)
                {
                    const float a = value (i), b = value (i + p);
                    ab += a * b;
                    aa += a * a;
                    bb += b * b;
                }
                const float c = ab / std::sqrt (aa * bb);
                bottom = std::min (bottom, c);
                if (c > top) { top = c; found = p; }
            }
            return found;
        };
        const int w = width / step;
        const int rough = step * best ((lo + step - 1) / step, std::max ((lo + step - 1) / step, n - w - 1), w, [&] (int i) { return mean[(size_t) i]; }, 1);
        Side s;
        s.wave = top > 0.6f && bottom < 0.5f;
        s.period = best (std::max (lo, rough - step), std::min (hi, rough + step), std::min (width, len - 1 - hi), at, std::max (1, (int) (sampleRate / 11000.0)));
        s.join = std::min (s.period, lo);
        const int a = end ? len - 1 : 0, b = end ? len - 1 - s.period : s.period;
        s.stepL = L[a] - L[b];
        s.stepR = R[a] - R[b];
        return s;
    }
};
}
