// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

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
    unsigned checked = 0, rejected = 0;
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
    }
    return false; // Execute the original comparison with the filtered result.
}
} // namespace enhanced::cover
