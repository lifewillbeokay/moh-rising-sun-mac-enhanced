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
inline constexpr uint32_t ScheduleUpdate = 0x8011e914, ScriptTime = 0x80326d58;
inline constexpr uint32_t ShakeCamera = 0x800b4470, MountedReturn = 0x800aed94;
inline constexpr uint32_t ThreatUpdate = 0x800f3ad4, SoldierReturn = 0x800dd8bc;
inline constexpr bool boundary(uint32_t pc) {
    return pc == FrequencyReturn || pc == MovementReturn || pc == ScheduleUpdate ||
           pc == ShakeCamera || pc == ThreatUpdate;
}

template <class Guest> inline bool active(const Guest &cpu) {
    const auto *s = play::session;
    return s && s->native60Active && s->single && dispatch::active && cpu.ram &&
           cpu.ram_size >= 0x01800000 && !cpu.exception && !cpu.host_call;
}

inline bool wholeField(float time) {
    return time >= 0 && time < 16777216.f && time == float(uint32_t(time));
}

inline bool playing(play::Memory m, uint32_t player) {
    return player && !m.inMenu() && !m.letterboxed(player) && !m.dying(player) &&
           !m.leavingLevel() && !m.progress().won;
}

// CAISoldierObject passes elapsed fields, but CAIThreatEvaluation::Update
// subtracts 0.01 per call. Keep the original floating-point subtraction
// and strict expiry test together, once per two fields after BSUpdateTimer.
template <class Guest> inline bool deferThreat(Guest &cpu) {
    using namespace layout::ai;
    if (cpu.pc != ThreatUpdate || cpu.lr != SoldierReturn || !active(cpu) ||
        cpu.fpr[1] != 1 || cpu.fpr[31] != 1)
        return false;
    play::Memory m{cpu.ram};
    const auto soldier = cpu.gpr[31], list = cpu.gpr[3];
    if (!m.contains(soldier, sizeof(SoldierAI)) || list != soldier + offsetof(SoldierAI, threats) ||
        m.word(list + offsetof(ThreatEvaluation, owner)) != soldier ||
        m.word(list + offsetof(ThreatEvaluation, count)) > 15 || m.number(0x802c51ec) != 1)
        return false;
    const float time = m.number(ScriptTime);
    if (!wholeField(time) || !(uint32_t(time) & 1) || !playing(m, m.player()))
        return false;
    cpu.pc = cpu.lr;
    --cpu.downcount;
    return true;
}

// Only the mounted BeginUpdate caller runs once per logical update.
// AttemptUpdateFacing already runs in one-field physics slices.
struct Shake {
    float current, target, scale, unused, fade, duration, elapsed, rate;
    uint32_t table;
};
struct ShakePlayer {
    std::byte beforeOffsets[0x284];
    float pitchOffset, yawOffset;
    std::byte beforeShake[0xd58 - 0x28c];
    Shake foreground, background;
};
static_assert(sizeof(Shake) == 36 && offsetof(Shake, rate) == 28);
static_assert(offsetof(ShakePlayer, background) == 0xd7c);
template <class Guest> inline bool mountedShake(Guest &cpu) {
    if (cpu.pc != ShakeCamera || cpu.lr != MountedReturn || !active(cpu) ||
        cpu.fpr[1] != 1 || cpu.fpr[27] != 1)
        return false;
    play::Memory m{cpu.ram};
    const auto player = m.player();
    if (!playing(m, player) || player != cpu.gpr[3] || player != cpu.gpr[31] ||
        cpu.gpr[4] != player + offsetof(ShakePlayer, pitchOffset) ||
        cpu.gpr[5] != player + offsetof(ShakePlayer, yawOffset) ||
        !(m.pathFlags(player) & 0x8000) || m.number(0x802c51ec) != 1) // g_numTicks before slow motion
        return false;
    const auto shaking = [&](unsigned offset) {
        return m.number(player + offset + offsetof(Shake, current)) != 0 ||
               m.number(player + offset + offsetof(Shake, rate)) != 0;
    };
    if (!shaking(offsetof(ShakePlayer, foreground)) && !shaking(offsetof(ShakePlayer, background)) &&
        !(m.word(player + offsetof(play::PlayerPrefix, flags)) & 0x02000000))
        return false; // Let the original clear both offsets immediately.

    // The timer has advanced by now. Hold the current offsets between
    // two-field boundaries. Feed the original a full pair on the boundary
    // so it owns the fade and consumes exactly one pair of random impulses.
    const float time = m.number(ScriptTime);
    if (!wholeField(time) || time == 0)
        return false;
    if (!(uint32_t(time) & 1)) {
        cpu.fpr[1] = 2;
        return false;
    }
    cpu.pc = cpu.lr;
    --cpu.downcount;
    return true;
}

// BSSchedule::Update counts invocations. Each target-search batch can
// test five soldiers and request a randomized reaction timer for each hit.
// Keep sight, target checks and corpse searches on the two-field cadence.
// Range, proximity and position triggers still run on every update.
struct Schedule {
    uint32_t active, count, head, callback, frame, interval, limit;
};
static_assert(sizeof(Schedule) == 28 && offsetof(Schedule, frame) == 16);
template <class Guest> inline bool deferSchedule(Guest &cpu) {
    // BSUtilUpdate holds its clamped delta in f31 across BSUpdateBIFuncs.
    // Every two-field update crosses a boundary, regardless of the phase.
    if (cpu.pc != ScheduleUpdate || cpu.fpr[31] != 1 || !active(cpu))
        return false;
    const auto schedule = cpu.gpr[3], stack = cpu.gpr[1];
    play::Memory m{cpu.ram};
    uint32_t callback, interval;
    if (schedule == 0x80326224 && cpu.lr == 0x800f9584 && m.word(schedule + offsetof(Schedule, limit)) == 5) {
        callback = 0x8011ab0c; // DoTargetSearch
        interval = 1;
    } else if (schedule == 0x80326240 && cpu.lr == 0x800f9590) {
        callback = 0x8011ac10; // DoTargetCheck
        interval = 7;
    } else if (schedule == 0x8032625c && cpu.lr == 0x800f959c) {
        callback = 0x8011ae78; // DoCorpseSearch
        interval = 29;
    } else {
        return false;
    }
    if (!m.contains(stack, 16) || m.word(stack + 12) != 0x800f8a6c ||
        m.word(schedule + offsetof(Schedule, active)) != 1 ||
        m.word(schedule + offsetof(Schedule, callback)) != callback ||
        m.word(schedule + offsetof(Schedule, interval)) != interval ||
        m.word(schedule + offsetof(Schedule, frame)) >= interval)
        return false;

    // BSUpdateTimer runs next. Its saved pre-update time supplies phase
    // across restores and missed retraces, without a host-side counter.
    const float time = m.number(ScriptTime);
    if (!wholeField(time) || (uint32_t(time) & 1) || !playing(m, m.player()))
        return false;
    cpu.pc = cpu.lr;
    --cpu.downcount;
    return true;
}

// Leave dispatch, branching and all writes to the original functions.
template <class Guest> inline void observe(Guest &cpu) {
    using Behavior = layout::ai::Behavior;
    if (!active(cpu) || cpu.lr != cpu.pc)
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
