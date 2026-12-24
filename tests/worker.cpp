// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic big-endian RAM. No runtime or personal game files required.
#include "../runtime/Worker.hpp"
#include <cassert>
#include <cstdint>
#include <vector>

using namespace classic::worker;
using u32 = std::uint32_t;

struct Guest {
    std::uint8_t *ram;
    u32 ram_size;
    u32 pc = ResumePC, lr = ResumePC;
    u32 msr = 0x9032, exception = 0, gpr[32] = {};
};
struct Processor {
    int downcount = 3000;
    u32 Exceptions = 0;
};

int main() {
    std::vector<std::uint8_t> ram(0x01800000);
    Guest cpu{ram.data(), static_cast<u32>(ram.size())};
    Processor ppc;
    auto write = [&](u32 addr, u32 value) {
        for (int i = 0; i < 4; ++i)
            ram.at(addr - 0x80000000 + i) = value >> (24 - 8 * i);
    };
    cpu.gpr[30] = Background;
    write(CurrentThread, Thread);
    write(Thread + 0x2d0, 31);
    write(Background + 0x3b0, 1);
    write(Background + 0x348, 0x81234560);
    write(Background + 0x358, 0x81234560);
    const auto check = [&] { return canIdle(cpu, ppc); };
    assert(check());

    auto refuse = [&](auto &field, auto value) {
        auto saved = field;
        field = value;
        assert(!check());
        field = saved;
        assert(check());
    };
    refuse(enabled, false);
    refuse(cpu.pc, ResumePC - 4);
    refuse(cpu.lr, ResumePC + 4);
    refuse(cpu.gpr[30], Background + 4);
    refuse(cpu.ram_size, 1024u);
    refuse(cpu.ram, nullptr);
    refuse(cpu.exception, 1u);
    refuse(cpu.msr, cpu.msr & ~0x8000u);
    refuse(ppc.Exceptions, 1u);
    refuse(ppc.downcount, -1);
    refuse(ppc.downcount, 0);

    auto refuseWord = [&](u32 addr, u32 value, u32 restore = 0) {
        write(addr, value);
        assert(!check());
        write(addr, restore);
        assert(check());
    };
    refuseWord(CurrentThread, Thread + 4, Thread);
    refuseWord(Thread + 0x2d0, 30, 31);
    refuseWord(RunQueueBits, 1);
    refuseWord(RunQueueBits, 0x80000000);
    refuseWord(Reschedule, 1);
    refuseWord(Background + 0x344, 0x81000000);             // current job
    refuseWord(Background + 0x358, 0x81234564, 0x81234560); // queued job
    refuseWord(Background + 0x3b0, 0, 1);                   // uninitialized
    refuseWord(Background + 0x3b4, 1);                      // exiting
}
