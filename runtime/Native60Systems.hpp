// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Dispatch.hpp"
#include "Play.hpp"

namespace enhanced::native60::systems {
// GR8E69 rev 0. CBehavior::Update, returning from the virtual frequency
// query during CAIObject::UpdateHeuristics. Forced updates bypass this call.
inline constexpr uint32_t FrequencyReturn = 0x800e2898, UpdateReturn = 0x800da09c;
// CPlayerObject::BeginUpdate, after reading the forward axis.
inline constexpr uint32_t MovementReturn = 0x800af480;
inline constexpr bool boundary(uint32_t pc) { return pc == FrequencyReturn || pc == MovementReturn; }

// Leave dispatch, branching and all writes to the original functions.
template <class Guest> inline void observe(Guest &cpu) {
    using Behavior = layout::ai::Behavior;
    const auto *s = play::session;
    if (!s || !s->native60Active || !s->single || !dispatch::active || !cpu.ram ||
        cpu.ram_size < 0x01800000 || cpu.exception || cpu.host_call || cpu.lr != cpu.pc)
        return;
    play::Memory m{cpu.ram};
    if (cpu.pc == MovementReturn) {
        // On ground the game assigns a velocity. In the air it *adds* a
        // steering impulse per update. Scale both axes before the original
        // horizontal speed clamp. r17 is onGround, f27 is elapsed fields.
        constexpr unsigned Climbing = 0x00800000, ForcedMovement = 0x00020000;
        const auto player = cpu.gpr[31];
        if (cpu.fpr[27] == 1 && cpu.gpr[17] == 0 && cpu.fpr[30] == 1.f / 127 &&
            player && player == m.player() && m.onFoot(player) &&
            !(m.pathFlags(player) & (Climbing | ForcedMovement))) {
            cpu.fpr[29] *= 0.5; // normalized lateral axis
            cpu.fpr[30] *= 0.5; // factor for the pending forward axis
        }
        return;
    }
    if (cpu.pc != FrequencyReturn || cpu.gpr[26] != 1 || cpu.gpr[27] != 0)
        return;

    // The game tests elapsed > frequency and resets to zero. In two-field
    // updates, thresholds 10 and 60 therefore fire at 12 and 62. At one field
    // defer only the early comparison. Frequency 1 already fires at 2.
    const auto frequency = cpu.gpr[3], behavior = cpu.gpr[31], stack = cpu.gpr[1];
    if ((frequency == 10 || frequency == 60) &&
        m.contains(behavior, sizeof(Behavior)) &&
        m.word(behavior + offsetof(Behavior, frames)) == frequency + 1 &&
        m.word(behavior + offsetof(Behavior, enabled)) == 1 &&
        m.contains(cpu.gpr[29], sizeof(layout::ai::Object)) &&
        m.word(behavior + offsetof(Behavior, owner)) == cpu.gpr[29] &&
        m.contains(stack, 24) && m.word(stack + 20) == UpdateReturn)
        ++cpu.gpr[3];
}
} // namespace enhanced::native60::systems
