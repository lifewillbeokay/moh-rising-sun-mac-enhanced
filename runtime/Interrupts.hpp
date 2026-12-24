// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include <cstdint>

namespace enhanced::interrupts {
// GR8E69 rev 0 OSDisableInterrupts, OSEnableInterrupts and OSRestoreInterrupts.
// Enter only on a verified static dispatch. Same-chunk returns can continue
// inside the translated function, so leave them with the module.
template <typename Guest> inline bool handle(Guest &cpu) {
    constexpr std::uint32_t Disable = 0x80257798, Enable = 0x802577ac, Restore = 0x802577c0;
    const auto pc = cpu.pc;
    if ((pc != Disable && pc != Enable && pc != Restore) || !dispatch::active ||
        cpu.lr - 0x802576a0u < 4096 || cpu.host_call)
        return false;

    constexpr std::uint32_t EE = 0x8000;
    const auto old = cpu.msr;
    if (pc == Restore) {
        const auto arg = cpu.gpr[3];
        const unsigned cmp = !arg ? 2 : (arg >> 31) ? 8 : 4;
        cpu.cr = (cpu.cr & 0x0fffffff) | ((cmp | (cpu.xer >> 31)) << 28);
        cpu.gpr[4] = old;
        cpu.msr = cpu.gpr[5] = arg ? old | EE : old & ~EE;
        cpu.downcount -= arg ? 8 : 7;
    } else {
        cpu.msr = cpu.gpr[4] = pc == Enable ? old | EE : old & ~EE;
        cpu.downcount -= 5;
    }
    cpu.gpr[3] = (old & EE) != 0;
    cpu.pc = cpu.lr & ~3u;
    return true;
}
} // namespace enhanced::interrupts
