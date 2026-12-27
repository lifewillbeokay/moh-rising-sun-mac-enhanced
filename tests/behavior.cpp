// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Behavior.hpp"
#include "../runtime/Dispatch.hpp"
#include <algorithm>
#include <cassert>
#include <string_view>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

using namespace enhanced;
using namespace enhanced::behavior;

namespace {
constexpr Address EventPool = 0x80326d00, SharedThreat = 0x8031d040;
constexpr Address BlocksBase = 0x80800000, Stack = 0x80900000, Player = 0x80a00000,
                  First = 0x80b00000, Second = First + 0x100, Source = First + 0x200,
                  Buddy = First + 0x300, Record = First + 0x400;
#ifdef CHECK_GAME_MODULE
using Guest = CPUState;
#else
struct Guest {
    Address pc{}, lr{}, gpr[32]{};
    double fpr[32]{};
    unsigned char *ram{};
    unsigned ram_size{}, exception{};
    std::int64_t downcount{};
};
#endif

struct Fixture {
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    Memory m{ram.data()};
    Session session;
    Guest cpu{};

    Fixture() {
        play::session = &session;
        session.logical = 3;
        cpu.ram = ram.data();
        cpu.ram_size = ram.size();
        cpu.gpr[1] = Stack;
        m.putWord(0x802c1b3c, 1);
        m.putWord(0x803e6d98, Player);
        m.putWord(Buddy + 0x38, ~0u);
        m.putWord(Source + 0x24, 101);
        m.putWord(EventPool, 9);
        m.putWord(EventPool + 4, 10);
        m.putWord(EventPool + 8, 128);
        m.putWord(EventPool + 16, 1284);
        m.putWord(EventPool + 20, BlocksBase);
        m.putWord(EventPool + 24, BlocksBase);
        for (unsigned i = 0; i < 127; ++i)
            m.putWord(BlocksBase + i * 40 + 36, BlocksBase + (i + 1) * 40);
    }
    ~Fixture() { play::session = nullptr; }

