// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/SoldierCapacity.hpp"
#include "../runtime/Dispatch.hpp"
#include <cassert>
#include <string_view>
#include <vector>

using namespace enhanced;
using namespace enhanced::soldiers;

// A branch from a routed ARM64 chunk can bypass the setup hooks entirely.
static_assert(!dispatch::routed(FactoryCall - 4) && !dispatch::routed(ReserveCall - 4));
static_assert(!dispatch::routed(Requirements - 4) && !dispatch::routed(InitShared - 4) &&
              !dispatch::routed(Advance - 4) && !dispatch::routed(CreatorsReady));
static_assert(CreatorBytes == 78640 && SharedBytes == 8176);

constexpr Address Stack = 0x81600000, Profile = 0x80020000, Arena = 0x80700000;
constexpr Address Storage = 0x80800000, Nodes = 0x80570000;
constexpr unsigned Used = 309248, ArenaBytes = 309360;
constexpr Address Base = Arena + Used - 63424;
struct Guest {
    unsigned char *ram;
    unsigned ram_size, pc{}, lr{}, gpr[32]{}, exception{};
};

struct Fixture {
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    Memory m{ram.data()};
    Session session;
    Guest cpu{ram.data(), 0x1800000};

    Fixture() {
        play::session = &session;
        m.putWord(player::PlayerCount, 1);
        m.putWord(player::GameSettings, Profile);
        m.putWord(Profile + offsetof(player::ProfilePrefix, save.mission), 0x01071072);
        m.putWord(FactoryCall - 4, 0x4bfff8dd);
        m.putWord(0x800ef880, 0x3920000f);
        m.putWord(ReserveCall - 4, 0x480b8e75);
        cpu.gpr[1] = Stack;
    }
    ~Fixture() { play::session = nullptr; }

    void call(Address pc, Address lr) {
        assert(boundary(pc));
        cpu.pc = pc;
        cpu.lr = lr;
        prepare(cpu);
        assert(cpu.pc == pc && cpu.lr == lr);
    }
    unsigned request(unsigned count = 15, Address caller = FactoryCall) {
        cpu.gpr[3] = Soldiers;
        cpu.gpr[4] = 9216;
        cpu.gpr[5] = count;
        call(InitFactory, caller);
        return cpu.gpr[5];
    }
    void factory(unsigned count) {
        m.putWord(Soldiers, count);
        m.putWord(Soldiers + 12, 9216);
        m.putWord(Soldiers + 16, Storage);
    }
    unsigned reserve(Address caller = ReserveCall) {
        cpu.gpr[31] = Responses;
        cpu.gpr[4] = 180;
        cpu.gpr[5] = 16;
        cpu.gpr[6] = 1024;
        call(Allocate, caller);
        return cpu.gpr[4];
    }
    void responses(unsigned count) {
        m.putWord(Responses + 4, count);
        m.putWord(Responses + 8, Nodes);
    }
    unsigned compute(Address caller, Address lr = Requirements) {
        m.putWord(Stack + 20, caller);
        cpu.gpr[3] = Shared;
        cpu.gpr[4] = 268;
        cpu.gpr[5] = 25;
        cpu.gpr[6] = 0;
        call(ComputeSize, lr);
        return cpu.gpr[5];
    }
    unsigned create(Address ptr) {
        cpu.gpr[3] = Shared;
        cpu.gpr[4] = ptr;
        cpu.gpr[5] = 268;
        cpu.gpr[6] = 25;
        cpu.gpr[7] = 0;
        call(InitPool, InitShared);
        return cpu.gpr[6];
    }
    void shared() {
        m.putWord(ScriptBase, Arena);
        m.putWord(ScriptUsed, Used);
        m.putWord(ScriptSize, ArenaBytes);
        m.putWord(Shared, 67);
        m.putWord(Shared + 4, 68);
        m.putWord(Shared + 8, 30);
        m.putWord(Shared + 16, 2044);
        m.putWord(Shared + 20, Base);
        m.putWord(Shared + 48, Base + 8176);
    }
    unsigned finish() {
        call(CreatorsReady, CreatorsReady);
        return m.word(Limit);
    }
};

