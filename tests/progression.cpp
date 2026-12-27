// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Progression.hpp"
#include "../runtime/Dispatch.hpp"
#include <cassert>
#include <string_view>
#include <vector>
#ifdef CHECK_GAME_MODULE
#include "StaticRecompABI.h"
#include <dlfcn.h>
#endif

using namespace enhanced;
using namespace enhanced::progression;
namespace {
constexpr Address Stack = 0x81700000, Player = 0x81100000, Profile = 0x80400000;
constexpr Address Goal = 0x80600000, Left = 0x80602000, Right = 0x80604000;
constexpr Address Buddy = 0x80606000, Sensor = 0x80608000, Door = 0x8060a000;
constexpr Address Node = 0x80a00000, Reg = 0x80b00000;
#ifdef CHECK_GAME_MODULE
using Guest = CPUState;
#else
struct Guest {
    Address pc{}, lr{}, gpr[32]{};
    double fpr[32]{};
    unsigned char *ram{};
    unsigned ram_size{}, exception{};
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
        counters = {};
        cpu.ram = ram.data();
        cpu.ram_size = ram.size();
        cpu.gpr[1] = Stack;
        m.putWord(0x802c1b3c, 1);
        m.putWord(0x803e6d98, Player);
        m.putWord(0x802f80c8, Profile);
        m.putWord(Profile + 0x31664, 0x01020000);
        m.putWord(TriggerCount, 1361);
    }
    ~Fixture() { play::session = nullptr; }

    void string(Address p, const char *s) { std::strcpy(reinterpret_cast<char *>(ram.data() + p - 0x80000000), s); }
    Address prop(TriggerRef ref) {
        const auto p = 0x80c00000 + 16 * (ref.address - Triggers);
        m.putWord(ref.address, 0x40000000);
        m.putWord(ref.address + 8, p);
        m.putWord(p, p + 109);
        string(p + 109, ref.name);
        return p;
    }
    void set(Address obj, unsigned s) { m.putWord(obj + 0x11c, s << 16); }
    void actor(Address obj, TriggerRef ref, const char *type, unsigned s, bool spawn = false) {
        prop(ref);
        m.putWord(ref.address + 4, obj);
        m.putWord(obj, obj + 0x80);
        string(obj + 0x88, type);
        m.putWord(obj + 4, obj + 0x100);
        m.putWord(obj + 8, ref.address);
        m.putWord(obj + 36, obj / 48);
        m.putWord(obj + 0x108, obj + 0x200);
        set(obj, s);
        if (spawn) {
            actor(obj + 0x800, ref, obj == Buddy ? "StartHierObjOnInitialize" : "StartByIdObject", 4);
            m.putWord(obj + 0xa24, obj);
        }
    }
    void listen(Address obj, unsigned id, unsigned s) {
        m.putWord(obj + 0x118, obj + 0x300);
        m.putWord(obj + 0x300, obj + 0x340);
        m.putWord(obj + 0x30c, 0x10000 | s);
        m.putWord(obj + 0x344, s);
        m.putWord(obj + 0x348, obj + 0x380);
        m.putWord(obj + 0x388, id << 16);
    }
    void square() {
        actor(Goal, Square, "Objective_OnGroupDeath", 1);
        m.putWord(Goal + 0x200, Goal);
        m.putWord(Goal + 0x204, 7);
        for (auto e : Enemies)
            prop(e);
    }
    bool message(Address obj, unsigned id, TriggerRef source) {
        cpu.pc = cpu.lr = Deliver;
        cpu.gpr[29] = Reg;
        cpu.gpr[30] = obj;
        cpu.gpr[25] = source.address;
        cpu.gpr[3] = obj + 0x100;
        m.putWord(Reg + 8, Reg + 64);
        m.putWord(Reg + 72, id << 16);
        return intercept(cpu);
    }
    void frame() {
        cpu.pc = Process;
        cpu.lr = 0x800f8a68;
        cpu.gpr[3] = 1024;
        assert(!intercept(cpu));
    }
    void tank(unsigned s) {
        actor(Buddy, Tank, "TankVehicle", s, true);
        m.putWord(Buddy + 32, Buddy + 0x400);
        m.putWord(Buddy + 0x400, 0x802e82b0);
        m.putWord(Buddy + 0x4f8, Node);
        m.putWord(Node, 0x802e58b0);
        m.putWord(Node + 0x140, Buddy);
        m.putWord(Node + 0x12c, 2);
        m.putWord(Buddy + 0x114, Buddy + 0x500);
        m.putWord(Buddy + 0x194, Buddy + 0x570);
        m.putWord(Buddy + 0x204, Buddy + 0x414);
        m.putWord(Buddy + 0x418, Buddy);
        m.putWord(Buddy + 0x428, 1);
        listen(Buddy, 374, 7);
    }
    void contact(float side) {
        cpu.pc = cpu.lr = PathContact;
        cpu.gpr[27] = Reg;
        cpu.gpr[28] = Node;
        cpu.gpr[29] = Player;
        cpu.fpr[1] = 0.03;
        m.putWord(Reg + 28, Reg + 64);
        m.put(Stack + 0x18, 0);
        m.put(Stack + 0x1c, side);
        m.put(Stack + 0x28, 0);
        m.put(Stack + 0x2c, -1);
        m.put(Stack + 0x38, 0.0299f);
        m.put(Stack + 0x3c, 0.0025f);
    }
    void kitchenDoor(unsigned index, unsigned s) {
        m.putWord(Profile + 0x31664, 0x01050000);
        m.putWord(TriggerCount, 1688);
        actor(Door, Kitchen[index], "Door", s, true);
        const auto p = prop(Kitchen[index]);
        m.put(p + 12, index ? 1 : 0);
        m.put(p + 16, index ? 0 : 1);
        m.put(p + 24, index ? 0 : -1);
        m.put(p + 28, index ? 1 : 0);
        m.put(p + 44, 1);
        m.put(p + 48, 42);
        m.put(Door + 0x200, -5);
        m.put(Door + 0x204, -90);
        m.putWord(Door + 0x208, s);
        m.putWord(Node + 0x140, Door);
        m.putWord(Node + 0x218, 0xa8000000);
        m.put(Node + 0x1ec, 6);
        m.putWord(Mode, 2);
        cpu.pc = MatrixDelta;
        cpu.lr = AfterDelta;
        cpu.gpr[3] = 0x802f80c8;
        cpu.gpr[4] = Stack + 8;
        cpu.gpr[5] = cpu.gpr[29] = Node + 0x50;
        cpu.gpr[31] = Node;
    }
};

