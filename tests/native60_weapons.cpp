// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Dispatch.hpp"
#include "../runtime/Native60Weapons.hpp"
#include <cassert>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <cstdio>
#include <dlfcn.h>
#endif

namespace {
using enhanced::native60::WeaponClock;
// ARM64 can merge a direct call and its caller into one JIT block.
static_assert(!enhanced::dispatch::routed(0x8014bc54) &&
              !enhanced::dispatch::routed(enhanced::native60::FlashReturn - 4) &&
              !enhanced::dispatch::routed(enhanced::native60::FlashRandom),
              "The weapon update and flash roll must both use static dispatch.");
constexpr unsigned Player = 0x80400000, Object = 0x80500000, Gun = 0x80600000, Props = 0x80700000;
constexpr unsigned Ammo = Gun + 0x30c, Cooldown = Gun + 0x310, Type = Gun + 0x314, Status = Gun + 0x350;
constexpr unsigned Fired = 0x40000000, Reloading = 0x80000000, Ticks = 0x802c51ec;
#ifdef CHECK_GAME_MODULE
constexpr unsigned Sda = 0x80d00000, Random = 0x80e00000;
#endif
unsigned soldier(enhanced::play::Memory m, unsigned slot, unsigned gun, unsigned serial) {
    constexpr unsigned Factory = 0x803e6bc0, Pool = 0x80b00000;
    m.putWord(Factory, 64);
    m.putWord(Factory + 12, 0x2000);
    m.putWord(Factory + 16, Pool);
    const auto actor = Pool + 16 + slot * 0x2010;
    m.putWord(actor - 16, Factory);
    m.putWord(actor - 8, serial);
    m.putWord(actor + 0xb84, gun);
    m.putWord(actor + 0xf20, 0);
    m.putWord(gun + 0x370, actor);
    return actor;
}

struct Fixture {
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    enhanced::play::Memory m{ram.data()};
    WeaponClock clock;

    void reset(unsigned dt, unsigned rate, unsigned size, bool mounted) {
        clock = {};
        m.put(Ticks, dt);
        m.putWord(Player + 0xd44, mounted ? 0x8000 : 0);
        m.putWord(Player + 0xe70, mounted ? 0 : Object);
        m.putWord(Player + 0xe98, mounted ? Gun : 0);
        m.putWord(Object + 0x2ec, Gun);
        m.putWord(Gun + 0x300, Props);
        m.putWord(Gun + 0x370, Player);
        m.putWord(Props + 4, size << 16 | rate);
        m.putWord(Ammo, 100 << 16 | size);
        m.put(Cooldown, 0);
        m.putWord(Type, 0);
        m.putWord(Status, 0);
    }

#ifdef CHECK_GAME_MODULE
    const StaticRecompModuleDesc *module = nullptr;

