// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CompanionAwareness.hpp"
#include "Navigation.hpp"
#include "Progression.hpp"
#include "ScriptLayout.hpp"

namespace enhanced::companions {
namespace vm = layout::script;
using navigation::floorHeight;
using npc::BuddyFollow;

// GR8E69 rev 0, CBuddyFollowBehavior. Only the six missions with BuddyFollow.
constexpr Address Enable = 0x800e5230, Disable = 0x800e5278, Bump = 0x800e5698,
                  Chase = 0x800fb320, ChaseResult = 0x800fb330,
                  CoverScore = 0x800f11fc, MovePoint = 0x800fb630, WalkResult = 0x800fb63c,
                  ScoredDistance = 0x800e55f4, Vision = 0x800d88a4, Follow = 0x802c3458,
                  Clock = navigation::AIClock, FirstAI = navigation::FirstActor;
constexpr Address Offset = offsetof(npc::SoldierAI, follow), Rifle = offsetof(npc::SoldierAI, rifle),
                  Cover = offsetof(npc::SoldierAI, cover);
constexpr bool boundary(Address pc) {
    return pc == Enable || pc == Disable || pc == Bump || pc == ScoredDistance ||
           pc == CoverScore || pc == Chase || pc == MovePoint ||
           pc == navigation::Retreat || pc == awareness::UpdateAnimation;
}
constexpr bool supportedLevel(unsigned level) {
    return level == 3 || level == 4 || level == 5 || level == 7 || level == 8 || level == 9;
}

inline bool retryEnabled = true, yieldEnabled = true, followEnabled = true;
struct Counters {
    unsigned expired = 0, retries = 0, checks = 0, yields = 0, steps = 0;
    unsigned yieldStarts = 0, yieldMoves = 0, yieldClears = 0, yieldTimeouts = 0, yieldRetries = 0;
    unsigned braked = 0, coverZones = 0, investigations = 0, pursuits = 0, advances = 0;
};
inline Counters counters;

inline bool buddy(Memory m, Address ai) {
    if (!Memory::contains(ai, Offset + sizeof(BuddyFollow)) || m.word(ai + Offset + npc::Owner) != ai ||
        m.word(ai + Offset + npc::Table) != 0x802e7d28 || m.word(ai + npc::Team) >> 16 != 0x0104)
        return false;
    const auto script = m.word(ai + npc::ScriptObject), follow = m.word(Follow);
    return Memory::contains(script, sizeof(vm::Object)) && m.word(script + vm::Identity) != ~0u &&
           Memory::contains(follow, sizeof(vm::Object)) && m.word(follow + vm::Identity) != ~0u &&
           progression::named(m, m.word(follow + offsetof(vm::Object, scriptClass)) +
                                  offsetof(vm::ClassPrefix, nameArea), "BuddyFollow");
}

// Two convex cells cover the segment iff the point leaving the first
// is already inside the second. Sampling a few midpoints can miss a gap.
inline bool joined(const navigation::Mesh &mesh, Address start, Address goal, Point actor, Point p) {
    bool linked = false;
    if (!mesh.neighbors(start, [&](Address next) { linked |= next == goal; }) || !linked)
        return false;
    if (mesh.inside(start, p) || mesh.inside(goal, actor))
        return true;
    const auto count = mesh.corners(start);
    Point a;
    if (!count || !mesh.vertex(start, count - 1, a))
        return false;
    for (unsigned i = 0; i < count; ++i) {
        Point b;
        if (!mesh.vertex(start, i, b))
            return false;
        const auto side = [&](Point q) {
            return (q.x - a.x) * (b.y - a.y) - (q.y - a.y) * (b.x - a.x);
        };
        const auto from = side(actor), to = side(p);
        if (from != to && from * to <= 0) {
            const auto edge = navigation::toward(actor, p, from / (from - to));
            if (mesh.inside(start, edge) && mesh.inside(goal, edge))
                return true;
        }
        a = b;
    }
    return false;
}

inline Address mountedWeapon(Memory m, Address p) {
    return m.pathFlags(p) & 0x8000 ? m.word(p + offsetof(layout::player::PlayerPrefix, mountedWeapon)) : 0;
}

// The endpoint must be on this polygon or a directly linked neighbor.
// Check again at handoff, including gaps in the walkable surface.
inline bool walkable(const navigation::Mesh &mesh, Address start, Point actor, Point &p) {
    const auto net = mesh.network(start);
    const auto goal = mesh.locate(p, net);
    return mesh.enabled(goal) && mesh.inside(goal, p) &&
           (goal == start || joined(mesh, start, goal, actor, p)) &&
           floorHeight(mesh, goal, p) && std::abs(p.z - actor.z) <= 0.65f && mesh.locate(p, net) == goal;
}

inline bool blocks(Point eye, Point front, Point feet, float limit) {
    const float dx = feet.x - eye.x, dy = feet.y - eye.y;
    const float horizontal = front.x * front.x + front.y * front.y;
    if (!feet.valid() || !eye.valid() || !front.valid() || horizontal < 0.2f ||
        std::abs(horizontal + front.z * front.z - 1) > 0.01f)
        return false;
    const float t = (dx * front.x + dy * front.y) / horizontal;
    const float side = dx * front.y - dy * front.x, height = eye.z + t * front.z - feet.z;
    return t > 0.15f && t < limit && side * side <= 0.34f * 0.34f * horizontal &&
           height > 0.15f && height < 1.8f;
}

inline bool sidestep(Memory m, Observation &o, Point player, float now, bool retry = false, bool aimed = false) {
    navigation::Mesh mesh{m};
    auto start = m.word(o.ai + offsetof(npc::Object, path.currentNode));
    const auto actor = navigation::read(m, o.ai + npc::Position);
    const float gap = xy(actor, player);
    if (!mesh.valid() || !mesh.enabled(start) || !m.word(o.ai + npc::OnNetwork) ||
        !actor.valid() || !player.valid() || gap < 0.05f || navigation::distance(actor, player) >= 5.95f ||
        !mesh.inside(start, actor))
        return false;
    const float dx = (actor.x - player.x) / gap, dy = (actor.y - player.y) / gap;
    // The mounted camera can be offset from the player's body. Compare
    // both landings with the actual sightline, leaving bump retreats alone.
    const auto owner = m.player();
    if (!owner)
        return false;
    const auto eye = aimed ? navigation::read(m, owner + layout::player::CameraEye) : Point{};
    const auto front = aimed ? navigation::read(m, owner + layout::player::CameraForward) : Point{};
    if (aimed && !blocks(eye, front, actor, 5.5f))
        return false;
    const auto lateral = [&](Point point) {
        return (point.x - eye.x) * front.y - (point.y - eye.y) * front.x;
    };
    const float offsetFromAim = lateral(actor);
    for (float length : {1.35f, 1.05f, 1.75f}) {
        Point choice{};
        float best = -1;
        for (int side : {1, -1}) {
            const float offset = side * length;
            Point p{actor.x - dy * offset + dx * 0.3f, actor.y + dx * offset + dy * 0.3f, actor.z};
            // Do not send a pinned buddy back to the same failed side.
            if (retry && (p.x - actor.x) * (o.destination.x - actor.x) +
                             (p.y - actor.y) * (o.destination.y - actor.y) > 0)
                continue;
            if (!walkable(mesh, start, actor, p) || (aimed && blocks(eye, front, p, 5.5f)))
                continue;
            const float room = navigation::freeSpace(m, o.ai, actor, p, now);
            // Only break a tie. Preserve the existing order near dead center
            // and prefer more space around soldiers and reserved positions.
            const bool stay = aimed && room == best && std::abs(offsetFromAim) > 0.05f &&
                              offsetFromAim * lateral(p) > 0 && offsetFromAim * lateral(choice) <= 0;
            if (room < 0 || room < best || (room == best && !stay) ||
                !navigation::clearDetour(m, o.ai, actor, p))
                continue;
            choice = p;
            best = room;
        }
        if (best >= 0) {
            o.destination = choice;
            o.until = now + 1.5f;
            o.step = {owner, mountedWeapon(m, owner), m.word(o.ai + offsetof(npc::Object, targetAI)),
                      m.word(o.ai + npc::State), aimed, false, actor};
            if (!aimed)
                o.aimRequests = 0;
            return true;
        }
    }
    return false;
}

inline bool obstructs(Memory m, Address player, Address ai) {
    // The same world-space camera rows used by the first-person weapon.
    auto eye = navigation::read(m, player + layout::player::CameraEye);
    auto front = navigation::read(m, player + layout::player::CameraForward);
    auto feet = navigation::read(m, ai + npc::Position);
    if (!blocks(eye, front, feet, 5.5f))
        return false;
    // Stop at the first soldier, including an enemy in front of this buddy.
    auto obj = m.word(FirstAI);
    for (unsigned i = 0; obj && i < 128; ++i, obj = m.word(obj + npc::NextGlobal)) {
        if (!Memory::contains(obj, npc::IdentityEnd))
            return false;
        if (obj == ai || ((m.word(obj + npc::Team) >> 16) & 255) != 4)
            continue;
        auto other = navigation::read(m, obj + npc::Position);
        if (xy(eye, other) < xy(eye, feet) && blocks(eye, front, other, 5.5f))
            return false;
    }
    return !obj;
}

inline bool ownsZone(Memory m, Address ai, Address p) {
    return m.word(ai + offsetof(npc::Object, zoneMode)) == 1 && m.word(ai + offsetof(npc::Object, zoneNode)) == p;
}

// Ignore straight-line proximity only for idle or normally following
// buddies. Combat, scripted travel, retreats and mounted players keep
// their own movement rules.
inline bool barrier(Memory m, Address ai, Address p, Point actor, Point player, bool stopped) {
    const auto active = m.word(ai + npc::CurrentBehavior), cookie = m.word(ai + npc::Cookie);
    const bool eligible = stopped ? !active && !cookie && !m.word(ai + npc::WalkType) :
                                    active == ai + Offset && cookie == 2;
    return eligible && Memory::contains(ai, sizeof(npc::SoldierAI)) &&
           m.word(ai + npc::State) == 3 && !m.word(ai + npc::NextBehavior) &&
           m.word(ai + npc::OnNetwork) && ownsZone(m, ai, p) && m.onFoot(p) &&
           m.number(ai + offsetof(npc::Actor, health)) > 0 && !m.word(ai + Offset + npc::CantReach) &&
           !m.word(ai + offsetof(npc::Object, nonAI)) && !m.word(ai + offsetof(npc::Object, targetScript)) &&
           !m.word(ai + offsetof(npc::Object, targetAI)) && !m.word(ai + offsetof(npc::Object, visible)) &&
           !m.word(ai + offsetof(npc::SoldierAI, cover.forced)) &&
           !m.word(ai + offsetof(npc::SoldierAI, cover.coverScript)) &&
           actor.valid() && player.valid() && std::abs(actor.z - player.z) <= 1.25f &&
           xy(actor, player) <= 6 && scenery::separated(m, actor, player);
}

// Only wake an idle companion when the destination is on a nearby,
// connected patch of walkable floor. The game still plans the route.
inline bool nearbyRoute(Memory m, Address ai, Point actor, Point player) {
    navigation::Mesh mesh{m};
    const auto start = m.word(ai + offsetof(npc::Object, path.currentNode));
    if (!mesh.valid() || !mesh.enabled(start) || !mesh.inside(start, actor))
        return false;
    const auto goal = mesh.locate(player, mesh.network(start));
    auto floor = player;
    if (!mesh.enabled(goal) || goal == start || !mesh.inside(goal, player) || !floorHeight(mesh, goal, floor) ||
        std::abs(floor.z - player.z) > 0.75f)
        return false;
    std::array<Address, 48> queue{start};
    unsigned size = 1;
    for (unsigned i = 0; i < size; ++i) {
        if (queue[i] == goal)
            return true;
        if (!mesh.neighbors(queue[i], [&](Address a) {
                if (size == queue.size() || std::find(queue.begin(), queue.begin() + size, a) != queue.begin() + size)
                    return;
                Point center;
                if (a == goal || (mesh.center(a, center) && navigation::distance(actor, center) <= 10))
                    queue[size++] = a;
            }))
            return false;
    }
    return false;
}

template <class Guest>
bool contact(Guest &cpu, Memory m, Address a, Observation &o, Point player, float now) {
    if (!m.word(a + npc::Enabled)) {
        // The stock function would set movingAway even though no event is sent.
        m.putWord(a + npc::MovingAway, 0);
        m.put(a + npc::MoveExpiry, 0);
        cpu.pc = cpu.lr;
        return true;
    }
    if (m.word(a + npc::MovingAway) && !(m.number(a + npc::MoveExpiry) >= now)) {
        m.putWord(a + npc::MovingAway, 0);
        ++counters.expired;
    }
    const auto actor = navigation::read(m, o.ai + npc::Position);
    if (!m.word(a + npc::MovingAway) || now - o.contact > 0.5f || xy(actor, o.anchor) >= 0.35f) {
        o.anchor = actor;
        o.stuckSince = now;
        o.attempts = 0;
    }
    o.contact = now;
    const auto active = m.word(o.ai + npc::CurrentBehavior), cookie = m.word(o.ai + npc::Cookie);
    const bool walking = active == a && (cookie == 7 || cookie == 8);
    if (now - o.stuckSince < 1.25f || o.attempts >= 2 || !awareness::follower(m, o.ai, m.player()) ||
        !awareness::playing(m, m.player()) || (!walking && (cookie || m.word(o.ai + npc::WalkType))) ||
        m.word(o.ai + npc::State) != 3 || (active && !walking) || m.word(o.ai + npc::NextBehavior) ||
        xy(actor, player) > 1.6f)
        return false;
    o.stuckSince = now;
    if (!sidestep(m, o, player, now, o.attempts != 0))
        return false;
    ++o.attempts;
    ++counters.retries;
    // Event 297 reissues a retreat only for the two retreat cookies. Idle
    // followers need their own normal behavior reconsideration (268).
    cpu.gpr[3] = walking ? m.word(Follow) : m.word(o.ai + npc::ScriptObject);
    cpu.gpr[4] = walking ? 297 : 268;
    cpu.gpr[5] = 0;
    cpu.gpr[6] = walking ? m.word(o.ai + npc::ScriptObject) : 0;
    cpu.gpr[7] = 1;
    cpu.pc = progression::Trigger;
    return true;
}

// Collision can dispatch BumpPlayer inside a translated block, skipping
// its entry hook. Validate the pending six-second request at the first
// follow score, before the script starts a retreat. Leave older requests
// and any active motion alone.
inline bool ignoreBump(Memory m, Address a, float now, float gap, bool stopped) {
    const float remaining = m.number(a + npc::MoveExpiry) - now;
    if (!retryEnabled || !stopped || gap > 2 || !(remaining >= 5.65f && remaining <= 6.01f))
        return false;
    m.putWord(a + npc::MovingAway, 0);
    m.put(a + npc::MoveExpiry, 0);
    return true;
}

template <class Guest>
void arrival(Guest &cpu, Memory m, Address a, Observation &o, Address p, Point player, float now) {
    const auto previous = o.follow;
    const bool recentBarrier = o.lastBarrier >= 0 && now > o.lastBarrier && now - o.lastBarrier <= 0.35f;
    o.lastBarrier = -1;
    o.follow = {};
    const auto ai = o.ai;
    if (!m.word(a + npc::Enabled) || !player.valid())
        return;
    // A combat transition may score the same mounted player twice
    // during one update. Preserve an established stationary sample
    // without counting the duplicate as another closing stride.
    if ((m.pathFlags(p) & 0x8000) && now == previous.time && previous.nearby(player, now)) {
        o.follow = previous;
        return;
    }
    o.follow = {player, now, 0, now > previous.time && previous.nearby(player, now)};
    const float stop = m.number(a + offsetof(BuddyFollow, stopDistance));
    const float restart = m.number(a + offsetof(BuddyFollow, moveThreshold));
    const float gap = static_cast<float>(cpu.fpr[1]);
    if (!(stop > 0 && restart > stop && std::isfinite(restart) && gap >= 0 && std::isfinite(gap)))
        return;
    const bool stopped = m.word(a + offsetof(BuddyFollow, stopped));
    const auto actor = navigation::read(m, ai + npc::Position);
    if (gap <= restart && m.number(ai + offsetof(npc::Object, zoneRadius)) == restart &&
        barrier(m, ai, p, actor, player, stopped)) {
        if (m.word(a + npc::MovingAway) && !ignoreBump(m, a, now, gap, stopped))
            return;
        o.lastBarrier = now;
        // Wait for two distinct blocked scores before requesting a local
        // path. Allow a short turn past the corner while the player may
        // be between navigation cells. No persistent radius or goal edits.
        if (stopped && recentBarrier && now >= o.doorwayUntil && nearbyRoute(m, ai, actor, player)) {
            o.doorwayUntil = now + 2;
            cpu.fpr[1] = restart + 1;
        } else if (!stopped && recentBarrier && now < o.doorwayUntil) {
            cpu.fpr[1] = restart;
        }
        return;
    }
    o.doorwayUntil = -1;
    if (stopped || m.word(a + npc::CantReach) || m.word(a + npc::MovingAway) ||
        m.word(ai + npc::State) != 3 || m.word(ai + npc::CurrentBehavior) != a || m.word(ai + npc::NextBehavior) ||
        m.word(ai + npc::Cookie) != 2)
        return;
    o.follow.gap = gap;
    // Leave the return from a retreat alone. Brake only after observing
    // an actual closing stride, capped at six updates or half the band.
    const float lead = std::min({previous.gap - gap, 0.9f, (restart - stop) * 0.5f});
    if (o.follow.stationary && gap > stop && gap - stop <= lead) {
        cpu.fpr[1] = stop;
        ++counters.braked;
    }
}

// A generic vector move can also be a mission order. Only recognize
// the position of the current, non-directed enemy gunfire report.
inline bool investigating(Memory m, Address ai, Point goal) {
    const auto top = awareness::topReport(m, ai);
    return top && !m.word(ai + npc::CurrentBehavior) &&
           navigation::distance(navigation::read(m, top + offsetof(npc::ThreatSlot, threat.position)), goal) < 0.01f &&
           awareness::gunfireSource(m, ai, top);
}

inline bool usingRifle(Memory m, Address ai) {
    return m.word(ai + npc::State) == 4 && m.word(ai + npc::CurrentBehavior) == ai + Rifle &&
           m.word(ai + Rifle + npc::Owner) == ai && m.word(ai + Rifle + npc::Table) == 0x802e7ea0;
}

template <class Guest>
bool tactics(Guest &cpu, Memory m, const Observation &o, Address p, Point player, float now) {
    const auto ai = o.ai, a = ai + Offset;
    // Only the enabled BuddyFollow moving zone owned by the live player.
    if (!m.word(a + npc::Enabled) || !awareness::playing(m, p) || !player.valid() || !ownsZone(m, ai, p))
        return false;
    const auto state = m.word(ai + npc::State);
    const float stop = m.number(a + offsetof(BuddyFollow, stopDistance));
    const float start = m.number(a + offsetof(BuddyFollow, moveThreshold));
    const float attack = m.number(a + offsetof(BuddyFollow, breakOffAttackDistance));
    if (!(stop > 0 && start > stop && attack >= start && std::isfinite(attack)))
        return false;
    const float radius = m.number(ai + offsetof(npc::Object, zoneRadius));
    if (cpu.pc == CoverScore) {
        // On combat entry cover can score before BuddyFollow updates
        // GetStartDistance. Match that pending radius, then run the game's
        // entire cover search (including protection and availability).
        const auto cv = ai + Cover;
        if (cpu.lr == 0x800e28c4 && state == 4 && radius == start && attack > start &&
            Memory::contains(cv, sizeof(npc::Cover)) && m.word(cv + npc::Owner) == ai &&
            m.word(cv + npc::Enabled) && m.word(cv + npc::Table) == 0x802e8180 &&
            !m.word(cv + offsetof(npc::Cover, coverScript)) && !m.word(cv + offsetof(npc::Cover, forced))) {
            m.put(ai + offsetof(npc::Object, zoneRadius), attack);
            ++counters.coverZones;
        }
        return false;
    }

    // Both bindings just resolved the owner. A chase supplies a target
    // object instead of the arbitrary walk's move-point vector.
    const auto sp = cpu.gpr[1], dest = m.word(ai + offsetof(npc::Object, move.scriptPosition));
    if (cpu.lr != cpu.pc || !Memory::contains(sp, 40) || m.word(sp + 36) != 0x800f6590 ||
        !m.word(ai + npc::OnNetwork) || m.word(ai + npc::WalkType) ||
        m.word(ai + npc::Cookie) || m.word(ai + npc::NextBehavior) || !m.word(a + offsetof(BuddyFollow, stopped)) ||
        m.word(a + npc::CantReach) || m.word(a + npc::MovingAway) || !o.follow.stationary ||
        !o.follow.nearby(player, now) || radius != (state == 4 ? attack : start))
        return false;
    const auto actor = navigation::read(m, ai + npc::Position);
    if (!actor.valid() || xy(actor, player) > radius)
        return false;
    const auto target = m.word(ai + offsetof(npc::Object, targetAI));
    // A soldier can remember the last enemy after leaving combat.
    // Preserve scripted targets and other actors. A visible enemy
    // also takes priority over the investigation filter.
    if (m.word(ai + offsetof(npc::Object, nonAI)) || m.word(ai + offsetof(npc::Object, targetScript)) ||
        (target && (!Memory::contains(target, npc::IdentityEnd) || m.word(target + npc::Team) >> 16 != 0x0204)))
        return false;
    const bool rifle = target && usingRifle(m, ai);
    if (cpu.pc == Chase) {
        // Mounted support only. Match the rifle's own enemy
        // and allow a full extra combat radius for closing or stopping
        // short. Do not redirect a script order or drop the target.
        if (!(m.pathFlags(p) & 0x8000) || !rifle || cpu.gpr[29] != 1 ||
            !Memory::contains(cpu.gpr[30], sizeof(vm::Object)) ||
            m.word(target + npc::ScriptObject) != cpu.gpr[30] || m.word(cpu.gpr[30] + vm::Identity) == ~0u ||
            !Memory::contains(target, sizeof(npc::Actor)) || !(m.number(target + offsetof(npc::Actor, health)) > 0))
            return false;
        // The rifle can retry a chase after losing sight. Use only
        // what the follower knows about an obscured enemy.
        const bool visible = m.word(ai + offsetof(npc::Object, visible));
        if (!visible && !m.word(ai + offsetof(npc::Object, lastSeenSet)))
            return false;
        const auto enemy = navigation::read(m, visible ? target + npc::Position :
                                                      ai + offsetof(npc::Object, lastSeenPosition));
        if (!enemy.valid() || xy(enemy, player) <= radius * 2)
            return false;
        ++counters.advances;
        cpu.gpr[3] = 0;
        cpu.pc = cpu.lr = ChaseResult;
        return true;
    }
    if (!Memory::contains(dest, sizeof(npc::XYZ)))
        return false;
    const auto goal = navigation::read(m, dest);
    const float arrival = m.number(ai + offsetof(npc::Object, move.arrivalDistance));
    // PathWalkStep can finish within arrival + 0.5. Decline only if even
    // the nearest successful endpoint is beyond the follow recall line.
    if (!goal.valid() || !(arrival > 0 && xy(goal, player) > radius + arrival + 0.5f))
        return false;

    const auto type = m.word(ai + offsetof(npc::Object, move.movePointType));
    if (state == 3 && type == 11 && !cpu.gpr[30] && (!target || !m.word(ai + offsetof(npc::Object, visible))) &&
        investigating(m, ai, goal)) {
        ++counters.investigations;
    } else if (state == 4 && type == 2 && !cpu.gpr[30] && target && !m.word(ai + npc::CurrentBehavior) &&
               !m.word(ai + offsetof(npc::Object, visible)) && m.word(ai + offsetof(npc::Object, lastSeenSet)) &&
               navigation::distance(navigation::read(m, ai + offsetof(npc::Object, lastSeenPosition)), goal) < 0.01f) {
        // UpdateArbitraryPoint follows a live target or its last seen
        // position. Only the latter is a fixed destination we can reject.
        ++counters.pursuits;
    } else if (rifle && type == 3 && cpu.gpr[30] == 1) {
        ++counters.advances;
    } else {
        return false;
    }
    // Resume at the normal unsuccessful return. The script owns the
    // result, target, alternate orders and any subsequent retries.
    cpu.gpr[3] = 0;
    cpu.pc = cpu.lr = WalkResult;
    return true;
}

// At the return from GetDistanceXYReal the original caller overwrites
// r28, r29 and f30 before reading them. Use the saved registers to make one
// additional guest visibility call, then resume at that very same return.
constexpr unsigned Checking = 0x52535649;
inline bool canYield(Memory m, Address ai, Address p) {
    const bool idle = m.word(ai + npc::State) == 3 && !m.word(ai + npc::CurrentBehavior);
    const auto flags = m.pathFlags(p);
    // A mounted camera is already sighted and can request a step from
    // a stationary rifleman. Both modes defer to walks, cover and orders.
    return ((flags & 0x8000) ? idle || usingRifle(m, ai) : idle && (flags & 0x08000000)) &&
           awareness::follower(m, ai, p) && m.word(ai + Offset + offsetof(BuddyFollow, stopped)) &&
           !m.word(ai + Offset + npc::MovingAway) && !m.word(ai + npc::WalkType) &&
           !m.word(ai + npc::Cookie) && !m.word(ai + npc::NextBehavior);
}

inline bool sameOrder(Memory m, const Observation &o, Address p) {
    const auto &step = o.step;
    return step.player == p && mountedWeapon(m, p) == step.mountedWeapon &&
           awareness::follower(m, o.ai, p) && m.word(o.ai + npc::State) == step.state &&
           m.word(o.ai + offsetof(npc::Object, targetAI)) == step.target &&
           (!step.aimed || step.mountedWeapon || (m.pathFlags(p) & 0x08000000));
}

inline bool stillRequested(Memory m, const Observation &o, Address p) {
    const auto ai = o.ai, a = ai + Offset;
    const auto &step = o.step;
    if (!awareness::playing(m, p) || !sameOrder(m, o, p) ||
        !m.word(a + npc::MovingAway) || m.word(ai + npc::NextBehavior))
        return false;
    // StartBehavior can clear stopped before the script requests a point.
    // Accept the native retreat, never a competing walk or cover order.
    const auto active = m.word(ai + npc::CurrentBehavior), cookie = m.word(ai + npc::Cookie);
    if (step.aimed) {
        if (!yieldEnabled || (!step.redirected && !obstructs(m, p, ai)))
            return false;
        // A pan can leave the buddy in the sights while covering the landing
        // too. Do not start a new retreat into the player's line of fire.
        if (!step.redirected && blocks(navigation::read(m, p + layout::player::CameraEye),
                                      navigation::read(m, p + layout::player::CameraForward), o.destination, 5.5f))
            return false;
        // Repeated contact can renew a retreat already handed to the
        // follower. Keep the same short point while still in contact,
        // subject to the same terrain, expiry and ownership checks.
        if (m.number(a + npc::MoveExpiry) != o.until &&
            !(step.redirected && active == a && m.number(a + npc::MoveExpiry) > o.until &&
              xy(navigation::read(m, ai + npc::Position),
                 navigation::read(m, p + layout::player::WorldPosition)) <= 2))
            return false;
    }
    if (active == a)
        return (!cookie && !m.word(ai + npc::WalkType)) || cookie == 7 || cookie == 8;
    return !cookie && !m.word(ai + npc::WalkType) &&
           (!active || (step.aimed && step.mountedWeapon && usingRifle(m, ai)));
}

// A grant only raises the guest's follow score. It can expire while
// the rifle script is still running. Only a stride earns the cooldown.
inline bool waitingForStep(Memory m, Observation &o, Address p, float now) {
    const auto ai = o.ai, active = m.word(ai + npc::CurrentBehavior), next = m.word(ai + npc::NextBehavior);
    const auto follow = ai + Offset, rifle = ai + Rifle;
    auto &step = o.step;
    if (o.until > 0 && (!sameOrder(m, o, p) || (active && active != follow && active != rifle) ||
                        (next && next != follow && next != rifle))) {
        o.until = 0;
        o.dwell = -1;
    }
    const auto actor = navigation::read(m, ai + npc::Position);
    if (o.until > 0 && step.redirected && !step.moved && now <= o.until + 0.35f) {
        const auto cookie = m.word(ai + npc::Cookie);
        // After accepting the point the guest may transition to its
        // ordinary follow walk. Observe this without redirecting it.
        const bool walking = cookie == 2 && m.word(ai + npc::WalkType) == 2;
        if (!step.started && active == follow && (walking || cookie == 7 || cookie == 8)) {
            step.started = true;
            ++counters.yieldStarts;
        }
        // The guest can steer around an obstruction. Count a stride in
        // any direction and preserve the original 2.5s request spacing.
        if (actor.valid() && xy(actor, step.origin) >= 0.35f) {
            step.moved = true;
            o.cooldown = o.until + 1;
            ++counters.yieldMoves;
        }
    }
    if (now < o.until && !step.moved)
        return true;
    if (o.until > 0 && now >= o.until) {
        if (!step.moved)
            ++counters.yieldTimeouts;
        o.until = 0;
    }
    // A changed order, blocked destination or nearer actor cancels
    // the reservation without replenishing attempts for the same lane.
    if (step.player != p || mountedWeapon(m, p) != step.mountedWeapon ||
        (!step.mountedWeapon && !(m.pathFlags(p) & 0x08000000))) {
        o.aimRequests = 0;
        o.dwell = -1;
    } else if (!blocks(navigation::read(m, p + layout::player::CameraEye),
                       navigation::read(m, p + layout::player::CameraForward), actor, 5.5f)) {
        ++counters.yieldClears;
        o.aimRequests = 0;
        o.dwell = -1;
    }
    // A fresh dwell still requires the usual scoring and visibility gates.
    return o.aimRequests >= 2 && now >= o.cooldown;
}

template <class Guest>
bool aim(Guest &cpu, Memory m, Observation &o, Address p, float now) {
    const auto ai = o.ai, soldier = m.word(ai + npc::SceneNode);
    if (o.aimRequests && waitingForStep(m, o, p, now))
        return false;
    if (!canYield(m, ai, p) ||
        !Memory::contains(soldier, npc::SphereEnd) || !Memory::contains(m.word(layout::player::Scene), 4)) {
        o.dwell = -1;
        return false;
    }
    if (now < o.cooldown) {
        // Briefly suppress ordinary follow at the chosen spot while the
        // player is still sighted. Only this follow score sees the override.
        if (navigation::distance(navigation::read(m, ai + npc::Position), o.destination) < 0.65f)
            cpu.fpr[1] = 0;
        return false;
    }
    if (!obstructs(m, p, ai)) {
        o.dwell = -1;
        return false;
    }
    if (o.dwell < 0 || now - o.lastAim > 0.65f)
        o.dwell = now;
    o.lastAim = now;
    if (now - o.dwell < 0.4f)
        return false;
    o.dwell = -1;
    auto chest = navigation::read(m, soldier + offsetof(npc::SoldierObject, world2.center));
    if (!chest.valid() || navigation::distance(chest, navigation::read(m, ai + npc::Position)) > 2)
        return false;
    o.checking = true;
    cpu.gpr[28] = Checking;
    cpu.gpr[29] = ~Checking;
    cpu.fpr[30] = cpu.fpr[1];
    cpu.gpr[3] = p + layout::player::CameraEye;
    cpu.gpr[4] = soldier + offsetof(npc::SoldierObject, world2.center);
    cpu.gpr[5] = p;
    cpu.gpr[6] = soldier;
    cpu.pc = Vision;
    ++counters.checks;
    return true;
}

template <class Guest> bool intercept(Guest &cpu) {
    if (!play::session || !cpu.ram || cpu.ram_size < 0x1800000 || cpu.exception)
        return false;
    const bool visionResult = cpu.pc == ScoredDistance && cpu.lr == ScoredDistance &&
                              cpu.gpr[28] == Checking && cpu.gpr[29] == ~Checking;
    if (visionResult) {
        cpu.fpr[1] = cpu.fpr[30];
        cpu.gpr[28] = cpu.gpr[29] = 0;
    }
    if (!play::session->logical)
        return false;
    Memory m{cpu.ram};
    const auto progress = m.progress();
    const auto p = m.player(), level = progress.level;
    if (!p || m.word(layout::player::Multiplayer) || progress.mission != 1 ||
        !supportedLevel(level))
        return false;
    if (cpu.pc == awareness::UpdateAnimation) {
        const auto soldier = cpu.gpr[3];
        if (followEnabled && awareness::enabled && cpu.lr == awareness::SoldierReturn &&
            Memory::contains(soldier, sizeof(npc::SoldierObject))) {
            const auto ai = m.word(soldier + offsetof(npc::SoldierObject, aiObject));
            if (Memory::contains(ai, sizeof(npc::SoldierAI)) && buddy(m, ai))
                awareness::listen(m, soldier, ai, p);
        }
        return false;
    }
    const bool tactical = cpu.pc == CoverScore || cpu.pc == Chase || cpu.pc == MovePoint;
    if (tactical && !followEnabled)
        return false;
    const auto a = cpu.pc == CoverScore ? cpu.gpr[3] - Cover + Offset :
                   (cpu.pc == MovePoint || cpu.pc == Chase) ? cpu.gpr[3] + Offset :
                   cpu.pc == ScoredDistance ? cpu.gpr[31] :
                   cpu.pc == navigation::Retreat ? cpu.gpr[3] - navigation::AreaPath + Offset : cpu.gpr[3];
    const auto ai = a - Offset;
    const float now = m.number(Clock);
    if (!buddy(m, ai) || !std::isfinite(now) || now < 0)
        return false;
    auto &o = squad.observe(ai, m.word(m.word(ai + npc::ScriptObject) + vm::Identity), now, play::session->motionEpoch);
    const Point player = navigation::read(m, p + layout::player::WorldPosition);
    if (tactical)
        return tactics(cpu, m, o, p, player, now);
    if (cpu.pc == Disable || cpu.pc == Enable) {
        if (cpu.pc == Disable || !m.word(a + npc::Enabled)) {
            o = {};
            if (retryEnabled) {
                m.putWord(a + npc::MovingAway, 0);
                m.put(a + npc::MoveExpiry, 0);
            }
        }
    } else if (cpu.pc == Bump && retryEnabled) {
        return contact(cpu, m, a, o, player, now);
    } else if (cpu.pc == ScoredDistance && !visionResult) {
        if (cpu.lr != ScoredDistance || !Memory::contains(cpu.gpr[1], 0x18) ||
            m.word(cpu.gpr[1] + 0x14) != 0x800e52e0 || !awareness::playing(m, p)) {
            o.follow = {};
            o.lastBarrier = o.doorwayUntil = -1;
            o.dwell = -1;
            if (o.aimRequests) {
                o.until = 0;
                o.aimRequests = 0;
            }
            return false;
        }
        if (followEnabled)
            arrival(cpu, m, a, o, p, player, now);
        return yieldEnabled && aim(cpu, m, o, p, now);
    } else if (visionResult && yieldEnabled) {
        const bool checked = o.checking;
        o.checking = false;
        // Even a blocked vision ray or missing landing consumes the retry.
        // Do not send another expensive probe on every rifle score.
        if (checked && o.aimRequests == 1) {
            ++o.aimRequests;
            ++counters.yieldRetries;
        }
        if (checked && !cpu.gpr[3] && awareness::playing(m, p) && canYield(m, ai, p) &&
            sidestep(m, o, player, now, false, true)) {
            // Let the original scoring, priority and start logic run.
            m.putWord(a + npc::MovingAway, 1);
            m.put(a + npc::MoveExpiry, now + 1.5f);
            if (!o.aimRequests)
                o.aimRequests = 1;
            ++counters.yields;
        }
    } else if (cpu.pc == navigation::Retreat && now < o.until && cpu.lr == 0x800dcbc8 &&
               cpu.gpr[31] == p && !cpu.gpr[5] && cpu.fpr[1] == 6 &&
               Memory::contains(cpu.gpr[1], 0x48) && m.word(cpu.gpr[1] + 0x44) == 0x800fbd00 &&
               Memory::contains(cpu.gpr[26], sizeof(npc::XYZ))) {
        // Consume only the original six-unit move-point request. The game
        // still walks the route, handles collisions and reports completion.
        // The event can be delayed. Re-check from the current position so
        // a new occupant cannot be walked through on a stale reservation.
        const auto actor = navigation::read(m, ai + npc::Position);
        const navigation::Mesh mesh{m};
        const auto start = m.word(ai + offsetof(npc::Object, path.currentNode));
        auto destination = o.destination;
        if (!stillRequested(m, o, p) || !mesh.valid() || !mesh.enabled(start) ||
            !mesh.inside(start, actor) || !walkable(mesh, start, actor, destination) ||
            std::abs(destination.z - o.destination.z) > 0.05f ||
            navigation::freeSpace(m, ai, actor, o.destination, now) < 0 ||
            !navigation::clearDetour(m, ai, actor, o.destination)) {
            o.until = 0;
            return false;
        }
        navigation::write(m, cpu.gpr[26], o.destination);
        cpu.pc = 0x800dcbfc;
        if (!o.step.redirected)
            ++counters.steps;
        o.step.redirected = true;
        return true;
    }
    return false;
}
} // namespace enhanced::companions