void fire() {
    Fixture f;
    auto m = f.m;
    auto &cpu = f.cpu;
    assert(boundary(Send) && !dispatch::routed(Send));
    m.putWord(Profile + 0x31664, 0x01010000);
    m.putWord(TriggerCount, 1103);
    Address actor = Node;
    for (auto ref : {CookStart, HandOff, ClearFirst, DisableDamage, ClearSecond, CookDone}) {
        f.actor(actor, ref, "Action_Message", 1);
        actor += 0x1000;
    }
    f.actor(Left, Fires[0], "FireTrigger", 0, true);
    f.actor(Right, Fires[1], "FireTrigger", 0, true);
    f.actor(Sensor, Damage, "DirectDamageTrigger", 0);
    auto listen = [&](Address obj, unsigned index, unsigned id, unsigned active) {
        f.listen(obj, id, 1);
        const auto thread = obj + 0x100 + 32 * index;
        m.putWord(obj + 0x118, 0);
        m.putWord(thread + 24, obj + 0x300);
        m.putWord(thread + 28, active << 16);
        m.putWord(obj + 0x34c, index << 24);
    };
    listen(Left, 2, 43, 1);
    listen(Right, 2, 43, 1);
    listen(Sensor, 1, 52, 2);
    auto send = [&](TriggerRef ref, unsigned id) {
        cpu.pc = Send;
        cpu.lr = 0x800feac4;
        cpu.gpr[3] = id;
        cpu.gpr[4] = m.word(ref.address + 4);
        cpu.gpr[5] = ref.address;
        assert(!intercept(cpu));
    };
    auto check = [&](unsigned row, Address receiver, unsigned index, unsigned id) {
        const auto q = Queue + 36 * row;
        assert(m.word(q + 8) == receiver && m.word(q + 12) == receiver + 0x100 + 32 * index);
        assert(m.word(m.word(q + 28) + 8) >> 16 == id);
    };
    send(CookDone, 327);
    f.frame();
    assert(!m.word(Tail)); // missing handoff
    send(HandOff, 391);
    f.frame();
    assert(!m.word(Tail)); // wait for the cook's animation and timers
    send(ClearFirst, 43);
    m.putWord(Tail, 1);
    f.frame();
    assert(m.word(Tail) == 1); // stock pump still draining
    m.putWord(Head, 1);
    f.frame();
    assert(m.word(Tail) == 2);
    check(1, Left, 2, 43);
    m.putWord(Head, 2);
    f.frame();
    assert(m.word(Tail) == 2); // one repair per receipt
    m.putWord(Left + 0x15c, 3 << 16);
    send(ClearSecond, 43);
    const auto midSequence = f.ram;
    m.putWord(Mode, 2);
    f.frame();
    m.putWord(Mode, 0);
    fireEnabled = false;
    f.frame();
    fireEnabled = true;
    assert(m.word(Tail) == 2);
    f.frame();
    check(2, Right, 2, 43);
    check(3, Sensor, 1, 52);
    assert(m.word(Tail) == 4 && counters.hazards == 3);
    std::copy(midSequence.begin(), midSequence.end(), f.ram.begin());
    m.putWord(Right + 0x34c, 0); // wrong thread, wait for registration
    m.putWord(Sensor + 0x13c, 1 << 16);
    f.frame();
    assert(m.word(Tail) == 2);
    m.putWord(Right + 0x34c, 2 << 24);
    f.frame();
    check(2, Right, 2, 43);
    assert(m.word(Tail) == 3);
    m.putWord(Head, 3);
    m.putWord(Right + 0x15c, 3 << 16);
    send(CookDone, 327);
    f.frame();
    assert(m.word(Tail) == 3); // a finished sequence stays finished
    m.putWord(Right + 0x15c, 1 << 16);
    send(CookStart, 390);
    send(ClearSecond, 43);
    f.frame();
    assert(m.word(Tail) == 3);
    send(HandOff, 391);
    send(ClearSecond, 43);
    m.putWord(action(m, HandOff) + 36, 123);
    f.frame();
    assert(m.word(Tail) == 3); // recycled owner
}

