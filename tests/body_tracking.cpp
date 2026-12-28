// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/FrozenPose.hpp"
#include "../runtime/BodyTracking.hpp"
#include "../runtime/Dispatch.hpp"
#include "../runtime/Eagl.hpp"
#include "FallenFixture.hpp"
#include <cassert>
#include <string_view>
#include <vector>

// Exercise the real JIT callback against a recording scene, without Metal.
namespace enhanced::eagl {
struct Scene { unsigned calls = 0, pc = 0, lr = 0, node = 0; };
void bodyEvent(Scene &s, unsigned pc, unsigned lr, unsigned node) {
    s = {s.calls + 1, pc, lr, node};
}
struct Remains : Scene {};
void bodyEvent(Remains &r, unsigned pc, unsigned lr, unsigned node) {
    bodyEvent(static_cast<Scene &>(r), pc, lr, node);
}
} // namespace enhanced::eagl

namespace {
using namespace fallen_fixture;

void pose() {
    using namespace enhanced::eagl;
    const Matrix eye{0,-1,0,5, 1,0,0,-2, 0,0,1,-1};
    const Matrix moved{0,0,1,1, 0,1,0,-1, -1,0,0,2};
    const Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0};
    assert(frozen::compose(frozen::inverse(eye), eye) == identity);
    Skeleton world{};
    world.rows[0] = {2,0,0,3, 0,1,0,4, 0,0,.5f,-10};
    world.rows[1] = world.rows[2] = identity;
    world.directions[0] = {1,0,0,7};
    world.ambient = {1,2,3,4};
    auto screen = world;
    frozen::transform(screen, eye, 2);
    assert((screen.rows[0] == Matrix{0,-1,0,1, 2,0,0,1, 0,0,.5f,-11}));
    assert(screen.rows[1] == eye && screen.rows[2] == identity);
    assert((screen.directions[0] == enhanced::skin::Row{0,1,0,7}));
    assert(screen.ambient == world.ambient);
    frozen::transform(screen, frozen::inverse(eye), 2);
    assert(frozen::settled(screen, world, 2) && screen.directions[0] == world.directions[0]);
    frozen::transform(screen, moved, 2);
    assert((screen.rows[0] == Matrix{0,0,.5f,-9, 0,1,0,3, -2,0,0,-1}));
    assert(!frozen::settled(screen, world, 2));

    auto other = world;
    other.rows[1][11] += .01f;
    assert(frozen::settled(world, other, 2));
    other.rows[1][11] += .03f;
    assert(!frozen::settled(world, other, 2) && frozen::settled(world, other, 1));
    for (float bad : {NAN, INFINITY, -INFINITY}) {
        other.rows[1][11] = bad;
        assert(!frozen::settled(world, other, 2) && !frozen::settled(other, other, 2));
    }
    assert(!frozen::settled(world, world, 0));
    assert(!frozen::settled(world, world, enhanced::skin::Slots + 1));
    frozen::transform(world, eye, enhanced::skin::Slots + 1);
    assert(world.rows[1] == identity);

    const Projection lens{1.5f,0,2,0,1,0};
    assert(frozen::inspect(identity, lens, 0, 0, -10).visible);
    assert(frozen::inspect(identity, lens, 7, 0, -10).visible); // bounds enter the frustum
    assert(!frozen::inspect(identity, lens, 15, 0, -10).visible);
    assert(!frozen::inspect(identity, lens, 0, -12, -10).visible);
    assert(!frozen::inspect(identity, lens, 0, 0, 10).visible);
    assert(!frozen::inspect(identity, lens, NAN, 0, -10).visible);
    assert(frozen::inspect(moved, lens, 15, 0, -1).visible); // camera turns to face it
    assert(frozen::inspect(identity, {1,.5f,1,0,1,0}, 30, 0, -20).visible);
}

