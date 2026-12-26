// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglSkin.hpp"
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
inline bool inView(const Matrix &v, const Projection &lens, float x, float y, float z) {
    auto row = [&](int i) { return v[i]*x + v[i+1]*y + v[i+2]*z + v[i+3]; };
    // Conservative radius about the soldier origin, in world units.
    const float d = -row(8);
    if (!(d > -3 && std::isfinite(d)))
        return false;
    auto inside = [&](float value, float scale, float offset) {
        return std::isfinite(scale) && std::isfinite(offset) &&
               std::abs(scale*value - offset*d) <= d + 3*(1 + std::abs(scale) + std::abs(offset));
    };
    return inside(row(0), lens[0], lens[1]) && inside(row(4), lens[2], lens[3]);
}
} // namespace enhanced::eagl::frozen
