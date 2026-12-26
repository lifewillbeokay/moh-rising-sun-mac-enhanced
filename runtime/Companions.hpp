// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Navigation.hpp"
#include "Progression.hpp"

namespace enhanced::companions {
using navigation::Address;
using navigation::Point;
using navigation::xy;
using play::Memory;

// GR8E69 rev 0, CBuddyFollowBehavior. Only the six missions with BuddyFollow.
constexpr Address Enable = 0x800e5230, Disable = 0x800e5278, Bump = 0x800e5698,
                  CoverScore = 0x800f11fc, MovePoint = 0x800fb630, WalkResult = 0x800fb63c,
                  ScoredDistance = 0x800e55f4, Vision = 0x800d88a4, Follow = 0x802c3458,
                  Clock = 0x80309c00, FirstAI = 0x802c344c, Offset = 0xc68,
                  Rifle = 0xc10, Cover = 0xd10;
constexpr bool boundary(Address pc) {
    return pc == Enable || pc == Disable || pc == Bump || pc == ScoredDistance ||
           pc == CoverScore || pc == MovePoint || pc == navigation::Retreat;
}
inline bool retryEnabled = true, yieldEnabled = true, followEnabled = true;
struct Counters {
    unsigned expired = 0, retries = 0, checks = 0, yields = 0, steps = 0;
    unsigned braked = 0, coverZones = 0, investigations = 0, pursuits = 0, advances = 0;
};
inline Counters counters;

struct FollowSample {
    Point player{};
    float time = -1, gap = 0;
    bool stationary = false;