    Address hear(Address listener, float x, Address source, unsigned event) {
        m.put(SharedThreat, x);
        m.putWord(SharedThreat + 16, 6);
        m.putWord(SharedThreat + 20, source);
        m.putWord(SharedThreat + 24, 0x01000000);
        cpu.pc = cpu.lr = TimerAccepted;
        cpu.gpr[3] = cpu.gpr[27] = 0;
        cpu.gpr[28] = event;
        cpu.gpr[29] = listener;
        cpu.gpr[30] = 5;
        cpu.gpr[31] = SharedThreat;
        m.putWord(Stack + 0x2c, 0x800f443c);
        assert(!intercept(cpu));
        assert(cpu.gpr[3] == (cpu.gpr[31] != SharedThreat));
        return cpu.gpr[31];
    }
};

void eventFields() {
    Fixture f;
    const auto m = f.m;
    auto &cpu = f.cpu;
    // Every mismatched allocator field and invalid link must leave the pool untouched.
    auto reject = [&](Address field, unsigned value) {
        const auto old = m.word(field);
        m.putWord(field, value);
        const auto before = f.ram;
        assert(!snapshot(m) && f.ram == before);
        m.putWord(field, old);
    };
    reject(EventPool, 8);
    reject(EventPool + 4, 9);
    reject(EventPool + 8, 127);
    reject(EventPool + 16, 1280);
    reject(EventPool + 20, 0x817ffffc);
    reject(EventPool + 24, BlocksBase + 4);
    reject(BlocksBase + 36, BlocksBase);
    reject(BlocksBase + 36, BlocksBase + 128 * 40);

    // The copied bytes stop before the source identity. The game takes
    // its first reference after the hook returns.
    m.putWord(SharedThreat + 28, 0xdeadbeef);
    m.putWord(BlocksBase + 32, ~0u);
    m.putWord(BlocksBase + 40, 0x11223344);
    const auto block = f.hear(First, 10, Source, 48);
    assert(block == BlocksBase && m.word(block + 28) == 101 && !m.word(block + 32));
    assert(m.word(block + 36) == 0x534e4421 && m.word(block + 40) == 0x11223344);
    assert(m.word(SharedThreat + 28) == 0xdeadbeef);

    // Timers and queued events have different context and ownership fields.
    m.putWord(Source + 0x24, 102);
    cpu.pc = 0x800f6d90;
    cpu.lr = 0x8011dfdc;
    cpu.gpr[4] = 48;
    cpu.gpr[5] = block;
    cpu.gpr[31] = Record;
    m.putWord(Record + 12, block);
    assert(!intercept(cpu) && m.word(block + 20) == Source);
    m.putWord(Record + 16, 1);
    m.putWord(Record + 12, block + 40);
    assert(!intercept(cpu) && m.word(block + 20) == Source);
    cpu.pc = cpu.lr = 0x8011dcc8;
    m.putWord(Record + 16, (48 << 16) | 0xabcd);
    m.putWord(Record + 20, block);
    assert(!intercept(cpu) && m.word(block + 20) == Source);
    m.putWord(Record + 32, 1);
    assert(!intercept(cpu) && !m.word(block + 20));
    assert(m.word(block + 28) == 101 && m.word(block + 36) == 0x534e4421);
}

void hearing() {
    Fixture f;
    auto m = f.m;
    auto &cpu = f.cpu;
    auto a = f.hear(First, 2, Source, 49);
    auto b = f.hear(Second, 32, 0, 48);
    assert(a != b && m.word(EventPool + 12) == 2 && m.word(EventPool + 24) == BlocksBase + 80);
    assert(m.number(a) == 2 && m.number(b) == 32 && m.number(SharedThreat) == 32);
    assert(m.word(a + 16) == 6 && m.word(a + 24) == 0x01000000 && !m.word(b + 20));
    cpu.pc = TriggerEvent;
    cpu.lr = 0x8011dfdc;
    cpu.gpr[31] = Record;
    cpu.gpr[4] = 49;
    cpu.gpr[5] = a;
    m.putWord(Record + 12, a);
    m.putWord(Record + 16, 1);
    assert(!intercept(cpu) && m.word(a + 20) == Source);
    const auto before = f.ram;
    m.putWord(Source + 0x24, ~0u);
    assert(!intercept(cpu) && !m.word(a + 20) && m.number(a) == 2);
    std::copy(before.begin(), before.end(), f.ram.begin());
    assert(!intercept(cpu) && m.word(a + 20) == Source);
    // The object slot can be reused after timer delivery, before script execution.
    cpu.pc = cpu.lr = ProcessEvent;
    m.putWord(Record + 16, 49 << 16);
    m.putWord(Record + 20, a);
    m.putWord(Record + 32, 1);
    m.putWord(Source + 0x24, 102);
    assert(!intercept(cpu) && !m.word(a + 20) && m.number(a) == 2);
    m.putWord(a + 36, 0); // a different event has reused the block
    m.putWord(a + 20, Source);
    assert(!intercept(cpu) && m.word(a + 20) == Source);
}

constexpr Address Soldier = 0x80d00000, Shooter = Soldier + 0x1000,
                  Weapon = Soldier + 0x2000, Props = Weapon + 0x400;

void shot(Fixture &f, unsigned bullet = 20, float volume = 3) {
    auto m = f.m;
    m.putWord(Soldier + 0x598, 0x02040000);
    m.put(Soldier + 0x638, 1);
    m.putWord(Soldier + 0x7b4, Soldier);
    m.putWord(Soldier + 0x7b8, Soldier + 0x20);
    m.putWord(Shooter + 8, Player);
    m.putWord(Shooter + 0x598, 0x01050000);
    m.putWord(Stack + 0x74, 0x800f4178);
    m.putWord(Stack + 0xdc, 0x800f4240);
    m.putWord(Stack + 0x104, Weapon);
    m.putWord(Stack + 0x114, 0x8014ce24);
    m.putWord(Weapon + 0x300, Props);
    m.putWord(Weapon + 0x370, Player);
    m.putWord(Props + 0xc, (bullet << 16) | 1);
    m.putWord(Props + 0x60, 14 << 16);
    m.put(Props + 0x64, volume);
}

void gunfireRange() {
    Fixture f;
    auto &cpu = f.cpu;
    cpu.pc = cpu.lr = HearingRange;
    cpu.gpr[3] = Soldier;
    cpu.gpr[26] = Soldier + 0x7b0;
    cpu.gpr[27] = Shooter;
    cpu.gpr[31] = 1;
    auto check = [&](float base, float volume, float expected) {
        cpu.fpr[1] = base;
        cpu.fpr[31] = volume;
        assert(!intercept(cpu) && cpu.pc == HearingRange);
        assert(cpu.fpr[1] == expected && cpu.fpr[31] == volume);
    };
    shot(f);
    const auto before = f.ram;
    check(1, 3, 4.f / 3);
    check(5, 3, 5); // alerted hearing
    check(0, 3, 0);
    check(1, 0, 1);
    check(1, 2, 1);
    assert(before == f.ram && counters.gunfire == 1);
    for (unsigned bullet : {6, 19, 27, 14, 99}) {
        shot(f, bullet); // suppressed, tool or unknown even at full volume
        check(1, 3, 1);
    }
    shot(f, 5);
    f.m.putWord(Props + 0x60, 50 << 16); // flare
    check(1, 3, 1);
    shot(f, 21, 5);
    check(0.5f, 5, 0.8f);
    check(0.8f, 5, 0.8f);
    shot(f);
    auto reject = [&](Address field, unsigned value) {
        const auto saved = f.m.word(field);
        f.m.putWord(field, value);
        check(1, 3, 1);
        f.m.putWord(field, saved);
    };
    reject(Props + 0xc, 20 << 16);
    reject(Props + 0x64, 0);
    reject(Weapon + 0x300, 0x817ffffc);
    reject(Weapon + 0x370, Buddy);
    reject(Shooter + 8, Buddy);
    reject(Soldier + 0x598, 0x01040000);
    reject(Soldier + 0x598, 0x02070000);
    for (auto offset : {0x74, 0xdc, 0x104, 0x114})
        reject(Stack + offset, 0);
    reject(0x802c1b30, 1);
    reject(0x802c1b3c, 2);
    gunfireEnabled = false;
    check(1, 3, 1);
    gunfireEnabled = true;
    for (auto reg : {1, 3, 26, 27, 31}) {
        const auto saved = cpu.gpr[reg];
        cpu.gpr[reg] = reg == 31 ? 48 : 0x817ffffc;
        check(1, 3, 1);
        cpu.gpr[reg] = saved;
    }
    cpu.lr += 4;
    check(1, 3, 1);
    assert(counters.gunfire == 2);
}

void gunnerDistance() {
    Fixture f;
    auto &cpu = f.cpu;
    cpu.pc = cpu.lr = GunnerRange;
    cpu.fpr[25] = 5;
    for (float range : {4.99f, 5.f, 5.01f}) {
        for (unsigned axis : {0, 1, 2}) {
            f.m.put(Stack + 0x48 + axis * 4, -range);
            cpu.fpr[1] = 102;
            assert(!intercept(cpu) && cpu.fpr[1] == range);
            f.m.put(Stack + 0x48 + axis * 4, 0);
        }
    }
    f.m.put(Stack + 0x48, 3);
    f.m.put(Stack + 0x4c, 4);
    assert(!intercept(cpu) && cpu.fpr[1] == 5);
    f.m.put(Stack + 0x50, NAN);
    assert(!intercept(cpu) && cpu.fpr[1] == 5);
}

constexpr Address Tank = 0x80c00000, Scene = Tank + 0x1000, Church = Tank + 0x2000,
                  Marker = Tank + 0x2200;

void hotel(Fixture &f) {
    auto m = f.m;
    auto trigger = [&](Address script, const char *name) {
        m.putWord(script + 8, script + 0x40);
        m.putWord(script + 0x44, script);
        m.putWord(script + 0x48, script + 0x60);
        m.putWord(script + 0x60, script + 0x81); // unaligned name
        std::memcpy(m.ram + (script + 0x81 - 0x80000000), name, std::strlen(name) + 1);
    };
    trigger(Church, "AO_Mech_JPN_Tank_Church");
    trigger(Marker, "AO_Location_Target_Town_Square_JPN");
    m.putWord(Tank + 12, Church);
    m.putWord(Tank + 0x598, 0x02070000);
    m.putWord(Tank + 0x5e8, 2);
    m.putWord(Tank + 0x7a0, Scene);
    m.putWord(Scene + 0xb4c, Tank);
    m.putWord(Tank + 0xb0, 1);
    m.putWord(Tank + 0xb8, Marker);
    for (unsigned i : {0, 4, 8}) {
        m.put(Tank + 0xe0 + i, 12.f + i);
        m.put(Tank + 0x110 + i, -17.f + i);
    }
}

constexpr Address Point = Stack + 24, Destination = Scene + 0x220;

void stoppedTank(Fixture &f) {
    hotel(f);
    auto m = f.m;
    m.putWord(Tank + 0xb0, 0);
    m.putWord(Tank + 0xb8, 0);
    m.putWord(Tank + 0x5e8, 0); // attack starts after the search
    m.put(Tank + 0x698, 30);
    m.put(Tank + 0x730, 150);
    m.putWord(Stack + 16, Marker);
    m.put(Point, 31);
    m.put(Destination, 1.8f);
}

void tankArrivalRange() {
    Fixture f;
    stoppedTank(f);
    auto &cpu = f.cpu;
    auto m = f.m;
    cpu.pc = FieldOfView;
    cpu.lr = MarkerSightReturn;
    cpu.gpr[3] = Tank;
    cpu.gpr[4] = Point;
    cpu.gpr[31] = Marker;
    cpu.fpr[2] = 1.22;
    auto check = [&](bool allow, float range = 30) {
        const auto before = counters.tankArrivals;
        cpu.fpr[1] = range;
        assert(!intercept(cpu) && cpu.pc == FieldOfView && !cpu.downcount);
        assert(cpu.fpr[1] == (allow ? 32 : range) && cpu.fpr[2] == 1.22);
        assert(counters.tankArrivals == before + allow);
    };
    const auto before = f.ram;
    check(true);
    assert(f.ram == before);
    check(false, 29);
    m.put(Destination, 1); // marker exactly 30 units from the endpoint
    check(true);
    m.put(Destination, 0.99f);
    check(false);
    m.put(Destination, 1.99f);
    check(true);
    m.put(Destination, 2);
    check(false);
    m.put(Destination, 2.01f);
    check(false);
    m.put(Destination, 1.8f);
    m.put(Destination + 8, 1);
    check(false); // vertical separation counts toward arrival
    m.put(Destination + 8, 0);
    m.put(Point, 30);
    check(false); // already within the normal range
    m.put(Point, 31);
    auto reject = [&](Address field, unsigned value) {
        const auto saved = m.word(field);
        m.putWord(field, value);
        check(false);
        m.putWord(field, saved);
    };
    reject(Scene + 0x12c, 4); // moving toward the endpoint
    reject(Scene + 0xe0, Buddy); // active spline
    reject(Scene + 0x100, 0x3f800000); // nonzero speed
    reject(Tank + 0x730, 0);
    reject(Tank + 0x698, 0);
    reject(Tank + 0xb4, Player);
    reject(Tank + 0x598, 0x01070000);
    reject(Church + 0x60, Marker + 0x81);
    reject(Marker + 0x60, Church + 0x81);
    reject(Marker + 0x44, 0);
    reject(Marker + 0x20, Buddy);
    reject(Stack + 16, 0);
    reject(Scene + 0xb4c, 0);
    reject(Tank + 0x7a0, 0x817ffffc);
    reject(Destination, 0x7fc00000);
    reject(Point, 0x7f800000);
    reject(0x802c1b30, 1);
    reject(0x802c1b3c, 2);
    for (unsigned reg : {1, 3, 4, 5, 6, 31}) {
        const auto saved = cpu.gpr[reg];
        cpu.gpr[reg] = 0x817ffffc;
        check(false);
        cpu.gpr[reg] = saved;
    }
    cpu.lr = 0x800db4e0; // actor search
    check(false);
    cpu.lr = MarkerSightReturn;
    tankArrivalEnabled = false;
    check(false);
    tankArrivalEnabled = true;
    check(true);
    assert(before == f.ram);
}

void tankAim() {
    Fixture f;
    hotel(f);
    auto &cpu = f.cpu;
    cpu.pc = cpu.lr = TankAfterStatus;
    cpu.gpr[31] = Tank;
    const auto before = f.ram;
    auto reject = [&](Address address, unsigned value) {
        const auto saved = f.m.word(address);
        f.m.putWord(address, value);
        assert(!intercept(cpu) && cpu.pc == TankAfterStatus && !cpu.downcount);
        f.m.putWord(address, saved);
    };
    reject(Tank + 0x598, 0x01070000); // allied tank
    reject(Tank + 0x5e8, 4);
    reject(Tank + 0xb0, 0);
    reject(Tank + 0xb4, Player);
    reject(Tank + 0xb8, 0);
    reject(Tank + 0x7a0, 0x817ffffc);
    reject(Scene + 0xb4c, 0);
    reject(Church + 0x60, Marker + 0x81);
    reject(Marker + 0x44, 0);
    reject(Marker + 0x48, 0x81800000);
    reject(Marker + 0x60, 0x817ffffe);
    reject(Marker + 0x60, Church + 0x81);
    reject(Tank + 0x114, 0x7fc00000);
    reject(Tank + 0xe0, 0x7f800000);
    reject(0x802c1b3c, 2);
    tankAimEnabled = false;
    assert(!intercept(cpu));
    tankAimEnabled = true;
    cpu.lr += 4;
    assert(!intercept(cpu));
    cpu.lr = TankAfterStatus;
    assert(!counters.tankAims && intercept(cpu) && cpu.pc == TankCheckFlag);
    assert(cpu.downcount == -9 && counters.tankAims == 1 && before == f.ram);
}

void zones() {
    Fixture f;
    auto m = f.m;
    auto &cpu = f.cpu;
    auto change = [&](int id, unsigned expected) {
        cpu.pc = id > 0 ? EnterArea : ExitArea;
        cpu.lr = id > 0 ? 0x80117d54 : 0x80117e48;
        cpu.gpr[3] = Buddy;
        cpu.gpr[4] = std::abs(id);
        if (!intercept(cpu)) {
            // Native single-area enter/exit.
            auto depth = m.word(Buddy + 0x3c);
            if (id > 0) {
                m.putWord(Buddy + 0x38, id);
                ++depth;
            } else if (depth && !--depth) {
                m.putWord(Buddy + 0x38, ~0u);
            }
            m.putWord(Buddy + 0x3c, depth);
        } else {
            assert(cpu.pc == cpu.lr);
        }
        assert(m.word(Buddy + 0x38) == expected);
    };
    for (int a : {1, 9}) {
        int b = a + 1;
        change(a, a);
        change(b, b);
        auto saved = m.word(Buddy + 0x3c);
        change(-b, a);
        assert(m.word(Buddy + 0x3c) == 1);
        change(-a, ~0u);
        m.putWord(Buddy + 0x38, b);
        m.putWord(Buddy + 0x3c, saved);
        change(-a, b);
        change(-a, b);
        change(-b, ~0u);
        assert(!m.word(Buddy + 0x3c));
    }
    change(9, 9);
    change(9, 9);
    assert(m.word(Buddy + 0x3c) == 2);
    change(10, 10);
    change(9, 9);
    change(-9, 10);
    change(-9, 10);
    change(-10, 9);
    change(-9, ~0u);
    for (int i = 1; i <= 7; ++i)
        change(i, i);
    change(8, 8);
    assert(m.word(Buddy + 0x3c) == 8);
    // Reconstruct a buddy at the same address.
    m.putWord(Buddy + 0x38, ~0u);
    m.putWord(Buddy + 0x3c, 0);
    change(14, 14);
    change(-14, ~0u);
}

// Recheck hearing at both sides of the range and volume boundaries for
// enemies, friendlies, the player and non-soldiers. Use an independent
// sample of loud, suppressed, utility and unknown projectile IDs.
void hearingMatrix() {
    Fixture f;
    auto &cpu = f.cpu;
    cpu.pc = cpu.lr = HearingRange;
    cpu.gpr[3] = Soldier;
    cpu.gpr[26] = Soldier + 0x7b0;
    cpu.gpr[27] = Shooter;
    cpu.gpr[31] = 1;
    for (unsigned kind : {0x0204, 0x0104, 0x0105, 0x0207, 0x0304, 0}) {
        for (unsigned bullet : {0, 5, 6, 14, 19, 20, 27, 32, 35, 99}) {
            const bool loud = bullet == 0 || bullet == 5 || bullet == 20 || bullet == 32 || bullet == 35;
            for (float volume : {2.99f, 3.f, 4.f, 5.f, 6.f, 6.01f}) {
                shot(f, bullet, volume);
                f.m.putWord(Soldier + 0x598, kind << 16);
                for (float base : {-1.f, 0.f, 0.1f, 3.99f / volume, 4.f / volume, 5.f}) {
                    cpu.fpr[1] = base;
                    cpu.fpr[31] = volume;
                    const bool eligible = kind == 0x0204 && loud && volume >= 3 && volume <= 6 && base > 0;
                    const float expected = eligible && base * volume < 4 ? 4.f / volume : base;
                    assert(!intercept(cpu));
                    assert(cpu.pc == HearingRange && cpu.fpr[1] == expected && cpu.fpr[31] == volume);
                }
            }
        }
    }
}

// Compare all short combinations of overlapping zones, including duplicate
// entry, out-of-order exit and exit from a zone that was never entered.
void zoneSequences() {
    Fixture f;
    auto m = f.m;
    constexpr int events[] = {1, 2, 15, -1, -2, -15};
    unsigned combinations = 1;
    for (int i = 0; i < 7; ++i)
        combinations *= 6;
    std::vector<unsigned> stack;
    for (unsigned sequence = 0; sequence < combinations; ++sequence) {
        stack.clear();
        m.putWord(Buddy + 0x38, ~0u);
        m.putWord(Buddy + 0x3c, 0);
        unsigned code = sequence;
        for (int i = 0; i < 7; ++i, code /= 6) {
            const int event = events[code % 6];
            const unsigned id = std::abs(event);
            if (event > 0) {
                stack.push_back(id);
            } else {
                const auto pos = std::find(stack.rbegin(), stack.rend(), id);
                if (pos != stack.rend())
                    stack.erase(pos.base() - 1);
            }
            // Model the guest's single-zone fallback exactly as in zones().
            if (!area(m, Buddy, id, event > 0)) {
                auto depth = m.word(Buddy + 0x3c);
                if (event > 0) {
                    m.putWord(Buddy + 0x38, id);
                    ++depth;
                } else if (depth && !--depth) {
                    m.putWord(Buddy + 0x38, ~0u);
                }
                m.putWord(Buddy + 0x3c, depth);
            }
            assert(m.word(Buddy + 0x38) == (stack.empty() ? ~0u : stack.back()));
            assert((m.word(Buddy + 0x3c) & 15) == stack.size());
        }
    }
}

void guards() {
    Fixture f;
    auto &cpu = f.cpu;
    for (auto pc : {TimerAccepted, TriggerEvent, ProcessEvent, HearingRange, GunnerRange,
                    EnterArea, ExitArea, FieldOfView, TankAfterStatus}) {
        assert(boundary(pc) && !dispatch::routed(pc));
        assert(dispatch::NeedsYieldCheck.at((pc - dispatch::FirstChunk) >> 12));
    }
    assert(!boundary(0x8011e088)); // rejected duplicate
    assert(f.hear(First, 2, 0, 50) == SharedThreat);
    hearingEnabled = false;
    assert(f.hear(First, 2, 0, 49) == SharedThreat);
    hearingEnabled = true;
    cpu.lr = 0x8011e088;
    assert(!intercept(cpu) && cpu.gpr[31] == SharedThreat);
    cpu.lr = TimerAccepted;
    f.m.putWord(Stack + 0x2c, 0);
    assert(!intercept(cpu) && cpu.gpr[31] == SharedThreat);
    f.m.putWord(First + 0x24, ~0u);
    assert(f.hear(First, 2, 0, 49) == SharedThreat);
    f.m.putWord(First + 0x24, 1);
    f.m.putWord(EventPool + 12, 64);
    assert(f.hear(First, 2, 0, 49) == SharedThreat);
    f.m.putWord(EventPool + 12, 0);
    f.m.putWord(BlocksBase + 36, 0x81800000);
    assert(f.hear(First, 2, 0, 49) == SharedThreat && !f.m.word(EventPool + 12));
    assert(f.m.word(EventPool + 24) == BlocksBase);
    cpu.pc = cpu.lr = GunnerRange;
    cpu.gpr[31] = 0;
    cpu.fpr[1] = 102;
    cpu.fpr[25] = 5;
    gunnerEnabled = false;
    assert(!intercept(cpu) && cpu.fpr[1] == 102);
    gunnerEnabled = true;
    cpu.gpr[1] = 0x817fffc0;
    assert(!intercept(cpu) && cpu.fpr[1] == 102);
    cpu.gpr[1] = Stack;
    cpu.pc = EnterArea;
    cpu.lr = 0x80117d54;
    cpu.gpr[3] = Buddy;
    cpu.gpr[4] = 2;
    f.m.putWord(Buddy + 0x38, 1);
    f.m.putWord(Buddy + 0x3c, 1);
    zonesEnabled = false;
    assert(!intercept(cpu));
    zonesEnabled = true;
    f.m.putWord(0x802c1b30, 1);
    assert(!intercept(cpu));
    f.m.putWord(0x802c1b30, 0);
    f.m.putWord(0x802c1b3c, 2);
    assert(!intercept(cpu));
    f.m.putWord(0x802c1b3c, 1);
    f.session.logical = 0;
    assert(!intercept(cpu));
    f.session.logical = 3;
    play::session = nullptr;
    assert(!intercept(cpu) && f.m.word(Buddy + 0x38) == 1);
}

#ifdef CHECK_GAME_MODULE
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
    auto m = f.m;
    auto &cpu = f.cpu;
    constexpr Address Stop = 0x800f443c;
    auto begin = [&](Address pc) {
        cpu = {};
        cpu.ram = f.ram.data();
        cpu.ram_size = f.ram.size();
        cpu.msr = 0x2000;
        cpu.gpr[1] = Stack;
        cpu.pc = pc;
        cpu.lr = Stop;
    };
    constexpr Address ScriptStack = Record + 0x600;
    unsigned deliveries = 0;
    bool reversed = false;
    auto run = [&] {
        for (int n = 0; n < 256 && cpu.pc != Stop; ++n) {
            if (boundary(cpu.pc) && intercept(cpu))
                continue;
            if (cpu.pc == 0x80270538 || cpu.pc == 0x80270840) {
                cpu.fpr[1] = cpu.pc == 0x80270538 ? std::sqrt(cpu.fpr[1]) : std::cos(cpu.fpr[1]);
                cpu.pc = cpu.lr;
            } else if (cpu.pc == 0x80169014) { // Gameloop_QueryState
                cpu.gpr[3] = 0;
                cpu.pc = cpu.lr;
            } else if (cpu.pc == 0x800f51c4) { // BSExecuteThread
                const auto arg = m.word(ScriptStack + 8);
                const bool first = (deliveries == 0) != reversed;
                assert(cpu.gpr[3] == (first ? First : Second));
                if (hearingEnabled) {
                    assert(m.word(arg + 32) == 1 && !m.word(arg + 20));
                    assert(m.number(arg) == (first ? 2 : 32));
                } else {
                    assert(arg == SharedThreat && m.number(arg) == (reversed ? 2 : 32));
                }
                ++deliveries;
                cpu.gpr[3] = 0;
                cpu.pc = cpu.lr;
            } else {
                assert(module->dispatch(&cpu, cpu.pc));
                assert(!cpu.exception);
            }
        }
        assert(cpu.pc == Stop);
        return cpu.gpr[3];
    };

