// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Native60Weapons.hpp"
#include <cassert>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

namespace {
using enhanced::native60::WeaponClock;
constexpr unsigned Player = 0x80400000, Object = 0x80500000, Gun = 0x80600000, Props = 0x80700000;
constexpr unsigned Ammo = Gun + 0x30c, Cooldown = Gun + 0x310, Type = Gun + 0x314, Status = Gun + 0x350;
constexpr unsigned Fired = 0x40000000, Reloading = 0x80000000, Ticks = 0x802c51ec;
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
    void update(unsigned dt) {
        constexpr unsigned Stack = 0x80c00000, Table = 0x80800000;
        constexpr unsigned Return = 0x80000000, Script = 0x80000008;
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
        cpu.fpr[1] = dt;
        cpu.pc = 0x8014bc54;
        cpu.lr = Return;
        for (int i = 0; i < 24 && cpu.pc != Return; ++i) {
            if (cpu.pc == 0x8007a9b4 && cpu.lr == 0x8014c2a8) {
                assert(cpu.gpr[31] == Gun && (m.word(Ammo) & 0xffff));
                m.putWord(Ammo, m.word(Ammo) - 1);
                m.putWord(Status, m.word(Status) | Fired);
                cpu.pc = 0x8014ce24;
            } else if (cpu.pc == Script) {
                assert(cpu.gpr[4] == 21 || cpu.gpr[4] == 26);
                cpu.pc = cpu.lr;
            } else {
                assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
            }
        }
        assert(cpu.pc == Return && cpu.gpr[1] == Stack);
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
    automatic(f);
    mixedRetraces(f);
}
