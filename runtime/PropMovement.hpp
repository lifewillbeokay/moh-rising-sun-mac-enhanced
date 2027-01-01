// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PropContact.hpp"
#include "PropShape.hpp"
#include "Scoring.hpp"

namespace enhanced::props {
// CCollision::Test, immediately after the contact-producing virtual call.
// The game's broad phase, contact allocation and subsequent cleanup still run.
inline constexpr unsigned MovementCheck = contact::Tested;
struct MovementCounters {
    unsigned clear = 0, contact = 0;
};
inline MovementCounters movementCounters;

namespace movement {
using play::Memory;
using layout::ai::SoldierObject;
using layout::player::MatrixRow;
using contact::Pair;
using contact::Surface;
struct Capsule {
    layout::ai::Sphere lower;
    MatrixRow end, direction;
};
struct Player {
    std::byte prefix[0x1d0];
    Capsule capsule;
};
static_assert(offsetof(Player, capsule.end) == 0x1f0 && sizeof(Capsule) == 64);

// Only the stack pair in CScene::DetectSlowCollisions. Both dispatch orders
// leave the static object first, but r28/r30 retain the original volumes.
template <class Guest> void refine(Guest &cpu, const contact::Hit &original) {
    Memory m{cpu.ram};
    const auto [pair, object, box, actor, hit] = original;
    const auto flags = m.word(pair + offsetof(Pair, flags));
    const bool player = actor && actor == m.player();
    unsigned volume;
    if (player) {
        if (m.word(actor) != 0x802e4d28 || !Memory::contains(actor, sizeof(Player)))
            return;
        volume = actor + offsetof(Player, capsule);
    } else {
        // Ordinary standing soldier contacts use world1. The larger world2
        // is used against the player, never for these class 0 obstacles.
        if (scoring::soldierSlot(m, actor) >= 64 || m.word(actor) != 0x802e5498)
            return;
        volume = actor + offsetof(SoldierObject, world1);
    }
    const bool reversed = cpu.gpr[28] == volume;
    const unsigned expected = (player ? 0u : 0x10000000u) | (reversed ? 0x08000000u : 0x04000000u);
    if ((flags & 0xfc000000u) != expected || cpu.gpr[28] != (reversed ? volume : box) ||
        cpu.gpr[30] != (reversed ? box : volume) || m.word(volume) != (player ? 0x802e9940u : 0x802e9520u))
        return;

    // CCollision::Test temporarily inflates the actor radius. Retain that
    // margin and add it back to separation exactly as AddContact does.
    const float padding = m.number(pair + offsetof(Pair, separationOffset));
    const float radius = m.number(volume + offsetof(layout::ai::Sphere, radius));
    if (!(padding >= 0 && padding < radius && radius <= 1 && padding == m.number(0x802c4d48)))
        return;
    const auto a = geometry::point(m, volume + offsetof(layout::ai::Sphere, center));
    const auto b = player ? geometry::point(m, volume + offsetof(Capsule, end)) : a;
    if (player) {
        // The guest computes the endpoint from the start and direction.
        // Keep its original result if the capsule is mid-update.
        const auto d = geometry::point(m, volume + offsetof(Capsule, direction));
        if (!(std::abs(b.x - a.x - d.x) < .0001f && std::abs(b.y - a.y - d.y) < .0001f &&
              std::abs(b.z - a.z - d.z) < .0001f))
            return;
    }
    const auto result = capsule(m, object, box, a, b, radius);
    if (std::holds_alternative<UseOriginal>(result))
        return;
    if (std::holds_alternative<Clear>(result)) {
        // Skip the scene's PushBack. The caller still owns the original
        // contact and will return it to the pool when destroying the pair.
        original.clear(cpu);
        ++movementCounters.clear;
        return;
    }

    const auto &refined = std::get<Contact>(result);
    auto point = refined.point;
    const auto normal = refined.normal;
    // Box vs sphere reports the point on the obstacle. Box vs capsule
    // reports the point on the temporarily inflated capsule instead.
    if (player) {
        point.x -= normal.x * refined.depth;
        point.y -= normal.y * refined.depth;
        point.z -= normal.z * refined.depth;
    }
    if (!(refined.depth > 0 && std::isfinite(refined.depth) &&
          std::abs(geometry::dot(normal, normal) - 1.f) < .004f &&
          std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z)))
        return;
    auto put = [&](unsigned at, Point3 p) {
        m.put(at, p.x);
        m.put(at + 4, p.y);
        m.put(at + 8, p.z);
    };
    put(hit + offsetof(Surface, normal), normal);
    put(hit + offsetof(Surface, point), point);
    m.put(hit + offsetof(Surface, separation), padding - refined.depth);
    ++movementCounters.contact;
}
} // namespace movement

template <class Guest> void refineMovement(Guest &cpu) {
    if (auto hit = contact::read(cpu, contact::Pass::Slow))
        movement::refine(cpu, *hit);
}
} // namespace enhanced::props