    // Rebuild the fixture pool using the translated allocator itself.
    std::memset(cpu.ram + (EventPool - 0x80000000u), 0, 28);
    std::memset(cpu.ram + (BlocksBase - 0x80000000u), 0, 128 * 40);
    begin(0x800f8370);
    cpu.gpr[3] = EventPool;
    cpu.gpr[4] = BlocksBase;
    cpu.gpr[5] = 36;
    cpu.gpr[6] = 128;
    cpu.gpr[7] = 0;
    run();
    assert(m.word(EventPool) == 9 && m.word(EventPool + 4) == 10);
    assert(m.word(EventPool + 8) == 128 && m.word(EventPool + 16) == 1284);
    assert(m.word(EventPool + 20) == BlocksBase && m.word(EventPool + 24) == BlocksBase);
    assert(m.word(BlocksBase + 36) == BlocksBase + 40);

    // BSRegisterTimerEvent, KEEP_EARLIER, cancellation and BSUpdateTimer.
    constexpr Address Timers = Record + 0x500, Hash = Record + 0x100;
    m.putWord(0x80326d48, Hash);
    m.putWord(0x80326d4c, Timers);
    m.putWord(0x80326d50, Timers);
    m.putWord(Timers + 20, Timers + 24);
    m.putWord(Timers + 44, Timers + 48);
    for (Address a : {0x802a6238u, 0x802a6240u, 0x802a6248u}) {
        m.putWord(a, 0x43300000);
        m.putWord(a + 4, 0x80000000);
    }
    // One script level, one state with a handler for 49. The real timer
    // transfers its reference to the event queue before the VM runs.
    constexpr Address Class = Record + 0x700, Level = Class + 0x100,
                      State = Level + 0x40, Handler = State + 0x40;
    for (auto obj : {First, Second}) {
        m.putWord(obj, Class);
        m.putWord(obj + 4, obj + 0x40);
        m.putWord(obj + 0x40 + 0x14, Level);
    }
    m.putWord(Class + 0x58, 1 << 16);
    m.putWord(Class + 0x68, 1 << 17);
    m.putWord(Level, Level + 0x10);
    m.putWord(Level + 8, Level + 0x14);
    m.putWord(Level + 0x14, State);
    m.putWord(State + 4, Handler);
    m.putWord(State + 16, 1 << 24);
    m.putWord(Handler + 4, (49 << 16) | 1);
    m.putWord(0x80326d1c, Record + 0x900); // event buckets
    m.putWord(0x80326d24, Record);
    m.putWord(Record + 8, Record + 40);
    m.putWord(0x8031d074, ScriptStack);
    m.putWord(SharedThreat + 20, Source);
    auto sound = [&](Address listener, float x, unsigned event) {
        begin(0x8011e034);
        m.put(SharedThreat, x);
        cpu.gpr[3] = 5;
        cpu.gpr[4] = event;
        cpu.gpr[5] = listener;
        cpu.gpr[6] = SharedThreat;
        cpu.gpr[7] = 1;
        run();
    };
    const auto initial = f.ram;
    for (int trial = 0; trial < 4; ++trial) {
        std::copy(initial.begin(), initial.end(), f.ram.begin());
        hearingEnabled = trial >= 2;
        reversed = trial % 2;
        deliveries = 0;
        counters = {};
        sound(reversed ? Second : First, reversed ? 32 : 2, 49);
        sound(reversed ? First : Second, reversed ? 2 : 32, 49);
        if (hearingEnabled) {
            assert(m.word(Timers + 12) == BlocksBase && m.word(BlocksBase + 32) == 1);
            sound(First, 99, 49); // KEEP_EARLIER rejects this duplicate
            assert(m.word(EventPool + 12) == 2 && counters.snapshots == 2);
            sound(First, 4, 48);
            assert(m.word(EventPool + 12) == 3);
            assert(m.word(BlocksBase + 80 + 36) == 0x534e4421);
            begin(0x8011e558);
            cpu.gpr[3] = 48;
            cpu.gpr[4] = First;
            run();
            assert(m.word(EventPool + 12) == 2);
            assert(m.word(EventPool + 24) == BlocksBase + 80);
            assert(m.word(BlocksBase + 80 + 36) == BlocksBase + 120);
        }
        begin(0x8011dee8);
        cpu.fpr[1] = 5;
        run();
        assert(!deliveries && m.word(EventPool + 12) == (hearingEnabled ? 2u : 0u));
        if (hearingEnabled)
            assert(m.word(Record + 20) == BlocksBase && m.word(BlocksBase + 20) == Source);
        m.putWord(Source + 0x24, 102); // slot reused before script execution
        begin(0x8011d920);
        cpu.gpr[3] = 16;
        run();
        assert(deliveries == 2 && !m.word(EventPool + 12));
        assert(counters.staleSources == (hearingEnabled ? 2u : 0u));
    }

