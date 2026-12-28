// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/NetworkLayout.hpp"
#include "../runtime/AILayout.hpp"
#include "../runtime/Dispatch.hpp"
#include "../runtime/Companions.hpp"
#include "SceneryFixture.hpp"
#include <cassert>
#include <cstdio>
#include <string_view>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

using namespace enhanced;
using namespace enhanced::navigation;

namespace {
constexpr Address Base = 0x80800000, Cells = Base + 0x100, Vertices = Base + 0x200,
                  Trees = Base + 0x400, Plane = Base + 0x500, Body = Base + 0x600,
                  Move = Base + 0x700, Path = Base + 0x800, Source = Base + 0x900,
                  Result = Base + 0xa00, Player = Base + 0xb00, Stack = Base + 0x3000;
constexpr Address A = Cells, B = Cells + 16, C = Cells + 32, D = Cells + 48;

struct Guest {
    Address pc{}, lr{}, gpr[32]{};
    double fpr[32]{};
    unsigned char *ram = nullptr;
    unsigned ram_size = 0x1800000, exception = 0;
};

struct Fixture {
    Guest cpu;
    std::vector<unsigned char> ram = std::vector<unsigned char>(cpu.ram_size);
    Memory m{ram.data()};
    Session session;

    Fixture() {
        cpu.ram = ram.data();
        play::session = &session;
        session.logical = 12;
        m.putWord(0x802c1b3c, 1);
        m.putWord(0x803e6d98, Player);
        m.putWord(0x802c3470, Vertices);
        m.putWord(0x802c3474, 16);
        m.putWord(0x802c3478, Cells);
        m.putWord(0x802c347c, 4);
        m.putWord(0x802c3480, Trees);
        m.putWord(0x802c3484, 2);
        for (unsigned i : {0u, 1u}) {
            const auto plane = Plane + i * 24;
            m.putWord(Trees + i * 12, plane);
            m.putWord(Trees + i * 12 + 4, 1);
            m.putWord(Trees + i * 12 + 8, i << 24);
            m.put(plane, 1);
            m.put(plane + 12, -6);
            m.putWord(plane + 16, ~(i * 2 + 1));
            m.putWord(plane + 20, ~(i * 2));
        }
        m.putWord(Path + 8, A);
        m.putWord(Path + 0x14, A);
        m.putWord(Path + 0x1c, Body);
        m.putWord(Path + 0x20, Move);
        m.putWord(Path + 0x28, 1);
        m.putWord(Path + 0x80, B);
        m.putWord(Path + 0xb4, 1);
        for (unsigned i = 0; i < 4; ++i)
            polygon(i, 10);
    }
    ~Fixture() { play::session = nullptr; }

