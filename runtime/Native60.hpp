// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include "Play.hpp"
#include "Native60Systems.hpp"
#include "Native60Weapons.hpp"

namespace enhanced::native60 {
// US GR8E69 revision 0. Independently gated waits in screen_eagl_vsync
// and drivecheck_status. The emulated VI and game clocks keep ticking.
inline constexpr uint32_t VSync = 0x8005c2f4, WaitForRetrace = 0x8025f7dc;
inline constexpr uint32_t DriveReturn = 0x800587f0;
inline constexpr uint32_t Retraces = 0x802c1bac, DrawsDone = 0x802cdb34;

inline bool eligible(const Session &s, play::Memory mem, uint32_t player, bool direct) {
    return s.timing == Timing::Native60 && direct && s.presentation == motion::Direct &&
           s.single && s.logical && mem.ram && mem.contains(player, sizeof(play::PlayerPrefix)) &&
           !mem.letterboxed(player) && !mem.dying(player) && !mem.leavingLevel() &&
           !mem.progress().won;
}

// The death timer can clear up to two VIs before levelEnding is set.
// Keep ordinary timing through that gap, never across a restore.
struct DeathHandoff {
    unsigned actor{}, epoch{}, remaining{};
    bool hold(play::Memory m, unsigned player, unsigned restore) {
        const bool valid = player && m.ram && m.contains(player, sizeof(play::PlayerPrefix));
        if (!valid || player != actor || restore != epoch)
            remaining = 0;
        actor = player;
        epoch = restore;
        if (valid && m.dying(player)) {
            remaining = 2;
            return true;
        }
        if (!remaining)
            return false;
        --remaining;
        return true;
    }
};

inline bool boundary(uint32_t pc) {
    return pc == FlashRandom || pc == VSync || pc == WaitForRetrace || systems::boundary(pc);
}

template <class Guest> inline bool intercept(Guest &cpu) {
    const auto *s = play::session;
    if (!s || !s->native60Active || !dispatch::active || !cpu.ram ||
        cpu.ram_size < 0x01800000 || cpu.exception || cpu.host_call)
        return false;
    if (cpu.pc == FlashRandom)
        return muzzleFlash(cpu);
    if (cpu.pc == systems::ThreatUpdate)
        return systems::deferThreat(cpu);
    if (cpu.pc == systems::ShakeCamera)
        return systems::mountedShake(cpu);
    if (cpu.pc == systems::ScheduleUpdate)
        return systems::deferSchedule(cpu);
    if (systems::boundary(cpu.pc)) {
        systems::observe(cpu);
        return false;
    }
    play::Memory mem{cpu.ram};
    if (cpu.pc == VSync) {
        // The original callback increments before testing > 1. Credit just
        // the first ready field and let it run its own swap and reset.
        if (!mem.word(Retraces) && mem.word(DrawsDone))
            mem.putWord(Retraces, 1);
        return false;
    }
    // Only the healthy poll in CheckDiscDriveSyncTask. r31 is settled
    // (OK or busy), r30 records any prior error during this invocation.
    // Never alter the poll itself or the wait on an error/recovery path.
    if (cpu.pc != WaitForRetrace || cpu.lr != DriveReturn ||
        cpu.gpr[31] != 1 || cpu.gpr[30] != 0)
        return false;
    cpu.pc = cpu.lr;
    --cpu.downcount;
    return true;
}
} // namespace enhanced::native60