    // Run PropagateSoundToMe through the real distance gate. An audible
    // gunshot reaches IsValidTargetTeam. A miss unwinds both MakeNoise frames.
    auto audible = [&](float distance, unsigned bullet = 20) {
        shot(f, bullet);
        begin(0x800f4260);
        cpu.lr = 0x800f4178;
        cpu.gpr[1] = Stack + 112;
        cpu.gpr[3] = Soldier + 0x7b0;
        cpu.gpr[4] = 1;
        cpu.gpr[5] = Stack + 0xe0;
        cpu.gpr[6] = Shooter;
        cpu.gpr[7] = 1;
        cpu.gpr[31] = Soldier; // last listener in MakeNoise
        cpu.fpr[1] = 3;
        m.put(Stack + 0xe0, 0);
        m.put(Stack + 0xe4, 0);
        m.put(Stack + 0xe8, distance);
        for (int n = 0; n < 16 && cpu.pc != 0x8014ce24 && cpu.pc != 0x800dce8c; ++n) {
            if (boundary(cpu.pc))
                assert(!intercept(cpu));
            assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
        }
        assert(cpu.pc == 0x8014ce24 || cpu.pc == 0x800dce8c);
        return cpu.pc == 0x800dce8c;
    };
    gunfireEnabled = false;
    assert(audible(2.99f) && !audible(3) && !audible(3.62f));
    gunfireEnabled = true;
    assert(audible(3.62f) && audible(3.99f) && !audible(4) && !audible(4.01f));
    assert(!audible(3.62f, 19) && audible(2.99f, 19));

