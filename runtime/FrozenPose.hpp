// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglSkin.hpp"
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>

namespace enhanced::eagl::frozen {
// The actor shader consumes 3x4 transforms in eye space. Strip the view
// from each final joint, then apply the current camera for every replay.
inline Matrix inverse(const Matrix &v) {
    Matrix out{};
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 3; ++j) {
            out[i*4+j] = v[j*4+i];
            out[i*4+3] -= out[i*4+j] * v[j*4+3];
        }
    return out;
}
inline Matrix compose(const Matrix &v, const Matrix &m) {
    Matrix result{};
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 4; ++j) {
            float p = j == 3 ? v[i*4+3] : 0.f;
            for (unsigned k = 0; k < 3; ++k)
                p += v[i*4+k] * m[k*4+j];
            result[i*4+j] = p;
        }
    return result;
}
inline void transform(Skeleton &pose, const Matrix &v, unsigned slots) {
    if (slots > skin::Slots)
        return;
    for (unsigned i = 0; i < slots; ++i)
        pose.rows[i] = compose(v, pose.rows[i]);
    for (auto &light : pose.directions) {
        const auto original = light;
        for (unsigned j = 0; j < 3; ++j)
            light[j] = v[j*4]*original[0] + v[j*4+1]*original[1] + v[j*4+2]*original[2];
    }
}
inline bool settled(const Skeleton &a, const Skeleton &b, unsigned slots) {
    if (!slots || slots > skin::Slots)
        return false;
    for (unsigned i = 0; i < slots; ++i)
        for (unsigned j = 0; j < 12; ++j)
            if (!(std::abs(a.rows[i][j] - b.rows[i][j]) <= .02f))
                return false;
    return true;
}
inline constexpr unsigned Capacity = 32, DrawLimit = 16;
inline constexpr float Radius = 3.f;

// Use the world pass's actual projection, including its asymmetric offsets.
// Even a bad projection for a single frame must not authorize eviction.
inline bool validLens(const Projection &lens) {
    return lens[0] != 0 && lens[2] != 0 &&
           std::all_of(lens.begin(), lens.begin() + 4, [](float f) { return std::isfinite(f); });
}

struct Sight {
    float distance;
    bool visible;
};

inline Sight inspect(const Matrix &v, const Projection &lens, float x, float y, float z) {
    auto row = [&](int i) { return v[i]*x + v[i+1]*y + v[i+2]*z + v[i+3]; };
    const float u = row(0), w = row(4), d = -row(8);
    const float distance = std::sqrt(u*u + w*w + d*d);
    auto inside = [&](float value, float scale, float offset) {
        return std::abs(scale*value - offset*d) <= d + Radius*(1 + std::abs(scale) + std::abs(offset));
    };
    return {distance, std::isfinite(distance) && d > -Radius &&
                      inside(u, lens[0], lens[1]) && inside(w, lens[2], lens[3])};
}

// Entries stay in admission order. Only a confirmed handoff at capacity
// needs a victim. Among similarly distant copies, release the oldest.
using Sights = std::array<Sight, Capacity>;
inline unsigned victim(const Sights &stored, Sight incoming) {
    float farthest = incoming.visible ? 0.f : incoming.distance;
    for (auto s : stored)
        if (!s.visible)
            farthest = std::max(farthest, s.distance);
    for (unsigned i = 0; i < Capacity; ++i)
        if (!stored[i].visible && stored[i].distance >= farthest - Radius)
            return i;
    return Capacity; // Everything is in view, or the newcomer is farther away.
}

inline std::bitset<Capacity> nearest(const Sights &stored) {
    std::array<unsigned, Capacity> order;
    unsigned count = 0;
    for (unsigned i = 0; i < Capacity; ++i)
        if (stored[i].visible)
            order[count++] = i;
    if (count > DrawLimit) {
        std::partial_sort(order.begin(), order.begin() + DrawLimit, order.begin() + count,
                          [&](unsigned i, unsigned j) {
            const float a = stored[i].distance, b = stored[j].distance;
            return a == b ? i < j : a < b;
        });
        count = DrawLimit;
    }
    std::bitset<Capacity> selected;
    for (unsigned i = 0; i < count; ++i)
        selected.set(order[i]);
    return selected;
}
} // namespace enhanced::eagl::frozen