    // Run the real CWeapon::Update and the timer increment in FireBullet.
    // Stub projectile effects and holder script events with synthetic ammo.
    void update(unsigned dt, bool flash = false, bool pair = false, unsigned stop = 0x80000000) {
        constexpr unsigned Stack = 0x80c00000, Table = 0x80800000;
        constexpr unsigned Script = 0x80000008;
        m.putWord(Player, Table);
        m.putWord(Table + 260, Script);
        m.putWord(0x802a8bc8, 0x43300000); // PPC signed integer to double bias
        m.putWord(0x802a8bcc, 0x80000000);
        CPUState cpu{};
        cpu.ram = m.ram;
        cpu.ram_size = ram.size();
        cpu.msr = 0x2000;
        cpu.gpr[1] = Stack;
        cpu.gpr[3] = Gun;
        cpu.gpr[13] = Sda;
        cpu.fpr[1] = dt;
        cpu.pc = 0x8014bc54;
        cpu.lr = stop;
        for (int i = 0; i < 24 && cpu.pc != stop; ++i) {
            if (pair && enhanced::native60::muzzleFlash(cpu))
                continue;
            if (cpu.pc == 0x8007a9b4 && cpu.lr == 0x8014c2a8) {
                assert(cpu.gpr[31] == Gun && (m.word(Ammo) & 0xffff));
                m.putWord(Ammo, m.word(Ammo) - 1);
                m.putWord(Status, m.word(Status) | Fired | (flash ? 0x04000000 : 0));
                cpu.pc = 0x8014ce24;
            } else if (cpu.pc == Script) {
                assert(cpu.gpr[4] == 21 || cpu.gpr[4] == 26);
                cpu.pc = cpu.lr;
            } else {
                assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
            }
        }
        assert(cpu.pc == stop && cpu.gpr[1] == Stack);
    }
#else
    // Model the event boundary of CWeapon::Update. The guest consumes a
    // shot, decrements cooldown, or requests a reload on separate updates.
    void update(unsigned dt) {
        m.putWord(Status, 0);
        if (m.number(Cooldown) > 0) {
            m.put(Cooldown, m.number(Cooldown) - dt);
        } else if (m.word(Ammo) & 0xffff) {
            m.putWord(Status, Fired);
            m.putWord(Ammo, m.word(Ammo) - 1);
            m.put(Cooldown, m.number(Cooldown) + (m.word(Props + 4) & 0xffff));
        } else {
            m.putWord(Status, Reloading);
        }
    }

#endif
    std::vector<unsigned> burst(unsigned dt, unsigned rate, unsigned size, bool mounted = false) {
        reset(dt, rate, size, mounted);
        std::vector<unsigned> shots;
        unsigned ready = 0;
        for (unsigned field = 0; field < 360; field += dt) {
            if (field >= ready) {
                if (ready) {
                    m.putWord(Ammo, (100 << 16) | (mounted ? 50 : size));
                    m.putWord(Status, 0);
                    ready = 0;
                }
                update(dt);
                if (m.word(Status) & Fired)
                    shots.push_back(field);
                // Measured from the reload request to the next shot. The
                // script fills the clip and resumes firing in 192+4 or 190+2.
                if (m.word(Status) & Reloading)
                    ready = field + (mounted ? dt : dt == 2 ? 196 : 192);
            }
            const auto ammo = m.word(Ammo), status = m.word(Status);
            if (dt == 1)
                clock.update(m, Player, field + 1, 0);
            assert(m.word(Ammo) == ammo && m.word(Status) == status && m.word(Type) == 0);
        }
        return shots;
    }
};

#ifdef CHECK_GAME_MODULE
// A paired trial runs the original recoil, rand(), flash and location-damage
// arithmetic with a deterministic target. No assets or mission VM are needed.
struct Combat {
    static constexpr unsigned Soldier = 0x80900000, Hit = 0x80a00000;
    static constexpr unsigned Collision = Hit + 0x100, Contact = Hit + 0x200;
    static constexpr unsigned Yaw = Player + 0x274, Pitch = Player + 0x278;
    static constexpr unsigned Fire = 0x800b4dac, Face = 0x800b09c8, Damage = 0x800befb0;
    Fixture &f;
    enhanced::play::Memory m;
    enhanced::Session session;

    explicit Combat(Fixture &fixture) : f(fixture), m(f.m) {
        enhanced::play::session = &session;
        session.single = true;
        m.putWord(0x802c1b3c, 1);
        m.putWord(0x803e6d98, Player);
        m.putWord(Sda - 31492, Random);
        // MathFunRandomReal and MathFunRandomRealSigned literal pools.
        for (auto bias : {0x802a7ce0, 0x802a7cf0}) {
            m.putWord(bias, 0x43300000);
            m.putWord(bias + 4, 0x80000000);
        }
        for (auto scale : {0x802a7cdc, 0x802a7ce8})
            m.put(scale, 1.f / 2147483648.f);
        m.put(0x802a8b94, 12.56637061f);
        constexpr float facing[]{3.141592741f, 6.283185482f, -3.141592741f, 0, .003f, -1.45f, 1.45f, .5f, .001f};
        for (unsigned i = 0; i < std::size(facing); ++i)
            m.put(0x8029f0d4 + 4 * i, facing[i]);
        m.put(0x8029fbf4, 1);
        m.put(0x8029fc00, .5f);
        m.put(0x8029fc04, 3);
        m.putWord(Collision + 28, Contact);
        // Synthetic yaw, pitch and recovery settings. Each head contact
        // sees a fresh helmet with a 40/101 save chance and 1/4 scaling.
        m.put(Object + 908, .025f);
        m.put(Object + 912, .03f);
        m.put(Object + 916, 1);
        m.putWord(Soldier + 4184, 40);
        m.put(Soldier + 4188, .25f);
    }
    ~Combat() { enhanced::play::session = nullptr; }

