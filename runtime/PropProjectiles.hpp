// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PropContact.hpp"
#include "PropGeometry.hpp"
#include "Scoring.hpp"

namespace enhanced::prop_projectiles {
using play::Memory;
using layout::world::XYZ;
using layout::player::Projectile;
using props::contact::Surface;
using props::contact::Pair;
using layout::ai::Collision;

// GR8E69 CCollision::Test, immediately after the virtual volume call.
// DetectFastCollisions has not yet selected the nearest pair per bullet.
using props::contact::Tested;
constexpr bool boundary(unsigned pc) { return pc == Tested; }
inline bool enabled = true;
struct Counters {
    unsigned checked = 0, gaps = 0, hits = 0;
};
inline Counters counters;

namespace detail {
constexpr unsigned Fiber = offsetof(Projectile, fiberStart) - 16;
static_assert(Fiber == 0x160);

// Work in double for thin faces and long, oblique segments. Test both sides
// and use shared edges in opposite order so a seam can't lose both triangles.
using Vec = props::geometry::Vec<double>;
inline Vec read(Memory m, unsigned a) {
    return {m.number(a), m.number(a + 4), m.number(a + 8)};
}
inline void write(Memory m, unsigned a, Vec p) {
    m.put(a, float(p.x));
    m.put(a + 4, float(p.y));
    m.put(a + 8, float(p.z));
}

struct Trace {
    Vec start, delta, normal{};
    double depth = 2;
    bool hasFace = false;

    void triangle(Vec a, Vec b, Vec c) {
        const Vec n = (b - a).cross(c - a);
        if (n.squared() == 0)
            return; // degenerate connector in a triangle strip
        hasFace = true;
        const double den = n.dot(delta), num = n.dot(a - start);
        double t;
        if (den == 0) {
            if (num != 0)
                return;
            // A segment on the plane can first touch an edge partway along.
            double lo = 0, hi = 1;
            const auto clip = [&](Vec p, Vec q) {
                const Vec inward = n.cross(q - p);
                const double d = inward.dot(start - p), step = inward.dot(delta);
                if (step == 0)
                    return d >= 0;
                if (step > 0)
                    lo = std::max(lo, -d / step);
                else
                    hi = std::min(hi, -d / step);
                return lo <= hi;
            };
            if (!clip(a, b) || !clip(b, c) || !clip(c, a))
                return;
            t = lo;
        } else {
            t = num / den;
            if (t < 0 || t > 1 || t >= depth)
                return;
            if (delta.misses(a - start, b - start, c - start))
                return;
        }
        if (t < depth) {
            depth = t;
            normal = n * ((den > 0 ? -1.0 : 1.0) / std::sqrt(n.squared()));
        }
    }
};

template <class Guest> void refine(Guest &cpu, const props::contact::Hit &original) {
    Memory m{cpu.ram};
    const auto [pair, object, box, bullet, contact] = original;
    if ((m.word(pair + offsetof(Pair, flags)) & 0xcc000000u) != 0x80000000u ||
        !Memory::contains(bullet, sizeof(Projectile)))
        return;
    const bool mounted = m.word(bullet + offsetof(Projectile, collisionId)) == 3;
    if (!scoring::Projectiles::read(m, mounted).live(bullet) || m.word(bullet) != 0x802ea210 ||
        m.word(bullet + Fiber) != 0x802e9890 ||
        m.word(bullet + offsetof(Projectile, owner)) == object)
        return;
    if (!((cpu.gpr[28] == box && cpu.gpr[30] == bullet + Fiber) ||
          (cpu.gpr[30] == box && cpu.gpr[28] == bullet + Fiber)))
        return;
    const auto start = read(m, bullet + offsetof(Projectile, fiberStart));
    const auto delta = read(m, bullet + offsetof(Projectile, fiberEnd)) - start;
    const auto depth = m.number(pair + offsetof(Collision, depth));
    const auto position = contact + offsetof(Surface, point);
    if (!(delta.squared() > 0 && depth >= 0 && depth <= 1 &&
          (start + delta * depth - read(m, position)).squared() < 1e-6))
        return;

    Trace shot{start, delta};
    const auto emit = [&](XYZ a, XYZ b, XYZ c) {
        shot.triangle({a.x, a.y, a.z}, {b.x, b.y, b.z}, {c.x, c.y, c.z});
    };
    if (!props::visitTriangles(m, object, box, emit) || !shot.hasFace)
        return; // ignore partial reads and empty or unsupported models

    ++counters.checked;
    if (shot.depth > 1) {
        // The original miss branch clears lineTest and discards the pair.
        // Leave its allocated contact linked for the guest destructor.
        original.clear(cpu);
        ++counters.gaps;
        return;
    }
    // Keep the pool node, feature, subvolume and flags. The guest scales
    // time by depth next, then competes normally against nearer obstacles.
    m.put(pair + offsetof(Collision, depth), float(shot.depth));
    write(m, position, start + delta * shot.depth);
    write(m, contact + offsetof(Surface, normal), shot.normal);
    ++counters.hits;
}
} // namespace detail

template <class Guest> bool intercept(Guest &cpu) {
    if (enabled)
        if (auto hit = props::contact::read(cpu, props::contact::Pass::Fast))
            detail::refine(cpu, *hit);
    return false; // Always resume CCollision::Test, including radius restoration.
}
} // namespace enhanced::prop_projectiles
