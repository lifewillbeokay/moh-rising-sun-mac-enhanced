// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include <cstdint>

namespace enhanced::cache {
// The loader verifies that sorted, non-overlapping code ranges are tiled
// exactly by the module chunks. Only canonical MEM1 lines in the DOL have
// an identity runtime-to-linked mapping. Never infer data from dispatch
// table holes, which can represent code routed to the ARM64 backend.
template <class Module>
bool dataLine(const Module &module, std::uint32_t address, std::uint32_t length) {
    if (!dispatch::active || module.num_rel_modules || !module.num_code_ranges ||
        length != 32 || (address & 31) || address < 0x80000000 || address >= 0x81800000)
        return false;

    const auto *code = module.code_ranges;
    if (address >= code[module.num_code_ranges - 1].end)
        return true;
    for (std::uint32_t i = 0; i < module.num_code_ranges; ++i) {
        if (address < code[i].end)
            return address + 32 <= code[i].start;
    }
    return false;
}
} // namespace enhanced::cache
