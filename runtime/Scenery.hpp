// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "StaticProps.hpp"

// Read-only queries against the current GR8E69 CWorldVolume. The world streams
// compartments in and out, including across state loads. Keep no guest pointers
// or geometry between requests, and never touch the game's triangle visit marks.
namespace enhanced::scenery {
using play::Memory;
namespace detail {
struct Vec {
    float x, y, z;
    Vec operator+(Vec p) const { return {x + p.x, y + p.y, z + p.z}; }
    Vec operator-(Vec p) const { return {x - p.x, y - p.y, z - p.z}; }
    Vec operator*(float t) const { return {x * t, y * t, z * t}; }
    float dot(Vec p) const { return x * p.x + y * p.y + z * p.z; }
    Vec cross(Vec p) const { return {y * p.z - z * p.y, z * p.x - x * p.z, x * p.y - y * p.x}; }
    float squared() const { return dot(*this); }
    bool valid() const { return std::isfinite(squared()); }
};
inline Vec read(Memory m, unsigned a) { return {m.number(a), m.number(a + 4), m.number(a + 8)}; }
inline float unit(float x) { return std::clamp(x, 0.f, 1.f); }

// Squared distance from the segment p..p+v to one triangle edge. Project the
// nearest points onto both finite segments, including parallel and point cases.
inline float edgeDistance(Vec p, Vec v, Vec a, Vec b) {
    const Vec edge = b - a, r = p - a;
    const float vv = v.squared(), ee = edge.squared(), ve = v.dot(edge);
    const float vr = v.dot(r), er = edge.dot(r);
    if (ee < 1e-10f)
        return (r + v * (vv > 0 ? unit(-vr / vv) : 0)).squared();
    const float det = vv * ee - ve * ve;
    float s = det > 0 ? unit((ve * er - ee * vr) / det) : 0;
    const float t = unit((er + ve * s) / ee);
    if (vv > 0)
        s = unit((ve * t - vr) / vv);
    return (r + v * s - edge * t).squared();
}

inline float triangleDistance(Vec p, Vec v, Vec a, Vec b, Vec c) {
    const auto n = (b - a).cross(c - a);
    const float nv = n.dot(v);
    const auto nearest = p + v * (nv != 0 ? unit(n.dot(a - p) / nv) : 0);
    if (n.squared() > 1e-12f && n.dot((b - a).cross(nearest - a)) >= 0 &&
        n.dot((c - b).cross(nearest - b)) >= 0 && n.dot((a - c).cross(nearest - c)) >= 0) {
        const float d = n.dot(nearest - a);
        return d * d / n.squared();
    }
    return std::min({edgeDistance(p, v, a, b), edgeDistance(p, v, b, c), edgeDistance(p, v, c, a)});
}

struct Sweep {
    Memory m;
    Vec from, to;
    float radius;
    unsigned budget = 16384;
    bool blocked = false;

    bool clearTriangle(unsigned tri) {
        const auto material = m.word(tri + 12);
        const auto db = m.word((material & 0x80000000) ? 0x802c1bc0 : 0x802c1bc4);
        const unsigned surface = material & 0xffff;
        if (Memory::contains(db, 56) && surface < m.word(db + 32)) {
            const unsigned table = m.word(db + 52);
            if (Memory::contains(table, 12 * (surface + 1)) && (m.word(table + surface * 12) & 0x20000))
                return true; // CSurfaceType::IsPassThru for animated objects
        }
        const auto i = m.word(tri), j = m.word(tri + 4), k = m.word(tri + 8);
        if (!Memory::contains(i, 12) || !Memory::contains(j, 12) || !Memory::contains(k, 12))
            return false;
        const Vec a = read(m, i), b = read(m, j), c = read(m, k);
        if (!a.valid() || !b.valid() || !c.valid())
            return false;
        const float closest = triangleDistance(from, to - from, a, b, c);
        if (closest >= radius * radius)
            return true;
        // Allow an actor already brushing a wall to get out, but never to
        // cross it or move deeper before getting out on the other side.
        const float start = triangleDistance(from, {}, a, b, c);
        if (closest + 1e-7f >= start && triangleDistance(to, {}, a, b, c) > start + 1e-7f)
            return true;
        blocked = true;
        return false;
    }

