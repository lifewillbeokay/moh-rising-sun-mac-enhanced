// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Navigation.hpp"
#include "Progression.hpp"
#include <cstdio>
#include <cstdlib>

namespace enhanced::companions::awareness {
using Soldier = npc::SoldierObject;
using Slot = npc::ThreatSlot;
constexpr Address UpdateAnimation = 0x800a3428, SoldierReturn = 0x800bc96c;
inline bool enabled = !std::getenv("RISING_SUN_ORIGINAL_AWARENESS");

inline bool playing(Memory m, Address p) {
    using Player = layout::player::PlayerPrefix;
    if (m.inMenu() || !(m.number(p + offsetof(Player, deathTimer)) <= 0))
        return false;
    if (!(m.pathFlags(p) & 0x8000))
        return m.onFoot(p);
    if (m.letterboxed(p) ||
        (m.word(p + offsetof(Player, flags)) & 0xa0000000u) != 0x80000000u || (m.pathFlags(p) & 0x200) ||
        (m.word(p + offsetof(Player, lookAtActive)) && m.number(p + offsetof(Player, lookAtTime)) > 0))
        return false;
    return Memory::contains(m.word(p + offsetof(Player, mountedWeapon)), sizeof(layout::player::FiringWeaponPrefix));
}

// During a guest retreat the current behavior and stopped flag change,
// but authority to move must still belong to this player's follower.
inline bool follower(Memory m, Address ai, Address p) {
    const auto follow = ai + offsetof(npc::SoldierAI, follow);
    return Memory::contains(ai, sizeof(npc::SoldierAI)) &&
           m.word(follow + npc::Enabled) && !m.word(follow + npc::CantReach) &&
           m.word(ai + offsetof(npc::Object, zoneMode)) == 1 && m.word(ai + offsetof(npc::Object, zoneNode)) == p &&
           m.number(ai + offsetof(npc::Actor, health)) > 0 && m.word(ai + npc::OnNetwork) &&
           !m.word(ai + offsetof(npc::Object, nonAI)) && !m.word(ai + offsetof(npc::Object, targetScript)) &&
           !m.word(ai + offsetof(npc::SoldierAI, cover.forced)) &&
           !m.word(ai + offsetof(npc::SoldierAI, cover.coverScript));
}

inline bool idle(Memory m, Address ai, Address p) {
    const auto follow = ai + offsetof(npc::SoldierAI, follow);
    return follower(m, ai, p) && m.word(follow + offsetof(npc::BuddyFollow, stopped)) &&
           !m.word(follow + npc::MovingAway) && m.word(ai + npc::State) == 3 &&
           !m.word(ai + npc::WalkType) && !m.word(ai + npc::CurrentBehavior) &&
           !m.word(ai + npc::NextBehavior) && !m.word(ai + npc::Cookie) &&
           !m.word(ai + offsetof(npc::Object, targetAI)) &&
           !m.word(ai + offsetof(npc::Object, visible)) && !m.word(ai + offsetof(npc::Object, lastSeenSet));
}

inline bool activeReport(Memory m, Address slot) {
    // MakeNoise passes IsPointOnNetwork as a word. Both values are audible.
    const float score = m.number(slot + offsetof(Slot, score));
    return m.word(slot + offsetof(Slot, used)) == 1 && std::isfinite(score) && score > 0 &&
           m.word(slot + offsetof(Slot, threat.directed)) <= 1 &&
           navigation::read(m, slot + offsetof(Slot, threat.position)).valid();
}

inline Address topReport(Memory m, Address ai) {
    const auto top = m.word(ai + offsetof(npc::SoldierAI, threats.mostImportant));
    const Address first = ai + offsetof(npc::SoldierAI, threats.slots);
    if (top - first >= sizeof(npc::ThreatEvaluation::slots) || (top - first) % sizeof(Slot) ||
        m.word(ai + offsetof(npc::SoldierAI, threats.owner)) != ai ||
        m.word(ai + offsetof(npc::SoldierAI, threats.script)) != m.word(ai + npc::ScriptObject) ||
        !activeReport(m, top))
        return 0;
    return top;
}

// Call with an active slot belonging to this listener. ReactToThreat sets
// reacted after the walk decision, so only a later turn requires that bit.
inline Address gunfireSource(Memory m, Address ai, Address slot) {
    if (m.word(slot + offsetof(Slot, threat.type)) != 6)
        return 0;
    const auto from = navigation::read(m, ai + npc::Position);
    const auto report = navigation::read(m, slot + offsetof(Slot, threat.position));
    const float gap = navigation::distance(from, report);
    // Allow about 45 updates of score decay while the soldier finishes a hit.
    const float base = m.word(slot + offsetof(Slot, threat.directed)) ? 6.f : 2.f;
    const float initial = base + std::min(gap * gap, 10000.f) * 0.0001f;
    const float score = m.number(slot + offsetof(Slot, score));
    if (!std::isfinite(gap) || score < initial - 0.45f)
        return 0;
    const auto source = m.word(slot + offsetof(Slot, threat.source));
    if (!Memory::contains(source, sizeof(layout::script::Object)) ||
        m.word(source + layout::script::Identity) == ~0u)
        return 0;
    auto actor = m.word(npc::FirstActor);
    for (unsigned i = 0; actor && i < 128; ++i, actor = m.word(actor + npc::NextGlobal)) {
        if (!Memory::contains(actor, npc::IdentityEnd))
            return 0;
        if (m.word(actor + npc::ScriptObject) != source)
            continue;
        if ((m.word(actor + npc::Team) >> 16) != 0x0204 || !Memory::contains(actor, sizeof(npc::Actor)) ||
            !(m.number(actor + offsetof(npc::Actor, health)) > 0))
            return 0;
        return actor;
    }
    return 0;
}

// Turning additionally requires a shooter still firing on this buddy.
inline bool incoming(Memory m, Address ai, Address slot) {
    const auto actor = gunfireSource(m, ai, slot);
    if (!actor)
        return false;
    const auto report = navigation::read(m, slot + offsetof(Slot, threat.position));
    const float range = m.number(ai + offsetof(npc::Object, fieldOfViewListRange));
    return std::isfinite(range) && navigation::distance(navigation::read(m, ai + npc::Position), report) <= range &&
           m.word(actor + offsetof(npc::Object, visible)) && m.word(actor + offsetof(npc::Object, targetAI)) == ai &&
           !m.word(actor + offsetof(npc::Object, nonAI)) &&
           navigation::distance(navigation::read(m, actor + npc::Position), report) <= 2.f;
}

inline Address gunfire(Memory m, Address ai) {
    const auto top = topReport(m, ai);
    if (!top || m.word(top + offsetof(Slot, reacted)) != 1)
        return 0;
    const auto type = m.word(top + offsetof(Slot, threat.type));
    if (type == 6)
        return incoming(m, ai, top) ? top : 0;
    // A report sourced by the buddy nearby gives no useful shooter
    // bearing. Only in that case consult a secondary gunfire report.
    if (type != 1 || m.word(top + offsetof(Slot, threat.source)) != m.word(ai + npc::ScriptObject) ||
        !(navigation::distance(navigation::read(m, top + offsetof(Slot, threat.position)),
                               navigation::read(m, ai + npc::Position)) <= 2.f))
        return 0;
    const Address first = ai + offsetof(npc::SoldierAI, threats.slots);
    Address best = 0;
    float score = 0;
    for (Address slot = first; slot < first + sizeof(npc::ThreatEvaluation::slots); slot += sizeof(Slot)) {
        const float value = m.number(slot + offsetof(Slot, score));
        if (value > score && m.word(slot + offsetof(Slot, threat.type)) == 6 && activeReport(m, slot) &&
            incoming(m, ai, slot)) {
            best = slot;
            score = value;
        }
    }
    return best;
}

inline void listen(Memory m, Address soldier, Address ai, Address player) {
    if (m.word(ai + npc::SceneNode) != soldier ||
        m.word(soldier + offsetof(Soldier, script)) != m.word(ai + npc::ScriptObject) ||
        !idle(m, ai, player) || !playing(m, player))
        return;
    const auto state = m.word(soldier + offsetof(Soldier, stateName));
    const auto callback = m.word(soldier + offsetof(Soldier, animCallback));
    const bool waiting = callback == 0 && progression::named(m, state, "AI/AlertIdling/AlertLow:Alert");
    // The finished hit can retain its name after leaving cover. Accept
    // only the idle and forward paths verified to consume this request.
    const bool recovered = (callback == 0 || (callback == 1 && !m.word(soldier + offsetof(Soldier, locomotionType)))) &&
                           m.word(soldier + offsetof(Soldier, stateDone)) == 1 &&
                           progression::named(m, state, "AI/HitsDeaths/HitReactions");
    if (m.word(soldier + offsetof(Soldier, moveTargetPending)) || m.word(soldier + offsetof(Soldier, turnAnglePending)) ||
        m.word(soldier + offsetof(Soldier, pendingCallback)) != ~0u ||
        m.word(soldier + offsetof(Soldier, hurtling)) || m.word(soldier + offsetof(Soldier, attached)) ||
        (!waiting && !recovered))
        return;
    const auto slot = gunfire(m, ai);
    if (!slot)
        return;
    const auto from = navigation::read(m, ai + npc::Position);
    const auto report = navigation::read(m, slot + offsetof(Slot, threat.position));
    const auto yaw = m.number(soldier + offsetof(Soldier, yaw));
    const float gap = xy(from, report);
    // A five-degree tolerance absorbs idle movement around the heard bearing.
    if (!(gap > 0.1f && std::abs(yaw) <= 3.14159274f) ||
        (report.y - from.y) * std::cos(yaw) - (report.x - from.x) * std::sin(yaw) >= 0.9961947f * gap)
        return;
    // SetMoveTarget's one-shot request. The active path callback applies the
    // game's rate-limited yaw and clears the flag, without issuing a walk.
    navigation::write(m, soldier + offsetof(Soldier, moveTarget), report);
    m.putWord(soldier + offsetof(Soldier, moveTargetPending), 1);
    if (play::session && play::session->profiling)
        std::fprintf(stderr, "[awareness] update=%u buddy=%08x source=%08x yaw=%.3f\n", play::session->logical.load(),
                     ai, m.word(slot + offsetof(Slot, threat.source)), yaw);
}
} // namespace enhanced::companions::awareness
