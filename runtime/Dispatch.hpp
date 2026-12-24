// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace enhanced::dispatch {
// Written once before starting the CPU. Classic always leaves this off.
inline bool enabled = false;

struct Range {
    std::uint32_t start, end;
};

// Whole 4 KiB DolRecomp chunks from the GR8E69 rev 0 main executable.
// Keep the static translation for the scheduler, idle guards and game logic
// outside these ranges. End addresses are exclusive.
inline constexpr Range Hot[] = {
    {0x8005f6a0, 0x800616a0}, // particles
    {0x801b66a0, 0x801c86a0}, // mesh and compartment drawing
    {0x801d96a0, 0x801ed6a0}, // EAGL including animation and matrix math
    {0x802416a0, 0x8024a6a0}, // GX state and texture submission
};

// Both the static dispatch loop and the ARM64 backend's return-to-static
// check use this table. A missing entry runs from live guest RAM through
// RecompCore's existing JIT. Leave the module, hashes and cache invalidation
// machinery intact. Validate the complete layout before changing any entry.
template <typename Module, typename Table> bool route(const Module &module, Table &table) {
    constexpr std::uint32_t Base = 0x80000000;
    constexpr std::uint32_t Chunk = 4096;
    if (std::string_view(module.game_id) != "GR8E69" || module.num_rel_modules)
        return false;
    for (auto [start, end] : Hot) {
        if ((end - Base) / 4 > table.size())
            return false;
        for (auto pc = start; pc < end; pc += Chunk) {
            const auto i = table[(pc - Base) / 4];
            if (i < 0 || static_cast<std::uint32_t>(i) >= module.num_chunk_ranges ||
                module.chunk_ranges[i].start != pc || module.chunk_ranges[i].end != pc + Chunk)
                return false;
        }
    }
    for (auto [start, end] : Hot)
        std::fill(table.begin() + (start - Base) / 4, table.begin() + (end - Base) / 4, -1);
    return true;
}
} // namespace enhanced::dispatch
