// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Native60.hpp"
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
    int downcount{10};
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

void scheduleGuards() {
    using namespace layout::player;
    Fixture f;
    f.player();
    auto &c = f.cpu;
    auto m = f.m;
    assert(native60::boundary(ScheduleUpdate));
    c.pc = ScheduleUpdate;
    c.lr = 0x800f9590;
    c.fpr[31] = 1;
    const auto check = c.gpr[3] = 0x80326240;
    m.putWord(Stack + 12, 0x800f8a6c);
    m.putWord(check, 1);
    m.putWord(check + 12, 0x8011ac10);
    m.putWord(check + 16, 6);
    m.putWord(check + 20, 7);
    auto reject = [&] {
        assert(!deferSchedule(c) && c.pc == ScheduleUpdate && c.downcount == 10);
    };
    f.session.native60Active = false;
    reject();
    f.session.native60Active = true;
    c.lr = 0x800f959c;
    reject();
    c.lr = 0x800f9590;
    for (double dt : {0., 0.5, 2., 3.}) {
        c.fpr[31] = dt;
        reject();
    }
    c.fpr[31] = 1;
    for (float t : {-2.f, 1.f, 2.5f, 16777216.f}) {
        m.put(ScriptTime, t);
        reject();
    }
    m.put(ScriptTime, 12);
    for (unsigned addr : {Stack + 12, check, check + 12, check + 16, check + 20}) {
        auto saved = m.word(addr);
        m.putWord(addr, ~0u);
        reject();
        m.putWord(addr, saved);
    }
    for (auto addr : {Actor + offsetof(PlayerPrefix, hud.letterboxState),
                      Actor + offsetof(PlayerPrefix, deathTimer),
                      GameFlow + offsetof(FlowPrefix, levelEnding)}) {
        m.put(addr, 1);
        reject();
        m.putWord(addr, 0);
    }
    m.putWord(GameSettings + offsetof(SettingsPrefix, profile), BehaviorPtr);
    m.putWord(BehaviorPtr + offsetof(ProfilePrefix, save.mission), SavePrefix::LevelWon);
    reject();
    m.putWord(GameSettings + offsetof(SettingsPrefix, profile), 0);
    const auto before = f.ram;
    assert(deferSchedule(c) && c.pc == c.lr && c.downcount == 9 && f.ram == before);

    c.downcount = 10;
    c.pc = ScheduleUpdate;
    const auto search = c.gpr[3] = 0x80326224;
    m.putWord(search, 1);
    m.putWord(search + 12, 0x8011ab0c);
    m.putWord(search + 20, 1);
    m.putWord(search + 24, 5);
    reject(); // target check return
    c.lr = 0x800f9584;
    m.putWord(search + 24, 3); // co-op batch
    reject();
    m.putWord(search + 24, 5);
    m.putWord(search + 12, 0x8011ac10);
    reject();
    m.putWord(search + 12, 0x8011ab0c);
    assert(deferSchedule(c) && c.pc == c.lr);
}