    bool nearby(Point current, float now) const {
        // Follow normally scores six updates apart. Allow idle drift but
        // discard old observations and deliberate player movement.
        return time >= 0 && now >= time && now - time <= 0.35f &&
               navigation::distance(player, current) <= 0.15f;
    }
};

// CPU-thread observations only. Never carry dwell, contact or reservations
// across a load, a recycled NPC, a clock reset or a different companion.
struct Observation {
    Address ai{}, serial{};
    float seen{}, contact = -2, stuckSince{}, dwell = -1, lastAim = -1, until{}, cooldown{};
    Point anchor{}, destination{};
    unsigned attempts{};
    FollowSample follow{};
};
struct Squad {
    unsigned epoch{};
    std::array<Observation, 8> members{};
    Observation &observe(Address ai, Address serial, float now, unsigned generation) {
        if (epoch != generation) {
            members = {};
            epoch = generation;
        }
        auto *slot = &members.front();
        for (auto &entry : members) {
            if (entry.ai == ai) {
                slot = &entry;
                break;
            }
            if (!entry.ai || entry.seen < slot->seen)
                slot = &entry;
        }
        if (slot->ai != ai || slot->serial != serial || now < slot->seen || now - slot->seen > 3) {
            *slot = {};
            slot->ai = ai;
            slot->serial = serial;
        }
        slot->seen = now;
        return *slot;
    }
};
inline Squad squad;

inline bool buddy(Memory m, Address ai) {
    if (!Memory::contains(ai, Offset + 72) || m.word(ai + Offset) != ai ||
        m.word(ai + Offset + 12) != 0x802e7d28 || m.word(ai + 0x598) >> 16 != 0x0104)
        return false;
    const auto script = m.word(ai + 12), follow = m.word(Follow);
    return Memory::contains(script, 48) && m.word(script + 36) != ~0u &&
           Memory::contains(follow, 48) && m.word(follow + 36) != ~0u &&
           progression::named(m, m.word(follow) + 8, "BuddyFollow");
}

inline bool clearSpot(Memory m, Address ai, Point p, float now) {
    for (const auto &other : squad.members)
        if (other.ai != ai && other.until > now && other.seen <= now &&
            navigation::distance(other.destination, p) < 0.95f)
            return false;
    auto obj = m.word(FirstAI);
    for (unsigned i = 0; obj && i < 128; ++i, obj = m.word(obj)) {
        if (!Memory::contains(obj, 0x59c))
            return false;
        if (obj != ai && navigation::distance(navigation::read(m, obj + 0x30), p) < 0.9f)
            return false;
    }
    return !obj;
}

// Interpolate the landing height on a fan of the convex cell's triangles.
// Do not submit a point in the air when the companion is standing on a slope.
inline bool floorHeight(const navigation::Mesh &mesh, Address cell, Point &point) {
    Point a, b;
    if (!mesh.vertex(cell, 0, a) || !mesh.vertex(cell, 1, b))
        return false;
    const unsigned n = mesh.corners(cell);
    for (unsigned i = 2; i < n; ++i) {
        Point c;
        if (!mesh.vertex(cell, i, c))
            return false;
        const auto cross = [a](Point q, Point r) {
            return (q.x - a.x) * (r.y - a.y) - (q.y - a.y) * (r.x - a.x);
        };
        const float area = cross(b, c);
        if (std::abs(area) > 0.0001f) {
            const float u = cross(point, c) / area, v = cross(b, point) / area;
            if (u >= -0.001f && v >= -0.001f && u + v <= 1.001f) {
                point.z = a.z + u * (b.z - a.z) + v * (c.z - a.z);
                return point.valid();
            }
        }
        b = c;
    }
    return false;
}

// A short lateral walk on this convex polygon or one directly linked to it.
// Reject gaps in the walkable surface, even if the far endpoint is valid.
inline bool sidestep(Memory m, Observation &o, Point player, float now) {
    navigation::Mesh mesh{m};
    auto start = m.word(o.ai + 0x244);
    const auto actor = navigation::read(m, o.ai + 0x30);
    const float gap = xy(actor, player);
    if (!mesh.valid() || !mesh.enabled(start) || !m.word(o.ai + 0x258) ||
        !actor.valid() || !player.valid() || gap < 0.05f || navigation::distance(actor, player) >= 5.95f ||
        !mesh.inside(start, actor))
        return false;
    const auto net = mesh.network(start);
    const float dx = (actor.x - player.x) / gap, dy = (actor.y - player.y) / gap;
    for (float length : {1.35f, 1.05f, 1.75f}) {
        for (int side : {1, -1}) {
            const float offset = (o.attempts % 2 ? -side : side) * length;
            Point p{actor.x - dy * offset + dx * 0.3f, actor.y + dx * offset + dy * 0.3f, actor.z};
            const auto goal = mesh.locate(p, net);
            if (!mesh.enabled(goal) || !mesh.inside(goal, p))
                continue;
            if (goal != start) {
                bool linked = false;
                if (!mesh.neighbors(start, [&](Address next) { linked |= next == goal; }) || !linked)
                    continue;
                bool gapInPath = false;
                for (float fraction : {0.25f, 0.5f, 0.75f}) {
                    auto mid = navigation::toward(actor, p, fraction);
                    if (!mesh.inside(start, mid) && !mesh.inside(goal, mid))
                        gapInPath = true;
                }
                if (gapInPath)
                    continue;
            }
            if (!floorHeight(mesh, goal, p) || std::abs(p.z - actor.z) > 0.65f ||
                mesh.locate(p, net) != goal || !clearSpot(m, o.ai, p, now))
                continue;
            o.destination = p;
            o.until = now + 1.5f;
            return true;
        }
    }
    return false;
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

inline bool obstructs(Memory m, Address player, Address ai) {
    // The same world-space camera rows used by the first-person weapon.
    auto eye = navigation::read(m, player + 0x11d0);
    auto front = navigation::read(m, player + 0x11b0);
    auto feet = navigation::read(m, ai + 0x30);
    if (!blocks(eye, front, feet, 5.5f))
        return false;
    // Stop at the first soldier, including an enemy in front of this buddy.
    auto obj = m.word(FirstAI);
    for (unsigned i = 0; obj && i < 128; ++i, obj = m.word(obj)) {
        if (!Memory::contains(obj, 0x59c))
            return false;
        if (obj == ai || ((m.word(obj + 0x598) >> 16) & 255) != 4)
            continue;
        auto other = navigation::read(m, obj + 0x30);
        if (xy(eye, other) < xy(eye, feet) && blocks(eye, front, other, 5.5f))
            return false;
    }
    return !obj;
}

template <class Guest>
bool contact(Guest &cpu, Memory m, Address a, Observation &o, Point player, float now) {
    if (!m.word(a + 8)) {
        // The stock function would set movingAway even though no event is sent.
        m.putWord(a + 0x40, 0);
        m.put(a + 0x44, 0);
        cpu.pc = cpu.lr;
        return true;
    }
    if (m.word(a + 0x40) && !(m.number(a + 0x44) >= now)) {
        m.putWord(a + 0x40, 0);
        ++counters.expired;
    }
    const auto actor = navigation::read(m, o.ai + 0x30);
    if (!m.word(a + 0x40) || now - o.contact > 0.5f || xy(actor, o.anchor) >= 0.35f) {
        o.anchor = actor;
        o.stuckSince = now;
        o.attempts = 0;
    }
    o.contact = now;
    const auto active = m.word(o.ai + 0x378), cookie = m.word(o.ai + 0x594);
    const bool walking = active == a && (cookie == 7 || cookie == 8);
    if (now - o.stuckSince < 1.25f || o.attempts >= 2 || m.word(a + 0x28) ||
        m.word(o.ai + 16) != 3 || (active && !walking) || m.word(o.ai + 0x37c) ||
        xy(actor, player) > 1.6f)
        return false;
    o.stuckSince = now;
    if (!sidestep(m, o, player, now))
        return false;
    ++o.attempts;
    ++counters.retries;
    // Event 297 reissues a retreat only for the two retreat cookies. Idle
    // followers need their own normal behavior reconsideration (268).
    cpu.gpr[3] = walking ? m.word(Follow) : m.word(o.ai + 12);
    cpu.gpr[4] = walking ? 297 : 268;
    cpu.gpr[5] = 0;
    cpu.gpr[6] = walking ? m.word(o.ai + 12) : 0;
    cpu.gpr[7] = 1;
    cpu.pc = progression::Trigger;
    return true;
}

// Only change the distance seen by this one follow score. The original
// behavior still chooses when to stop, turn, fight or follow again.
template <class Guest>
void arrival(Guest &cpu, Memory m, Address a, Observation &o, Point player, float now) {
    const auto previous = o.follow;
    o.follow = {};
    const auto ai = o.ai;
    if (!m.word(a + 8) || !player.valid())
        return;
    o.follow = {player, now, 0, now > previous.time && previous.nearby(player, now)};
    if (m.word(a + 0x24) || m.word(a + 0x28) || m.word(a + 0x40) ||
        m.word(ai + 16) != 3 || m.word(ai + 0x378) != a || m.word(ai + 0x37c) ||
        m.word(ai + 0x594) != 2)
        return;
    const float stop = m.number(a + 0x14), restart = m.number(a + 0x18);
    const float gap = static_cast<float>(cpu.fpr[1]);
    if (!(stop > 0 && restart > stop && std::isfinite(restart) && gap >= 0 && std::isfinite(gap)))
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
    const auto top = m.word(ai + 0xb84);
    const auto offset = top - (ai + 0x7c0);
    return !m.word(ai + 0x378) && offset < 15 * 0x40 && offset % 0x40 == 0 && m.word(top) &&
           m.word(top + 0x20) == 6 && !(m.word(top + 0x28) >> 24) &&
           Memory::contains(m.word(top + 0x24), 48) &&
           navigation::distance(navigation::read(m, top + 16), goal) < 0.01f;
}

template <class Guest>
bool tactics(Guest &cpu, Memory m, const Observation &o, Address p, Point player, float now) {
    const auto ai = o.ai, a = ai + Offset;
    // Only the enabled BuddyFollow moving zone owned by the live player.
    if (!m.word(a + 8) || !m.onFoot(p) || !player.valid() ||
        m.word(ai + 0x344) != 1 || m.word(ai + 0x360) != p)
        return false;
    const auto state = m.word(ai + 16);
    const float stop = m.number(a + 0x14), start = m.number(a + 0x18), attack = m.number(a + 0x1c);
    if (!(stop > 0 && start > stop && attack >= start && std::isfinite(attack)))
        return false;
    const float radius = m.number(ai + 0x364);
    if (cpu.pc == CoverScore) {
        // On combat entry cover can score before BuddyFollow updates
        // GetStartDistance. Match that pending radius, then run the game's
        // entire cover search (including protection and availability).
        const auto cv = ai + Cover;
        if (cpu.lr == 0x800e28c4 && state == 4 && radius == start && attack > start &&
            Memory::contains(cv, 0x54) && m.word(cv) == ai && m.word(cv + 8) &&
            m.word(cv + 12) == 0x802e8180 && !m.word(cv + 0x18) && !m.word(cv + 0x50)) {
            m.put(ai + 0x364, attack);
            ++counters.coverZones;
        }
        return false;
    }

    // AIStartAStarPathWalkToMovePoint, before starting a fresh walk.
    const auto sp = cpu.gpr[1], dest = m.word(ai + 0x1e8);
    if (cpu.lr != MovePoint || !Memory::contains(sp, 40) || m.word(sp + 36) != 0x800f6590 ||
        !Memory::contains(dest, 12) || !m.word(ai + 0x258) || m.word(ai + 0x1ec) ||
        m.word(ai + 0x594) || m.word(ai + 0x37c) || !m.word(a + 0x24) ||
        m.word(a + 0x28) || m.word(a + 0x40) || !o.follow.stationary ||
        !o.follow.nearby(player, now) || radius != (state == 4 ? attack : start))
        return false;
    const auto goal = navigation::read(m, dest), actor = navigation::read(m, ai + 0x30);
    const float arrival = m.number(ai + 0x1e4);
    // PathWalkStep can finish within arrival + 0.5. Decline only if even
    // the nearest successful endpoint is beyond the follow recall line.
    if (!goal.valid() || !actor.valid() || xy(actor, player) > radius ||
        !(arrival > 0 && xy(goal, player) > radius + arrival + 0.5f))
        return false;

    const auto type = m.word(ai + 0x1e0), target = m.word(ai + 0xb4);
    // A soldier can remember the last enemy after leaving combat.
    // Preserve scripted targets and other actors. A visible enemy
    // also takes priority over the investigation filter.
    if (m.word(ai + 0xb0) || m.word(ai + 0xb8) ||
        (target && (!Memory::contains(target, 0x59c) || m.word(target + 0x598) >> 16 != 0x0204)))
        return false;
    if (state == 3 && type == 11 && !cpu.gpr[30] && (!target || !m.word(ai + 0xd8)) &&
        investigating(m, ai, goal)) {
        ++counters.investigations;
    } else if (state == 4 && type == 2 && !cpu.gpr[30] && target && !m.word(ai + 0x378) &&
               !m.word(ai + 0xd8) && m.word(ai + 0xd4) &&
               navigation::distance(navigation::read(m, ai + 0xc0), goal) < 0.01f) {
        // UpdateArbitraryPoint follows a live target or its last seen
        // position. Only the latter is a fixed destination we can reject.
        ++counters.pursuits;
    } else if (state == 4 && type == 3 && cpu.gpr[30] == 1 && target &&
               m.word(ai + 0x378) == ai + Rifle && m.word(ai + Rifle) == ai &&
               m.word(ai + Rifle + 12) == 0x802e7ea0) {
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
template <class Guest>
bool aim(Guest &cpu, Memory m, Address a, Observation &o, Address p, float now) {
    const auto ai = o.ai, soldier = m.word(ai + 8);
    if (!(m.word(p + 0xd44) & 0x08000000) ||
        !m.word(a + 8) || m.word(a + 0x28) || m.word(a + 0x40) || m.word(ai + 16) != 3 ||
        m.word(ai + 0x378) || m.word(ai + 0x37c) ||
        !Memory::contains(soldier, 0x1050) || !Memory::contains(m.word(0x803e6d90), 4)) {
        o.dwell = -1;
        return false;
    }
    if (now < o.cooldown) {
        // Briefly suppress ordinary follow at the chosen spot while the
        // player is still sighted. Only this follow score sees the override.
        if (navigation::distance(navigation::read(m, ai + 0x30), o.destination) < 0.65f)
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
    auto chest = navigation::read(m, soldier + 0x1040);
    if (!chest.valid() || navigation::distance(chest, navigation::read(m, ai + 0x30)) > 2)
        return false;
    cpu.gpr[28] = Checking;
    cpu.gpr[29] = ~Checking;
    cpu.fpr[30] = cpu.fpr[1];
    cpu.gpr[3] = p + 0x11d0;
    cpu.gpr[4] = soldier + 0x1040;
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
    if (!p || m.word(0x802c1b30) || progress.mission != 1 ||
        !(level == 3 || level == 4 || level == 5 || level == 7 || level == 8 || level == 9))
        return false;
    const bool tactical = cpu.pc == CoverScore || cpu.pc == MovePoint;
    if (tactical && !followEnabled)
        return false;
    const auto a = cpu.pc == CoverScore ? cpu.gpr[3] - Cover + Offset :
                   cpu.pc == MovePoint ? cpu.gpr[3] + Offset :
                   cpu.pc == ScoredDistance ? cpu.gpr[31] :
                   cpu.pc == navigation::Retreat ? cpu.gpr[3] - 0x230 + Offset : cpu.gpr[3];
    const auto ai = a - Offset;
    const float now = m.number(Clock);
    if (!buddy(m, ai) || !std::isfinite(now) || now < 0)
        return false;
    auto &o = squad.observe(ai, m.word(m.word(ai + 12) + 36), now, play::session->motionEpoch);
    const Point player = navigation::read(m, p + 0x80);
    if (tactical)
        return tactics(cpu, m, o, p, player, now);
    if (cpu.pc == Disable || cpu.pc == Enable) {
        if (cpu.pc == Disable || !m.word(a + 8)) {
            o = {};
            if (retryEnabled) {
                m.putWord(a + 0x40, 0);
                m.put(a + 0x44, 0);
            }
        }
    } else if (cpu.pc == Bump && retryEnabled) {
        return contact(cpu, m, a, o, player, now);
    } else if (cpu.pc == ScoredDistance && !visionResult) {
        if (cpu.lr != ScoredDistance || !Memory::contains(cpu.gpr[1], 0x18) ||
            m.word(cpu.gpr[1] + 0x14) != 0x800e52e0 || !m.onFoot(p)) {
            o.follow = {};
            o.dwell = -1;
            return false;
        }
        if (followEnabled)
            arrival(cpu, m, a, o, player, now);
        return yieldEnabled && aim(cpu, m, a, o, p, now);
    } else if (visionResult && yieldEnabled) {
        if (!cpu.gpr[3] && sidestep(m, o, player, now)) {
            // Let the original scoring, priority and start logic run.
            m.putWord(a + 0x40, 1);
            m.put(a + 0x44, now + 1.5f);
            o.cooldown = now + 2.5f;
            ++counters.yields;
        }
    } else if (cpu.pc == navigation::Retreat && now < o.until && cpu.lr == 0x800dcbc8 &&
               cpu.gpr[31] == p && !cpu.gpr[5] && cpu.fpr[1] == 6 &&
               Memory::contains(cpu.gpr[1], 0x48) && m.word(cpu.gpr[1] + 0x44) == 0x800fbd00 &&
               Memory::contains(cpu.gpr[26], 12) && m.word(a + 0x40)) {
        // Consume only the original six-unit move-point request. The game
        // still walks the route, handles collisions and reports completion.
        navigation::write(m, cpu.gpr[26], o.destination);
        cpu.pc = 0x800dcbfc;
        ++counters.steps;
        return true;
    }
    return false;
}
} // namespace enhanced::companions
