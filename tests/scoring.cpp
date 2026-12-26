// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Dispatch.hpp"
#include "../runtime/Scoring.hpp"
#include <array>
#include <cassert>
#include <string_view>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

using namespace enhanced;
using namespace enhanced::scoring;

namespace {
// Fixture addresses and offsets are independent of the hook's layout declarations.
constexpr Address FactoryPointer = 0x803e7568, SoldierFactory = 0x803e6bc0;
constexpr Address Factory = 0x80800000, Pool = Factory + 0x1000, Player = 0x80810000,
                  ActorPool = 0x80900000, AI = 0x80a00000, Info = AI + 0x1000,
                  Stack = 0x80b00000, Profile = 0x80c00000,
                  Settings = 0x802f80c8, Stop = 0x8014c8a4;
constexpr Address pellet(unsigned i) { return Pool + 16 + 464 * i; }
constexpr Address actor(unsigned i) { return ActorPool + 16 + 0x2010 * i; }
#ifdef CHECK_GAME_MODULE
using Guest = CPUState;
#else
struct Guest {
    Address pc{}, lr{}, gpr[32]{};
    unsigned char *ram{};
    unsigned ram_size{}, exception{};
};
#endif

struct Fixture {
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    Memory m{ram.data()};
    Guest cpu{};
    Session session;
    unsigned serial = 0;

    Fixture() {
        play::session = &session;
        session.logical = 100;
        counters = {};
        enabled = true;
        cpu.ram = ram.data();
        cpu.ram_size = ram.size();
        cpu.gpr[1] = Stack;
        m.putWord(0x802c1b3c, 1);
        m.putWord(0x803e6d98, Player);
        m.putWord(Settings, Profile);
        m.putWord(FactoryPointer, Factory);
        m.putWord(Factory + 0x20, 64);
        m.putWord(Factory + 0x2c, 448);
        m.putWord(Factory + 0x30, Pool);
        m.putWord(SoldierFactory, 64);
        m.putWord(SoldierFactory + 12, 0x2000);
        m.putWord(SoldierFactory + 16, ActorPool);
        m.putWord(AI + 0x598, 2 << 24);
        m.putWord(Player, Player + 0x2000);
        m.putWord(Player + 0x2174, 0x800ba1a8); // AsPlayerObject
        for (unsigned i : {0, 1, 63}) {
            const auto v = actor(i);
            m.putWord(v - 16, SoldierFactory);
            m.putWord(v - 8, i + 1);
            m.putWord(v, Player + 0x3000);
            m.putWord(v + 0x15a8, AI);
        }
        m.putWord(Player + 0x3204, GetAI);
    }
    ~Fixture() { play::session = nullptr; }

