// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Native60Systems.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

using namespace enhanced;
using namespace enhanced::native60::systems;

namespace {
using Behavior = layout::ai::Behavior;
#ifdef CHECK_GAME_MODULE
using Guest = CPUState;
#else
struct Guest {
    unsigned pc{}, lr{}, gpr[32]{};
    double fpr[32]{};
    unsigned char *ram{};
    unsigned ram_size{}, exception{}, host_call{};
};
#endif

constexpr unsigned Stack = 0x80800000, Actor = 0x80900000, BehaviorPtr = 0x80a00000;
struct Fixture {
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    play::Memory m{ram.data()};
    Guest cpu{};
    Session session;
    Fixture() {
        play::session = &session;
        session.single = session.native60Active = true;
        dispatch::active = true;
        cpu.pc = cpu.lr = FrequencyReturn;
        cpu.ram = ram.data();
        cpu.ram_size = ram.size();
        cpu.gpr[1] = Stack;
        cpu.gpr[3] = 10;
        cpu.gpr[26] = 1;
        cpu.gpr[29] = Actor;
        cpu.gpr[31] = BehaviorPtr;
        m.putWord(Stack + 20, UpdateReturn);
        m.putWord(BehaviorPtr + offsetof(Behavior, owner), Actor);
        m.putWord(BehaviorPtr + offsetof(Behavior, enabled), 1);
        m.putWord(BehaviorPtr + offsetof(Behavior, frames), 11);
    }
    void player() {
        namespace guest = layout::player;
        m.putWord(guest::PlayerCount, 1);
        m.putWord(guest::Scene + offsetof(guest::ScenePrefix, players), Actor);
        m.putWord(Actor + offsetof(guest::PlayerPrefix, flags), 0x80000000);
    }
    ~Fixture() {
        play::session = nullptr;
        dispatch::active = false;
    }
};

#ifndef CHECK_GAME_MODULE
void guards() {
    Fixture f;
    auto &c = f.cpu;
    const auto m = f.m;
    assert(boundary(FrequencyReturn) && !boundary(UpdateReturn));
    auto unchanged = [&] {
        const auto before = c;
        observe(c);
        assert(!std::memcmp(&before, &c, sizeof(c)));
    };
    auto reject = [&](auto &field, auto invalid) {
        const auto old = field;
        field = invalid;
        unchanged();
        field = old;
    };
    reject(play::session, nullptr);
    reject(dispatch::active, false);
    f.session.native60Active = false;
    unchanged();
    f.session.native60Active = true;
    f.session.single = false;
    unchanged();
    f.session.single = true;
    reject(c.pc, UpdateReturn);
    reject(c.lr, 0u);
    reject(c.ram, nullptr);
    reject(c.ram_size, 0x17fffffu);
    reject(c.host_call, 1u);
    reject(c.exception, 1u);
    reject(c.gpr[1], 0x817ffffcu);
    reject(c.gpr[26], 0u);
    reject(c.gpr[26], 2u);
    reject(c.gpr[27], 1u);
    reject(c.gpr[29], Actor + 4);
    reject(c.gpr[31], BehaviorPtr + 1);
    m.putWord(Stack + 20, 0);
    unchanged();
    m.putWord(Stack + 20, UpdateReturn);
    m.putWord(BehaviorPtr + offsetof(Behavior, enabled), 0);
    unchanged();
    m.putWord(BehaviorPtr + offsetof(Behavior, enabled), 1);
    auto before = f.ram;
    observe(c);
    assert(c.gpr[3] == 11 && c.lr == FrequencyReturn && c.pc == FrequencyReturn && f.ram == before);
    observe(c); // Re-entering the same boundary must not add a second field.
    assert(c.gpr[3] == 11);

    assert(boundary(MovementReturn));
    c.pc = c.lr = MovementReturn;
    c.gpr[31] = Actor;
    c.fpr[27] = 1;
    c.fpr[29] = -0.75;
    c.fpr[30] = 1.f / 127;
    unchanged(); // No live solo player.
    f.player();
    reject(c.gpr[17], 1u);
    reject(c.gpr[31], Actor + 4);
    reject(c.fpr[27], 2);
    reject(c.fpr[30], 0.);
    reject(c.lr, FrequencyReturn);
    f.session.native60Active = false;
    unchanged();
    f.session.native60Active = true;
    const auto path = Actor + offsetof(layout::player::PlayerPrefix, pathFlags);
    for (unsigned flag : {0x800000, 0x20000, 0x8000, 0x200}) {
        m.putWord(path, flag);
        unchanged();
    }
    m.putWord(path, 0);
    before = f.ram;
    observe(c);
    assert(f.ram == before && c.fpr[29] == -0.375 && c.fpr[30] == 0.5f / 127);
    unchanged();
}

void thresholds() {
    Fixture f;
    for (unsigned frequency : {0, 1, 2, 9, 10, 60, 61}) {
        for (unsigned field = 0; field <= 70; ++field) {
            f.cpu.gpr[3] = frequency;
            f.m.putWord(BehaviorPtr + offsetof(Behavior, frames), field);
            observe(f.cpu);
            const bool defer = (frequency == 10 || frequency == 60) && field == frequency + 1;
            assert(f.cpu.gpr[3] == frequency + defer);
        }
    }
}
#else
void translated(const char *file) {
    auto lib = dlopen(file, RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    const auto *module = get();
    assert(module && module->abi_version == STATICRECOMP_ABI_VERSION);
    assert(module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION && module->cpu_state_size == sizeof(Guest));
    assert(!std::strcmp(module->game_id, "GR8E69"));
    Fixture f;
    auto &cpu = f.cpu;
    auto m = f.m;
    auto begin = [&](unsigned pc, unsigned object, unsigned dt) {
        cpu = {};
        cpu.ram = f.ram.data();
        cpu.ram_size = f.ram.size();
        cpu.msr = 0x2000;
        cpu.gpr[1] = Stack;
        cpu.gpr[3] = object;
        cpu.fpr[1] = dt;
        cpu.pc = pc;
        cpu.lr = UpdateReturn;
    };
    auto step = [&] {
        if (boundary(cpu.pc))
            observe(cpu);
        assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
    };

    // Run CBehavior::Update with stubbed virtual frequency and score calls.
    constexpr unsigned Table = Actor + 0x1000, Query = 0x800e28e4, Score = 0x800e28ec;
    m.putWord(BehaviorPtr + offsetof(Behavior, table), Table);
    m.putWord(Table + 28, Query);
    m.putWord(Table + 36, Score);
    auto scores = [&](unsigned dt, unsigned frequency, bool native, bool force = false) {
        std::vector<unsigned> result;
        f.session.native60Active = native;
        m.putWord(BehaviorPtr + offsetof(Behavior, frames), 0);
        for (unsigned tick = dt; tick <= 620; tick += dt) {
            begin(0x800e2858, BehaviorPtr, dt);
            cpu.gpr[4] = cpu.gpr[26] = dt;
            cpu.gpr[5] = cpu.gpr[27] = force;
            cpu.gpr[29] = Actor;
            for (int i = 0; i < 16 && cpu.pc != UpdateReturn; ++i) {
                if (cpu.pc == Query || cpu.pc == Score) {
                    if (cpu.pc == Score)
                        result.push_back(tick);
                    cpu.gpr[3] = cpu.pc == Query ? frequency : 0;
                    cpu.pc = cpu.lr;
                } else {
                    step();
                }
            }
            assert(cpu.pc == UpdateReturn && cpu.gpr[1] == Stack);
        }
        return result;
    };
    for (unsigned frequency : {1, 10, 60}) {
        const auto stock = scores(2, frequency, false);
        const auto raw = scores(1, frequency, false);
        assert(!stock.empty() && !raw.empty());
        assert(stock.front() == (frequency == 1 ? 2 : frequency + 2));
        assert(raw.front() == frequency + 1);
        assert(scores(1, frequency, true) == stock);
        assert(scores(1, frequency, true, true).size() == 620);
    }

    // Reuse original GR8E69 routines with synthetic records and constants.
    // Stop at external calls to measure the actual time passed into each.
    constexpr unsigned Frame = 0x802c526c, AI = 0x80309bfc, Scene = 0x80c00000;
    constexpr unsigned Time = 0x80326d58, Bucket = 0x80326d54, TablePtr = 0x80326d48;
    constexpr unsigned Timers = Scene + 0x1000, Event = Scene + 0x2000;
    m.put(0x802a2278, 1.f / 60);
    m.put(0x8029e8cc, 1.f / 60);
    m.put(0x802a8958, 6);
    m.put(0x802a8968, 64);
    m.put(0x802a896c, 1);
    m.put(0x802a8970, 1.f / 64);
    m.putWord(0x802a6238, 0x43300000); // PPC signed integer to double bias
    m.putWord(0x802a623c, 0x80000000);
    for (unsigned dt : {2, 1}) {
        f.session.native60Active = dt == 1;
        m.put(AI + 4, 0);
        m.put(Time, 0);
        m.putWord(Bucket, 0);
        m.putWord(TablePtr, Timers);
        m.putWord(Timers + 8, Event);
        m.putWord(Event, 121); // Hold in bucket 1 until the timer wheel wraps.
        m.putWord(Event + 4, 49 << 16);
        m.putWord(Event + 8, Actor);
        double poseTime = 0, fastTicks = 0;
        unsigned slowSteps = 0, deliveries = 0;
        for (unsigned tick = dt; tick <= 180; tick += dt) {
            m.putWord(Frame, tick / dt);
            begin(0x800d84f8, AI, dt);
            for (int i = 0; i < 16 && cpu.pc != UpdateReturn; ++i)
                step();
            assert(cpu.pc == UpdateReturn && m.word(AI) == tick / dt);
            assert(std::abs(m.number(AI + 4) - tick / 60.f) < 0.00001f);

            begin(0x800a3428, Actor, dt);
            for (int i = 0; i < 16 && cpu.pc != 0x8007fef0; ++i)
                step();
            assert(cpu.pc == 0x8007fef0 && cpu.gpr[3] == Actor + 84);
            poseTime += cpu.fpr[1];

            begin(0x8011dee8, 0, dt);
            for (int i = 0; i < 64 && cpu.pc != UpdateReturn; ++i) {
                if (cpu.pc == 0x800f6d90) {
                    assert(cpu.gpr[3] == Actor && cpu.gpr[4] == 49);
                    assert(tick == (dt == 2 ? 122u : 121u));
                    ++deliveries;
                    cpu.pc = cpu.lr;
                } else if (cpu.pc == 0x8011e20c) {
                    assert(cpu.gpr[3] == Event && cpu.gpr[4] == Timers + 8);
                    m.putWord(cpu.gpr[4], 0);
                    cpu.pc = cpu.lr;
                } else {
                    step();
                }
            }
            assert(cpu.pc == UpdateReturn && m.number(Time) == tick && m.word(Bucket) == tick % 120);

            begin(0x80147c70, Scene, dt);
            for (int i = 0; i < 256 && cpu.pc != UpdateReturn; ++i) {
                if (cpu.pc == 0x8014a8c8 || cpu.pc == 0x8014a440) {
                    if (cpu.pc == 0x8014a8c8) {
                        assert(cpu.fpr[1] == 1);
                        ++slowSteps;
                    } else {
                        fastTicks += cpu.fpr[1];
                    }
                    cpu.gpr[3] = 0;
                    cpu.pc = cpu.lr;
                } else {
                    step();
                }
            }
            assert(cpu.pc == UpdateReturn && slowSteps == tick && fastTicks == tick);
        }
        assert(deliveries == 1 && std::abs(poseTime - 3) < 0.00001);
    }
    // Start at the return from the first movement axis query and drive
    // the actual CPlayerObject airborne branch to the speed clamp.
    f.player();
    m.putWord(0x8029f058, 0x43300000);
    m.putWord(0x8029f05c, 0x80000000);
    m.put(0x8029f060, 1.f / 127);
    m.put(0x8029f050, 0.1f);
    m.put(0x80306b40, 0.071f); // synthetic strafe speed
    auto steer = [&](unsigned dt, bool native) {
        f.session.native60Active = native;
        m.put(Actor + 576, 0);
        m.put(Actor + 580, 0);
        for (unsigned tick = dt; tick <= 4; tick += dt) {
            begin(0x800af440, 60, dt);
            cpu.cr = 1 << 13; // CR4 equal, airborne
            cpu.gpr[31] = Actor;
            cpu.gpr[30] = 0x80300000;
            cpu.fpr[27] = dt;
            for (int i = 0; i < 12 && cpu.pc != 0x800af6a4; ++i) {
                if (cpu.pc == 0x800d6f08) {
                    cpu.gpr[3] = -100;
                    cpu.pc = cpu.lr;
                } else {
                    step();
                }
            }
            assert(cpu.pc == 0x800af6a4);
        }
        return std::array<float, 2>{m.number(Actor + 576), m.number(Actor + 580)};
    };
    const auto stock = steer(2, false), raw = steer(1, false), corrected = steer(1, true);
    for (unsigned axis : {0, 1}) {
        assert(stock[axis] > 0 && std::abs(raw[axis] - 2 * stock[axis]) < 0.000001f);
        assert(std::abs(corrected[axis] - stock[axis]) < 0.000001f);
    }
    dlclose(lib);
}
#endif
} // namespace

#ifdef CHECK_GAME_MODULE
int main(int argc, char **argv) {
    assert(argc == 2);
    translated(argv[1]);
}
#else
int main() {
    guards();
    thresholds();
}
#endif