    // Execute the actual player loop from GetPosition through both cone
    // tests and the return. Translate, rotate and reverse the same setup.
    auto leave = [&](float y, float delta, bool rotate = false) {
        begin(0x800e3948);
        cpu.gpr[27] = 0x802a0000;
        cpu.gpr[28] = 0x802c0000;
        cpu.gpr[30] = Buddy;
        cpu.fpr[25] = 5;
        cpu.fpr[26] = 0.78539824f;
        cpu.fpr[28] = 1;
        m.put(Buddy + 0x20, 0.5f);
        m.putWord(Stack + 0xdc, Stop);
        for (unsigned i : {0, 4, 8}) {
            const bool axis = i == (rotate ? 0 : 4);
            m.put(Stack + 0x18 + i, axis ? 1 : 0);
            m.put(Stack + 0x28 + i, axis ? y : 0);
            m.put(Stack + 0x38 + i, axis ? y + delta : 0);
        }
        return run();
    };
    gunnerEnabled = false;
    assert(leave(3, -1) && !leave(103, -1) && leave(103, -101));
    for (float delta : {-4.99f, -5.f, -5.01f})
        assert(!leave(103, delta));
    gunnerEnabled = true;
    assert(leave(3, -1) && leave(103, -1) && !leave(103, -101));
    for (bool rotate : {false, true}) {
        assert(leave(103, -4.99f, rotate) && !leave(103, -5, rotate));
        assert(!leave(103, -5.01f, rotate) && !leave(103, 1, rotate));
    }

