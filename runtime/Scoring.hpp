// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Play.hpp"

namespace enhanced::scoring {
namespace guest = layout::player;
using guest::Factory;
using guest::PoolRecord;
using guest::Projectile;
using play::Memory;
using Address = std::uint32_t;

// GR8E69 rev 0, campaign only. The two hot callers stay on ARM64. Intercept
// the static factory return and the final virtual GetAIObject call instead.
constexpr Address Created = 0x801501a4, SoldierCreated = 0x800cbff8, GetAI = 0x800bc48c,
                  CheckTeam = 0x800bf214, Credit = 0x800bf22c, Impact = 0x800bf324;
constexpr bool boundary(Address pc) {
    return pc == Created || pc == SoldierCreated || pc == GetAI;
}
inline bool enabled = true;
struct Counters {
    unsigned shells = 0, contacts = 0, restored = 0, suppressed = 0, untracked = 0;
};
inline Counters counters;

constexpr Address BulletFactory = guest::BulletFactoryPointer;
constexpr Address Soldiers = guest::AnimFactory + offsetof(guest::AnimFactoryPrefix, soldiers);
constexpr unsigned Header = sizeof(PoolRecord), Size = sizeof(Projectile),
                   Stride = Header + Size, Capacity = 64;
// The projectile factory zeroes 448 bytes on every allocation. The last
// three words after the trail pointer are padding. Keep shot identity and
// credited soldier slots there so save states require no host-side cache.
constexpr unsigned Shot = offsetof(Projectile, shot), Targets = offsetof(Projectile, targets);
constexpr unsigned TargetWord = sizeof(Projectile::targets[0]);

struct Projectiles {
    Memory m;
    Address factory, first;
    static Projectiles read(Memory m, bool mounted = false) {
        const auto root = m.word(BulletFactory);
        if (Memory::contains(root, sizeof(guest::BulletFactoryPrefix))) {
            const Address f = root + (mounted ? offsetof(guest::BulletFactoryPrefix, mountedProjectiles)
                                             : offsetof(guest::BulletFactoryPrefix, projectiles));
            const auto base = m.word(f + offsetof(Factory, pool));
            if (m.word(f + offsetof(Factory, count)) == Capacity &&
                m.word(f + offsetof(Factory, objectSize)) == Size &&
                Memory::contains(base, Capacity * Stride))
                return {m, f, base + Header};
        }
        return {m, 0, 0};
    }
    bool live(Address p) const {
        const Address record = p - Header, object = p + offsetof(Projectile, record);
        return first && p >= first && p < first + Capacity * Stride && (p - first) % Stride == 0 &&
               m.word(record + offsetof(PoolRecord, factory)) == factory &&
               m.word(record + offsetof(PoolRecord, object)) == object &&
               m.word(record + offsetof(PoolRecord, serial)) && m.word(object) == record &&
               m.word(p + offsetof(Projectile, kind)) == 1;
    }
};

inline bool shotgun(Memory m, Address p) {
    const auto type = m.word(p + offsetof(Projectile, type));
    return type == 21 || type == 22;
}

// FireBullet keeps the pellet index in r25 and the previous successful
// allocation in r27 until CreateBullet returns. A fresh shell inherits
// nothing from an earlier shot, even if the same pool slot is recycled.
template <class Guest> void tagPellet(Guest &cpu, Memory m, Address player) {
    const auto sp = cpu.gpr[1], p = cpu.gpr[3];
    if (cpu.lr != Created || cpu.gpr[28] != player ||
        !Memory::contains(sp, sizeof(guest::CreateBulletStack)) ||
        m.word(sp + offsetof(guest::CreateBulletStack, savedLR)) != 0x8014c8a4 ||
        !Memory::contains(p, Size) || !shotgun(m, p))
        return;
    const auto pool = Projectiles::read(m);
    if (!pool.live(p) || m.word(p + offsetof(Projectile, owner)) != player ||
        m.word(p + Shot) || m.word(p + Targets) || m.word(p + Targets + TargetWord))
        return;
    const auto previous = cpu.gpr[27];
    if (cpu.gpr[25] == 0) {
        m.putWord(p + Shot, m.word(p - Header + offsetof(PoolRecord, serial)));
        ++counters.shells;
    } else if (pool.live(previous) && m.word(previous + offsetof(Projectile, owner)) == player &&
               m.word(previous + offsetof(Projectile, type)) == m.word(p + offsetof(Projectile, type))) {
        m.putWord(p + Shot, m.word(previous + Shot));
    }
}

// The soldier pool is also a CGameObjectFactory. Its constructor return
// precedes installation of the object's back pointer, so check the record.
inline unsigned soldierSlot(Memory m, Address soldier) {
    const auto count = m.word(Soldiers + offsetof(Factory, count));
    const auto size = m.word(Soldiers + offsetof(Factory, objectSize));
    const auto base = m.word(Soldiers + offsetof(Factory, pool));
    if (!count || count > 64 || size < sizeof(layout::ai::SoldierObject) || size > 0x10000 ||
        !Memory::contains(base, count * (size + Header)) || soldier < base + Header)
        return 64;
    const auto offset = soldier - base - Header, slot = offset / (size + Header);
    const auto record = soldier - Header;
    if (slot >= count || offset % (size + Header) ||
        m.word(record + offsetof(PoolRecord, factory)) != Soldiers ||
        !m.word(record + offsetof(PoolRecord, serial)))
        return 64;
    return slot;
}

inline void resetSlot(Memory m, Address soldier) {
    const auto slot = soldierSlot(m, soldier);
    if (slot >= 64)
        return;
    const auto pool = Projectiles::read(m);
    if (!pool.first)
        return;
    const auto bit = 1u << (slot % 32), field = Targets + TargetWord * (slot / 32);
    for (unsigned i = 0; i < Capacity; ++i) {
        const auto p = pool.first + i * Stride;
        if (pool.live(p) && shotgun(m, p) && m.word(p + Shot))
            m.putWord(p + field, m.word(p + field) & ~bit);
    }
}

// Mark every live sibling before the current pellet can be destroyed.
// Another target, or another shell in flight, has independent credit.
inline bool firstContact(const Projectiles &pool, Address p, unsigned slot, Address player) {
    const auto m = pool.m;
    const auto bit = 1u << (slot % 32), field = Targets + TargetWord * (slot / 32);
    if (m.word(p + field) & bit)
        return false;
    const auto shot = m.word(p + Shot);
    for (unsigned i = 0; i < Capacity; ++i) {
        const auto other = pool.first + i * Stride;
        if (m.word(other + Shot) == shot && pool.live(other) &&
            m.word(other + offsetof(Projectile, owner)) == player && shotgun(m, other))
            m.putWord(other + field, m.word(other + field) | bit);
    }
    return true;
}

template <class Guest> bool intercept(Guest &cpu) {
    if (!enabled || (cpu.pc == GetAI && cpu.lr != CheckTeam) || !play::session ||
        !play::session->logical || !cpu.ram || cpu.ram_size < 0x1800000 || cpu.exception)
        return false;
    Memory m{cpu.ram};
    const auto player = m.player();
    if (!player || m.word(guest::Multiplayer) || m.word(guest::Coop))
        return false;
    if (cpu.pc == Created) {
        tagPellet(cpu, m, player);
        return false;
    }
    if (cpu.pc == SoldierCreated) {
        if (cpu.lr == SoldierCreated && cpu.gpr[29] == Soldiers)
            resetSlot(m, cpu.gpr[3]);
        return false;
    }
    // The victim's event 40 has already been sent. Leave its count and
    // damage intact. Only intervene at the statistics gate for team 2.
    const auto victim = cpu.gpr[26], info = cpu.gpr[28], p = cpu.gpr[29];
    if (cpu.pc != GetAI || cpu.gpr[25] != player || cpu.gpr[3] != victim ||
        !Memory::contains(victim, sizeof(layout::ai::SoldierObject)) ||
        !Memory::contains(info, sizeof(guest::HitPrefix)) || (m.pathFlags(player) & 0x8000))
        return false;
    const auto ai = m.word(victim + offsetof(layout::ai::SoldierObject, aiObject));
    if (!Memory::contains(ai, layout::ai::IdentityEnd) ||
        m.word(ai + layout::ai::Team) >> 24 != 2 ||
        !Memory::contains(p, Size) || m.word(p + offsetof(Projectile, kind)) != 1 ||
        m.word(p + offsetof(Projectile, owner)) != player)
        return false;
    ++counters.contacts;
    bool award = true;
    if (shotgun(m, p)) {
        const auto pool = Projectiles::read(m);
        const auto slot = soldierSlot(m, victim);
        if (!pool.live(p) || !m.word(p + Shot) || slot >= 64) {
            ++counters.untracked;
            return false;
        }
        award = firstContact(pool, p, slot, player);
    }
    const auto count = m.word(info + offsetof(guest::HitPrefix, hitCount));
    const bool original = static_cast<std::int32_t>(count) <= 1;
    if (award == original)
        return false;
    ++(award ? counters.restored : counters.suppressed);
    cpu.gpr[3] = ai; // GetAIObject's result
    cpu.pc = award ? Credit : Impact; // original hit + location setters or normal effects
    return true;
}
} // namespace enhanced::scoring
