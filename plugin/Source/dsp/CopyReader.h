// WireSampler — reads the copies of a loop (the Copies mode) faster than recorded without much aliasing, for a fifth of what CleanReader.h costs: there can be
// 32 of them, under the loops themselves. A shorter windowed sinc (some -50 dB), with its table read at the nearest step. No JUCE; the constructor fills the table.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace shell
{
class CopyReader
{
public:
    static constexpr double MAX_RATE = 12.0;   // as CleanReader.h

    CopyReader()
    {
        for (int i = 0; i <= SIZE; ++i)
        {
            const double x = (double) i / STEPS, a = 3.141592653589793 * x, w = 3.141592653589793 * x / ZEROS;
            table[(size_t) i] = (float) ((i == 0 ? 1.0 : std::sin (a) / a) * (0.42 + 0.5 * std::cos (w) + 0.08 * std::cos (2.0 * w)));
        }
    }

    /** `outside (k, l, r)`: the samples for a k that is not in 0..len - 1. */
    template <class Outside>
    void read (const float* L, const float* R, int len, double pos, double rate, float& l, float& r, Outside&& outside) const noexcept
    {
        const float inc = (float) (CUTOFF / std::clamp (std::abs (rate), 1.0, MAX_RATE) * STEPS);
        const int i = (int) std::floor (pos), wide = (int) ((float) SIZE / inc);
        const float t = (float) (pos - i);
        const int from = i - wide + 1, n = 2 * wide;
        float sumL = 0, sumR = 0, sum = 0;
        if (from >= 0 && from + n <= len)
        {
            // the two sides at once, from the middle out
            const float *aL = L + i, *aR = R + i, *bL = aL + 1, *bR = aR + 1;
            const float ua = t * inc + 0.5f, ub = (1.0f - t) * inc + 0.5f;
            for (int k = 0; k < wide; ++k)
            {
                const float go = (float) k * inc;
                const float wa = table[(size_t) (int) (ua + go)], wb = table[(size_t) (int) (ub + go)];
                sumL += wa * aL[-k] + wb * bL[k];
                sumR += wa * aR[-k] + wb * bR[k];
                sum += wa + wb;
            }
        }
        else
            for (int k = 0; k < n; ++k)
            {
                const int at = from + k;
                const float w = table[(size_t) (int) (std::abs ((float) (at - i) - t) * inc + 0.5f)];
                float x, y;
                if (at >= 0 && at < len) { x = L[at]; y = R[at]; }
                else outside (at, x, y);
                sumL += w * x;
                sumR += w * y;
                sum += w;
            }
        l = sumL / sum;
        r = sumR / sum;
    }

private:
    static constexpr int ZEROS = 4, STEPS = 512, SIZE = ZEROS * STEPS;
    static constexpr double CUTOFF = 0.8;
    std::array<float, (size_t) SIZE + 2> table {};   // the last ones are 0: the rounding can go one over
};
}
