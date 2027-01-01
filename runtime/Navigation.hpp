// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Avoidance.hpp"
#include "NetworkLayout.hpp"
#include "TriggerLayout.hpp"
#include <array>
#include <functional>
#include <queue>
#include <variant>
#include <vector>

namespace enhanced::navigation {
using npc::AreaNode;
using npc::AreaWalk;

// GR8E69 rev 0. No retained guest pointers or host timers across checkpoint loads.
inline bool retreatEnabled = true, recoveryEnabled = true, routesEnabled = true;
inline bool groundRecoveryEnabled = true;
struct Counters {
    unsigned walks = 0, retreats = 0, retries = 0, crossings = 0, groundSkips = 0;
};
inline Counters counters; // CPU thread only, reported after profiling stops

constexpr Address Retreat = 0x800ebab8, Progress = 0x800eaab0, Walk = 0x800eaf30,
                  Walk3D = 0x800eaf1c,
                  CrossNetwork = 0x800ec54c, SameNetwork = 0x800ec564;
constexpr bool boundary(Address pc) {
    return pc == Retreat || pc == Progress || pc == Walk || pc == Walk3D ||
           pc == CrossNetwork || pc == SameNetwork;
}

// Live 16-byte area records. Ordinary links store a 14-bit index and two edge
// vertex numbers. The game's A* expansion also excludes areas with inArea clear.
struct Mesh {
    Memory m;
    Address vertices = m.word(0x802c3470), points = m.word(0x802c3474);
    Address base = m.word(0x802c3478), count = m.word(0x802c347c);
    Address trees = m.word(0x802c3480), networks = m.word(0x802c3484);

    bool valid() const {
        return count && count <= 0x4000 && points && points <= 65536 && networks && networks <= 256 &&
               Memory::contains(base, sizeof(AreaNode) * count) &&
               Memory::contains(vertices, sizeof(npc::XYZ) * points) &&
               Memory::contains(trees, sizeof(npc::Tree) * networks);
    }
    bool cell(Address a) const {
        return a >= base && (a - base) % sizeof(AreaNode) == 0 && (a - base) / sizeof(AreaNode) < count;
    }
    unsigned index(Address a) const { return (a - base) / sizeof(AreaNode); }
    unsigned network(Address a) const { return m.word(a + npc::AreaFlags) & 255; }
    bool enabled(Address a) const { return cell(a) && (m.word(a + npc::AreaFlags) & 0xff00); }
    unsigned corners(Address a) const {
        auto flags = m.word(a + npc::AreaFlags);
        return (flags >> 24) + ((flags >> 16) & 255);
    }
    // Imported BPD arrays can be two-byte aligned even for four-byte link records.
    unsigned half(Address entry) const {
        return (m.word(entry & ~3u) >> ((entry & 2) ? 0 : 16)) & 0xffff;
    }
    bool vertex(Address a, unsigned i, Point &out) const {
        const Address indices = m.word(a + offsetof(AreaNode, indices));
        if (!Memory::contains(indices & ~3u, 4 + 2 * (i + 1)) || (indices & 1))
            return false;
        const auto v = half(indices + 2 * i);
        if (v >= points)
            return false;
        out = read(m, vertices + sizeof(npc::XYZ) * v);
        return out.valid();
    }
    bool center(Address a, Point &out) const {
        Point sum{};
        const auto n = corners(a);
        if (n < 3)
            return false;
        for (unsigned i = 0; i < n; ++i) {
            Point v;
            if (!vertex(a, i, v))
                return false;
            sum.x += v.x;
            sum.y += v.y;
            sum.z += v.z;
        }
        out = {sum.x / n, sum.y / n, sum.z / n};
        return out.valid();
    }
    bool inside(Address a, Point p, bool allowContact = false) const {
        // A BSP leaf also covers space outside the convex walkable boundary.
        const auto n = corners(a);
        Point prev;
        if (n < 3 || !vertex(a, n - 1, prev) || !p.valid())
            return false;
        int side = 0;
        for (unsigned i = 0; i < n; ++i) {
            Point v;
            if (!vertex(a, i, v))
                return false;
            float cross = (p.y - prev.y) * (v.x - prev.x) - (p.x - prev.x) * (v.y - prev.y);
            // Match ContainsPoint's 0.1 cross-product tolerance at a stuck
            // walker's feet only. Cap the distance too for very short edges.
            const float tolerance = allowContact ? std::clamp(0.05f * xy(prev, v), 0.001f, 0.1f) : 0.001f;
            if (std::abs(cross) >= tolerance) {
                int sign = cross > 0 ? 1 : -1;
                if (side && side != sign)
                    return false;
                side = sign;
            }
            prev = v;
        }
        return side != 0;
    }
    template <class Visit> bool neighbors(Address a, Visit visit) const {
        const auto n = (m.word(a + npc::AreaFlags) >> 16) & 255;
        const auto links = m.word(a + offsetof(AreaNode, links));
        if (n && ((links & 1) || !Memory::contains(links & ~3u, sizeof(npc::Link) * n + (links & 2))))
            return false;
        for (unsigned i = 0; i < n; ++i) {
            auto id = half(links + sizeof(npc::Link) * i) & 0x3fff;
            if (id >= count)
                return false;
            const Address next = base + sizeof(AreaNode) * id;
            if (enabled(next) && network(next) == network(a))
                visit(next);
        }
        return true;
    }