    // Run the original marker call through the range, cone and occlusion
    // checks. Supply the turret view and the environment ray results.
    stoppedTank(f);
    constexpr Address Look = 0x80004000;
    m.putWord(Tank + 0x72c, Record);
    m.putWord(Record + 112, 0);
    m.putWord(Record + 116, Look);
    m.put(Tank + 0x6a8, 1.222f);
    m.put(0x802a26d8, 0.001f);
    m.put(0x802a2790, 1);
    m.put(0x802a2798, 1);
    m.put(0x802a279c, 0.8f);
    m.put(0x802a27a4, 0.8f);
    m.put(0x802a27a8, 1.2f);
    auto visible = [&](bool enabled, float facing, bool blocked, unsigned expectedRays) {
        tankArrivalEnabled = enabled;
        begin(0x800db65c);
        cpu.gpr[28] = Tank;
        cpu.gpr[30] = Point;
        cpu.gpr[31] = Marker;
        unsigned rays = 0;
        for (int i = 0; i < 100 && cpu.pc != MarkerSightReturn; ++i) {
            if (boundary(cpu.pc))
                assert(!intercept(cpu));
            if (cpu.pc == Look) {
                for (unsigned j : {0, 4, 8}) {
                    m.put(cpu.gpr[4] + j, j == 0 ? facing : 0);
                    m.put(cpu.gpr[5] + j, 0);
                }
            } else if (cpu.pc == 0x800d88a4) {
                assert(m.number(cpu.gpr[3]) == 0 && m.number(cpu.gpr[4]) == m.number(Point));
                ++rays;
                cpu.gpr[3] = blocked;
            } else if (cpu.pc == 0x80270538 || cpu.pc == 0x80270840) {
                cpu.fpr[1] = cpu.pc == 0x80270538 ? std::sqrt(cpu.fpr[1]) : std::cos(cpu.fpr[1]);
            } else {
                assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
                continue;
            }
            cpu.pc = cpu.lr;
        }
        assert(cpu.pc == MarkerSightReturn && rays == expectedRays);
        return cpu.gpr[3];
    };
    assert(!visible(false, 1, false, 0));
    assert(visible(true, 1, false, 1));
    assert(!visible(true, -1, false, 0));
    assert(!visible(true, 1, true, 2));
    m.putWord(Tank + 0x5e8, 8); // original vision disable
    assert(!visible(true, 1, false, 0));
    m.putWord(Tank + 0x5e8, 0);
    m.put(Point, 30);
    assert(visible(false, 1, false, 1) && visible(true, 1, false, 1));