void selection() {
    using namespace enhanced::eagl;
    using namespace frozen;
    static_assert(Capacity == 32 && DrawLimit == 16);
    const Matrix eye{1,0,0,0, 0,1,0,0, 0,0,1,0};
    const Matrix back{-1,0,0,0, 0,1,0,0, 0,0,-1,0};
    const Projection lens{1.5f,0,2,0,1,0};
    assert(validLens(lens) && !validLens({}) && !validLens({1,0,1,NAN,0,0}));
    Sights stored{};
    assert(nearest(stored).none());
    for (unsigned i = 0; i < Capacity; ++i) {
        stored[i] = inspect(eye, lens, 0, 0, -float(50 - i));
        const auto mask = nearest(stored);
        assert(mask.count() == std::min(i + 1, DrawLimit) && mask[i]);
        if (i >= DrawLimit)
            assert(!mask[i - DrawLimit]);
    }
    // Sideways distance matters too. Equal distances preserve admission order.
    stored.fill(inspect(eye, lens, 0, 0, -10));
    assert(nearest(stored).to_ulong() == 0xffff);
    stored[0] = inspect(eye, lens, 6, 0, -9);
    assert(stored[0].visible && nearest(stored).to_ulong() == 0x1fffe);
    for (auto view : {eye, back, eye}) {
        for (unsigned i = 0; i < Capacity; ++i)
            stored[i] = inspect(view, lens, 0, 0, i < 16 ? -20 : 20);
        assert(nearest(stored).to_ulong() == (view == eye ? 0xffffUL : 0xffff0000UL));
    }
}

void replacement() {
    using namespace enhanced::eagl::frozen;
    Sights stored;
    stored.fill({50, true});
    const Sight next{4, true};
    // Even a visible copy outside the nearest 16 is protected.
    assert(victim(stored, next) == Capacity);
    stored[1] = {6, false};
    stored[17] = {30, false};
    stored[23] = {32, false};
    assert(victim(stored, next) == 17);
    assert(victim(stored, {40, false}) == Capacity);
    stored[17].visible = true;
    assert(victim(stored, next) == 23);
    stored[23].visible = true;
    assert(victim(stored, next) == 1);
}

void hooks() {
    using namespace enhanced::eagl;
    struct System {
        unsigned gpr[32]{}, spr[9]{}, m_enable_dcache = 0, Exceptions = 0;
        System &GetPPCState() { return *this; }
    } system;
    for (unsigned i = 0; i < 32; ++i)
        system.gpr[i] = Actor + i;
    auto &c = localCache();
    c = std::make_unique<Cache>();
    c->scene = std::make_shared<Scene>();
    auto &s = *c->scene;
    for (auto stage : {Cache::Live::Off, Cache::Live::Checking, Cache::Live::Retiring}) {
        c->live.stage = stage;
        captureBody(&system, BodyUnlink);
        assert(!s.calls);
    }
    c->live.stage = Cache::Live::Playing;
    for (auto pc : {BodyRemove, BodyVolume, BodyDestroy})
        captureBody(&system, pc); // unrelated caller
    system.Exceptions = 1;
    captureBody(&system, BodyUnlink);
    system.Exceptions = 0;
    assert(!s.calls);
    auto event = [&](unsigned pc, unsigned lr, unsigned reg) {
        assert(bodyBoundary(pc) && enhanced::dispatch::routed(pc));
        const auto before = s.calls;
        system.spr[8] = lr;
        captureBody(&system, pc);
        assert(s.calls == before + 1 && s.pc == pc && s.lr == lr && s.node == Actor + reg);
    };
    event(0x80146e9c, 0x800a55f0, 4);
    event(0x80146e9c, 0x8012af6c, 4);
    event(0x801473d8, 0, 28);
    event(0x80072954, 0x800c5c60, 3);
    event(0x80072954, 0x800c571c, 3);
    event(0x80072954, 0x800c4d9c, 3);
    event(0x80070774, 0x800c5e28, 3);
    c->live.stage = Cache::Live::Retiring;
    auto parked = c->pausedBodies.kept = std::make_shared<Remains>();
    system.spr[8] = 0x800c571c;
    captureBody(&system, BodyVolume);
    assert(parked->calls == 1 && parked->pc == BodyVolume && parked->node == Actor + 3);
    c.reset();
}

