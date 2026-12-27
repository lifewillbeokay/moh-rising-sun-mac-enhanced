// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Companions.hpp"
#include "Navigation.hpp"
#include "Scenery.hpp"
#include "TriggerLayout.hpp"

namespace enhanced::cover {
using play::Memory;
namespace npc = layout::ai;
using navigation::Address;

// GR8E69 revision 0, after the original per-candidate test and before the
// search records its best distance. Rejecting a candidate here allows the
// existing loop to consider other points without changing occupancy or scores.
constexpr Address Provided = 0x800f2f60, Blocked = 0x800f2b48;
constexpr bool boundary(Address pc) { return pc == Provided || pc == Blocked; }
inline bool enabled = true;
struct Counters {
    unsigned checked = 0, rejected = 0, alternatives = 0, laneHolds = 0;
};
inline Counters counters;

// GetModifiedPosition has already called GetStyle. Use the same cached field
// offset and length-checked trigger data rather than the raw map marker.
inline unsigned style(Memory m, Address trigger) {
    namespace t = layout::trigger;
    if (!Memory::contains(trigger, sizeof(t::Record)) || !m.word(0x8031cf24))
        return 0;
    const auto data = m.word(trigger + t::Properties), offset = m.word(0x8031cf20);
    constexpr unsigned payload = sizeof(t::FlexPrefix);
    constexpr unsigned fieldEnd = payload + sizeof(Address);
    if (!Memory::contains(data, t::Basis) || offset > 0x1000 || (offset & 3) ||
        m.word(data + offsetof(t::FlexPrefix, recordSize)) < fieldEnd + offset ||
        !Memory::contains(data, fieldEnd + offset))
        return 0;
    return m.word(data + payload + offset);
}

// Re-read the current search's best marker, never an earlier frame's goal.
// GetModifiedPosition offsets standing side peeks along and across GetFront
// (the second FlexProp basis vector). Low peeks and legacy data stay native.
inline bool standingPoint(Memory m, Address marker, navigation::Point &out) {
    namespace t = layout::trigger;
    const unsigned pose = style(m, marker);
    if ((pose != 1 && pose != 2) || !(m.word(marker + t::Flags) & t::Flex) ||
        !navigation::trigger(m, marker, out))
        return false;
    const auto f = navigation::read(m, m.word(marker + t::Properties) + offsetof(t::FlexPrefix, basis[1]));
    if (!f.valid() || std::abs(f.x * f.x + f.y * f.y + f.z * f.z - 1) > 0.01f)
        return false;
    const float side = pose == 1 ? 0.25f : -0.25f;
    out.x += side * f.y - 0.275f * f.x;
    out.y -= side * f.x + 0.275f * f.y;
    out.z -= 0.025f * f.z;
    return out.valid();
}

// r24 is already a guest-approved choice for this target, zone and approach.
// Keep it only when the replacement would stand in a clear, aimed shot and
// saves at most a metre. Never manufacture a second choice or move an actor.
inline bool keepOutsideAim(Memory m, Address ai, Address best, Address candidate,
                           navigation::Point feet, float scale) {
    namespace player = layout::player;
    namespace world = layout::world;
    const auto p = m.player(), level = m.progress().level;
    if (!p || !companions::followEnabled || !companions::yieldEnabled ||
        !companions::supportedLevel(level) ||
        m.leavingLevel() || !(m.pathFlags(p) & (0x8000 | 0x08000000)) ||
        !companions::awareness::playing(m, p) || !companions::buddy(m, ai) ||
        !companions::awareness::follower(m, ai, p) || m.word(ai + npc::State) != 4 ||
        m.word(ai + companions::Offset + npc::MovingAway) || m.word(ai + npc::NextBehavior) ||
        (m.word(ai + npc::CurrentBehavior) && !companions::usingRifle(m, ai)))
        return false;
    const auto enemy = m.word(ai + offsetof(npc::Object, targetAI));
    if (!m.word(ai + offsetof(npc::Object, visible)) || !Memory::contains(enemy, sizeof(npc::Actor)) ||
        m.word(enemy + npc::Team) >> 16 != 0x0204 || !(m.number(enemy + offsetof(npc::Actor, health)) > 0))
        return false;

    const auto eye = navigation::read(m, p + player::CameraEye);
    const auto front = navigation::read(m, p + player::CameraForward);
    navigation::Point previous, current;
    if (!companions::blocks(eye, front, feet, 5.5f) || !standingPoint(m, best, previous) ||
        !standingPoint(m, candidate, current) || navigation::distance(current, feet) > 0.01f)
        return false;
    auto origin = navigation::read(m, ai + npc::Position);
    origin.z += 0.5f; // ChooseCoverPoint's distance origin
    const float extra = navigation::distance(origin, previous) - navigation::distance(origin, feet);
    const float horizontal = front.x * front.x + front.y * front.y;
    const float side = (previous.x - eye.x) * front.y - (previous.y - eye.y) * front.x;
    const float t = ((feet.x - eye.x) * front.x + (feet.y - eye.y) * front.y) / horizontal;
    const float z = eye.z + t * front.z;
    if (!(extra >= 0 && extra <= 1) || std::abs(previous.z - feet.z) > 0.5f ||
        side * side < 0.65f * 0.65f * horizontal || z - feet.z > 1.6f * scale ||
        z - feet.z < 0.5f * scale)
        return false;
    const auto volume = m.word(world::WorldSlot);
    if (!Memory::contains(volume, sizeof(world::WorldPrefix)) || !m.word(volume + offsetof(world::WorldPrefix, count)))
        return false;
    // A wall between the player and the marker protects that cover choice.
    // Require successful queries, including at the alternative itself.
    if (!scenery::detail::Sweep{m, {eye.x, eye.y, eye.z},
                                {eye.x + t * front.x, eye.y + t * front.y, z}, 0.04f}.clear())
        return false;
    for (float h : {0.90f, 1.25f}) {
        const scenery::detail::Vec at{previous.x, previous.y, previous.z + h * scale};
        if (!scenery::detail::Sweep{m, at, at, 0.25f * scale}.clear())
            return false;
    }
    return true;
}

template <class Guest> bool intercept(Guest &cpu) {
    if (!enabled || !play::session || !play::session->logical || !cpu.ram ||
        cpu.ram_size < 0x1800000 || cpu.exception || !boundary(cpu.pc) || cpu.lr != cpu.pc)
        return false;
    // ChooseCoverPointByType requires ProvidesCover, whereas the untargeted
    // GetClosestUsableCoverPoint path requires !IsBlocked.
    const bool targeted = cpu.pc == Provided;
    if (cpu.gpr[3] != unsigned(targeted))
        return false;
    Memory m{cpu.ram};
    const Address ai = cpu.gpr[targeted ? 26 : 27], stack = cpu.gpr[1];
    if (!m.player() || m.word(layout::player::Multiplayer) || m.progress().mission != 1 ||
        !Memory::contains(ai, sizeof(npc::SoldierAI)) || !Memory::contains(stack, 20))
        return false;
    const auto kind = m.word(ai + npc::Team) >> 16, actor = m.word(ai + npc::SceneNode);
    if ((kind != 0x0104 && kind != 0x0204) || !Memory::contains(actor, npc::ScaleEnd) ||
        !(m.number(ai + offsetof(npc::Actor, health)) > 0))
        return false;
    // Only fresh, autonomous soldier choices. Leave active or pending scripts,
    // forced cover and the current cover point's usefulness checks alone.
    const Address script = ai + offsetof(npc::SoldierAI, scripted);
    const Address behavior = ai + offsetof(npc::SoldierAI, cover);
    if (m.word(ai + npc::CurrentBehavior) == script ||
        m.word(script + offsetof(npc::Scripted, pendingScript)) || m.word(script + offsetof(npc::Scripted, active)) ||
        m.word(behavior + npc::Owner) != ai || !m.word(behavior + npc::Enabled) ||
        m.word(behavior + npc::Table) != 0x802e8180 ||
        m.word(behavior + offsetof(npc::Cover, coverScript)) || m.word(behavior + offsetof(npc::Cover, forced)))
        return false;

    const auto pose = style(m, cpu.gpr[targeted ? 30 : 31]);
    const float scale = m.number(actor + offsetof(npc::SoldierObject, scale));
    const auto feet = navigation::read(m, stack + 8);
    if (!feet.valid() || !(scale >= 0.75f && scale <= 1.25f) || pose < 1 || pose > 5)
        return false;

    // Side peeks (1/2) need standing room. Upward peeks (3–5) can idle low
    // behind the obstacle, so require torso clearance only. The samples are
    // conservative approximations, not changes to movement or weapon hitboxes.
    ++counters.checked;
    const float radius = 0.25f * scale;
    if (!scenery::clearAt(m, feet, 0.90f * scale, radius) ||
        (pose <= 2 && !scenery::clearAt(m, feet, 1.25f * scale, radius))) {
        cpu.gpr[3] = !targeted;
        ++counters.rejected;
    } else if (targeted && kind == 0x0104 && cpu.gpr[24] && cpu.gpr[24] != cpu.gpr[30]) {
        ++counters.alternatives;
        if (keepOutsideAim(m, ai, cpu.gpr[24], cpu.gpr[30], feet, scale)) {
            cpu.gpr[3] = 0;
            ++counters.laneHolds;
        }
    }
    return false; // Execute the original comparison with the filtered result.
}
} // namespace enhanced::cover