    void run(unsigned pc) {
        // For facing, stop before updating paths. For soldier damage, start
        // with a contact and stop at the script's hit event (40).
        const unsigned stop = pc == Face ? 0x800b489c : pc == Damage ? 0x800f6d90 : 0x80000000;
        CPUState c{};
        c.ram = m.ram;
        c.ram_size = f.ram.size();
        c.msr = 0x2000;
        c.gpr[1] = 0x80c00000;
        c.gpr[3] = Player;
        c.gpr[13] = Sda;
        c.gpr[24] = Collision;
        c.gpr[26] = Soldier;
        c.gpr[28] = Hit;
        c.fpr[1] = 1;
        c.pc = pc;
        c.lr = 0x80000000;
        for (int i = 0; i < 48 && c.pc != stop; ++i) {
            if (c.pc == 0x800bf700) {
                c.gpr[3] = 1; // EjectHelmet succeeds after the original random check.
                c.pc = c.lr;
            } else {
                assert(f.module->dispatch(&c, c.pc) && !c.exception);
            }
        }
        assert(c.pc == stop);
        if (pc == Damage)
            assert(c.gpr[4] == 40 && c.gpr[5] == Hit);
    }

    struct Shot {
        unsigned field;
        float damage, yaw, pitch;
    };
    struct Flash {
        float angle, age;
        bool visible;
    };
    struct Result {
        std::array<Shot, 89> events{};
        std::array<Flash, 7> firstFlash{};
        unsigned shots{}, saves{}, rngState{};
        float yaw{}, pitch{}, damage{};
    };
    Result trial(unsigned seed, unsigned offset, bool mounted, unsigned dt, bool pair) {
        f.reset(dt, mounted ? 2 : 5, mounted ? 13 : 20, mounted);
        session.native60Active = dt == 1;
        m.putWord(Random + 88, seed);
        m.put(Gun + 0x354, 0);
        m.put(Gun + 0x358, 4);
        for (auto addr : {Yaw, Pitch, Player + 0xe4c, Player + 0xe50, Player + 0x1130, Player + 0x1134})
            m.put(addr, 0);
        Result result;
        unsigned ready = 0;
        for (unsigned field = 0; field < 360; field += dt) {
            m.putWord(0x802c526c, field / dt + 1);
            if (field == ready && ready) {
                m.putWord(Ammo, (100 << 16) | (mounted ? 50 : 20));
                m.putWord(Status, m.word(Status) & ~Reloading);
                ready = 0;
            }
            f.update(dt, true, pair);
            if (field < result.firstFlash.size())
                result.firstFlash[field] = {m.number(Gun + 0x35c), m.number(Gun + 0x354),
                                            bool(m.word(Status) & 0x04000000)};
            if (dt == 1)
                f.clock.update(m, Player, field + 1, 0);
            if ((m.word(Status) & Reloading) && !ready)
                ready = field + (mounted ? dt : dt == 2 ? 196 : 192);
            if (m.word(Status) & Fired) {
                if (!mounted)
                    run(Fire);
                constexpr unsigned locations[]{1, 3, 12};
                assert(result.shots < result.events.size());
                auto location = locations[(offset + result.shots) % 3];
                m.putWord(Contact + 36, location);
                m.put(Hit + 4, 12);
                run(Damage);
                auto damage = m.number(Hit + 4);
                assert(location == 1 ? damage == 36 || damage == 9 : damage == (location == 3 ? 6 : 12));
                result.events[result.shots++] = {field, damage, m.number(Yaw), m.number(Pitch)};
                result.saves += damage == 9;
                result.damage += damage;
            }
            // Both timing modes use one-field physics slices on foot.
            if (!mounted)
                for (unsigned i = 0; i < dt; ++i)
                    run(Face);
        }
        result.yaw = m.number(Yaw);
        result.pitch = m.number(Pitch);
        result.rngState = m.word(Random + 88);
        return result;
    }
};

void statistics(Fixture &f) {
    Combat combat(f);
    // A normal shot rolls on the firing field, then ages after two
    // more fields. An emitter can start without a shot, aging immediately.
    for (bool emitter : {false, true}) {
        unsigned reference = 0;
        for (unsigned dt : {2u, 1u}) {
            f.reset(dt, 12, 20, false);
            combat.session.native60Active = dt == 1;
            soldier(f.m, 0, Gun, 2);
            f.m.putWord(Random + 88, 321);
            f.m.put(Gun + 0x354, 0);
            f.m.put(Gun + 0x358, 4);
            f.m.putWord(Type, emitter);
            f.m.putWord(Status, emitter ? 0x04000000 : 0);
            for (unsigned field = 0; field <= 6; field += dt) {
                f.m.putWord(0x802c526c, 300 + field / dt);
                f.update(dt, true, dt == 1, 0x800bd934);
                bool visible = f.m.word(Status) & 0x04000000;
                assert(visible == (field < (emitter ? 4u : 6u)));
                assert((f.m.word(Ammo) & 0xffff) == (emitter ? 20 : 19));
            }
            if (dt == 2)
                reference = f.m.word(Random + 88);
            else
                assert(reference == f.m.word(Random + 88));
        }
    }

    constexpr unsigned trials = 3072;
    for (bool mounted : {false, true}) {
        double sum = 0, squares = 0, damage = 0;
        double rawSum = 0, rawSquares = 0, rawTotal = 0;
        unsigned shots = 0, saves = 0, rawAim = 0, rawDamage = 0, rawRng = 0;
        for (unsigned i = 0; i < trials; ++i) {
            unsigned seed = i * 2654435761u + 1;
            const auto stock = combat.trial(seed, i, mounted, 2, false);
            const auto raw = combat.trial(seed, i, mounted, 1, false);
            const auto paired = combat.trial(seed, i, mounted, 1, true);
            assert(stock.shots == (mounted ? 89u : 24u) && raw.shots == stock.shots && paired.shots == stock.shots);
            assert(stock.yaw == paired.yaw && stock.pitch == paired.pitch);
            assert(stock.damage == paired.damage && stock.saves == paired.saves && stock.rngState == paired.rngState);
            for (unsigned j = 0; j < stock.shots; ++j) {
                const auto &a = stock.events[j], &b = paired.events[j];
                assert(a.field == b.field && a.damage == b.damage && a.yaw == b.yaw && a.pitch == b.pitch);
            }
            for (unsigned j = 0; j < paired.firstFlash.size(); ++j) {
                const auto &a = stock.firstFlash[j & ~1u], &b = paired.firstFlash[j];
                assert(a.angle == b.angle && a.age == b.age && a.visible == b.visible);
                assert(a.angle >= 0 && a.angle <= 12.56637061f);
                if (!mounted)
                    assert(a.visible == (j < 6));
            }
            rawSum += raw.yaw;
            rawSquares += raw.yaw * raw.yaw;
            rawTotal += raw.damage;
            sum += stock.yaw;
            squares += stock.yaw * stock.yaw;
            damage += stock.damage;
            shots += stock.shots;
            saves += stock.saves;
            rawAim += std::abs(stock.yaw - raw.yaw) > .017453293f;
            rawDamage += stock.damage != raw.damage;
            rawRng += stock.rngState != raw.rngState;
        }
        const auto mean = sum / trials, sd = std::sqrt(squares / trials - mean * mean);
        const auto rate = 3. * saves / shots;
        std::printf("mounted=%d trials=%u shots=%u yaw mean=%.7f sd=%.7f damage=%.6f saves=%.6f "
                    "uncorrected aim=%u damage=%u stream=%u\n", mounted, trials, shots, mean, sd, damage / shots,
                    rate, rawAim, rawDamage, rawRng);
        std::printf("uncorrected yaw mean=%.7f sd=%.7f damage=%.6f\n", rawSum / trials,
                    std::sqrt(rawSquares / trials - rawSum * rawSum / (trials * trials)), rawTotal / shots);
        assert(rate > .38 && rate < .41 && rawDamage > trials / 2 && rawRng == trials);
        if (!mounted)
            assert(std::abs(mean) < .003 && sd > .03 && sd < .04 && rawAim > trials / 2);
    }
}
#endif

void flashGuards(Fixture &f) {
    using namespace enhanced::native60;
    struct Guest {
        unsigned char *ram;
        unsigned pc = FlashRandom, lr = FlashReturn, gpr[32]{}, ram_size = 0x1800000;
        double fpr[32]{};
        int downcount = 10;
        bool exception{}, host_call{};
    };
    const auto m = f.m;
    f.reset(1, 5, 20, false);
    enhanced::Session s;
    enhanced::play::session = &s;
    s.single = s.native60Active = true;
    m.putWord(0x802c1b3c, 1);
    m.putWord(0x803e6d98, Player);
    m.putWord(0x802c526c, 100);
    m.putWord(Status, 0x04000000);
    m.put(Gun + 0x35c, 2.75f);
    Guest cpu{m.ram};
    cpu.gpr[31] = Gun;
    cpu.fpr[29] = 1;
    auto reject = [&] {
        const auto before = cpu;
        assert(!muzzleFlash(cpu));
        assert(!std::memcmp(&before, &cpu, sizeof(cpu)));
    };
    s.native60Active = false;
    reject();
    s.native60Active = true;
    s.single = false;
    reject();
    s.single = true;
    cpu.lr += 4;
    reject();
    cpu.lr = FlashReturn;
    cpu.fpr[29] = 2;
    reject();
    cpu.fpr[29] = 1;
    cpu.gpr[31] = 0x817ffffc;
    reject();
    cpu.gpr[31] = Gun;
    m.putWord(Gun + 0x370, Player + 4);
    reject();
    m.putWord(Gun + 0x370, Player);
    m.putWord(Player + 0xe70, 0);
    reject();
    m.putWord(Player + 0xe70, Object);
    for (unsigned status : {0u, 0x04000000 | Fired}) {
        m.putWord(Status, status);
        reject();
    }
    m.putWord(Status, 0x04000000);
    auto hold = [&](unsigned tick) {
        m.putWord(0x802c526c, tick);
        auto c = cpu;
        assert(muzzleFlash(c) && c.pc == FlashReturn && c.downcount == 9);
        assert(c.fpr[1] == 2.75 && c.fpr[29] == 0);
    };
    hold(101);
    ++s.restoreEpoch;
    hold(102);
    hold(104); // Dropped update invalidates the pending half.
    m.putWord(0x802c526c, 105);
    assert(!muzzleFlash(cpu) && cpu.pc == FlashRandom && cpu.fpr[29] == 2);

    // Alternate several live soldiers, including a pool reuse and a
    // duplicate same-tick call. Neither may consume another gun's hold.
    constexpr unsigned Stack = 0x80c00000;
    m.putWord(Stack + 324, SoldierFlashReturn);
    auto step = [&](unsigned slot, unsigned tick, unsigned serial, unsigned flags) {
        const auto actor = soldier(m, slot, Gun + 0x1000 * (slot + 1), serial);
        auto c = cpu;
        c.gpr[1] = Stack;
        c.gpr[31] = m.word(actor + 0xb84);
        c.fpr[29] = 1;
        m.putWord(c.gpr[31] + 0x350, flags);
        m.putWord(0x802c526c, tick);
        const bool held = muzzleFlash(c);
        assert(held == (c.fpr[29] == 0));
        return c.fpr[29];
    };
    constexpr unsigned draw = 0x0c000000;
    for (unsigned i = 0; i < 64; ++i)
        assert(step(i, 200, 1, draw) == 0);
    for (unsigned i = 64; i-- > 0;)
        assert(step(i, 201, 1, draw) == 2);
    assert(step(0, 202, 1, draw) == 0 && step(0, 202, 1, draw) == 1);
    assert(step(1, 202, 1, draw) == 0 && step(1, 203, 2, draw) == 0);
    assert(step(2, 202, 1, draw) == 0 && step(2, 203, 1, draw | Fired) == 1);
    assert(step(3, 202, 1, 0x04000000) == 2); // First emitter roll.
    assert(step(4, 202, 0, draw) == 1); // Inactive pool record.
    m.putWord(Stack + 324, 0x800c2c74); // SetCurrentWeapon
    assert(step(5, 202, 1, draw) == 1);
    m.putWord(Stack + 324, 0x800bd944); // Separate otherWeapon call
    assert(step(6, 202, 1, draw) == 1);
    m.putWord(Stack + 324, SoldierFlashReturn);
    cpu.gpr[1] = Stack;
    cpu.gpr[31] = Gun + 0x1000;
    cpu.fpr[29] = 1;
    const auto actor = soldier(m, 0, cpu.gpr[31], 1);
    m.putWord(actor + 0xf20, 4);
    reject();
    m.putWord(actor + 0xf20, 1); // Another slot selected.
    reject();
    enhanced::play::session = nullptr;
}

void automatic(Fixture &f) {
    for (unsigned rate = 1; rate <= 30; ++rate) {
        const auto stock = f.burst(2, rate, 240);
        assert(f.burst(1, rate, 240) == stock);
    }
    // Align on the first shot. Both held and mounted examples cross a reload.
    const auto held = f.burst(2, 5, 20);
    assert(held[20] - held[19] == 202 && f.burst(1, 5, 20) == held);
    const auto mount = f.burst(2, 2, 13, true);
    assert(mount.size() == 89 && mount[13] - mount[12] == 6);
    assert(f.burst(1, 2, 13, true) == mount);
}

// A long update during cooldown and another on the firing update itself.
// Credit elapsed fields once. Neither may restart the alternating cadence.
void mixedRetraces(Fixture &f) {
    f.reset(1, 5, 100, true);
    unsigned tick = 0;
    std::vector<unsigned> shots;
    for (unsigned field = 1; field <= 360;) {
        // Cross from 3 to 5, missing the fourth field during cooldown.
        // Cross from 14 to 16 instead of firing the third round on 15.
        unsigned dt = field == 4 || field == 15 ? 2 : 1;
        field += dt - 1;
        f.m.put(Ticks, dt);
        f.update(dt);
        f.clock.update(f.m, Player, ++tick, 0);
        if (f.m.word(Status) & Fired)
            shots.push_back(field);
        ++field;
    }
    auto reference = f.burst(2, 5, 100);
    for (auto &field : reference)
        ++field;
    assert(reference[2] == 15);
    ++reference[2]; // One delayed round, then back on the same schedule.
    assert(shots == reference);

    // A last cooldown value of 1 is crossed by a two-field update.
    f.reset(1, 2, 100, true);
    tick = 0;
    shots.clear();
    for (unsigned field = 1; field <= 17; ++field) {
        const unsigned dt = field == 4 ? 2 : 1;
        field += dt - 1;
        f.m.put(Ticks, dt);
        f.update(dt);
        f.clock.update(f.m, Player, ++tick, 0);
        if (f.m.word(Status) & Fired)
            shots.push_back(field);
    }
    assert((shots == std::vector<unsigned>{1, 6, 9, 13, 17}));
}

void guards(Fixture &f) {
    auto m = f.m;
    auto reset = [&] {
        f.reset(1, 5, 20, false);
        m.put(Cooldown, 5);
        m.putWord(Status, Fired);
    };
    auto unchanged = [&](unsigned addr, unsigned value) {
        reset();
        m.putWord(addr, value);
        f.clock.update(m, Player, 1, 0);
        assert(m.number(Cooldown) == 5);
    };
    for (unsigned type : {1, 2, 3})
        unchanged(Type, type);
    unchanged(Status, 0);
    unchanged(Status, Reloading | Fired);
    unchanged(Ticks, 0x40000000); // Two fields.
    unchanged(Gun + 0x370, Player + 4);
    unchanged(Gun + 0x300, 0x817ffffc);
    unchanged(Props + 4, 0xffff);
    unchanged(Props + 4, 0);
    unchanged(Player + 0xe70, 0x80000001);
    unchanged(Object + 0x2ec, 0x817ffffc);
    unchanged(Player + 0xd44, 0x8000);
    reset();
    f.clock.update({nullptr}, Player, 1, 0);
    f.clock.update(m, 0, 1, 0);
    assert(m.number(Cooldown) == 5);
    f.clock.update(m, Player, 1, 0);
    assert(m.number(Cooldown) == 7);
    m.put(Cooldown, 5);
    f.clock.update(m, Player, 1, 0);
    f.clock.update(m, Player, 2, 0);
    assert(m.number(Cooldown) == 5); // No repeated correction from a stale fired bit.
    m.putWord(Status, 0);
    f.clock.update(m, Player, 3, 1);
    m.putWord(Status, Fired);
    f.clock.update(m, Player, 4, 1);
    assert(m.number(Cooldown) == 7); // No odd-interval carry across restore.
    reset();
    m.putWord(Ammo, 0);
    f.clock.update(m, Player, 1, 0);
    assert(m.number(Cooldown) == 7); // No hand reload delay with no reserve.
}
} // namespace

int main(int argc, char **argv) {
    Fixture f;
#ifdef CHECK_GAME_MODULE
    assert(argc == 2);
    auto lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    f.module = get();
    assert(f.module && f.module->abi_version == STATICRECOMP_ABI_VERSION &&
           f.module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION && f.module->cpu_state_size == sizeof(CPUState));
    assert(!std::strcmp(f.module->game_id, "GR8E69"));
    for (unsigned type : {2, 3}) {
        f.reset(1, 5, 20, false);
        f.m.putWord(Type, type);
        for (unsigned tick = 1; tick <= 12; ++tick) {
            f.update(1);
            f.clock.update(f.m, Player, tick, 0);
            assert(f.m.word(Type) == 1 && (f.m.word(Ammo) & 0xffff) == 19);
            assert(f.m.number(Cooldown) == (tick < 6 ? 6 - tick : 0));
        }
    }
#else
    (void)argc;
    (void)argv;
#endif
    guards(f);
    flashGuards(f);
    automatic(f);
    mixedRetraces(f);
#ifdef CHECK_GAME_MODULE
    statistics(f);
#endif
}