void gates() {
    Fixture f;
    auto m = f.m;
    f.square();
    f.actor(Left, Gates[0], "Door", 2, true);
    f.listen(Left, 32, 2);
    auto use = [&] {
        f.cpu.pc = Trigger;
        f.cpu.gpr[3] = Left;
        f.cpu.gpr[4] = 264;
        assert(!intercept(f.cpu));
        return f.session.gateHint.exchange(false);
    };
    assert(use());
    for (unsigned i = 0; i < 7; ++i) {
        f.frame();
        assert(!m.word(Tail));
        assert(!f.message(Goal, 28, Enemies[i]));
        assert(f.message(Goal, 392, Enemies[i]) && f.cpu.pc == HandlerReturn);
        m.putWord(Goal + 0x204, 6 - i);
    }
    f.frame();
    assert(!m.word(Tail)); // still not in completed state
    f.set(Goal, 3);
    assert(!use());
    f.set(Left, 5);
    f.frame();
    assert(!m.word(Tail));
    f.actor(Right, Gates[1], "Door", 2, true);
    f.listen(Right, 32, 2);
    m.putWord(Head, 1023);
    f.frame();
    assert(counters.gates == 0); // a queued message still has priority
    m.putWord(Tail, 1023);
    f.frame();
    const auto row = Queue + 36 * 1023;
    assert(!m.word(Tail) && m.word(row) == Goal && m.word(row + 8) == Right);
    assert(m.word(row + 24) == m.word(Right + 36) && m.word(row + 28) == Right + 0x380);
    assert(m.word(row + 32) == 2 << 16 && counters.gates == 1 && counters.duplicates == 7);
    f.set(Right, 5);
    assert(!f.message(Right, 278, Square));
    f.set(Left, 2);
    f.set(Right, 2);
    m.putWord(Head, 0);
    f.frame();
    assert(!m.word(Tail)); // don't reopen an intentional relock
    f.set(Goal, 1);
    m.putWord(Goal + 0x204, 7);
    m.putWord(Goal + 36, 42);
    assert(!f.message(Goal, 28, Enemies[0])); // new object identity
    assert(!f.message(Goal, 52, Enemies[0]));
    gatesEnabled = false;
    assert(!f.message(Goal, 28, Enemies[0]));
}