void lifecycle() {
    {
        Fixture native;
        native.step();
        native.death();
        for (unsigned i = 0; i < 12; ++i) {
            native.tracker.begin(native.m, ++native.tick, true);
            assert(!native.tracker.capture(Actor));
        }
        native.tracker.begin(native.m, ++native.tick, true);
        assert(native.tracker.capture(Actor));
        assert(native.tracker.stats.settled == 1);
    }
    Fixture f;
    auto &t = f.tracker;
    f.step();
    t.mark(Actor);
    assert(!t.capture(Actor));
    f.death();
    f.step();
    for (unsigned i = 0; i < 10; ++i)
        t.begin(f.m, f.tick);
    assert(!t.capture(Actor));
    f.step(5);
    f.m.put(Actor + 0x100, 1.23f); // root over a ledge, but feet touch
    f.step();
    assert(!t.capture(Actor));
    f.step(6);
    auto snapshot = f.ram;
    auto k = t.capture(Actor);
    assert(k && k.x == 1.23f && k.serial == 72);
    assert(!t.capture(Actor + 4) && !t.capture(0xffffffff));
    assert(t.capture(Actor) == k && t.stats.captures == 1);
    t.mark(Actor);
    t.mark(Actor);
    f.step();
    assert(t.state(k) == State::Pending && t.stats.marks == 1);
    assert(snapshot == f.ram);
    f.m.putWord(Record + 8, 0); // released before the deferred unlink
    snapshot = f.ram;
    f.step();
    assert(t.state(k) == State::Pending && !t.capture(Actor));
    t.unlink(Actor);
    t.unlink(Actor);
    assert(t.state(k) == State::Frozen && t.stats.handoffs == 1);
    assert(snapshot == f.ram);
    f.m.putWord(Record + 8, 73);
    f.m.putWord(AI + 0x618, 0);
    auto newer = f.pending();
    assert(newer != k && t.state(k) == State::Frozen);
    t.mark(Actor);
    t.unlink(Actor);
    f.step(10);
    assert(!t.capture(Actor) && t.state(newer) == State::Frozen);
    f.m.putWord(AI + 0x618, 0); // same allocation revived by a script
    f.step();
    assert(t.state(k) == State::Frozen && t.state(newer) == State::Invalid);
    t.evict(Area);
    assert(t.state(k) == State::Invalid);
}

void guards() {
    for (const bool complete : {false, true}) {
        Fixture f;
        auto &t = f.tracker;
        const auto k = f.pending();
        if (complete) {
            t.mark(Actor);
            t.unlink(Actor);
        }
        t.abandon(k);
        t.mark(Actor);
        t.unlink(Actor);
        assert(t.state(k) == State::Invalid && !t.capture(Actor));
    }
    for (auto address : {Record, Record + 4, Record + 8, Actor + 0x3c, Actor + 0x120,
                         Actor + 0x15a8, AI + 8, AI + 12, AI + 0x598, AI + 0x618, Actor + 0x124}) {
        Fixture f;
        f.death();
        f.m.putWord(address, 0);
        f.step(8);
        assert(!f.tracker.capture(Actor));
    }
    for (auto address : {AI + 0xb0, AI + 0x730, Actor + 0x228, Actor + 0x238,
                         Actor + 0x23c, Actor + 0x10f0}) {
        Fixture f;
        f.death();
        f.m.put(address, 1.f);
        f.step(8);
        assert(!f.tracker.capture(Actor));
    }
    for (auto address : {AI + 0x618, AI + 0x730, Actor + 0x100, Record + 8, Actor + 0x15a8}) {
        Fixture f;
        const auto k = f.pending();
        f.tracker.mark(Actor);
        f.m.put(address, 4.f); // revival, teleport, slot reuse or malformed AI pointer
        f.step();
        f.tracker.unlink(Actor);
        assert(f.tracker.state(k) == State::Invalid);
    }
    Fixture f;
    f.death(); // already dead on state load, still needs a real handoff
    f.step(7);
    auto k = f.tracker.capture(Actor);
    assert(k);
    f.tracker.unlink(Actor); // no matching destruction mark
    assert(f.tracker.state(k) == State::Invalid);
}

