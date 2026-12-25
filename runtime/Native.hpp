// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include "Play.hpp"
#include <cstdint>
#include <cstring>

namespace enhanced::native {
// GR8E69 rev 0 only. The caller enters from a verified static chunk with
// lockstep, debugging, direct calls and the data cache off. One success
// replaces exactly one module dispatch. Keep every original CPU boundary.
inline bool enabled = false;

constexpr std::uint32_t TimeStart = 0x8025af9c, TimeRead = 0x8025afb8, TimeEnd = 0x8025afdc;
constexpr std::uint32_t Camera = 0x8012bdf0, AxisStride = 0x50;
constexpr std::uint32_t Fill = 0x80266778, FillLoop = 0x802667ac;

constexpr bool candidate(std::uint32_t pc) {
    return pc == TimeStart || pc == TimeRead || pc == TimeEnd ||
           pc == Fill || pc == FillLoop || pc - Camera <= 3 * AxisStride;
}

// Leave code, aliases, unaligned and external accesses to the module.
constexpr bool data(std::uint32_t address, std::uint32_t bytes) {
    return address >= 0x80295994 && address < 0x81800000 && !(address & 3) &&
           bytes <= 0x81800000 - address &&
           (address >= 0x8052b7e0 || address + bytes <= 0x80500000);
}

template <class Guest> inline void compare(Guest &cpu, unsigned result) {
    cpu.cr = (cpu.cr & 0x0fffffffu) | ((result | (cpu.xer >> 31)) << 28);
}

template <class Guest> inline bool systemTime(Guest &cpu, play::Memory mem) {
    auto &r = cpu.gpr;
    if (cpu.pc == TimeStart) {
        const auto sp = r[1] - 32;
        if (!data(sp, 40))
            return false;
        r[0] = cpu.lr;
        mem.putWord(sp + 36, r[0]);
        mem.putWord(sp, r[1]);
        mem.putWord(sp + 28, r[31]);
        mem.putWord(sp + 24, r[30]);
        mem.putWord(sp + 20, r[29]);
        r[1] = sp;
        cpu.lr = TimeRead;
        cpu.pc = 0x80257798; // OSDisableInterrupts
        cpu.downcount -= 7;
    } else if (cpu.pc == TimeRead) {
        // GXRuntime's mftbu/mftb read the same per-dispatch snapshot.
        // The upper words compare equal. Preserve both halves and the
        // final carry of addc/adde, including wrap through zero.
        r[31] = r[3];
        r[4] = static_cast<std::uint32_t>(cpu.timebase);
        r[6] = 0x80000000;
        r[5] = mem.word(0x800030dc);
        r[0] = mem.word(0x800030d8);
        const auto offset = (std::uint64_t(r[0]) << 32) | r[5];
        const auto sum = cpu.timebase + offset;
        r[29] = static_cast<std::uint32_t>(sum);
        r[30] = static_cast<std::uint32_t>(sum >> 32);
        compare(cpu, 2);
        cpu.xer = (cpu.xer & ~0x20000000u) | (sum < offset ? 0x20000000u : 0);
        cpu.lr = TimeEnd;
        cpu.pc = 0x802577c0; // OSRestoreInterrupts
        cpu.downcount -= 15;
    } else {
        const auto sp = r[1];
        if (!data(sp, 40))
            return false;
        const auto lr = mem.word(sp + 36);
        if (lr - 0x8025a6a0u < 4096)
            return false; // The translated return could continue within this chunk.
        r[4] = r[29];
        r[3] = r[30];
        r[0] = cpu.lr = lr;
        r[31] = mem.word(sp + 28);
        r[30] = mem.word(sp + 24);
        r[29] = mem.word(sp + 20);
        r[1] += 32;
        cpu.pc = lr & ~3u;
        cpu.downcount -= 10;
    }
    return true;
}

template <class Guest> inline bool cameraAxis(Guest &cpu, play::Memory mem) {
    // Position, right, up and forward. Retain the two temporary vectors
    // on the guest stack and the lfs result in both paired-single lanes.
    constexpr unsigned offsets[] = {128, 80, 96, 112};
    const auto index = (cpu.pc - Camera) / AxisStride;
    if (index >= 4 || cpu.pc != Camera + index * AxisStride || !(cpu.msr & 0x2000) ||
        cpu.lr - 0x8012b6a0u < 4096)
        return false;
    auto &r = cpu.gpr;
    const auto sp = r[1] - 40, src = r[3] + offsets[index], dst = r[4];
    constexpr unsigned base = 0x802a0000;
    const auto w = base + 30348 + 4 * index;
    if (!data(sp, 40) || !data(src, 12) || !data(dst, 12) ||
        (src < sp + 40 && src + 12 > sp) || (dst < sp + 40 && dst + 12 > sp) ||
        (w < sp + 40 && w + 4 > sp))
        return false;
    const auto x = mem.word(src), y = mem.word(src + 4), z = mem.word(src + 8);
    const auto pad = mem.word(w);
    // Use exact host widening only for finite normals and signed zeros.
    const auto simple = [](std::uint32_t raw) {
        raw &= 0x7fffffffu;
        return !raw || raw - 0x00800000u < 0x7f000000u;
    };
    if (!simple(x) || !simple(y) || !simple(z) || !simple(pad))
        return false;

    r[3] = src;
    r[9] = base;
    cpu.fpr[12] = cpu.ps1[12] = mem.number(src);
    cpu.fpr[11] = cpu.ps1[11] = mem.number(w);
    cpu.fpr[13] = cpu.ps1[13] = mem.number(src + 4);
    cpu.fpr[0] = cpu.ps1[0] = mem.number(src + 8);
    mem.putWord(sp, r[1]);
    for (auto slot : {sp + 8, sp + 24}) {
        mem.putWord(slot, x);
        mem.putWord(slot + 4, y);
        mem.putWord(slot + 8, z);
        mem.putWord(slot + 12, pad);
    }
    mem.putWord(dst, x);
    mem.putWord(dst + 4, y);
    mem.putWord(dst + 8, z);
    cpu.pc = cpu.lr & ~3u;
    cpu.downcount -= 20;
    return true;
}

template <class Guest> inline bool fill(Guest &cpu) {
    auto &r = cpu.gpr;
    const bool entry = cpu.pc == Fill;
    const auto address = entry ? r[3] : r[11];
    const auto count = r[5];
    const auto byte = r[4] & 255;
    const auto word = byte * 0x01010101u;
    if (!count || (count & 15) || !data(address, count) || cpu.lr - 0x802666a0u < 4096 ||
        (!entry && r[0] != word))
        return false;
    // The module yields on a taken back edge at >= 256 charged cycles.
    // Setup costs 13 cycles. Each group of four stores costs another 8.
    const auto bytes = std::min(count, entry ? 31u * 16 : 32u * 16);
    if (entry) {
        r[0] = word;
        r[4] = byte;
        r[9] = word & 0xffff0000u;
        cpu.downcount -= 13;
    }
    std::memset(cpu.ram + (address - 0x80000000u), byte, bytes);
    r[11] = address + bytes;
    cpu.downcount -= bytes / 2;
    if (bytes < count) {
        r[5] = count - bytes;
        compare(cpu, 4);
        cpu.pc = FillLoop;
    } else {
        r[5] = 0xffffffffu;
        r[9] = r[11];
        compare(cpu, 2);
        cpu.pc = cpu.lr & ~3u;
        cpu.downcount -= 7;
    }
    return true;
}

template <class Guest> inline bool handle(Guest &cpu) {
    if (!enabled || !dispatch::active || cpu.host_call || cpu.exception || cpu.downcount ||
        cpu.reserve_valid || !cpu.ram || cpu.ram_size < 0x1800000)
        return false;
    switch (cpu.pc) {
    case TimeStart:
    case TimeRead:
    case TimeEnd:
        return systemTime(cpu, {cpu.ram});
    case Fill:
    case FillLoop:
        return fill(cpu);
    default:
        return cameraAxis(cpu, {cpu.ram});
    }
}
} // namespace enhanced::native
