// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/CollisionProbes.hpp"
#include "../runtime/Dispatch.hpp"
#include "SceneryFixture.hpp"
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
        flights = {};
    }
    ~Fixture() { play::session = nullptr; }
};

// A type-3 shot by an ordinary enemy. Use raw GR8E69 offsets so an
// incorrect runtime layout cannot also move the fixture's fields.
constexpr Address Gun = 0x80830000, Props = Gun + 0x800, Shooter = 0x80840000,
                  EnemyAI = 0x80850000, Factory = 0x803e6c60, Origin = Stack + 0x48,
                  Direction = Stack + 0x58, Bullet = 0x81400010;
constexpr Address Positions[] = {Bullet + 0x50, Bullet + 0x60, Bullet + 0xa0,
                                 Bullet + 0x170, Bullet + 0x180};
struct Shot : Fixture {
    Shot() {
        m.putWord(0x803e7568, Factory);
        m.putWord(Stack + 0x11c, 0x8014bea4);
        m.putWord(Gun + 0x300, Props);
        m.putWord(Props + 12, 0x00010001); // bullet index and projectile flag
        m.putWord(Gun + 0x31c, 4);
        m.putWord(Gun + 0x320, 2);
        m.putWord(Gun + 0x370, Shooter);
        m.putWord(0x803e6bc0, 1); // single live soldier pool record
        m.putWord(0x803e6bcc, 0x1600);
        m.putWord(0x803e6bd0, Shooter - 16);
        m.putWord(Shooter - 16, 0x803e6bc0);
        m.putWord(Shooter - 8, 1);
        m.putWord(Shooter + 0xb84, Gun);
        m.putWord(Shooter + 0x15a8, EnemyAI);
        m.putWord(EnemyAI + 8, Shooter);
        m.putWord(EnemyAI + 0x598, 0x02040000);
        m.putWord(EnemyAI + 0x10, 4);
        m.put(EnemyAI + 0x730, 17);
        m.put(EnemyAI + 0x38, 10);
        m.put(Shooter + 0x108, 10);
        m.put(Shooter + 0xffc, .3f);
        m.put(Shooter + 0x1008, 10.3f);
        m.put(Shooter + 0x1048, 10.9f);
        for (auto pos : {Origin, Gun + 0x340}) {
            m.put(pos, .85f);
            m.put(pos + 8, 11.4f);
            m.put(pos + 12, 1);
        }
        m.put(Direction, 1);
        m.put(Gun + 0x330, 1);
        scenery_fixture::wall(m, .5f, 2, .5f, -2, 9, 12);
    }

    // Simulate the static factory helper's successful allocation.
    void allocate(unsigned id) {
        constexpr Address Pool = Factory + 0x20;
        m.putWord(Pool, 64);
        m.putWord(Pool + 12, 448);
        m.putWord(Pool + 16, Bullet - 16);
        m.putWord(Bullet - 16, Pool);
        m.putWord(Bullet - 12, Bullet + 0x38);
        m.putWord(Bullet - 8, 123);
        m.putWord(Bullet + 0x38, Bullet - 16);
        m.putWord(Bullet + 0x40, id);
        m.putWord(Bullet + 0x44, 1);
        m.putWord(Bullet + 0xc4, 1);
        m.putWord(Bullet + 0xe0, Shooter);
        for (unsigned i : {0u, 4u, 8u}) {
            for (auto p : Positions)
                m.putWord(p + i, m.word(Origin + i));
            m.putWord(Bullet + 0x80 + i, m.word(Direction + i));
        }
        assert(scoring::Projectiles::read(m).live(Bullet));
    }

