// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/PropMovement.hpp"
#include "../runtime/Dispatch.hpp"
#include "PropGeometryFixture.hpp"
#include <cassert>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

namespace {
using namespace enhanced;
using prop_fixture::Object;
using prop_fixture::Box;
using props::movementCounters;
using props::refineMovement;
constexpr unsigned Stack = 0x81600000, Pair = Stack + 0x50, Hit = 0x8032d2c0,
                   Player = 0x80800000, Soldier = 0x80900000;
constexpr float HX = 1265.f / 512, HY = 1743.f / 512, HZ = 1937.f / 512;
static_assert(!dispatch::routed(0x8013429c));

struct Guest {
    unsigned char *ram;
    unsigned ram_size = 0x1800000, exception = 0, pc = 0x8013429c, lr = 0x8013429c;
    unsigned gpr[32]{};
};
struct Fixture {
    Session session;
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    play::Memory m{ram.data()};
    Guest cpu{ram.data()};
    unsigned actor, volume;

    explicit Fixture(bool player = true, bool reversed = false)
        : actor(player ? Player : Soldier), volume(actor + (player ? 0x1d0 : 0xff0)) {
        play::session = &session;
        session.logical = 12;
        prop_fixture::install(m);
        prop_fixture::dimensions(m, HX, HY, HZ);
        movementCounters = {};
        m.putWord(Player, 0x802e4d28);
        m.putWord(Soldier, 0x802e5498);
        m.putWord(0x803e6bc0, 1);
        m.putWord(0x803e6bcc, 0x2400);
        m.putWord(0x803e6bd0, Soldier - 16);
        m.putWord(Soldier - 16, 0x803e6bc0);
        m.putWord(Soldier - 8, 1);
        m.putWord(volume, player ? 0x802e9940 : 0x802e9520);
        m.put(volume + 12, player ? .54f : .45f);
        pose(2, -2.67f, -3.2f); // empty corner inside the original generator box
        m.put(0x802c4d48, .15f);
        m.putWord(0x80330b00, Hit);
        m.putWord(0x80330b08, 300);
        m.putWord(Stack + 0x3c, 0x8014ab00);
        m.putWord(Pair, Object);
        m.putWord(Pair + 4, actor);
        m.putWord(Pair + 16, (player ? 0 : 0x10000000) | (reversed ? 0x08000000 : 0x04000000));
        m.put(Pair + 20, .15f);
        m.putWord(Pair + 24, 2);
        m.putWord(Pair + 28, Hit);
        m.putWord(Pair + 32, 1);
        m.put(Hit + 4, -1);
        m.put(Hit + 32, -.25f);
        m.putWord(Hit + 40, 172);
        cpu.gpr[1] = Stack;
        cpu.gpr[3] = 2;
        cpu.gpr[27] = cpu.gpr[31] = Pair;
        cpu.gpr[28] = reversed ? volume : Box;
        cpu.gpr[30] = reversed ? Box : volume;
    }
    void pose(float x, float y, float z) {
        m.put(volume + 16, x);
        m.put(volume + 20, y);
        m.put(volume + 24, z);
        if (actor == Player) {
            m.put(volume + 32, x);
            m.put(volume + 36, y);
            m.put(volume + 40, z + 1.1f);
            m.put(volume + 56, 1.1f);
        }
    }
    ~Fixture() { play::session = nullptr; }
};

#ifndef CHECK_GAME_MODULE
void near(float value, float target) { assert(std::abs(value - target) < .0001f); }

void positions() {
    for (bool player : {false, true}) {
        for (bool reversed : {false, true}) {
            Fixture f(player, reversed);
            auto m = f.m;
            auto before = f.ram;
            refineMovement(f.cpu);
            assert(f.cpu.gpr[3] == 1 && m.word(Pair + 24) == 1);
            assert(movementCounters.clear == 1 && !movementCounters.contact);
            // The destructor still owns the one allocated contact.
            m.putWord(Pair + 24, 2);
            assert(!std::memcmp(before.data(), f.ram.data(), before.size()));

            f.cpu.gpr[3] = 2;
            const float side = HX * .36f;
            f.pose(side + .25f, -3.38f, -3.54f);
            refineMovement(f.cpu);
            assert(f.cpu.gpr[3] == 2 && m.word(Pair + 24) == 2);
            assert(movementCounters.contact == 1);
            near(m.number(Hit), 1);
            near(m.number(Hit + 4), 0);
            near(m.number(Hit + 8), 0);
            near(m.number(Hit + 16), player ? side + .25f - .54f : side);
            near(m.number(Hit + 32), .25f - (player ? .39f : .30f));
            assert(m.word(Hit + 40) == 172 && m.word(Pair + 28) == Hit && m.word(Pair + 32) == 1);

            // The original prediction margin also retains a near miss
            // with positive physical separation, for the next tick.
            f.pose(side + .42f, -3.38f, -3.54f);
            refineMovement(f.cpu);
            assert(f.cpu.gpr[3] == 2 && movementCounters.contact == 2);
            near(m.number(Hit + 32), .42f - (player ? .39f : .30f));

            // A walkable horizontal surface must yield an upward normal.
            f.pose(-1, -3.38f, -HZ * .64f + .25f);
            refineMovement(f.cpu);
            assert(f.cpu.gpr[3] == 2 && movementCounters.contact == 3);
            near(m.number(Hit + 8), 1);
            near(m.number(Hit + 32), .25f - (player ? .39f : .30f));
        }
    }
}

void guards() {
    auto unchanged = [](void (*disturb)(Fixture &), bool player = true) {
        Fixture f(player);
        disturb(f);
        auto before = f.ram;
        const auto status = f.cpu.gpr[3];
        refineMovement(f.cpu);
        assert(!std::memcmp(before.data(), f.ram.data(), before.size()) && status == f.cpu.gpr[3]);
        assert(!movementCounters.contact && !movementCounters.clear);
    };
    unchanged([](Fixture &) { play::session = nullptr; });
    unchanged([](Fixture &f) { f.session.logical = 0; });
    unchanged([](Fixture &f) { f.cpu.pc += 4; });
    unchanged([](Fixture &f) { f.cpu.lr -= 4; });
    unchanged([](Fixture &f) { f.cpu.exception = 1; });
    unchanged([](Fixture &f) { f.cpu.ram_size = 0; });
    unchanged([](Fixture &f) { f.cpu.gpr[3] = 1; });
    unchanged([](Fixture &f) { f.cpu.gpr[31] += 4; });
    unchanged([](Fixture &f) { f.cpu.gpr[30] += 64; });
    unchanged([](Fixture &f) { f.m.putWord(Stack + 0x3c, 0x8014a5e8); });
    unchanged([](Fixture &f) { f.m.putWord(Pair + 16, 0x84000000); });
    unchanged([](Fixture &f) { f.m.putWord(Pair + 28, Player); });
    unchanged([](Fixture &f) { f.m.putWord(Pair + 32, 2); });
    unchanged([](Fixture &f) { f.m.putWord(0x80330b00, 0); });
    unchanged([](Fixture &f) { f.m.putWord(0x80330b08, 299); });
    unchanged([](Fixture &f) { f.m.putWord(Hit + 44, Hit + 48); });
    unchanged([](Fixture &f) { f.m.putWord(Hit + 36, 0x80500200); });
    unchanged([](Fixture &f) { f.m.putWord(Object, 0x802e29f0); });
    unchanged([](Fixture &f) { f.m.putWord(0x802c1b2c, 1); });
    unchanged([](Fixture &f) { f.m.putWord(Soldier - 8, 0); }, false);
    unchanged([](Fixture &f) { f.m.putWord(Pair + 16, 0x24000000); }, false);
    unchanged([](Fixture &f) { f.m.put(f.volume + 24, NAN); });
    unchanged([](Fixture &f) { f.m.put(f.volume + 56, .25f); });
    unchanged([](Fixture &f) { f.m.put(Pair + 20, -.1f); });
    unchanged([](Fixture &f) { prop_fixture::name(f.m, prop_fixture::Class + 8, "DestructableOnObjective"); });
    unchanged([](Fixture &f) { prop_fixture::name(f.m, prop_fixture::Name, "1_1_Cargo_Net_Art_0"); });
}
#endif
} // namespace

