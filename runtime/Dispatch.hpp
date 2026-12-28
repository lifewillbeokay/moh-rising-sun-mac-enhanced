// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iterator>
#include <cstdint>
#include <string_view>

namespace enhanced::dispatch {
// Written once before starting the CPU. Classic always leaves this off.
inline bool enabled = false;
inline bool active = false; // Set on the CPU thread only after successful routing.
inline const bool optimize = !std::getenv("RISING_SUN_NO_DISPATCH_OPT");

struct Range {
    std::uint32_t start, end;
};

// Whole 4 KiB DolRecomp chunks from the GR8E69 rev 0 main executable.
// Keep the static translation for the scheduler, idle guards and game logic
// outside these ranges. End addresses are exclusive.
inline constexpr Range Hot[] = {
    {0x8005f6a0, 0x800646a0}, // particles
    {0x8006c6a0, 0x8006d6a0}, // material animation and glare
    {0x800706a0, 0x800846a0}, // collision geometry, transforms, skeletons and joints
    {0x800866a0, 0x800906a0}, // pose blending, playback and transitions
    {0x800a36a0, 0x800a96a0}, // scene object visibility and animation
    {0x800ba6a0, 0x800bb6a0}, // attachment transforms
    {0x800bd6a0, 0x800bf6a0}, // soldier update and AI
    {0x800c66a0, 0x800c76a0}, // world object queries
    // Keep 0x800d86a0 static for the Enhanced collision probe hooks.
    {0x800de6a0, 0x800df6a0}, // AI physics position and orientation
    {0x800e86a0, 0x800ea6a0}, // path bounds and traversal
    // Keep the two chunks containing the Enhanced navigation hooks static.
    {0x800ec6a0, 0x800ed6a0},
    // Keep the object creator chunk static for the shared soldier script pool.
    {0x801236a0, 0x801266a0}, // proximity walks, volumes and flex positions
    {0x8012d6a0, 0x801336a0},
    // Keep MathFunRandomReal static for the Native 60 muzzle flash clock.
    {0x801346a0, 0x8014b6a0}, // lighting, culling, collision sweeps and projectiles
    // The ARM64 JIT can follow the branch to the random call within CWeapon::Update.
    {0x8014c6a0, 0x8014f6a0},
    {0x801b66a0, 0x801cc6a0}, // mesh, compartment drawing and texture passes
    {0x801d56a0, 0x801f86a0}, // EAGL, matrix math and animation delta decoding
    {0x802056a0, 0x802076a0}, // sprite and shape lookup
    // Keep 0x80217d48 (THREAD_yieldticks) static. The worker idle check
    // runs on the static return to 0x801a81cc.
    {0x802186a0, 0x802196a0}, // memory copies
    {0x802276a0, 0x8022c6a0}, // mixer and decoding
    {0x802406a0, 0x8024a6a0}, // GX state and texture submission
    {0x8026e6a0, 0x802736a0}, // math and trigonometry
    {0x802786a0, 0x8027a6a0}, // reference lists and node transforms
    {0x802876a0, 0x8028a6a0}, // scene pairs and subvolumes
};

// The ARM64 dispatcher can skip the C++ return check only for validated
// fallback destinations. The first chunk starts at an offset within a page.
// Zero means that ShouldYieldAt would return false. Keep all other entries
// on the slow path, including unverified and invalidated static code.
inline constexpr std::uint32_t FirstChunk = Hot[0].start;
inline constexpr auto NeedsYieldCheck = [] {
    constexpr auto end = Hot[std::size(Hot) - 1].end;
    std::array<std::uint8_t, ((end - FirstChunk) >> 12)> checks{};
    for (auto &v : checks)
        v = 1;
    for (auto [a, b] : Hot)
        for (auto pc = a; pc < b; pc += 4096)
            checks[(pc - FirstChunk) >> 12] = 0;
    return checks;
}();
static_assert(NeedsYieldCheck.size() < 4096); // ARM64 CMP immediate

constexpr bool routed(std::uint32_t pc) {
    for (auto range : Hot)
        if (pc >= range.start && pc < range.end)
            return true;
    return false;
}

// GR8E69 rev 0 has 608 full 4 KiB chunks after a short first chunk. For
// these PCs the chunk index is arithmetic. The mask only describes routing,
// never verification, which changes whenever guest code is invalidated.
inline constexpr std::uint32_t MainStart = 0x800356a0, MainEnd = 0x802956a0;
inline constexpr auto StaticChunks = [] {
    std::array<std::uint8_t, (MainEnd - MainStart) / 4096> mask{};
    for (std::uint32_t i = 0; i < mask.size(); ++i)
        mask[i] = !routed(MainStart + (i << 12));
    return mask;
}();

// Called only after route() succeeds. Check every entry once, including
// holes, against the original table. RecompCore leaves that table immutable
// during Run(). An unexpected layout retains the original lookup path.
template <typename Table>
bool compactLayout(const Table &table, std::uint32_t ramSize, std::size_t states) {
    constexpr auto base = 0x80000000u;
    if (!optimize || ramSize < MainEnd - base || table.size() < (MainEnd - base) / 4 ||
        states <= StaticChunks.size())
        return false;
    for (std::size_t i = 0; i < StaticChunks.size(); ++i) {
        const int expected = StaticChunks[i] ? static_cast<int>(i + 1) : -1;
        const auto first = (MainStart - base) / 4 + i * 1024;
        for (std::size_t j = 0; j < 1024; ++j)
            if (table[first + j] != expected)
                return false;
    }
    return true;
}

constexpr bool inMain(std::uint32_t pc) { return pc - MainStart < MainEnd - MainStart; }

// Only for inMain() PCs after compactLayout(). Both reads are in bounds
// even for routed PCs. Keep these independent so neither load waits for the other.
template <typename States>
bool verifiedMain(std::uint32_t pc, const States &states, std::uint8_t verified) {
    const auto i = (pc - MainStart) >> 12;
    return StaticChunks[i] & (states[i + 1] == verified);
}

// The emitter already wrote dispatcher branches. Keep link records only for
// known ARM64-to-ARM64 edges. The runtime manages timing and invalidation
// of those links. Unlisted targets must still pass through ShouldYieldAt.
template <typename Block> bool prepareLinks(Block &block) {
    if (!active || !routed(block.effectiveAddress))
        return false;
    auto &edges = block.linkData;
    edges.erase(std::remove_if(edges.begin(), edges.end(),
                               [](const auto &edge) { return !routed(edge.exitAddress); }),
                edges.end());
    return true;
}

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
