// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "InputLayout.hpp"
#include "NativeMemory.hpp"
#include "TriggerLayout.hpp"

namespace enhanced::native::engine {
// GR8E69 rev 0. One native entry corresponds to one verified static
// dispatch, including same-chunk calls. Returning false always leaves
// registers, RAM and cycle accounting untouched for the original module.
constexpr unsigned DeviceCount = 0x800d66b8, PortNumber = 0x800d6840;
constexpr unsigned GetValue = 0x800d6f08, EventTable = 0x800d5d38, GetValueReturn = 0x800d6800;
constexpr unsigned GetPosition = 0x80122c4c, PositionReturn = 0x80122c6c;
namespace padLayout = layout::input;
namespace trig = layout::trigger;
constexpr unsigned InputChunk = 0x800d66a0, TriggerChunk = 0x801226a0;

inline bool enabled = false, measure = false;
struct Counters {
    unsigned counts{}, ports{}, actions{}, devices{}, results{};
    unsigned positions{}, delegated{}, returns{}, fallback{};
};
inline Counters counters;

constexpr bool candidate(unsigned pc) {
    return pc == EventTable || pc == DeviceCount || pc == PortNumber || pc == GetValue ||
           pc == GetValueReturn || pc == GetPosition || pc == PositionReturn;
}
constexpr bool overlaps(unsigned a, unsigned n, unsigned b, unsigned m) {
    return a < b + m && b < a + n;
}

// The port number lives in the first byte of each device block.
// The device count follows the four blocks. Read guest data only, never
// poll the Mac again or bypass the game's current controller mappings.
template <class Guest> bool input(Guest &cpu, play::Memory mem) {
    auto &r = cpu.gpr;
    const unsigned pad = r[3];
    if (cpu.pc == EventTable) {
        if (!data(pad, sizeof(padLayout::Device)) || cpu.lr - 0x800d56a0u < 4096)
            return false;
        const unsigned code = cpu.ram[pad - 0x80000000u + padLayout::Port];
        r[0] = code & 128 ? 0xffffff00u | code : code;
        compare(cpu, code == 255 ? 2 : code & 128 ? 8 : 4); // signed code vs -1
        r[3] = code == 255 ? 0 : pad + padLayout::Events;
        cpu.downcount -= code == 255 ? 7 : 5;
        cpu.pc = cpu.lr & ~3u;
        if (measure)
            ++counters.devices;
        return true;
    }
    if (cpu.pc == GetValueReturn) {
        // Finish both nested calls only for the known local return.
        // Other callers may continue inside the translated input chunk.
        const unsigned sp = r[1];
        if (!data(sp, 32) || mem.word(sp + 12) != GetValue + 24)
            return false;
        const unsigned lr = mem.word(sp + 28);
        if (lr - InputChunk < 4096 ||
            (pad && (r[31] >= padLayout::EventCount || !data(pad, sizeof(padLayout::Device::events)))))
            return false;
        compare(cpu, pad ? 8 : 2); // non-null table is in high MEM1
        if (pad) {
            r[9] = pad + r[31] * sizeof(padLayout::Event);
            r[3] = mem.word(r[9] + padLayout::Value);
        }
        r[31] = mem.word(sp + 20);
        r[1] += 24;
        r[0] = cpu.lr = lr;
        cpu.pc = lr & ~3u;
        cpu.downcount -= pad ? 18 : 15;
        if (measure)
            ++counters.results;
        return true;
    }
    if (!data(pad, sizeof(padLayout::ManagerPrefix)) || cpu.lr - InputChunk < 4096)
        return false;
    if (cpu.pc == DeviceCount) {
        r[3] = cpu.ram[pad - 0x80000000u + padLayout::Count];
        cpu.pc = cpu.lr & ~3u;
        cpu.downcount -= 2;
        if (measure)
            ++counters.counts;
        return true;
    }
    if (r[4] >= padLayout::DeviceCount)
        return false;
    if (cpu.pc == PortNumber) {
        r[4] *= sizeof(padLayout::Device);
        r[3] = cpu.ram[pad - 0x80000000u + r[4] + padLayout::Port];
        cpu.pc = cpu.lr & ~3u;
        cpu.downcount -= 5;
        if (measure)
            ++counters.ports;
        return true;
    }
    const unsigned sp = r[1] - 24;
    if (r[5] >= padLayout::EventCount || !data(sp, 32) ||
        overlaps(sp, 32, pad, sizeof(padLayout::ManagerPrefix)))
        return false;
    // Both stack frames remain observable while the separate device
    // routine is running. Stop at that boundary even on a disconnected pad.
    mem.putWord(sp + 8, r[1]);
    mem.putWord(sp + 20, r[31]);
    mem.putWord(sp + 28, cpu.lr);
    mem.putWord(sp, sp + 8);
    r[0] = GetValue + 24;
    mem.putWord(sp + 12, r[0]);
    r[1] = sp;
    r[31] = r[5];
    r[4] *= sizeof(padLayout::Device);
    r[3] += r[4];
    cpu.lr = GetValueReturn;
    cpu.pc = EventTable;
    cpu.downcount -= 14;
    if (measure)
        ++counters.actions;
    return true;
}

// Resolve a legacy trigger position or delegate the FlexProp layout to
// the existing property routine. Never assume how a property is stored.
template <class Guest> bool position(Guest &cpu, play::Memory mem) {
    auto &r = cpu.gpr;
    if (cpu.pc == PositionReturn) {
        if (!data(r[1], 16))
            return false;
        const unsigned lr = mem.word(r[1] + 12);
        if (lr - TriggerChunk < 4096)
            return false;
        r[0] = cpu.lr = lr;
        r[1] += 8;
        cpu.pc = lr & ~3u;
        cpu.downcount -= 6;
        if (measure)
            ++counters.returns;
        return true;
    }
    const unsigned sp = r[1] - 8, trigger = r[3], dst = r[4];
    if (!data(sp, 16) || !data(trigger, sizeof(trig::Record)) || !data(dst, sizeof(trig::Vector)) ||
        overlaps(sp, 16, trigger, sizeof(trig::Record)) || overlaps(sp, 16, dst, sizeof(trig::Vector)) ||
        cpu.lr - TriggerChunk < 4096)
        return false;
    const unsigned flags = mem.word(trigger + trig::Flags);
    if (flags & trig::Flex) {
        mem.putWord(sp, r[1]);
        mem.putWord(sp + 12, cpu.lr);
        r[1] = sp;
        r[0] = flags;
        r[9] = trig::Flex;
        compare(cpu, 4);
        r[3] += trig::Properties;
        cpu.lr = PositionReturn;
        cpu.pc = 0x801267d8;
        cpu.downcount -= 8;
        if (measure)
            ++counters.delegated;
        return true;
    }
    const unsigned object = mem.word(trigger + trig::Properties);
    if (!(cpu.msr & 0x2000) || !data(object, sizeof(trig::LegacyPrefix)) ||
        overlaps(sp, 16, object, sizeof(trig::LegacyPrefix)))
        return false;
    const unsigned position = object + trig::LegacyPosition;
    const auto x = mem.word(position + offsetof(trig::Vector, x));
    const auto y = mem.word(position + offsetof(trig::Vector, y));
    const auto z = mem.word(position + offsetof(trig::Vector, z));
    if (!simpleFloat(x) || !simpleFloat(y) || !simpleFloat(z))
        return false;

    // Read all lanes before any destination store, including overlapping
    // vectors. Preserve the stack backchain, CR0 and both lfs lanes.
    cpu.fpr[13] = cpu.ps1[13] = mem.number(position + offsetof(trig::Vector, x));
    cpu.fpr[12] = cpu.ps1[12] = mem.number(position + offsetof(trig::Vector, y));
    cpu.fpr[0] = cpu.ps1[0] = mem.number(position + offsetof(trig::Vector, z));
    mem.putWord(sp, r[1]);
    mem.putWord(sp + 12, cpu.lr);
    mem.putWord(dst + offsetof(trig::Vector, z), z);
    mem.putWord(dst + offsetof(trig::Vector, x), x);
    mem.putWord(dst + offsetof(trig::Vector, y), y);
    r[0] = cpu.lr;
    r[9] = object;
    compare(cpu, 2);
    cpu.pc = cpu.lr & ~3u;
    cpu.downcount -= 18;
    if (measure)
        ++counters.positions;
    return true;
}

template <class Guest> bool handle(Guest &cpu, play::Memory mem) {
    if (!candidate(cpu.pc))
        return false;
    if (enabled && ((cpu.pc == GetPosition || cpu.pc == PositionReturn)
                        ? position(cpu, mem) : input(cpu, mem)))
        return true;
    if (measure)
        ++counters.fallback;
    return false;
}
} // namespace enhanced::native::engine
