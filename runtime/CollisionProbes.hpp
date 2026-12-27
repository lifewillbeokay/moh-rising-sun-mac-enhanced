// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Play.hpp"
#include "Scenery.hpp"
#include "Scoring.hpp"
#include <array>

namespace enhanced::probes {
namespace npc = layout::ai;
using play::Memory;
namespace guest = layout::player;
using Address = std::uint32_t;

// GR8E69 rev 0. GetCollisionDistLineToEnvironment and its return from
// VisitAllStaticObjects. Both points have a live frame, even across a save.
constexpr Address Query = 0x800d8c58, Visited = 0x800d8dbc, LowerRay = 0x800da6d4;
constexpr Address PlayerHit = 0x800b2d80;
constexpr bool boundary(Address pc) {
    return pc == Query || pc == Visited || pc == scoring::Created || pc == PlayerHit;
}
inline bool enabled = true;
struct Counters {
    unsigned lower = 0, mixed = 0, muzzleChecks = 0, muzzles = 0, hitChecks = 0, blockedHits = 0;
};
inline Counters counters;

// PerformCollisionTest styles 2 and 3 reuse the high ray's miss sentinel
// as the low ray's range. Reconstruct the length from the two live points.
// The single-ray style and the separate negative floor probe stay intact.
template <class Guest> void lowerRay(Guest &cpu, Memory m) {
    const auto sp = cpu.gpr[1], style = cpu.gpr[29];
    if (cpu.lr != LowerRay || (style != 2 && style != 3) || cpu.fpr[1] != -1 ||
        !Memory::contains(sp, 0x28) || cpu.gpr[3] != sp + 0x18 || cpu.gpr[4] != sp + 8)
        return;
    const auto delta = [&](unsigned i) { return m.number(sp + 8 + i) - m.number(sp + 0x18 + i); };
    const float dx = delta(offsetof(npc::XYZ, x)), dy = delta(offsetof(npc::XYZ, y));
    const float dz = delta(offsetof(npc::XYZ, z));
    const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (length > 0 && std::isfinite(length)) {
        cpu.fpr[1] = length;
        ++counters.lower;
    }
}

// The world test shortened the range by the wall's fractional depth.
// MechanicCollisionChecker then scaled *full segment* prop fractions by
// that shortened range. Undo the extra factor for the closest prop only,
// before the original comparison with f31. Keep the wall if it is nearer.
template <class Guest> void mixedHits(Guest &cpu, Memory m) {
    const auto sp = cpu.gpr[1];
    const Address collision = sp + 0x48, checker = sp + 0xc0;
    if (cpu.lr != Visited || cpu.gpr[31] != 1 || !Memory::contains(sp, 0x168) ||
        cpu.gpr[30] != checker || m.word(checker + offsetof(npc::CollisionChecker, table)) != 0x802e7850)
        return;
    const float wall = m.number(checker + offsetof(npc::CollisionChecker, distance));
    const float nearest = m.number(checker + offsetof(npc::CollisionChecker, nearest));
    const float depth = m.number(collision + offsetof(npc::Collision, depth));
    if (!(wall > 0 && std::isfinite(wall) && nearest > 0 && nearest < wall &&
          depth > 0 && depth < 1))
        return;
    m.put(checker + offsetof(npc::CollisionChecker, nearest), std::min(wall, nearest / depth));
    ++counters.mixed;
}

// FireBullet's frame as seen at the static projectile helper return.
// On ARM64 the factory entry can be inlined by the caller. The return
// still exposes the saved link, weapon and per-pellet launch arguments.
struct FireStack {
    guest::CreateBulletStack caller;
    std::byte beforeStart[0x50 - sizeof(guest::CreateBulletStack)];
    guest::MatrixRow start, direction;
    std::byte gap68[0x11c - 0x68];
    Address savedLR;
};
static_assert(offsetof(FireStack, caller) + offsetof(guest::CreateBulletStack, savedLR) == 12);
static_assert(offsetof(FireStack, start) == 0x50 && offsetof(FireStack, direction) == 0x60);
static_assert(offsetof(FireStack, savedLR) == 0x124 && sizeof(FireStack) == 0x128);

using Projectile = guest::Projectile;
using Vec = scenery::detail::Vec;

// BeginUpdate overwrites both position fields. Retain the actual launch
// point for the lifetime of this allocation, without changing save data.
struct Flight {
    Address bullet, serial, owner, ownerSerial;
    unsigned epoch;
    Vec start, direction;
};
inline std::array<Flight, scoring::Capacity> flights{};

inline Address serial(Memory m, Address object) {
    return m.word(object - scoring::Header + offsetof(guest::PoolRecord, serial));
}

inline bool enemy(Memory m, Address owner) {
    if (owner == m.player() || scoring::soldierSlot(m, owner) >= 64)
        return false;
    const auto ai = m.word(owner + offsetof(npc::SoldierObject, aiObject));
    return Memory::contains(ai, sizeof(npc::Actor)) && m.word(ai + npc::SceneNode) == owner &&
           m.word(ai + npc::Team) >> 16 == 0x0204 && m.number(ai + offsetof(npc::Actor, health)) > 0;
}

template <class Guest> void launched(Guest &cpu, Memory m) {
    const auto sp = cpu.gpr[1], p = cpu.gpr[3], weapon = cpu.gpr[31];
    const auto pool = scoring::Projectiles::read(m);
    if (!pool.live(p))
        return;
    auto &flight = flights[(p - pool.first) / scoring::Stride];
    flight = {};
    const auto owner = m.word(p + offsetof(Projectile, owner));
    const auto id = m.word(p + offsetof(Projectile, collisionId));
    if (cpu.lr != scoring::Created || (id != 4 && id != 30) || !Memory::contains(sp, sizeof(FireStack)) ||
        m.word(sp + offsetof(FireStack, caller.savedLR)) != 0x8014c8a4 ||
        m.word(sp + offsetof(FireStack, savedLR)) != 0x8014bea4 ||
        !Memory::contains(weapon, sizeof(guest::HeldWeaponPrefix)) ||
        m.word(weapon + offsetof(guest::HeldWeaponPrefix, holder)) != owner || !enemy(m, owner))
        return;
    const auto aim = scenery::detail::read(m, p + offsetof(Projectile, front));
    const auto direction = scenery::detail::read(m, sp + offsetof(FireStack, direction));
    if (!(std::abs(aim.squared() - 1.f) < 0.0001f && (aim - direction).squared() < 1e-8f))
        return;
    // Require an untouched, zero-length fiber. Keep the launch transform,
    // current and previous positions, and both world endpoints in sync.
    constexpr Address points[] = {offsetof(Projectile, position), offsetof(Projectile, previous),
        offsetof(Projectile, translation), offsetof(Projectile, fiberStart), offsetof(Projectile, fiberEnd)};
    auto start = scenery::detail::read(m, sp + offsetof(FireStack, start));
    for (auto offset : points)
        if ((scenery::detail::read(m, p + offset) - start).squared() != 0)
            return;
    const auto center = scenery::detail::read(m, owner + offsetof(npc::SoldierObject, world2.center));
    ++counters.muzzleChecks;
    if (scenery::retractMuzzle(m, center, start)) {
        for (auto offset : points) {
            m.put(p + offset + offsetof(npc::XYZ, x), start.x);
            m.put(p + offset + offsetof(npc::XYZ, y), start.y);
            m.put(p + offset + offsetof(npc::XYZ, z), start.z);
        }
        ++counters.muzzles;
    }
    flight = {p, serial(m, p), owner, serial(m, owner), play::session->restoreEpoch.load(), start, aim};
}

// The original triangle group test requires opposite signs. If a step
// ends exactly on a plane, both adjacent steps can miss the wall. Only
// recheck a confirmed direct hit, along the original trajectory.
template <class Guest> bool blockedHit(Guest &cpu, Memory m) {
    const auto player = cpu.gpr[3], p = cpu.gpr[4], pair = cpu.gpr[5];
    if (cpu.lr != 0x8014ddcc || player != m.player() || p != cpu.gpr[31] || pair != cpu.gpr[30] ||
        !Memory::contains(pair, sizeof(npc::CollisionContacts)))
        return false;
    const auto first = m.word(pair + offsetof(npc::Collision, first));
    const auto second = m.word(pair + offsetof(npc::Collision, second));
    const auto contact = m.word(pair + offsetof(npc::CollisionContacts, contacts));
    if (!((first == player && second == p) || (first == p && second == player)) ||
        !Memory::contains(contact, sizeof(npc::Contact)))
        return false;
    const auto pool = scoring::Projectiles::read(m);
    if (!pool.live(p))
        return false;
    const auto &flight = flights[(p - pool.first) / scoring::Stride];
    if (flight.bullet != p || flight.epoch != play::session->restoreEpoch ||
        flight.serial != serial(m, p) || flight.owner != m.word(p + offsetof(Projectile, owner)) ||
        flight.ownerSerial != serial(m, flight.owner))
        return false;
    const auto hit = scenery::detail::read(m, contact + offsetof(npc::Contact, position));
    const auto delta = hit - flight.start;
    const float travel = delta.dot(flight.direction);
    if (!(travel > 0 && (delta - flight.direction * travel).squared() < 0.0001f))
        return false;
    ++counters.hitChecks;
    scenery::detail::BulletBarrier query{m, flight.start, hit};
    if (!scenery::detail::visitWorld(query) || (1.f - query.nearest) * travel <= 0.001f)
        return false;
    ++counters.blockedHits;
    cpu.pc = cpu.lr; // OnCollision consumes the projectile with hitPending still set.
    return true;
}

template <class Guest> bool intercept(Guest &cpu) {
    if (!enabled || !play::session || !play::session->logical || !cpu.ram ||
        cpu.ram_size < 0x1800000 || cpu.exception)
        return false;
    Memory m{cpu.ram};
    if (m.player() && !m.word(layout::player::Multiplayer)) {
        if (cpu.pc == Query)
            lowerRay(cpu, m);
        else if (cpu.pc == Visited)
            mixedHits(cpu, m);
        else if (!m.word(guest::Coop)) {
            if (cpu.pc == scoring::Created)
                launched(cpu, m);
            else if (cpu.pc == PlayerHit)
                return blockedHit(cpu, m);
        }
    }
    return false;
}
} // namespace enhanced::probes