    void polygon(unsigned i, float z, float rise = 0) {
        const Address a = Cells + i * 16, indices = Base + 0x340 + i * 12;
        const float x = i % 2 ? 12.f : 0.f;
        m.putWord(a + 4, 0x04000100 | (i / 2));
        m.putWord(a + 8, indices);
        unsigned v = i * 4;
        m.putWord(indices, v << 16 | (v + 1));
        m.putWord(indices + 4, (v + 2) << 16 | (v + 3));
        for (Point p : {Point{x - 6, -5, z}, {x + 6, -5, z + rise},
                        {x + 6, 5, z + rise}, {x - 6, 5, z}})
            write(m, Vertices + 12 * v++, p);
    }
    void link(unsigned i, unsigned next) {
        // A two-byte-aligned BPD link including the two high type bits.
        Address a = Cells + i * 16, links = Base + 0x380 + i * 8;
        m.putWord(a + 4, 0x03010100 | (i / 2));
        m.putWord(a + 12, links + 2);
        m.putWord(links, 0xc000 | next);
    }
    bool at(Address pc) {
        cpu.pc = cpu.lr = pc;
        return intercept(cpu);
    }
};

namespace buddies = enhanced::companions;
constexpr Address Ally = Base + 0x5000, Soldier = Base + 0x7000, Script = Base + 0x9000,
                  Buddy = Ally + 0xc68, Follow = Base + 0x9400, Profile = Base + 0x10000;
// Raw GR8E69 bytes and numeric offsets keep the fixture independent of
// the runtime descriptions. Each truncated prefix must take the fallback.
void layoutBounds() {
    Fixture f;
    auto m = f.m;
    constexpr Address limit = 0x81800000, ai = limit - 0x59c, actor = limit - 0x1000;
    m.putWord(ai + 8, Soldier);
    m.putWord(Soldier + 0x15a8, ai);
    m.putWord(Soldier + 0xffc, 0x3e800000); // 0.25
    auto *identity = f.ram.data() + f.ram.size() - 4;
    identity[0] = 2;
    identity[1] = 4;
    identity[2] = 0x12;
    identity[3] = 0x34;
    assert(m.word(Soldier + offsetof(layout::ai::SoldierObject, aiObject)) == ai);
    assert(m.word(ai + layout::ai::Team) == 0x02041234);
    assert(soldierRadius(m, ai) == 0.25f);
    assert(soldierRadius(m, ai + 4) == 0.3f);
    assert(soldierRadius(m, ai - 1) == 0.3f);
    identity[1] = 7;
    assert(soldierRadius(m, ai) == 0.3f);

    m.putWord(Ally + 8, actor);
    m.putWord(Ally + 0x598, 0x0104fffe);
    m.putWord(actor + 0xffc, 0x3eb00000); // 0.34375
    assert(soldierRadius(m, Ally) == 0.34375f);
    m.putWord(Ally + 8, actor + 4);
    assert(soldierRadius(m, Ally) == 0.3f);

    // Only the distance and miss count may change on a successful sample.
    m.putWord(Path + 0x98, 0x12345678);
    m.put(Path + 0x9c, 16.f);
    m.putWord(Path + 0xa0, 2);
    m.putWord(Path + 0xa4, 0x89abcdef);
    assert(!stalled(m, Path, 9.f));
    assert(m.word(Path + 0x98) == 0x12345678 && m.word(Path + 0x9c) == 0x41100000);
    assert(m.word(Path + 0xa0) == 0 && m.word(Path + 0xa4) == 0x89abcdef);
}

struct BuddyFixture : Fixture {
    BuddyFixture() {
        buddies::squad = {};
        buddies::counters = {};
        m.putWord(0x802f80c8, Profile);
        m.putWord(Profile + 0x31664, 0x01040000);
        m.putWord(0x803e6d90, Base);
        m.putWord(buddies::FirstAI, Ally);
        m.putWord(buddies::Follow, Follow);
        m.putWord(Follow, Follow + 64);
        std::memcpy(ram.data() + (Follow - 0x80000000) + 72, "BuddyFollow", 12);
        m.putWord(Ally + 8, Soldier);
        m.putWord(Ally + 12, Script);
        m.putWord(Ally + 16, 3);
        m.putWord(Ally + 0x598, 0x01040000);
        m.putWord(Ally + 0x244, A);
        m.putWord(Ally + 0x258, 1);
        m.putWord(Ally + 0x344, 1);
        m.putWord(Ally + 0x360, Player);
        m.put(Ally + 0x730, 100);
        m.putWord(Buddy, Ally);
        m.putWord(Buddy + 0x24, 1);
        m.putWord(Buddy + 8, 1);
        m.putWord(Buddy + 12, 0x802e7d28);
        m.putWord(Player + 0xd4c, 0x80000000);
        m.putWord(Player + 0xd44, 0x08000000);
        write(m, Player + 0x80, {0, 0, 10});
        write(m, Player + 0x11d0, {0, 0, 11.2f});
        write(m, Player + 0x11b0, {0, 1, 0});
        write(m, Ally + 0x30, {0, 2, 10});
        m.put(Soldier + 0xffc, 0.30f);
        write(m, Soldier + 0x1000, {0, 2, 10.3f});
        write(m, Soldier + 0x1040, {0, 2, 10.9f});
        m.putWord(Stack + 0x14, 0x800e52e0);
        cpu.gpr[1] = Stack;
    }
    bool bump(float now, Address pc = buddies::Bump) {
        m.put(buddies::Clock, now);
        cpu.pc = pc;
        cpu.lr = 0x800be9cc;
        cpu.gpr[3] = Buddy;
        return buddies::intercept(cpu);
    }
    bool score(float now, float gap) {
        m.put(buddies::Clock, now);
        cpu.gpr[31] = Buddy;
        cpu.fpr[1] = gap;
        cpu.pc = cpu.lr = buddies::ScoredDistance;
        return buddies::intercept(cpu);
    }
    bool aim(float now) { return score(now, 2.25f); }
    void visibility(bool blocked) {
        assert(cpu.pc == buddies::Vision && cpu.gpr[3] == Player + 0x11d0);
        assert(cpu.gpr[4] == Soldier + 0x1040 && cpu.gpr[6] == Soldier);
        cpu.gpr[3] = blocked;
        cpu.pc = cpu.lr;
        cpu.fpr[1] = -25;
        assert(!buddies::intercept(cpu));
        assert(cpu.fpr[1] == 2.25 && cpu.gpr[28] == 0);
    }
    bool move() {
        cpu.pc = Retreat;
        cpu.lr = 0x800dcbc8;
        cpu.gpr[31] = Player;
        cpu.gpr[3] = Ally + 0x230;
        cpu.gpr[5] = 0;
        cpu.gpr[26] = Result;
        cpu.fpr[1] = 6;
        m.putWord(Stack + 0x44, 0x800fbd00);
        return buddies::intercept(cpu);
    }
};

void contact() {
    BuddyFixture f;
    auto m = f.m;
    m.putWord(Buddy + 0x40, 1);
    m.put(Buddy + 0x44, 5);
    assert(!f.bump(5) && m.word(Buddy + 0x40));
    assert(!f.bump(5.01f) && !m.word(Buddy + 0x40));
    m.putWord(Buddy + 8, 0);
    m.putWord(Buddy + 0x40, 1);
    assert(f.bump(6) && f.cpu.pc == f.cpu.lr && !m.word(Buddy + 0x40));
    m.putWord(Buddy + 0x40, 1);
    assert(!f.bump(6, buddies::Enable) && !m.word(Buddy + 0x40));
    m.putWord(Buddy + 8, 1);
    m.putWord(Buddy + 0x40, 1);
    m.put(Buddy + 0x44, 20);
    write(m, Ally + 0x30, {0, 1, 10});
    m.putWord(Ally + 0x378, Buddy);
    m.putWord(Ally + 0x594, 8);
    for (int i = 0; i < 5; ++i)
        assert(!f.bump(7 + i * 0.25f));
    assert(f.bump(8.25f) && f.cpu.pc == progression::Trigger && f.cpu.gpr[4] == 297);
    assert(f.cpu.gpr[3] == Follow && f.cpu.gpr[6] == Script && f.move());
    float first = m.number(Result);
    for (int i = 1; i < 5; ++i)
        assert(!f.bump(8.25f + i * 0.25f));
    assert(f.bump(9.5f) && f.move() && m.number(Result) * first < 0);
    for (int i = 1; i <= 8; ++i)
        assert(!f.bump(9.5f + i * 0.25f)); // bounded
    assert(buddies::counters.retries == 2);
    m.putWord(Buddy + 0x28, 1);
    for (int i = 0; i < 7; ++i)
        assert(!f.bump(13 + i * 0.25f)); // original CantReachTarget cooldown
    m.putWord(Buddy + 0x28, 0);
    m.putWord(Ally + 0x594, 4);
    assert(!f.bump(14.75f)); // normal follow
    m.putWord(Ally + 0x378, 0);
    assert(!f.bump(15)); // the previous order still owns the cookie
    m.putWord(Ally + 0x594, 0);
    assert(f.bump(15) && f.cpu.gpr[4] == 268 && f.cpu.gpr[3] == Script);
    assert(!f.bump(15, buddies::Disable) && !m.word(Buddy + 0x40));
}

void yield() {
    BuddyFixture f;
    auto m = f.m;
    assert(!f.aim(1) && !f.aim(1.25f));
    m.putWord(Player + 0xd44, 0);
    assert(!f.aim(1.5f));
    m.putWord(Player + 0xd44, 0x08000000);
    assert(!f.aim(2) && f.aim(2.5f));
    f.visibility(true);
    assert(!m.word(Buddy + 0x40) && !f.move());
    assert(!f.aim(3));
    ++f.session.motionEpoch;
    assert(!f.aim(3.5f) && f.aim(4));
    f.visibility(false);
    assert(m.word(Buddy + 0x40) && f.move() && f.cpu.pc == 0x800dcbfc);
    assert(std::abs(m.number(Result)) >= 1 && m.number(Result + 8) == 10);
    m.putWord(Buddy + 0x40, 0);
    write(m, Ally + 0x30, read(m, Result));
    assert(!f.aim(4.5f) && f.cpu.fpr[1] == 0); // do not immediately follow back
    write(m, Ally + 0x30, {0, 2, 10});
    assert(!f.aim(5) && f.cpu.fpr[1] == 2.25);
    m.putWord(Ally + 16, 4);
    assert(!f.aim(7) && !f.aim(7.5f));
    m.putWord(Ally + 16, 3);
    m.putWord(Ally + 0x378, Script);
    assert(!f.aim(8) && !f.aim(8.5f));
    m.putWord(Ally + 0x378, 0);
    write(m, Ally + 0x30, {1, 2, 10});
    assert(!f.aim(9) && !f.aim(9.5f));
    write(m, Ally + 0x30, {0, 2, 10});
    m.putWord(Ally, Script);
    m.putWord(Script + 0x598, 0x02040000);
    write(m, Script + 0x30, {0, 1, 10});
    assert(!f.aim(10) && !f.aim(10.5f)); // enemy is nearer
    m.putWord(Ally, 0);
    m.putWord(A + 4, 0x04000000);
    assert(!f.aim(11) && f.aim(11.5f));
    f.visibility(false);
    assert(!m.word(Buddy + 0x40)); // no safe route
    m.putWord(A + 4, 0x04000100);
    buddies::squad.members[1].ai = Script;
    buddies::squad.members[1].destination = {-1.35f, 2.3f, 10};
    buddies::squad.members[1].until = 14;
    assert(!f.aim(12) && f.aim(12.5f));
    f.visibility(false);
    assert(f.move() && m.number(Result) > 0); // reserved side
    ++f.session.motionEpoch;
    assert(!f.move());
    f.polygon(0, 10, 0.4f);
    Point sloped{0, 1, 10};
    assert(buddies::floorHeight(Mesh{m}, A, sloped) && std::abs(sloped.z - 10.2f) < 0.001f);
    for (auto pc : {buddies::ScoredDistance, buddies::Bump, buddies::Enable, buddies::Disable,
                    buddies::CoverScore, buddies::MovePoint})
        assert(buddies::boundary(pc) && !dispatch::routed(pc));
}

struct ArrivalFixture : BuddyFixture {
    ArrivalFixture() {
        assert(buddies::followEnabled);
        m.putWord(Player + 0xd44, 0);
        m.putWord(Ally + 0x378, Buddy);
        m.putWord(Buddy + 0x24, 0);
        m.putWord(Ally + 0x594, 2);
        m.put(Buddy + 0x14, 3);
        m.put(Buddy + 0x18, 6);
    }
    ~ArrivalFixture() { buddies::followEnabled = true; }
    double scoreGap(float now, float gap) {
        assert(!score(now, gap));
        assert(cpu.pc == buddies::ScoredDistance && cpu.lr == cpu.pc);
        return cpu.fpr[1];
    }
    void retreatSample(float now, unsigned cookie = 8) {
        m.putWord(Ally + 0x594, cookie);
        m.putWord(Buddy + 0x40, 1);
        m.put(Buddy + 0x44, now + 3);
        assert(scoreGap(now, 4.875f) == 4.875);
        m.putWord(Ally + 0x594, 2);
        m.putWord(Buddy + 0x40, 0);
        m.put(Buddy + 0x44, 0);
    }
};

struct DoorwayFixture : ArrivalFixture {
    DoorwayFixture() {
        m.putWord(Ally + 0x378, 0);
        m.putWord(Ally + 0x594, 0);
        m.putWord(Buddy + 0x24, 1);
        m.putWord(Ally + 0x344, 1);
        m.putWord(Ally + 0x360, Player);
        m.put(Ally + 0x364, 6);
        m.put(Ally + 0x730, 500);
        write(m, Ally + 0x30, {5, 0, 10});
        write(m, Player + 0x80, {9, 0, 10});
        link(0, 1);
        scenery_fixture::wall(m, 6, -2, 6, 2, 9, 12);
    }
};

void doorway() {
    DoorwayFixture f;
    auto m = f.m;
    assert(f.scoreGap(1, 4) == 4);
    assert(f.scoreGap(1, 4) == 4); // repeat in the same update
    const auto before = f.ram;
    assert(f.scoreGap(1.2f, 4) > 6);
    m.put(buddies::Clock, 1);
    assert(f.ram == before); // never write a new route, position or threshold

    // The guest starts the walk and the direct distance shrinks below
    // three before the companion has rounded the corner.
    m.putWord(Ally + 0x378, Buddy);
    m.putWord(Ally + 0x594, 2);
    m.putWord(Buddy + 0x24, 0);
    write(m, Player + 0x80, {7, 0, 10});
    assert(f.scoreGap(1.4f, 2) > 3);
    for (int i = 8; i <= 15; ++i)
        assert(f.scoreGap(i * 0.2f, 2) > 3);
    assert(f.scoreGap(3.4f, 2) == 2); // no indefinite push against a wall
    assert(f.scoreGap(3.6f, 2) == 2);
    m.putWord(Ally + 0x378, 0);
    m.putWord(Ally + 0x594, 0);
    m.putWord(Buddy + 0x24, 1);
    ++f.session.motionEpoch;
    assert(f.scoreGap(3.8f, 2) == 2);
    assert(f.scoreGap(4, 2) > 6);
    m.putWord(Ally + 0x378, Buddy);
    m.putWord(Ally + 0x594, 2);
    m.putWord(Buddy + 0x24, 0);
    scenery_fixture::wall(m, 6, 1, 6, 2, 9, 12); // through the opening
    assert(f.scoreGap(4.2f, 2) == 2);
}

void doorwayGuards() {
    DoorwayFixture f;
    auto m = f.m;
    auto blocked = [&] {
        ++f.session.motionEpoch;
        assert(f.scoreGap(1, 4) == 4 && f.scoreGap(1.2f, 4) == 4);
    };
    auto guard = [&](Address field, unsigned value) {
        const auto previous = m.word(field);
        m.putWord(field, value);
        blocked();
        m.putWord(field, previous);
    };
    guard(Ally + 16, 4); // combat
    guard(Ally + 0xb4, Script);
    guard(Ally + 0xb8, Script);
    guard(Ally + 0x378, Script);
    guard(Ally + 0x37c, Script);
    guard(Ally + 0xd60, 1); // forced cover
    guard(Ally + 0x360, Script);
    guard(Ally + 0x1ec, 1);
    guard(Ally + 0x258, 0);
    guard(Buddy + 0x28, 1);
    guard(Player + 0xd44, 0x8000);
    guard(0x803e6da8, 0x817ffffc); // incomplete world
    guard(A + 4, 0x04000100); // disconnected
    guard(A + 12, 0x817fffff); // malformed link
    guard(B + 4, 0x04000000); // disabled
    guard(B + 4, 0x04000101); // different network
    write(m, Player + 0x80, {9, 0, 11});
    blocked(); // wrong floor
    write(m, Player + 0x80, {9, 0, 10});
    buddies::followEnabled = false;
    blocked();
    buddies::followEnabled = true;
    scenery_fixture::wall(m, 6, -2, 6, 2, 9, 11);
    blocked(); // low cover
    scenery_fixture::wall(m, 6, -2, 6, 2, 9, 12, 2);
    blocked(); // pass-through
}

void shieldedContact() {
    DoorwayFixture f;
    auto m = f.m;
    write(m, Player + 0x80, {6.5f, 0, 10});
    const auto ignored = [&](float remaining) {
        ++f.session.motionEpoch;
        m.putWord(Buddy + 0x40, 1);
        m.put(Buddy + 0x44, 1 + remaining);
        assert(f.scoreGap(1, 1.5f) == 1.5);
        return !m.word(Buddy + 0x40) && !m.word(Buddy + 0x44);
    };
    assert(ignored(5.967f));
    assert(!ignored(3)); // existing retreat
    m.putWord(Ally + 0x594, 8);
    assert(!ignored(6));
    m.putWord(Ally + 0x594, 0);
    buddies::retryEnabled = false;
    assert(!ignored(6));
    buddies::retryEnabled = true;
    m.putWord(Ally + 0xb8, Script);
    assert(!ignored(6));
    m.putWord(Ally + 0xb8, 0);
    scenery_fixture::wall(m, 6, 1, 6, 2, 9, 12);
    assert(!ignored(6)); // close in open space
}

void followArrival() {
    ArrivalFixture f;
    auto m = f.m;
    // Neither retreat cookie counts as a closing stride.
    for (unsigned cookie : {7u, 8u}) {
        f.retreatSample(1, cookie);
        assert(f.scoreGap(1.2f, 3.5f) == 3.5);
    }
    assert(f.scoreGap(1.6f, 4.375f) == 4.375);
    const auto before = f.ram;
    assert(f.scoreGap(1.8f, 3.5f) == 3);
    m.put(buddies::Clock, 1.6f);
    assert(f.ram == before);
    // Slow approach, turning away, already inside and excessive stride.
    assert(f.scoreGap(2, 3.375f) == 3.375);
    assert(f.scoreGap(2.2f, 3.5f) == 3.5);
    assert(f.scoreGap(2.4f, 2.75f) == 2.75);
    assert(f.scoreGap(2.6f, 6) == 6);
    assert(f.scoreGap(2.8f, 4) == 4);
    assert(buddies::counters.braked == 1);
    m.put(Buddy + 0x14, 4);
    m.put(Buddy + 0x18, 5);
    assert(f.scoreGap(3, 5.75f) == 5.75);
    assert(f.scoreGap(3.2f, 4.75f) == 4.75);
    assert(f.scoreGap(3.4f, 4.25f) == 4);
}

void followGuards() {
    ArrivalFixture f;
    auto m = f.m;
    assert(f.scoreGap(1, 4.375f) == 4.375);
    write(m, Player + 0x80, {0, 1, 10});
    assert(f.scoreGap(1.2f, 3.5f) == 3.5);
    f.scoreGap(2, 4.375f);
    ++f.session.motionEpoch;
    assert(f.scoreGap(2.2f, 3.5f) == 3.5);
    f.scoreGap(3, 4.375f);
    m.putWord(Script + 36, 42);
    assert(f.scoreGap(3.2f, 3.5f) == 3.5);
    f.scoreGap(4, 4.375f);
    assert(f.scoreGap(4.6f, 3.5f) == 3.5);
    f.scoreGap(5, 4.375f);
    assert(f.scoreGap(4.9f, 3.5f) == 3.5);
    const auto guard = [&](Address field, unsigned value) {
        const auto saved = m.word(field);
        f.scoreGap(9, 4.375f);
        m.putWord(field, value);
        assert(f.scoreGap(9.2f, 3.5f) == 3.5);
        m.putWord(field, saved);
    };
    guard(Ally + 16, 4);
    guard(Ally + 0x378, 0);
    guard(Ally + 0x37c, Script);
    guard(Ally + 0x594, 1);
    guard(Buddy + 8, 0);
    guard(Buddy + 0x24, 1);
    guard(Buddy + 0x28, 1);
    guard(Buddy + 0x40, 1);
    guard(Buddy + 0x14, 0);
    guard(Buddy + 0x18, 0x7fc00000);
    guard(Stack + 0x14, 0);
    guard(Player + 0x1c28, 1);
    f.scoreGap(10, 4.375f);
    buddies::followEnabled = false;
    assert(f.scoreGap(10.2f, 3.5f) == 3.5);
    assert(!buddies::counters.braked);
}

constexpr Address Zone = Ally + 0x364, Cover = Ally + 0xd10, Rifle = Ally + 0xc10,
                  Threat = Ally + 0x7c0 + 14 * 64, Enemy = Base + 0xa000;

struct TacticsFixture : ArrivalFixture {
    TacticsFixture() {
        m.put(Buddy + 28, 10);
        m.putWord(Buddy + 0x24, 1);
        m.putWord(Ally + 0x378, 0);
        m.putWord(Ally + 0x594, 0);
        m.putWord(Ally + 0x344, 1);
        m.putWord(Ally + 0x360, Player);
        m.put(Zone, 6);
        m.putWord(Cover, Ally);
        m.putWord(Cover + 8, 1);
        m.putWord(Cover + 12, 0x802e8180);
        m.putWord(Ally + 0x1e0, 11);
        m.put(Ally + 0x1e4, 1.25f);
        m.putWord(Ally + 0x1e8, Move);
        m.putWord(Ally, Enemy);
        m.putWord(Enemy + 12, Script + 64);
        m.putWord(Enemy + 0x598, 0x02040000);
        m.put(Enemy + 0x730, 15);
        write(m, Enemy + 0x30, {29, 0, 10});
        m.putWord(Ally + 0x7b4, Ally);
        m.putWord(Ally + 0x7bc, Script);
        m.putWord(Ally + 0xb84, Threat);
        m.put(Threat + 0x3c, 2.f);
        m.putWord(Threat, 1);
        m.putWord(Threat + 32, 6);
        m.putWord(Threat + 36, Script + 64);
        m.putWord(Stack + 36, 0x800f6590);
        goal(28);
        scoreGap(1, 2);
        scoreGap(1.2f, 2);
    }
    void goal(float distance) {
        write(m, Move, {distance, 0, 10});
        write(m, Threat + 16, read(m, Move));
    }
    void combat() {
        m.putWord(Ally + 16, 4);
        m.putWord(Ally + 0x378, Rifle);
        m.putWord(Rifle, Ally);
        m.putWord(Rifle + 12, 0x802e7ea0);
        m.putWord(Ally + 0x1e0, 3);
        m.putWord(Ally + 0xb4, Enemy);
        m.putWord(Enemy + 0x598, 0x02040000);
        cpu.gpr[30] = 1;
    }
    void cover(Address caller = 0x800e28c4) {
        cpu.pc = buddies::CoverScore;
        cpu.lr = caller;
        cpu.gpr[3] = Cover;
        assert(!buddies::intercept(cpu));
        assert(cpu.pc == buddies::CoverScore && cpu.gpr[3] == Cover);
    }
    bool declined() {
        cpu.pc = cpu.lr = buddies::MovePoint;
        cpu.gpr[3] = Ally;
        bool handled = buddies::intercept(cpu);
        assert(cpu.pc == (handled ? buddies::WalkResult : buddies::MovePoint));
        assert(cpu.lr == cpu.pc && cpu.gpr[3] == (handled ? 0 : Ally));
        return handled;
    }
    void pass(Address field, unsigned value) {
        const auto saved = m.word(field);
        m.putWord(field, value);
        assert(!declined());
        m.putWord(field, saved);
    }
};

struct AwarenessFixture : TacticsFixture {
    static constexpr Address Alert = Base + 0x9800, EnemyScript = Script + 64;
    AwarenessFixture() {
        buddies::awareness::enabled = true;
        m.putWord(Ally, Enemy);
        m.putWord(Ally + 0x7b4, Ally);
        m.putWord(Ally + 0x7bc, Script);
        m.put(Ally + 0x698, 35);
        m.put(Ally + 0x730, 100);
        m.putWord(Threat + 0x28, 1);
        m.putWord(Threat + 0x34, 1);
        m.put(Threat + 0x3c, 5.9f);
        m.putWord(Enemy + 12, EnemyScript);
        m.putWord(Enemy + 0x598, 0x02040000);
        m.putWord(Enemy + 0xb4, Ally);
        m.putWord(Enemy + 0xd8, 1);
        m.put(Enemy + 0x730, 15);
        write(m, Enemy + 0x30, {29, 0, 10}); // moved one unit since the report
        m.putWord(Soldier + 0x120, Script);
        m.putWord(Soldier + 0x160, ~0u);
        m.putWord(Soldier + 0x18c, Alert);
        m.putWord(Soldier + 0x15a8, Ally);
        constexpr char idle[] = "AI/AlertIdling/AlertLow:Alert";
        std::memcpy(ram.data() + (Alert - 0x80000000), idle, sizeof(idle));
        cpu.pc = 0x800a3428;
        cpu.lr = 0x800bc96c;
        cpu.gpr[3] = Soldier;
        assert(buddies::boundary(cpu.pc) && !dispatch::routed(cpu.pc));
    }
    void hitReaction() {
        constexpr char hit[] = "AI/HitsDeaths/HitReactions";
        std::memcpy(cpu.ram + (Alert - 0x80000000), hit, sizeof(hit));
        m.putWord(Soldier + 0x15c, 1);
    }
    void check(bool turn) {
        auto expected = ram;
        if (turn) {
            write(Memory{expected.data()}, Soldier + 0x130, {28, 0, 10});
            Memory{expected.data()}.putWord(Soldier + 0x290, 1);
        }
        Guest prior = cpu;
        assert(!buddies::intercept(cpu));
        assert(cpu.pc == prior.pc && cpu.lr == prior.lr && cpu.gpr[3] == prior.gpr[3]);
        assert(!std::memcmp(ram.data(), expected.data(), ram.size()));
    }
    void reject(Address field, unsigned bad) {
        auto saved = m.word(field);
        m.putWord(field, bad);
        check(false);
        m.putWord(field, saved);
    }
};

void gunfireAttention() {
    AwarenessFixture f;
    auto m = f.m;
    f.check(true); // report location, never updated enemy position
    write(m, Soldier + 0x130, {11, 2, 5}); // a script now owns the pending turn
    f.check(false);
    m.putWord(Soldier + 0x290, 0);
    m.put(Soldier + 0x158, -1.64f);
    f.check(false); // already facing the sound
    m.put(Soldier + 0x158, 0);
    // After the mounted burst, a higher-ranked self report masks a
    // report from the remaining shooter outside the walkable network.
    m.putWord(Player + 0xd44, 0x10008000);
    f.check(false); // no weapon
    m.putWord(Player + 0xe98, Source);
    constexpr auto secondary = Threat - 64;
    std::memcpy(f.cpu.ram + (secondary - 0x80000000), f.cpu.ram + (Threat - 0x80000000), 64);
    m.putWord(secondary + 0x28, 0);
    m.putWord(secondary + 0x34, 0);
    m.put(secondary + 0x3c, 2.f);
    m.putWord(Threat + 32, 1);
    m.putWord(Threat + 36, Script);
    write(m, Threat + 16, read(m, Ally + 0x30));
    f.reject(Threat + 36, f.EnemyScript);
    f.reject(Threat + 32, 5);
    f.reject(Threat + 16, 0x42a00000);
    f.reject(secondary + 40, 0x01000000);
    f.reject(secondary + 0x3c, 0);
    f.reject(secondary + 0x3c, 0x3f800000); // also check age of secondary reports
    f.reject(secondary, 0);
    f.hitReaction();
    f.check(false); // reaction still running
    m.putWord(Soldier + 0x2dc, 1); // name remains after state completion
    f.reject(Soldier + 0x188, 3); // lateral path facing
    f.reject(Soldier + 0x15c, 3); // target tracking callback
    f.reject(Soldier + 0x160, 0); // queued callback
    f.check(true);
    m.putWord(Soldier + 0x290, 0);
    m.putWord(Soldier + 0x15c, 0); // standard callback after a completed hit
    f.check(true);
}

void gunfireGuards() {
    AwarenessFixture f;
    for (Address addr : {Ally + 0x1ec, Ally + 0x378, Ally + 0x37c, Ally + 0x594, Ally + 0xb0,
                         Ally + 0xb4, Ally + 0xb8, Ally + 0xd4, Ally + 0xd8, Buddy + 0x28, Buddy + 0x40, Cover + 0x18,
                         Cover + 0x50, Soldier + 0x15c, Soldier + 0x228, Soldier + 0x238,
                         Soldier + 0x157c, Player + 0x1c28, Enemy + 0xb0})
        f.reject(addr, 1);
    for (Address addr : {Ally + 8, Ally + 16, Ally + 0x258, Ally + 0x344, Ally + 0x360, Ally + 0x698, Ally + 0x730,
                         Ally + 0x7b4, Ally + 0x7bc, Buddy + 8, Buddy + 0x24, Soldier + 0x120, Soldier + 0x160,
                         Soldier + 0x18c, Enemy + 12, Enemy + 0xb4, Enemy + 0xd8, Enemy + 0x730,
                         Threat, Threat + 0x34, Threat + 0x3c, Threat + 36})
        f.reject(addr, 0);
    f.reject(Ally + 0x378, Ally + 0xcb0); // actively scripted
    f.reject(Ally + 0x37c, Ally + 0xcb0); // script scheduled to start
    f.reject(Ally + 0xb84, Threat + 4);
    f.reject(Ally + 0xb84, Threat + 64);
    f.reject(Threat + 32, 5);
    f.reject(Threat + 40, 0x01000000);
    f.reject(Threat + 40, 2);
    f.reject(Threat + 0x3c, 0x7f800000);
    f.reject(Threat + 0x3c, 0x40880000); // expired bearing from a stationary shooter
    f.reject(Threat + 16, 0x7fc00000);
    f.reject(Enemy + 0x30, 0); // source moved far from sound
    f.reject(Enemy + 0x598, 0x01040000);
    f.reject(f.EnemyScript + 36, ~0u);
    f.reject(Soldier + 0x15a8, 0x817ff500);
    f.reject(Soldier + 0x158, 0x7fc00000);
    f.reject(Player + 0xd44, 0x200);
    buddies::awareness::enabled = false;
    f.check(false);
    buddies::awareness::enabled = true;
    buddies::followEnabled = false;
    f.check(false);
    buddies::followEnabled = true;
    f.cpu.lr += 4;
    f.check(false);
    f.cpu.lr -= 4;
    f.check(true);
}

void coverZone() {
    TacticsFixture f;
    auto m = f.m;
    f.cover(); // outside combat
    f.combat();
    f.cover(0);
    for (auto field : {Cover, Cover + 8, Cover + 12, Buddy + 8, Ally + 0x344, Ally + 0x360}) {
        const auto saved = m.word(field);
        m.putWord(field, 0);
        f.cover();
        m.putWord(field, saved);
    }
    m.putWord(Cover + 24, Script);
    f.cover(); // active cover script
    m.putWord(Cover + 24, 0);
    m.putWord(Cover + 0x50, 1);
    f.cover(); // forced selection
    m.putWord(Cover + 0x50, 0);
    assert(m.number(Zone) == 6);
    m.put(Zone, 4);
    f.cover();
    assert(m.number(Zone) == 4); // custom mission zone
    m.put(Zone, 6);
    buddies::followEnabled = false;
    f.cover();
    buddies::followEnabled = true;
    assert(!buddies::counters.coverZones);
    m.put(Buddy + 28, 12);
    f.cover();
    f.cover();
    assert(m.number(Zone) == 12 && buddies::counters.coverZones == 1);
}

void investigation() {
    TacticsFixture f;
    const auto before = f.ram;
    assert(f.declined() && f.ram == before);
    f.pass(Ally + 0x1e0, 3);
    f.pass(Ally + 0x378, Rifle);
    f.pass(Ally + 0xb0, 1);
    f.pass(Ally + 0xb4, Ally); // a remembered friendly is not a gunfire target
    f.pass(Ally + 0xb8, Script);
    f.pass(Ally + 0xb84, Threat + 4);
    f.pass(Ally + 0xb84, Threat + 64);
    f.pass(Ally + 0xb84, 0);
    f.pass(Threat, 0);
    f.pass(Threat + 32, 5);
    f.pass(Threat + 36, 0);
    f.pass(Threat + 40, 0x01000000); // malformed network flag
    f.pass(Threat + 40, 2);
    f.pass(Threat + 0x3c, 0x7fc00000);
    f.pass(Threat + 0x3c, 0x3f800000); // expired
    f.pass(Threat + 16, 0x7f800000);
    f.pass(Ally + 0x7b4, Enemy);
    f.pass(Ally + 0x7bc, Script + 64);
    f.pass(Script + 64 + 36, ~0u);
    f.pass(Enemy + 12, Script); // source detached
    f.pass(Enemy + 0x730, 0);
    f.pass(Enemy + 0x598, 0x01040000);
    f.pass(Threat + 16, 0); // different scripted vector
    f.cpu.gpr[30] = 1;
    assert(!f.declined());
    f.cpu.gpr[30] = 0;
    f.goal(7.75f); // arrival overlaps the six-unit zone
    assert(!f.declined());
    // A fresh on-network shot can trigger the walk before the reacted
    // flag is set, even with no visible target or incoming attack.
    f.m.putWord(Threat + 40, 1);
    f.m.put(Threat + 0x3c, 6.f);
    f.pass(Threat + 40, 2); // plausible score must not rescue a malformed flag
    f.goal(7.76f);
    assert(f.declined() && buddies::counters.investigations == 2);
    assert(!buddies::counters.advances);
}

void lostSight() {
    TacticsFixture f;
    f.m.putWord(Ally + 0xb4, Enemy);
    f.m.putWord(Enemy + 0x598, 0x02040000);
    f.pass(Ally + 0xd8, 1); // enemy still visible
    f.pass(Ally + 0xb8, Script);
    f.pass(Enemy + 0x598, 0x01040000);
    f.pass(Ally + 0xb4, 0x817ffff8);
    f.pass(Ally + 16, 4);
    assert(f.declined()); // remembered enemy, idle and investigating a distant sound
}

void pursuit() {
    TacticsFixture f;
    auto m = f.m;
    f.combat();
    f.cover();
    f.cpu.gpr[30] = 0;
    m.putWord(Ally + 0x378, 0);
    m.putWord(Ally + 0x1e0, 2);
    m.put(Ally + 0x1e4, 2);
    m.putWord(Ally + 0xd4, 1);
    write(m, Ally + 0x30, {9.95f, 0, 10});
    f.goal(22.31f);
    assert(!f.declined()); // not the last seen position
    write(m, Ally + 0xc0, read(m, Move));
    f.pass(Ally + 0xd4, 0);
    f.pass(Ally + 0xd8, 1); // live tracking
    f.pass(Ally + 0xb4, 0);
    f.pass(Ally + 0x378, Rifle);
    f.pass(Ally + 0x1ec, 2); // already walking
    f.pass(Ally + 16, 3);
    f.cpu.gpr[30] = 1;
    assert(!f.declined());
    f.cpu.gpr[30] = 0;
    assert(f.declined() && buddies::counters.pursuits == 1);
    f.goal(12.5f);
    write(m, Ally + 0xc0, read(m, Move));
    assert(!f.declined());
}

void advance() {
    TacticsFixture f;
    f.combat();
    assert(!f.declined()); // stale zone
    f.cover();
    f.goal(14.53f);
    const auto before = f.ram;
    assert(f.declined() && f.ram == before);
    f.pass(Ally + 0x1e0, 11);
    f.pass(Ally + 0x378, Cover);
    f.pass(Ally + 0xb0, 1);
    f.pass(Ally + 0xb4, 0);
    f.pass(Ally + 0xb8, Script);
    f.pass(Rifle, 0);
    f.pass(Rifle + 12, 0);
    f.pass(Enemy + 0x598, 0x01040000);
    f.cpu.gpr[30] = 0;
    assert(!f.declined());
    f.cpu.gpr[30] = 1;
    f.goal(11.75f);
    assert(!f.declined());
    f.goal(6.67f);
    assert(!f.declined());
    assert(buddies::counters.advances == 1 && !buddies::counters.investigations);
}

void mountedYield() {
    TacticsFixture f;
    auto m = f.m;
    m.putWord(Player + 0xd44, 0x10008000);
    assert(!f.aim(2) && !f.aim(2.5f)); // mounted flag alone is insufficient
    m.putWord(Player + 0xe98, Move);
    assert(!f.aim(3) && f.aim(3.5f)); // sighted without the on-foot aim bit
    f.visibility(true);
    assert(!m.word(Buddy + 0x40));
    f.combat();
    for (auto [field, value] : std::initializer_list<std::pair<Address, unsigned>>{
             {Ally + 0x378, Cover}, {Ally + 0x1ec, 2}, {Ally + 0x360, Enemy},
             {Ally + 0xb8, Script}, {Buddy + 0x24, 0}, {Ally + 0x37c, Cover}}) {
        auto old = m.word(field);
        m.putWord(field, value);
        assert(!f.aim(4) && !f.aim(4.5f));
        m.putWord(field, old);
    }
    assert(!f.aim(5) && f.aim(5.5f));
    f.visibility(false);
    assert(m.word(Buddy + 0x40) && f.move());
    assert(!buddies::blocks({0, 0, 11.2f}, {0, 1, 0}, read(m, Result), 5.5f));
}

void aimedLanding() {
    using namespace layout::player;
    // Equal space on both sides. Keep the buddy on the near side of the
    // reticle. At the center the original tie order remains deterministic.
    for (bool mounted : {false, true}) {
        for (float x : {-.2f, 0.f, .02f, .2f}) {
            BuddyFixture f;
            auto m = f.m;
            if (mounted) {
                m.putWord(Player + offsetof(PlayerPrefix, pathFlags), 0x10008000);
                m.putWord(Player + offsetof(PlayerPrefix, mountedWeapon), Move);
            }
            write(m, Ally + layout::ai::Position, {x, 2, 10});
            assert(!f.aim(1) && f.aim(1.5f));
            f.visibility(false);
            assert(f.move());
            assert(x > .05f ? m.number(Result) > 1 : m.number(Result) < -1);
        }
    }
    {
        BuddyFixture f;
        auto m = f.m;
        write(m, Ally + layout::ai::Position, {.2f, 2, 10});
        assert(!f.aim(1) && f.aim(1.5f));
        auto &other = buddies::squad.members[1];
        other.ai = Script;
        other.destination = {1.57f, 2.16f, 10};
        other.until = 3;
        f.visibility(false);
        assert(f.move() && m.number(Result) < 0);
    }
    for (bool pan : {false, true}) {
        BuddyFixture f;
        auto m = f.m;
        m.putWord(Player + offsetof(PlayerPrefix, pathFlags), 0x10008000);
        m.putWord(Player + offsetof(PlayerPrefix, mountedWeapon), Move);
        // At a displaced gun both offsets from the player's body can
        // still land in the camera's fire lane, even on an open floor.
        write(m, Player + WorldPosition, {-2, 2, 10});
        if (pan)
            write(m, Player + CameraForward, {-.1f, .9949874f, 0});
        assert(!f.aim(1) && f.aim(1.5f));
        f.visibility(false);
        assert(buddies::counters.yields == unsigned(pan));
        write(m, Player + CameraForward, {0, 1, 0});
        m.putWord(Stack + 0x44, 0x800fbd00);
        const auto before = f.ram;
        assert(!f.move() && f.cpu.pc == Retreat && f.ram == before);
        assert(!buddies::counters.steps);
    }
}

void mountedHandoff() {
    using Prefix = layout::player::PlayerPrefix;
    constexpr auto weapon = Player + offsetof(Prefix, mountedWeapon);
    constexpr auto flags = Player + offsetof(Prefix, pathFlags);
    for (std::string_view change : {"dismount", "switch", "pan", "order"}) {
        TacticsFixture f;
        auto m = f.m;
        f.combat();
        m.putWord(flags, 0x10008000);
        m.putWord(weapon, Move);
        assert(!f.aim(1) && f.aim(1.5f));
        f.visibility(false);
        assert(buddies::counters.yields == 1);
        // Aim can remain active after a dismount or a switch to another gun.
        if (change == "dismount")
            m.putWord(flags, 0x08000000);
        if (change == "switch")
            m.putWord(weapon, Source);
        if (change == "pan")
            write(m, Player + layout::player::CameraForward, {1, 0, 0});
        if (change == "order")
            m.putWord(Ally + layout::ai::NextBehavior, Cover);
        m.put(AIClock, 1.6f);
        m.putWord(Stack + 0x44, 0x800fbd00);
        const auto before = f.ram;
        assert(!f.move() && f.cpu.pc == Retreat && f.ram == before);
        // Returning to the previous gun and target cannot revive this request.
        m.putWord(flags, 0x10008000);
        m.putWord(weapon, Move);
        write(m, Player + layout::player::CameraForward, {0, 1, 0});
        m.putWord(Ally + layout::ai::NextBehavior, 0);
        assert(!f.move() && !buddies::counters.steps);
    }
}

void yieldProgress() {
    TacticsFixture f;
    auto m = f.m;
    m.putWord(Player + 0xd44, 0x10008000);
    m.putWord(Player + 0xe98, Move);
    f.combat();
    assert(!f.aim(2) && f.aim(2.5f));
    f.visibility(false);
    auto &o = buddies::squad.observe(Ally, 0, 2.5f, f.session.motionEpoch);
    assert(o.cooldown == 0 && o.until == 4);
    // The guest has queued the follow, but the rifle is still in control.
    m.putWord(Ally + 0x37c, Buddy);
    assert(!f.aim(3) && !f.aim(3.8f));
    m.putWord(Buddy + 0x40, 0);
    m.putWord(Ally + 0x37c, Rifle);
    assert(!f.aim(4.1f) && !f.aim(4.3f));
    assert(!o.cooldown && !o.until && buddies::counters.yieldTimeouts == 1);
    m.putWord(Ally + 0x37c, 0);
    assert(!f.aim(4.5f) && f.aim(5));
    f.visibility(false);
    assert(!o.cooldown && o.until == 6.5f && buddies::counters.yieldRetries == 1);
    m.putWord(Buddy + 0x40, 0);
    assert(!f.aim(6.1f) && !f.aim(6.5f) && !f.aim(8.5f));
    assert(buddies::counters.yields == 2 && buddies::counters.yieldTimeouts == 2);
    assert(!buddies::counters.steps && !buddies::counters.yieldMoves);

    // Start a fresh obstruction. The ordinary moving transition enters
    // BuddyFollow with stopped cleared, before the new walk gets a cookie.
    write(m, Ally + 0x30, {1, 2, 10});
    assert(!f.aim(9));
    write(m, Ally + 0x30, {0, 2, 10});
    assert(!f.aim(9.25f) && f.aim(9.75f));
    f.visibility(false);
    m.putWord(Ally + 0x378, Buddy);
    m.putWord(Buddy + 0x24, 0);
    assert(f.move() && f.move() && buddies::counters.steps == 1);
    assert(!o.cooldown);
    m.putWord(Buddy + 0x40, 0);
    m.putWord(Ally + 0x1ec, 2);
    m.putWord(Ally + 0x594, 2); // the follow walk observed after a successful handoff
    write(m, Ally + 0x30, {0, 2.1f, 10});
    assert(!f.aim(10) && !o.cooldown);
    assert(!f.aim(10.1f) && buddies::counters.yieldStarts == 1);
    write(m, Ally + 0x30, read(m, Result));
    assert(!f.aim(10.25f) && o.cooldown == 12.25f);
    assert(!f.aim(10.5f) && buddies::counters.yieldMoves == 1 && o.cooldown == 12.25f);
    assert(buddies::counters.yieldClears == 2);
}

void yieldCancellation() {
    BuddyFixture f;
    auto m = f.m;
    assert(!f.aim(1) && f.aim(1.5f));
    // A new order can arrive while the guest is performing the visibility test.
    m.putWord(Ally + 0x37c, Cover);
    f.visibility(false);
    assert(!m.word(Buddy + 0x40));
    m.putWord(Ally + 0x37c, 0);
    assert(!f.aim(2) && f.aim(2.5f));
    f.visibility(false);
    m.putWord(Buddy + 0x40, 0);
    assert(!f.aim(4.1f) && f.aim(4.6f));
    f.visibility(true);
    assert(!f.aim(4.8f) && !f.aim(5) && !f.aim(6));
    assert(buddies::counters.yieldRetries == 1 && buddies::counters.yields == 1);
    assert(!m.word(Buddy + 0x40));
}

void yieldInvalidTerrain() {
    BuddyFixture f;
    auto m = f.m;
    for (int grant : {1, 3}) {
        assert(!f.aim(grant) && f.aim(grant + 0.5f));
        f.visibility(false);
        assert(m.word(Buddy + 0x40));
        // The terrain changes after scoring. The guest owns its timer,
        // but no subsequent call can reuse this reservation.
        m.putWord(A + 4, 0x04000000);
        assert(!f.move() && m.word(Buddy + 0x40));
        m.putWord(A + 4, 0x04000100);
        assert(!f.move());
        m.putWord(Buddy + 0x40, 0);
    }
    // Repeated scoring in the same lane cannot generate a third grant,
    // even if the network becomes temporarily unavailable.
    m.putWord(Ally + 0x258, 0);
    assert(!f.aim(4));
    m.putWord(Ally + 0x258, 1);
    for (int n = 0; n < 64; ++n)
        assert(!f.aim(4.5f + n * 0.25f));
    assert(buddies::counters.yields == 2 && buddies::counters.yieldRetries == 1);
    assert(!buddies::counters.yieldMoves && !buddies::counters.yieldClears);
    write(m, Ally + 0x30, {1, 2, 10});
    assert(!f.aim(21) && buddies::counters.yieldClears == 1);
    write(m, Ally + 0x30, {0, 2, 10});
    assert(!f.aim(21.25f) && f.aim(21.75f));
    f.visibility(false);
    assert(buddies::counters.yields == 3 && buddies::counters.yieldRetries == 1);
}

void yieldContact() {
    BuddyFixture f;
    auto m = f.m;
    assert(!f.aim(1) && f.aim(1.5f));
    f.visibility(false);
    m.putWord(Ally + 0x378, Buddy);
    m.putWord(Buddy + 0x24, 0);
    assert(f.move());
    const Point destination = read(m, Result);
    // Harrison's guest retreat refreshes its six-second bump timer
    // while he is still brushing against the player.
    m.put(AIClock, 1.9f);
    m.put(Buddy + 0x44, 7.9f);
    write(m, Ally + 0x30, {0, 1.45f, 10});
    assert(f.move() && distance(read(m, Result), destination) == 0);
    assert(buddies::counters.steps == 1);
    m.putWord(Ally + 0x378, Cover);
    assert(!f.move());
    m.putWord(Ally + 0x378, Buddy);
    assert(!f.move()); // the earlier reservation can't be resurrected
}

void mountedChase() {
    TacticsFixture f;
    auto m = f.m;
    f.combat();
    f.cover();
    m.putWord(Ally + 0xd8, 1);
    m.putWord(Enemy + 12, Script + 64);
    m.put(Enemy + 0x730, 15);
    write(m, Enemy + 0x30, {28, 12, 12});
    auto chase = [&](unsigned kind = 1, Address script = Script + 64) {
        auto &cpu = f.cpu;
        cpu.pc = cpu.lr = buddies::Chase;
        cpu.gpr[3] = Ally;
        cpu.gpr[29] = kind;
        cpu.gpr[30] = script;
        bool declined = buddies::intercept(cpu);
        assert(cpu.pc == (declined ? buddies::ChaseResult : buddies::Chase));
        assert(cpu.pc == cpu.lr && cpu.gpr[3] == (declined ? 0 : Ally));
        return declined;
    };
    assert(buddies::boundary(buddies::Chase) && !dispatch::routed(buddies::Chase));
    assert(!chase()); // live target on foot
    m.putWord(Player + 0xd44, 0x10008000);
    assert(!chase());
    m.putWord(Player + 0xe98, Move);
    assert(!chase(0) && !chase(1, Script));
    for (auto [field, value] : std::initializer_list<std::pair<Address, unsigned>>{
             {Ally + 0xd8, 0}, {Ally + 0xb8, Script}, {Ally + 0x378, Cover}, {Player + 0xd44, 0x8200},
             {Ally + 0x1ec, 2}, {Enemy + 0x730, 0}, {Enemy + 0x598, 0x01040000},
             {Stack + 36, 0}, {Ally + 0x360, Enemy}}) {
        auto old = m.word(field);
        m.putWord(field, value);
        assert(!chase());
        m.putWord(field, old);
    }
    write(m, Enemy + 0x30, {20, 0, 10});
    assert(!chase());
    write(m, Enemy + 0x30, {28, 12, 12});
    const auto before = f.ram;
    assert(chase() && f.ram == before && buddies::counters.advances == 1);
    m.putWord(Ally + 0xd8, 0);
    m.putWord(Ally + 0xd4, 1);
    write(m, Ally + 0xc0, {10, 0, 10});
    assert(!chase()); // hidden enemy moved away, last seen nearby
    write(m, Ally + 0xc0, {28, 12, 12});
    write(m, Enemy + 0x30, {10, 0, 10});
    f.scoreGap(1.2f, 2); // combat entry repeats the previous follow sample
    assert(chase()); // repeat chase of a lost distant threat
    m.putWord(Ally + 0xd4, 0);
    assert(!chase());
}

void pursuitGuards() {
    TacticsFixture f;
    auto m = f.m;
    f.pass(Ally + 0x258, 0);
    f.pass(Ally + 0x1ec, 1);
    f.pass(Ally + 0x1e8, 0x817ffff8);
    f.pass(Ally + 0x1e4, 0x7fc00000);
    f.pass(Move, 0x7fc00000);
    f.pass(Ally + 0x594, 2);
    f.pass(Ally + 0x37c, Script);
    f.pass(Ally + 0x360, Enemy);
    f.pass(Ally + 0x598, 0x02040000);
    f.pass(Buddy + 8, 0);
    f.pass(Buddy + 0x24, 0);
    f.pass(Buddy + 0x28, 1);
    f.pass(Buddy + 0x40, 1);
    f.pass(Player + 0x1c28, 1);
    f.pass(Stack + 36, 0);
    write(m, Ally + 0x30, {0, 7, 10});
    assert(!f.declined());
    write(m, Ally + 0x30, {0, 2, 10});
    buddies::followEnabled = false;
    assert(!f.declined());
    buddies::followEnabled = true;
    write(m, Player + 0x80, {0, 1, 10});
    assert(!f.declined());
    f.scoreGap(1.4f, 1);
    assert(!f.declined());
    f.scoreGap(1.6f, 1);
    assert(f.declined());
    m.put(buddies::Clock, 2.2f);
    assert(!f.declined());
    f.scoreGap(2.4f, 1);
    f.scoreGap(2.6f, 1);
    ++f.session.motionEpoch;
    assert(!f.declined());
    assert(buddies::counters.investigations == 1);
}

void buddyGuards() {
    BuddyFixture f;
    auto m = f.m;
    m.putWord(Buddy + 8, 0);
    m.putWord(Buddy + 0x40, 1);
    m.putWord(0x802c1b30, 1);
    assert(!f.bump(1));
    m.putWord(0x802c1b30, 0);
    m.putWord(0x802c1b3c, 2);
    assert(!f.bump(2));
    m.putWord(0x802c1b3c, 1);
    m.putWord(Ally + 0x598, 0x02040000);
    assert(!f.bump(3));
    m.putWord(Ally + 0x598, 0x01040000);
    buddies::retryEnabled = false;
    assert(!f.bump(4));
    buddies::retryEnabled = true;
    play::session = nullptr;
    assert(!f.bump(5) && m.word(Buddy + 0x40));
    play::session = &f.session;
    m.putWord(Buddy + 8, 1);
    m.putWord(Buddy + 0x40, 0);
    buddies::yieldEnabled = false;
    assert(!f.aim(6) && !f.aim(6.5f));
    buddies::yieldEnabled = true;
    m.putWord(Stack + 0x14, 0);
    assert(!f.aim(7) && !f.aim(7.5f));
    m.putWord(Stack + 0x14, 0x800e52e0);
    assert(!f.aim(8));
    m.putWord(Script + 36, 10);
    assert(!f.aim(8.5f)); // recycled NPC
    assert(!f.aim(1)); // clock rewind
}

void retreat() {
    Fixture f;
    auto &cpu = f.cpu;
    auto m = f.m;
    cpu.gpr[1] = Stack;
    m.putWord(Stack + 0x44, 0x800fbd00);
    cpu.gpr[3] = Path;
    cpu.gpr[4] = Source;
    cpu.gpr[26] = Result;
    cpu.gpr[31] = Player;
    cpu.fpr[1] = 6;
    auto request = [&] {
        cpu.pc = Retreat;
        cpu.lr = 0x800dcbc8;
        return intercept(cpu);
    };
    for (float height : {10.f, 0.f, -8.f}) {
        f.polygon(0, height, 2);
        write(m, Body + 16, {0, 0, height + 1});
        write(m, Source, {-0.6f, 0, height + 1});
        assert(request() && cpu.pc == 0x800dcbfc);
        auto p = read(m, Result);
        assert(xy(p, read(m, Source)) >= 6 && p.x > 0 && std::abs(p.y) > 1);
        assert(std::abs(p.z - (height + (p.x + 6) / 6)) < 0.001f);
        assert(Mesh{m}.inside(A, p));
    }
    cpu.gpr[31] = Source;
    assert(!request());
    cpu.gpr[31] = Player;
    cpu.gpr[5] = 1;
    assert(!request());
    cpu.gpr[5] = 0;
    retreatEnabled = false;
    assert(!request());
    retreatEnabled = true;
    // A tiny isolated cell has no safe step. Return normal search failure.
    for (unsigned i = 0; i < 4; ++i)
        write(m, Vertices + i * 12, {0.1f * i, 0, 10});
    assert(request() && !cpu.gpr[3] && cpu.pc == cpu.lr);
    cpu.gpr[3] = Path;
    m.putWord(A + 8, 0x817ffffe);
    assert(!request());
}

void recovery() {
    Fixture f;
    auto m = f.m;
    f.cpu.gpr[31] = Path;
    write(m, Body + 16, {0, 0, 10});
    write(m, Move + 16, {8, 0, 10});
    m.put(Path + 0x9c, 100);
    m.put(Path + 0x94, 1);
    for (float d : {10.f, 9.f, 9.f, 8.f, 8.f, 7.f, 7.f}) {
        f.cpu.fpr[1] = d * d;
        assert(f.at(Progress) && f.cpu.pc == 0x800eab00);
        assert(m.word(Path + 0xa0) <= 1);
    }
    // Tiny oscillations do not reset the streak. Offsets switch sides and
    // never modify the planned destination or request a teleport.
    f.cpu.fpr[1] = 6.99f * 6.99f;
    for (unsigned count : {2u, 3u}) {
        assert(f.at(Progress) && m.word(Path + 0xa0) == count);
        assert(!f.at(Walk));
        const auto aim = read(m, Move + 16);
        assert(Mesh{m}.inside(A, aim) && (count == 2 ? aim.y > 0 : aim.y < 0));
        write(m, Move + 16, {8, 0, 10});
    }
    assert(f.at(Progress) && f.cpu.pc == 0x800eab3c);
    assert(!m.word(Path + 0xa0) && !m.word(Move + 0x70));
    m.putWord(Path + 0x80, A);
    write(m, Path + 0x70, {4, 0, 10});
    m.put(Path + 0x9c, 16);
    for (int i = 0; i < 4; ++i) {
        m.put(0x80309c00, float(i + 1));
        assert(f.at(Walk) == (i == 3));
        if (i == 3)
            assert(f.cpu.pc == 0x800eac10 && f.cpu.lr == 0x800eaefc && f.cpu.gpr[4] == Body + 16);
        assert(!f.at(Walk)); // same guest time, including the return from RetryPath
    }
    assert(!m.word(Move + 0x70) && m.number(Path + 0x70) == 4);
    m.putWord(Path + 0xb4, 2);
    assert(!f.at(Progress)); // authored crossing
    m.putWord(Path + 0xb4, 1);
    recoveryEnabled = false;
    assert(!f.at(Progress));
    recoveryEnabled = true;
}

// Mirror the two branches in WalkAStarPath. A stale area mesh may still
// offer an apparent detour after the world underneath a soldier unloads.
void groundRecovery() {
    BuddyFixture f;
    auto m = f.m;
    constexpr Address path = Ally + 0x230, move = Ally + 0x1b0, body = Ally + 0x20;
    f.cpu.gpr[31] = path;
    m.putWord(path + 8, A);
    m.putWord(path + 0x1c, body);
    m.putWord(path + 0x20, move);
    m.putWord(path + 0x80, B);
    m.putWord(path + 0xb4, 1);
    m.putWord(path + 0xa0, 2);
    m.put(path + 0x94, 1);
    m.put(path + 0x9c, 16);
    m.put(Ally + 0x730, 15);
    m.putWord(Ally + 0x598, 0x02040000);
    m.putWord(Ally + 0x594, 2); // ongoing order
    m.putWord(Soldier + 0x15a8, Ally);
    m.putWord(Soldier + 0x294, 1);
    m.putWord(Soldier + 0x298, 1);
    m.putWord(Soldier + 0x2a0, 1);
    write(m, path + 0x70, {8, 2, 10});
    write(m, move + 16, {4, 2, 10});
    m.put(AIClock, 0.05f);
    counters = {};
    const auto before = f.ram;
    for (auto pc : {Walk, Walk3D})
        assert(!f.at(pc) && f.cpu.pc == pc);
    assert(counters.groundSkips == 2 && f.ram == before);

    // Support returns within this attempt. A low wall to the right
    // still calls for a genuine sidestep to the left.
    m.putWord(Soldier + 0x2a0, 0);
    scenery_fixture::wall(m, 0.45f, -1, 0.45f, 2.1f, 9, 12);
    assert(!f.at(Walk) && m.number(move + 20) > 2);
    assert(counters.groundSkips == 2);
    write(m, move + 16, {4, 2, 10});
    m.putWord(Soldier + 0x2a0, 1);
    groundRecoveryEnabled = false;
    assert(!f.at(Walk) && m.number(move + 20) > 2);
    groundRecoveryEnabled = true;
    write(m, move + 16, {4, 2, 10});
    // Cross-cell progress still reaches the guest retry after four misses.
    f.cpu.fpr[1] = 16;
    assert(f.at(Progress) && f.cpu.pc == 0x800eab00);
    assert(!f.at(Walk) && m.number(move + 20) == 2);
    assert(f.at(Progress) && f.cpu.pc == 0x800eab3c && counters.retries == 1);

    // Same-cell walks also keep deadlines, the requested position and
    // the guest's arrival and crossing paths, even on prolonged misses.
    m.putWord(Ally + 0x598, 0x01040000);
    m.putWord(path + 0x80, A);
    write(m, path + 0x70, {4, 2, 10});
    for (unsigned i = 1; i <= 4; ++i) {
        m.put(AIClock, i);
        assert(f.at(Walk) == (i == 4));
        assert(m.number(path + 0x94) == i + 1 && m.number(move + 20) == 2);
        assert(m.word(Ally + 0x594) == 2 && m.number(path + 0x70) == 4);
    }
    assert(f.cpu.pc == 0x800eac10 && counters.groundSkips == 5 && counters.retries == 2);
    m.putWord(path + 0xa0, 2);
    write(m, path + 0x70, {0, 2, 10});
    assert(!f.at(Walk) && f.cpu.pc == Walk && counters.groundSkips == 5);
    m.putWord(path + 0xb4, 2);
    assert(!f.at(Progress) && !f.at(Walk) && counters.groundSkips == 5);

    // Reject malformed, stale or inapplicable flags and mismatched owners.
    assert(missingGround(m, Ally, body, move));
    assert(!missingGround(m, Ally, Body, move) && !missingGround(m, Ally, body, Move));
    auto ignore = [&](Address field, unsigned value) {
        const auto original = m.word(field);
        m.putWord(field, value);
        assert(!missingGround(m, Ally, body, move));
        m.putWord(field, original);
    };
    ignore(Ally + 8, 0x81800000 - 0x15a8);
    ignore(Ally + 0x730, 0);
    ignore(Ally + 0x598, 0x02070000);
    ignore(Soldier + 0x15a8, Enemy);
    for (Address offset : {0x220, 0x228, 0x238})
        ignore(Soldier + offset, 1);
    for (Address offset : {0x294, 0x298, 0x2a0}) {
        ignore(Soldier + offset, 0);
        ignore(Soldier + offset, 2);
    }
}

void pathClearance() {
    BuddyFixture f;
    auto m = f.m;
    // The walker's path, physics and locomotion records all belong to the
    // same actor. Do not treat the moving soldier as its own obstruction.
    const Address path = Ally + 0x230, move = Ally + 0x1b0;
    m.putWord(path + 8, A);
    m.putWord(path + 0x1c, Ally + 0x20);
    m.putWord(path + 0x20, move);
    m.putWord(path + 0x80, A);
    m.putWord(path + 0xb4, 1);
    m.put(path + 0x94, 1);
    m.putWord(path + 0xa0, 2);
    write(m, path + 0x70, {4, 2, 10});
    write(m, move + 16, {4, 2, 10});
    m.put(AIClock, 0.05f);
    f.cpu.gpr[31] = path;
    assert(!f.at(Walk) && m.number(move + 20) > 2);
    // The second half of the detour must not run after an arrival.
    m.put(move + 0x34, 0.4f);
    write(m, path + 0x70, {0.8f, 2, 11});
    write(m, move + 16, {0.8f, 2, 11});
    assert(!f.at(Walk) && m.number(move + 20) == 2);

    // A script asking for the generic retreat can get the same wall.
    Point out;
    const Point actor{0, 0, 10}, player{-0.6f, 0, 10};
    scenery_fixture::wall(m, 1, -3, 1, 0, 9, 11);
    assert(stepAside(Mesh{m}, A, actor, player, out, Ally) == RetreatResult::Found);
    assert(out.y > 0 && scenery::clearPath(m, actor, out));
    scenery_fixture::wall(m, 1, -3, 1, 3, 9, 11);
    assert(stepAside(Mesh{m}, A, actor, player, out, Ally) == RetreatResult::Blocked);

    f.link(0, 1);
    const Point start{5.6f, 0, 10}, end{6.95f, 0, 10};
    assert(buddies::joined(Mesh{m}, A, B, start, end));
    m.put(Vertices + 4 * 12, 6.1f);
    m.put(Vertices + 7 * 12, 6.1f);
    assert(!buddies::joined(Mesh{m}, A, B, start, end)); // gap between 1/4 and 1/2
}

void horizontalArrival() {
    Fixture f;
    auto m = f.m;
    f.cpu.gpr[31] = Path;
    m.putWord(Path + 0x80, A);
    m.putWord(Path + 0xa0, 3);
    m.put(Path + 0x9c, 1.04f);
    m.put(Move + 0x34, 0.4f);
    write(m, Body + 16, {0, 0, 10});
    write(m, Path + 0x70, {0.2f, 0, 11});
    assert(!f.at(Walk) && m.word(Path + 0xa0) == 3);
    assert(f.at(Walk3D) && f.cpu.pc == 0x800eac10);

    // Circling back 0.074 closer after opposing sidesteps is not an escape.
    m.put(Path + 0x9c, 3.9f * 3.9f);
    m.putWord(Path + 0xa0, 3);
    assert(stalled(m, Path, 3.826f * 3.826f));
    assert(!stalled(m, Path, 3.826f * 3.826f));
    assert(m.number(Path + 0x9c) < 3.9f * 3.9f); // normal walking remains sensitive
}

void crowd() {
    BuddyFixture f;
    auto m = f.m;
    const Point actor{0, 2, 10}, player{0, 0, 10}, goal{4, 2, 10};
    auto &o = buddies::squad.observe(Ally, 0, 1, f.session.motionEpoch);
    m.putWord(Ally, Enemy);
    m.putWord(Enemy + 0x598, 0x02040000);
    // Endpoints both meet the 0.9 limit. The segment passes only 0.60 away.
    const Point p{-1.35f, 2.3f, 10}, blocker{-0.80516f, 1.56428f, 10};
    assert(distance(actor, blocker) > 0.9f && distance(p, blocker) > 0.9f);
    assert(clearance(actor, p, blocker, 0.9f) < -0.29f);
    write(m, Enemy + 0x30, blocker);
    assert(buddies::sidestep(m, o, player, 1) && o.destination.x > 0);
    // A delayed guest request must not consume a now occupied destination.
    m.putWord(Buddy + 0x40, 1);
    write(m, Enemy + 0x30, o.destination);
    m.put(AIClock, 1.1f);
    assert(!f.move() && o.until == 0);
    // An actor already brushing a neighbor can move out, but cannot cross.
    write(m, Enemy + 0x30, {-0.1f, 2, 10});
    assert(buddies::sidestep(m, o, player, 1.2f) && o.destination.x > 0);
    write(m, Enemy + 0x30, {-0.12f, 3, 10});
    auto choose = [&]() {
        write(m, Move + 16, goal);
        steer(Mesh{m}, A, actor, Move + 16, 2, Ally);
        return read(m, Move + 16);
    };
    assert(choose().y < 2); // the other destination would be only 0.35 away
    auto &other = buddies::squad.members[1];
    other.ai = Script;
    other.until = 3;
    other.destination = {-0.12f, 1, 10};
    assert(xy(choose(), goal) == 0); // both sides unavailable
    m.putWord(Script + 12, Follow);
    m.putWord(Follow + 36, 99);
    assert(choose().y < 2); // the reserving actor has been recycled
    ++f.session.motionEpoch;
    m.putWord(Follow + 36, 0);
    assert(choose().y < 2); // stale reservations discarded
    m.putWord(Enemy, Ally);
    assert(xy(choose(), goal) == 0); // corrupted list
}

void barriers() {
    BuddyFixture f;
    auto m = f.m;
    auto &o = buddies::squad.observe(Ally, 0, 1, f.session.motionEpoch);
    const Point player{0, 0, 10};
    // An obstruction en route to an otherwise unoccupied destination.
    scenery_fixture::wall(m, -0.6f, 1, -0.6f, 3, 9, 12);
    assert(buddies::sidestep(m, o, player, 1) && o.destination.x > 0);
    assert(!buddies::sidestep(m, o, player, 1.1f, true)); // only the failed side available
    scenery_fixture::wall(m, -0.6f, 1, -0.6f, 3, 9, 12, 2);
    assert(buddies::sidestep(m, o, player, 1) && o.destination.x < 0); // pass-through
    // Neither sidestep has a clear return to the goal. Wait for RetryPath.
    const Point goal{4, 2, 10};
    scenery_fixture::wall(m, 0.5f, -1, 0.5f, 5, 9, 11);
    write(m, Move + 16, goal);
    steer(Mesh{m}, A, {0.2f, 2, 10}, Move + 16, 2, Ally);
    assert(xy(read(m, Move + 16), goal) == 0);
}

void torsoClearance() {
    BuddyFixture f;
    auto m = f.m;
    const Point a{0, 2, 10}, b{2, 2, 10};
    // The endpoints and the lower sphere clear this suspended panel.
    scenery_fixture::wall(m, 1, 1, 1, 3, 10.75f, 11.50f);
    assert(scenery::clearPath(m, a, b));
    assert(!clearDetour(m, Ally, a, b) && !clearDetour(m, Ally, b, a));
    torsoEnabled = false;
    assert(clearDetour(m, Ally, a, b));
    torsoEnabled = true;
    m.putWord(Ally + 0x598, 0x02040000);
    assert(!clearDetour(m, Ally, a, b));
    // Preserve non-soldier movement and pass-through materials.
    m.putWord(Ally + 0x598, 0x02070000);
    assert(clearDetour(m, Ally, a, b));
    m.putWord(Ally + 0x598, 0x01040000);
    scenery_fixture::wall(m, 1, 1, 1, 3, 10.75f, 11.50f, 2);
    assert(clearDetour(m, Ally, a, b));

    // A lintel clears the same soldier on level ground, but the climb
    // reaches it. A lower pose can pass underneath in either direction.
    const Point high{2, 2, 10.6f};
    scenery_fixture::wall(m, 1, 1, 1, 3, 11.35f, 11.50f);
    assert(clearDetour(m, Ally, a, b));
    assert(!clearDetour(m, Ally, a, high) && !clearDetour(m, Ally, high, a));
    m.put(Soldier + 0x1048, 10.6f);
    assert(clearDetour(m, Ally, a, high) && clearDetour(m, Ally, high, a));

    // The scaled width, not the one-unit upper volume, determines grazing.
    scenery_fixture::wall(m, 1, 2.27f, 1, 3, 10.75f, 11.50f);
    m.put(Soldier + 0x1048, 10.9f);
    assert(!clearDetour(m, Ally, a, b));
    m.put(Soldier + 0xffc, .255f);
    m.put(Soldier + 0x1008, 10.255f);
    m.put(Soldier + 0x1048, 10.765f);
    assert(clearDetour(m, Ally, a, b));
    m.put(Soldier + 0x1048, NAN);
    assert(!clearDetour(m, Ally, a, b));
    m.putWord(Ally + 8, 0x81800000 - 0x1040);
    assert(!clearDetour(m, Ally, a, b));
}

void torsoMovement() {
    BuddyFixture f;
    auto m = f.m;
    auto &o = buddies::squad.observe(Ally, 0, 1, f.session.motionEpoch);
    const Point actor{0, 2, 10}, player{0, 0, 10}, goal{4, 2, 10};
    // Pick the opposite side. Revalidate even after selection in case a
    // compartment streams in before the delayed retreat.
    scenery_fixture::wall(m, -0.6f, 1, -0.6f, 3, 10.75f, 11.50f);
    assert(!f.aim(1) && f.aim(1.5f));
    f.visibility(false);
    assert(m.word(Buddy + 0x40) && o.destination.x > 0);
    scenery_fixture::wall(m, 0.6f, 1, 0.6f, 3, 10.75f, 11.50f);
    m.put(AIClock, 1.6f);
    assert(!f.move() && !o.until);

    // The initial sidestep is clear, but neither return leg is safe.
    scenery_fixture::wall(m, 0.5f, -5, 0.5f, 5, 10.75f, 11.50f);
    write(m, Move + 16, goal);
    steer(Mesh{m}, A, actor, Move + 16, 2, Ally);
    assert(distance(read(m, Move + 16), goal) == 0);
    Point out;
    assert(stepAside(Mesh{m}, A, player, {-0.6f, 0, 10}, out, Ally) == RetreatResult::Blocked);
}

void rampCorner() {
    // An inclined cell with a wall across the approach to its corner.
    // Mirror the wall and polygon so the escape cannot prefer one side.
    for (float side : {1.f, -1.f}) {
        Fixture f;
        auto m = f.m;
        const Mesh mesh{m};
        const Point actor{0, 0, 10}, goal{0.48f, -0.63f * side, 10.18f};
        unsigned v = Vertices;
        for (Point p : {Point{0.92f, -1.64f * side, 10.18f}, goal,
                        {-0.70f, 0.83f * side, 9.49f}, {-2.58f, 0.16f * side, 8.63f}}) {
            write(m, v, p);
            v += 12;
        }
        assert(!mesh.inside(A, actor) && mesh.inside(A, actor, true));
        scenery_fixture::wall(m, -0.21f, -0.43f * side, 0.45f, -0.12f * side, 9, 12);
        assert(!scenery::clearPath(m, actor, goal));
        f.cpu.gpr[31] = Path;
        write(m, Body + 16, actor);
        write(m, Path + 0x70, {8, 1, 11});
        m.put(Path + 0x94, 1);
        auto attempt = [&](unsigned streak) {
            write(m, Move + 16, goal);
            m.putWord(Path + 0xa0, streak);
            assert(!f.at(Walk));
            assert(distance(read(m, Body + 16), actor) == 0 && !m.word(Move + 0x70));
            assert(distance(read(m, Path + 0x70), {8, 1, 11}) == 0 && m.word(Path + 0x80) == B);
            return read(m, Move + 16);
        };
        assert(distance(attempt(1), goal) == 0);
        for (auto streak : {2u, 3u}) {
            auto step = attempt(streak);
            assert(step.x < -0.5f && mesh.inside(A, step) && scenery::clearPath(m, actor, step));
            assert(!scenery::clearPath(m, step, goal)); // needs the wider turn
            const auto z = step.z;
            assert(floorHeight(mesh, A, step) && z == step.z && z < actor.z);
        }
        // One-field updates sample an intermediate point of the same
        // sidestep. The wide turn has crossed the polygon edge before
        // the actor is clear of the wall.
        const Point mid{-0.11f, -0.05f * side, 9.98f};
        assert(mesh.inside(A, mid));
        auto midway = [&] {
            write(m, Move + 16, goal);
            steer(mesh, A, mid, Move + 16, 2);
            return read(m, Move + 16);
        };
        assert(distance(midway(), goal) == 0);
        f.session.native60Active = true;
        const auto next = midway();
        assert(next.x < -0.5f && mesh.inside(A, next) && scenery::clearPath(m, mid, next));
        // A second actor on the return leg still blocks the detour.
        m.putWord(0x802c344c, Enemy);
        write(m, Enemy + 0x30, {0.48f, -1.2f * side, 10});
        assert(distance(midway(), goal) == 0);
        m.putWord(0x802c344c, 0);
        // Outside the guest edge tolerance or in a different partition.
        write(m, Move + 16, goal);
        write(m, Body + 16, {0.1f, 0, 10});
        steer(mesh, A, read(m, Body + 16), Move + 16, 2);
        assert(!mesh.inside(A, read(m, Body + 16), true) && distance(read(m, Move + 16), goal) == 0);
        write(m, Body + 16, actor);
        m.put(Plane + 12, 0.1f);
        assert(distance(attempt(2), goal) == 0);
        m.put(Plane + 12, -6);
        // The first step is clear, but someone occupies the return leg.
        m.putWord(0x802c344c, Enemy);
        write(m, Enemy + 0x30, {0.48f, -1.2f * side, 10});
        assert(distance(attempt(2), goal) == 0);
        m.putWord(0x802c344c, 0);
        scenery_fixture::wall(m, -2, -0.5f * side, 2, -0.5f * side, 9, 12);
        assert(distance(attempt(3), goal) == 0);
        m.putWord(0x803e6da8, 0);
        assert(distance(attempt(2), goal) == 0); // don't turn on a clear approach
    }
}

void narrowObstacle(float speed, float aisleHalfWidth, float postWidth) {
    // A thin post in a walkable cell too small for
    // either standard sidestep. Exercise both sides and a centered aisle.
    constexpr Address path = Ally + 0x230, move = Ally + 0x1b0, body = Ally + 0x20;
    const Point goal{4, 0, 10};
    for (int hz : {30, 60}) {
        for (float side : {1.f, -1.f, 0.f}) {
            BuddyFixture f;
            auto m = f.m;
            m.putWord(Ally + 0x598, 0x02040000);
            m.putWord(Ally + 0x1ec, 2);
            m.putWord(Soldier + 0x15a8, Ally);
            f.cpu.gpr[31] = path;
            m.putWord(path + 8, A);
            m.putWord(path + 0x1c, body);
            m.putWord(path + 0x20, move);
            m.putWord(path + 0x80, A);
            m.putWord(path + 0xb4, 1);
            m.put(path + 0x94, 1);
            m.put(path + 0x9c, 16);
            write(m, path + 0x70, goal);
            for (unsigned i = 0; i < 4; ++i) {
                const float sign = i < 2 ? -1.f : 1.f;
                m.put(Vertices + 12 * i + 4, sign * (side * sign < 0 ? 0.18f : aisleHalfWidth));
            }
            scenery_fixture::wall(m, 0.5f, -postWidth / 2, 0.5f, postWidth / 2, 9, 11);
            Point p{0, 0, 10};
            bool blocked = false, detoured = false;
            for (int i = 0; i < 5 * hz && xy(p, goal) > 0.5f; ++i) {
                m.put(AIClock, float(i) / hz);
                write(m, body + 16, p);
                write(m, move + 16, goal);
                assert(!f.at(Walk));
                const auto aim = read(m, move + 16);
                if (xy(aim, goal) > 0) {
                    assert(blocked && side * aim.y >= 0 && Mesh{m}.inside(A, aim));
                    assert(clearDetour(m, Ally, p, aim) && clearDetour(m, Ally, aim, goal));
                    detoured = true;
                }
                assert(distance(p, read(m, body + 16)) == 0);
                auto next = toward(p, aim, std::min(1.f, speed / (hz * xy(p, aim))));
                if (clearDetour(m, Ally, p, next))
                    p = next;
                else
                    blocked = true;
            }
            assert(detoured && xy(p, goal) <= 0.5f && distance(read(m, path + 0x70), goal) == 0);
            if (side != 0 || hz != 30)
                continue;
            // Even when a short sidestep is possible, defer to authored
            // orders, other walkers, closed passages and missing scenery.
            const Point stopped{0.2f, 0, 10};
            write(m, body + 16, stopped);
            const auto turns = [&] {
                write(m, move + 16, goal);
                steer(Mesh{m}, A, stopped, move + 16, 2, Ally);
                return xy(read(m, move + 16), goal) > 0;
            };
            assert(turns());
            for (Address field : {Ally + 0x10, Ally + 0xb0, Ally + 0x1ec, Ally + 0x598, Ally + 0xcc4, Ally + 0xcc8,
                                  Ally + 0xd28, Ally + 0xd60, path + 0x1c, path + 0x20, path + 0x80, path + 0xa4,
                                  Soldier + 0x15a8}) {
                auto old = m.word(field);
                m.putWord(field, 1);
                assert(!turns());
                m.putWord(field, old);
            }
            for (Address field : {Ally + 0x378, Ally + 0x37c}) {
                m.putWord(field, Ally + 0xcb0);
                assert(!turns());
                m.putWord(field, 0);
            }
            m.putWord(Ally, Enemy);
            write(m, Enemy + 0x30, {2, 0, 10}); // occupies only the return leg
            assert(!turns());
            m.putWord(Ally, 0);
            assert(turns());
            scenery_fixture::wall(m, 0.5f, -1, 0.5f, 1, 9, 11);
            assert(!turns());
            scenery_fixture::wall(m, 0.5f, -0.03f, 0.5f, 0.03f, 9, 11, 2); // pass through
            assert(!turns());
            m.putWord(0x803e6da8, 0);
            assert(!turns());
        }
    }
}

void mirroredObstacle() {
    // Match collision against the lower sphere for every attempted stride.
    // Flipping the barrier must flip the successful detour, even when the
    // default lateral preference would be facing the long end of the wall.
    for (int hz : {30, 60}) {
        for (float side : {1.f, -1.f}) {
            Fixture f;
            auto m = f.m;
            scenery_fixture::wall(m, 0.5f, -0.3f * side, 0.5f, 1.3f * side, 9, 11);
            f.cpu.gpr[31] = Path;
            m.putWord(Path + 0x80, A);
            m.put(Path + 0x94, 1);
            m.put(Path + 0x9c, 16);
            Point p{0, 0, 10}, goal{4, 0, 10};
            write(m, Path + 0x70, goal);
            bool blocked = false, detoured = false;
            for (int i = 0; i < 5 * hz && xy(p, goal) > 0.5f; ++i) {
                m.put(AIClock, float(i) / hz);
                write(m, Body + 16, p);
                write(m, Move + 16, goal);
                assert(!f.at(Walk));
                auto aim = read(m, Move + 16);
                if (xy(aim, goal) > 0) {
                    assert(side * aim.y < 0 && scenery::clearPath(m, p, aim));
                    detoured = true;
                }
                auto next = toward(p, aim, std::min(1.f, 3.f / (hz * xy(p, aim))));
                if (scenery::clearPath(m, p, next))
                    p = next;
                else
                    blocked = true;
            }
            assert(blocked && detoured && xy(p, goal) <= 0.5f && m.number(Path + 0x70) == goal.x);
        }
    }
}

void obstacle() {
    // A short barrier directly ahead blocks a forward-biased sidestep. Feed
    // each accepted position back through the production same-cell hook.
    for (int hz : {30, 60}) {
        Fixture f;
        auto m = f.m;
        f.cpu.gpr[31] = Path;
        m.putWord(Path + 0x80, A);
        m.put(Path + 0x94, 1);
        m.put(Path + 0x9c, 16);
        Point p{0, 0, 10}, goal{4, 0, 10};
        write(m, Path + 0x70, goal);
        bool blocked = false;
        for (int i = 0; i < 8 * hz && xy(p, goal) > 0.5f; ++i) {
            m.put(0x80309c00, float(i) / hz);
            write(m, Body + 16, p);
            write(m, Move + 16, goal);
            assert(!f.at(Walk));
            auto aim = read(m, Move + 16);
            auto next = toward(p, aim, std::min(1.f, 3.f / (hz * xy(p, aim))));
            if (next.x > 0.19f && next.x < 0.7f && std::abs(next.y) < 0.3f) {
                blocked = true;
                continue;
            }
            p = next;
        }
        assert(blocked && xy(p, goal) <= 0.5f && !m.word(Move + 0x70));
    }
}

constexpr Address link = Base + 0x3700, enter = Base + 0x3800, exit = Base + 0x3900;

template <typename CPU> void setupCrossing(Fixture &f, CPU &cpu) {
    auto m = f.m;
    const auto header = Base + 0x3400, node = Base + 0x3500, list = Base + 0x3600;
    m.putWord(0x8031cfb0, header);
    m.putWord(0x8031cfb4, 1);
    m.putWord(header + 4, node);
    m.putWord(node + 28, list);
    m.putWord(list, link);
    m.putWord(link, list);
    m.putWord(link + 8, 1 << 24);
    m.putWord(link + 12, exit);
    m.putWord(link + 20, enter);
    for (auto t : {enter, exit}) {
        m.putWord(t, 0x40000000);
        m.putWord(t + 8, t + 32);
        write(m, t + 80, {12, 0, 10});
    }
    write(m, Body + 16, {0, 0, 10});
    write(m, Source, {0, 0, 10});
    cpu.gpr[26] = Result;
    cpu.gpr[27] = Path + 0x70;
    cpu.gpr[28] = Path;
    cpu.gpr[29] = 0;
    cpu.gpr[30] = 1;
    cpu.gpr[31] = Source;
    f.link(0, 1);
    f.link(3, 2);
}

void networkRecords() {
    Fixture f;
    setupCrossing(f, f.cpu);
    const auto m = f.m;
    const Mesh mesh{m};
    std::vector<Crossing> edges;
    auto query = [&] {
        edges.clear();
        return crossings(mesh, edges);
    };

    // Literal guest records. The root owns the reverse link, the left
    // child the forward link and the right child an empty sentinel.
    constexpr Address header = Base + 0x3400, left = Base + 0x3500, head = Base + 0x3600;
    constexpr Address root = Base + 0x3a00, right = Base + 0x3b00, empty = Base + 0x3c00;
    constexpr Address reverseHead = Base + 0x3d00, reverse = Base + 0x3e00;
    m.putWord(0x8031cfb4, 3);
    m.putWord(header + 4, root);
    m.putWord(root + 8, left);
    m.putWord(root + 12, right);
    m.putWord(root + 16, 0x01abcdef);
    m.putWord(root + 20, 0x01123456); // only compare the first byte
    m.putWord(root + 28, reverseHead);
    m.putWord(reverseHead, reverse);
    m.putWord(reverse, reverseHead);
    m.putWord(reverse + 8, 0x00ffffff);
    m.putWord(reverse + 12, enter);
    m.putWord(reverse + 20, exit);
    m.putWord(right + 16, 0xff000001);
    m.putWord(right + 20, 0xffff0000);
    m.putWord(right + 28, empty);
    m.putWord(empty, empty);
    write(m, exit + 80, {0, 0, 10});
    assert(query() && edges.size() == 2);
    assert(edges[0].from == C && edges[0].to == B && edges[0].entrance == exit && edges[0].exit == enter);
    assert(edges[1].from == B && edges[1].to == C && edges[1].entrance == enter && edges[1].exit == exit);
    m.putWord(right + 20, 0xfe000000);
    assert(!query()); // mismatched map key
    m.putWord(right + 20, 0xff000000);
    m.putWord(left + 8, root);
    assert(!query()); // tree cycle
    m.putWord(left + 8, 0);
    m.putWord(link + 12, 0);
    assert(query() && edges.size() == 1); // unpaired half
    m.putWord(link, link);
    assert(!query()); // bounded list walk even with unpaired entries
    m.putWord(link, head);
    m.putWord(link + 12, exit);

    // A sentinel only needs its links. Ordinary nodes need the payload too.
    // Copy each record to the exact end of MEM1, then omit its last word.
    auto boundary = [&](Address slot, Address record, unsigned bytes, Address backLink = 0) {
        for (unsigned missing : {0u, 4u}) {
            const Address at = 0x81800000 - bytes + missing;
            for (unsigned i = 0; i < bytes - missing; i += 4)
                m.putWord(at + i, m.word(record + i));
            m.putWord(slot, at);
            if (backLink)
                m.putWord(backLink, at);
            assert(query() == !missing);
            m.putWord(slot, record);
            if (backLink)
                m.putWord(backLink, record);
        }
    };
    boundary(0x8031cfb0, header, 16);
    boundary(root + 8, left, 32);
    boundary(left + 28, head, 8, link);
    boundary(head, link, 28);
    assert(query() && edges.size() == 2);
}

void routes() {
    Fixture f;
    auto m = f.m;
    auto &cpu = f.cpu;
    setupCrossing(f, cpu);
    auto cross = [&] {
        cpu.gpr[3] = A;
        return f.at(CrossNetwork);
    };
    assert(cross() && cpu.gpr[3] == 3 && cpu.pc == 0x800ec5e4);
    assert(m.word(Path + 0xa8) == enter && m.word(Path + 0xac) == exit);
    assert(m.word(Result) == B && m.number(Path + 0x70) == 12);
    m.putWord(D + 4, m.word(D + 4) & ~0xff00u);
    assert(cross() && cpu.gpr[3] == 0xffffffff && !m.word(Path + 0xa4));
    m.putWord(D + 4, m.word(D + 4) | 0x100);
    m.putWord(link + 12, 0); // missing return half
    assert(cross() && cpu.gpr[3] == 0xffffffff);
    m.putWord(link + 12, exit);
    routesEnabled = false;
    assert(!cross());
    routesEnabled = true;

    // Two entrances lead into the same network. A nearby entrance with a
    // long second leg loses to the cheaper complete walk, in either order.
    const Mesh mesh{m};
    const Point p{0, 0, 10}, q{12, 0, 10};
    std::vector<Crossing> edges{{A, D, 1, 2, p, {54, 0, 10}}, {B, C, 3, 4, q, p}};
    for (int i = 0; i < 2; ++i) {
        auto chosen = route(mesh, A, C, p, p, edges);
        assert(chosen && chosen->entrance == 3);
        std::reverse(edges.begin(), edges.end());
    }
    // Disconnected A and B share an ID. Reach B by leaving and returning.
    f.polygon(0, 10);
    assert(!mesh.connected(A, B));
    edges = {{A, D, 5, 6, p, q}, {D, A, 6, 5, q, p}, {C, B, 7, 8, p, q}};
    auto loop = route(mesh, A, B, p, q, edges);
    assert(loop && loop->entrance == 5);
    f.polygon(3, 10);
    assert(!route(mesh, A, B, p, q, edges)); // gated second leg, cycle still present
    f.link(0, 1);
    assert(mesh.connected(A, B));
    cpu.gpr[3] = B;
    cpu.gpr[30] = 0;
    write(m, Source, q);
    assert(!f.at(SameNetwork));
}

void guards() {
    Fixture f;
    for (auto pc : {Retreat, Walk, Walk3D, Progress, CrossNetwork, SameNetwork}) {
        assert(boundary(pc) && !dispatch::routed(pc));
        const auto i = (pc - dispatch::FirstChunk) >> 12;
        assert(dispatch::NeedsYieldCheck.at(i));
    }
    f.cpu.gpr[31] = Path;
    f.cpu.fpr[1] = 9;
    f.m.put(Path + 0x9c, 9);
    play::session = nullptr;
    assert(!f.at(Progress));
    play::session = &f.session;
    f.session.logical = 0;
    assert(!f.at(Progress));
    f.session.logical = 1;
    f.m.putWord(0x802c1b30, 1);
    assert(!f.at(Progress));
    f.m.putWord(0x802c1b30, 0);
    f.cpu.exception = 1;
    assert(!f.at(Progress));
    f.cpu.exception = 0;
    f.cpu.lr = 4;
    assert(!intercept(f.cpu));
    f.cpu.ram_size--;
    assert(!f.at(Progress));
    assert(!f.m.word(Path + 0xa0));
}
#ifdef CHECK_GAME_MODULE
// Check the actual guest stack unwind and link register on the translated
// continuations. No instruction bytes or game records are part of the fixture.
void moduleReturns(const char *file) {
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
    constexpr Address stop = 0x800fbd00;
    auto begin = [&](CPUState &cpu, Address pc) {
        cpu.ram = f.ram.data();
        cpu.ram_size = f.ram.size();
        cpu.msr = 0x2000;
        cpu.gpr[1] = Stack;
        cpu.pc = pc;
        cpu.lr = stop;
    };
    // Execute real cross-chunk calls up to the hook or scripted return.
    auto run = [&](CPUState &cpu, Address until, Address link = 0) {
        for (int n = 0; n < 64 && cpu.pc != until; ++n) {
            if (cpu.pc == 0x80270538) {
                cpu.fpr[1] = std::sqrt(cpu.fpr[1]);
                cpu.pc = cpu.lr;
            } else if (!boundary(cpu.pc) || !intercept(cpu)) {
                assert(module->dispatch(&cpu, cpu.pc));
                assert(!cpu.exception);
            }
        }
        assert(cpu.pc == until && cpu.lr == (link ? link : until));
    };
    for (bool recovered : {false, true}) {
        // Follow the soldier's real call and consume the request through
        // each path callback. Supply atan2 and the synthetic constants.
        AwarenessFixture sample;
        if (recovered) {
            sample.hitReaction();
            sample.m.putWord(Soldier + 0x2dc, 1);
        }
        sample.check(true);
        CPUState cpu{};
        begin(cpu, 0x800bc948);
        cpu.gpr[3] = Soldier;
        cpu.ram = sample.ram.data();
        run(cpu, 0x800a3428, 0x800bc96c);
        assert(cpu.gpr[3] == Soldier);
        auto mem = sample.m;
        constexpr float pi = 3.14159265f;
        mem.put(0x802a0000 - (recovered ? 6004 : 6036), -pi);
        mem.put(0x802a0000 - (recovered ? 6012 : 6032), pi);
        mem.put(0x802a0000 - (recovered ? 6000 : 6028), 2 * pi);
        mem.put(0x802a0000 - (recovered ? 5996 : 6024), -2 * pi);
        write(mem, Soldier + 0x100, {0, 2, 10});
        mem.put(Result, 1.f / 30);
        cpu.pc = 0x800a29a8;
        cpu.lr = stop;
        cpu.gpr[4] = Result;
        run(cpu, 0x8026fa5c, recovered ? 0x800a2d64 : 0x800a2c1c);
        assert(cpu.fpr[1] == -28 && cpu.fpr[2] == -2);
        cpu.fpr[1] = std::atan2(cpu.fpr[1], cpu.fpr[2]);
        cpu.pc = cpu.lr;
        run(cpu, stop);
        assert(!mem.word(Soldier + 0x290));
        assert(std::abs(mem.number(Soldier + 0x1d4) + 2 * pi / 30) < 0.00001f);
    }
    play::session = &f.session;
    {
        // Distinct rows catch confusion between the player and camera, or eye and forward.
        const auto cameraRow = [&](Address pc, Address offset, Address expected) {
            CPUState cpu{};
            begin(cpu, pc);
            cpu.gpr[3] = Player + 0x1150;
            cpu.gpr[4] = Result;
            run(cpu, stop);
            for (unsigned i = 0; i < 12; i += 4) {
                assert(m.word(Result + i) == m.word(Player + expected + i));
                assert(m.word(Result + i) == m.word(Player + offset + i));
            }
        };
        write(m, Player + 0x11b0, {1, 2, 3});
        write(m, Player + 0x11d0, {-4, -5, -6});
        cameraRow(0x8012bdf0, layout::player::CameraEye, 0x11d0);
        cameraRow(0x8012be90, layout::player::CameraForward, 0x11b0);
    }
    {
        // The inner distance return is a dispatch boundary. The outer
        // same-chunk call can be linked directly by the translator.
        CPUState cpu{};
        begin(cpu, 0x800e55e8);
        cpu.gpr[3] = Player;
        cpu.gpr[30] = Ally;
        cpu.gpr[31] = Buddy;
        write(m, Ally + 0x30, {3, 4, 0});
        run(cpu, buddies::ScoredDistance);
        assert(cpu.gpr[31] == Buddy && cpu.fpr[1] == 5);
    }
    {
        CPUState cpu{};
        begin(cpu, 0x800dcbb4); // FindRunAwayPoint, after source and distance checks
        cpu.gpr[26] = Result;
        cpu.gpr[28] = Path - 0x230;
        cpu.gpr[30] = Source;
        cpu.gpr[31] = Player;
        cpu.fpr[31] = 6;
        m.putWord(Stack + 0x44, stop);
        write(m, Body + 16, {0, 0, 10});
        write(m, Source, {-0.6f, 0, 10});
        run(cpu, stop);
        assert(cpu.gpr[3] == 1 && cpu.gpr[1] == Stack + 0x40 && m.number(Result + 8) == 10);
    }
    {
        // Compare Enhanced's edge direction with the translated GetNextNetworkLink
        // on the same raw map, independent of the route-selection hook.
        CPUState cpu{};
        begin(cpu, 0x800e9268);
        setupCrossing(f, cpu);
        std::vector<Crossing> edges;
        assert(crossings(Mesh{m}, edges) && edges.size() == 1);
        cpu.gpr[3] = Source;
        cpu.gpr[4] = 0;
        cpu.gpr[5] = 1;
        cpu.gpr[6] = Result;
        cpu.gpr[7] = Result + 4;
        run(cpu, stop);
        assert(cpu.gpr[3] == 1 && cpu.gpr[1] == Stack);
        assert(m.word(Result) == edges[0].entrance && m.word(Result + 4) == edges[0].exit);
    }
    {
        CPUState cpu{};
        begin(cpu, 0x800ec540); // original lookup of an unreachable entrance
        setupCrossing(f, cpu);
        m.putWord(Stack + 0x34, stop);
        write(m, Path + 0x70, {0, 0, 10});
        run(cpu, stop);
        assert(cpu.gpr[3] == 3 && cpu.gpr[1] == Stack + 0x30 && m.word(Result) == B);
        assert(m.word(Path + 0xa8) == enter && m.word(Path + 0xac) == exit);
        m.putWord(Path + 0xa4, 0);
    }
    // The translated Walk call sees an arrival at a different height.
    // A fabricated 3D miss here would divert straight to RetryPath.
    {
        CPUState cpu{};
        begin(cpu, 0x800eaee4);
        cpu.gpr[3] = Path;
        m.put(AIClock, 12);
        m.put(0x802c3490, 1);
        m.putWord(Move + 0x30, 3);
        m.put(Move + 0x34, 0.4f);
        m.putWord(Path + 0x80, A);
        m.putWord(Path + 0xa0, 3);
        m.put(Path + 0x94, 12);
        m.put(Path + 0x9c, 1.04f);
        m.put(Move + 0x40, 16);
        write(m, Body + 16, {0, 0, 10});
        write(m, Path + 0x70, {0.2f, 0, 11});
        write(m, Move + 16, {0.2f, 0, 11});
        run(cpu, Walk);
        assert(std::abs(cpu.fpr[1] - 0.2) < 0.001 && !intercept(cpu));
        assert(m.word(Path + 0xa0) == 3 && module->dispatch(&cpu, cpu.pc));
        assert(cpu.pc == progression::Trigger);
        m.putWord(Path + 0x98, 0);
    }
    // UpdateAStarPathWalk can return into the same translated chunk. Both
    // distance calls must expose the intervention to the actual dispatcher.
    for (auto goal : {A, B}) {
        CPUState cpu{};
        begin(cpu, 0x800eaee4);
        cpu.gpr[3] = Path;
        m.put(0x80309c00, 12);
        m.put(0x802c3490, 1);
        m.putWord(Move + 0x30, goal == A ? 3 : 4);
        m.putWord(Path + 0x80, goal);
        m.putWord(Path + 0xa0, 1);
        m.put(Path + 0x94, 12);
        m.put(Path + 0x9c, 16);
        m.put(Move + 0x40, 16);
        write(m, Body + 16, {0, 0, 10});
        write(m, Path + 0x70, {4, 0, 10});
        write(m, Move + 16, {4, 0, 10});
        run(cpu, goal == A ? Walk : Walk3D);
        assert(!intercept(cpu));
        assert(m.word(Path + 0xa0) == 2 && m.number(Path + 0x94) == 13);
        assert(m.number(Move + 20) > 0 && m.number(Path + 0x74) == 0);
    }
    {
        // Resume through the actual comparison. Stop at GetPlayer, before
        // updating the activity zone, with the new priority still in f31.
        ArrivalFixture sample;
        sample.scoreGap(1, 4.375f);
        sample.m.put(buddies::Clock, 1.2f);
        sample.m.put(0x802a376c, 90);
        sample.m.putWord(Stack + 12, Buddy);
        for (bool enabled : {false, true}) {
            CPUState cpu{};
            begin(cpu, buddies::ScoredDistance);
            cpu.ram = sample.ram.data();
            cpu.lr = cpu.pc;
            cpu.gpr[31] = Buddy;
            cpu.fpr[1] = 3.5;
            if (enabled)
                assert(!buddies::intercept(cpu));
            run(cpu, 0x8014ac08, 0x800e53c8);
            assert(cpu.fpr[31] == (enabled ? 0 : 90));
        }
    }
    {
        // Run the actual IsPointUsable gate used by ChooseCoverPointByType.
        // Supply only the virtual GetPosition result for the moving zone.
        TacticsFixture sample;
        sample.combat();
        auto mem = sample.m;
        mem.putWord(Player, Profile);
        mem.putWord(Profile + 172, stop);
        auto usable = [&](Point point) {
            CPUState cpu{};
            begin(cpu, 0x800ecd14);
            cpu.ram = sample.ram.data();
            cpu.lr = 0x800f2d24;
            cpu.gpr[3] = Ally + 0x340;
            cpu.gpr[4] = Move;
            write(mem, Move, point);
            run(cpu, stop, 0x800ecd7c);
            assert(cpu.gpr[3] == Player);
            write(mem, cpu.gpr[4], read(mem, Player + 0x80));
            cpu.pc = cpu.lr;
            run(cpu, 0x800f2d24);
            return cpu.gpr[3];
        };
        assert(!usable({7.16f, 0, 10}) && !usable({8.11f, 0, 10}));
        sample.cover();
        assert(usable({7.16f, 0, 10}) && usable({8.11f, 0, 10}));
        assert(!usable({10, 0, 10}) && !usable({8, 0, 17}));
    }
    {
        // The original script builtin must consume the argument, return
        // false on its VM stack and unwind the guest frame normally.
        TacticsFixture sample;
        CPUState cpu{};
        begin(cpu, buddies::MovePoint);
        cpu.ram = sample.ram.data();
        cpu.gpr[3] = Ally;
        cpu.lr = cpu.pc;
        cpu.gpr[27] = cpu.gpr[28] = 0x80320000;
        cpu.gpr[29] = Base + 0x4200;
        auto mem = sample.m;
        mem.putWord(cpu.gpr[29], Base + 0x4900);
        mem.putWord(0x803263e4, 0);
        mem.putWord(0x8032638c, Base + 0x4600);
        mem.putWord(Base + 0x4608, 1);
        mem.putWord(Base + 0x48fc, ~0u);
        assert(buddies::intercept(cpu));
        run(cpu, 0x800f6590);
        assert(mem.word(Base + 0x4200) == Base + 0x48fc);
        assert(!mem.word(Base + 0x48fc) && cpu.gpr[1] == Stack + 32);
    }
    dlclose(lib);
}
#endif
// Assert the audit's movement guards and print the individual observations.
void auditMovement() {
    using namespace enhanced::layout;
    constexpr auto hp = offsetof(ai::Actor, health);
    for (bool mounted : {false, true}) {
        for (auto condition : {"free", "walking", "cookie", "forced", "claim", "script", "other-zone",
                               "dead-self", "dead-front", "live-front", "cover", "queued"}) {
            TacticsFixture f;
            const std::string_view tag(condition);
            auto m = f.m;
            m.put(Ally + hp, tag == "dead-self" ? 0 : 100);
            m.putWord(Player + 0xd44, mounted ? 0x10008000 : 0x08000000);
            if (mounted)
                m.putWord(Player + 0xe98, Move);
            if (tag == "walking")
                m.putWord(Ally + ai::WalkType, 2);
            if (tag == "cookie")
                m.putWord(Ally + ai::Cookie, 2);
            if (tag == "forced")
                m.putWord(Cover + offsetof(ai::Cover, forced), 1);
            if (tag == "claim")
                m.putWord(Cover + offsetof(ai::Cover, coverScript), Enemy);
            if (tag == "script") {
                m.putWord(Ally + offsetof(ai::Object, targetScript), Enemy);
                m.putWord(Ally + offsetof(ai::Object, nonAI), 1);
            }
            if (tag == "other-zone")
                m.putWord(Ally + offsetof(ai::Object, zoneNode), Enemy);
            if (tag == "dead-front" || tag == "live-front") {
                m.putWord(Ally + ai::NextGlobal, Enemy);
                m.putWord(Enemy + ai::Team, 0x02040000);
                m.put(Enemy + hp, tag == "live-front" ? 15 : 0);
                write(m, Enemy + ai::Position, {0, 1, 10});
            }
            if (tag == "cover")
                m.putWord(Ally + ai::CurrentBehavior, Cover);
            if (tag == "queued")
                m.putWord(Ally + ai::NextBehavior, Cover);
            assert(!f.aim(3));
            if (f.aim(3.5f))
                f.visibility(false);
            const auto reserved = m.word(Buddy + ai::MovingAway);
            if (tag == "free")
                assert(reserved);
            if (tag != "free" && tag != "dead-front")
                assert(!reserved);
            std::printf("%s %s reserved=%u\n", mounted ? "mounted" : "foot", condition, reserved);
        }
    }

    for (auto condition : {"free", "disabled-cell", "off-network", "cover", "script", "queued", "reload",
                           "occupied", "wall", "floor", "expired", "recycled", "disabled", "dead",
                           "order", "off-aim", "new-target", "death-camera", "bump", "forced", "claimed"}) {
        BuddyFixture f;
        const std::string_view tag(condition);
        auto m = f.m;
        m.put(Ally + hp, 100);
        assert(!f.aim(1) && f.aim(1.5f));
        f.visibility(false);
        assert(m.word(Buddy + ai::MovingAway));
        m.put(AIClock, tag == "expired" ? 3.1f : 1.6f);
        if (tag == "disabled-cell")
            m.putWord(Cells + 4, 0x04000000);
        if (tag == "off-network")
            m.putWord(Ally + ai::OnNetwork, 0);
        if (tag == "cover")
            m.putWord(Ally + ai::CurrentBehavior, Cover);
        if (tag == "script")
            m.putWord(Ally + offsetof(ai::Object, targetScript), Enemy);
        if (tag == "queued")
            m.putWord(Ally + ai::NextBehavior, Cover);
        if (tag == "reload")
            ++f.session.motionEpoch;
        if (tag == "recycled")
            m.putWord(Script + script::Identity, 12);
        if (tag == "disabled")
            m.putWord(Buddy + ai::Enabled, 0);
        if (tag == "dead")
            m.put(Ally + hp, 0);
        if (tag == "order")
            m.putWord(Ally + ai::Cookie, 2);
        if (tag == "off-aim")
            m.putWord(Player + 0xd44, 0);
        if (tag == "new-target")
            m.putWord(Ally + offsetof(ai::Object, targetAI), Enemy);
        if (tag == "death-camera")
            m.put(Player + offsetof(player::PlayerPrefix, deathTimer), 1);
        if (tag == "bump")
            m.put(Buddy + ai::MoveExpiry, 7.6f);
        if (tag == "forced")
            m.putWord(Cover + offsetof(ai::Cover, forced), 1);
        if (tag == "claimed")
            m.putWord(Cover + offsetof(ai::Cover, coverScript), Enemy);
        if (tag == "occupied") {
            m.putWord(Ally + ai::NextGlobal, Enemy);
            write(m, Enemy + ai::Position, {-1.35f, 2.3f, 10});
        }
        if (tag == "wall")
            scenery_fixture::wall(m, -0.6f, 0, -0.6f, 4, 9, 12);
        if (tag == "floor")
            f.polygon(0, 14);
        if (tag == "free") {
            // StartBehavior clears stopped before asking the script for the point.
            m.putWord(Ally + ai::CurrentBehavior, Buddy);
            m.putWord(Buddy + offsetof(ai::BuddyFollow, stopped), 0);
        }
        const bool used = f.move();
        assert(used == (tag == "free"));
        const bool repeated = f.move();
        assert(repeated == used && buddies::counters.steps == unsigned(used));
        assert(m.word(Buddy + ai::MovingAway)); // the original script still owns the request
        std::printf("delayed %s redirected=%d repeated=%d\n", condition, used, repeated);
    }
    for (unsigned value : {0u, 1u, 2u, 0x01000000u}) {
        TacticsFixture f;
        f.m.putWord(Threat + offsetof(ai::ThreatSlot, threat.directed), value);
        f.m.put(Threat + 0x3c, value == 1 ? 6.f : 2.f);
        std::printf("gunfire flag=%08x investigation_rejected=%d\n", value, f.declined());
    }

    for (auto condition : {"suspended", "wall", "lintel", "empty"}) {
        Fixture f;
        const std::string_view tag(condition);
        if (tag == "suspended")
            scenery_fixture::wall(f.m, 1, -2, 1, 2, 10.75f, 11.5f);
        if (tag == "wall")
            scenery_fixture::wall(f.m, 1, -2, 1, 2, 9, 12);
        if (tag == "lintel")
            scenery_fixture::wall(f.m, 1, -2, 1, 2, 11.8f, 12.2f);
        const bool lower = scenery::clearPath(f.m, Point{0, 0, 10}, Point{3, 0, 10});
        const bool torso = scenery::detail::Sweep{f.m, {0, 0, 10.95f}, {3, 0, 10.95f}, .25f}.clear();
        if (tag == "wall")
            assert(!lower && !torso);
        if (tag == "empty" || tag == "lintel")
            assert(lower && torso);
        std::printf("clear %s lower=%d torso=%d\n", condition, lower, torso);
    }
}

} // namespace

