// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EventLayout.hpp"
#include "Play.hpp"

namespace enhanced::soldiers {
using Address = std::uint32_t;
using play::Memory;
using layout::event::Allocator;
namespace player = layout::player;
using player::Factory;

// GR8E69 rev 0. Only change arguments on the original level setup path.
// Neither the level resource nor a restored game's live limit is patched.
constexpr Address InitFactory = 0x800ca3b0, Allocate = 0x801a8744, ComputeSize = 0x800f8330,
                  InitPool = 0x800f8370, CreatorsReady = 0x800f895c;
constexpr Address FactoryCall = 0x800caad8, ReserveCall = 0x800ef8d4, Requirements = 0x80126f18,
                  InitShared = 0x80127030, Advance = 0x80127044;
constexpr bool boundary(Address pc) {
    return pc == InitFactory || pc == Allocate || pc == ComputeSize || pc == InitPool || pc == CreatorsReady;
}

constexpr Address Soldiers = player::AnimFactory + offsetof(player::AnimFactoryPrefix, soldiers);
constexpr Address Responses = 0x8031d00c, Shared = 0x8032cde8, Active = 0x8032d014, Limit = 0x8032d018;
constexpr Address ScriptBase = 0x802c3514, ScriptUsed = 0x802c3518, ScriptSize = 0x802c351c;
constexpr unsigned Original = 15, Expanded = 20, SoldierBytes = 9216, NodeBytes = 12;
constexpr unsigned SharedOriginal = 25, SharedCount = SharedOriginal + Expanded - Original;
constexpr unsigned Payload = 268, Stride = Payload + 4;

// ComputeNeededSize always advances to the *next* 16-byte boundary, including
// for aligned sizes. The last four pools occupy one contiguous allocation.
constexpr unsigned bytes(unsigned stride, unsigned count) {
    return (stride * count / 16 + 1) * 16;
}
constexpr unsigned SharedBytes = bytes(Stride, SharedCount);
constexpr unsigned Tail = SharedBytes + bytes(96, 450) + bytes(160, 50) + bytes(80, 50);
constexpr unsigned CreatorBytes = bytes(76, 200) + Tail;

inline bool expandedFactory(Memory m) {
    return m.word(Soldiers + offsetof(Factory, count)) == Expanded &&
           m.word(Soldiers + offsetof(Factory, objectSize)) == SoldierBytes &&
           m.contains(m.word(Soldiers + offsetof(Factory, pool)),
                      Expanded * (SoldierBytes + sizeof(player::PoolRecord)));
}
inline bool expandedResponses(Memory m) {
    return m.word(Responses + 4) == Expanded && m.contains(m.word(Responses + 8), Expanded * NodeBytes);
}

// The script arena is reused on a quick restart. Verify the reservation
// actually made by the guest before giving the shared pool a larger extent.
inline bool reserved(Memory m, Address base) {
    const auto arena = m.word(ScriptBase), used = m.word(ScriptUsed), size = m.word(ScriptSize);
    return size <= 0x1800000 && m.contains(arena, size) && used >= CreatorBytes && used <= size &&
           base == arena + used - Tail;
}
inline bool sharedStorage(Memory m) {
    return m.word(Shared + offsetof(Allocator, count)) == SharedCount &&
           m.word(Shared + offsetof(Allocator, allocated)) <= SharedCount &&
           m.word(Shared + offsetof(Allocator, payloadWords)) == Payload / 4 &&
           m.word(Shared + offsetof(Allocator, strideWords)) == Stride / 4 &&
           m.word(Shared + offsetof(Allocator, totalWords)) == SharedBytes / 4 &&
           reserved(m, m.word(Shared + offsetof(Allocator, base)));
}

template <class Guest> void prepare(Guest &cpu) {
    if ((cpu.pc == Allocate && cpu.lr != ReserveCall) || (cpu.pc == InitFactory && cpu.lr != FactoryCall))
        return;
    if (!play::session || !cpu.ram || cpu.ram_size < 0x1800000 || cpu.exception)
        return;
    Memory m{cpu.ram};
    if (m.word(player::PlayerCount) != 1 || m.word(player::Multiplayer) || m.word(player::Coop) ||
        m.word(player::GameFlow + offsetof(player::FlowPrefix, levelIsShell)) ||
        m.progress().mission != 1)
        return;
    auto &r = cpu.gpr;
    // Quick restart runs AI and script setup with the level-ending flag
    // still set. Only the original cold factory call may grow the first pool.
    if (cpu.pc == InitFactory) {
        if (!m.leavingLevel() && r[3] == Soldiers && r[4] == SoldierBytes && r[5] == Original &&
            !m.word(Soldiers + offsetof(Factory, count)) && !m.word(Soldiers + offsetof(Factory, pool)) &&
            m.word(FactoryCall - 4) == 0x4bfff8dd)
            r[5] = Expanded;
        return;
    }
    if (!expandedFactory(m))
        return;
    if (cpu.pc == Allocate) {
        // CGrenadeResponseBehavior registers every soldier. reserve() uses
        // both the allocation byte count and a saved count to link its nodes.
        if (r[31] == Responses && r[4] == Original * NodeBytes &&
            r[5] == 16 && r[6] == 1024 && m.contains(r[1], 40) && m.word(r[1] + 12) == Original &&
            m.word(0x800ef880) == 0x3920000f && m.word(ReserveCall - 4) == 0x480b8e75) {
            r[4] = Expanded * NodeBytes;
            m.putWord(r[1] + 12, Expanded);
        }
        return;
    }
    if (!expandedResponses(m))
        return;
    if (cpu.pc == ComputeSize && r[3] == Shared && r[4] == Payload && r[5] == SharedOriginal && !r[6]) {
        // The same requirements function sizes the outer arena, then the
        // inner allocation. On restart the old script pool still counts its
        // occupants here. Only its storage must be valid until InitPool runs.
        if (cpu.lr == Requirements && m.contains(r[1], 24)) {
            const auto caller = m.word(r[1] + 20);
            const auto size = m.word(ScriptSize), used = m.word(ScriptUsed);
            if ((caller == 0x800f8650 && (!m.word(ScriptBase) || sharedStorage(m))) ||
                (caller == 0x80126fc8 && size >= CreatorBytes + 16 && size <= 0x1800000 &&
                 m.contains(m.word(ScriptBase), size) && used <= size - CreatorBytes - 16))
                r[5] = SharedCount;
        } else if (cpu.lr == Advance && sharedStorage(m)) {
            r[5] = SharedCount;
        }
    } else if (cpu.pc == InitPool && cpu.lr == InitShared && r[3] == Shared && r[5] == Payload &&
               r[6] == SharedOriginal && !r[7] && reserved(m, r[4])) {
        r[6] = SharedCount;
    } else if (cpu.pc == CreatorsReady && cpu.lr == CreatorsReady && m.word(Limit) == Original &&
               !m.word(Active) && sharedStorage(m) && !m.word(Shared + offsetof(Allocator, allocated)) &&
               m.word(Shared + sizeof(Allocator) + offsetof(Allocator, base)) ==
                   m.word(Shared + offsetof(Allocator, base)) + SharedBytes) {
        // Publish only after all three original allocators have finished.
        m.putWord(Limit, Expanded);
    }
}
} // namespace enhanced::soldiers