    // Run the original UpdateStatus call, flag check, aim copies and epilogue.
    hotel(f);
    m.put(Tank + 0x730, 1);
    m.put(Tank + 0x734, 1);
    auto updateTank = [&](bool enabled, unsigned flags, Address actor) {
        tankAimEnabled = enabled;
        begin(0x800de514);
        cpu.gpr[31] = Tank;
        m.putWord(Stack + 0x24, Stop);
        m.putWord(Tank + 0x5e8, flags);
        m.putWord(Tank + 0xb0, actor ? 0 : 1);
        m.putWord(Tank + 0xb4, actor);
        m.putWord(Tank + 0xb8, actor ? 0 : Marker);
        for (unsigned i = 0; i < 32; i += 4)
            m.put(Scene + 0xbd0 + i, 99);
        run();
        const bool updated = (flags & 2) && (actor || enabled);
        for (unsigned i : {0, 4, 8}) {
            assert(m.number(Scene + 0xbd0 + i) == (updated ? 12.f + i : 99));
            assert(m.number(Scene + 0xbe0 + i) == (updated ? -17.f + i : 99));
        }
        assert(m.number(Scene + 0xbdc) == 99 && m.number(Scene + 0xbec) == 99);
        assert(m.word(Tank + 0xb4) == actor && m.word(Tank + 0xb8) == (actor ? 0 : Marker));
    };
    for (bool enable : {false, true}) {
        updateTank(enable, 0, 0);
        updateTank(enable, 2, 0);
        updateTank(enable, 2, Player);
        updateTank(enable, 2, Buddy);
    }
    assert(counters.tankAims == 1);