void triggerLayouts() {
    std::vector<unsigned char> bytes(0x1800000);
    Memory m{bytes.data()};
    Point p{};
    // Populate both representations at independent byte offsets. Poison the
    // script pointer to catch following the wrong word in the trigger.
    m.putWord(Base + 4, 0xdeadbeef);
    m.putWord(Base + 8, Cells);
    write(m, Cells + 0x10, {1, -2, 3});
    write(m, Cells + 0x30, {4, 5, -6});
    m.putWord(Base, 0x80000001);
    assert(trigger(m, Base, p) && p.x == 1 && p.y == -2 && p.z == 3);
    m.putWord(Base, 0xc0000001);
    assert(trigger(m, Base, p) && p.x == 4 && p.y == 5 && p.z == -6);
    m.putWord(Base + 8, 0x81800000 - 0x38);
    assert(!trigger(m, Base, p)); // flex Z outside MEM1
    m.putWord(Base, 0);
    assert(trigger(m, Base, p));  // legacy XYZ still fits
    assert(!trigger(m, 0x817ffff8, p));
}

int main(int argc, char **argv) {
    assert(argc == 2);
    std::string_view test(argv[1]);
    if (test == "ai-audit")
        auditMovement();
    else if (test == "trigger-layouts")
        triggerLayouts();
    else if (test == "layout-bounds")
        layoutBounds();
    else if (test == "contact")
        contact();
    else if (test == "yield")
        yield();
    else if (test == "buddy-guards")
        buddyGuards();
    else if (test == "gunfire-attention")
        gunfireAttention();
    else if (test == "gunfire-guards")
        gunfireGuards();
    else if (test == "cover-zone")
        coverZone();
    else if (test == "investigation")
        investigation();
    else if (test == "lost-sight")
        lostSight();
    else if (test == "pursuit")
        pursuit();
    else if (test == "mounted-yield")
        mountedYield();
    else if (test == "aimed-landing")
        aimedLanding();
    else if (test == "mounted-handoff")
        mountedHandoff();
    else if (test == "yield-progress") {
        yieldProgress();
        yieldCancellation();
        yieldInvalidTerrain();
        yieldContact();
    } else if (test == "mounted-chase")
        mountedChase();
    else if (test == "advance")
        advance();
    else if (test == "pursuit-guards")
        pursuitGuards();
    else if (test == "doorway")
        doorway();
    else if (test == "doorway-guards")
        doorwayGuards();
    else if (test == "shielded-contact")
        shieldedContact();
    else if (test == "follow-arrival")
        followArrival();
    else if (test == "follow-guards")
        followGuards();
    else if (test == "retreat")
        retreat();
    else if (test == "recovery")
        recovery();
    else if (test == "ground-recovery")
        groundRecovery();
    else if (test == "path-clearance")
        pathClearance();
    else if (test == "horizontal-arrival")
        horizontalArrival();
    else if (test == "crowd")
        crowd();
    else if (test == "barriers")
        barriers();
    else if (test == "torso-clearance")
        torsoClearance();
    else if (test == "torso-movement")
        torsoMovement();
    else if (test == "ramp")
        rampCorner();
    else if (test == "mirrored")
        mirroredObstacle();
    else if (test == "narrow-post") {
        for (float speed : {2.f, 3.f, 4.f})
            for (float halfWidth : {0.50f, 0.55f, 0.60f})
                for (float post : {0.030f, 0.059f, 0.110f})
                    narrowObstacle(speed, halfWidth, post);
    } else if (test == "obstacle")
        obstacle();
    else if (test == "network-records")
        networkRecords();
    else if (test == "routes")
        routes();
    else if (test == "guards")
        guards();
#ifdef CHECK_GAME_MODULE
    else
        moduleReturns(argv[1]);
#else
    else
        return 1;
#endif
}
