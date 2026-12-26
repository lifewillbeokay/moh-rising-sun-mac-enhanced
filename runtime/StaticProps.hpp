// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include "WorldLayout.hpp"

namespace enhanced::props {
using play::Memory;
namespace abi = layout::world;
using abi::Box;
using abi::StaticObject;

namespace detail {
// Transform the swept sphere into the box's frame. Each interval between
// face crossings has a fixed set of outside axes, so squared distance is
// quadratic. Testing the minimum per interval preserves rounded corners.
template <class Point> bool intersects(Memory m, unsigned box, Point from, Point to, float radius) {
    struct Axis {
        float x, y, z, half, start, step;
        float dot(float a, float b, float c) const { return x * a + y * b + z * c; }
        float offset(float t) const {
            const float p = start + step * t;
            return p - std::clamp(p, -half, half);
        }
    } axes[3];
    const float x = m.number(box + offsetof(Box, center.x));
    const float y = m.number(box + offsetof(Box, center.y));
    const float z = m.number(box + offsetof(Box, center.z));
    float cuts[8] = {0, 1};
    unsigned count = 2;
    float face = -INFINITY;
    for (unsigned i = 0; i < 3; ++i) {
        auto &a = axes[i];
        const unsigned addr = box + offsetof(Box, axes) + sizeof(abi::Row) * i;
        a = {m.number(addr + offsetof(abi::Row, x)), m.number(addr + offsetof(abi::Row, y)),
             m.number(addr + offsetof(abi::Row, z)), m.number(box + offsetof(Box, half) + i * sizeof(float)), 0, 0};
        if (!(std::abs(a.dot(a.x, a.y, a.z) - 1) < .001f && a.half > 0 && std::isfinite(a.half)))
            return false;
        for (unsigned j = 0; j < i; ++j)
            if (std::abs(a.dot(axes[j].x, axes[j].y, axes[j].z)) > .001f)
                return false;
        a.start = a.dot(from.x - x, from.y - y, from.z - z);
        const float end = a.dot(to.x - x, to.y - y, to.z - z);
        a.step = end - a.start;
        if (!std::isfinite(a.step) || std::min(a.start, end) >= a.half + radius ||
            std::max(a.start, end) <= -a.half - radius)
            return false;
        face = std::max(face, std::abs(a.start) - a.half);
        if (a.step != 0)
            for (float plane : {-a.half, a.half}) {
                const float t = (plane - a.start) / a.step;
                if (t > 0 && t < 1)
                    cuts[count++] = t;
            }
    }

    // A center already inside may escape toward a nearest face, never
    // through the far side. A stationary test still rejects embedded cover.
    if (face <= 0) {
        for (auto &a : axes)
            if (std::abs(a.start) - a.half == face &&
                (a.start == 0 ? a.step != 0 : a.start * a.step > 0))
                return false;
        return true;
    }
    auto distance2 = [&](float t) {
        float result = 0;
        for (const auto &a : axes) {
            const float d = a.offset(t);
            result += d * d;
        }
        return result;
    };
    // Outside, distance is convex. Allow movement away from an initial
    // overlap only when it does not get any deeper first.
    std::sort(cuts, cuts + count);
    const float start = distance2(0);
    float closest = start;
    for (unsigned i = 1; i < count; ++i) {
        const float low = cuts[i - 1], high = cuts[i], mid = (low + high) * .5f;
        float slope = 0, speed2 = 0;
        for (const auto &a : axes)
            if (const float d = a.offset(mid)) {
                slope += d * a.step;
                speed2 += a.step * a.step;
            }
        const float t = speed2 > 0 ? std::clamp(mid - slope / speed2, low, high) : mid;
        closest = std::min(closest, distance2(t));
    }
    return closest + 1e-7f < radius * radius &&
           (closest + 1e-7f < start || distance2(1) <= start + 1e-7f);
}
} // namespace detail

// GR8E69 rev 0. Only ordinary static ID 0 objects with a live world box.
// Keep attachables, scripted volumes, pickups with trigger IDs and disabled
// objects out of this filter. Bound traversal if the scene is changing.
template <class Point> bool blocked(Memory m, Point from, Point to, float radius) {
    if (!m.ram || !(radius > 0 && radius <= 1))
        return false;
    auto obj = m.word(abi::FirstStaticSlot); // g_scene.firstStaticObject
    for (unsigned n = 0; n < 256 && Memory::contains(obj, abi::PropExtent);
         ++n, obj = m.word(obj + offsetof(StaticObject, nextStatic))) {
        if (m.word(obj + offsetof(StaticObject, table)) != 0x802e4920 ||
            m.word(obj + offsetof(StaticObject, collisionId)) != 0)
            continue;
        const unsigned box = m.word(obj + offsetof(StaticObject, worldVolume0));
        if (Memory::contains(box, sizeof(Box)) && m.word(box + offsetof(Box, table)) == 0x802e95d0 &&
            detail::intersects(m, box, from, to, radius))
            return true;
    }
    return false;
}
} // namespace enhanced::props
