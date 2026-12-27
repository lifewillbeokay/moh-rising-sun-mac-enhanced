// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Scenery.hpp"
#include "ScriptLayout.hpp"
#include <array>
#include <cstdlib>

namespace enhanced::navigation {
namespace npc = layout::ai;
using play::Memory;
using Address = std::uint32_t;
constexpr Address FirstActor = npc::FirstActor, AIClock = 0x80309c00;
constexpr Address AreaPath = offsetof(npc::Object, path);

struct Point {
    float x, y, z;
    bool valid() const {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }
};
inline Point read(Memory m, Address a) {
    return {m.number(a), m.number(a + offsetof(npc::XYZ, y)), m.number(a + offsetof(npc::XYZ, z))};
}
inline void write(Memory m, Address a, Point p) {
    m.put(a, p.x);
    m.put(a + offsetof(npc::XYZ, y), p.y);
    m.put(a + offsetof(npc::XYZ, z), p.z);
}
inline float xy(Point a, Point b) {
    const float x = a.x - b.x, y = a.y - b.y;
    return std::sqrt(x * x + y * y);
}
inline float distance(Point a, Point b) {
    const float d = xy(a, b), z = a.z - b.z;
    return std::sqrt(d * d + z * z);
}
inline Point toward(Point from, Point to, float fraction) {
    return {from.x + fraction * (to.x - from.x), from.y + fraction * (to.y - from.y),
            from.z + fraction * (to.z - from.z)};
}
} // namespace enhanced::navigation

// Share the same short-lived reservations between a stalled walker
// and a companion making room for the player.
namespace enhanced::companions {
namespace npc = layout::ai;
using navigation::Address;
using navigation::Point;
using navigation::xy;
using play::Memory;

struct FollowSample {
    Point player{};
    float time = -1, gap = 0;
    bool stationary = false;

    bool nearby(Point current, float now) const {
        // Follow normally scores six updates apart. Allow idle drift but
        // discard old observations and deliberate player movement.
        return time >= 0 && now >= time && now - time <= 0.35f &&
               navigation::distance(player, current) <= 0.15f;
    }
};

// CPU-thread observations only. Never carry dwell, contact or reservations
// across a load, a recycled NPC, a clock reset or a different companion.
struct Observation {
    Address ai{}, serial{};
    float seen{}, contact = -2, stuckSince{}, dwell = -1, lastAim = -1, until{}, cooldown{};
    Point anchor{}, destination{};
    unsigned attempts{};
    float lastBarrier = -1, doorwayUntil = -1;
    FollowSample follow{};
    struct Step {
        Address player{}, mountedWeapon{}, target{};
        unsigned state{};
        bool aimed{}, redirected{};
        Point origin{};
        bool started{}, moved{};
    } step;
    unsigned aimRequests{};
    bool checking{};
};
struct Squad {
    unsigned epoch{};
    std::array<Observation, 8> members{};
    Observation &observe(Address ai, Address serial, float now, unsigned generation) {
        if (epoch != generation) {
            members = {};
            epoch = generation;
        }
        auto *slot = &members.front();
        for (auto &entry : members) {
            if (entry.ai == ai) {
                slot = &entry;
                break;
            }
            if (!entry.ai || entry.seen < slot->seen)
                slot = &entry;
        }
        if (slot->ai != ai || slot->serial != serial || now < slot->seen || now - slot->seen > 3) {
            *slot = {};
            slot->ai = ai;
            slot->serial = serial;
        }
        slot->seen = now;
        return *slot;
    }
};
inline Squad squad;
} // namespace enhanced::companions

namespace enhanced::navigation {
// Score spare room along the segment, not only at the destination. If
// already crowded allow a step that monotonically increases separation.
inline float clearance(Point from, Point to, Point other, float radius) {
    const Point step{to.x - from.x, to.y - from.y, to.z - from.z};
    const float squared = step.x * step.x + step.y * step.y + step.z * step.z;
    const float along = (other.x - from.x) * step.x + (other.y - from.y) * step.y +
                        (other.z - from.z) * step.z;
    if (!std::isfinite(squared) || !std::isfinite(along))
        return -1;
    if (along <= 0 && squared > 0)
        return std::max(0.f, distance(to, other) - radius);
    const float t = squared > 0 ? std::min(1.f, along / squared) : 0;
    return distance(toward(from, to, t), other) - radius;
}

inline float soldierRadius(Memory m, Address ai) {
    if (Memory::contains(ai, npc::IdentityEnd) && ((m.word(ai + npc::Team) >> 16) & 255) == 4) {
        const auto soldier = m.word(ai + npc::SceneNode);
        if (Memory::contains(soldier, npc::RadiusEnd)) {
            const float r = m.number(soldier + offsetof(npc::SoldierObject, world1.radius)); // scaled lower sphere
            if (r > 0.2f && r < 0.4f)
                return r;
        }
    }
    return 0.3f;
}

inline bool torsoEnabled = !std::getenv("RISING_SUN_ORIGINAL_TORSO");

// Check only optional detours, never an authored walk or a weapon ray.
// The upper sphere in SoldierInit has a broad one-unit radius. Use its
// current height but keep the lower sphere's scaled width for doorways.
// Offset both endpoints equally so every leg follows its own floor grade.
inline bool clearDetour(Memory m, Address ai, Point from, Point to) {
    const float radius = soldierRadius(m, ai);
    if (!scenery::clearPath(m, from, to, radius))
        return false;
    if (!torsoEnabled || !Memory::contains(ai, npc::IdentityEnd))
        return true;
    const auto kind = m.word(ai + npc::Team) >> 16;
    if (kind != 0x0104 && kind != 0x0204)
        return true;
    const auto node = m.word(ai + npc::SceneNode);
    if (!Memory::contains(node, npc::SphereEnd))
        return false;
    const float lift = m.number(node + offsetof(npc::SoldierObject, world2.center.z)) -
                       m.number(node + offsetof(npc::SoldierObject, world1.center.z));
    if (!(lift >= 0 && lift <= 4 * radius))
        return false;
    from.z += lift;
    to.z += lift;
    return scenery::clearPath(m, from, to, radius);
}

// A negative score rejects the step. Cap the bonus to avoid steering
// around distant actors. Read live occupancy only when a detour is needed.
inline float freeSpace(Memory m, Address ai, Point from, Point to, float now) {
    if (!from.valid() || !to.valid() || !std::isfinite(now))
        return -1;
    float room = 0.35f;
    const auto &squad = companions::squad;
    if (play::session && squad.epoch == play::session->motionEpoch) {
        for (const auto &other : squad.members) {
            if (other.ai == ai || !(other.until > now && other.seen <= now) ||
                !Memory::contains(other.ai, npc::ScriptObjectEnd))
                continue;
            const auto script = m.word(other.ai + npc::ScriptObject);
            constexpr auto identityEnd = layout::script::Identity + sizeof(layout::script::Object::identity);
            if (Memory::contains(script, identityEnd) && m.word(script + layout::script::Identity) != other.serial)
                continue; // recycled actor
            room = std::min(room, clearance(from, to, other.destination, 0.95f));
        }
    }
    auto obj = m.word(FirstActor);
    for (unsigned i = 0; obj && i < 128 && room >= 0; ++i, obj = m.word(obj + npc::NextGlobal)) {
        if (!Memory::contains(obj, npc::IdentityEnd))
            return -1;
        if (obj != ai)
            room = std::min(room, clearance(from, to, read(m, obj + npc::Position), 0.9f));
    }
    return obj ? -1.f : room;
}
} // namespace enhanced::navigation
