// SPDX-License-Identifier: GPL-3.0-or-later
#include "DispatchMemory.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using namespace enhanced::dispatch;
using u32 = std::uint32_t;
constexpr u32 Base = 0x80000000, RamSize = 24 * 1024 * 1024;
constexpr std::uint8_t Verified = 1;

struct Lookup {
    std::vector<int> table = std::vector<int>(RamSize / 4, -1);
    std::vector<std::uint8_t> states = std::vector<std::uint8_t>(StaticChunks.size() + 1, Verified);
    u32 ram = RamSize, exram = 0;
    bool compact = false;

    Lookup() {
        struct Module {
            const char *game_id = "GR8E69";
            u32 num_rel_modules = 0, num_chunk_ranges = StaticChunks.size() + 1;
            Range chunk_ranges[StaticChunks.size() + 1]{};
        } module;
        for (u32 i = 1; i < module.num_chunk_ranges; ++i) {
            const auto pc = MainStart + (i - 1) * 4096;
            module.chunk_ranges[i] = {pc, pc + 4096};
            std::fill_n(table.begin() + (pc - Base) / 4, 1024, static_cast<int>(i));
        }
        assert(route(module, table));
        compact = compactLayout(table, ram, states.size());
    }

    // Mirror the pinned fast_dispatchable_at address lookup. Keep the
    // baseline and candidate on the same storage and in the same binary.
    template <bool Fast> [[gnu::noinline]] bool at(u32 pc) const {
        if (table.empty())
            return false;
        if (Fast && compact && inMain(pc))
            return verifiedMain(pc, states, Verified);
        int index = -1;
        if (pc >= Base && pc < Base + ram)
            index = (pc - Base) >> 2;
        else if (pc >= 0x90000000 && pc < 0x90000000 + exram)
            index = (ram >> 2) + ((pc - 0x90000000) >> 2);
        if (index < 0 || index >= static_cast<int>(table.size()))
            return false;
        const int chunk = table[index];
        return chunk >= 0 && states[chunk] == Verified;
    }
};

void checkLookup(Lookup &lookup) {
    assert(lookup.compact == optimize);
    for (u32 pc : {0u, MainStart - 1, MainEnd, 0x80500000u, 0x90000000u, 0xc00356a0u, ~0u}) {
        assert(!inMain(pc));
        assert(lookup.at<false>(pc) == lookup.at<true>(pc));
    }
    for (auto state : {0, 1, 2, 0, 1}) {
        std::fill(lookup.states.begin(), lookup.states.end(), state);
        for (auto pc = MainStart; pc < MainEnd; pc += 4) {
            assert(inMain(pc));
            assert(lookup.at<false>(pc) == lookup.at<true>(pc));
        }
    }
    // A single unverified page must not change its neighbours.
    lookup.states[2] = 0;
    assert(lookup.at<true>(MainStart + 4095));
    assert(!lookup.at<true>(MainStart + 4096));
    assert(lookup.at<true>(MainStart + 8192));
    lookup.states[2] = Verified;
    for (auto pc : {MainStart + 2048, Hot[0].start + 24, MainEnd - 4}) {
        auto &entry = lookup.table[(pc - Base) / 4];
        const auto old = entry;
        entry = 0;
        assert(!compactLayout(lookup.table, RamSize, lookup.states.size()));
        entry = old;
    }
    assert(!compactLayout(lookup.table, MainEnd - Base - 4, lookup.states.size()));
    assert(!compactLayout(lookup.table, RamSize, lookup.states.size() - 1));
    assert(!compactLayout(std::vector<int>{}, RamSize, lookup.states.size()));
}

struct Guest { double fpr[32], ps1[32]; };
struct Pair { std::uint64_t ps0, ps1; };

void checkPairs() {
    std::mt19937_64 random(0x800356a0);
    for (auto routedCPU : {false, true}) {
        active = routedCPU;
        for (int n = 0; n < 1024; ++n) {
            Guest in{}, out{};
            Pair pairs[32]{};
            for (auto *array : {in.fpr, in.ps1}) {
                for (int i = 0; i < 32; ++i) {
                    const auto bits = random();
                    std::memcpy(&array[i], &bits, 8);
                }
            }
            syncPairs<true>(in, pairs);
            for (int i = 0; i < 32; ++i) {
                assert(!std::memcmp(&pairs[i].ps0, &in.fpr[i], 8));
                assert(!std::memcmp(&pairs[i].ps1, &in.ps1[i], 8));
            }
            syncPairs<false>(out, pairs);
            assert(!std::memcmp(&in, &out, sizeof(in)));
        }
    }
}

// Warm both paths and alternate order. No machine-dependent timing gate.
template <typename Run> void compare(const char *label, int count, Run run) {
    using Clock = std::chrono::steady_clock;
    double times[2][9]{};
    const auto expected = run(false);
    assert(expected == run(true));
    for (int n = 0; n < 9; ++n) {
        for (bool fast : {n % 2 == 0, n % 2 != 0}) {
            const auto start = Clock::now();
            const auto result = run(fast);
            const auto duration = Clock::now() - start;
            assert(result == expected);
            times[fast][n] = std::chrono::duration<double, std::nano>(duration).count() / count;
        }
    }
    for (auto &row : times)
        std::sort(std::begin(row), std::end(row));
    std::printf("%s: %.3f -> %.3f ns/op (%.2fx)\n", label, times[0][4], times[1][4],
                times[0][4] / times[1][4]);
}

void benchmark(const Lookup &lookup) {
    constexpr int count = 1 << 17, repeats = 16;
    std::mt19937 random(0x4752);
    std::vector<u32> pcs(count);
    for (auto &pc : pcs)
        pc = MainStart + 4 * (random() % ((MainEnd - MainStart) / 4));
    compare("Uniform dispatch", count * repeats, [&](bool fast) {
        auto at = fast ? &Lookup::at<true> : &Lookup::at<false>;
        u32 sum = 0;
        for (int n = 0; n < repeats; ++n)
            for (auto pc : pcs)
                sum += (lookup.*at)(pc);
        return sum;
    });
    Guest in{}, out{};
    Pair pairs[32]{};
    compare("32 paired registers round trip", count, [&](bool fast) {
        active = fast;
        for (int i = 0; i < count; ++i) {
            in.fpr[i % 32] = i;
            syncPairs<true>(in, pairs);
            syncPairs<false>(out, pairs);
            // Both buffers must be materialized on every trip.
            asm volatile("" : : "r"(pairs), "r"(&out) : "memory");
        }
        return out.fpr[31];
    });
}

int main(int argc, char **argv) {
    assert(optimize == (std::getenv("RISING_SUN_NO_DISPATCH_OPT") == nullptr));
    Lookup lookup;
    checkLookup(lookup);
    checkPairs();
    if (argc == 2 && std::string_view(argv[1]) == "--bench") {
        assert(optimize);
        benchmark(lookup);
    }
}