void escort() {
    Fixture f;
    auto m = f.m;
    f.tank(9);
    f.actor(Sensor, Crossings[3], "VehiclePathCheckpoint", 1);
    m.putWord(f.prop(Crossings[3]) + 92, 5);
    m.putWord(Buddy + 0x218, 5);
    f.frame();
    assert(!m.word(Tail));
    f.set(Sensor, 2);
    m.putWord(Buddy + 0x218, 9);
    f.frame();
    assert(!m.word(Tail));
    m.putWord(Buddy + 0x218, 5);
    m.putWord(Buddy + 0x428, 0);
    f.frame();
    assert(!m.word(Tail));
    m.putWord(Buddy + 0x428, 1);
    f.set(Buddy, 8);
    f.frame();
    assert(!m.word(Tail));
    f.set(Buddy, 9);
    f.frame();
    f.frame();
    assert(m.word(Tail) == 1 && counters.resumes == 1);
    assert(m.word(Queue) == Sensor && m.word(Queue + 8) == Buddy);
    assert(m.word(Queue + 20) == 5 && m.word(Queue + 32) == 7 << 16);
    assert(m.word(m.word(Queue + 28) + 8) == 374 << 16);
}

void contact() {
    Fixture f;
    f.tank(8);
    auto m = f.m;
    f.contact(1.75f);
    assert(!intercept(f.cpu) && m.number(Stack + 0x2c) == 0);
    // The driver only needs the pointer at +28. The list link is at +44.
    // A zero-filled, truncated contact would otherwise look like a single contact.
    constexpr Address end = 0x81800000;
    f.contact(1.75f);
    m.putWord(Reg + 28, end - 44);
    assert(!intercept(f.cpu) && m.number(Stack + 0x2c) == -1);
    f.cpu.gpr[27] = end - 32;
    m.putWord(end - 4, Reg + 64);
    assert(!intercept(f.cpu) && m.number(Stack + 0x2c) == 0);
    f.contact(0.4f);
    assert(!intercept(f.cpu) && m.number(Stack + 0x2c) == -1);
    f.contact(1.75f);
    m.putWord(Reg + 64 + 44, Reg);
    assert(!intercept(f.cpu) && m.number(Stack + 0x2c) == -1);
    f.contact(0);
    m.put(Stack + 0x18, 1.75f);
    m.put(Stack + 0x28, -1);
    m.put(Stack + 0x2c, 0);
    assert(!intercept(f.cpu) && m.number(Stack + 0x28) == -1 && counters.grazes == 2);
    m.putWord(Stack + 20, 0x800f443c);
    for (bool moving : {false, true}) {
        f.cpu.pc = f.cpu.lr = ScriptEnd;
        f.cpu.gpr[1] = Stack;
        m.putWord(Buddy + 0x19c, (moving ? 2 : 1) << 16);
        m.put(Node + 0x230, moving ? 0.03f : 0);
        assert(intercept(f.cpu) && f.cpu.pc == Trigger && f.cpu.gpr[3] == Buddy);
        assert(f.cpu.gpr[4] == (moving ? 462u : 463u));
        assert(f.cpu.lr == 0x800f443c && f.cpu.gpr[1] == Stack + 16);
    }
    assert(counters.tracks == 2);
}

