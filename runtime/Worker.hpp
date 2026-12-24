// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace classic::worker {
// GR8E69 revision 0. All guest addresses below are in cached MEM1.
inline constexpr std::uint32_t ResumePC = 0x801a81cc;   // return from THREAD_yieldticks(10)
inline constexpr std::uint32_t Background = 0x803e7688; // g_MohGame.background
inline constexpr std::uint32_t Thread = Background + 0x1c;
inline constexpr std::uint32_t CurrentThread = 0x800000e4;
inline constexpr std::uint32_t RunQueueBits = 0x804523c8;
inline constexpr std::uint32_t Reschedule = 0x804523d0;

// Set once on the host before launching the CPU, only for a control run.
inline bool enabled = true;

template <class Guest, class Processor>
inline bool canIdle(const Guest &cpu, const Processor &ppc) {
    if (cpu.pc != ResumePC || !enabled || cpu.lr != ResumePC || cpu.gpr[30] != Background ||
        !cpu.ram || cpu.ram_size < 0x01800000 || cpu.exception || ppc.Exceptions ||
        !(cpu.msr & 0x8000) || ppc.downcount <= 0)
        return false;

    const auto read = [&](std::uint32_t address) {
        const auto *p = cpu.ram + (address - 0x80000000u);
        return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
               (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
    };

    // Only while this is the sole runnable thread, at its normal idle priority.
    if (read(CurrentThread) != Thread || read(RunQueueBits) || read(Reschedule) ||
        read(Thread + 0x2d0) != 31)
        return false;

    // Mirror Thread::HasJobs and the exit check without writing guest memory.
    return read(Background + 0x3b0) == 1 && read(Background + 0x3b4) == 0 &&
           read(Background + 0x344) == 0 && read(Background + 0x348) == read(Background + 0x358);
}
} // namespace classic::worker
