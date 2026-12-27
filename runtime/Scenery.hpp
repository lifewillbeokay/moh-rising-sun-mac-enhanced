// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "StaticProps.hpp"

// Read-only queries against the current GR8E69 CWorldVolume. The world streams
// compartments in and out, including across state loads. Keep no guest pointers
// or geometry between requests, and never touch the game's triangle visit marks.
namespace enhanced::scenery {
using play::Memory;
namespace detail {
namespace abi = layout::world;
using abi::Branch;
using abi::DatabasePrefix;
using abi::GroupPrefix;
using abi::LeafPrefix;
using abi::SubVolumePrefix;
using abi::Triangle;
using abi::VolumeLink;
using abi::WorldPrefix;
using abi::XYZ;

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
inline Vec read(Memory m, unsigned a) {
    return {m.number(a + offsetof(XYZ, x)), m.number(a + offsetof(XYZ, y)), m.number(a + offsetof(XYZ, z))};
}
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

// Shared read-only CDB traversal. The query chooses which normals to
// inspect and how to test a triangle. False stops on invalid data or veto.
template <class Query> bool visitGroup(Query &q, unsigned g) {
    const auto m = q.m;
    if (!Memory::contains(g, sizeof(GroupPrefix)))
        return false;
    const Vec normal = read(m, g + offsetof(GroupPrefix, normal));
    if (!normal.valid() || !std::isfinite(m.number(g + offsetof(GroupPrefix, distance))))
        return false;
    if (!q.accepts(normal))
        return true;
    const float plane = m.number(g + offsetof(GroupPrefix, distance));
    const float d0 = normal.dot(q.from) - plane, d1 = normal.dot(q.to) - plane;
    if (std::min(d0, d1) > q.radius || std::max(d0, d1) < -q.radius)
        return true;
    const unsigned mark = m.word(g + offsetof(GroupPrefix, mark)), count = std::min(mark, 0u - mark);
    if (count > q.budget || !Memory::contains(g, sizeof(GroupPrefix) + count * sizeof(abi::Address)))
        return false;
    q.budget -= count;
    for (unsigned i = 0; i < count; ++i) {
        const auto tri = m.word(g + sizeof(GroupPrefix) + i * sizeof(abi::Address));
        if (!Memory::contains(tri, sizeof(Triangle)) || !q.triangle(tri))
            return false;
    }
    return true;
}

// Visit both sides of a split reached by the swept sphere. Bound depth
// and total work independently in case a streaming record is incomplete.
template <class Query> bool visitNode(Query &q, unsigned node, unsigned depth) {
    const auto m = q.m;
    if (!depth || !q.budget || !Memory::contains(node, sizeof(Branch)))
        return false;
    --q.budget;
    if (m.word(node + offsetof(Branch, type)) == 1) {
        const Vec normal = read(m, node + offsetof(Branch, normal));
        const float plane = m.number(node + offsetof(Branch, distance));
        if (!normal.valid() || !std::isfinite(plane))
            return false;
        const float d0 = normal.dot(q.from) - plane, d1 = normal.dot(q.to) - plane;
        const auto front = m.word(node + offsetof(Branch, front));
        const auto back = m.word(node + offsetof(Branch, back));
        return (!front || std::max(d0, d1) < -q.radius || visitNode(q, front, depth - 1)) &&
               (!back || std::min(d0, d1) > q.radius || visitNode(q, back, depth - 1));
    }
    if (m.word(node + offsetof(LeafPrefix, type)) != 2 || !Memory::contains(node, sizeof(LeafPrefix)))
        return false;
    const unsigned count = m.word(node + offsetof(LeafPrefix, groupCount));
    if (count > q.budget || !Memory::contains(node, sizeof(LeafPrefix) + count * sizeof(abi::Address)))
        return false;
    q.budget -= count;
    for (unsigned i = 0; i < count; ++i)
        if (!visitGroup(q, m.word(node + sizeof(LeafPrefix) + i * sizeof(abi::Address))))
            return false;
    return true;
}

template <class Query> bool visitWorld(Query &q) {
    const auto m = q.m;
    const auto from = q.from, to = q.to;
    const float radius = q.radius;
    const auto world = m.word(abi::WorldSlot);
    if (!world)
        return true; // No world volume loaded
    if (!Memory::contains(world, sizeof(WorldPrefix)))
        return false;
    const unsigned head = world + offsetof(WorldPrefix, head);
    const unsigned count = m.word(world + offsetof(WorldPrefix, count));
    if (count > 64)
        return false;
    auto link = m.word(head + offsetof(VolumeLink, next));
    for (unsigned i = 0; i < count; ++i, link = m.word(link + offsetof(VolumeLink, next))) {
        if (link == head || !Memory::contains(link, sizeof(VolumeLink)))
            return false;
        const auto object = m.word(link + offsetof(VolumeLink, object));
        if (!Memory::contains(object, sizeof(SubVolumePrefix)))
            return false;
        const auto lo = read(m, object + offsetof(SubVolumePrefix, low));
        const auto hi = read(m, object + offsetof(SubVolumePrefix, high));
        if (std::max(from.x, to.x) + radius < lo.x || std::min(from.x, to.x) - radius > hi.x ||
            std::max(from.y, to.y) + radius < lo.y || std::min(from.y, to.y) - radius > hi.y ||
            std::max(from.z, to.z) + radius < lo.z || std::min(from.z, to.z) - radius > hi.z)
            continue;
        const auto db = m.word(object + offsetof(SubVolumePrefix, database));
        if (!db)
            continue;
        if (!Memory::contains(db, sizeof(DatabasePrefix)) || m.word(db + offsetof(DatabasePrefix, tag)) != 14)
            return false;
        const auto root = m.word(db + (m.word(db + offsetof(DatabasePrefix, branchCount))
            ? offsetof(DatabasePrefix, branchRoot) : offsetof(DatabasePrefix, leafRoot)));
        if (root && !visitNode(q, root, 32))
            return false;
    }
    return !count || link == head;
}

// A gun can reach through a wall even when its owner cannot. Test the
// actual segment against both faces, without inflating doorway edges or
// using the movement flags of a walking soldier.
struct BulletBarrier {
    Memory m;
    Vec from, to;
    static constexpr float radius = 0;
    unsigned budget = 16384;
    float nearest = 2.f;

