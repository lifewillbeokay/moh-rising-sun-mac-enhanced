// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/CollisionProbes.hpp"
#include "../runtime/Dispatch.hpp"
#include <cassert>
#include <limits>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

using namespace enhanced;
using namespace enhanced::probes;

namespace {
constexpr Address Stack = 0x81600000, Player = 0x80800000;
struct Fixture {
    Session session;
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    Memory m{ram.data()};

    Fixture() {
        play::session = &session;
        session.logical = 12;
        m.putWord(0x802c1b3c, 1);
        m.putWord(0x803e6d98, Player);
        counters = {};
    }
    ~Fixture() { play::session = nullptr; }
};

#ifndef CHECK_GAME_MODULE
struct Guest {
    Address pc = Query, lr = LowerRay, gpr[32]{};
    double fpr[32]{};
    unsigned char *ram;
    unsigned ram_size = 0x1800000, exception = 0;

    explicit Guest(Fixture &f) : ram(f.ram.data()) {
        gpr[1] = Stack;
        gpr[3] = Stack + 0x18;
        gpr[4] = Stack + 8;
        gpr[29] = 3;
        fpr[1] = -1;
        f.m.put(Stack + 0x18, 3);
        f.m.put(Stack + 0x1c, 4);
    }
};

void rays() {
    Fixture f;
    for (auto style : {0u, 1u, 2u, 3u, 4u}) {
        Guest cpu(f);
        cpu.gpr[29] = style;
        assert(!intercept(cpu) && cpu.pc == Query && cpu.lr == LowerRay);
        assert(cpu.fpr[1] == ((style == 2 || style == 3) ? 5 : -1));
    }
    Guest cpu(f);
    cpu.lr = 0x800da774; // downward floor test
    cpu.fpr[1] = -0.8f;
    assert(!intercept(cpu) && cpu.fpr[1] == -0.8f);
    cpu.lr = LowerRay;
    cpu.fpr[1] = 2.5;
    assert(!intercept(cpu) && cpu.fpr[1] == 2.5);
    cpu.fpr[1] = -1;
    f.m.put(Stack + 0x18, 0);
    f.m.put(Stack + 0x1c, 0);
    assert(!intercept(cpu) && cpu.fpr[1] == -1);
    f.m.put(Stack + 0x18, std::numeric_limits<float>::quiet_NaN());
    assert(!intercept(cpu) && cpu.fpr[1] == -1);
    assert(counters.lower == 2);
}

void mixed() {
    Fixture f;
    Guest cpu(f);
    cpu.pc = cpu.lr = Visited;
    cpu.gpr[30] = Stack + 0xc0;
    cpu.gpr[31] = 1;
    f.m.putWord(Stack + 0xc0, 0x802e7850);
    auto test = [&](float wall, float depth, float shortened, float expected) {
        f.m.put(Stack + 0x128, wall);
        f.m.put(Stack + 0x12c, shortened);
        f.m.put(Stack + 0x54, depth);
        assert(!intercept(cpu) && cpu.pc == Visited && cpu.lr == Visited);
        assert(f.m.number(Stack + 0x128) == wall);
        assert(std::abs(f.m.number(Stack + 0x12c) - expected) < 1e-6f);
    };
    test(.4f, .4f, .32f, .4f); // prop behind wall
    test(.4f, .4f, .08f, .2f); // nearer prop
    test(10, .1f, .5f, 5);     // downward 100-unit teleport probe
    test(.4f, .4f, .4f, .4f);  // no prop hit
    test(-.4f, .5f, -.4f, -.4f);
    test(.4f, 0, .32f, .32f);
    test(.4f, std::numeric_limits<float>::quiet_NaN(), .32f, .32f);
    cpu.gpr[31] = 0; // no wall hit
    test(1, .4f, .8f, .8f);
    cpu.gpr[31] = 1;
    f.m.putWord(Stack + 0xc0, 0);
    test(.4f, .4f, .32f, .32f);
    assert(counters.mixed == 3);
}

void guards() {
    for (auto pc : {Query, Visited}) {
        assert(boundary(pc) && !dispatch::routed(pc));
        assert(dispatch::NeedsYieldCheck.at((pc - dispatch::FirstChunk) >> 12));
    }
    Fixture f;
    auto check = [&](auto change) {
        Guest cpu(f);
        change(cpu);
        assert(!intercept(cpu) && cpu.fpr[1] == -1);
    };
    check([](Guest &c) { c.gpr[1] = 0x817ffffc; });
    check([](Guest &c) { c.gpr[3] += 4; });
    check([](Guest &c) { c.lr = 0x800da670; });
    check([](Guest &c) { c.ram_size = 0; });
    check([](Guest &c) { c.exception = 1; });
    check([](Guest &c) { c.ram = nullptr; });
    check([&](Guest &) { f.m.putWord(0x802c1b30, 1); });
    f.m.putWord(0x802c1b30, 0);
    check([&](Guest &) { f.m.putWord(0x802c1b3c, 2); });
    f.m.putWord(0x802c1b3c, 1);
    check([](Guest &) { enabled = false; });
    enabled = true;
    check([&](Guest &) { f.session.logical = 0; });
    f.session.logical = 12;
    check([](Guest &) { play::session = nullptr; });
    assert(counters.lower == 0);
}
#else
// Drive the real PerformCollisionTest, line query, static-object visitor,
// FixTeleportLocation and DetectGround. Only the scene, volume hits and
// constants are synthetic. No instruction bytes or assets are included.
void translated(const char *file) {
    auto lib = dlopen(file, RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    const auto *module = get();
    assert(module && module->abi_version == STATICRECOMP_ABI_VERSION);
    assert(module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION && module->cpu_state_size == sizeof(CPUState));
    assert(!std::strcmp(module->game_id, "GR8E69"));

    Fixture f;
    auto m = f.m;
    constexpr Address World = 0x81000000, Prop = World + 0x100, Volume = World + 0x200,
                      Table = World + 0x300, Actor = World + 0x1000, End = 0x81500000,
                      GetVolume = End + 4, Hit = End + 8, GetId = End + 12;
    m.putWord(0x803e6d90 + 0x18, World);
    m.putWord(0x803e6d90 + 0x24, Prop);
    for (auto obj : {World, Prop, Volume})
        m.putWord(obj, Table);
    m.putWord(Table + 0x94, GetVolume);
    m.putWord(Table + 0x4c, Hit);
    m.putWord(Table + 0xec, GetId);
    m.putWord(0x802e7850 + 0x14, 0x800d8728);
    m.put(Actor + 0x50, 1); // right
    m.put(0x802a22b8, 1);
    m.put(0x802a22bc, -1);
    m.put(0x802a2620, 1);
    m.put(0x802a2628, 1.2f);
    m.put(0x802a262c, -1);
    m.put(0x802a2630, .4f);
    m.put(0x802a2634, -.4f);
    m.put(0x802a2638, -.8f);
    m.put(0x802a5f2c, 1);
    m.put(0x802a5f30, 100);
    m.put(0x802a5f34, -1);
    m.put(0x802a5f38, .5f);

    constexpr Address High = 0x800da670, Floor = 0x800da774, Teleport = 0x80117820,
                      DetectGround = 0x800a4270;
    auto run = [&](Address ray, float wall, float prop, bool fix, unsigned style = 3, bool floor = true) {
        enabled = fix;
        CPUState cpu{};
        cpu.ram = f.ram.data();
        cpu.ram_size = f.ram.size();
        cpu.msr = 0x2000;
        cpu.gpr[1] = Stack;
        cpu.gpr[3] = Actor;
        cpu.gpr[4] = 2;
        cpu.gpr[5] = style;
        cpu.fpr[1] = 1;
        m.put(Actor + 8, 10);
        cpu.pc = ray == Teleport ? 0x801177c8 : 0x800da27c;
        cpu.lr = End;
        Address current = 0;
        if (ray == DetectGround)
            cpu.pc = current = DetectGround; // animation calls the world volume directly
        for (int n = 0; n < 300 && cpu.pc != End; ++n) {
            if (cpu.pc == Query)
                current = cpu.lr;
            if (boundary(cpu.pc))
                assert(!intercept(cpu));
            switch (cpu.pc) {
            case GetVolume:
                cpu.gpr[3] = Volume;
                break;
            case GetId:
                cpu.gpr[3] = 5;
                break;
            case Hit: {
                const bool world = cpu.gpr[6] == 1;
                if (ray == DetectGround)
                    assert(world && cpu.lr == 0x800a4388);
                float depth = current == ray ? (world ? wall : prop) : -1;
                if (current == Floor && world && floor)
                    depth = .5f;
                cpu.gpr[3] = depth >= 0 ? 2 : 1;
                m.put(cpu.gpr[5] + 12, depth);
                break;
            }
            default:
                assert(module->dispatch(&cpu, cpu.pc));
                assert(!cpu.exception);
                continue;
            }
            cpu.pc = cpu.lr;
        }
        assert(cpu.pc == End && cpu.gpr[1] == Stack);
        return ray == Teleport ? m.number(Actor + 8) : float(cpu.fpr[1]);
    };

    assert(run(LowerRay, -1, .5f, false) == -1);
    assert(run(LowerRay, -1, .5f, true) == .5f);
    assert(run(LowerRay, -1, .5f, true, 2) == .5f);
    assert(run(LowerRay, -1, .5f, true, 1) == .5f);
    assert(run(LowerRay, -1, .5f, true, 0) == -1);
    assert(run(LowerRay, .5f, -1, true) == .5f);
    assert(run(High, -1, .5f, true) == .5f);
    assert(run(High, -1, -1, true) == -1);
    assert(run(High, -1, -1, true, 3, false) == 0);
    assert(std::abs(run(High, .4f, .8f, false) - .32f) < 1e-6f);
    assert(run(High, .4f, .8f, true) == .4f);
    assert(std::abs(run(LowerRay, .4f, .2f, true) - .2f) < 1e-6f);
    assert(run(Teleport, .1f, .2f, false) == 8.5f);
    assert(run(Teleport, .1f, .2f, true) == .5f);
    assert(run(Teleport, .1f, .05f, true) == 5.5f);

    // Slot 5 has a valid route but no loaded world collision below one
    // soldier. The next supported sample must clear the block.
    m.put(0x8029e9a0, 1);
    m.put(0x8029e9a4, 100);
    m.putWord(Actor + 0x294, 1); // gravity
    m.putWord(Actor + 0x298, 1); // ground check
    m.put(Actor + 0x100, 93);
    m.put(Actor + 0x104, 90);
    m.put(Actor + 0x108, -3);
    for (bool fix : {false, true}) {
        for (float world : {.5f, -1.f, -1.f, .5f}) {
            m.put(Actor + 0x1a0, -1);
            m.put(Actor + 0x1a4, 2);
            m.put(Actor + 0x1a8, -3);
            run(DetectGround, world, .25f, fix);
            const bool blocked = world < 0;
            assert(m.word(Actor + 0x2a0) == blocked);
            assert(m.number(Actor + 0x1a0) == (blocked ? 0 : -1));
            assert(m.number(Actor + 0x1a4) == (blocked ? 0 : 2));
            assert(m.number(Actor + 0x1a8) == (blocked ? 0 : -3));
            assert(m.number(Actor + 0x100) == 93 && m.number(Actor + 0x104) == 90 &&
                   m.number(Actor + 0x108) == -3);
        }
    }
    dlclose(lib);
}
#endif
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
#ifdef CHECK_GAME_MODULE
    translated(argv[1]);
#else
    const std::string_view test{argv[1]};
    if (test == "rays")
        rays();
    else if (test == "mixed")
        mixed();
    else if (test == "guards")
        guards();
    else
        return 1;
#endif
    return 0;
}