void doors() {
    Fixture f;
    auto m = f.m;
    f.kitchenDoor(1, 5);
    m.put(Node + 0x54, -1); // already open on the fresh level
    assert(!intercept(f.cpu));
    assert(m.number(Node + 0x50) == 1 && m.number(Node + 0x54) == 0 && m.number(Node + 0x80) == 42);
    f.cpu.pc = AfterDelta; // unchanged elements must come from the authored closed pose
    assert(intercept(f.cpu) && f.cpu.pc == Trigger);
    assert(f.cpu.gpr[3] == Door && f.cpu.gpr[4] == 41 && f.cpu.gpr[5] == 3);
    assert(f.cpu.gpr[6] == Door + 0x800 && f.cpu.gpr[7] == 1);
    assert(m.word(Node + 0x218) == 0x88000000 && !m.word(Node + 0x1ec));
    f.cpu.pc = AfterDelta;
    assert(!intercept(f.cpu)); // no recursive initialization
    for (float angle : {0.2f, 1.3f}) {
        f.kitchenDoor(0, 4);
        assert(!intercept(f.cpu));
        m.put(Node + 0x50, std::sin(angle));
        m.put(Node + 0x54, std::cos(angle));
        f.cpu.pc = AfterDelta;
        assert(intercept(f.cpu));
        assert(f.cpu.gpr[5] == (angle > 1 ? 5u : 3u));
        const auto det = m.number(Node + 0x50) * m.number(Node + 0x64) -
                         m.number(Node + 0x54) * m.number(Node + 0x60);
        assert(det == 1 && m.number(Node + 0x50) == (angle > 1 ? 1 : 0));
    }
    for (unsigned s : {2u, 7u}) {
        f.kitchenDoor(1, s);
        m.put(Node + 0x54, -1);
        assert(!intercept(f.cpu) && m.number(Node + 0x54) == -1);
    }
    f.kitchenDoor(1, 5);
    m.putWord(Mode, 1);
    assert(!intercept(f.cpu) && m.number(Node + 0x54) == -1);
    m.putWord(Mode, 2);
    doorsEnabled = false;
    assert(!intercept(f.cpu) && m.number(Node + 0x54) == -1);
    assert(counters.doors == 3);
}

struct InterrogationFixture : Fixture {
    static constexpr Address Info = Reg, Bullet = Reg + 0x2000, AI = Node + 0x2000;
    static constexpr Address Hash = Reg + 0x3000, Timer = Hash + 960, Handler = Reg + 0x5000;
    Address guard;
    explicit InterrogationFixture(unsigned index, unsigned scene = 0) : guard(index ? Left : Right) {
        m.putWord(Profile + 0x31664, 0x01050400);
        m.putWord(TriggerCount, 1688);
        actor(Goal, Interrogations[scene].trigger, "GagTrigger", 5);
        // The other encounter must stay armed even after this one ends.
        actor(Door, Interrogations[1 - scene].trigger, "GagTrigger", 5);
        m.putWord(Door + 40, 1);
        actor(guard, Interrogations[scene].guards[index], "NPC", 13, true);
        actor(Sensor, PlayerStart, "Player", 1);
        m.putWord(Goal + 40, 1);
        m.putWord(guard + 40, 1);
        m.putWord(guard + 0x13c, 112 << 16);
        m.putWord(Node + 0x15a8, AI);
        m.putWord(AI + 8, Node);
        m.putWord(AI + 12, guard);
        m.putWord(AI + 0x598, 0x02040000);
        m.put(AI + 0x730, 17);
        m.putWord(Bullet + 0x44, 1);
        m.putWord(Bullet + 0xe0, Player);
        m.putWord(Stack + 28, Player);
        m.putWord(Stack + 32, Node);
        m.putWord(Stack + 40, Info);
        m.putWord(Stack + 44, Bullet);
        m.putWord(Stack + 60, 0x800bf190);
        m.putWord(0x80326d00, 9);
        m.putWord(0x80326d04, 10);
        m.putWord(0x80326d08, 128);
        m.putWord(0x80326d0c, 1);
        m.putWord(0x80326d10, 1284);
        m.putWord(0x80326d14, Info);
        m.putWord(0x80326d48, Hash);
        m.putWord(0x80326d4c, Timer);
        m.putWord(0x80326d50, Timer);
        m.putWord(Info, Sensor);
        m.put(Info + 4, 10);
        m.putWord(Handler + 4, 0x00280103);
        dispatch(false);
    }
    void dispatch(bool second) {
        cpu.pc = 0x8011d640;
        cpu.lr = 0x800f6ec0;
        cpu.gpr[3] = guard;
        cpu.gpr[4] = guard + (second ? 0x120 : 0x100);
        cpu.gpr[5] = second ? 0 : Handler;
        cpu.gpr[6] = second ? 0xffff : 13;
        cpu.gpr[7] = Info;
        cpu.gpr[9] = 40;
        cpu.gpr[27] = second ? 1 : 2;
    }
};

