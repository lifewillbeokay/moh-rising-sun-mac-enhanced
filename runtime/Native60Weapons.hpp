// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"

namespace enhanced::native60 {
namespace weapon = layout::player;

// GR8E69 CWeapon::Update and FireBullet. The timer follows the two ammo
// counts. The weapon's properties store clip size and refire in one BE word.
struct WeaponTiming {
    weapon::WeaponPrefix prefix;
    float cooldown;
    uint32_t shootType;
};
struct WeaponRates {
    uint32_t crc;
    int16_t clipSize, refire;
};
static_assert(offsetof(WeaponTiming, cooldown) == 0x310 && offsetof(WeaponTiming, shootType) == 0x314);
static_assert(offsetof(WeaponRates, clipSize) == 4 && offsetof(WeaponRates, refire) == 6);

struct WeaponClock {
    static constexpr uint32_t NumTicks = 0x802c51ec; // g_numTicks, MainLoop_Update
    static constexpr uint32_t Reloading = 0x80000000, Fired = 0x40000000;

    unsigned last{}, epoch{}, active{};
    bool carry{}, firing{};

    static uint32_t selected(play::Memory m, uint32_t player, bool mounted) {
        if (mounted)
            return m.word(player + offsetof(weapon::PlayerPrefix, mountedWeapon));
        const auto object = m.word(player + offsetof(weapon::PlayerPrefix, currentWeapon));
        if (!m.contains(object, sizeof(weapon::WeaponObjectPrefix)))
            return 0;
        return m.word(object + offsetof(weapon::WeaponObjectPrefix, weapon));
    }

    // Measured extra fields between the last round and the next loaded
    // shot, beyond the refire interval. Mounted refills cost one update.
    // For held automatic weapons, the refill and return-to-fire handoffs
    // each finish two fields earlier at 60 Hz. Wait on the final shot so
    // the original script retains ownership of ammo, animation and events.
    static int reloadDelay(uint32_t ammo, bool mounted) {
        if (ammo & 0xffff)
            return 0;
        if (mounted)
            return 1;
        const auto reserve = ammo >> 16;
        return reserve && reserve <= 0x7fff ? 4 : 0;
    }

    // Called only during native gameplay, once per VI on the CPU thread.
    void update(play::Memory m, unsigned player, unsigned tick, unsigned restore) {
        if (!m.ram || !tick || !m.contains(player, sizeof(weapon::PlayerPrefix))) {
            *this = {};
            return;
        }
        if (last == tick && epoch == restore)
            return;
        const bool mounted = m.pathFlags(player) & 0x8000;
        const auto gun = selected(m, player, mounted);
        if (!m.contains(gun, sizeof(weapon::HeldWeaponPrefix)) ||
            m.word(gun + offsetof(weapon::HeldWeaponPrefix, holder)) != player) {
            *this = {};
            return;
        }
        if (last + 1 != tick || epoch != restore || active != gun)
            carry = firing = false;
        last = tick;
        epoch = restore;
        active = gun;

        // Shoot types 2 and 3 switch to type 1 on the triggering update.
        // Only correct a successful, held type-0 shot at a single field.
        const auto flags = m.word(gun + offsetof(weapon::FiringWeaponPrefix, status));
        const bool wasFiring = firing;
        firing = flags & Fired;
        if (m.word(gun + offsetof(WeaponTiming, shootType)) || (flags & Reloading) || m.number(NumTicks) != 1.f) {
            carry = false;
            return;
        }
        if (!firing || wasFiring)
            return;
        const auto props = m.word(gun + offsetof(weapon::WeaponPrefix, properties));
        if (!m.contains(props, sizeof(weapon::WeaponPropertiesPrefix)))
            return;
        const auto rate = m.word(props + offsetof(WeaponRates, clipSize)) & 0xffff;
        const auto addr = gun + offsetof(WeaponTiming, cooldown);
        if (!rate || rate > 0x7fff || m.number(addr) != float(rate))
            return;

        // FireBullet adds refire to the remaining cooldown. A firing update
        // never decrements it, so credit the missing field and preserve the
        // two-field overshoot. A refire of 5 gives alternating 8/6 intervals.
        const int effective = int(rate) - int(carry);
        carry = effective & 1;
        const auto ammo = m.word(gun + offsetof(weapon::WeaponPrefix, reserveAmmo));
        m.put(addr, float(effective + int(carry) + 1 + reloadDelay(ammo, mounted)));
    }
};
} // namespace enhanced::native60
