// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Native.hpp"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
using Guest = CPUState;
#else
struct Guest {
    unsigned gpr[32], pc, cr, lr, msr, xer, ram_size, exception;
    double fpr[32], ps1[32];
    std::uint64_t timebase;
    std::int64_t downcount;
    unsigned char *ram;
    bool reserve_valid;
    bool (*host_call)(Guest *, unsigned);
};
#endif

using namespace enhanced;
using namespace enhanced::native;
constexpr unsigned Stack = 0x81600000, Output = 0x80900000, Object = 0x80800000;
constexpr unsigned PCs[] = {TimeStart, TimeRead, TimeEnd, Camera, Camera + AxisStride,
                            Camera + 2 * AxisStride, Camera + 3 * AxisStride, Fill, FillLoop};
std::vector<unsigned char> ram(0x1800000);
play::Memory mem{ram.data()};

Guest setup(unsigned pc) {
    Guest cpu{};
    cpu.pc = pc;
    cpu.lr = 0x80100003;
    cpu.msr = 0x2000;
    cpu.ram = ram.data();
    cpu.ram_size = ram.size();
    cpu.gpr[1] = Stack;
    cpu.gpr[3] = Object;
    cpu.gpr[4] = Output;
    if (pc == Fill || pc == FillLoop) {
        cpu.gpr[3] = cpu.gpr[11] = Output;
        cpu.gpr[4] = 0xfead0134;
        cpu.gpr[0] = 0x34343434;
        cpu.gpr[5] = 64;
    }
    mem.putWord(Stack + 36, cpu.lr);
    return cpu;
}

#ifndef CHECK_GAME_MODULE
void timeTests() {
    auto cpu = setup(TimeStart);
    cpu.gpr[29] = 42;
    assert(handle(cpu));
    assert(cpu.pc == 0x80257798 && cpu.lr == TimeRead && cpu.downcount == -7);
    assert(mem.word(Stack - 32) == Stack && mem.word(Stack + 4) == 0x80100003);
    cpu.pc = TimeRead;
    cpu.downcount = 0;
    cpu.gpr[3] = 1;
    cpu.timebase = UINT64_MAX;
    cpu.xer = 0x80000001;
    cpu.cr = 0x01234567;
    mem.putWord(0x800030dc, 9);
    assert(handle(cpu));
    assert(cpu.pc == 0x802577c0 && cpu.lr == TimeEnd && cpu.downcount == -15);
    assert(cpu.gpr[29] == 8 && !cpu.gpr[30] && cpu.gpr[31] == 1);
    assert(cpu.cr == 0x31234567 && cpu.xer == 0xa0000001);
    cpu.pc = TimeEnd;
    cpu.downcount = 0;
    assert(handle(cpu));
    assert(cpu.pc == 0x80100000 && cpu.lr == 0x80100003 && cpu.downcount == -10);
    assert(cpu.gpr[4] == 8 && !cpu.gpr[3] && cpu.gpr[29] == 42 && cpu.gpr[1] == Stack);
}

void cameraTests() {
    for (unsigned i = 0; i != 4; ++i) {
        auto cpu = setup(Camera + i * AxisStride);
        const auto src = Object + (i == 0 ? 128 : 64 + 16 * i);
        mem.put(src, -1.5f);
        mem.putWord(src + 4, 0x80000000);
        mem.put(src + 8, 3.25f);
        mem.put(0x802a768c + 4 * i, 1.f);
        assert(handle(cpu));
        assert(cpu.pc == 0x80100000 && cpu.downcount == -20 && cpu.gpr[3] == src);
        assert(cpu.fpr[12] == -1.5 && cpu.ps1[12] == -1.5 && cpu.ps1[0] == 3.25);
        assert(mem.word(Stack - 40) == Stack && mem.number(Stack - 4) == 1);
        for (auto base : {Output, Stack - 32, Stack - 16})
            for (unsigned j = 0; j != 12; j += 4)
                assert(mem.word(base + j) == mem.word(src + j));
    }
}

void fillTests() {
    auto cpu = setup(Fill);
    cpu.gpr[5] = 1024;
    cpu.xer = 0x80000000;
    for (auto done : {496u, 1008u, 1024u}) {
        cpu.downcount = 0;
        assert(handle(cpu));
        assert(cpu.gpr[11] == Output + done);
        assert(cpu.downcount == (done == 496 ? -261 : done == 1008 ? -256 : -15));
        assert(cpu.pc == (done < 1024 ? FillLoop : 0x80100000));
        assert(cpu.cr == (done < 1024 ? 0x50000000 : 0x30000000));
        assert(mem.word(Output + done - 4) == 0x34343434 && !mem.word(Output + done));
    }
    assert(cpu.gpr[5] == UINT32_MAX && cpu.gpr[9] == Output + 1024);
}

