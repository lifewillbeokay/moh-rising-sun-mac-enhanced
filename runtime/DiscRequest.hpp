// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include <cstddef>

namespace enhanced::disc {
// GR8E69 revision 0, g_SwapDiskCommandBlock in drivecheck.cpp. Offset
// descriptions only. Read the SDK block and its stack-based ID via MEM1.
constexpr uint32_t SwapBlock = 0x802f43f0;
struct CommandBlock {
    uint32_t next, previous, command, state, offset, length, address;
    uint32_t transferSize, transferred, id, callback, user;
};
static_assert(sizeof(CommandBlock) == 0x30 && offsetof(CommandBlock, command) == 8 &&
              offsetof(CommandBlock, state) == 12 && offsetof(CommandBlock, id) == 0x24);

// Motor stops also occur on retries. Only the game's own outstanding
// DVDChangeDiskAsync may advance the pair. B cancels the wait and disarms
// the cover interrupt. A manual insertion can beat the delayed callback.
inline bool requested(play::Memory mem, unsigned mounted, bool motorStopped, bool coverArmed,
                      bool inserting) {
    constexpr unsigned ChangeDisk = 3, MotorStopped = 7, WrongDisk = 6;
    if (!mem.ram || !motorStopped || !coverArmed || inserting || (mounted != 1 && mounted != 2))
        return false;
    if (mem.word(SwapBlock + offsetof(CommandBlock, command)) != ChangeDisk)
        return false;
    const auto state = mem.word(SwapBlock + offsetof(CommandBlock, state));
    if (state != MotorStopped && state != WrongDisk)
        return false;
    const auto id = mem.word(SwapBlock + offsetof(CommandBlock, id));
    return mem.contains(id, 32) && mem.word(id) == 0x47523845 && // GR8E
           mem.word(id + 4) == (0x36390000u | ((2u - mounted) << 8)); // 69, zero-based disc, rev 0
}
} // namespace enhanced::disc
