// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include "Play.hpp"
#include "UILayout.hpp"
#include <cmath>
#include <cstdint>

namespace enhanced::movie {
// GR8E69 rev 0. Observe GetFirstFrame just before it converts the new
// timer to milliseconds, and the shell's call to IsTimeForDecode.
constexpr uint32_t FirstSample = 0x801b2b08, Decode = 0x801b2c08, ShellReturn = 0x801a1ed8;
constexpr bool boundary(uint32_t pc) {
    return pc == FirstSample || pc == Decode;
}

// Always continue into the original code, including its audio sync, frame
// selection and cycle accounting. No host clock or state survives a load.
template <class Guest> bool correct(Guest &cpu) {
    using layout::ui::AVPlayer;
    using layout::ui::TimerPrefix;
    using play::Memory;
    if (!dispatch::active || !play::session || !cpu.ram || cpu.ram_size < 0x1800000 ||
        cpu.host_call || cpu.exception || !boundary(cpu.pc))
        return false;
    const bool first = cpu.pc == FirstSample;
    if (cpu.lr != (first ? FirstSample : ShellReturn))
        return false;

    Memory mem{cpu.ram};
    const auto player = cpu.gpr[first ? 31 : 3];
    constexpr uint32_t BusHz = 162000000, TicksPerMs = BusHz / 4000;
    if (!Memory::contains(player, sizeof(AVPlayer)) ||
        mem.word(player + offsetof(AVPlayer, streamerPlayer)) != player ||
        !Memory::contains(mem.word(player + offsetof(AVPlayer, decoder)), sizeof(uint32_t)) ||
        mem.word(0x80000000u + offsetof(layout::ui::LowMemoryPrefix, busClock)) != BusHz)
        return false;
    const auto timer = mem.word(player + offsetof(AVPlayer, timer));
    if (!Memory::contains(timer, sizeof(TimerPrefix)) ||
        (timer < player + sizeof(AVPlayer) && player < timer + sizeof(TimerPrefix)) ||
        mem.word(timer + offsetof(TimerPrefix, speed)) != 0x1000)
        return false;

    const uint32_t high = timer + offsetof(TimerPrefix, elapsedHigh);
    const uint32_t low = timer + offsetof(TimerPrefix, elapsedLow);
    const uint64_t ticks = (uint64_t(mem.word(high)) << 32) | mem.word(low);
    if (first) {
        // Two adjacent OSGetTime samples can straddle a backwards step.
        // Clamp only a freshly initialized counter within 1 ms of zero.
        if (cpu.gpr[30] != timer || ticks < uint64_t{0} - TicksPerMs)
            return false;
        mem.putWord(high, 0);
        mem.putWord(low, 0);
        return true;
    }

    // Old states may already contain the wrapped millisecond offset, partly
    // decayed by the game's drift filter. Require a runaway video target
    // AND agreement between the last raw timer sample and played audio.
    const auto offset = int32_t(mem.word(player + offsetof(AVPlayer, offset)));
    const auto target = mem.number(player + offsetof(AVPlayer, time));
    if (offset >= -2000 || !std::isfinite(target) ||
        target <= mem.word(player + offsetof(AVPlayer, frame)) + 60.f ||
        mem.word(player + offsetof(AVPlayer, audioSynced)) != 1 ||
        !Memory::contains(mem.word(player + offsetof(AVPlayer, audio)), sizeof(uint32_t)))
        return false;
    const auto position = int32_t(mem.word(player + offsetof(AVPlayer, audioPosition)));
    const auto bias = int64_t(ticks / TicksPerMs) - position;
    if (position <= 0 || bias < -1000 || bias > 1000)
        return false;
    mem.putWord(player + offsetof(AVPlayer, offset), uint32_t(bias));
    // Discard drift accumulated against the bad offset.
    mem.putWord(player + offsetof(AVPlayer, drift), 0);
    return true;
}
} // namespace enhanced::movie
