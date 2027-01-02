// WireSampler — a recorded movement with a few points to drag (Edit Paths). A recording has tens of points a second; the handles are the few that give the
// line its form. Moving one takes the line along up to the handles next to it, softly, so the gesture stays: it changes where it goes, not when.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dsp/ShellEngine.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace shell::pathedit
{
inline constexpr int MAX_HANDLES = 20;
inline constexpr float FINEST = 0.02f;   // of the field's height: how far from the line a turn has to go to get a handle
inline constexpr float CLOSED = 0.03f;    // the two ends as near as this are one place: they are moved together

/** The distance between two points of a path, in field heights. `aspect`: the field's width / height. */
inline float apart (const PathData& p, size_t a, size_t b, float aspect) { return std::hypot ((p.x[a] - p.x[b]) * aspect, p.y[a] - p.y[b]); }

inline bool closed (const PathData& p, float aspect) { return p.valid() && p.t.size() > 2 && apart (p, 0, p.t.size() - 1, aspect) < CLOSED; }

/** Which points of the path are its handles: the first and the last, and then the one that is farthest from the line through those there are, again and
    again, until what is left out is small or there are enough. In order. */
inline std::vector<int> handles (const PathData& p, float aspect)
{
    if (! p.valid()) return {};
    const int n = (int) p.t.size();
    if (n == 1) return { 0 };
    struct Part { int a, b, at; float far; };
    auto part = [&] (int a, int b)
    {
        Part out { a, b, -1, FINEST };
        const float ax = p.x[(size_t) a] * aspect, ay = p.y[(size_t) a], dx = p.x[(size_t) b] * aspect - ax, dy = p.y[(size_t) b] - ay, len2 = dx * dx + dy * dy;
        for (int i = a + 1; i < b; ++i)
        {
            const float px = p.x[(size_t) i] * aspect - ax, py = p.y[(size_t) i] - ay;
            const float u = len2 > 0 ? std::clamp ((px * dx + py * dy) / len2, 0.0f, 1.0f) : 0.0f;
            if (const float d = std::hypot (px - u * dx, py - u * dy); d > out.far) { out.far = d; out.at = i; }
        }
        return out;
    };
    std::vector<int> out { 0, n - 1 };
    std::vector<Part> parts { part (0, n - 1) };
    while ((int) out.size() < MAX_HANDLES)
    {
        const auto most = std::max_element (parts.begin(), parts.end(), [] (const Part& a, const Part& b) { return (a.at < 0 ? 0.0f : a.far) < (b.at < 0 ? 0.0f : b.far); });
        if (most->at < 0) break;
        const Part was = *most;
        out.push_back (was.at);
        *most = part (was.a, was.at);
        parts.push_back (part (was.at, was.b));
    }
    std::sort (out.begin(), out.end());
    return out;
}

/** The path with handle `which` moved by dx, dy (normalised). */
inline PathData moved (const PathData& p, const std::vector<int>& points, int which, float dx, float dy, float aspect)
{
    PathData out = p;
    const int last = (int) points.size() - 1;
    if (which < 0 || which > last) return out;
    std::vector<float> weight (p.t.size(), 0.0f);
    auto pull = [&] (int k)
    {
        const int c = points[(size_t) k];
        weight[(size_t) c] = 1.0f;
        for (int side : { -1, 1 })
        {
            if (k + side < 0 || k + side > last) continue;
            // by the way along the line, not by the time: where the shape stood still the points stay together
            const int end = points[(size_t) (k + side)];
            float whole = 0, way = 0;
            for (int i = c; i != end; i += side) whole += apart (p, (size_t) i, (size_t) (i + side), aspect);
            for (int i = c + side; i != end; i += side)
            {
                way += apart (p, (size_t) (i - side), (size_t) i, aspect);
                const float u = whole > 0 ? way / whole : 1.0f;
                weight[(size_t) i] = std::max (weight[(size_t) i], 0.5f + 0.5f * std::cos (3.14159265f * u));
            }
        }
    };
    pull (which);
    if ((which == 0 || which == last) && closed (p, aspect)) pull (which == 0 ? last : 0);
    for (size_t i = 0; i < weight.size(); ++i)
    {
        out.x[i] = std::clamp (p.x[i] + dx * weight[i], 0.0f, 1.0f);
        out.y[i] = std::clamp (p.y[i] + dy * weight[i], 0.0f, 1.0f);
    }
    return out;
}
} // namespace shell::pathedit