void threatGuards() {
    using namespace layout::ai;
    Fixture f;
    auto &c = f.cpu;
    auto m = f.m;
    assert(native60::boundary(ThreatUpdate) && !dispatch::routed(ThreatUpdate));
    constexpr unsigned List = BehaviorPtr + offsetof(SoldierAI, threats);
    c.pc = ThreatUpdate;
    c.lr = SoldierReturn;
    c.gpr[3] = List;
    c.gpr[31] = BehaviorPtr;
    c.fpr[1] = c.fpr[31] = 1;
    m.putWord(List + offsetof(ThreatEvaluation, owner), BehaviorPtr);
    m.putWord(List + offsetof(ThreatEvaluation, count), 1);
    m.put(ScriptTime, 3);
    m.put(0x802c51ec, 1);
    auto reject = [&] {
        assert(!deferThreat(c) && c.pc == ThreatUpdate && c.downcount == 10);
    };
    reject(); // no player
    f.player();
    f.session.native60Active = false;
    reject();
    f.session.native60Active = true;
    for (auto *reg : {&c.lr, &c.gpr[3], &c.gpr[31]}) {
        *reg += 4;
        reject();
        *reg -= 4;
    }
    for (unsigned reg : {1, 31}) {
        c.fpr[reg] = 2;
        reject();
        c.fpr[reg] = 1;
    }
    for (unsigned addr : {List + 4, List + 0x3d0, 0x802c51ecu}) {
        const auto old = m.word(addr);
        m.putWord(addr, ~0u);
        reject();
        m.putWord(addr, old);
    }
    for (float t : {0.f, 2.f, 3.5f}) {
        m.put(ScriptTime, t);
        reject();
    }
    m.put(ScriptTime, 5);
    const auto before = f.ram;
    assert(deferThreat(c) && c.pc == c.lr && c.downcount == 9 && f.ram == before);
}

