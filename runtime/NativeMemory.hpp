// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Play.hpp"

namespace enhanced::native {
// Leave code, aliases, unaligned and external accesses to the module.
constexpr bool data(std::uint32_t address, std::uint32_t bytes) {
    return address >= 0x80295994 && address < 0x81800000 && !(address & 3) &&
           bytes <= 0x81800000 - address &&
           (address >= 0x8052b7e0 || address + bytes <= 0x80500000);
}

template <class Guest> inline void compare(Guest &cpu, unsigned result) {
    cpu.cr = (cpu.cr & 0x0fffffffu) | ((result | (cpu.xer >> 31)) << 28);
}

// Host float widening is exact here. Preserve signed zero, defer
// denormals, infinities and NaNs to the translated lfs and stfs.
constexpr bool simpleFloat(std::uint32_t raw) {
    raw &= 0x7fffffffu;
    return !raw || raw - 0x00800000u < 0x7f000000u;
}
} // namespace enhanced::native