    void checkOrigin(bool corrected) const {
        const float x = m.number(Positions[0]);
        assert(corrected ? x >= 0 && x < .5f : x == .85f);
        for (auto p : Positions) {
            assert(m.number(p) == x && m.number(p + 4) == 0 && m.number(p + 8) == 11.4f);
        }
        assert(m.number(Origin) == .85f && m.number(Gun + 0x340) == .85f);
        assert(m.number(Direction) == 1 && m.number(Bullet + 0x80) == 1);
    }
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

void muzzle() {
    Shot shot;
    auto m = shot.m;
    Guest cpu(shot);
    cpu.pc = cpu.lr = scoring::Created;
    cpu.gpr[1] = Stack - 8;
    m.putWord(cpu.gpr[1] + 12, 0x8014c8a4);
    cpu.gpr[3] = Bullet;
    cpu.gpr[31] = Gun;
    for (unsigned id : {4u, 30u}) {
        shot.allocate(id);
        const auto before = shot.ram;
        assert(!intercept(cpu) && cpu.pc == scoring::Created && cpu.lr == scoring::Created);
        shot.checkOrigin(true);
        for (auto p : Positions)
            m.put(p, .85f);
        assert(shot.ram == before); // only the five projectile positions changed
    }
    assert(counters.muzzles == 2);
    shot.allocate(4);
    const auto before = shot.ram;
    auto check = [&](Guest c) {
        assert(!intercept(c));
        assert(counters.muzzles == 2);
    };
    for (auto reg : {1, 3, 31}) {
        auto wrong = cpu;
        wrong.gpr[reg] = 0;
        check(wrong);
    }
    auto wrong = cpu;
    wrong.lr += 4;
    check(wrong);
    wrong = cpu;
    wrong.pc += 4;
    check(wrong);
    wrong = cpu;
    wrong.exception = 1;
    check(wrong);
    const auto reject = [&](Address field, unsigned value) {
        const auto original = m.word(field);
        m.putWord(field, value);
        check(cpu);
        m.putWord(field, original);
    };
    reject(Stack + 4, 0x8014c8a8); // wrong CreateBullet caller
    reject(Stack + 0x11c, 0x8014bf1c); // different shoot type
    reject(0x803e7568, Factory + 4);
    reject(Bullet - 8, 0); // released pool slot
    reject(Bullet + 0x40, 3); // mounted
    reject(Bullet + 0x44, 0);
    reject(Bullet + 0xe0, Player);
    for (auto p : Positions)
        reject(p + 4, 0x3f800000); // inconsistent start position
    reject(Origin, 0);
    reject(Bullet + 0x80, 0xbf800000); // reversed unit vector
    reject(0x802c1b30, 1); // multiplayer
    reject(0x802c1b2c, 1); // co-op
    reject(0x803e6d98, Shooter);
    reject(Gun + 0x370, Player);
    reject(Shooter - 8, 0); // released pool slot
    reject(Shooter + 0x15a8, 0x817ffffc);
    reject(EnemyAI + 8, Player);
    reject(EnemyAI + 0x598, 0x01040000); // friendly
    reject(EnemyAI + 0x730, 0); // dead
    reject(Shooter + 0x1040, 0xc0800000); // unrelated muzzle four units away
    reject(Shooter + 0x1048, 0);
    reject(Direction, 0);
    reject(Direction, 0x7fc00000);
    enabled = false;
    check(cpu);
    enabled = true;
    play::session = nullptr; // Classic
    check(cpu);
    assert(shot.ram == before && counters.muzzles == 2);
}

void playerImpact() {
    Shot shot;
    Guest cpu(shot);
    auto m = shot.m;
    constexpr Address Pair = 0x81510000, Contact = Pair + 0x100;
    auto surface = [&](float x, unsigned flags = 0) {
        scenery_fixture::wall(m, x, 2, x, -2, 9, 12, flags);
    };
    surface(4);
    auto fire = [&](unsigned id) {
        shot.allocate(id);
        cpu.pc = cpu.lr = scoring::Created;
        cpu.gpr[1] = Stack - 8;
        m.putWord(Stack + 4, 0x8014c8a4);
        cpu.gpr[3] = Bullet;
        cpu.gpr[31] = Gun;
        assert(!intercept(cpu));
        shot.checkOrigin(false);
        m.put(Bullet + 0x50, 8); // already beyond the wall this tick
        cpu.pc = PlayerHit;
        cpu.lr = 0x8014ddcc;
        cpu.gpr[3] = Player;
        cpu.gpr[4] = cpu.gpr[31] = Bullet;
        cpu.gpr[5] = cpu.gpr[30] = Pair;
    };
    auto hit = [&](Guest copy, bool blocked) {
        assert(intercept(copy) == blocked);
        assert(copy.pc == (blocked ? copy.lr : PlayerHit));
    };

    m.putWord(Pair, Player);
    m.putWord(Pair + 4, Bullet);
    m.putWord(Pair + 28, Contact);
    m.putWord(Pair + 32, 1);
    m.put(Contact + 16, 10);
    m.put(Contact + 24, 11.4f);
    fire(4);
    const auto before = shot.ram;
    hit(cpu, true);
    assert(shot.ram == before); // guest OnCollision finishes the bullet
    m.putWord(Pair, Bullet);
    m.putWord(Pair + 4, Player);
    hit(cpu, true);
    for (auto reg : {3, 4, 5, 30, 31}) {
        auto wrong = cpu;
        wrong.gpr[reg] = 0;
        hit(wrong, false);
    }
    auto wrong = cpu;
    wrong.lr += 4;
    hit(wrong, false);
    const auto reject = [&](Address field, unsigned value) {
        const auto original = m.word(field);
        m.putWord(field, value);
        hit(cpu, false);
        m.putWord(field, original);
    };
    reject(Bullet - 8, 999); // recycled projectile
    reject(Shooter - 8, 999); // recycled actor
    reject(Bullet + 0xe0, Player);
    reject(Pair, Shooter);
    reject(Pair + 28, 0x817ffffc);
    reject(Contact + 16, 0); // behind the launch
    reject(Contact + 20, 0x3f800000); // off the original ray
    reject(Contact + 16, 0x7fc00000);
    reject(0x802c1b2c, 1);
    reject(0x802c1b30, 1);
    // Player and owner motion after the shot must not change the ray.
    m.put(Player + 0x11d0, -5);
    m.put(Shooter + 0x1040, 9);
    hit(cpu, true);
    m.put(Shooter + 0x1040, 0);
    for (float x : {-1.f, 10.f, 11.f}) {
        surface(x);
        hit(cpu, false);
    }
    surface(4, 1);
    hit(cpu, false);
    surface(4);
    hit(cpu, true);
    ++shot.session.restoreEpoch;
    hit(cpu, false);
    fire(30);
    hit(cpu, true);
    fire(3); // reuse the same projectile record for an unrelated shot
    hit(cpu, false);
    assert(counters.blockedHits == 5);
}

void guards() {
    for (auto pc : {Query, Visited, scoring::Created, 0x800b2d80u}) {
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
// TestCollisionWithTriGroup uses a negative triangle count for a group
// being visited. Feed it a unit ray from the initialized projectile.
template <class Module> void translatedImpact(const Module *module, CPUState &cpu, bool expected) {
    constexpr Address Line = 0x81500000, Hit = Line + 0x100, Contact = Line + 0x200, End = Line + 0x300;
    Memory m{cpu.ram};
    m.put(0x8029ae3c, 1);
    m.put(0x8029af54, .00001f);
    m.put(0x8029af58, 1);
    m.putWord(scenery_fixture::Group + 16, 0u - 2);
    for (unsigned i : {0u, 4u, 8u}) {
        const float start = m.number(Bullet + 0x50 + i), step = m.number(Bullet + 0x80 + i);
        m.put(Line + i, start);
        m.put(Line + 16 + i, start + step);
        m.put(Line + 32 + i, step);
    }
    m.put(Line + 48, 1);
    m.put(Line + 52, 1);
    m.putWord(Line + 56, 1);
    m.putWord(Line + 60, 1);
    m.put(Hit + 8, 1);
    m.put(Hit + 12, 1);
    m.putWord(Hit + 16, 0x80000000);
    m.putWord(0x80330b04, Contact); // single contact buffer
    m.putWord(0x80330b08, 1);
    cpu.gpr[3] = scenery_fixture::Group;
    cpu.gpr[4] = Line;
    cpu.gpr[5] = Hit;
    cpu.gpr[6] = 1;
    cpu.pc = 0x80072e0c;
    cpu.lr = End;
    for (int i = 0; cpu.pc != End && i < 100; ++i)
        assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
    assert(cpu.pc == End && cpu.gpr[3] == (expected ? 2u : 1u));
    assert(m.word(Hit + 32) == unsigned(expected));
    if (expected) {
        assert(std::abs(m.number(Contact + 16) - .5f) < .0001f);
        assert(std::abs(m.number(Hit + 12) - (.5f - m.number(Line))) < .0001f);
    }
}

// Run the translated tail of CWeapon::FireBullet and the CreateBullet
// prologue. Only the static helper return reliably dispatches on ARM64.
template <class Module> void translatedShot(const Module *module) {
    struct Case { bool classic; unsigned flags; };
    for (auto [classic, flags] : {Case{true, 0}, Case{false, 1}, Case{false, 0}}) {
        Shot shot;
        play::session = classic ? nullptr : &shot.session;
        shot.m.putWord(scenery_fixture::Materials + 116, flags << 16);
        CPUState cpu{};
        cpu.ram = shot.ram.data();
        cpu.ram_size = shot.ram.size();
        cpu.msr = 0x2000;
        cpu.downcount = 10000;
        cpu.gpr[1] = Stack;
        // Confirm the guest's IsShootThru result for the same surface
        // before requesting a shot from behind it.
        cpu.pc = 0x8005cd8c;
        cpu.lr = 0x81500000;
        assert(module->dispatch(&cpu, cpu.pc) && cpu.pc == cpu.lr && !cpu.exception);
        assert(cpu.gpr[3] == flags);
        const bool corrected = !classic && !cpu.gpr[3];
        cpu.gpr[3] = 0;
        cpu.gpr[31] = Gun;
        cpu.pc = 0x8014c854;
        assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
        assert(cpu.pc == 0x80150154 && cpu.lr == 0x8014c8a4 && !boundary(cpu.pc));
        assert(cpu.gpr[3] == Factory && cpu.gpr[4] == 1 && cpu.gpr[5] == 1 &&
               cpu.gpr[6] == Origin && cpu.gpr[7] == Direction && cpu.gpr[8] == 4 &&
               cpu.gpr[9] == Shooter);
        assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
        assert(cpu.pc == 0x8028b418 && cpu.gpr[3] == Factory + 0x10 &&
               cpu.gpr[5] == Origin && cpu.gpr[6] == Direction &&
               cpu.gpr[7] == 4 && cpu.gpr[8] == Shooter);
        assert(cpu.lr == 0x801501a4 && cpu.gpr[1] == Stack - 8 && cpu.gpr[31] == Gun);
        assert(shot.m.word(cpu.gpr[1] + 12) == 0x8014c8a4);
        shot.allocate(cpu.gpr[7]);
        cpu.gpr[3] = Bullet;
        cpu.pc = cpu.lr;
        assert(cpu.pc == scoring::Created && boundary(cpu.pc));
        assert(!intercept(cpu));
        shot.checkOrigin(corrected);
        translatedImpact(module, cpu, corrected);
    }
}

// Two guest fibers [1,5] and [5,9] both miss the plane at x=5. The player
// contact occurs a tick later, after the per-frame projectile origin moved.
template <class Module> void translatedEndpoint(const Module *module) {
    Shot shot;
    const auto m = shot.m;
    constexpr Address Hit = Bullet + 0x8000, Contact = Hit + 0x100, End = Hit + 0x200,
                      Fiber = Bullet + 0x170;
    scenery_fixture::wall(m, 5, 2, 5, -2, 9, 12);
    m.putWord(scenery_fixture::Group + 16, 0u - 2);
    m.put(0x802a8db8, -1); // no pending penetration
    for (auto addr : {0x802a8dbcu, 0x802a8dccu, 0x802a8dd8u})
        m.put(addr, 1);
    for (auto addr : {0x802a8dc0u, 0x802a8dc8u})
        m.put(addr, std::numeric_limits<float>::max());
    m.put(0x8029af54, .00001f);
    m.put(0x8029af58, 1);
    m.putWord(0x80330b04, Contact);
    m.putWord(0x80330b08, 1);
    m.put(Origin, 1);
    m.put(Gun + 0x340, 1);
    shot.allocate(4); // includes the initial fiber endpoints
    for (unsigned i = 0; i < 4; ++i)
        m.putWord(Bullet + 0x20 + 4 * i, End + 0x100 + 16 * i);
    m.put(Bullet + 0x74, -1);
    m.put(Bullet + 0x80, 1);
    m.put(Bullet + 0x98, 1);
    m.put(Bullet + 0xb0, 5);
    m.put(Bullet + 0xfc, 120);
    m.put(Bullet + 0x104, 5);
    m.put(Bullet + 0x108, -1);
    CPUState cpu{};
    cpu.ram = shot.ram.data();
    cpu.ram_size = shot.ram.size();
    cpu.msr = 0x2000;
    cpu.downcount = 200000;
    auto &r = cpu.gpr;
    cpu.pc = cpu.lr = 0x801501a4;
    r[1] = Stack - 8;
    r[3] = Bullet;
    r[31] = Gun;
    m.putWord(r[1] + 12, 0x8014c8a4);
    assert(!probes::intercept(cpu));
    r[1] = Stack;
    bool playerHit = false;
    auto run = [&](Address pc, Address self, Address arg = 0) {
        cpu.pc = pc;
        cpu.lr = End;
        r[3] = self;
        r[4] = arg;
        cpu.fpr[1] = 1.f / 30;
        for (int n = 0; cpu.pc != End && n < 100; ++n) {
            if (cpu.pc == 0x800b2d80) {
                assert(cpu.lr == 0x8014ddcc && r[3] == Player && r[4] == Bullet && r[5] == Hit);
                playerHit = true;
                assert(probes::intercept(cpu) && cpu.pc == cpu.lr);
            } else {
                assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
            }
        }
        assert(cpu.pc == End);
    };
    auto wallTest = [&] {
        r[5] = Hit;
        r[6] = 1;
        m.put(Hit + 12, 1);
        m.putWord(Hit + 16, 0x80000000);
        run(0x80072e0c, scenery_fixture::Group, Fiber);
    };
    // Positive control. One continuous fiber [1,9] hits at x=5.
    m.put(Bullet + 0xfc, 240);
    run(0x8014df18, Bullet);
    wallTest();
    assert(r[3] == 2 && m.word(Hit + 32) == 1 && std::abs(m.number(Contact + 16) - 5) < .0001f);
    std::memset(cpu.ram + (Hit - 0x80000000u), 0, 36);
    m.put(Bullet + 0xa0, 1);
    m.put(Bullet + 0xfc, 120);
    for (unsigned i = 0; i < 3; ++i) {
        run(0x8014de04, Bullet); // BeginUpdate
        run(0x8014df18, Bullet); // AttemptUpdate
        assert(m.number(Fiber) == 1 + 4 * i && m.number(Fiber + 16) == 5 + 4 * i);
        wallTest();
        assert(r[3] == 1 && !m.word(Hit + 32));
        if (i == 2) {
            m.putWord(Player, 0x802e4d28);
            m.putWord(0x802e4d28 + 0x10c, 0x800b2d80);
            m.putWord(Hit, Bullet);
            m.putWord(Hit + 4, Player);
            m.putWord(Hit + 28, Contact);
            m.putWord(Hit + 32, 1);
            m.put(Contact + 16, 13);
            m.put(Contact + 24, 11.4f);
            run(0x8014dd6c, Bullet, Hit); // OnCollision dispatches the player callback
            assert(m.word(Bullet + 0x10c) == 0x40000000);
        }
        run(0x8014e0a8, Bullet); // CommitUpdate
    }
    assert(playerHit && m.word(Bullet + 0x10c) == 0xc0000000);
}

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

    translatedShot(module);
    translatedEndpoint(module);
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
    else if (test == "muzzle")
        muzzle();
    else if (test == "player-impact")
        playerImpact();
    else if (test == "guards")
        guards();
    else
        return 1;
#endif
    return 0;
}