void shakeGuards() {
    Fixture f;
    f.player();
    auto &c = f.cpu;
    auto m = f.m;
    c.pc = ShakeCamera;
    c.lr = MountedReturn;
    c.gpr[3] = c.gpr[31] = Actor;
    c.gpr[4] = Actor + 0x284;
    c.gpr[5] = Actor + 0x288;
    c.fpr[1] = c.fpr[27] = 1;
    m.put(0x802c51ec, 1);
    m.put(ScriptTime, 3);
    const auto path = Actor + offsetof(play::PlayerPrefix, pathFlags);
    auto reject = [&] {
        assert(!mountedShake(c) && c.pc == ShakeCamera && c.downcount == 10 && c.fpr[1] == 1);
    };
    m.put(Actor + 0xd58, 0.5f);
    reject(); // on foot
    m.putWord(path, 0x8000);
    c.lr = 0x800b0a70; // AttemptUpdateFacing already uses single-field substeps
    reject();
    c.lr = MountedReturn;
    f.session.native60Active = false;
    reject();
    f.session.native60Active = true;
    for (unsigned reg : {3, 4, 5, 31}) {
        c.gpr[reg] += 4;
        reject();
        c.gpr[reg] -= 4;
    }
    m.put(0x802c51ec, 2); // slow motion
    reject();
    m.put(0x802c51ec, 1);
    m.put(Actor + 0xd58, 0);
    reject(); // inactive effect must still clear stale offsets
    m.put(Actor + 0xd7c + 28, 0.125f);
    const auto before = f.ram;
    assert(mountedShake(c) && c.pc == c.lr && c.downcount == 9 && f.ram == before);
    c.pc = ShakeCamera;
    m.put(ScriptTime, 4);
    assert(!mountedShake(c) && c.fpr[1] == 2 && c.fpr[27] == 1 && c.pc == ShakeCamera);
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
        if (native60::boundary(cpu.pc) && native60::intercept(cpu))
            return;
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
    // CAISoldierObject's last call runs the original 15-slot decay loop
    // including ClearSlot. Compare scores, count, reaction and top pointer.
    f.player();
    auto threats = [&](bool native, std::vector<unsigned> deltas) {
        constexpr unsigned Soldier = 0x80e00000, List = Soldier + 0x7b0;
        constexpr unsigned First = List + 0x10, Top = First + 14 * 64;
        f.session.native60Active = native;
        m.put(0x802a4ec0, 0.01f);
        m.putWord(List + 4, Soldier);
        m.putWord(List + 0x3d0, 2);
        m.putWord(List + 0x3d4, Top);
        for (unsigned slot : {First, Top}) {
            m.putWord(slot, 1);
            m.putWord(slot + 0x34, 1);
            m.put(slot + 0x3c, slot == Top ? 2.f : 0.01f);
        }
        unsigned tick = 0;
        float score = 2;
        for (unsigned i = 0; tick < 420; ++i) {
            const auto dt = deltas[i % deltas.size()];
            tick += dt;
            m.put(ScriptTime, tick);
            m.put(0x802c51ec, dt);
            begin(ThreatUpdate, List, dt);
            cpu.lr = SoldierReturn;
            cpu.fpr[31] = dt;
            cpu.gpr[31] = Soldier;
            for (int j = 0; j < 96 && cpu.pc != SoldierReturn; ++j)
                step();
            assert(cpu.pc == SoldierReturn && cpu.gpr[1] == Stack);
            if (!native || dt == 2 || !(tick & 1))
                score -= 0.01f;
            const auto calls = native ? tick / 2 : i + 1;
            assert(m.word(First) == (calls < 2)); // strict negative expiry
            assert(m.word(Top) == (score >= 0) && m.word(Top + 0x34) == m.word(Top));
            assert(m.number(Top + 0x3c) == (score < 0 ? 0.f : score));
            assert(m.word(List + 0x3d0) == m.word(First) + m.word(Top));
            assert(m.word(List + 0x3d4) == (score >= 0 ? Top : 0));
            if (score < 0)
                return tick;
        }
        return 0u;
    };
    const auto expiry = threats(false, {2});
    assert(expiry == 402 && threats(false, {1}) == expiry / 2);
    assert(threats(true, {1}) == expiry);
    assert(threats(true, {1, 1, 2}) == expiry);
    assert(threats(true, {1, 2, 1, 1, 2, 2, 1}) == expiry + 1); // jumps 401 -> 403

    // Run a real projectile sweep through a synthetic static plane. This
    // covers the local and world fibers and the extents used by broadphase.
    // As in CScene, retry the contact at its fractional collision time.
    auto sweep = [&](bool native, std::vector<unsigned> deltas) {
        constexpr unsigned Bullet = 0x80d00000, Extents = Bullet + 0x200;
        constexpr float Speed = 2, Plane = 11.5f;
        f.session.native60Active = native;
        for (unsigned i = 0; i < 4; ++i) {
            m.putWord(Bullet + 32 + 4 * i, Extents + 16 * i);
            m.put(Bullet + 112 + 20 * i, 1); // identity transform
        }
        m.put(0x802a8db8, -1);
        m.put(0x802a8dc0, 3.4028235e38f);
        m.put(0x802a8dc8, 3.4028235e38f);
        m.put(Bullet + 164, 0);
        m.put(Bullet + 176, 20);
        m.put(Bullet + 252, Speed);
        m.put(Bullet + 260, 20);
        m.put(Bullet + 264, -1);
        auto run = [&](unsigned pc, float dt) {
            begin(pc, Bullet, 0);
            cpu.fpr[1] = dt;
            for (int i = 0; i < 48 && cpu.pc != UpdateReturn; ++i)
                step();
            assert(cpu.pc == UpdateReturn && cpu.gpr[1] == Stack);
        };
        unsigned tick = 0;
        for (unsigned n = 0; tick < 6; ++n) {
            const auto dt = deltas[n % deltas.size()];
            run(0x8014de04, dt);
            const float start = Speed * tick;
            assert(m.number(Bullet + 84) == start && m.number(Bullet + 100) == start);
            assert(m.number(Bullet + 176) == 20 - tick - dt && m.number(Bullet + 260) == 20 - tick - dt);
            run(0x8014df18, dt);
            const float low = m.number(Extents + 40), high = m.number(Extents + 56);
            assert(low == start && high == start + dt * Speed && m.number(Bullet + 164) == high);
            if (low < Plane && high >= Plane) {
                const float contact = (Plane - low) / Speed;
                run(0x8014df18, contact);
                assert(m.number(Extents + 40) == start && m.number(Extents + 56) == Plane);
                assert(m.number(Bullet + 164) == Plane && tick + contact == 5.75f);
                return;
            }
            run(0x8014e0a8, dt);
            assert(m.number(Bullet + 84) == high);
            tick += dt;
        }
        assert(false);
    };
    sweep(false, {2});
    sweep(true, {1});
    sweep(true, {1, 2, 1, 2});

    // Run BSUtilUpdate, all eleven schedule calls and BSUpdateTimer.
    // Eight guards sharing five sight checks per batch exercise rotation
    // and the original DoTargetSearch one-shot reaction delay.
    f.player();
    m.put(0x802a54b4, 6);
    auto schedules = [&](bool native, std::vector<unsigned> deltas) {
        f.session.native60Active = native;
        constexpr unsigned Search = 0x80326224, Check = 0x80326240, Corpse = 0x8032625c;
        auto setup = [&](unsigned addr, unsigned callback, unsigned interval) {
            auto reg = Scene + 0x3000 + (addr - Search) * 16;
            m.putWord(addr, 1);
            m.putWord(addr + 4, 1);
            m.putWord(addr + 8, reg);
            m.putWord(addr + 12, callback);
            m.putWord(addr + 16, 0);
            m.putWord(addr + 20, interval);
            m.putWord(addr + 24, 5);
            m.putWord(reg, Actor);
            m.putWord(reg + 4, m.word(Actor + 36));
            m.putWord(reg + 28, reg);
        };
        setup(Search, 0x8011ab0c, 1);
        setup(Check, 0x8011ac10, 7);
        setup(Corpse, 0x8011ae78, 29);
        constexpr unsigned Guards = Scene + 0x4000, Records = Scene + 0x3000;
        constexpr unsigned VTable = Scene + 0x5000;
        m.putWord(VTable + 44, Query);
        m.putWord(VTable + 516, Score);
        m.putWord(Search + 4, 8);
        for (unsigned i = 0; i < 8; ++i) {
            const auto reg = Records + i * 44, object = Guards + i * 64;
            m.putWord(reg, object);
            m.putWord(reg + 4, i);
            m.putWord(reg + 8, 2 + (i & 1)); // alternate FOV and line of sight
            m.putWord(reg + 28, Records + ((i + 1) % 8) * 44);
            m.putWord(reg + 32, Records + ((i + 7) % 8) * 44);
            m.putWord(reg + 36, 1); // unregister on detection
            m.putWord(reg + 40, 49 << 16);
            m.putWord(object, VTable);
            m.putWord(object + 8, object);
            m.putWord(object + 32, object);
            m.putWord(object + 36, i);
        }
        m.put(Time, 0);
        m.putWord(Bucket, 0);
        unsigned elapsed = 0, checks = 0, searches = 0, corpses = 0, reactions = 0;
        for (unsigned n = 0; n < 120; ++n) {
            const unsigned dt = deltas[n % deltas.size()];
            begin(0x800f8a2c, 0, dt);
            for (int i = 0; i < 320 && cpu.pc != UpdateReturn; ++i) {
                switch (cpu.pc) {
                case Query: case Score: // synthetic scene and AI getters return this
                    cpu.pc = cpu.lr;
                    continue;
                case 0x800db430: case 0x800dbdc8: {
                    const unsigned index = searches < 8 ? searches : (searches - 8) % 7;
                    assert(cpu.gpr[3] == Guards + index * 64);
                    assert(cpu.pc == (index & 1 ? 0x800dbdc8u : 0x800db430u));
                    ++searches;
                    if (index != 7)
                        break;
                    m.putWord(cpu.gpr[4], 1);
                    m.putWord(cpu.gpr[4] + 8, Actor);
                    cpu.gpr[3] = 1;
                    cpu.pc = cpu.lr;
                    continue;
                }
                case 0x801339dc: // deterministic random multiplier
                    assert(cpu.gpr[4] == 1 && cpu.gpr[6] == 9);
                    cpu.gpr[4] = 4;
                    break;
                case 0x80122844: // scripted ReactionDelay
                    cpu.gpr[3] = 3;
                    cpu.pc = cpu.lr;
                    continue;
                case 0x8011e034: // capture the original timer request
                    assert(cpu.gpr[3] == 12 && cpu.gpr[4] == 49 && cpu.gpr[5] == Guards + 7 * 64);
                    assert(cpu.gpr[6] == Actor && cpu.gpr[7] == 1);
                    ++reactions;
                    break;
                case 0x8011ac10: ++checks; break;
                case 0x8011ae78: ++corpses; break;
                case 0x8011d920: case 0x800f7b50: // Event and message pumps
                case 0x801239c8: case 0x801272c4: // Proximity and object creation
                    break;
                default:
                    step();
                    continue;
                }
                cpu.gpr[3] = 0;
                cpu.pc = cpu.lr;
            }
            elapsed += dt;
            assert(cpu.pc == UpdateReturn && m.number(Time) == elapsed);
            const auto samples = native ? elapsed / 2 : n + 1;
            assert(checks == samples / 7 && corpses == samples / 29 && searches == samples * 5);
            assert(reactions == (samples >= 2) && m.word(Search + 4) == 8 - reactions);
        }
    };
    schedules(false, {2});
    schedules(false, {1});
    schedules(true, {1});
    schedules(true, {1, 2, 1, 1, 2, 2, 1});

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
    // Exercise ShakeCamera, both effect timers and Evaluate. Return the
    // positive endpoint from the original random calls for repeatability.
    assert(native60::boundary(ShakeCamera));
    m.put(0x8029f4dc, 0.25f);
    m.put(0x8029f4e8, 100000.f);
    m.putWord(Actor + offsetof(play::PlayerPrefix, pathFlags), 0x8000);
    auto shake = [&](bool native, std::vector<unsigned> deltas) {
        f.session.native60Active = native;
        m.put(Actor + 0x284, 0);
        m.put(Actor + 0x288, 0);
        for (unsigned offset : {0xd58, 0xd7c}) {
            m.put(Actor + offset, offset == 0xd58 ? 0.125f : 0.f);
            m.put(Actor + offset + 20, 100000.f);
            m.put(Actor + offset + 24, 0);
            m.put(Actor + offset + 28, 0);
        }
        unsigned elapsed = 0, draws = 0;
        for (unsigned n = 0; elapsed < 60; ++n) {
            const unsigned dt = deltas[n % deltas.size()];
            elapsed += dt;
            m.put(ScriptTime, elapsed);
            m.put(0x802c51ec, dt);
            begin(ShakeCamera, Actor, dt);
            cpu.lr = MountedReturn;
            cpu.gpr[4] = Actor + 0x284;
            cpu.gpr[5] = Actor + 0x288;
            cpu.gpr[31] = Actor;
            cpu.fpr[27] = dt;
            for (int i = 0; i < 40 && cpu.pc != MountedReturn; ++i) {
                if (cpu.pc == 0x80133a54) {
                    ++draws;
                    assert(cpu.fpr[1] == -0.03125 && cpu.fpr[2] == 0.03125);
                    cpu.fpr[1] = cpu.fpr[2];
                    cpu.pc = cpu.lr;
                } else {
                    step();
                }
            }
            const unsigned pairs = native ? elapsed / 2 : n + 1;
            const unsigned ticks = native ? 2 * pairs : elapsed;
            assert(cpu.pc == MountedReturn && cpu.gpr[1] == Stack && draws == 2 * pairs);
            assert(m.number(Actor + 0xd58 + 24) == ticks && m.number(Actor + 0xd7c + 24) == ticks);
            assert(m.number(Actor + 0x284) == 0.03125 * pairs && m.number(Actor + 0x288) == 0.03125 * pairs);
        }
        return draws;
    };
    assert(shake(false, {2}) == 60 && shake(false, {1}) == 120);
    assert(shake(true, {1}) == 60 && shake(true, {1, 2, 1, 1, 1}) == 60);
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
    scheduleGuards();
    threatGuards();
    shakeGuards();
    thresholds();
}
#endif