    bool clearGroup(unsigned g) {
        if (!Memory::contains(g, 20))
            return false;
        const Vec normal = read(m, g);
        // Match the soldier's walkable-surface threshold. Floor support and
        // traversable slopes remain the responsibility of normal locomotion.
        if (!normal.valid() || !std::isfinite(m.number(g + 12)))
            return false;
        if (std::abs(normal.z) >= 0.642f)
            return true;
        const float plane = m.number(g + 12), d0 = normal.dot(from) - plane, d1 = normal.dot(to) - plane;
        if (std::min(d0, d1) > radius || std::max(d0, d1) < -radius)
            return true;
        const unsigned mark = m.word(g + 16), count = std::min(mark, 0u - mark);
        if (count > budget || !Memory::contains(g, 20 + count * 4))
            return false;
        budget -= count;
        for (unsigned i = 0; i < count; ++i) {
            const auto tri = m.word(g + 20 + i * 4);
            if (!Memory::contains(tri, 16) || !clearTriangle(tri))
                return false;
        }
        return true;
    }

    // Visit both sides of a split reached by the swept sphere. Bound depth
    // and total work independently in case a streaming record is incomplete.
    bool clearNode(unsigned node, unsigned depth) {
        if (!depth || !budget || !Memory::contains(node, 28))
            return false;
        --budget;
        if (m.word(node) == 1) {
            const Vec normal = read(m, node + 12);
            const float plane = m.number(node + 24);
            if (!normal.valid() || !std::isfinite(plane))
                return false;
            const float d0 = normal.dot(from) - plane, d1 = normal.dot(to) - plane;
            const auto front = m.word(node + 4), back = m.word(node + 8);
            return (!front || std::max(d0, d1) < -radius || clearNode(front, depth - 1)) &&
                   (!back || std::min(d0, d1) > radius || clearNode(back, depth - 1));
        }
        if (m.word(node) != 2 || !Memory::contains(node, 68))
            return false;
        const unsigned count = m.word(node + 64);
        if (count > budget || !Memory::contains(node, 68 + count * 4))
            return false;
        budget -= count;
        for (unsigned i = 0; i < count; ++i)
            if (!clearGroup(m.word(node + 68 + i * 4)))
                return false;
        return true;
    }

    bool clear() {
        if (!m.ram || !from.valid() || !to.valid() || !(radius > 0 && radius <= 1))
            return false;
        if (props::blocked(m, from, to, radius)) {
            blocked = true;
            return false;
        }
        const auto world = m.word(0x803e6da8);
        if (!world)
            return true; // No world volume loaded
        if (!Memory::contains(world, 0xf0))
            return false;
        const auto head = world + 0xe4;
        const unsigned count = m.word(world + 0xd4);
        if (count > 64)
            return false;
        auto link = m.word(head + 4);
        for (unsigned i = 0; i < count; ++i, link = m.word(link + 4)) {
            if (link == head || !Memory::contains(link, 12))
                return false;
            const auto object = m.word(link + 8);
            if (!Memory::contains(object, 44))
                return false;
            const auto lo = read(m, object + 16), hi = read(m, object + 32);
            if (std::max(from.x, to.x) + radius < lo.x || std::min(from.x, to.x) - radius > hi.x ||
                std::max(from.y, to.y) + radius < lo.y || std::min(from.y, to.y) - radius > hi.y ||
                std::max(from.z, to.z) + radius < lo.z || std::min(from.z, to.z) - radius > hi.z)
                continue;
            const auto db = m.word(object + 4);
            if (!db)
                continue;
            if (!Memory::contains(db, 56) || m.word(db) != 14)
                return false;
            const auto root = m.word(db + (m.word(db + 28) ? 48 : 44));
            if (root && !clearNode(root, 32))
                return false;
        }
        return !count || link == head;
    }
};
} // namespace detail

template <class Point>
bool clearAt(Memory m, Point feet, float height, float radius) {
    const detail::Vec p{feet.x, feet.y, feet.z + height};
    // Only veto an accepted cover point on positive evidence. Incomplete
    // streaming data must not deprive the guest of its existing selection.
    detail::Sweep query{m, p, p, radius};
    query.clear();
    return !query.blocked;
}

template <class Point>
bool clearPath(Memory m, Point start, Point end, float radius = 0.30f) {
    // Use the same 0.01 contact tolerance as CSoldierObject::OnCollision.
    return detail::Sweep{m, {start.x, start.y, start.z + radius},
                         {end.x, end.y, end.z + radius}, radius - 0.01f}.clear();
}
} // namespace enhanced::scenery