    // Start at the script calls and query the original IsBuddyInArea.
    auto change = [&](int id) {
        begin(id > 0 ? 0x80117d4c : 0x80117e40);
        cpu.gpr[3] = Buddy;
        cpu.gpr[30] = std::abs(id);
        cpu.gpr[31] = Record;
        m.putWord(0x8032638c, Record + 0x40);
        m.putWord(Stack + 0x14, Stop);
        run();
    };
    auto inArea = [&](unsigned id) {
        begin(0x800e5644);
        cpu.gpr[3] = Buddy;
        cpu.gpr[4] = id;
        return run();
    };
    for (bool enable : {false, true}) {
        zonesEnabled = enable;
        change(1);
        change(2);
        assert(!inArea(1) && inArea(2));
        change(-2);
        assert(inArea(1) == enable && inArea(2) != enable);
        change(-1);
        assert(!inArea(1) && !inArea(2));
    }
    dlclose(lib);
}
#endif
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    const std::string_view test(argv[1]);
    if (test == "hearing")
        hearing();
    else if (test == "events")
        eventFields();
    else if (test == "gunfire") {
        gunfireRange();
        hearingMatrix();
    } else if (test == "gunner")
        gunnerDistance();
    else if (test == "arrival")
        tankArrivalRange();
    else if (test == "tank")
        tankAim();
    else if (test == "zones") {
        zones();
        zoneSequences();
    } else if (test == "guards")
        guards();
#ifdef CHECK_GAME_MODULE
    else
        translated(argv[1]);
#else
    else
        return 1;
#endif
}
