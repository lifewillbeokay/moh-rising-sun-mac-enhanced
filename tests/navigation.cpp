// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Dispatch.hpp"
#include "../runtime/Navigation.hpp"
#include <cassert>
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
    auto run = [&](CPUState &cpu, Address until) {
        for (int n = 0; n < 64 && cpu.pc != until; ++n) {
            if (cpu.pc == 0x80270538) {
                cpu.fpr[1] = std::sqrt(cpu.fpr[1]);
                cpu.pc = cpu.lr;
            } else if (!boundary(cpu.pc) || !intercept(cpu)) {
                assert(module->dispatch(&cpu, cpu.pc));
                assert(!cpu.exception);
            }
        }
        assert(cpu.pc == until && cpu.lr == until);
    };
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
    dlclose(lib);
}
#endif
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    std::string_view test(argv[1]);
    if (test == "retreat")
        retreat();
    else if (test == "recovery")
        recovery();
    else if (test == "obstacle")
        obstacle();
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
