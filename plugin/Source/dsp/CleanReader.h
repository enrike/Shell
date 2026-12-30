// Reads a recorded sound faster than it was recorded, without aliasing. SPDX-License-Identifier: GPL-3.0-or-later
//
// Played r times faster, what was over 1 / r of the spectrum no longer fits: it folds back as tones that are not in the sound. Here each output
// sample is an average of the samples around the position, weighted by a windowed sinc (Kaiser, about -60 dB) whose cutoff goes down as the
// rate goes up. Up to a rate of 1 nothing folds, and the caller's own interpolation is the right one: mix() says how much of each.
//
// No JUCE and no other file of the app. The constructor fills a table: not on the audio thread.
#pragma once
#include <array>
#include <algorithm>
#include <cmath>

namespace ixi
{
class CleanReader
{
public:
    static constexpr double MAX_RATE = 12.0;   // over it the cutoff goes down no more (the cost grows with the rate)

    CleanReader()
    {
        for (int i = 0; i <= ZEROS * STEPS; ++i)
        {
            const double x = (double) i / STEPS, r = x / ZEROS, a = 3.141592653589793 * x;
            table[(size_t) i] = (float) ((i == 0 ? 1.0 : std::sin (a) / a) * bessel (BETA * std::sqrt (std::max (0.0, 1.0 - r * r))) / bessel (BETA));
        }
        for (int i = 0; i < ZEROS * STEPS; ++i) slope[(size_t) i] = table[(size_t) i + 1] - table[(size_t) i];
    }

    /** 0: the plain interpolation; 1: this one. In between from a rate of 1 to 1.1, so that a glide has no step. */
    static float mix (double rate) noexcept { return (float) std::clamp ((std::abs (rate) - 1.0) * 10.0, 0.0, 1.0); }

    /** Both channels at a position. `outside (k)` gives the index to read for a k that is not in 0..len - 1. */
    template <class Outside>
    void read (const float* L, const float* R, int len, double pos, double rate, float& l, float& r, Outside&& outside) const noexcept
    {
        const double step = CUTOFF / std::clamp (std::abs (rate), 1.0, MAX_RATE);   // zero crossings per sample
        const int i = (int) std::floor (pos);
        const float t = (float) (pos - i), inc = (float) (step * STEPS), end = (float) (ZEROS * STEPS);
        const int before = (int) std::ceil (end / inc - t), after = (int) std::ceil (end / inc - (1.0f - t));   // how many on each side
        float sumL = 0, sumR = 0, sum = 0;
        const bool inside = i - before >= 0 && i + 1 + after < len;
        auto side = [&] (int count, float from, int first, int dir)
        {
            for (int n = 0; n < count; ++n)
            {
                const float u = (from + (float) n) * inc;
                const int j = std::min ((int) u, ZEROS * STEPS - 1);
                const float w = table[(size_t) j] + (u - (float) j) * slope[(size_t) j];
                const int k = inside ? first + dir * n : at (first + dir * n, len, outside);
                sumL += w * L[k];
                sumR += w * R[k];
                sum += w;
            }
        };
        side (before, t, i, -1);
        side (after, 1.0f - t, i + 1, 1);
        l = sumL / sum;
        r = sumR / sum;
    }

private:
    static constexpr int ZEROS = 12, STEPS = 256;
    static constexpr double CUTOFF = 0.9, BETA = 5.65;

    template <class Outside>
    static int at (int k, int len, Outside& outside) noexcept { return k >= 0 && k < len ? k : outside (k); }

    static double bessel (double x)   // I0
    {
        double sum = 1, term = 1;
        for (int k = 1; k < 40; ++k) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; }
        return sum;
    }

    std::array<float, (size_t) (ZEROS * STEPS + 1)> table {};
    std::array<float, (size_t) (ZEROS * STEPS)> slope {};
};
}