    static bool accepts(Vec) { return true; }
    bool triangle(unsigned tri) {
        const auto material = m.word(tri + offsetof(Triangle, flags));
        // Non-default triangle flags can invoke a compartment texture swap
        // and let the projectile continue. Leave those impacts to the game.
        if ((material >> 16) != 0xffff)
            return true;
        const auto db = m.word(abi::FirstDatabase);
        const unsigned index = material & 0xffff;
        if (!Memory::contains(db, sizeof(DatabasePrefix)) || index >= m.word(db + offsetof(DatabasePrefix, surfaceCount)))
            return true;
        const auto table = m.word(db + offsetof(DatabasePrefix, surfaces));
        if (!Memory::contains(table, (index + 1) * sizeof(abi::Surface)) ||
            (m.word(table + index * sizeof(abi::Surface) + offsetof(abi::Surface, flags)) & abi::ShootThrough))
            return true;

        const auto i = m.word(tri + offsetof(Triangle, vertices[0]));
        const auto j = m.word(tri + offsetof(Triangle, vertices[1]));
        const auto k = m.word(tri + offsetof(Triangle, vertices[2]));
        if (!Memory::contains(i, sizeof(XYZ)) || !Memory::contains(j, sizeof(XYZ)) ||
            !Memory::contains(k, sizeof(XYZ)))
            return false;
        const Vec a = read(m, i), b = read(m, j), c = read(m, k);
        // Test the three oriented edges using the same endpoints on both
        // faces of a shared seam. Independently rounding barycentric sums
        // can reject the shared edge on *both* triangles at oblique angles.
        const auto ray = to - from;
        const auto side = [&](Vec first, Vec second) {
            return ray.dot((first - from).cross(second - from));
        };
        const float ab = side(a, b), bc = side(b, c), ca = side(c, a);
        if (std::min({ab, bc, ca}) < 0 && std::max({ab, bc, ca}) > 0)
            return true;
        const auto normal = (b - a).cross(c - a);
        const float det = normal.dot(ray);
        if (!(std::abs(det) > 1e-8f))
            return true;
        // Include the far endpoint. The original sweep can skip a bullet
        // starting exactly on the plane. Ignore contact at the source.
        const float t = normal.dot(a - from) / det;
        if (t > 0 && t <= 1)
            nearest = std::min(nearest, t);
        return true;
    }
};

struct Sweep {
    Memory m;
    Vec from, to;
    float radius;
    unsigned budget = 16384;
    bool blocked = false;

