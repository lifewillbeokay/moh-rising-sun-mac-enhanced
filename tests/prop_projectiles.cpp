// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Dispatch.hpp"
#include "../runtime/PropProjectiles.hpp"
#include "PropGeometryFixture.hpp"
#include <cassert>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

namespace {
using namespace prop_fixture;
namespace hook = enhanced::prop_projectiles;
constexpr unsigned Stack = 0x80700000, Pair = Stack + 80, Contact = 0x8032d2c0,
                   Factory = 0x80720000, Bullet = 0x80730010;
struct Guest {
    unsigned pc = 0x8013429c, lr = pc, gpr[32]{};
    unsigned char *ram;
    unsigned ram_size = 0x1800000, exception = 0;
};

void triangles() {
    using namespace hook::detail;
    Trace ray{{-2, 0, 0}, {4, 0, 0}};
    // Winding, draw order and zero-area strip connectors cannot select a farther hit.
    ray.triangle({1, -1, -1}, {1, 1, -1}, {1, 0, 1});
    assert(ray.depth == .75 && ray.normal.x == -1);
    ray.triangle({-1, -1, -1}, {-1, 0, 1}, {-1, 1, -1});
    ray.triangle({-2, 0, 0}, {-2, 1, 0}, {-2, 2, 0});
    ray.triangle({0, 0, -1}, {0, 1, -1}, {0, 0, 1});
    assert(ray.depth == .25 && ray.normal.x == -1);
    Trace flat{{0, -2, 0}, {0, 4, 0}};
    flat.triangle({0, -1, 0}, {0, 1, 0}, {0, 0, 1});
    assert(flat.depth == .25);
    Trace parallel{{.01, -2, 0}, {0, 4, 0}};
    parallel.triangle({0, -1, 0}, {0, 1, 0}, {0, 0, 1});
    assert(parallel.depth > 1);
}
#ifdef CHECK_GAME_MODULE
// Enter CScene::DetectFastCollisions after the broad phase with two synthetic
// candidates. A plain box at x=-.5 must beat the prop face at x=0 even though
// the prop's coarse box begins earlier. Also test an obstacle behind the gap.
void detect(const char *path, Memory m) {
    auto lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    const auto *module = get();
    assert(module && module->abi_version == STATICRECOMP_ABI_VERSION &&
           module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION &&
           module->cpu_state_size == sizeof(CPUState) && !std::strcmp(module->game_id, "GR8E69"));
    constexpr unsigned Scene = 0x803e6d90, Other = 0x80900000, Block = Other + 0x240,
                       Candidates = Other + 0x400, Results = Other + 0x500, End = 0x80412344;
    m.putWord(Other, 0x802e4920);
    m.putWord(Other + 0x13c, Block);
    m.putWord(Block, 0x802e95d0);
    m.put(Block + 4, .125f);
    m.put(Block + 8, 1);
    m.put(Block + 12, 1);
    for (unsigned axis : {0, 20, 40})
        m.put(Block + 16 + axis, 1);
    // Virtual calls and read-only constants used by box versus fiber.
    m.putWord(0x802e4920 + 0x94, 0x800a6304);
    m.putWord(0x802e4920 + 0x1c4, 0x80279394);
    m.putWord(0x802ea210 + 0x94, 0x8014ed78);
    m.putWord(0x802ea210 + 0x1c4, 0x8014d2d0);
    m.putWord(0x802e95d0 + 0x24, 0x801384b0);
    m.putWord(0x802e95d0 + 0x4c, 0x8013bacc);
    m.putWord(0x802e95d0 + 0x6c, 0x8013bb9c);
    m.putWord(0x802e9890 + 0x24, 0x801412f8);
    m.putWord(0x802e9890 + 0x2c, 0x80141358);
    for (unsigned table : {0x802e95d0u, 0x802e9890u}) {
        m.putWord(table + 0x94, 0x802798d8);
        m.putWord(table + 0x9c, 0x802798e4);
    }
    m.put(0x802a7e20, -1);
    m.put(0x802a7e24, 1);
    m.put(0x802a7e38, 1);
    m.put(0x802a8088, 1);
    m.put(0x802a808c, -3.402823466e38f);
    m.put(0x802a8090, 3.402823466e38f);
    m.put(0x802a8094, 1e-6f);
    m.put(0x802c4d48, .15f);
    m.put(Bullet + 0x170, -2);
    m.put(Bullet + 0x180, 2);
    m.put(Bullet + 0x190, 4);
    for (bool reversed : {false, true})
        for (bool first : {false, true})
            for (bool gap : {false, true})
                for (float x : {-.5f, 1.5f}) {
                    const bool blocked = gap || x < 0;
                    const float depth = blocked ? (x - .125f + 2) / 4 : .5f;
                    m.put(Block + 64, x);
                    m.put(Bullet + 0x178, gap ? .75f : 0);
                    m.put(Bullet + 0x188, gap ? .75f : 0);
                    m.put(Bullet + 0xb4, 3.402823466e38f);
                    for (unsigned i = 0; i < 2; ++i) {
                        const auto selected = i == unsigned(first) ? Object : Other;
                        const auto pair = Candidates + 16 * i;
                        m.putWord(pair, reversed ? Bullet : selected);
                        m.putWord(pair + 4, reversed ? selected : Bullet);
                        m.putWord(pair + 8, 0x01000000);
                    }
                    for (unsigned offset : {256, 280}) {
                        m.putWord(Scene + offset, Candidates);
                        m.putWord(Scene + offset + 8, 2);
                    }
                    m.putWord(Scene + 304, 0);
                    m.putWord(Scene + 312, Results);
                    m.putWord(0x80330b04, Contact);
                    m.putWord(0x80330b0c, 0);
                    for (unsigned i = 0; i < 4; ++i)
                        m.putWord(Contact + 48 * i, Contact + 48 * (i + 1));
                    CPUState cpu{};
                    cpu.ram = m.ram;
                    cpu.ram_size = 0x1800000;
                    cpu.msr = 0x2000;
                    cpu.gpr[1] = Stack;
                    cpu.gpr[28] = Scene;
                    cpu.fpr[31] = .5;
                    cpu.pc = cpu.lr = 0x8014a4c8;
                    m.putWord(Stack + 196, End);
                    hook::counters = {};
                    for (unsigned i = 0; i < 2000 && cpu.pc != End; ++i) {
                        if (hook::boundary(cpu.pc))
                            hook::intercept(cpu);
                        assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
                    }
                    assert(cpu.pc == End && cpu.gpr[3] == 1);
                    assert(hook::counters.checked == 1 && hook::counters.gaps == gap);
                    assert(m.word(Scene + 304) == 1 && m.word(Results) == (blocked ? Other : Object));
                    assert(m.number(Results + 12) == depth && m.number(Bullet + 0xb4) == depth);
                    assert(m.number(Results + 8) == .5f * depth);
                    assert(m.word(0x80330b0c) == 1); // guest freed all discarded contacts
                }
    dlclose(lib);
}
#endif
} // namespace

