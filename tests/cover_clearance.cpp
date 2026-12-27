// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/CoverClearance.hpp"
#include "../runtime/Dispatch.hpp"
#include "SceneryFixture.hpp"
#include <cassert>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

namespace {
using namespace enhanced;
using namespace enhanced::cover;
constexpr Address AI = 0x80804000, Actor = 0x80806000, Stack = 0x80808000,
                  Trigger = 0x80809000, Data = 0x8080a000, Profile = 0x80900000;
struct Guest {
    Address pc{}, lr{}, gpr[32]{};
    unsigned char *ram = nullptr;
    unsigned ram_size = 0x1800000, exception = 0;
};

struct Fixture {
    Session session;
    Guest cpu;
    std::vector<unsigned char> ram = std::vector<unsigned char>(cpu.ram_size);
    Memory m{ram.data()};

    Fixture() {
        cpu.ram = ram.data();
        play::session = &session;
        session.logical = 1;
        counters = {};
        m.putWord(0x802c1b3c, 1);
        m.putWord(0x803e6d98, 0x80800000);
        m.putWord(0x802f80c8, Profile);
        m.putWord(Profile + 0x31664, 0x01030000);
        m.putWord(AI + 0x598, 0x01040001);
        m.putWord(AI + 8, Actor);
        m.put(AI + 0x730, 10);
        m.put(Actor + 0x4c, 1);
        m.putWord(AI + 0xd10, AI);
        m.putWord(AI + 0xd18, 1);
        m.putWord(AI + 0xd1c, 0x802e8180);
        m.putWord(0x8031cf20, 20);
        m.putWord(0x8031cf24, 1);
        m.putWord(Trigger + 8, Data);
        m.putWord(Data + 8, 96);
        m.putWord(Data + 80, 1);
        // Raw trigger and the actual adjusted walk destination deliberately differ.
        navigation::write(m, Data + 48, {3, 2, 5});
        navigation::write(m, Stack + 8, {1, 2, 5});
        wall(0.8f, 1.0f);
    }
    ~Fixture() { play::session = nullptr; }
    void wall(float bottom, float top, float offset = 0.1f, unsigned flags = 0) {
        scenery_fixture::wall(m, 1 + offset, 1, 1 + offset, 3, 5 + bottom, 5 + top, flags);
    }
    template <class CPU> void prepare(CPU &c, Address pc) {
        c.pc = c.lr = pc;
        c.gpr[1] = Stack;
        c.gpr[3] = pc == Provided;
        c.gpr[pc == Provided ? 26 : 27] = AI;
        c.gpr[pc == Provided ? 30 : 31] = Trigger;
    }
    bool rejects(Address pc = Provided) {
        prepare(cpu, pc);
        assert(!intercept(cpu));
        assert(cpu.pc == pc && cpu.lr == pc && cpu.gpr[1] == Stack);
        return cpu.gpr[3] != unsigned(pc == Provided);
    }
};

constexpr Address Player = 0x80800000, Previous = Trigger + 0x100, OldData = Data + 0x100,
                  Follow = 0x80810000, Enemy = 0x80818000;

struct Combat : Fixture {
    Combat() {
        wall(0, 2, 4);
        m.putWord(companions::Follow, Follow);
        m.putWord(Follow, Follow + 64);
        std::memcpy(ram.data() + (Follow - 0x80000000) + 72, "BuddyFollow", 12);
        m.putWord(AI + 12, Follow + 256);
        m.putWord(AI + 16, 4);
        m.putWord(AI + 0x258, 1);
        m.putWord(AI + 0x344, 1);
        m.putWord(AI + 0x360, Player);
        m.putWord(AI + companions::Offset, AI);
        m.putWord(AI + companions::Offset + 8, 1);
        m.putWord(AI + companions::Offset + 12, 0x802e7d28);
        m.putWord(AI + offsetof(npc::Object, targetAI), Enemy);
        m.putWord(AI + 0xd8, 1);
        m.putWord(Enemy + 0x598, 0x02040000);
        m.put(Enemy + 0x730, 15);
        navigation::write(m, Enemy + 0x30, {1, 12, 5});
        m.putWord(Player + 0xd4c, 0x80000000);
        m.putWord(Player + 0xd44, 0x08000000);
        navigation::write(m, Player + 0x80, {1, 0, 5});
        navigation::write(m, Player + 0x11d0, {1, 0, 6.2f});
        navigation::write(m, Player + 0x11b0, {0, 1, 0});
        navigation::write(m, AI + 0x30, {1, 1, 5});
        cpu.gpr[24] = Previous;
        point(Previous, 2, 1);
        point(Trigger, 1, 2);
    }
    void point(Address marker, float x, unsigned pose) {
        const auto data = marker == Trigger ? Data : OldData;
        m.putWord(marker, 0x40000000);
        m.putWord(marker + 8, data);
        m.putWord(data + 8, 96);
        m.putWord(data + 80, pose);
        navigation::write(m, data + 24, {0, 1, 0});
        navigation::write(m, data + 48, {x + (pose == 1 ? -.25f : .25f), 2.275f, 5});
        if (marker == Trigger)
            navigation::write(m, Stack + 8, {x, 2, 5});
    }
};

void aimedChoices() {
    Combat f;
    for (float side : {-1.f, 1.f}) {
        f.point(Previous, 1 + side, side < 0 ? 2 : 1);
        f.point(Trigger, 1, side < 0 ? 1 : 2);
        assert(f.rejects() && f.cpu.gpr[24] == Previous);
        // In the opposite order, let a closer off-axis replacement win.
        f.point(Previous, 1, 1);
        f.point(Trigger, 1 + side, 2);
        navigation::write(f.m, AI + 0x30, {1 + side, 1, 5});
        assert(!f.rejects());
        navigation::write(f.m, AI + 0x30, {1, 1, 5});
    }
    assert(counters.laneHolds == 2 && counters.alternatives == 4 && counters.rejected == 0);
    f.point(Trigger, 1, 2);
    for (float x : {1.1f, 1.6f, 4.f}) {
        f.point(Previous, x, 1); // another blocker, too close to the shot, too far to travel
        assert(!f.rejects());
    }
    f.point(Previous, 2, 1);
    assert(f.rejects());
    // The raw marker is clear of the lane, but the right peek is not.
    f.point(Previous, 1.5f, 2);
    assert(!f.rejects());
    f.point(Previous, 2, 1);
    companions::yieldEnabled = false;
    assert(!f.rejects());
    companions::yieldEnabled = true;
    f.m.putWord(Player + 0xd44, 0x8000);
    assert(!f.rejects()); // no active mount
    f.m.putWord(Player + offsetof(layout::player::PlayerPrefix, mountedWeapon), 0x8080b000);
    assert(f.rejects());
    for (auto value : {0u, Trigger, 0x817ffffcu}) {
        f.cpu.gpr[24] = value; // sole candidate, duplicate or malformed
        assert(!f.rejects());
    }
    f.cpu.gpr[24] = Previous;
    assert(!f.rejects(Blocked));
    for (auto address : {Previous, OldData + 8, OldData + 28, Trigger, Data + 28, Player + 0xd44,
                         Player + 0x11b4, AI + 16, AI + 0x258, AI + 0x360, AI + 0xd8, Enemy + 0x730,
                         AI + companions::Offset + 8, 0x803e6da8u}) {
        const auto old = f.m.word(address);
        f.m.putWord(address, 0);
        assert(!f.rejects());
        f.m.putWord(address, old);
    }
    for (auto address : {AI + 0xcc4, AI + 0xcc8, AI + 0xd28, AI + 0xd60, AI + 0x378,
                         AI + npc::NextBehavior, AI + companions::Offset + npc::MovingAway}) {
        f.m.putWord(address, Follow);
        assert(!f.rejects());
        f.m.putWord(address, 0);
    }
    for (auto address : {Data + 80, OldData + 80}) {
        const auto old = f.m.word(address);
        f.m.putWord(address, 3); // preserve low cover
        assert(!f.rejects());
        f.m.putWord(address, old);
    }
    f.m.putWord(AI + 0x598, 0x02040000);
    assert(!f.rejects());
    f.m.putWord(AI + 0x598, 0x01040001);
    f.m.put(Data + 48, 1); // computed point no longer matches adjusted destination
    assert(!f.rejects());
    f.point(Trigger, 1, 2);
    f.wall(0, 2, 1); // old choice obstructed
    assert(!f.rejects());
    f.m.putWord(scenery_fixture::Object + 4, 0x817ffffc); // cannot verify old choice
    assert(!f.rejects());
    scenery_fixture::wall(f.m, 0, 1, 3, 1, 5, 7); // wall between player and cover
    assert(!f.rejects());
    f.m.putWord(scenery_fixture::Object + 4, 0x817ffffc); // cannot verify fire lane
    assert(!f.rejects());
    f.wall(0, 2, 4);
    assert(f.rejects());
}

void choices() {
    aimedChoices();
    Fixture f;
    for (auto pc : {Provided, Blocked}) {
        assert(boundary(pc) && !dispatch::routed(pc));
        for (unsigned kind : {0x01040001u, 0x02040000u}) {
            f.m.putWord(AI + 0x598, kind);
            f.wall(.8f, 1.f);
            assert(f.rejects(pc));
            f.wall(.8f, 1.f, .1f, 2); // pass-through
            assert(!f.rejects(pc));
            f.wall(.8f, 1.f, .32f);
            assert(!f.rejects(pc));
            f.wall(.8f, 1.f, 2.f); // only the unadjusted marker is blocked
            assert(!f.rejects(pc));
        }
        f.prepare(f.cpu, pc);
        f.cpu.gpr[3] ^= 1; // guest already rejected the point
        const auto before = counters.checked;
        assert(!intercept(f.cpu));
        assert(f.cpu.gpr[3] == unsigned(pc != Provided) && counters.checked == before);
    }
    assert(counters.checked == 16 && counters.rejected == 4);
}

void posture() {
    Fixture f;
    for (unsigned style = 1; style <= 5; ++style) {
        f.m.putWord(Data + 80, style);
        f.wall(1.22f, 1.45f);
        assert(f.rejects() == (style <= 2));
        f.wall(.8f, .95f);
        assert(f.rejects());
        f.wall(.05f, .6f);
        assert(!f.rejects());
    }
    // Scale both sample height and lateral clearance with the model.
    f.wall(.89f, 1.f, .24f);
    f.m.put(Actor + 0x4c, .9f);
    assert(!f.rejects());
    f.m.put(Actor + 0x4c, 1.f);
    assert(f.rejects());
    f.wall(1.17f, 1.25f);
    assert(!f.rejects());
    f.m.put(Actor + 0x4c, 1.1f);
    assert(f.rejects());
}

void guards() {
    Fixture f;
    assert(f.rejects());
    for (auto address : {AI + 0x378, AI + 0xcc4, AI + 0xcc8, AI + 0xd28, AI + 0xd60, 0x802c1b30u}) {
        f.m.putWord(address, AI + 0xcb0);
        assert(!f.rejects());
        f.m.putWord(address, 0);
    }
    for (auto address : {AI + 8, AI + 0x598, AI + 0x730, AI + 0xd10, AI + 0xd18,
                         AI + 0xd1c, Actor + 0x4c, Trigger + 8, Data + 8, Data + 80,
                         Profile + 0x31664, 0x8031cf24u, 0x802c1b3cu}) {
        const auto old = f.m.word(address);
        f.m.putWord(address, 0);
        assert(!f.rejects());
        f.m.putWord(address, old);
    }
    f.m.putWord(0x8031cf20, ~0u);
    assert(!f.rejects());
    f.m.putWord(0x8031cf20, 20);
    f.cpu.exception = 1;
    assert(!f.rejects());
    f.cpu.exception = 0;
    f.cpu.lr = 0;
    assert(!intercept(f.cpu) && f.cpu.gpr[3] == 1);
    f.session.logical = 0;
    assert(!f.rejects());
    f.session.logical = 1;
    play::session = nullptr; // Classic
    assert(!f.rejects());
    play::session = &f.session;
    enabled = false;
    assert(!f.rejects());
    enabled = true;
    assert(counters.checked == 1 && counters.rejected == 1);
    f.m.putWord(scenery_fixture::Object + 4, 0x817ffffc); // truncated streaming record
    assert(!f.rejects());
    f.m.putWord(0x803e6da8, 0); // streaming world absent
    assert(!f.rejects());
}

#ifdef CHECK_GAME_MODULE
// Execute each real caller from its final test call through list exhaustion.
// Stub only the callee's success value. The module must dispatch the return,
// keep the previous best when blocked, and unwind at the original caller.
void translated(const char *path) {
    auto lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    const auto *module = get();
    assert(module && module->abi_version == STATICRECOMP_ABI_VERSION);
    assert(module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION && module->cpu_state_size == sizeof(CPUState));
    assert(!std::strcmp(module->game_id, "GR8E69"));
    Combat f;
    constexpr Address it = Trigger + 0x200,
                      end = Trigger + 0x300, stop = 0x800fbd00;
    f.m.putWord(0x8031d030, end);
    f.m.putWord(it, end);
    for (auto pc : {Provided, Blocked}) {
        const bool targeted = pc == Provided;
        const auto frame = targeted ? 0x98 : 0x50;
        f.m.putWord(Stack + frame + 4, stop);
        for (unsigned test = 0; test < (targeted ? 3u : 2u); ++test) {
            f.m.putWord(Player + 0xd44, test == 2 ? 0x08000000 : 0);
            f.m.putWord(Stack + (targeted ? 0x38 : 0x18), it);
            f.wall(.8f, 1.f, test == 1 ? .1f : .4f);
            CPUState c{};
            f.prepare(c, pc);
            c.ram = f.ram.data();
            c.ram_size = f.ram.size();
            c.msr = 0x2000;
            c.pc = pc - 4;
            c.lr = 0;
            c.gpr[targeted ? 24 : 26] = Previous;
            assert(module->dispatch(&c, c.pc));
            assert(c.pc == (targeted ? 0x800e1e8cu : 0x800e1a54u) && c.lr == pc);
            c.pc = c.lr;
            assert(boundary(c.pc) && !intercept(c));
            for (int i = 0; i < 8 && c.pc != stop; ++i)
                assert(module->dispatch(&c, c.pc) && !c.exception);
            assert(c.pc == stop && c.gpr[1] == Stack + frame && c.gpr[3] == (test ? Previous : Trigger));
        }
    }
    assert(counters.laneHolds == 1 && counters.rejected == 2);
    dlclose(lib);
}
#endif
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    if (!std::strcmp(argv[1], "choices"))
        choices();
    else if (!std::strcmp(argv[1], "posture"))
        posture();
    else if (!std::strcmp(argv[1], "guards"))
        guards();
#ifdef CHECK_GAME_MODULE
    else
        translated(argv[1]);
#else
    else
        return 1;
#endif
}
