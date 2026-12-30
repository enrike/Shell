// What a recorded sound would go on like past its two ends. SPDX-License-Identifier: GPL-3.0-or-later
//
// A loop that keeps its exact length crosses its end with its beginning after the loop point, over samples that come after the end; at the end of
// the sound there are none. Read back from there, as in a mirror, the wave folds: a low tone gives a knock, however long the crossfade is. Here the
// sound goes on with its own last period, the one that is most like what comes before the end, again and again; the little step
// where it joins is spread over 2 ms.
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

private:
    struct Side { int period = 0, join = 1; float stepL = 0, stepR = 0; };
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
        auto best = [] (int from, int to, int count, auto&& value, int stride)
        {
            float top = -2.0f;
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
                if (c > top) { top = c; found = p; }
            }
            return found;
        };
        const int w = width / step;
        const int rough = step * best ((lo + step - 1) / step, std::max ((lo + step - 1) / step, n - w - 1), w, [&] (int i) { return mean[(size_t) i]; }, 1);
        Side s;
        s.period = best (std::max (lo, rough - step), std::min (hi, rough + step), std::min (width, len - 1 - hi), at, std::max (1, (int) (sampleRate / 11000.0)));
        s.join = std::min (s.period, lo);
        const int a = end ? len - 1 : 0, b = end ? len - 1 - s.period : s.period;
        s.stepL = L[a] - L[b];
        s.stepR = R[a] - R[b];
        return s;
    }
};
}
