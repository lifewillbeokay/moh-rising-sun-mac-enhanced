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

void choices() {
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
    Fixture f;
    constexpr Address previous = Trigger + 0x100, it = Trigger + 0x200,
                      end = Trigger + 0x300, stop = 0x800fbd00;
    f.m.putWord(0x8031d030, end);
    f.m.putWord(it, end);
    for (auto pc : {Provided, Blocked}) {
        const bool targeted = pc == Provided;
        const auto frame = targeted ? 0x98 : 0x50;
        f.m.putWord(Stack + frame + 4, stop);
        for (bool blocked : {false, true}) {
            f.m.putWord(Stack + (targeted ? 0x38 : 0x18), it);
            f.wall(.8f, 1.f, blocked ? .1f : .4f);
            CPUState c{};
            f.prepare(c, pc);
            c.ram = f.ram.data();
            c.ram_size = f.ram.size();
            c.msr = 0x2000;
            c.pc = pc - 4;
            c.lr = 0;
            c.gpr[targeted ? 24 : 26] = previous;
            assert(module->dispatch(&c, c.pc));
            assert(c.pc == (targeted ? 0x800e1e8cu : 0x800e1a54u) && c.lr == pc);
            c.pc = c.lr;
            assert(boundary(c.pc) && !intercept(c));
            for (int i = 0; i < 8 && c.pc != stop; ++i)
                assert(module->dispatch(&c, c.pc) && !c.exception);
            assert(c.pc == stop && c.gpr[1] == Stack + frame && c.gpr[3] == (blocked ? previous : Trigger));
        }
    }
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