void cold() {
    Fixture f;
    assert(f.request() == 20);
    f.factory(20);
    f.m.putWord(Stack + 12, 15);
    assert(f.reserve() == 240 && f.m.word(Stack + 12) == 20);
    f.responses(20);
    assert(f.compute(0x800f8650) == 30);
    f.m.putWord(ScriptBase, Arena);
    f.m.putWord(ScriptSize, ArenaBytes);
    f.m.putWord(ScriptUsed, 230592);
    assert(f.compute(0x80126fc8) == 30);
    f.m.putWord(ScriptUsed, Used);
    assert(f.create(Base) == 30);
    f.shared();
    assert(f.compute(0, Advance) == 30);
    assert(f.m.word(Limit) == 0);
    f.m.putWord(Limit, 15);
    assert(f.finish() == 20);
}

void restores() {
    Fixture f;
    f.factory(15);
    f.responses(15);
    f.m.putWord(Limit, 15);
    f.m.putWord(Stack + 12, 15);
    assert(f.request() == 15 && f.reserve() == 180 && f.compute(0x800f8650) == 25);
    assert(f.finish() == 15);
    // Restart reuses the factory, script arena and already reserved response list.
    f.m.putWord(player::GameFlow + offsetof(player::FlowPrefix, reload), 1);
    assert(f.finish() == 15);
    f.factory(20);
    f.responses(20);
    f.shared();
    // The 17 actors recorded in the save are still counted by the script
    // allocator during sizing. InitPool resets its accounting afterward.
    f.m.putWord(Shared + 12, 17);
    assert(f.compute(0x800f8650) == 30 && f.finish() == 15);
    f.m.putWord(Shared + 12, 0);
    assert(f.finish() == 20);
    // Restoring an older state in this same session cannot inherit the larger limit.
    f.factory(15);
    f.m.putWord(Limit, 15);
    assert(f.finish() == 15);
}

void guards() {
    Fixture f;
    play::session = nullptr;
    assert(f.request() == 15);
    play::session = &f.session;
    for (Address flag : {player::Coop, player::Multiplayer, player::GameFlow + 4, player::GameFlow + 8}) {
        f.m.putWord(flag, 1);
        assert(f.request() == 15);
        f.m.putWord(flag, 0);
    }
    f.m.putWord(player::PlayerCount, 2);
    assert(f.request() == 15);
    f.m.putWord(player::PlayerCount, 1);
    assert(f.request(8) == 8 && f.request(15, FactoryCall + 4) == 15);
    f.cpu.ram_size--;
    assert(f.request() == 15);
    f.cpu.ram_size++;
    f.factory(20);
    f.m.putWord(Stack + 12, 14);
    assert(f.reserve() == 180 && f.m.word(Stack + 12) == 14);
    f.m.putWord(Stack + 12, 15);
    assert(f.reserve(ReserveCall + 4) == 180 && f.m.word(Stack + 12) == 15);
    f.cpu.gpr[1] = 0xfffffff8;
    assert(f.reserve() == 180);
    f.cpu.gpr[1] = Stack;
    f.m.putWord(ReserveCall - 4, 0);
    assert(f.reserve() == 180 && f.m.word(Stack + 12) == 15);
}

void partial() {
    Fixture f;
    f.factory(20);
    f.responses(15);
    f.m.putWord(Limit, 15);
    assert(f.compute(0x800f8650) == 25 && f.finish() == 15);
    f.responses(20);
    assert(f.compute(0x800f864c) == 25);
    f.m.putWord(ScriptBase, Arena);
    f.m.putWord(ScriptUsed, 230592);
    f.m.putWord(ScriptSize, 308000);
    assert(f.compute(0x80126fc8) == 25 && f.compute(0, Advance) == 25);
    f.m.putWord(ScriptUsed, 307888);
    assert(f.create(Base) == 25 && f.finish() == 15);
    f.shared();
    assert(f.create(Base + 16) == 25);
    for (Address field : {Soldiers + 16, Responses + 8, ScriptSize, Shared + 8, Shared + 48}) {
        auto saved = f.m.word(field);
        f.m.putWord(field, 0);
        assert(f.finish() == 15);
        f.m.putWord(field, saved);
    }
    f.m.putWord(Active, 1);
    assert(f.finish() == 15);
    f.m.putWord(Active, 0);
    f.m.putWord(Limit, 10);
    assert(f.finish() == 10);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const std::string_view test = argv[1];
    if (test == "cold") cold();
    else if (test == "restores") restores();
    else if (test == "guards") guards();
    else if (test == "partial") partial();
    else return 1;
}