void streaming() {
    Fixture f;
    auto &t = f.tracker;
    auto k = f.pending();
    t.mark(Actor);
    t.unlink(Actor);
    f.m.putWord(Area + 0xb8, 1); // pending eviction is only a request
    f.step();
    assert(t.state(k) == State::Frozen);
    t.insert(Area); // even an identical index/address is a new generation
    assert(t.state(k) == State::Invalid);
    t.reset();
    auto second = f.pending();
    assert(k != second && t.state(k) == State::Invalid);
    f.m.putWord(Area + 0xb4, 0);
    f.step();
    assert(t.state(second) == State::Invalid);
    f.m.putWord(Area + 0xb4, 1);
    t.reset();
    k = f.pending();
    t.begin(f.m, 1); // rewind
    assert(t.state(k) == State::Invalid);
    k = f.pending();
    f.m.putWord(0x803e6da8, 0);
    f.step();
    assert(t.state(k) == State::Invalid && !t.capture(Actor));
}

void support() {
    for (auto address : {Group + 16, Leaf + 64, Leaf + 68, Tris, Db + 44, Materials + 52,
                         Link, Head + 4, World + 0x50, Factory, Factory + 12, Factory + 16}) {
        Fixture f;
        f.death();
        f.m.putWord(address, 0x7ffffffc);
        f.step(7);
        assert(!f.tracker.capture(Actor));
    }
    for (unsigned type : {0u, 1u, 2u, 3u, 4u, 5u}) {
        Fixture f;
        f.death();
        if (type == 0) {
            f.m.putWord(Materials + 116, 0x20007); // pass through
        } else if (type == 1) {
            f.m.putWord(Materials + 116, 4); // different contact material
        } else if (type == 2) {
            f.m.put(Actor + 0x108, 1.5f); // unsupported height
        } else if (type == 3) {
            f.m.putWord(Leaf, 1);
            f.m.putWord(Leaf + 4, Leaf); // cyclic BSP
        } else if (type == 4) {
            f.m.putWord(Actor + 0x2c0, 40u << 16); // no surface
        } else {
            constexpr unsigned other = World + 0x1000, link2 = Link + 16;
            std::memcpy(f.m.ram + (other - 0x80000000), f.m.ram + (Area - 0x80000000), 0xbc);
            f.m.putWord(other + 0xa0, 6);
            f.m.putWord(World + 0x50, 2);
            f.m.putWord(Head, link2);
            f.m.putWord(Link + 4, link2);
            f.m.putWord(link2, Link);
            f.m.putWord(link2 + 4, Head);
            f.m.putWord(link2 + 8, other); // both compartments claim the same floor
        }
        f.step(7);
        assert(!f.tracker.capture(Actor));
        assert(!f.tracker.capture(Actor) && f.tracker.stats.missedArea == 1);
    }
}
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    const std::string_view test = argv[1];
    if (test == "pose") pose();
    else if (test == "selection") selection();
    else if (test == "replacement") replacement();
    else if (test == "hooks") hooks();
    else if (test == "lifecycle") lifecycle();
    else if (test == "guards") guards();
    else if (test == "streaming") streaming();
    else if (test == "support") support();
    else return 1;
}