void guards() {
    const auto reject = [](Guest cpu) {
        const auto saved = cpu;
        assert(!handle(cpu) && !std::memcmp(&cpu, &saved, sizeof(cpu)));
    };
    for (auto pc : PCs) {
        assert(candidate(pc) && !dispatch::routed(pc));
        auto cpu = setup(pc);
        enabled = false;
        reject(cpu);
        enabled = true;
        dispatch::active = false;
        reject(cpu);
        dispatch::active = true;
        const auto check = [&](auto field, auto value) {
            auto copy = cpu;
            copy.*field = value;
            reject(copy);
        };
        check(&Guest::downcount, -1);
        check(&Guest::reserve_valid, true);
        check(&Guest::exception, 1u);
        check(&Guest::ram, nullptr);
        check(&Guest::ram_size, 0x17fffffu);
        check(&Guest::host_call, +[](Guest *, unsigned) { return false; });
        check(&Guest::pc, pc + 4);
    }
    const auto before = ram;
    auto cpu = setup(TimeEnd);
    mem.putWord(Stack + 36, TimeRead);
    reject(cpu);
    mem.putWord(Stack + 36, cpu.lr);
    for (unsigned address : {0u, 0x80040000u, 0x80500100u, Output + 1, 0x817ffffcu,
                             0xc0800000u, 0xcc008000u, 0xfffffffcu}) {
        cpu = setup(TimeStart);
        cpu.gpr[1] = address;
        reject(cpu);
        cpu = setup(Fill);
        cpu.gpr[3] = address;
        reject(cpu);
        cpu = setup(Camera);
        cpu.gpr[4] = address;
        reject(cpu);
    }
    cpu = setup(Camera);
    cpu.msr = 0;
    reject(cpu);
    cpu = setup(Camera);
    cpu.gpr[4] = Stack - 12;
    reject(cpu);
    cpu = setup(Camera);
    cpu.lr = Camera;
    reject(cpu);
    cpu = setup(Camera);
    for (auto bits : {1u, 0x7f800000u, 0xff800001u}) {
        mem.putWord(Object + 128, bits);
        reject(cpu);
    }
    mem.putWord(Object + 128, 0);
    cpu = setup(FillLoop);
    cpu.gpr[0] = 42;
    reject(cpu);
    cpu = setup(Fill);
    for (auto bytes : {0u, 1u, 15u, 17u, 0xfffffff0u}) {
        cpu.gpr[5] = bytes;
        reject(cpu);
    }
    assert(before == ram);
}
#else
void checkRouting(const StaticRecompModuleDesc &module) {
    // Build RecompCore's initial lookup from the real module. A routed site
    // never reaches the C++ static dispatch where Native.hpp is installed.
    constexpr unsigned base = 0x80000000;
    std::vector<int> table(ram.size() / 4, -1);
    for (unsigned i = 0; i < module.num_chunk_ranges; ++i) {
        auto range = module.chunk_ranges[i];
        assert(range.start >= base && range.start < range.end && range.end <= base + ram.size());
        for (auto pc = range.start; pc < range.end; pc += 4)
            table[(pc - base) / 4] = i;
    }
    dispatch::active = dispatch::route(module, table);
    assert(dispatch::active);
    for (auto pc : PCs) {
        const int index = table[(pc - base) / 4];
        assert(index >= 0);
        const auto &chunk = module.chunk_ranges[index];
        assert(chunk.start <= pc && pc < chunk.end);
        for (unsigned i = 0; i < module.num_smc_ranges; ++i) {
            const auto &smc = module.smc_ranges[i];
            assert(chunk.end <= smc.start || smc.end <= chunk.start);
        }
    }
}

