// WireSampler — the two channels of a sample in one value, so that a filter does both in the time of one (SSE2, NEON, or plain floats elsewhere).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#if defined (__SSE2__) || defined (_M_X64)
 #include <emmintrin.h>
 #define SHELL_STEREO_SSE 1
#elif defined (__ARM_NEON) && defined (__aarch64__)
 #include <arm_neon.h>
 #define SHELL_STEREO_NEON 1
#endif
#include <algorithm>

namespace shell
{
struct Stereo
{
#if SHELL_STEREO_SSE
    __m128 v;
    Stereo() noexcept : v (_mm_setzero_ps()) {}
    Stereo (float both) noexcept : v (_mm_set1_ps (both)) {}
    Stereo (__m128 x) noexcept : v (x) {}
    Stereo (float l, float r) noexcept : v (_mm_setr_ps (l, r, 0.0f, 0.0f)) {}
    float left() const noexcept { return _mm_cvtss_f32 (v); }
    float right() const noexcept { return _mm_cvtss_f32 (_mm_shuffle_ps (v, v, 1)); }
    friend Stereo operator+ (Stereo a, Stereo b) noexcept { return _mm_add_ps (a.v, b.v); }
    friend Stereo operator- (Stereo a, Stereo b) noexcept { return _mm_sub_ps (a.v, b.v); }
    friend Stereo operator* (Stereo a, Stereo b) noexcept { return _mm_mul_ps (a.v, b.v); }
    friend Stereo operator/ (Stereo a, Stereo b) noexcept { return _mm_div_ps (a.v, b.v); }
    Stereo limited (float most) const noexcept { return _mm_max_ps (_mm_set1_ps (-most), _mm_min_ps (_mm_set1_ps (most), v)); }
#elif SHELL_STEREO_NEON
    float32x2_t v;
    Stereo() noexcept : v (vdup_n_f32 (0.0f)) {}
    Stereo (float both) noexcept : v (vdup_n_f32 (both)) {}
    Stereo (float32x2_t x) noexcept : v (x) {}
    Stereo (float l, float r) noexcept : v (vset_lane_f32 (r, vdup_n_f32 (l), 1)) {}
    float left() const noexcept { return vget_lane_f32 (v, 0); }
    float right() const noexcept { return vget_lane_f32 (v, 1); }
    friend Stereo operator+ (Stereo a, Stereo b) noexcept { return vadd_f32 (a.v, b.v); }
    friend Stereo operator- (Stereo a, Stereo b) noexcept { return vsub_f32 (a.v, b.v); }
    friend Stereo operator* (Stereo a, Stereo b) noexcept { return vmul_f32 (a.v, b.v); }
    friend Stereo operator/ (Stereo a, Stereo b) noexcept { return vdiv_f32 (a.v, b.v); }
    Stereo limited (float most) const noexcept { return vmax_f32 (vdup_n_f32 (-most), vmin_f32 (vdup_n_f32 (most), v)); }
#else
    float l = 0, r = 0;
    Stereo() noexcept = default;
    Stereo (float both) noexcept : l (both), r (both) {}
    Stereo (float a, float b) noexcept : l (a), r (b) {}
    float left() const noexcept { return l; }
    float right() const noexcept { return r; }
    friend Stereo operator+ (Stereo a, Stereo b) noexcept { return { a.l + b.l, a.r + b.r }; }
    friend Stereo operator- (Stereo a, Stereo b) noexcept { return { a.l - b.l, a.r - b.r }; }
    friend Stereo operator* (Stereo a, Stereo b) noexcept { return { a.l * b.l, a.r * b.r }; }
    friend Stereo operator/ (Stereo a, Stereo b) noexcept { return { a.l / b.l, a.r / b.r }; }
    Stereo limited (float most) const noexcept { return { std::clamp (l, -most, most), std::clamp (r, -most, most) }; }
#endif
};

/** tanh to within 0.0001: a fraction of the time of the library's, that the drive calls eight times a sample and voice. */
inline Stereo quickTanh (Stereo x) noexcept
{
    x = x.limited (4.97f);   // where the fraction reaches 1
    const Stereo q = x * x;
    return x * (Stereo (135135.0f) + q * (Stereo (17325.0f) + q * (Stereo (378.0f) + q)))
             / (Stereo (135135.0f) + q * (Stereo (62370.0f) + q * (Stereo (3150.0f) + q * Stereo (28.0f))));
}
}
