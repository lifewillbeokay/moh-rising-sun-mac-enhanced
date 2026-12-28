// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include "Scoring.hpp"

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
    bool carry{}, firing{}, overshot{};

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
        const bool contiguous = last + 1 == tick && epoch == restore && active == gun;
        if (!contiguous)
            carry = firing = overshot = false;
        last = tick;
        epoch = restore;
        active = gun;

        // Shoot types 2 and 3 switch to type 1 on the triggering update.
        // During sustained fire a missed retrace can make one update span
        // two fields. Keep the odd-interval carry across that update.
        const auto fields = m.number(NumTicks);
        const auto flags = m.word(gun + offsetof(weapon::FiringWeaponPrefix, status));
        const bool wasFiring = firing;
        const int overrun = overshot ? 1 : 0;
        firing = flags & Fired;
        overshot = false;
        if (m.word(gun + offsetof(WeaponTiming, shootType)) || (flags & Reloading) ||
            !(fields == 1 || (contiguous && fields == 2))) {
            carry = false;
            return;
        }
        const auto addr = gun + offsetof(WeaponTiming, cooldown);
        if (!firing || wasFiring) {
            // A two-field decrement from one leaves -1. FireBullet adds
            // that remainder on its next update. Keep the one-field debt
            // without dropping the correction for the entire next shot.
            overshot = !firing && fields == 2 && m.number(addr) == -1;
            return;
        }
        const auto props = m.word(gun + offsetof(weapon::WeaponPrefix, properties));
        if (!m.contains(props, sizeof(weapon::WeaponPropertiesPrefix)))
            return;
        const auto rate = m.word(props + offsetof(WeaponRates, clipSize)) & 0xffff;
        if (!rate || rate > 0x7fff || m.number(addr) != float(int(rate) - overrun))
            return;

        // FireBullet adds refire to the remaining cooldown. A firing update
        // never decrements it, so credit the missing field and preserve the
        // two-field overshoot. A refire of 5 gives alternating 8/6 intervals.
        const int effective = int(rate) - int(carry);
        carry = effective & 1;
        const auto ammo = m.word(gun + offsetof(weapon::WeaponPrefix, reserveAmmo));
        const int credit = 2 - int(fields) - overrun;
        m.put(addr, float(effective + int(carry) + credit + reloadDelay(ammo, mounted)));
    }
};

// The flash at the tail of CWeapon::Update shares rand() with horizontal
// recoil and helmet saves. Keep the firing update, then roll the angle once
// per two elapsed fields, as the original does. Only this caller uses f29
// for the flash timer after the random call. It restores f29 on return.
inline constexpr uint32_t FlashRandom = 0x80133a54, FlashReturn = 0x8014c20c;
struct FlashTiming {
    weapon::FiringWeaponPrefix weapon;
    float elapsed, duration, angle;
};
static_assert(offsetof(FlashTiming, elapsed) == 0x354 && offsetof(FlashTiming, angle) == 0x35c);


// CSoldierObject::InitAI2 registers the first four weapon slots. Its
// BeginUpdate invokes Update on the selected slot and a separate other
// weapon. Limit pairing to that first call. A script switching weapons
// can run another Update on the same tick, which must remain independent.
struct SoldierGuns {
    std::byte beforeGuns[0xb84];
    uint32_t guns[4];
    std::byte beforeSlot[0xf20 - 0xb94];
    uint32_t slot;
};
static_assert(offsetof(SoldierGuns, guns) == 0xb84 && offsetof(SoldierGuns, slot) == 0xf20);

struct FlashClock {
    unsigned gun{}, serial{}, tick{}, epoch{};
    bool held{};
};
inline constexpr unsigned SoldierFlashReturn = 0x800bd934;

template <class Guest> inline bool muzzleFlash(Guest &cpu) {
    if (cpu.lr != FlashReturn || cpu.pc != FlashRandom || cpu.fpr[29] != 1 ||
        !play::session || !play::session->native60Active || !play::session->single ||
        !cpu.ram || cpu.ram_size < 0x01800000 || cpu.exception || cpu.host_call)
        return false;
    play::Memory m{cpu.ram};
    const auto gun = cpu.gpr[31], player = m.player();
    if (!player || !m.contains(gun, sizeof(weapon::HeldWeaponPrefix)) || m.number(WeaponClock::NumTicks) != 1)
        return false;
    const auto owner = m.word(gun + offsetof(weapon::HeldWeaponPrefix, holder));
    const auto flags = m.word(gun + offsetof(weapon::FiringWeaponPrefix, status));
    const auto tick = m.word(weapon::LogicalFrame);
    if (!tick || !(flags & 0x04000000))
        return false;

    // Player plus one entry per soldier pool slot. Reused actors and
    // restored saves cannot consume an older pending field.
    static thread_local std::array<FlashClock, 65> clocks{};
    unsigned index = 64, serial = 0;
    if (owner == player) {
        if (WeaponClock::selected(m, player, m.pathFlags(player) & 0x8000) != gun)
            return false;
    } else {
        // The 320-byte CWeapon::Update stack frame saves LR at +324.
        const auto stack = cpu.gpr[1];
        if (!m.contains(stack, 328) || m.word(stack + 324) != SoldierFlashReturn ||
            !m.contains(owner, sizeof(SoldierGuns)))
            return false;
        const auto slot = m.word(owner + offsetof(SoldierGuns, slot));
        if (slot >= 4 || m.word(owner + offsetof(SoldierGuns, guns) + 4 * slot) != gun)
            return false;
        index = scoring::soldierSlot(m, owner);
        if (index >= 64)
            return false;
        serial = m.word(owner - sizeof(weapon::PoolRecord) + offsetof(weapon::PoolRecord, serial));
    }

    auto &clock = clocks[index];
    const auto epoch = play::session->restoreEpoch.load();
    const auto prior = clock;
    clock = {gun, serial, tick, epoch, false};
    const bool same = prior.gun == gun && prior.serial == serial && prior.epoch == epoch;
    if ((flags & WeaponClock::Fired) || (same && prior.tick == tick))
        return false;
    // A scripted soldier emitter can start the flash without firing its
    // selected weapon. Let its first roll run immediately, with the original
    // two-field age increment. Bit 27 marks an angle that was already drawn.
    const bool emitter = owner != player && !(flags & 0x08000000);
    if (emitter || (same && prior.held && prior.tick + 1 == tick)) {
        cpu.fpr[29] = 2;
        return false;
    }

    const float angle = m.number(gun + offsetof(FlashTiming, angle));
    if (!std::isfinite(angle))
        return false;
    clock.held = true;
    cpu.fpr[29] = 0;
    cpu.fpr[1] = angle;
    cpu.pc = cpu.lr;
    --cpu.downcount;
    return true;
}
} // namespace enhanced::native60