#ifndef CHECK_GAME_MODULE
int main() {
    positions();
    guards();
}
#endif
#ifdef CHECK_GAME_MODULE
// Exercise CCollision::Test with a synthetic pair and the US executable's
// volume methods. Check both dispatch orders, radius restoration and the
// original destructor's ownership of contacts after a rejected collision.
int main(int argc, char **argv) {
    assert(argc == 2);
    auto lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    const auto *module = get();
    assert(module && module->abi_version == STATICRECOMP_ABI_VERSION &&
           module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION &&
           module->cpu_state_size == sizeof(CPUState) && !std::strcmp(module->game_id, "GR8E69"));
    for (bool player : {false, true})
        for (bool reversed : {false, true})
            for (bool gap : {false, true}) {
                Fixture f(player, reversed);
                auto m = f.m;
                if (!gap)
                    f.pose(HX * .36f + .25f, -3.38f, -3.54f);
                // Populate the few virtual table slots these pairs need.
                m.putWord(0x802e4920 + 0x94, 0x800a6304);
                m.putWord(0x802e4d28 + 0x94, 0x800ad1d4);
                m.putWord(0x802e5498 + 0x94, 0x800be2a4);
                m.putWord(0x802e95d0 + 0x24, 0x801384b0);
                m.putWord(0x802e95d0 + 0x34, 0x8013abe4);
                m.putWord(0x802e95d0 + 0x3c, 0x8013b2e8);
                m.putWord(0x802e95d0 + 0x94, 0x802798d8);
                m.putWord(0x802e95d0 + 0x9c, 0x802798e4);
                const auto table = m.word(f.volume);
                m.putWord(table + 0x24, player ? 0x80142718 : 0x80136b74);
                m.putWord(table + 0x2c, player ? 0x80142778 : 0x80136bd4);
                m.putWord(table + 0x94, player ? 0x80144ac8 : 0x80137dac);
                m.putWord(table + 0x9c, player ? 0x80144ac0 : 0x80137da4);
                m.putWord(0x802a7e40, 1);
                m.put(0x802a8064, 1);
                m.put(0x802a8068, -3.402823466e38f);
                m.put(0x802a8078, 1);
                m.putWord(0x80330b04, Hit);
                m.putWord(Hit, 0);
                const float radius = player ? .39f : .3f;
                m.put(f.volume + 12, radius);
                for (unsigned i = 0; i < 36; i += 4)
                    m.putWord(Pair + i, 0);
                m.putWord(Pair, reversed ? f.actor : Object);
                m.putWord(Pair + 4, reversed ? Object : f.actor);
                m.putWord(Pair + 16, player ? 0 : 0x10000000);
                m.put(Pair + 12, 1);

                CPUState c{};
                c.ram = f.ram.data();
                c.ram_size = f.ram.size();
                c.msr = 0x2000;
                c.gpr[1] = Stack + 0x38;
                c.gpr[3] = c.gpr[27] = Pair;
                c.pc = 0x80134084;
                constexpr unsigned End = 0x8014ab00;
                c.lr = End;
                for (unsigned i = 0; i < 2000 && c.pc != End; ++i) {
                    if (c.pc == 0x8013429c) {
                        assert(c.gpr[3] == 2 && m.word(Pair + 28) == Hit);
                        refineMovement(c);
                    }
                    assert(module->dispatch(&c, c.pc) && !c.exception);
                }
                assert(c.pc == End && c.gpr[3] == (gap ? 1u : 2u));
                assert(movementCounters.clear == gap && movementCounters.contact == !gap);
                assert(m.number(f.volume + 12) == radius && m.word(0x80330b0c) == 1);
                c.pc = 0x80133d10;
                c.gpr[3] = Pair;
                c.gpr[4] = 0;
                for (unsigned i = 0; i < 10 && c.pc != End; ++i)
                    assert(module->dispatch(&c, c.pc) && !c.exception);
                assert(c.pc == End && !m.word(Pair + 32));
                assert(m.word(0x80330b04) == Hit && !m.word(0x80330b0c));
            }
    dlclose(lib);
}
#endif
