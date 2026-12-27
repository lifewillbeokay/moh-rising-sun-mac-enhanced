// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Behavior.hpp"
#include "Play.hpp"
#include "ScriptLayout.hpp"
#include "TriggerLayout.hpp"

namespace enhanced::progression {
using play::Memory;
namespace trig = layout::trigger;
namespace vm = layout::script;
using vm::StaticObject;
using Address = std::uint32_t;

// US GR8E69 revision 0. These are dispatch boundaries in the translated game.
constexpr Address Deliver = 0x800f7ee4, HandlerReturn = 0x800f7f54, Trigger = 0x800f6d90,
                  Process = 0x800f7b50, ScriptEnd = 0x800f8a7c, PathContact = 0x800d20c8,
                  MatrixDelta = 0x80170dc8, AfterDelta = 0x800aaab8;
constexpr Address Send = 0x800f76e8;
constexpr Address QueueEvent = 0x8011d640, RegisterTimer = 0x8011e034;
constexpr bool boundary(Address pc) {
    return pc == QueueEvent || pc == Send || pc == Deliver || pc == Trigger || pc == Process || pc == ScriptEnd ||
           pc == PathContact || pc == MatrixDelta || pc == AfterDelta;
}
inline bool gatesEnabled = true, escortEnabled = true, doorsEnabled = true, fireEnabled = true;
inline bool interrogationEnabled = true;
struct Counters {
    unsigned duplicates = 0, gates = 0, resumes = 0, grazes = 0, tracks = 0, doors = 0, hazards = 0;
    unsigned interruptions = 0;
};
inline Counters counters;

constexpr Address TriggerCount = 0x80326d64, Triggers = 0x80326d68, Mode = 0x802f8184;
constexpr Address Head = 0x802c3508, Tail = 0x802c350c, Queue = 0x8031d164;
struct TriggerRef {
    Address address;
    const char *name;
};
constexpr TriggerRef Square{0x803286a0, "AO_Objective_On_Group_Death_Town_Square"};
constexpr TriggerRef Gates[] = {{0x80327bd8, "AO_Gate_Hotel_Left"}, {0x80327bcc, "AO_Gate_Hotel_Right"}};
constexpr TriggerRef Enemies[] = {
    {0x80326e64, "AO_Enemy_LMG_Town_Square_21_03"},
    {0x80327020, "AO_Enemy_Rifleman_Town_Square_21_01"},
    {0x8032702c, "AO_Enemy_Rifleman_Town_Square_21_02"},
    {0x80327038, "AO_Enemy_Rifleman_Town_Square_21_04"},
    {0x80327044, "AO_Enemy_Rifleman_Town_Square_21_05"},
    {0x80327050, "AO_Enemy_Rifleman_Town_Square_21_06"},
    {0x80328e5c, "AO_Mech_JPN_Tank_Church"},
};
constexpr TriggerRef Tank{0x8032708c, "AO_Mech_Buddy_Tank"};
constexpr TriggerRef Kitchen[] = {{0x80328460, "SB_Door_Hotel_01"}, {0x80328478, "SB_Door_Hotel_02"}};

inline bool named(Memory m, Address p, const char *name) {
    const auto size = std::strlen(name) + 1;
    return p >= 0x80000000 && p <= 0x81800000 - size &&
           !std::memcmp(m.ram + (p - 0x80000000), name, size);
}
inline Address properties(Memory m, TriggerRef ref) {
    const auto a = ref.address;
    if ((a - Triggers) / sizeof(trig::Record) >= m.word(TriggerCount) ||
        !(m.word(a + trig::Flags) & trig::Flex))
        return 0;
    const auto p = m.word(a + trig::Properties);
    return Memory::contains(p, sizeof(trig::FlexPrefix)) &&
           named(m, m.word(p + offsetof(trig::FlexPrefix, name)), ref.name) ? p : 0;
}
inline bool script(Memory m, Address obj, Address trigger, const char *name) {
    if (!Memory::contains(obj, sizeof(vm::Object)) || m.word(obj + vm::Trigger) != trigger ||
        m.word(obj + vm::Identity) == ~0u)
        return false;
    const auto c = m.word(obj + offsetof(vm::Object, scriptClass));
    return Memory::contains(c, sizeof(vm::ClassPrefix)) &&
           named(m, c + offsetof(vm::ClassPrefix, nameArea), name) &&
           Memory::contains(m.word(obj + vm::Threads), sizeof(vm::Thread));
}
inline unsigned state(Memory m, Address obj) { return m.word(m.word(obj + vm::Threads) + vm::State) >> 16; }
inline Address globals(Memory m, Address obj) {
    return m.word(m.word(obj + vm::Threads) + offsetof(vm::Thread, context));
}
inline Address child(Memory m, TriggerRef ref, const char *type) {
    const auto parent = m.word(ref.address + trig::Script);
    const auto *factory = ref.address == Tank.address ? "StartHierObjOnInitialize" : "StartByIdObject";
    if (!properties(m, ref) || !script(m, parent, ref.address, factory) || state(m, parent) != 4)
        return 0;
    const auto vars = globals(m, parent);
    if (!Memory::contains(vars, 40))
        return 0;
    const auto obj = m.word(vars + 36);
    return script(m, obj, ref.address, type) ? obj : 0;
}

// Mirror one BSMessageQueueMessage for a currently registered listener. The
// guest still checks receiver lifetime and executes the original handler.
// Never rebroadcast group messages (which can spawn or retire other actors).
inline bool enqueue(Memory m, Address sender, Address receiver, unsigned id, unsigned context,
                    unsigned index = 0) {
    const auto base = m.word(receiver + vm::Threads);
    if (index > 2 || !Memory::contains(base, sizeof(vm::Thread) * (index + 1)))
        return false;
    const Address thread = base + index * sizeof(vm::Thread);
    auto link = m.word(thread + offsetof(vm::Thread, messages));
    for (int i = 0; i < 32 && Memory::contains(link, sizeof(vm::Link));
         ++i, link = m.word(link + offsetof(vm::Link, next))) {
        const auto reg = m.word(link + offsetof(vm::Link, handler));
        if (!Memory::contains(reg, sizeof(vm::Registration)))
            return false;
        const auto message = m.word(reg + vm::Handler);
        if (!Memory::contains(message, sizeof(vm::Message)) || (m.word(message + vm::MessageId) >> 16) != id)
            continue;
        const auto tail = m.word(Tail), next = (tail + 1) % 1024;
        if (tail >= 1024 || m.word(Head) >= 1024 || next == m.word(Head) ||
            (m.word(reg + offsetof(vm::Registration, thread)) >> 24) != index ||
            (m.word(reg + vm::RegistrationStateWord) & 0xffff) != (m.word(link + vm::LinkStateWord) & 0xffff))
            return false;
        // Snapshot all inputs before the first write, including when a
        // restored script points into the queue. Publish the tail last.
        const auto trigger = m.word(sender + vm::Trigger);
        const auto identity = m.word(receiver + vm::Identity);
        const auto stateWord = m.word(reg + vm::RegistrationStateWord) << 16;
        using Entry = vm::QueueEntry;
        const Address row = Queue + sizeof(Entry) * tail;
        m.putWord(row + offsetof(Entry, sender), sender);
        m.putWord(row + offsetof(Entry, target), sender);
        m.putWord(row + offsetof(Entry, receiver), receiver);
        m.putWord(row + offsetof(Entry, thread), thread);
        m.putWord(row + offsetof(Entry, trigger), trigger);
        m.putWord(row + offsetof(Entry, context), context);
        m.putWord(row + offsetof(Entry, identity), identity);
        m.putWord(row + offsetof(Entry, message), message);
        m.putWord(row + offsetof(Entry, state), stateWord);
        m.putWord(Tail, next);
        return true;
    }
    return false;
}

// Day of Infamy. Only the cook's own messages prove that his handoff
// and the waits preceding each cleanup action have already run.
constexpr TriggerRef CookStart{0x80328c1c, "MD_Cook_0"}, HandOff{0x80328cf4, "MD_Cook_18"},
    ClearFirst{0x80328d18, "MD_Cook_21"}, DisableDamage{0x80328d30, "MD_Cook_23"},
    ClearSecond{0x80328d3c, "MD_Cook_24"}, CookDone{0x80328d54, "MD_Cook_26"};
constexpr TriggerRef Fires[] = {{0x803285e0, "TCFireTrigCreationX154_11"},
                                {0x803283d0, "TCFireTrigCreationX154_12"}};
constexpr TriggerRef Damage{0x803282ec, "ac_trigg_DirectDamageTrigger01"};

inline Address action(Memory m, TriggerRef ref) {
    const auto obj = m.word(ref.address + trig::Script);
    return properties(m, ref) && script(m, obj, ref.address, "Action_Message") ? obj : 0;
}

// As for the square objective, keep only a tagged receipt in unused bytes
// after the class name. Instant states rewind it together with the queue.
constexpr unsigned Receipt = 0x434b0000, First = 1, Second = 2, Heat = 4;
inline Address cookRecord(Memory m, bool init) {
    const auto obj = action(m, HandOff);
    if (!obj)
        return 0;
    const auto p = m.word(obj + offsetof(vm::Object, scriptClass)) + 60;
    const auto tag = m.word(p);
    if ((tag & ~7u) != Receipt && (tag || m.word(p + 4) || m.word(p + 8)))
        return 0;
    if (init) {
        m.putWord(p, Receipt);
        m.putWord(p + 4, obj);
        m.putWord(p + 8, m.word(obj + vm::Identity));
    }
    return m.word(p + 4) == obj && m.word(p + 8) == m.word(obj + vm::Identity) ? p : 0;
}
template <class Guest> void cookSend(const Guest &cpu, Memory m) {
    const auto src = cpu.gpr[4], trigger = cpu.gpr[5], id = cpu.gpr[3];
    if (cpu.lr != 0x800feac4 || !src)
        return;
    if (trigger == CookStart.address && id == 390 && src == action(m, CookStart)) {
        if (auto p = cookRecord(m, false))
            m.putWord(p + 4, 0); // the sequence restarted before the handoff
        return;
    }
    if (trigger == HandOff.address && id == 391 && src == action(m, HandOff)) {
        cookRecord(m, true);
        return;
    }
    unsigned mask = 0;
    if (trigger == ClearFirst.address && id == 43 && src == action(m, ClearFirst))
        mask = First;
    if (trigger == DisableDamage.address && id == 52 && src == action(m, DisableDamage))
        mask = First | Heat;
    if ((trigger == ClearSecond.address && id == 43 && src == action(m, ClearSecond)) ||
        (trigger == CookDone.address && id == 327 && src == action(m, CookDone)))
        mask = First | Heat | Second;
    if (mask) {
        if (auto p = cookRecord(m, false))
            m.putWord(p, Receipt | mask);
    }
}

inline void recoverFire(Memory m) {
    const auto record = cookRecord(m, false);
    if (!record)
        return;
    unsigned pending = m.word(record) & 7;
    if (!pending)
        return;
    auto repair = [&](unsigned bit, Address obj, unsigned thread, unsigned active, TriggerRef from,
                      unsigned message) {
        if (!(pending & bit))
            return;
        if (obj) {
            const auto base = m.word(obj + vm::Threads);
            if (!Memory::contains(base, sizeof(vm::Thread) * (thread + 1)))
                return;
            if (m.word(base + sizeof(vm::Thread) * thread + vm::State) >> 16 == active) {
                auto sender = action(m, from);
                if (!sender || !enqueue(m, sender, obj, message, 0, thread))
                    return; // registration or queue not ready
                ++counters.hazards;
            }
        }
        pending &= ~bit;
    };
    // Thread 2 owns the fire lifecycle. Thread 1 owns direct contact damage.
    // Send to these listeners only, never rebroadcast the group or rerun a gag.
    if (pending & First)
        repair(First, child(m, Fires[0], "FireTrigger"), 2, 1, ClearFirst, 43);
    if (pending & Second)
        repair(Second, child(m, Fires[1], "FireTrigger"), 2, 1, ClearSecond, 43);
    if (pending & Heat) {
        auto obj = m.word(Damage.address + trig::Script);
        if (properties(m, Damage) && script(m, obj, Damage.address, "DirectDamageTrigger"))
            repair(Heat, obj, 1, 2, DisableDamage, 52);
    }
    m.putWord(record, Receipt | pending);
}

inline Address objective(Memory m) {
    const auto obj = m.word(Square.address + trig::Script);
    if (!properties(m, Square) || !script(m, obj, Square.address, "Objective_OnGroupDeath"))
        return 0;
    const auto vars = globals(m, obj);
    return Memory::contains(vars, 8) && m.word(vars) == obj ? obj : 0;
}

// The final 12 bytes of this class's fixed 64-byte name buffer are zero
// padding, after the terminator. Keep a single tagged record for the named
// objective only. It follows instant states without a host cache or a larger
// memory-card record. Never claim occupied storage.
constexpr unsigned Tag = 0x52530000, Completed = 1 << 7, Relocked = 1 << 8;
inline Address record(Memory m, Address obj, bool reset = false) {
    const auto p = m.word(obj + offsetof(vm::Object, scriptClass)) + 60;
    const auto tag = m.word(p), serial = m.word(obj + vm::Identity);
    if ((tag & 0xffff0000) != Tag && (tag || m.word(p + 4) || m.word(p + 8)))
        return 0;
    if (reset || tag == 0 || m.word(p + 4) != obj || m.word(p + 8) != serial) {
        m.putWord(p, Tag);
        m.putWord(p + 4, obj);
        m.putWord(p + 8, serial);
    }
    return p;
}

// After BSGetThreadByIndex, before BSMessageExecuteHandler installs the
// frame. The queue has already checked the receiver and the registration.
template <class Guest> bool delivery(Guest &cpu, Memory m) {
    const auto reg = cpu.gpr[29], target = cpu.gpr[30];
    if (cpu.lr != Deliver || !Memory::contains(reg, sizeof(vm::Registration)) ||
        !Memory::contains(target, sizeof(vm::Object)) || cpu.gpr[3] != m.word(target + vm::Threads) ||
        !Memory::contains(m.word(reg + vm::Handler), sizeof(vm::Message)))
        return false;
    const auto id = m.word(m.word(reg + vm::Handler) + vm::MessageId) >> 16;
    if (id == 278 || id == 32) {
        const auto obj = objective(m);
        if (!obj || state(m, obj) != 3)
            return false;
        for (auto gate : Gates) {
            if (target != child(m, gate, "Door") || (id == 278 && state(m, target) != 5))
                continue;
            if (auto p = record(m, obj))
                m.putWord(p, m.word(p) | (id == 278 ? Relocked : Completed));
        }
        return false;
    }
    if ((id != 28 && id != 392) || target != objective(m) || state(m, target) != 1)
        return false;
    const auto remaining = m.word(globals(m, target) + 4);
    if (remaining < 1 || remaining > 7)
        return false;
    for (unsigned i = 0; i < 7; ++i) {
        if (cpu.gpr[25] != Enemies[i].address || !properties(m, Enemies[i]))
            continue;
        if (auto p = record(m, target)) {
            const auto mask = 1u << i;
            if (m.word(p) & mask) {
                cpu.pc = HandlerReturn;
                ++counters.duplicates;
                return true;
            }
            m.putWord(p, m.word(p) | mask | (remaining == 1 ? Completed : 0));
        }
        break;
    }
    return false;
}

inline void recoverGates(Memory m) {
    const auto obj = objective(m);
    if (!obj || state(m, obj) != 3 || m.word(globals(m, obj) + 4))
        return;
    const auto p = record(m, obj);
    // A legacy instant state with both leaves already closed is ambiguous.
    // Require evidence of this completion or a new gate initialization.
    if (!p || (m.word(p) & (Completed | Relocked)) != Completed)
        return;
    for (unsigned i = 0; i < 2; ++i) {
        const auto door = child(m, Gates[i], "Door");
        const auto seen = 1u << (9 + i);
        if (!door || (m.word(p) & seen))
            continue;
        const auto s = state(m, door);
        if (s == 4 || s == 5 || s == 6 || s == 7) {
            m.putWord(p, m.word(p) | seen);
        } else if ((s == 2 || s == 3) && enqueue(m, obj, door, 32, 0)) {
            ++counters.gates;
        }
    }
}

inline Address escortNode(Memory m, Address tank) {
    const auto game = m.word(tank + vm::Subject);
    using vm::TankSubject;
    if (!Memory::contains(game, sizeof(TankSubject)) || m.word(game + offsetof(TankSubject, table)) != 0x802e82b0)
        return 0;
    const auto n = m.word(game + offsetof(TankSubject, sceneNode));
    return Memory::contains(n, sizeof(StaticObject)) && m.word(n + offsetof(StaticObject, table)) == 0x802e58b0 &&
           m.word(n + offsetof(StaticObject, script)) == tank ? n : 0;
}

// Player checkpoints consume themselves on entry or on a later crossing.
// This is the game's own monotonic progress record, including after rewinds.
// The misleadingly named _01 is a second checkpoint 8. There is no player 9.
constexpr TriggerRef Crossings[] = {
    {0x80327170, "AO_Player_Checkpoint_Tank_Path_02"},
    {0x8032717c, "AO_Player_Checkpoint_Tank_Path_03"},
    {0x80327188, "AO_Player_Checkpoint_Tank_Path_04"},
    {0x80327194, "AO_Player_Checkpoint_Tank_Path_05"},
    {0x803271a0, "AO_Player_Checkpoint_Tank_Path_06"},
    {0x803271ac, "AO_Player_Checkpoint_Tank_Path_07"},
    {0x80329210, "AO_Player_Checkpoint_Tank_Path_08"},
    {0x803299a8, "AO_Player_Checkpoint_Tank_Path_01"},
};
inline void recoverEscort(Memory m) {
    const auto tank = child(m, Tank, "TankVehicle");
    if (!tank || state(m, tank) != 9 || !escortNode(m, tank))
        return;
    const auto vars = globals(m, tank);
    if (!Memory::contains(vars, 28) || m.word(vars + 20))
        return;
    const auto status = m.word(vars + 4), waiting = m.word(vars + 24);
    if (!Memory::contains(status, 24) || m.word(status + 4) != tank || !m.word(status + 20) ||
        waiting < 2 || waiting > 8)
        return;
    for (auto ref : Crossings) {
        const auto p = properties(m, ref), sensor = m.word(ref.address + trig::Script);
        if (!p || !Memory::contains(p, 104) || m.word(p + 92) != waiting ||
            !script(m, sensor, ref.address, "VehiclePathCheckpoint") || state(m, sensor) != 2)
            continue;
        if (enqueue(m, sensor, tank, 374, waiting))
            ++counters.resumes;
        return;
    }
}

// CHierObject::OnCollision, after sqrtf for the proposed path step. Ignore
// only a single, nearly tangent contact alongside the moving allied hull.
// Zero the local dot product input so the game runs its normal nonblocking exit.
template <class Guest> void graze(Guest &cpu, Memory m) {
    using layout::ai::CollisionContacts;
    using layout::ai::Contact;
    const auto sp = cpu.gpr[1], n = cpu.gpr[28], collision = cpu.gpr[27];
    if (cpu.lr != PathContact || cpu.gpr[29] != m.player() || !Memory::contains(sp, 0x58) ||
        !Memory::contains(collision, sizeof(CollisionContacts)) || !Memory::contains(n, sizeof(StaticObject)) ||
        m.word(n + offsetof(StaticObject, pathState)) != 2)
        return;
    const auto tank = child(m, Tank, "TankVehicle");
    const auto contact = m.word(collision + offsetof(CollisionContacts, contacts));
    if (!tank || state(m, tank) != 8 || escortNode(m, tank) != n ||
        !Memory::contains(contact, sizeof(Contact)) || m.word(contact + offsetof(Contact, next)))
        return;
    const float length = cpu.fpr[1];
    if (!(length > 0 && length < 1))
        return;
    const float x = m.number(sp + 0x38) / length, y = m.number(sp + 0x3c) / length;
    const float dx = m.number(sp + 0x18) - m.number(n + offsetof(StaticObject, pathPosition.x));
    const float dy = m.number(sp + 0x1c) - m.number(n + offsetof(StaticObject, pathPosition.y));
    const float nx = m.number(sp + 0x28), ny = m.number(sp + 0x2c);
    const float dot = nx * x + ny * y + m.number(sp + 0x30) * m.number(sp + 0x40) / length;
    if (dot < 0 && dot > -0.12f && std::abs(x * ny - y * nx) > 0.9f &&
        std::abs(dx * y - dy * x) > 1.f && std::abs(dx * x + dy * y) < 1.5f) {
        for (unsigned i : {0x28, 0x2c, 0x30})
            m.put(sp + i, 0);
        ++counters.grazes;
    }
}

// The path remains active while a collision resets its speed to zero. Use
// the same two track swaps the tank script performs at its normal stops.
template <class Guest> bool tracks(Guest &cpu, Memory m) {
    const auto tank = child(m, Tank, "TankVehicle");
    if (!tank || state(m, tank) != 8 || cpu.lr != ScriptEnd)
        return false;
    const auto n = escortNode(m, tank), t = m.word(tank + vm::Threads), sp = cpu.gpr[1];
    if (!n || m.word(n + offsetof(StaticObject, pathState)) != 2 || !Memory::contains(t, 5 * sizeof(vm::Thread)) ||
        !Memory::contains(sp, 24))
        return false;
    const Address track = t + 4 * sizeof(vm::Thread);
    if (m.word(track + offsetof(vm::Thread, level)) !=
        m.word(t + offsetof(vm::Thread, level)) + 4u * unsigned(sizeof(vm::Level)))
        return false;
    const auto current = m.word(track + vm::State) >> 16;
    const float speed = m.number(n + offsetof(StaticObject, previousSpeed));
    const bool stop = speed == 0 && current == 1;
    if (!stop && !(speed > 0 && speed < 1 && current == 2))
        return false;
    // Tail call from the BSUtilUpdate epilogue. No nested script execution
    // during collision detection. Restore its saved f31 and caller's LR.
    const auto caller = m.word(sp + 20);
    if (caller < 0x80004000 || caller >= 0x80290000 || (caller & 3))
        return false;
    const std::uint64_t saved = (std::uint64_t(m.word(sp + 8)) << 32) | m.word(sp + 12);
    std::memcpy(&cpu.fpr[31], &saved, 8);
    cpu.gpr[1] += 16;
    cpu.lr = caller;
    cpu.gpr[3] = tank;
    cpu.gpr[4] = stop ? 463 : 462;
    cpu.gpr[5] = 0;
    cpu.gpr[6] = tank;
    cpu.gpr[7] = 1;
    cpu.pc = Trigger;
    ++counters.tracks;
    return true;
}

// Singapore Sling. Before the player crosses the interrogation threshold
// the guards' scripted state consumes damage without entering combat.
struct Interrogation {
    TriggerRef trigger;
    TriggerRef guards[2];
};
constexpr Interrogation Interrogations[] = {
    {{0x8032786c, "SB_Trig_Gag_POWInterrogation_Gag12_01"},
     {{0x803285a4, "SB_Enemy_Kempeitai_Xtra160_Gag12_01"}, {0x803284fc, "SB_Enemy_Kempeitai_Xtra160_Gag12_02"}}},
    {{0x80327878, "SB_Trig_Gag_POWInterrogation_Gag12_02"},
     {{0x803286a0, "SB_Enemy_Kempeitai_Xtra172_03"}, {0x803286ac, "SB_Enemy_Kempeitai_Xtra172_01"}}},
};
constexpr TriggerRef PlayerStart{0x80329318, "SB_PlayerStart"};
constexpr Address TimerBuckets = 0x80326d48, TimerArray = 0x80326d4c, FreeTimer = 0x80326d50;
constexpr unsigned DamageEvent = 40;

// Only the direct soldier impact caller can supply this frame. Verify both
// ends of the projectile hit independently of sound, proximity or visibility.
inline bool guardHit(Memory m, Address sp, Address receiver, Address hit) {
    using Frame = layout::event::TriggerStack;
    using Hit = layout::player::HitPrefix;
    using Bullet = layout::player::Projectile;
    namespace ai = layout::ai;
    const auto player = m.player();
    if (!player || m.dying(player) || !Memory::contains(sp, sizeof(Frame)) ||
        m.word(sp + offsetof(Frame, savedLR)) != 0x800bf190 ||
        m.word(sp + offsetof(Frame, owner)) != player || m.word(sp + offsetof(Frame, hit)) != hit ||
        !behavior::poolBlock(m, hit))
        return false;
    const auto bullet = m.word(sp + offsetof(Frame, projectile)), victim = m.word(sp + offsetof(Frame, victim));
    const auto amount = m.number(hit + offsetof(Hit, damage));
    if (!std::isfinite(amount) || amount <= 0 || !Memory::contains(bullet, sizeof(Bullet)) ||
        m.word(bullet + offsetof(Bullet, kind)) != 1 || m.word(bullet + offsetof(Bullet, owner)) != player ||
        !properties(m, PlayerStart) ||
        !script(m, m.word(hit + offsetof(Hit, sourceScript)), PlayerStart.address, "Player") ||
        !Memory::contains(victim, sizeof(ai::SoldierObject)))
        return false;
    const auto actor = m.word(victim + offsetof(ai::SoldierObject, aiObject));
    return Memory::contains(actor, sizeof(ai::Actor)) && m.word(actor + ai::SceneNode) == victim &&
           m.word(actor + ai::ScriptObject) == receiver && (m.word(actor + ai::Team) >> 16) == 0x0204 &&
           m.number(actor + offsetof(ai::Actor, health)) > 0 && !m.word(actor + ai::State) &&
           !m.word(actor + ai::CurrentBehavior);
}

inline bool timerSlot(Address buckets, Address timer) {
    using namespace layout::event;
    const auto first = buckets + offsetof(TimerStorage, timers);
    return timer >= first && timer < first + sizeof(TimerStorage::timers) && (timer - first) % sizeof(Timer) == 0;
}

// The two calls are consecutive inside BSObjectTriggerEvent. A reference
// alone cannot distinguish a queued event from a successfully armed timer.
inline bool retainedHit(Memory m, Address buckets, Address receiver, Address hit) {
    using namespace layout::event;
    for (unsigned i = 0; i < sizeof(TimerStorage::buckets); i += sizeof(TimerBucket)) {
        const auto timer = m.word(buckets + i + offsetof(TimerBucket, tail));
        if (timerSlot(buckets, timer) && m.word(timer + offsetof(Timer, context)) == hit &&
            m.word(timer + offsetof(Timer, receiver)) == receiver &&
            (m.word(timer + offsetof(Timer, number)) >> 16) == DamageEvent &&
            m.word(timer + offsetof(Timer, ownsMemory)) == 1)
            return true;
    }
    return false;
}

// Both scenes can be armed at once. Match the live guard to its own
// approach trigger, independently of the prisoner's rescue trigger.
inline Address waitingInterrogation(Memory m, Address receiver) {
    if (!Memory::contains(receiver, sizeof(vm::Object)))
        return 0;
    const auto trigger = m.word(receiver + vm::Trigger);
    for (const auto &scene : Interrogations) {
        for (const auto &guard : scene.guards) {
            if (trigger != guard.address || child(m, guard, "NPC") != receiver)
                continue;
            const auto gag = m.word(scene.trigger.address + trig::Script);
            return properties(m, scene.trigger) && script(m, gag, scene.trigger.address, "GagTrigger") &&
                   state(m, gag) == 5 && m.word(gag + offsetof(vm::Object, dispatchGate)) == 1 ? gag : 0;
        }
    }
    return 0;
}

template <class Guest> bool interruptInterrogation(Guest &cpu, Memory m) {
    namespace event = layout::event;
    const auto receiver = cpu.gpr[3], hit = cpu.gpr[7], gag = waitingInterrogation(m, receiver);
    if (!gag || state(m, receiver) != 13 || m.word(receiver + offsetof(vm::Object, dispatchGate)) != 1 ||
        !guardHit(m, cpu.gpr[1], receiver, hit))
        return false;
    const auto threads = m.word(receiver + vm::Threads), buckets = m.word(TimerBuckets);
    if (!Memory::contains(threads, 2 * sizeof(vm::Thread)) ||
        (m.word(threads + sizeof(vm::Thread) + vm::State) >> 16) != 112 ||
        !Memory::contains(buckets, sizeof(event::TimerStorage)) ||
        m.word(TimerArray) != buckets + offsetof(event::TimerStorage, timers))
        return false;
    const auto refs = m.word(hit + event::References);
    if (cpu.gpr[27] == 2 && cpu.gpr[4] == threads && cpu.gpr[6] == 13) {
        const auto handler = cpu.gpr[5];
        if (refs || !Memory::contains(handler, sizeof(event::Handler)) ||
            (m.word(handler + offsetof(event::Handler, number)) >> 16) != DamageEvent ||
            !timerSlot(buckets, m.word(FreeTimer)))
            return false;
        // Replace the discarded hit with one guest-owned timer. Four ticks
        // allow message 331 and the normal combat handlers to run first.
        cpu.gpr[3] = 4;
        cpu.gpr[4] = DamageEvent;
        cpu.gpr[5] = receiver;
        cpu.gpr[6] = hit;
        cpu.gpr[7] = 2; // TIMER_APPEND preserves distinct impacts
        cpu.pc = RegisterTimer;
        return true;
    }
    // The second thread has no damage handler. Use this otherwise empty
    // call for the normal approach event. Leave the POW's own trigger alone.
    if (cpu.gpr[27] != 1 || cpu.gpr[4] != threads + sizeof(vm::Thread) || cpu.gpr[5] ||
        cpu.gpr[6] != 0xffff || refs != 1 || !retainedHit(m, buckets, receiver, hit))
        return false;
    cpu.gpr[3] = gag;
    cpu.gpr[4] = 262;
    cpu.gpr[5] = 0;
    cpu.gpr[6] = m.word(hit + offsetof(layout::player::HitPrefix, sourceScript));
    cpu.gpr[7] = 1;
    cpu.pc = Trigger;
    ++counters.interruptions;
    return true;
}

// StaticObject saves changed matrix components relative to the trigger's
// original transform. On load its live transform can already be rotated.
template <class Guest> bool kitchen(Guest &cpu, Memory m) {
    const auto n = cpu.gpr[31], sp = cpu.gpr[1];
    if (cpu.lr != AfterDelta || m.word(Mode) != 2 || !Memory::contains(n, vm::DoorExtent) ||
        !Memory::contains(sp, 0x78) || cpu.gpr[29] != n + vm::Transform)
        return false;
    const auto d = m.word(n + offsetof(StaticObject, script));
    if (!Memory::contains(d, sizeof(vm::Object)))
        return false;
    const auto a = m.word(d + vm::Trigger);
    if ((a != Kitchen[0].address && a != Kitchen[1].address) || !script(m, d, a, "Door"))
        return false;
    const auto p = properties(m, a == Kitchen[0].address ? Kitchen[0] : Kitchen[1]);
    const auto vars = globals(m, d), current = state(m, d);
    if (!p || !Memory::contains(vars, 12) || current < 3 || current > 6 ||
        m.number(vars) != -5 || m.number(vars + 4) != -90 || m.word(vars + 8) != current)
        return false;
    const auto matrix = n + vm::Transform;
    // The base on the serializer's stack is unused on input. Mark only a
    // paired return, consuming the marker before dispatching any event.
    constexpr unsigned Loading = 0x444f4f52;
    if (cpu.pc == MatrixDelta) {
        if (cpu.gpr[3] != layout::player::GameSettings || cpu.gpr[4] != sp + 8 || cpu.gpr[5] != matrix)
            return false;
        for (unsigned i = 0; i < 12; ++i)
            m.putWord(matrix + sizeof(vm::Row) * (i / 3) + sizeof(float) * (i % 3),
                      m.word(p + trig::Basis + sizeof(float) * i));
        m.putWord(sp + 8, Loading);
        return false;
    }
    if (m.word(sp + 8) != Loading)
        return false;
    m.putWord(sp + 8, 0);
    const float x = m.number(p + trig::Basis), y = m.number(p + trig::Basis + offsetof(trig::Vector, y));
    const float u = m.number(matrix), v = m.number(matrix + offsetof(vm::Row, y));
    // Both kitchen leaves swing clockwise by 90 degrees. Settle mid-swing
    // saves at the nearer endpoint before the game rebuilds collision bounds.
    const bool open = y * u - x * v > x * u + y * v;
    const float dx = open ? y : x, dy = open ? -x : y;
    m.put(matrix, dx);
    m.put(matrix + offsetof(vm::Row, y), dy);
    m.put(matrix + sizeof(vm::Row), -dy);
    m.put(matrix + sizeof(vm::Row) + offsetof(vm::Row, y), dx);
    const Address flags = n + offsetof(StaticObject, flags);
    m.putWord(flags, m.word(flags) & ~0x20000000u);
    m.put(n + offsetof(StaticObject, rotationTime), 0);
    ++counters.doors;
    const auto desired = open ? 5u : 3u;
    if (current == desired)
        return false;
    // Event 41 re-registers the correct handlers and applies the hinge
    // direction once. Reuse it rather than overwriting a VM state number.
    m.put(vars, 5);
    m.put(vars + 4, 90);
    cpu.gpr[3] = d;
    cpu.gpr[4] = 41;
    cpu.gpr[5] = desired;
    cpu.gpr[6] = m.word(a + trig::Script);
    cpu.gpr[7] = 1;
    cpu.pc = Trigger;
    return true;
}

inline void gateEvent(Memory m, Address receiver, unsigned event) {
    if (event == 264 && Memory::contains(receiver, sizeof(vm::Object))) {
        for (auto gate : Gates) {
            if (m.word(receiver + vm::Trigger) != gate.address)
                continue;
            const auto door = child(m, gate, "Door"), obj = objective(m);
            if (door && state(m, door) == 2 && obj && state(m, obj) == 1 &&
                m.word(globals(m, obj) + 4) > 0 && m.word(globals(m, obj) + 4) <= 7)
                play::session->gateHint = true;
        }
        return;
    }
    if (event != 41 && !(event == 422 && m.word(Mode) == 2))
        return;
    const auto obj = objective(m);
    if (!obj)
        return;
    if (receiver == obj) {
        record(m, obj, true);
    } else if (event == 41 && state(m, obj) == 3) {
        for (unsigned i = 0; i < 2; ++i) {
            if (!script(m, receiver, Gates[i].address, "Door") || !properties(m, Gates[i]))
                continue;
            if (auto p = record(m, obj))
                m.putWord(p, (m.word(p) | Completed) & ~(1u << (9 + i)));
        }
    }
}

template <class Guest> bool intercept(Guest &cpu) {
    if (cpu.pc == QueueEvent && (!interrogationEnabled || cpu.lr != 0x800f6ec0 || cpu.gpr[9] != DamageEvent))
        return false;
    if (!play::session || !play::session->logical || !cpu.ram || cpu.ram_size < 0x1800000 ||
        cpu.exception)
        return false;
    Memory m{cpu.ram};
    if (m.word(layout::player::PlayerCount) != 1 || m.word(layout::player::Multiplayer))
        return false;
    const auto progress = m.progress();
    if (progress.mission != 1)
        return false;
    if (cpu.pc == QueueEvent)
        return progress.level == 5 && !progress.won && m.word(TriggerCount) == 1688 &&
               !m.word(Mode) && !m.word(layout::player::Coop) && !m.leavingLevel() && !m.inMenu() &&
               interruptInterrogation(cpu, m);
    if (progress.level == 1 && fireEnabled && m.word(TriggerCount) == 1103 && !m.word(Mode)) {
        if (cpu.pc == Send)
            cookSend(cpu, m);
        if (cpu.pc == Process && cpu.lr == 0x800f8a68 && cpu.gpr[3] == 1024 &&
            m.word(Head) == m.word(Tail))
            recoverFire(m);
        return false;
    }
    if (progress.level == 5 && doorsEnabled && (cpu.pc == MatrixDelta || cpu.pc == AfterDelta))
        return kitchen(cpu, m);
    if (progress.level != 2 || m.word(TriggerCount) != 1361)
        return false;
    switch (cpu.pc) {
    case Deliver:
        return gatesEnabled && delivery(cpu, m);
    case Trigger:
        if (gatesEnabled)
            gateEvent(m, cpu.gpr[3], cpu.gpr[4]);
        break;
    case Process:
        // Before the frame's normal pump, only when earlier sends drained.
        if (cpu.lr == 0x800f8a68 && cpu.gpr[3] == 1024 && !m.word(Mode) && m.word(Head) == m.word(Tail)) {
            if (gatesEnabled)
                recoverGates(m);
            if (escortEnabled)
                recoverEscort(m);
        }
        break;
    case PathContact:
        if (escortEnabled && m.player())
            graze(cpu, m);
        break;
    case ScriptEnd:
        return escortEnabled && !m.word(Mode) && tracks(cpu, m);
    }
    return false;
}
} // namespace enhanced::progression
