// Runs a function that bends the wave (a saturation) at four times the sample rate. SPDX-License-Identifier: GPL-3.0-or-later
//
// Bending a wave adds harmonics; the ones over half the sample rate fold back as tones that are not in the sound. At four times the rate there is
// room for them, and the filters take them out on the way back. The filters are half-band pairs of all-pass chains (elliptic, about -99 dB
// for the first and -58 dB for the second, which has far less to do): cheap, and only some 4.5 samples late.
//
// No JUCE and no other file of the app. One per channel, or one for both with a type of two (dsp/Stereo.h); nothing is allocated.
#pragma once

namespace ixi
{
/** Sample: a float, or a type with its arithmetic (two channels at once). */
template <class Sample>
class OversamplerOf
{
public:
    void clear() noexcept { *this = {}; }

    template <class Function>
    Sample process (Sample x, Function&& bend) noexcept
    {
        Sample a[2], b[2], c[2];
        up1.run (x, x, a[0], a[1]);
        for (int i = 0; i < 2; ++i)
        {
            up2.run (a[i], a[i], c[0], c[1]);
            c[0] = bend (c[0]);
            c[1] = bend (c[1]);
            Sample even, odd;
            down2.run (c[1], c[0], even, odd);
            b[i] = Sample (0.5f) * (even + odd);
        }
        Sample even, odd;
        down1.run (b[1], b[0], even, odd);
        return Sample (0.5f) * (even + odd);
    }

private:
    /** Two chains of all-pass filters: the even coefficients on one input, the odd ones on the other. */
    template <int N, const float (&C)[N]>
    struct HalfBand
    {
        Sample x[N] {}, y[N] {};
        void run (Sample inEven, Sample inOdd, Sample& even, Sample& odd) noexcept
        {
            for (int k = 0; k < N; ++k)
            {
                Sample& in = k % 2 == 0 ? inEven : inOdd;
                const Sample out = (in - y[k]) * Sample (C[k]) + x[k];
                x[k] = in;
                y[k] = out;
                in = out;
            }
            even = inEven;
            odd = inOdd;
        }
    };
    static constexpr float SHARP[8] = { 0.0406334609f, 0.150505129f, 0.300757056f, 0.460774505f, 0.6095243149f, 0.7385038411f, 0.8492238104f, 0.9497427837f };
    static constexpr float LOOSE[3] = { 0.1144749427f, 0.3978366881f, 0.7699431512f };

    HalfBand<8, SHARP> up1, down1;
    HalfBand<3, LOOSE> up2, down2;
};
using Oversampler = OversamplerOf<float>;
}
