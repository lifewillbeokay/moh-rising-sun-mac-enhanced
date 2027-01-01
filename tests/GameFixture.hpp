// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "../runtime/Play.hpp"
#include <initializer_list>
#include <string_view>
#include <vector>

#ifdef CHECK_GAME_MODULE
#include "GuestModule.hpp"
using GuestCPU = CPUState;
#else
struct GuestCPU {
    unsigned pc{}, lr{}, gpr[32]{};
    double fpr[32]{};
    unsigned char *ram{};
    unsigned ram_size{}, exception{};
    std::int64_t downcount{};
};
#endif

// Match the guest memory independently of the production layout definitions.
struct GameFixture {
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    enhanced::play::Memory m{ram.data()};
    enhanced::Session session;
    GuestCPU cpu{};

    GameFixture(unsigned frame, unsigned player, unsigned stack = 0) {
        enhanced::play::session = &session;
        session.logical = frame;
        cpu.ram = ram.data();
        cpu.ram_size = ram.size();
        cpu.gpr[1] = stack;
        m.putWord(0x802c1b3c, 1);
        m.putWord(0x803e6d98, player);
    }
    ~GameFixture() { enhanced::play::session = nullptr; }
};

// Change just one guest word for each guard check, then restore it.
template <class Check> auto withChangedWord(enhanced::play::Memory m, Check check) {
    return [m, check](unsigned field, unsigned value) {
        const auto original = m.word(field);
        m.putWord(field, value);
        check();
        m.putWord(field, original);
    };
}

template <class... Args> struct GameCase {
    std::string_view name;
    void (*test)(Args...);
};

template <class... Args>
int runCase(int argc, char **argv, std::initializer_list<GameCase<Args...>> cases,
            void (*module)(const char *) = nullptr, Args... args) {
    if (argc != 2)
        return 1;
    for (auto [name, test] : cases) {
        if (name == argv[1]) {
            test(args...);
            return 0;
        }
    }
    if (!module)
        return 1;
    module(argv[1]);
    return 0;
}
