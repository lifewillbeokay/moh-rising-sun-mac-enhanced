// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PropGeometry.hpp"

namespace enhanced::props {
using Point3 = layout::world::XYZ;
enum class ShapeResult { Fallback, Clear, Hit };
struct Contact {
    Point3 point, normal;
    float depth;
};

namespace shape {
// Closed pieces in percent of the original half extents, in the box's
// frame. Keep every part inside the original broad phase. These are solid
// movement proxies. Bullets use the actual surface, including narrow gaps.
struct Piece {
    int x0, y0, z0, x1, y1, z1;
};

// The plinth is L-shaped. Keep its missing corner open below the exhaust.
inline constexpr Piece Generator[] = {
    {-100, -100, -100, 36, -34, -64}, {-100, -36, -100, -44, 68, -80}, {-72, -40, -100, 100, 100, -58},
    {-80, -82, -84, 47, -36, -14},    {-46, -40, -90, 82, 48, 38},     {-18, -68, 6, 10, -36, 52},
    {-6, -68, 46, 42, -50, 100},
};

// Both carrier aircraft have a central fin, two stabilizers and three blades.
inline constexpr Piece Tail[] = {
    {-100, -76, -80, 100, 76, -22},
    {-24, -100, -100, 24, 100, -10},
    {-15, -92, -48, 15, 92, 100},
    {-24, 6, -36, 24, 92, 28},
};
inline constexpr Piece Prop[] = {
    {-100, -55, 20, 45, 0, 50}, {-25, -100, -30, 50, 50, 40},  {20, -80, -28, 50, -10, 50},
    {32, -78, -2, 74, -16, 76}, {64, -100, 66, 100, -45, 100}, {5, -15, -100, 25, 100, 5},
};
inline constexpr Piece KateWings[] = {
    {-62, -100, -74, 66, -2, -54},   {-68, 44, -100, -50, 94, -58}, {54, 44, -100, 72, 94, -58},
    {-100, -75, -70, 100, 100, -15}, {-100, -65, -40, 2, 80, 85},   {-20, -65, 65, 10, 40, 100},
    {-5, -65, -40, 100, 75, 50},
};
inline constexpr Piece ZeroWings[] = {
    {-36, 26, -100, 34, 90, -20},  {-100, -48, 54, -86, 54, 100}, {-88, -84, -22, -26, 90, 94},
    {-34, -100, -36, 32, 100, 50}, {26, -84, -22, 88, 90, 94},    {86, -48, 54, 100, 54, 100},
};

struct Parts {
    const Piece *first = nullptr;
    unsigned count = 0;
    Point3 half{};
    template <size_t N> constexpr Parts(const Piece (&p)[N], Point3 h) : first(p), count(N), half(h) {}
    constexpr Parts() = default;
};
constexpr Parts parts(Model kind) {
    // Original box half lengths in half-vertex units (1/512).
    switch (kind) {
    case Model::Generator:
        return {Generator, {1265, 1743, 1937}};
    case Model::KateWings:
        return {KateWings, {1676, 939, 1136}};
    case Model::KateProp:
        return {Prop, {833, 207, 766}};
    case Model::KateTail:
        return {Tail, {1256, 525, 573}};
    case Model::ZeroWings:
        return {ZeroWings, {3332, 717, 555}};
    case Model::ZeroProp:
        return {Prop, {832, 207, 766}};
    case Model::ZeroTail:
        return {Tail, {1267, 579, 520}};
    default:
        return {};
    }
}

struct Axis {
    Point3 direction;
    float half, start, step;
    float dot(Point3 p) const { return direction.x * p.x + direction.y * p.y + direction.z * p.z; }
};
struct Frame {
    Point3 center;
    Axis axes[3];
    bool load(play::Memory m, unsigned box, Point3 a, Point3 b) {
        using Box = layout::world::Box;
        if (!m.ram || !play::Memory::contains(box, sizeof(Box)))
            return false;
        auto read = [&](unsigned at) -> Point3 { return {m.number(at), m.number(at + 4), m.number(at + 8)}; };
        center = read(box + offsetof(Box, center));
        auto local = [&](Point3 p) -> Point3 { return {p.x - center.x, p.y - center.y, p.z - center.z}; };
        for (unsigned i = 0; i < 3; ++i) {
            Axis &v = axes[i];
            v.direction = read(box + offsetof(Box, axes) + i * sizeof(layout::world::Row));
            v.half = m.number(box + offsetof(Box, half) + 4 * i);
            if (!(std::abs(v.dot(v.direction) - 1) < .001f && v.half > 0 && std::isfinite(v.half)))
                return false;
            for (unsigned j = 0; j < i; ++j)
                if (!(std::abs(v.dot(axes[j].direction)) <= .001f))
                    return false;
            v.start = v.dot(local(a));
            v.step = v.dot(local(b)) - v.start;
            if (!std::isfinite(v.step))
                return false;
        }
        return true;
    }
    bool matches(Parts p) const {
        return p.count && axes[0].half * 512 == p.half.x && axes[1].half * 512 == p.half.y &&
               axes[2].half * 512 == p.half.z;
    }
};

// Solve the squared distance of a segment to a box. Between consecutive
// face crossings it is a quadratic, even for a sweep past a rounded corner.
// AI sweeps may escape initial overlap. A physical capsule has no travel
// direction and must test both endpoints, even when one is embedded.
inline bool test(const Frame &f, Piece piece, float radius, Contact *contact) {
    const int lo[] = {piece.x0, piece.y0, piece.z0}, hi[] = {piece.x1, piece.y1, piece.z1};
    float low[3], high[3], cuts[8] = {0, 1};
    unsigned count = 2;
    float face = -INFINITY;
    bool escaping = false;
    for (unsigned i = 0; i < 3; ++i) {
        auto &a = f.axes[i];
        low[i] = a.half * (lo[i] * .01f);
        high[i] = a.half * (hi[i] * .01f);
        const float end = a.start + a.step;
        if (std::min(a.start, end) >= high[i] + radius || std::max(a.start, end) <= low[i] - radius)
            return false;
        for (float side : {-1.f, 1.f}) {
            const float plane = side < 0 ? low[i] : high[i];
            const float signedDistance = side * (a.start - plane);
            if (signedDistance > face) {
                face = signedDistance;
                escaping = false;
            }
            if (signedDistance == face && side * a.step > 0)
                escaping = true;
            if (a.step != 0) {
                float t = (plane - a.start) / a.step;
                if (t > 0 && t < 1)
                    cuts[count++] = t;
            }
        }
    }
    if (!contact && face <= 0)
        return !escaping;
    auto offset = [&](unsigned i, float t) {
        const float p = f.axes[i].start + f.axes[i].step * t;
        return p - std::clamp(p, low[i], high[i]);
    };
    auto distance = [&](float t) {
        float sum = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const float d = offset(i, t);
            sum += d * d;
        }
        return sum;
    };
    std::sort(cuts, cuts + count);
    const float initial = distance(0);
    float closest = initial, when = 0;
    for (unsigned i = 1; i < count; ++i) {
        const float l = cuts[i - 1], h = cuts[i], mid = (l + h) * .5f;
        float slope = 0, speed2 = 0;
        for (unsigned j = 0; j < 3; ++j) {
            const float d = offset(j, mid), step = f.axes[j].step;
            if (d != 0) {
                slope += d * step;
                speed2 += step * step;
            }
        }
        const float t = speed2 > 0 ? std::clamp(mid - slope / speed2, l, h) : mid;
        const float squared = distance(t);
        if (squared < closest) {
            closest = squared;
            when = t;
        }
    }
    if (!(closest + 1e-7f < radius * radius))
        return false;
    if (!contact)
        return closest + 1e-7f < initial || distance(1) <= initial + 1e-7f;