    // Never introduce a portal detour when ordinary A* can stay on this network.
    bool connected(Address start, Address goal) const {
        std::vector<bool> seen(count);
        std::vector<Address> open{start};
        seen[index(start)] = true;
        while (!open.empty()) {
            auto a = open.back();
            open.pop_back();
            if (a == goal)
                return true;
            if (!neighbors(a, [&](Address next) {
                    if (!seen[index(next)]) {
                        seen[index(next)] = true;
                        open.push_back(next);
                    }
                }))
                return true; // malformed adjacency, defer to the guest
        }
        return false;
    }

    // The original partition uses positive child indices and complemented leaves.
    Address locate(Point p, unsigned net) const {
        if (!p.valid())
            return 0;
        for (unsigned i = 0; i < networks; ++i) {
            const Address t = trees + sizeof(npc::Tree) * i;
            if (m.word(t + offsetof(npc::Tree, network)) >> 24 != net)
                continue;
            const auto root = m.word(t + offsetof(npc::Tree, branches));
            const auto n = m.word(t + offsetof(npc::Tree, count));
            if (!n || n > 65536 || !Memory::contains(root, n * sizeof(npc::Branch)))
                return 0;
            unsigned at = 0;
            for (unsigned depth = 0; depth < n && at < n; ++depth) {
                const Address b = root + sizeof(npc::Branch) * at;
                const auto plane = read(m, b + offsetof(npc::Branch, normal));
                const float d = p.x * plane.x + p.y * plane.y + p.z * plane.z +
                                m.number(b + offsetof(npc::Branch, distance));
                if (!std::isfinite(d))
                    return 0;
                at = m.word(b + (d > 0 ? offsetof(npc::Branch, front) : offsetof(npc::Branch, back)));
                if (~at < count) {
                    const Address a = base + sizeof(AreaNode) * ~at;
                    return network(a) == net ? a : 0;
                }
                if (!at)
                    return 0;
            }
        }
        return 0;
    }
};

// Interpolate the landing height on a fan of the convex cell's triangles.
// Do not submit a point in the air when the companion is standing on a slope.
inline bool floorHeight(const Mesh &mesh, Address cell, Point &point) {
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

// Prefer a short sidestep clear of the player-to-buddy line. Search only
// nearby connected polygons. Interpolate XYZ on the polygon, never toward Z=0.
struct UnsupportedRetreat {};
struct BlockedRetreat {};
using RetreatResult = std::variant<UnsupportedRetreat, BlockedRetreat, Point>;
inline RetreatResult stepAside(const Mesh &mesh, Address start, Point actor, Point player, Address ai = 0) {
    Point out{};
    if (!mesh.enabled(start) || !actor.valid() || !player.valid() ||
        mesh.locate(actor, mesh.network(start)) != start)
        return UnsupportedRetreat{};
    const float gap = xy(actor, player);
    if (gap >= 6)
        return UnsupportedRetreat{};
    const float now = mesh.m.number(AIClock);
    std::array<Address, 64> queue{start};
    unsigned end = 1;
    float best = -1;
    bool metDistance = false;
    for (unsigned j = 0; j < end; ++j) {
        auto a = queue[j];
        Point middle;
        if (!mesh.center(a, middle))
            return UnsupportedRetreat{};
        for (unsigned i = 0; i < mesh.corners(a); ++i) {
            Point v;
            if (!mesh.vertex(a, i, v))
                return UnsupportedRetreat{};
            const float radius = xy(v, middle);
            const auto p = toward(v, middle, radius > 0.5f ? 0.5f / radius : 1.f);
            const float away = xy(p, player), travel = xy(p, actor);
            if (away < gap + 0.5f || travel < 0.6f || travel > 12 || away < travel ||
                mesh.locate(p, mesh.network(start)) != a)
                continue;
            const float side = std::abs((p.x - actor.x) * (actor.y - player.y) -
                                        (p.y - actor.y) * (actor.x - player.x)) / std::max(0.01f, gap);
            const float score = std::min(6.f, away) + std::min(1.f, side) - 0.05f * travel;
            // Use a shorter clear point only in confined spaces.
            if ((away >= 6 && !metDistance) || ((away >= 6) == metDistance && score > best)) {
                // In a single cell the walk is direct. Across several cells
                // the guest routes around corners, so check only the landing.
                const auto from = a == start ? actor : p;
                if (freeSpace(mesh.m, ai, from, p, now) < 0 ||
                    !clearDetour(mesh.m, ai, from, p))
                    continue;
                metDistance = away >= 6;
                best = score;
                out = p;
            }
        }
        if (!mesh.neighbors(a, [&](Address next) {
                if (end < queue.size() &&
                    std::find(queue.begin(), queue.begin() + end, next) == queue.begin() + end)
                    queue[end++] = next;
            }))
            return UnsupportedRetreat{};
    }
    if (best < 0) return BlockedRetreat{};
    return out;
}

struct Crossing {
    Address from, to, entrance, exit;
    Point in, out;
};

inline bool trigger(Memory m, Address object, Point &p) {
    namespace t = layout::trigger;
    if (!Memory::contains(object, sizeof(t::Record)))
        return false;
    const auto data = m.word(object + t::Properties);
    const unsigned offset = (m.word(object + t::Flags) & t::Flex) ? t::FlexPosition : t::LegacyPosition;
    if (!Memory::contains(data, offset + sizeof(t::Vector)))
        return false;
    p = read(m, data + offset);
    return p.valid();
}

// Walk the live network map and its per-network link lists, including only
// registered directions. An unpaired record is not a traversable crossing.
inline bool crossings(const Mesh &mesh, std::vector<Crossing> &edges) {
    using layout::network::TreeLinks;
    using layout::network::MapNode;
    using layout::network::ListLinks;
    using layout::network::LinkNode;
    auto m = mesh.m;
    const auto header = m.word(layout::network::HeaderSlot);
    const auto size = m.word(layout::network::CountSlot);
    if (!size || size > 256 || !Memory::contains(header, sizeof(TreeLinks)))
        return false;
    std::vector<Address> stack{m.word(header + offsetof(TreeLinks, parent))};
    unsigned seen = 0, links = 0;
    while (!stack.empty()) {
        const auto node = stack.back();
        stack.pop_back();
        if (++seen > size || !Memory::contains(node, sizeof(MapNode)))
            return false;
        for (auto child : {m.word(node + offsetof(MapNode, tree.left)),
                           m.word(node + offsetof(MapNode, tree.right))})
            if (child)
                stack.push_back(child);
        // Network IDs and map keys occupy only the first byte of their words.
        const auto net = m.word(node + offsetof(MapNode, id)) >> 24;
        const auto head = m.word(node + offsetof(MapNode, listHead));
        if (net != m.word(node + offsetof(MapNode, key)) >> 24 ||
            !Memory::contains(head, sizeof(ListLinks)))
            return false;
        for (Address link = m.word(head + offsetof(ListLinks, next)); link != head;
             link = m.word(link + offsetof(LinkNode, list.next))) {
            if (++links > 1024 || !Memory::contains(link, sizeof(LinkNode)))
                return false;
            Crossing c{};
            c.entrance = m.word(link + offsetof(LinkNode, toTrigger));
            c.exit = m.word(link + offsetof(LinkNode, fromTrigger));
            if (!c.entrance || !c.exit)
                continue;
            if (!trigger(m, c.entrance, c.in) || !trigger(m, c.exit, c.out))
                return false;
            c.from = mesh.locate(c.in, net);
            c.to = mesh.locate(c.out, m.word(link + offsetof(LinkNode, network)) >> 24);
            if (!c.from || !c.to)
                return false;
            if (mesh.enabled(c.from) && mesh.enabled(c.to))
                edges.push_back(c);
        }
    }
    return seen == size;
}

// Compare full walks through active cells and registered trigger pairs. Costs
// approximate walking via cell centers. The guest runs A* for each actual leg.
inline const Crossing *route(const Mesh &mesh, Address start, Address goal, Point actor, Point target,
                             const std::vector<Crossing> &edges) {
    if (!mesh.enabled(start) || !mesh.enabled(goal) || start == goal || edges.empty() ||
        !actor.valid() || !target.valid())
        return nullptr;
    struct Label {
        float cost = INFINITY;
        Point center{};
        const Crossing *first = nullptr;
    };
    using Entry = std::pair<float, Address>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> pending;
    std::vector<Label> labels(mesh.count);
    labels[mesh.index(start)] = {0, actor, nullptr};
    pending.emplace(0, start);
    while (!pending.empty()) {
        auto [cost, a] = pending.top();
        pending.pop();
        const auto &here = labels[mesh.index(a)];
        if (cost > here.cost)
            continue;
        if (a == goal)
            return here.first;
        auto relax = [&](Address next, const Crossing *via) {
            auto &there = labels[mesh.index(next)];
            if (there.cost <= here.cost)
                return;
            Point p = target;
            if (next != goal && !mesh.center(next, p))
                return;
            const auto length = via ? distance(here.center, via->in) + distance(via->in, via->out) +
                                          distance(via->out, p)
                                    : distance(here.center, p);
            if (here.cost + length < there.cost) {
                there = {here.cost + length, p, here.first ? here.first : via};
                pending.emplace(there.cost, next);
            }
        };
        if (!mesh.neighbors(a, [&](Address next) { relax(next, nullptr); }))
            return nullptr;
        for (const auto &edge : edges)
            if (edge.from == a)
                relax(edge.to, &edge);
    }
    return nullptr;
}

// The original walker has already resolved target volume (r30) and called
// GetClosestPathNode. Keep border projection and failures on the guest path.
template <class Guest> bool destination(Guest &cpu, Memory m) {
    const auto path = cpu.gpr[28], end = cpu.gpr[27], goalSlot = cpu.gpr[26], target = cpu.gpr[31];
    if (!Memory::contains(path, sizeof(AreaWalk)) || end != path + offsetof(AreaWalk, destination) ||
        !Memory::contains(goalSlot, sizeof(Address)) || !Memory::contains(target, sizeof(npc::XYZ)) ||
        !m.word(layout::network::CountSlot))
        return false;
    const auto body = m.word(path + offsetof(AreaWalk, physics));
    const auto start = m.word(path + offsetof(AreaWalk, startNode));
    Mesh mesh{m};
    if (!mesh.valid() || !mesh.enabled(start) || !Memory::contains(body, sizeof(npc::Physics)) ||
        mesh.network(start) != cpu.gpr[29] || !mesh.cell(cpu.gpr[3]))
        return false;
    auto p = read(m, target);
    const auto goal = mesh.locate(p, cpu.gpr[30]);
    if (!mesh.cell(goal) || goal == start ||
        (cpu.pc == SameNetwork && (goal != cpu.gpr[3] || !mesh.inside(goal, p) ||
                                   mesh.connected(start, goal))))
        return false;
    std::vector<Crossing> edges;
    if (!crossings(mesh, edges))
        return false;
    auto chosen = route(mesh, start, goal, read(m, body + offsetof(npc::Physics, position)), p, edges);
    if (!chosen) {
        if (cpu.pc == SameNetwork)
            return false;
        // A registered network ID is insufficient if every approach is blocked.
        m.putWord(path + offsetof(AreaWalk, followLink), 0);
        m.putWord(path + offsetof(AreaWalk, linkStart), 0);
        m.putWord(path + offsetof(AreaWalk, linkEnd), 0);
        cpu.gpr[3] = 0xffffffffu;
        cpu.pc = 0x800ec5e4;
        return true;
    }
    ++counters.crossings;
    m.putWord(path + offsetof(AreaWalk, followLink), 1);
    m.putWord(path + offsetof(AreaWalk, linkStart), chosen->entrance);
    m.putWord(path + offsetof(AreaWalk, linkEnd), chosen->exit);
    write(m, end, chosen->in);
    m.putWord(goalSlot, chosen->from);
    cpu.gpr[3] = 3;
    cpu.pc = 0x800ec5e4; // FindDestinationOnNetwork epilogue
    return true;
}

// The original one-second sample deadline, best squared distance and streak
// are serialized by the game. Small oscillations must not count as progress.
inline bool stalled(Memory m, Address path, float squared) {
    const auto old = m.number(path + offsetof(AreaWalk, bestDistanceSquared));
    // Two opposing detours can gain a fraction of a stride by returning to
    // the same wall. Require more than that while recovering.
    const auto misses = m.word(path + offsetof(AreaWalk, stalledChecks));
    const float minimum = misses >= 2 ? 0.10f : 0.05f;
    const bool advanced = !(old > 0) || std::sqrt(squared) + minimum < std::sqrt(old);
    const auto streak = advanced ? 0u : misses + 1;
    if (streak >= 4)
        ++counters.retries;
    if (advanced)
        m.put(path + offsetof(AreaWalk, bestDistanceSquared), squared);
    m.putWord(path + offsetof(AreaWalk, stalledChecks), streak >= 4 ? 0 : streak);
    return streak >= 4;
}

// Only ordinary enemy A* walks can shorten their sidestep. Leave scripted
// movement, forced cover, links and longer routes to the existing recovery.
inline bool localEnemyWalk(Memory m, Address ai, Address cell) {
    using AI = npc::SoldierAI;
    using Soldier = npc::SoldierObject;
    if (!Memory::contains(ai, sizeof(AI)) || m.word(ai + npc::Team) >> 16 != 0x0204 ||
        !(m.number(ai + offsetof(npc::Actor, health)) > 0) || m.word(ai + npc::WalkType) != 2 ||
        m.word(ai + npc::State) == 1 || m.word(ai + offsetof(npc::Object, nonAI)) ||
        m.word(ai + npc::CurrentBehavior) == ai + offsetof(AI, scripted) ||
        m.word(ai + npc::NextBehavior) == ai + offsetof(AI, scripted) ||
        m.word(ai + offsetof(AI, scripted.active)) || m.word(ai + offsetof(AI, scripted.pendingScript)) ||
        m.word(ai + offsetof(AI, cover.forced)) || m.word(ai + offsetof(AI, cover.coverScript)))
        return false;
    const auto node = m.word(ai + npc::SceneNode), path = ai + AreaPath;
    return Memory::contains(node, sizeof(Soldier)) && m.word(node + offsetof(Soldier, aiObject)) == ai &&
           !m.word(node + offsetof(Soldier, attached)) && !m.word(path + offsetof(AreaWalk, followLink)) &&
           m.word(path + offsetof(AreaWalk, physics)) == ai + offsetof(npc::Object, physics) &&
           m.word(path + offsetof(AreaWalk, locomotion)) == ai + offsetof(npc::Object, move) &&
           m.word(path + offsetof(AreaWalk, startNode)) == cell &&
           m.word(path + offsetof(AreaWalk, goalNode)) == cell;
}

// Offset only this frame's locomotion objective. Keep the requested destination,
// solution, portal and arrival checks intact. Stay inside the current convex cell.
inline void steer(const Mesh &mesh, Address cell, Point actor, Address objective, unsigned streak,
                  Address ai = 0) {
    if (!mesh.enabled(cell))
        return;
    const auto goal = read(mesh.m, objective);
    const float d = xy(actor, goal);
    if (!(d > 0.5f) || !std::isfinite(d))
        return;
    const float dx = (goal.x - actor.x) / d, dy = (goal.y - actor.y) / d;
    const auto now = mesh.m.number(AIClock), radius = soldierRadius(mesh.m, ai);
    const auto onFloor = [&](Point &p) {
        return floorHeight(mesh, cell, p) &&
               std::abs(p.z - actor.z) <= 0.65f && mesh.locate(p, mesh.network(cell)) == cell;
    };
    const auto valid = [&](Point &p) { return mesh.inside(cell, p) && onFloor(p); };
    const bool inside = mesh.inside(cell, actor);
    // A free point directly beside the actor may still face a wall. Require
    // space for the first stride back toward the goal. Try a slightly wider
    // step around a corner before leaving it to the normal retry.
    Point choice{}, outside[2];
    unsigned count = 0;
    float best = -1;
    for (float width : {0.65f, 1.05f}) {
        if (!inside || best >= 0)
            break;
        for (float side : {width, -width}) {
            const auto offset = streak == 2 ? side : -side;
            Point step{actor.x - 0.12f * dx - offset * dy, actor.y - 0.12f * dy + offset * dx, actor.z};
            if (!mesh.inside(cell, step)) {
                if (width == 0.65f)
                    outside[count++] = step;
                continue;
            }
            if (!onFloor(step))
                continue;
            auto next = toward(step, goal, std::min(1.f, 0.75f / xy(step, goal)));
            if (!valid(next))
                continue;
            const float room = std::min(freeSpace(mesh.m, ai, actor, step, now),
                                        freeSpace(mesh.m, ai, step, next, now));
            if (room < 0 || room <= best || !clearDetour(mesh.m, ai, actor, step) ||
                !clearDetour(mesh.m, ai, step, next))
                continue;
            choice = step;
            best = room;
        }
    }
    // A thin post can leave room to pass even when a full sidestep would
    // leave the cell. Only retry the rejected sides on a blocked approach.
    const auto blocked = [&] {
        // Require positive lower-body contact, not a failed streaming query.
        const auto next = toward(actor, goal, std::min(1.f, 0.75f / d));
        scenery::detail::Sweep probe{mesh.m, {actor.x, actor.y, actor.z + radius},
                                     {next.x, next.y, next.z + radius}, radius - 0.01f};
        probe.clear();
        return probe.blocked;
    };
    Point landing = goal;
    if (count && localEnemyWalk(mesh.m, ai, cell) && mesh.locate(actor, mesh.network(cell)) == cell &&
        valid(landing) && std::abs(landing.z - goal.z) <= 0.1f && blocked()) {
        for (unsigned i = 0; i < count; ++i) {
            // Bisect the convex segment to within 0.021 units of its edge.
            float low = 0, high = 1;
            for (int j = 0; j < 5; ++j) {
                const float mid = (low + high) * 0.5f;
                if (mesh.inside(cell, toward(actor, outside[i], mid)))
                    low = mid;
                else
                    high = mid;
            }
            auto step = toward(actor, outside[i], low);
            if (!low || !valid(step))
                continue;
            // Check the entire return leg. Prefer a shorter escape with
            // equal room so the next update cannot reverse across the post.
            const float room = std::min(freeSpace(mesh.m, ai, actor, step, now),
                                        freeSpace(mesh.m, ai, step, goal, now));
            if (room < 0 || room < best || (room == best && xy(actor, step) >= xy(actor, choice)) ||
                !clearDetour(mesh.m, ai, actor, step) || !clearDetour(mesh.m, ai, step, goal))
                continue;
            choice = step;
            best = room;
        }
    }
    if (best >= 0) {
        write(mesh.m, objective, choice);
        return;
    }

    // A short wall can separate the walker from a nearby corner of the
    // same cell. Allow edge contact at the source on the same BSP leaf.
    // Both turns must still land strictly on the walkable floor.
    if (d > 1.5f || !mesh.inside(cell, goal) ||
        (!inside && !mesh.inside(cell, actor, true)) ||
        mesh.locate(actor, mesh.network(cell)) != cell)
        return;
    Point floor = goal;
    if (!floorHeight(mesh, cell, floor) || std::abs(floor.z - goal.z) > 0.1f ||
        clearDetour(mesh.m, ai, actor, goal))
        return;

    // Back up by one body radius, then check a wider turn past the end
    // of the wall. Issue only the first step. Recheck on the next update.
    const auto clear = [&](Point from, Point to) {
        return freeSpace(mesh.m, ai, from, to, now) >= 0 &&
               clearDetour(mesh.m, ai, from, to);
    };
    for (float side : {1.f, -1.f}) {
        Point step{actor.x - radius * dx - side * 0.65f * dy,
                   actor.y - radius * dy + side * 0.65f * dx, actor.z};
        // At one-field updates a partially completed sidestep can put
        // the next wide turn outside this cell before the actor clears
        // the corner. Retry a narrower turn with all three sweeps.
        const auto turnAt = [&](float width) {
            return Point{actor.x + 0.4f * dx - side * width * dy,
                         actor.y + 0.4f * dy + side * width * dx, actor.z};
        };
        Point turn = turnAt(0.9f);
        if (play::session && play::session->native60Active && inside && !mesh.inside(cell, turn))
            turn = turnAt(0.8f);
        if (valid(step) && valid(turn) && clear(actor, step) && clear(step, turn) && clear(turn, goal)) {
            write(mesh.m, objective, step);
            return;
        }
    }
}

// A navigation cell can remain enabled after its world collision unloads.
// DetectGround clears hurtlingBlocked on each check and sets it only on a
// world miss. Require that result from this walker's live soldier node.
inline bool missingGround(Memory m, Address ai, Address body, Address move) {
    using Soldier = npc::SoldierObject;
    if (!Memory::contains(ai, sizeof(npc::Actor)) || body != ai + offsetof(npc::Object, physics) ||
        move != ai + offsetof(npc::Object, move) || !(m.number(ai + offsetof(npc::Actor, health)) > 0))
        return false;
    const auto team = m.word(ai + npc::Team) >> 16;
    const auto node = m.word(ai + npc::SceneNode);
    return (team == 0x0104 || team == 0x0204) && Memory::contains(node, sizeof(Soldier)) &&
           m.word(node + offsetof(Soldier, aiObject)) == ai &&
           m.word(node + offsetof(Soldier, hurtlingBlocked)) == 1 &&
           m.word(node + offsetof(Soldier, gravity)) == 1 && m.word(node + offsetof(Soldier, groundCheck)) == 1 &&
           !m.word(node + offsetof(Soldier, onGround)) && !m.word(node + offsetof(Soldier, hurtling)) &&
           !m.word(node + offsetof(Soldier, attached));
}

template <class Guest> bool recover(Guest &cpu, Memory m) {
    const auto path = cpu.gpr[31];
    if (!Memory::contains(path, sizeof(AreaWalk)) || m.word(path + offsetof(AreaWalk, walkPhase)) != 1 ||
        m.word(path + offsetof(AreaWalk, pathFinished)) || !m.word(path + offsetof(AreaWalk, startNode)) ||
        !m.word(path + offsetof(AreaWalk, goalNode)))
        return false;
    if (cpu.pc == Progress) {
        // Immediately after DistanceSquared. Continue at the regular deadline
        // update or the guest's existing RetryPath call with its live stack.
        const float sq = cpu.fpr[1];
        if (!std::isfinite(sq) || sq < 0)
            return false;
        cpu.pc = stalled(m, path, sq) ? 0x800eab3c : 0x800eab00;
        return true;
    }

    const auto body = m.word(path + offsetof(AreaWalk, physics));
    const auto move = m.word(path + offsetof(AreaWalk, locomotion));
    if (!Memory::contains(body, sizeof(npc::Physics)) || !Memory::contains(move, sizeof(npc::Locomotion)))
        return false;
    const auto actor = read(m, body + offsetof(npc::Physics, position));
    const float now = m.number(AIClock);
    if (!actor.valid() || !std::isfinite(now))
        return false;
    // UpdateAStarPathWalk can return into the same translated chunk.
    // Both subsequent distance calls always cross a chunk boundary.
    ++counters.walks;
    // Same-cell walks return before the original progress sample.
    if (m.word(path + offsetof(AreaWalk, startNode)) == m.word(path + offsetof(AreaWalk, goalNode))) {
        // Match the specific guest distance call, including its arrival
        // comparison. A height difference must not restart an XY-only walk.
        const auto destination = read(m, path + offsetof(AreaWalk, destination));
        const float d = cpu.pc == Walk ? xy(actor, destination) : distance(actor, destination);
        if (!std::isfinite(d) || !(d - m.number(move + offsetof(npc::Locomotion, arrivalDistance)) >= 0.5f))
            return false;
        const bool sample = now >= m.number(path + offsetof(AreaWalk, commitTime));
        if (sample)
            m.put(path + offsetof(AreaWalk, commitTime), now + 1);
        if (sample && stalled(m, path, d * d)) {
            cpu.gpr[3] = path;
            cpu.gpr[4] = body + offsetof(npc::Physics, position);
            cpu.gpr[5] = path + offsetof(AreaWalk, destination); // unused second vector in this revision
            // Recompute the arrival distance after RetryPath clobbers f1.
            cpu.lr = 0x800eaefc;
            cpu.pc = 0x800eac10;
            return true;
        }
    }
    const auto streak = m.word(path + offsetof(AreaWalk, stalledChecks));
    // Back off for the first 350 ms of each attempt, then resume the walk.
    const auto remaining = m.number(path + offsetof(AreaWalk, commitTime)) - now;
    if ((streak == 2 || streak == 3) && m.word(path + offsetof(AreaWalk, onNetwork)) &&
        remaining > 0.65f && remaining <= 1.001f) {
        // Suppress only the optional offset. The next eligible step reads
        // support again. The normal deadlines and RetryPath still run.
        if (groundRecoveryEnabled && missingGround(m, path - AreaPath, body, move)) {
            ++counters.groundSkips;
            return false;
        }
        Mesh mesh{m};
        if (mesh.valid())
            steer(mesh, m.word(path + offsetof(AreaWalk, currentNode)), actor,
                  move + offsetof(npc::Locomotion, objective), streak, path - AreaPath);
    }
    return false;
}

// Six-unit, option-zero script request through FindRunAwayPoint.
template <class Guest> bool retreatRequest(const Guest &cpu, Memory m, Address player) {
    const auto sp = cpu.gpr[1];
    return cpu.lr == 0x800dcbc8 && cpu.gpr[31] == player && !cpu.gpr[5] && cpu.fpr[1] == 6 &&
           Memory::contains(sp, 0x48) && m.word(sp + 0x44) == 0x800fbd00 &&
           Memory::contains(cpu.gpr[26], sizeof(npc::XYZ));
}

template <class Guest> bool intercept(Guest &cpu) {
    if (!play::logicalFrame(cpu))
        return false;
    Memory m{cpu.ram};
    const auto player = m.soloPlayer();
    if (!player)
        return false;
    if (cpu.pc == Retreat) {
        const auto path = cpu.gpr[3], source = cpu.gpr[4];
        if (!retreatEnabled || !retreatRequest(cpu, m, player) ||
            !Memory::contains(path, sizeof(AreaWalk)) || !m.word(path + offsetof(AreaWalk, onNetwork)) ||
            !Memory::contains(source, sizeof(npc::XYZ)))
            return false;
        const auto body = m.word(path + offsetof(AreaWalk, physics));
        Mesh mesh{m};
        if (!mesh.valid() || !Memory::contains(body, sizeof(npc::Physics)))
            return false;
        auto result = stepAside(mesh, m.word(path + offsetof(AreaWalk, currentNode)),
                                read(m, body + offsetof(npc::Physics, position)), read(m, source), path - AreaPath);
        if (std::holds_alternative<UnsupportedRetreat>(result))
            return false;
        if (std::holds_alternative<BlockedRetreat>(result)) {
            cpu.gpr[3] = 0;
            cpu.pc = cpu.lr; // normal search failure, no unsafe fallback point
            return true;
        }
        ++counters.retreats;
        write(m, cpu.gpr[26], std::get<Point>(result));
        cpu.pc = 0x800dcbfc; // success and normal FindRunAwayPoint epilogue
        return true;
    }
    if (cpu.lr != cpu.pc)
        return false;
    if (cpu.pc == Progress || cpu.pc == Walk || cpu.pc == Walk3D)
        return recoveryEnabled && recover(cpu, m);
    return routesEnabled && (cpu.pc == CrossNetwork || cpu.pc == SameNetwork) && destination(cpu, m);
}
} // namespace enhanced::navigation
