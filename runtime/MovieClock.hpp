// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include "Play.hpp"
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
    if (!Memory::contains(player, 0x78) || mem.word(player + 0x60) != player ||
        !Memory::contains(mem.word(player + 0x64), 4) || mem.word(0x800000f8) != BusHz)
        return false;
    const auto timer = mem.word(player + 0x5c);
    if (!Memory::contains(timer, 0x14) || (timer < player + 0x78 && player < timer + 0x14) ||
        mem.word(timer + 0x10) != 0x1000)
        return false;

    const uint64_t ticks = (uint64_t(mem.word(timer + 8)) << 32) | mem.word(timer + 12);
    if (first) {
        // Two adjacent OSGetTime samples can straddle a backwards step.
        // Clamp only a freshly initialized counter within 1 ms of zero.
        if (cpu.gpr[30] != timer || ticks < uint64_t{0} - TicksPerMs)
            return false;
        mem.putWord(timer + 8, 0);
        mem.putWord(timer + 12, 0);
        return true;
    }

    // Old states may already contain the wrapped millisecond offset, partly
    // decayed by the game's drift filter. Require a runaway video target
    // AND agreement between the last raw timer sample and played audio.
    const auto offset = int32_t(mem.word(player + 0x4c));
    const auto target = mem.number(player + 0x48);
    if (offset >= -2000 || !std::isfinite(target) || target <= mem.word(player + 0x44) + 60.f ||
        mem.word(player + 0x54) != 1 || !Memory::contains(mem.word(player), 4))
        return false;
    const auto position = int32_t(mem.word(player + 0x50));
    const auto bias = int64_t(ticks / TicksPerMs) - position;
    if (position <= 0 || bias < -1000 || bias > 1000)
        return false;
    mem.putWord(player + 0x4c, uint32_t(bias));
    mem.putWord(player + 0x58, 0); // discard drift accumulated against the bad offset
    return true;
}
} // namespace enhanced::movie