void interrogation(unsigned scene) {
    for (unsigned index : {0, 1}) {
        InterrogationFixture f(index, scene);
        auto &cpu = f.cpu;
        auto m = f.m;
        assert(intercept(cpu) && cpu.pc == 0x8011e034 && cpu.lr == 0x800f6ec0);
        assert(cpu.gpr[3] == 4 && cpu.gpr[4] == 40 && cpu.gpr[5] == f.guard);
        assert(cpu.gpr[6] == f.Info && cpu.gpr[7] == 2 && !counters.interruptions);
        // A reference taken by the ordinary queue or an unrelated timer
        // must never release the scene. Exercise the final bucket too.
        f.dispatch(true);
        m.putWord(f.Info + 32, 1);
        assert(!intercept(cpu));
        m.putWord(f.Hash + 119 * 8 + 4, f.Timer);
        m.putWord(f.Timer + 4, 40 << 16);
        m.putWord(f.Timer + 8, f.guard);
        m.putWord(f.Timer + 12, f.Info + 40);
        m.putWord(f.Timer + 16, 1);
        assert(!intercept(cpu));
        m.putWord(f.Timer + 12, f.Info);
        cpu.gpr[5] = f.Handler;
        assert(!intercept(cpu));
        cpu.gpr[5] = 0;
        assert(intercept(cpu) && cpu.pc == Trigger && cpu.lr == 0x800f6ec0);
        assert(cpu.gpr[3] == Goal && cpu.gpr[4] == 262 && !cpu.gpr[5]);
        assert(cpu.gpr[6] == Sensor && cpu.gpr[7] == 1 && counters.interruptions == 1);
        assert(m.number(f.AI + 0x730) == 17 && m.word(f.Info + 32) == 1 && state(m, Goal) == 5);
        f.set(Goal, 7); // normal approach event has run
        f.dispatch(true);
        assert(!intercept(cpu) && counters.interruptions == 1);
        f.dispatch(false);
        m.putWord(f.Info + 32, 0);
        assert(!intercept(cpu) && state(m, Door) == 5);
    }
}

void interrogationGuards() {
    InterrogationFixture f(0);
    auto &cpu = f.cpu;
    auto m = f.m;
    auto reject = [&](Address a, Address value) {
        const auto original = m.word(a);
        m.putWord(a, value);
        assert(!intercept(cpu) && cpu.pc == QueueEvent && cpu.gpr[7] == f.Info);
        m.putWord(a, original);
    };
    reject(Profile + 0x31664, 0x01040000);
    reject(0x802c1b2c, 1); // co-op
    reject(Mode, 2);
    reject(Goal + 0x11c, 7 << 16);
    reject(Goal + 40, 0);
    reject(f.guard + 0x11c, 34 << 16);
    reject(f.guard + 0x13c, 0);
    reject(f.guard + 8, PlayerStart.address);
    // A waiting POW also uses the NPC script. Even with a matching state
    // and a live factory it must never identify a guard encounter.
    f.actor(Left, {0x80326d8c, "SB_Ally_POW_Xtra172_Gag11_01"}, "NPC", 13, true);
    assert(!waitingInterrogation(m, Left));
    assert(!waitingInterrogation(m, 0x817ffffc));
    reject(Stack + 60, 0x800b310c); // other damage caller
    reject(Stack + 32, 0x817ffffc);
    reject(f.Bullet + 0xe0, Node);
    reject(f.Info, f.guard);
    reject(f.Info + 4, 0);
    reject(f.Info + 4, 0x7fc00000);
    reject(f.Info + 32, 1);
    reject(f.AI + 12, Sensor);
    reject(f.AI + 0x598, 0x01040000);
    reject(f.AI + 0x730, 0);
    reject(0x80326d48, 0x817ffffc);
    reject(0x80326d4c, f.Timer + 4);
    reject(0x80326d50, 0);
    reject(0x80326d50, f.Timer + 4);
    cpu.gpr[9] = 48; // sound alone
    assert(!intercept(cpu));
    cpu.gpr[9] = 40;
    interrogationEnabled = false;
    assert(!intercept(cpu));
    interrogationEnabled = true;
    assert(!counters.interruptions && intercept(cpu));
}

