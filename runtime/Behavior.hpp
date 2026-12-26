// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "EventLayout.hpp"
#include "Play.hpp"
#include "ScriptLayout.hpp"
#include "TriggerLayout.hpp"
#include <array>
#include <cmath>

namespace enhanced::behavior {
namespace events = layout::event;
namespace npc = layout::ai;
namespace vm = layout::script;
namespace trig = layout::trigger;
using play::Memory;
using Address = std::uint32_t;

// GR8E69 rev 0. All persistent state belongs to the guest checkpoint.
inline bool hearingEnabled = true, gunnerEnabled = true, zonesEnabled = true, tankAimEnabled = true;
inline bool gunfireEnabled = true, tankArrivalEnabled = true;
struct Counters {
    unsigned snapshots = 0, fallbacks = 0, staleSources = 0, distances = 0, overlaps = 0;
    unsigned tankAims = 0, gunfire = 0, tankArrivals = 0;
};
inline Counters counters; // CPU thread only

constexpr Address TimerAccepted = 0x8011e0c4, TriggerEvent = 0x800f6d90, ProcessEvent = 0x8011dcc8,
                  GunnerRange = 0x800e398c, EnterArea = 0x800e5608, ExitArea = 0x800e561c;
constexpr Address HearingRange = 0x800f4294;
constexpr Address FieldOfView = 0x800db800, MarkerSightReturn = 0x800db678;
constexpr Address TankAfterStatus = 0x800de51c, TankCheckFlag = 0x800de540;
constexpr bool boundary(Address pc) {
    return pc == HearingRange || pc == TimerAccepted || pc == TriggerEvent || pc == ProcessEvent ||
           pc == GunnerRange || pc == EnterArea || pc == ExitArea ||
           pc == FieldOfView || pc == TankAfterStatus;
}

constexpr Address Threat = 0x8031d040, Pool = 0x80326d00;
using events::Allocator;
using events::Blocks;
using events::SoundBlock;
using events::Stride;
constexpr unsigned SoundTag = 0x534e4421; // Enhanced only, in an allocated sound block
inline bool soundEvent(unsigned event) { return event == 48 || event == 49; }
inline bool poolBlock(Memory m, Address block) {
    const auto base = m.word(Pool + offsetof(Allocator, base));
    return m.word(Pool + offsetof(Allocator, payloadWords)) == events::PayloadWords &&
           m.word(Pool + offsetof(Allocator, strideWords)) == events::StrideWords &&
           m.word(Pool + offsetof(Allocator, count)) == Blocks &&
           m.word(Pool + offsetof(Allocator, totalWords)) == events::TotalWords &&
           Memory::contains(base, Blocks * Stride) &&
           block >= base && block < base + Blocks * Stride && (block - base) % Stride == 0;
}
inline unsigned identity(Memory m, Address object) {
    return Memory::contains(object, sizeof(vm::Object)) ? m.word(object + vm::Identity) : ~0u;
}

// GR8E69 weapon properties. Sound type 1 alone also covers suppressed shots.
// Allow known bullet families only. Welrod (6) and Sten (19, 27) stay stock.
inline bool unsuppressed(Memory m, Address props, float volume) {
    using Props = layout::player::WeaponPropertiesPrefix;
    if (!Memory::contains(props, sizeof(Props)) || m.number(props + offsetof(Props, noise)) != volume ||
        (m.word(props + offsetof(Props, soundType)) >> 16) == 50) // flare gun shares a pistol round
        return false;
    const auto projectile = m.word(props + offsetof(Props, bulletIndex)), bullet = projectile >> 16;
    return (projectile & 0xffff) == 1 &&
           (bullet <= 5 || bullet == 7 || (bullet >= 10 && bullet <= 12) ||
            (bullet >= 15 && bullet <= 18) || (bullet >= 20 && bullet <= 26) ||
            (bullet >= 28 && bullet <= 32) || bullet == 35);
}

// PropagateSoundToMe multiplies GetHearingDistance by the sound volume next.
// Adjust only this return value, leaving the soldier's hearing and the game's
// strict 3D range comparison, threat scoring and reactions intact.
template <class Guest> void closeGunfire(Guest &cpu, Memory m) {
    constexpr float Minimum = 4.f;
    const float base = cpu.fpr[1], volume = cpu.fpr[31];
    if (cpu.lr != HearingRange || cpu.gpr[31] != 1 || !(volume >= 3 && volume <= 6) ||
        !(base > 0 && base * volume < Minimum))
        return;
    const auto listener = cpu.gpr[3], source = cpu.gpr[27], sp = cpu.gpr[1];
    if (!Memory::contains(listener, npc::ThreatPhysicsEnd) || (m.word(listener + npc::Team) >> 16) != 0x0204 ||
        cpu.gpr[26] != listener + offsetof(npc::SoldierAI, threats) ||
        !Memory::contains(source, npc::SceneNodeEnd) || m.word(source + npc::SceneNode) != m.player())
        return;
    // Verify both MakeNoise frames and FireBullet before using the saved weapon.
    if (!Memory::contains(sp, 0x118) || m.word(sp + 0x74) != 0x800f4178 ||
        m.word(sp + 0xdc) != 0x800f4240 || m.word(sp + 0x114) != 0x8014ce24)
        return;
    const auto weapon = m.word(sp + 0x104);
    using Held = layout::player::HeldWeaponPrefix;
    if (!Memory::contains(weapon, sizeof(Held)) || m.word(weapon + offsetof(Held, holder)) != m.player() ||
        !unsuppressed(m, m.word(weapon + offsetof(Held, weapon.properties)), volume))
        return;
    cpu.fpr[1] = Minimum / volume;
    ++counters.gunfire;
}

// Mirror BSEventGetEventMemoryBlock. The game owns all references, including
// cancellation and any event queued beyond the lifetime of its timer.
inline Address snapshot(Memory m) {
    const auto used = m.word(Pool + offsetof(Allocator, allocated));
    const auto block = m.word(Pool + offsetof(Allocator, freeHead));
    // Leave at least half the shared pool for other script events.
    if (used >= Blocks / 2 || !poolBlock(m, block))
        return 0;
    const auto next = m.word(block + offsetof(SoundBlock, freeLinkOrTag));
    if (next == block || !poolBlock(m, next))
        return 0;
    m.putWord(Pool + offsetof(Allocator, freeHead), next);
    m.putWord(Pool + offsetof(Allocator, allocated), used + 1);
    for (unsigned i = 0; i < sizeof(SoundBlock::threat); i += sizeof(std::uint32_t))
        m.putWord(block + i, m.word(Threat + i));
    const auto source = m.word(block + offsetof(npc::Threat, source));
    m.putWord(block + offsetof(SoundBlock, sourceIdentity), identity(m, source));
    // BSRegisterTimerEvent takes the first reference.
    m.putWord(block + offsetof(SoundBlock, references), 0);
    m.putWord(block + offsetof(SoundBlock, freeLinkOrTag), SoundTag);
    return block;
}

template <class Guest> void registerSound(Guest &cpu, Memory m) {
    const auto sp = cpu.gpr[1];
    // Only the accepted KEEP_EARLIER path from PropagateSoundToMe. A rejected
    // duplicate returns through a different call site and allocates nothing.
    if (cpu.lr != TimerAccepted || cpu.gpr[3] || cpu.gpr[27] || !soundEvent(cpu.gpr[28]) ||
        cpu.gpr[30] != 5 || cpu.gpr[31] != Threat ||
        !Memory::contains(sp, sizeof(events::RegistrationStack)) ||
        m.word(sp + offsetof(events::RegistrationStack, savedLR)) != 0x800f443c ||
        identity(m, cpu.gpr[29]) == ~0u)
        return;
    if (auto block = snapshot(m)) {
        cpu.gpr[31] = block;
        cpu.gpr[3] = 1; // DoWeOwnThisMemory
        ++counters.snapshots;
    } else {
        ++counters.fallbacks;
    }
}

inline void validateSource(Memory m, Address block) {
    if (!poolBlock(m, block) || m.word(block + offsetof(SoundBlock, freeLinkOrTag)) != SoundTag)
        return;
    const auto source = m.word(block + offsetof(npc::Threat, source));
    const auto saved = m.word(block + offsetof(SoundBlock, sourceIdentity));
    if (source && (saved == ~0u || saved != identity(m, source))) {
        m.putWord(block + offsetof(npc::Threat, source), 0);
        ++counters.staleSources;
    }
}

// The player loop already computed the gun-relative vector for the cone test.
// Replace only the world-origin length consumed by its five-unit comparison.
template <class Guest> void gunner(Guest &cpu, Memory m) {
    const auto sp = cpu.gpr[1];
    if (cpu.lr != GunnerRange || cpu.gpr[31] || cpu.fpr[25] != 5 ||
        !Memory::contains(sp, 0x58))
        return;
    const float x = m.number(sp + 0x48), y = m.number(sp + 0x4c), z = m.number(sp + 0x50);
    const float distance = std::sqrt(x * x + y * y + z * z);
    if (std::isfinite(distance)) {
        cpu.fpr[1] = distance;
        ++counters.distances;
    }
}

// A BSObject can be a spawned instance of the named mission trigger.
// FlexProp names are byte strings and need not be word-aligned.
template <std::size_t N>
inline bool triggerNamed(Memory m, Address script, const char (&expected)[N]) {
    if (!Memory::contains(script, sizeof(vm::Object)))
        return false;
    const auto trigger = m.word(script + vm::Trigger);
    if (!Memory::contains(trigger, sizeof(trig::Record)))
        return false;
    const auto props = m.word(trigger + trig::Properties);
    if (!Memory::contains(props, 4))
        return false;
    const auto name = m.word(props + offsetof(trig::FlexPrefix, name));
    return name >= 0x80000000 && name <= 0x81800000 - N &&
           !std::memcmp(m.ram + (name - 0x80000000), expected, N);
}

// Only the hostile hotel tank and the live town-square location in Fall
// of the Philippines. A selected actor always takes priority.
inline Address hotelTankScene(Memory m, Address ai, Address marker) {
    if (!Memory::contains(ai, sizeof(npc::TankAI)) || (m.word(ai + npc::Team) >> 16) != 0x0207 ||
        m.word(ai + offsetof(npc::Object, targetAI)))
        return 0;
    const auto scene = m.word(ai + offsetof(npc::TankAI, tankNode));
    if (!Memory::contains(scene, sizeof(npc::TankObject)) ||
        m.word(scene + offsetof(npc::TankObject, aiObject)) != ai ||
        !triggerNamed(m, m.word(ai + npc::ScriptObject), "AO_Mech_JPN_Tank_Church") ||
        !triggerNamed(m, marker, "AO_Location_Target_Town_Square_JPN") ||
        m.word(m.word(marker + vm::Trigger) + trig::Script) != marker || m.word(marker + vm::Subject))
        return 0;
    return scene;
}

// SearchNonAITargetsInFieldOfView passes a registered location on its stack.
// The actor search calls the same function from a different address.
template <class Guest> void tankArrival(Guest &cpu, Memory m) {
    constexpr float Range = 30.f, Arrival = 2.f;
    const auto sp = cpu.gpr[1], ai = cpu.gpr[3], point = cpu.gpr[4], marker = cpu.gpr[31];
    if (cpu.lr != MarkerSightReturn || cpu.fpr[1] != Range || cpu.gpr[5] || cpu.gpr[6] ||
        !Memory::contains(sp, 0x28) || point != sp + 24 || m.word(sp + 16) != marker)
        return;
    const auto scene = hotelTankScene(m, ai, marker);
    // Final arrival clears the path, speed and movement state, retaining pathDest.
    if (!scene || m.word(scene + offsetof(npc::TankObject, path)) ||
        m.number(scene + offsetof(npc::TankObject, pathSpeed)) != 0 ||
        m.word(scene + offsetof(npc::TankObject, pathState)) ||
        !(m.number(ai + offsetof(npc::Actor, health)) > 0) ||
        m.number(ai + offsetof(npc::Object, fieldOfViewListRange)) != Range)
        return;

    auto squared = [&](Address a, Address b) {
        const float x = m.number(a) - m.number(b);
        const float y = m.number(a + offsetof(npc::XYZ, y)) - m.number(b + offsetof(npc::XYZ, y));
        const float z = m.number(a + offsetof(npc::XYZ, z)) - m.number(b + offsetof(npc::XYZ, z));
        return x * x + y * y + z * z;
    };
    const Address position = ai + npc::Position, destination = scene + offsetof(npc::TankObject, pathDest);
    if (squared(position, destination) < Arrival * Arrival &&
        squared(destination, point) <= Range * Range && squared(position, point) > Range * Range) {
        // The marker is in range from the endpoint. Allow just this distance
        // check to pass. The actual turret still supplies the cone and sight rays.
        cpu.fpr[1] = Range + Arrival;
        ++counters.tankArrivals;
    }
}

// CAITankObject::Update tests only the actor pointer. ChooseTargetByID
// also accepts a location, which sets both aim vectors and clears the actor.
inline bool hotelTankAim(Memory m, Address ai) {
    if (!Memory::contains(ai, sizeof(npc::TankAI)) || m.word(ai + offsetof(npc::Object, nonAI)) != 1 ||
        !(m.word(ai + offsetof(npc::Object, statusFlags)) & 2) ||
        !hotelTankScene(m, ai, m.word(ai + offsetof(npc::Object, targetScript))))
        return false;
    for (unsigned i : {0u, 4u, 8u})
        if (!std::isfinite(m.number(ai + offsetof(npc::Object, targetMotion) + i)) ||
            !std::isfinite(m.number(ai + offsetof(npc::Object, modifiedPosition) + i)))
            return false;
    return true;
}

// The query reads +0x38 directly. Only Enter/Exit read the count at +0x3c.
// For mixed overlaps store a tag, up to six prior IDs and the depth in that
// word. A single ID (including repeated entries) keeps the ordinary count.
inline bool area(Memory m, Address buddy, unsigned id, bool enter) {
    if (!Memory::contains(buddy, sizeof(npc::BuddyFollow)))
        return false;
    constexpr unsigned Tag = 0x60000000;
    const auto current = m.word(buddy + offsetof(npc::BuddyFollow, teleportArea));
    const auto raw = m.word(buddy + offsetof(npc::BuddyFollow, teleportAreaCount));
    const bool packed = (raw >> 28) == (Tag >> 28);
    const auto depth = packed ? raw & 15 : raw;
    std::array<unsigned, 7> ids{};
    if ((!packed && !zonesEnabled) || !depth || depth > ids.size() || !current || current > 15)
        return false;
    if (!id || id > 15 || (enter && depth == ids.size())) {
        // Restore the native representation before an unsupported transition.
        if (packed)
            m.putWord(buddy + offsetof(npc::BuddyFollow, teleportAreaCount), depth);
        return false;
    }
    if (!packed && id == current)
        return false;
    ids.fill(current);
    if (packed) {
        for (unsigned i = 0; i + 1 < depth; ++i)
            ids[i] = (raw >> (4 * (i + 1))) & 15;
    }
    auto count = depth;
    if (enter) {
        ids[count++] = id;
        ++counters.overlaps;
    } else {
        auto pos = count;
        while (pos && ids[pos - 1] != id)
            --pos;
        if (!pos)
            return true; // unmatched exit must not consume another area's entry
        std::move(ids.begin() + pos, ids.begin() + count, ids.begin() + pos - 1);
        --count;
    }
    const auto active = count ? ids[count - 1] : ~0u;
    unsigned history = 0;
    bool mixed = false;
    for (unsigned i = 0; i + 1 < count; ++i) {
        mixed |= ids[i] != active;
        history |= ids[i] << (4 * (i + 1));
    }
    m.putWord(buddy + offsetof(npc::BuddyFollow, teleportArea), active);
    m.putWord(buddy + offsetof(npc::BuddyFollow, teleportAreaCount), mixed ? Tag | history | count : count);
    return true;
}

template <class Guest> bool intercept(Guest &cpu) {
    if (!play::session || !play::session->logical || !cpu.ram || cpu.ram_size < 0x1800000 ||
        cpu.exception)
        return false;
    Memory m{cpu.ram};
    if (!m.player() || m.word(layout::player::Multiplayer))
        return false;
    const auto record = cpu.gpr[31];
    switch (cpu.pc) {
    case HearingRange:
        if (gunfireEnabled)
            closeGunfire(cpu, m);
        break;
    case TimerAccepted:
        if (hearingEnabled)
            registerSound(cpu, m);
        break;
    case TriggerEvent:
        if (cpu.lr == 0x8011dfdc && soundEvent(cpu.gpr[4]) &&
            Memory::contains(record, sizeof(events::Timer)) &&
            m.word(record + offsetof(events::Timer, ownsMemory)) == 1 &&
            m.word(record + offsetof(events::Timer, context)) == cpu.gpr[5])
            validateSource(m, cpu.gpr[5]);
        break;
    case ProcessEvent:
        if (cpu.lr == ProcessEvent && Memory::contains(record, sizeof(events::Queued)) &&
            soundEvent(m.word(record + offsetof(events::Queued, number)) >> 16) &&
            m.word(record + offsetof(events::Queued, ownsMemory)) == 1)
            validateSource(m, m.word(record + offsetof(events::Queued, context)));
        break;
    case FieldOfView:
        if (tankArrivalEnabled)
            tankArrival(cpu, m);
        break;
    case TankAfterStatus:
        if (tankAimEnabled && cpu.lr == TankAfterStatus && hotelTankAim(m, record)) {
            // Skip the actor-only guard. Run the original flag check and
            // both vector copies, leaving target identity and firing to the game.
            cpu.downcount -= 9;
            cpu.pc = TankCheckFlag;
            ++counters.tankAims;
            return true;
        }
        break;
    case GunnerRange:
        if (gunnerEnabled)
            gunner(cpu, m);
        break;
    case EnterArea:
    case ExitArea:
        if (cpu.lr == (cpu.pc == EnterArea ? 0x80117d54u : 0x80117e48u) &&
            area(m, cpu.gpr[3], cpu.gpr[4], cpu.pc == EnterArea)) {
            cpu.pc = cpu.lr;
            return true;
        }
        break;
    }
    return false; // continue the original translated instruction
}
} // namespace enhanced::behavior
