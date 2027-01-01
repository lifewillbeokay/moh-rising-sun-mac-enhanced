// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PropShape.hpp"

namespace enhanced::props {
using play::Memory;
namespace abi = layout::world;
using abi::Box;
using abi::StaticObject;

namespace detail {
template <class Point> bool intersects(Memory m, unsigned box, Point from, Point to, float radius, unsigned obj = 0) {
    shape::Frame frame;
    if (!frame.load(m, box, {from.x, from.y, from.z}, {to.x, to.y, to.z}))
        return false;
    // Reject distant props before walking any mesh or script records. A
    // sweep starting inside the outer box may approach a solid piece even
    // as it moves toward a clear outer face. Apply escape per piece only.
    for (const auto &a : frame.axes) {
        const float end = a.start + a.step;
        if (std::min(a.start, end) >= a.half + radius || std::max(a.start, end) <= -a.half - radius)
            return false;
    }
    const auto pieces = shape::parts(model(m, obj, box));
    if (!frame.matches(pieces))
        return shape::test(frame, {-100, -100, -100, 100, 100, 100}, radius, nullptr);
    return std::any_of(pieces.first, pieces.first + pieces.count, [&](shape::Piece piece) {
        return shape::test(frame, piece, radius, nullptr);
    });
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
            detail::intersects(m, box, from, to, radius, obj))
            return true;
    }
    return false;
}
} // namespace enhanced::props