    void allocate(unsigned index, unsigned kind, unsigned part, Address owner = Player) {
        const auto p = pellet(index);
        std::memset(cpu.ram + p - 0x80000000u, 0, 448);
        m.putWord(p - 16, Factory + 0x20);
        m.putWord(p - 12, p + 0x38);
        m.putWord(p - 8, ++serial);
        m.putWord(p + 0x38, p - 16);
        m.putWord(p + 0x44, 1);
        m.putWord(p + 0xc4, kind);
        m.putWord(p + 0xe0, owner);
        cpu.pc = cpu.lr = Created;
        cpu.gpr[3] = p;
        cpu.gpr[25] = part;
        cpu.gpr[27] = part ? pellet(index - 1) : 0;
        cpu.gpr[28] = owner;
        m.putWord(Stack + 12, Stop);
    }
    void fire(unsigned start, unsigned count = 12, unsigned kind = 22, Address owner = Player) {
        for (unsigned i = 0; i < count; ++i) {
            allocate(start + i, kind, i, owner);
            assert(!intercept(cpu));
        }
    }
    void prepare(unsigned i, unsigned count, unsigned target = 0) {
        cpu.pc = GetAI;
        cpu.lr = CheckTeam;
        cpu.gpr[3] = cpu.gpr[26] = actor(target);
        cpu.gpr[25] = m.word(pellet(i) + 0xe0);
        cpu.gpr[28] = Info;
        cpu.gpr[29] = pellet(i);
        m.put(Info + 4, 5);
        const auto type = m.word(pellet(i) + 0xc4);
        m.putWord(Info + 12, type == 21 || type == 22 ? 1 : 0);
        m.putWord(Info + 16, 3);
        m.putWord(Info + 20, count);
    }
    bool contact(unsigned i, unsigned count, unsigned target = 0) {
        prepare(i, count, target);
        const bool changed = intercept(cpu);
        assert(m.word(Info + 20) == count && m.number(Info + 4) == 5);
        if (!changed)
            return count <= 1;
        assert(cpu.gpr[3] == AI && (cpu.pc == Credit || cpu.pc == Impact));
        return cpu.pc == Credit;
    }
};

void projectileFields() {
    Fixture f;
    // Exercise the last two records and both halves of the target mask.
    f.allocate(62, 21, 0);
    f.m.putWord(pellet(62) + 0x1b0, 0x80d00000);
    assert(!intercept(f.cpu));
    f.allocate(63, 21, 1);
    assert(!intercept(f.cpu));
    assert(f.contact(63, 3, 1) && f.contact(62, 2, 63));
    for (unsigned i : {62, 63}) {
        assert(f.m.word(pellet(i) + 0x1b4) == 1);
        assert(f.m.word(pellet(i) + 0x1b8) == 2);
        assert(f.m.word(pellet(i) + 0x1bc) == 0x80000000);
    }
    assert(f.m.word(pellet(62) + 0x1b0) == 0x80d00000);
    assert(f.m.word(pellet(63) - 16) == Factory + 0x20);
    assert(!f.m.word(pellet(63) + 448));
}

void registration() {
    projectileFields();
    Fixture f;
    f.fire(0, 1, 21, Player + 0x5000);
    f.prepare(0, 1);
    assert(!intercept(f.cpu) && !f.m.word(pellet(0) + 0x1b4));
    for (unsigned type : {5, 15, 18}) {
        f.fire(1, 1, type);
        assert(f.contact(1, 2)); // an ally's shotgun owns count 1
    }
    assert(counters.restored == 3);
    f.fire(2);
    f.fire(14);
    assert(f.contact(5, 2));
    assert(f.contact(16, 3)); // two shells in flight
    f.m.putWord(pellet(5) - 8, 0); // destroy the credited pellet
    assert(!f.contact(6, 1));
    assert(f.contact(6, 2, 63) && !f.contact(7, 1, 63));
    assert(!f.contact(17, 1));
    // A new actor in the same slot has independent credit.
    f.cpu.pc = f.cpu.lr = SoldierCreated;
    f.cpu.gpr[29] = SoldierFactory;
    f.cpu.gpr[3] = actor(63);
    assert(!intercept(f.cpu) && f.contact(8, 3, 63));
    assert(!f.contact(9, 1, 0));
    f.fire(2); // reuse the same projectile addresses
    assert(f.contact(2, 3));
}

void accuracy() {
    Fixture f;
    // Event counts observed at 14, 16 and 18 ticks after an ally pellet.
    using Counts = std::array<unsigned, 3>;
    for (auto counts : {Counts{2, 3, 4}, Counts{1, 1, 1}, Counts{1, 2, 3}}) {
        f.fire(0);
        unsigned hits = 0;
        for (unsigned i = 0; i < counts.size(); ++i)
            hits += f.contact(i, counts[i]);
        assert(hits == 1);
    }
    f.fire(0);
    f.fire(12);
    assert(f.contact(0, 1));
    const auto saved = f.ram;
    assert(!f.contact(1, 1) && f.contact(12, 4));
    std::copy(saved.begin(), saved.end(), f.ram.begin());
    assert(!f.contact(1, 1) && f.contact(12, 4));
    assert(!f.contact(13, 5) && !f.contact(14, 6));
    f.fire(24, 1, 5);
    assert(f.contact(24, 2));
    assert(!f.contact(2, 1)); // another weapon cannot reset the shell
}

void guards() {
    Fixture f;
    auto &cpu = f.cpu;
    for (auto pc : {Created, SoldierCreated, GetAI}) {
        assert(boundary(pc) && !dispatch::routed(pc));
        assert(dispatch::NeedsYieldCheck.at((pc - dispatch::FirstChunk) >> 12));
    }
    f.allocate(0, 22, 0);
    f.m.putWord(Stack + 12, 0);
    assert(!intercept(cpu) && !f.m.word(pellet(0) + 0x1b4));
    f.prepare(0, 2);
    assert(!intercept(cpu) && counters.untracked == 1);
    f.fire(0);
    f.prepare(0, 2);
    cpu.lr = 0x800bf1f4;
    assert(!intercept(cpu));
    cpu.lr = CheckTeam;
    f.m.putWord(AI + 0x598, 1 << 24);
    assert(!intercept(cpu));
    f.m.putWord(AI + 0x598, 2 << 24);
    for (auto a : {0x802c1b30u, 0x802c1b2cu, Player + 0xd44}) {
        f.m.putWord(a, 0x8000);
        assert(!intercept(cpu));
        f.m.putWord(a, 0);
    }
    f.m.putWord(0x802c1b3c, 2);
    assert(!intercept(cpu));
    f.m.putWord(0x802c1b3c, 1);
    cpu.gpr[29] = 0x817ffffc;
    assert(!intercept(cpu));
    cpu.gpr[29] = pellet(0);
    f.m.putWord(SoldierFactory + 12, ~0u);
    assert(!intercept(cpu));
    f.m.putWord(SoldierFactory + 12, 0x2000);
    enabled = false;
    assert(!intercept(cpu));
    enabled = true;
    f.session.logical = 0;
    assert(!intercept(cpu));
    f.session.logical = 100;
    play::session = nullptr;
    assert(!intercept(cpu) && !f.m.word(pellet(0) + 0x1b8));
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
    constexpr Address Stats = Profile + 0x31744, Tuning = AI + 0x2000, Fields = Tuning + 0x100, Out = Tuning + 0x800;
    unsigned bonus = 2;
    auto run = [&](Address stop = Stop) {
        for (int n = 0; n < 512 && cpu.pc != stop; ++n) {
            if (boundary(cpu.pc) && intercept(cpu))
                continue;
            switch (cpu.pc) {
            case 0x801a9690: cpu.gpr[3] = Tuning; break; // level tuning lookup
            case 0x8017c164: cpu.gpr[3] = bonus; break;  // completed bonus objectives
            case 0x8017c15c: cpu.gpr[3] = 2; break;      // available bonus objectives
            case 0x8017c0e4: cpu.gpr[3] = 1; break;      // completed objectives
            case 0x8028b418: // Substitute the allocation inside the translated factory wrapper.
                assert(cpu.gpr[3] == Factory + 0x10);
                cpu.gpr[3] = pellet(cpu.gpr[25]);
                break;
            default:
                assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
                continue;
            }
            cpu.pc = cpu.lr;
        }
        assert(cpu.pc == stop);
        return cpu.gpr[3];
    };
    auto begin = [&](Address pc) {
        cpu = {};
        cpu.ram = f.ram.data();
        cpu.ram_size = f.ram.size();
        cpu.msr = 0x2000;
        cpu.gpr[1] = Stack;
        cpu.pc = pc;
        cpu.lr = Stop;
    };
    auto call = [&](Address pc, unsigned arg = 0) {
        begin(pc);
        cpu.gpr[3] = Settings;
        cpu.gpr[4] = arg;
        return run();
    };
    auto shot = [&](unsigned type) {
        call(0x8016d9f4, 1); // Set_shotsFired
        for (unsigned i = 0; i < (type == 22 ? 12u : 1u); ++i) {
            f.allocate(i, type, i);
            m.putWord(Stack + 12, 0);
            begin(0x80150154);
            cpu.gpr[1] = Stack + 8;
            cpu.gpr[3] = Factory;
            cpu.gpr[5] = 1; // projectile
            cpu.gpr[25] = i;
            cpu.gpr[27] = i ? pellet(i - 1) : 0;
            cpu.gpr[28] = Player;
            assert(run() == pellet(i));
            assert(cpu.gpr[1] == Stack + 8 && m.word(Stack + 12) == Stop);
        }
    };
    auto hit = [&](unsigned i, unsigned count) {
        // After event 40, through both virtual player and team queries,
        // Set_hits and Set_shotLocation, stopping at PlayImpactSound.
        begin(0x800bf190);
        f.prepare(i, count);
        cpu.pc = cpu.lr = 0x800bf190;
        run(0x80157958);
        assert(m.word(Info + 20) == count && m.number(Info + 4) == 5);
    };
    m.putWord(Tuning + 8, Fields);
    for (unsigned i = 71; i <= 79; ++i)
        m.putWord(Fields + 4 * i, Fields + 0x200 + 12 * (i - 71));
    auto rate = [&](unsigned gold, unsigned limit) {
        const unsigned values[] = {gold - 25, gold - 10, gold, 1, 2, 2, 200, 150, limit};
        for (unsigned i = 0; i < 9; ++i)
            m.putWord(Fields + 0x208 + 12 * i, values[i]);
        begin(0x8016f190);
        cpu.gpr[3] = Settings;
        cpu.gpr[4] = Out;
        cpu.gpr[5] = Out + 4;
        cpu.gpr[6] = Out + 8;
        return run();
    };
    for (auto level : {2u, 3u, 7u, 8u}) {
        const bool shells = level >= 7;
        const auto cutoff = shells ? 85u : 75u;
        const auto limit = level == 2 ? 100u : level == 8 ? 90u : 50u;
        const auto total = Profile + 4 + 0xbafc + (level - 1) * 0x64;
        for (bool enhanced : {false, true}) {
            enabled = enhanced;
            std::memset(cpu.ram + Profile - 0x80000000u, 0, 0x33000);
            m.putWord(Profile + 0x31664, (1 << 24) | (level << 16));
            m.putWord(Stats, shells ? (98 << 16) | 83 : (99 << 16) | 74);
            if (shells) {
                for (unsigned n : {1, 4}) {
                    shot(22);
                    for (unsigned i = 0; i < 3; ++i)
                        hit(i, n + i);
                }
            } else {
                shot(5);
                hit(0, 2);
            }
            const auto hits = enhanced ? cutoff : cutoff - 1;
            assert(m.word(Stats) == ((100 << 16) | hits));
            assert(m.word(Stats + 16) >> 16 == unsigned(shells) + unsigned(enhanced));
            assert(rate(cutoff, limit) == enhanced && m.word(Out) == (enhanced ? 3u : 2u));
            if (enhanced) {
                bonus = 1;
                assert(!rate(cutoff, limit));
                bonus = 2;
                m.putWord(Stats + 8, limit << 16);
                assert(!rate(cutoff, limit));
                m.putWord(Stats + 8, (limit - 1) << 16);
            }
            if (rate(cutoff, limit))
                call(0x8016e87c, level); // AddMedal
            assert(call(0x801715b8, level) == enhanced); // HasMedal
            for (int repeat = 0; repeat < 2; ++repeat) {
                call(0x8016ee10);
                assert(m.word(total) == m.word(Stats));
            }
            if (enhanced) {
                m.putWord(Stats, 0);
                assert(!rate(cutoff, limit) && call(0x801715b8, level));
            }
        }
    }
    // One restored left-arm hit changes 2/4 to 3/4. Integer division and
    // all three original star conditions still control the medal.
    for (bool enhanced : {false, true}) {
        enabled = enhanced;
        m.putWord(Stats, (3 << 16) | 2);
        shot(5);
        hit(0, 2);
        assert(rate(75, 100) == enhanced);
        assert(m.word(Stats) == ((4 << 16) | (enhanced ? 3 : 2)));
    }
    // A negative timer previously produced three credits for one shell.
    m.putWord(Stats, (99 << 16) | 72);
    shot(22);
    for (unsigned i = 0; i < 3; ++i)
        hit(i, 1);
    assert(m.word(Stats) == ((100 << 16) | 73) && !rate(75, 100));
    assert(counters.shells == 5 && !counters.untracked);
    dlclose(lib);
}
#endif
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    const std::string_view test(argv[1]);
    if (test == "registration")
        registration();
    else if (test == "accuracy")
        accuracy();
    else if (test == "guards")
        guards();
#ifdef CHECK_GAME_MODULE
    else
        translated(argv[1]);
#else
    else
        return 1;
#endif
}
