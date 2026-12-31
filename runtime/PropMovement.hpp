// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PropContact.hpp"
#include "PropShape.hpp"
#include "Scoring.hpp"

namespace enhanced::props {
// CCollision::Test, immediately after the contact-producing virtual call.
// The game's broad phase, contact allocation and subsequent cleanup still run.
inline constexpr unsigned MovementCheck = 0x8013429c;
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
using contact::TestFrame;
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
template <class Guest> void refine(Guest &cpu, Memory m) {
    const unsigned sp = cpu.gpr[1], pair = cpu.gpr[31];
    if (!Memory::contains(sp, sizeof(TestFrame)) || pair != sp + offsetof(TestFrame, pair) ||
        cpu.gpr[27] != pair || m.word(sp + offsetof(TestFrame, savedLR)) != 0x8014ab00 ||
        m.word(pair + offsetof(Pair, result)) != 2 || m.word(pair + offsetof(Pair, count)) != 1)
        return;
    const auto object = m.word(pair + offsetof(Pair, base.first));
    if (!Memory::contains(object, sizeof(layout::world::StaticObject)) || m.word(object) != 0x802e4920)
        return;
    const auto box = m.word(object + offsetof(layout::world::StaticObject, worldVolume0));
    const auto actor = m.word(pair + offsetof(Pair, base.second));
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

    const auto hit = m.word(pair + offsetof(Pair, contacts));
    if (!contact::singleContact(m, hit))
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
    Contact refined{};
    const auto result = capsule(m, object, box, a, b, radius, refined);
    if (result == ShapeResult::Fallback)
        return;
    if (result == ShapeResult::Clear) {
        // Skip the scene's PushBack. The caller still owns the original
        // contact and will return it to the pool when destroying the pair.
        cpu.gpr[3] = 1;
        m.putWord(pair + offsetof(Pair, result), 1);
        ++movementCounters.clear;
        return;
    }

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
    if (cpu.pc == MovementCheck && cpu.lr == MovementCheck && cpu.gpr[3] == 2 &&
        play::session && play::session->logical && cpu.ram && cpu.ram_size >= 0x1800000 && !cpu.exception)
        movement::refine(cpu, {cpu.ram});
}
} // namespace enhanced::props