    float normal[3] = {};
    float depth = radius - std::sqrt(closest);
    if (closest > 1e-10f) {
        for (unsigned i = 0; i < 3; ++i)
            normal[i] = offset(i, when) / std::sqrt(closest);
    } else {
        // The center line intersects a solid piece. Resolve toward the
        // nearest face that clears the whole segment, including point probes.
        unsigned axis = 0;
        float side = 1;
        depth = INFINITY;
        for (unsigned i = 0; i < 3; ++i) {
            auto &a = f.axes[i];
            for (float sign : {-1.f, 1.f}) {
                const float t = sign * a.step < 0 ? 1.f : 0.f;
                const float plane = sign < 0 ? low[i] : high[i];
                const float push = sign * (plane - a.start - a.step * t) + radius;
                if (push < depth) {
                    depth = push;
                    axis = i;
                    side = sign;
                    when = t;
                }
            }
        }
        normal[axis] = side;
    }
    if (depth > contact->depth) {
        *contact = {f.center, {}, depth};
        for (unsigned i = 0; i < 3; ++i) {
            auto &a = f.axes[i];
            const float p = std::clamp(a.start + when * a.step + normal[i] * (depth - radius), low[i], high[i]);
            auto add = [&](Point3 &v, float k) {
                v.x += k * a.direction.x;
                v.y += k * a.direction.y;
                v.z += k * a.direction.z;
            };
            add(contact->point, p);
            add(contact->normal, normal[i]);
        }
    }
    return true;
}

inline ShapeResult query(play::Memory m, unsigned object, unsigned box, const Frame &frame, float radius,
                         Contact *contact) {
    const auto pieces = parts(model(m, object, box));
    if (!frame.matches(pieces))
        return ShapeResult::Fallback;
    if (contact)
        *contact = {};
    bool hit = false;
    for (unsigned i = 0; i < pieces.count; ++i) {
        if (test(frame, pieces.first[i], radius, contact)) {
            hit = true;
            if (!contact)
                break;
        }
    }
    return hit ? ShapeResult::Hit : ShapeResult::Clear;
}
} // namespace shape

inline ShapeResult capsule(play::Memory m, unsigned object, unsigned box, Point3 a, Point3 b, float radius,
                           Contact &contact) {
    shape::Frame f;
    if (!(radius > 0 && radius <= 1) || !f.load(m, box, a, b))
        return ShapeResult::Fallback;
    return shape::query(m, object, box, f, radius, &contact);
}
} // namespace enhanced::props