void guards() {
    for (auto pc : {Deliver, Trigger, Process, ScriptEnd, PathContact, MatrixDelta, AfterDelta, QueueEvent}) {
        assert(boundary(pc) && !dispatch::routed(pc));
        assert(dispatch::NeedsYieldCheck.at((pc - dispatch::FirstChunk) >> 12));
    }
    Fixture f;
    f.square();
    auto m = f.m;
    auto test = [&] {
        assert(!f.message(Goal, 28, Enemies[0]));
        assert(!m.word(Goal + 0x80 + 60));
    };
    f.session.logical = 0;
    test();
    f.session.logical = 3;
    m.putWord(0x802c1b3c, 2);
    test();
    m.putWord(0x802c1b3c, 1);
    m.putWord(0x802c1b30, 1);
    test();
    m.putWord(0x802c1b30, 0);
    f.cpu.exception = 1;
    test();
    f.cpu.exception = 0;
    m.putWord(Profile + 0x31664, 0x01030000);
    test();
    m.putWord(Profile + 0x31664, 0x01020000);
    m.putWord(Enemies[0].address + 8, 0xfffffff0);
    test();
    f.prop(Enemies[0]);
    m.putWord(Goal + 0x80 + 68, 1);
    test(); // occupied class tail
    m.putWord(Goal + 0x80 + 68, 0);
    play::session = nullptr;
    test();
}

