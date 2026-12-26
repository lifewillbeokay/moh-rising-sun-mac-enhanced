// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include <cstdint>

namespace enhanced::gather {
constexpr std::uint32_t Port = 0xcc008000;
constexpr unsigned Line = 32;

// GR8E69 CParticleSystem::Render emits four sets of XYZ, RGBA and UV.
// Only the non-updating byte and float stores to -0x8000(r26) qualify.
// The address in r26 is still an input, checked on every execution.
constexpr unsigned particleStore(std::uint32_t pc, std::uint32_t inst) {
    if (pc < 0x80060eb0 || pc > 0x80060ff8 || (pc & 3) ||
        (inst & 0x1fffff) != 0x1a8000)
        return 0;
    return (inst >> 26) == 52 ? 4 : (inst >> 26) == 38 ? 1 : 0;
}

// Only the canonical GX port. Read live translation and watchpoint state on
// every store. Leave page aliases, other mappings and shadow writes to MMU.
template <class T, class State, class CanWrite>
inline bool append(bool active, std::uint32_t address, T value, State &state, bool recording,
                   CanWrite canWrite) {
    static_assert(sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4);
    if (address != Port || !active || recording || state.m_enable_dcache)
        return false;
    auto *out = state.gather_pipe_ptr;
    const auto *base = state.gather_pipe_base_ptr;
    // Let Dolphin perform the entire store if it can trigger a 32-byte burst,
    // including exceptions, FIFO wrap, spill handling and JIT invalidation.
    const auto count = reinterpret_cast<std::uintptr_t>(out) - reinterpret_cast<std::uintptr_t>(base);
    if (!base || count >= Line - sizeof(T) || !canWrite(address))
        return false;
    for (unsigned i = 0; i < sizeof(T); ++i)
        out[i] = static_cast<std::uint8_t>(value >> (8 * (sizeof(T) - i - 1)));
    state.gather_pipe_ptr = out + sizeof(T);
    return true;
}
} // namespace enhanced::gather