void compareModule(const StaticRecompModuleDesc &module) {
    std::mt19937 rng(0x6919);
    auto baseline = ram;
    play::Memory original{baseline.data()};
    for (auto pc : PCs) {
        for (unsigned i = 0; i < 4096; ++i) {
            auto cpu = setup(pc);
            for (auto &reg : cpu.gpr)
                reg = rng();
            for (auto &reg : cpu.fpr)
                reg = rng();
            for (auto &reg : cpu.ps1)
                reg = rng();
            cpu.gpr[1] = Stack;
            cpu.cr = rng();
            cpu.xer = rng();
            cpu.fpscr = rng();
            cpu.timebase = (std::uint64_t(rng()) << 32) | rng();
            cpu.lr = 0x80000000 | (rng() & 0xfffff);
            const auto seed = [&](unsigned addr, unsigned bits) {
                mem.putWord(addr, bits);
                original.putWord(addr, bits);
            };
            for (auto address : {0x800030d8u, 0x800030dcu, Stack + 20, Stack + 24, Stack + 28})
                seed(address, rng());
            seed(Stack + 36, cpu.lr);
            if (pc >= Camera && pc <= Camera + 3 * AxisStride) {
                cpu.gpr[3] = Object;
                cpu.gpr[4] = i & 1 ? Output : Object + 96;
                for (unsigned j = 80; j < 140; j += 4)
                    seed(Object + j, (rng() & 0x807fffff) | ((1 + rng() % 254) << 23));
                for (unsigned j = 0; j != 16; j += 4)
                    seed(0x802a768c + j, (i & 1) ? 0x80000000 : 0x3f800000);
            } else if (pc == Fill || pc == FillLoop) {
                cpu.gpr[3] = cpu.gpr[11] = Output;
                cpu.gpr[5] = 16 * (1 + i % 96);
                cpu.gpr[0] = (cpu.gpr[4] & 255) * 0x01010101u;
            }
            auto stock = cpu;
            stock.ram = baseline.data();
            assert(module.dispatch(&stock, pc) && !stock.exception);
            assert(candidate(pc) && handle(cpu));
            stock.ram = cpu.ram;
            assert(!std::memcmp(&cpu, &stock, sizeof(cpu)));
            for (auto address : {Stack - 64, Output - 16, Object + 64}) {
                auto off = address - 0x80000000;
                assert(!std::memcmp(ram.data() + off, baseline.data() + off, 1600));
            }
        }
        assert(baseline == ram);
        std::printf("%08x passed 4096 dispatch comparisons\n", pc);
    }
}

void benchmark(const StaticRecompModuleDesc &module) {
    using Clock = std::chrono::steady_clock;
    for (auto pc : PCs) {
        auto cpu = setup(pc);
        std::array<double, 7> stock{}, native{};
        unsigned checksum = 0;
        constexpr unsigned count = 150000;
        for (unsigned i = 0; i < stock.size() * 2; ++i) {
            const bool optimized = (i ^ (i >> 1)) & 1;
            auto start = Clock::now();
            for (unsigned j = 0; j != count; ++j) {
                cpu.pc = pc;
                cpu.downcount = 0;
                cpu.gpr[1] = Stack;
                cpu.gpr[3] = pc == Fill ? Output : Object;
                cpu.gpr[4] = Output | (pc == Fill || pc == FillLoop ? 0x34 : 0);
                cpu.gpr[5] = 256;
                cpu.gpr[11] = Output;
                cpu.timebase = j;
                if (optimized)
                    assert(candidate(cpu.pc) && handle(cpu));
                else
                    assert(module.dispatch(&cpu, pc));
                checksum += cpu.pc + cpu.gpr[29] + cpu.downcount;
            }
            (optimized ? native : stock)[i / 2] =
                std::chrono::duration<double, std::nano>(Clock::now() - start).count() / count;
        }
        std::sort(stock.begin(), stock.end());
        std::sort(native.begin(), native.end());
        std::printf("%08x median ns per dispatch, module %.2f, native %.2f (%08x)\n", pc,
                    stock[3], native[3], checksum);
    }
}
#endif

int main(int argc, char **argv) {
    enabled = dispatch::active = true;
#ifdef CHECK_GAME_MODULE
    assert(argc == 2 || argc == 3);
    auto *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    const auto *module = get();
    assert(module && module->abi_version == STATICRECOMP_ABI_VERSION);
    assert(module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION && module->cpu_state_size == sizeof(Guest));
    assert(!std::strcmp(module->game_id, "GR8E69"));
    checkRouting(*module);
    compareModule(*module);
    if (argc == 3 && !std::strcmp(argv[2], "--benchmark"))
        benchmark(*module);
    dlclose(lib);
#else
    assert(argc == 2);
    const std::string_view suite = argv[1];
    if (suite == "time")
        timeTests();
    else if (suite == "camera")
        cameraTests();
    else if (suite == "fill")
        fillTests();
    else {
        assert(suite == "guards");
        guards();
    }
#endif
}