#ifdef CHECK_GAME_MODULE
void translated(const char *path) {
    auto lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    const auto module = get();
    assert(module && module->abi_version == STATICRECOMP_ABI_VERSION);
    assert(module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION && module->cpu_state_size == sizeof(Guest));
    assert(!std::strcmp(module->game_id, "GR8E69"));
    Fixture f;
    auto &cpu = f.cpu;
    auto m = f.m;
    constexpr Address Stop = 0x800f443c;
    cpu.msr = 0x2000;
    cpu.downcount = 100000;
    cpu.gpr[13] = 0x80459220;
    cpu.gpr[2] = 0x80469220;
    f.square();
    assert(!f.message(Goal, 28, Enemies[0]));
    assert(f.message(Goal, 28, Enemies[0]));
    m.putWord(Stack + 0x2c, Stop);
    assert(module->dispatch(&cpu, cpu.pc));
    assert(cpu.pc == Stop && cpu.gpr[1] == Stack + 0x28 && !cpu.exception);

    // Compare the script-side weak reference with the original BSGO_Tank::GetSceneNode.
    f.tank(8);
    cpu.pc = 0x8012ba0c;
    cpu.lr = Stop;
    cpu.gpr[3] = Buddy + 0x400;
    assert(module->dispatch(&cpu, cpu.pc) && cpu.pc == Stop && !cpu.exception);
    assert(cpu.gpr[3] == Node && escortNode(m, Buddy) == cpu.gpr[3]);

    // Run the original path dot-product, collision exit and register restores.
    f.contact(1.75f);
    cpu.gpr[1] = Stack;
    cpu.fpr[30] = 0;
    cpu.fpr[31] = 1;
    m.putWord(Stack + 0xe4, Stop);
    m.putWord(Node + 0x988, 0x30000000);
    assert(!intercept(cpu) && counters.grazes == 1);
    for (int i = 0; i < 8 && cpu.pc != Stop; ++i)
        assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
    assert(cpu.pc == Stop && m.word(Node + 0x988) == 0x20000000);

    // The post-load return must still enter the stock quaternion/bounds path.
    cpu.gpr[1] = Stack;
    f.kitchenDoor(0, 3);
    assert(!intercept(cpu));
    cpu.pc = AfterDelta;
    cpu.gpr[30] = 0x80300000;
    assert(!intercept(cpu));
    for (int i = 0; i < 6 && cpu.pc != 0x800aaac0; ++i)
        assert(module->dispatch(&cpu, cpu.pc) && !cpu.exception);
    assert(cpu.pc == 0x800aaac0 && cpu.gpr[3] == 1);

    // Execute BSRegisterTimerEvent with a nonempty bucket. The game's
    // allocator must retain the hit and return to the original thread loop.
    InterrogationFixture shot(1);
    auto &impact = shot.cpu;
    impact.msr = 0x2000;
    impact.downcount = 100000;
    impact.gpr[13] = 0x80459220;
    impact.gpr[2] = 0x80469220;
    for (Address a : {0x802a6238u, 0x802a6240u, 0x802a6248u}) {
        shot.m.putWord(a, 0x43300000);
        shot.m.putWord(a + 4, 0x80000000);
    }
    shot.m.put(0x80326d58, 119);
    constexpr Address bucket = InterrogationFixture::Hash + 3 * 8;
    shot.m.putWord(bucket, shot.Timer + 24);
    shot.m.putWord(bucket + 4, shot.Timer + 24);
    shot.m.putWord(shot.Timer + 20, shot.Timer + 48);
    assert(intercept(impact) && impact.pc == RegisterTimer);
    for (int i = 0; i < 32 && impact.pc != 0x800f6ec0; ++i)
        assert(module->dispatch(&impact, impact.pc) && !impact.exception);
    assert(impact.pc == 0x800f6ec0 && impact.gpr[1] == Stack);
    assert(shot.m.word(shot.Info + 32) == 1 && shot.m.word(shot.Timer) == 123);
    assert(shot.m.word(bucket) == shot.Timer + 24 && shot.m.word(bucket + 4) == shot.Timer);
    assert(shot.m.word(shot.Timer + 24 + 20) == shot.Timer);
    shot.dispatch(true);
    assert(intercept(impact) && impact.pc == Trigger && impact.gpr[3] == Goal);
    dlclose(lib);
}
#endif
void queueLayout() {
    Fixture f;
    auto m = f.m;
    // A nonzero queue slot, a decoy registration, distinct flag bytes
    // and state IDs exercise the aligned big-endian subword reads.
    constexpr Address row = 0x8031d164 + 36 * 3;
    m.putWord(0x802c3508, 1);
    m.putWord(0x802c350c, 3);
    m.putWord(Left + 8, 0x80328d18);
    m.putWord(Right + 4, Right + 0x100);
    m.putWord(Right + 36, 0xcafebabe);
    m.putWord(Right + 0x158, Reg);
    m.putWord(Reg, Reg + 32);
    m.putWord(Reg + 4, 0xdeadbeef);
    m.putWord(Reg + 12, 0x5678abcd);
    m.putWord(Reg + 36, 0x1122abcc);
    m.putWord(Reg + 40, Reg + 64);
    m.putWord(Reg + 44, 0x02fedc00);
    m.putWord(Reg + 72, 0x3456ffff);
    m.putWord(row - 4, 0x11223344);
    m.putWord(row + 36, 0x44332211);
    assert(!enqueue(m, Left, Right, 0x3456, 0x99, 2));
    assert(!m.word(row) && m.word(0x802c350c) == 3);
    m.putWord(Reg + 36, 0x1122abcd);
    assert(enqueue(m, Left, Right, 0x3456, 0x99, 2));
    constexpr Address words[] = {Left, Left, Right, Right + 0x140, 0x80328d18, 0x99,
                                 0xcafebabe, Reg + 64, 0xabcd0000};
    for (unsigned i = 0; i < 9; ++i)
        assert(m.word(row + 4 * i) == words[i]);
    assert(m.word(row - 4) == 0x11223344 && m.word(row + 36) == 0x44332211);
    assert(m.word(0x802c3508) == 1 && m.word(0x802c350c) == 4);
}
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    const std::string_view arg(argv[1]);
    if (arg == "queue-layout") queueLayout();
    else if (arg == "fire") fire();
    else if (arg == "gates") gates();
    else if (arg == "escort") escort();
    else if (arg == "contact") contact();
    else if (arg == "doors") doors();
    else if (arg == "interrogation") interrogation(0);
    else if (arg == "rooftop") interrogation(1);
    else if (arg == "interrogation-guards") interrogationGuards();
    else if (arg == "guards") guards();
#ifdef CHECK_GAME_MODULE
    else translated(argv[1]);
#else
    else return 1;
#endif
}