#ifdef CHECK_GAME_MODULE
int main(int argc, char **argv) {
#else
int main() {
#endif
    static_assert(hook::boundary(0x8013429c) && !enhanced::dispatch::routed(0x8013429c));
    static_assert(!hook::boundary(0x80134270));
    triangles();
    std::vector<unsigned char> ram(0x1800000);
    Memory m{ram.data()};
    enhanced::Session session;
    enhanced::play::session = &session;
    session.logical = 1;
    install(m);
    Guest cpu{};
    cpu.ram = m.ram;
    cpu.gpr[1] = Stack;
    cpu.gpr[21] = cpu.gpr[31] = Pair;
    cpu.gpr[28] = Box;
    cpu.gpr[30] = Bullet + 0x160;
    m.putWord(0x80330b00, Contact);
    m.putWord(0x80330b08, 300);
    m.putWord(Bullet, 0x802ea210);
    m.putWord(Stack + 60, 0x8014a5e8);
    m.putWord(0x803e7568, Factory);
    m.putWord(Factory + 0x20, 64);
    m.putWord(Factory + 0x2c, 448);
    m.putWord(Factory + 0x30, Bullet - 16);
    m.putWord(Bullet - 16, Factory + 0x20);
    m.putWord(Bullet - 12, Bullet + 0x38);
    m.putWord(Bullet - 8, 37);
    m.putWord(Bullet + 0x38, Bullet - 16);
    m.putWord(Bullet + 0x44, 1);
    m.putWord(Bullet + 0x160, 0x802e9890);
    m.putWord(Pair, Object);
    m.putWord(Pair + 4, Bullet);
    m.put(Pair + 8, .5f);
    m.putWord(Pair + 16, 0x80000000);
    m.putWord(Pair + 28, Contact);
    m.putWord(Pair + 32, 1);
    m.putWord(Contact + 36, 0);
    m.putWord(Contact + 40, 17);

    // Recreate a box hit on the interval [a,b] at a height inside its bounds.
    auto fire = [&](float a, float b, float z, float depth) {
        m.put(Bullet + 0x170, a);
        m.put(Bullet + 0x180, b);
        m.put(Bullet + 0x178, z);
        m.put(Bullet + 0x188, z);
        m.put(Pair + 12, depth);
        m.putWord(Pair + 24, 2);
        m.put(Contact, a < b ? -1 : 1);
        m.put(Contact + 16, a + (b - a) * depth);
        m.put(Contact + 24, z);
        const auto count = m.word(Pair + 32), ptr = m.word(Pair + 28), feature = m.word(Contact + 36);
        cpu.gpr[3] = 2;
        assert(!hook::intercept(cpu));
        assert(cpu.pc == 0x8013429c && m.number(Pair + 8) == .5f);
        assert(m.word(Pair + 28) == ptr && m.word(Pair + 32) == count);
        assert(m.word(Contact + 36) == feature && m.word(Contact + 40) == 17);
        assert(m.word(Pair + 24) == cpu.gpr[3]);
        return cpu.gpr[3];
    };

    // The first ray crosses the diagonal shared by both triangles. The box
    // used to win over a different obstacle at .375, the mesh does not.
    assert(fire(-2, 2, 0, .25f) == 2 && m.number(Pair + 12) == .5f);
    assert(m.number(Contact + 16) == 0 && m.number(Contact) == -1);
    assert(fire(-2, 2, .75f, .25f) == 1);
    std::swap(cpu.gpr[28], cpu.gpr[30]);
    assert(fire(2, -2, .5f, .25f) == 2 && m.number(Contact) == 1);
    assert(fire(2, -2, .501f, .25f) == 1);

    // Split a flight at an empty point inside the box. The second segment
    // must still find the surface, including a hit at the far endpoint.
    assert(fire(-2, -.5f, 0, 2.f / 3) == 1);
    assert(fire(-.5f, 0, 0, 0) == 2 && m.number(Pair + 12) == 1);
    assert(fire(0, 1, 0, 0) == 2 && m.number(Pair + 12) == 0);
    assert(hook::counters.checked == 7 && hook::counters.gaps == 3 && hook::counters.hits == 4);

    auto unchanged = [&] {
        assert(fire(-2, 2, .75f, .25f) == 2 && m.number(Pair + 12) == .25f);
        assert(m.number(Contact + 16) == -1);
    };
    auto guard = [&](unsigned address, unsigned value) {
        const auto saved = m.word(address);
        m.putWord(address, value);
        unchanged();
        m.putWord(address, saved);
    };
    // Mounted fire uses a second projectile pool. Never treat a stale
    // allocation, a thrown weapon or an ID from the other pool as a bullet.
    guard(Bullet + 0x40, 3);
    m.putWord(Factory + 0x60, 64);
    m.putWord(Factory + 0x6c, 448);
    m.putWord(Factory + 0x70, Bullet - 16);
    m.putWord(Bullet - 16, Factory + 0x60);
    unchanged();
    m.putWord(Bullet + 0x40, 3);
    assert(fire(-2, 2, .75f, .25f) == 1);
    assert(fire(-2, 2, 0, .25f) == 2 && m.number(Pair + 12) == .5f);
    guard(Bullet + 0x44, 0);
    guard(Bullet - 8, 0);
    guard(Factory + 0x60, 65);
    guard(Bullet - 16, Factory + 0x20);
    m.putWord(Bullet + 0x40, 0);
    m.putWord(Bullet - 16, Factory + 0x20);
    guard(Stack + 60, 0x8014ab00); // movement path
    guard(Pair + 16, 0);           // non-fiber
    guard(Pair + 28, Contact + 4);
    guard(Pair + 28, 0x80710000);
    guard(Pair + 32, 2);
    guard(0x80330b08, 0);
    guard(Contact + 36, 1);
    guard(Contact + 44, Contact);
    guard(Bullet - 8, 0);          // freed pool slot
    guard(Bullet + 0xe0, Object);  // preserve self-penetration handling
    guard(0x802c1b30, 1);
    guard(0x802c1b2c, 1);
    guard(List + 12, 1);           // malformed data after the valid strip
    guard(Object + 0x218, 0);
    guard(Class + 8, 0);           // script changed
    guard(Name, 0);
    cpu.lr = 0;
    unchanged();
    cpu.lr = cpu.pc;
    cpu.exception = 1;
    unchanged();
    cpu.exception = 0;
    hook::enabled = false;
    unchanged();
    hook::enabled = true;
    enhanced::play::session = nullptr; // Classic
    unchanged();
#ifdef CHECK_GAME_MODULE
    assert(argc == 2);
    enhanced::play::session = &session;
    detect(argv[1], m);
    enhanced::play::session = nullptr;
#endif
}