    // Floor support and traversable slopes stay with guest locomotion.
    static bool accepts(Vec n) { return std::abs(n.z) < 0.642f; }

    bool triangle(unsigned tri) {
        const auto material = m.word(tri + offsetof(Triangle, flags));
        const auto db = m.word((material & abi::NegativeFlags) ? abi::FirstDatabase : abi::SecondDatabase);
        const unsigned surface = material & 0xffff;
        if (Memory::contains(db, sizeof(DatabasePrefix)) &&
            surface < m.word(db + offsetof(DatabasePrefix, surfaceCount))) {
            const unsigned table = m.word(db + offsetof(DatabasePrefix, surfaces));
            if (Memory::contains(table, sizeof(abi::Surface) * (surface + 1)) &&
                (m.word(table + surface * sizeof(abi::Surface) + offsetof(abi::Surface, flags)) & abi::PassThrough))
                return true; // CSurfaceType::IsPassThru for animated objects
        }
        const auto i = m.word(tri + offsetof(Triangle, vertices[0]));
        const auto j = m.word(tri + offsetof(Triangle, vertices[1]));
        const auto k = m.word(tri + offsetof(Triangle, vertices[2]));
        if (!Memory::contains(i, sizeof(XYZ)) || !Memory::contains(j, sizeof(XYZ)) ||
            !Memory::contains(k, sizeof(XYZ)))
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

    bool clear() {
        if (!m.ram || !from.valid() || !to.valid() || !(radius > 0 && radius <= 1))
            return false;
        if (props::blocked(m, from, to, radius)) {
            blocked = true;
            return false;
        }
        return visitWorld(*this);
    }
};
} // namespace detail

// Pull a clipped muzzle just behind the first solid impact. Keep the
// projectile direction, normal hit resolution and the rendered gun intact.
inline bool retractMuzzle(Memory m, detail::Vec center, detail::Vec &tip) {
    if (!m.ram || !center.valid() || !tip.valid() || std::abs(center.z - tip.z) > 1.5f)
        return false;
    center.z = tip.z; // don't count low cover below a raised barrel
    const auto reach = tip - center;
    const auto length = reach.squared();
    if (!(length > 0 && length <= 4))
        return false;
    detail::BulletBarrier query{m, center, tip};
    if (!detail::visitWorld(query) || query.nearest > 1)
        return false;
    tip = center + reach * std::max(0.f, query.nearest - 0.02f / std::sqrt(length));
    return true;
}

// A stationary obstacle between two people needs positive evidence at
// both heights. A low rail, a lintel or a missing volume is insufficient.
template <class Point>
bool separated(Memory m, Point a, Point b) {
    for (float h : {1.4f, 0.6f}) {
        detail::Sweep query{m, {a.x, a.y, a.z + h}, {b.x, b.y, b.z + h}, 0.04f};
        query.clear();
        if (!query.blocked)
            return false;
    }
    return true;
}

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
