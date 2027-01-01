// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include "RenderLayout.hpp"
#include "WorldLayout.hpp"

namespace enhanced::props {
enum class Model { None, Generator, KateWings, KateProp, KateTail, ZeroWings, ZeroProp, ZeroTail };

namespace geometry {
using play::Memory;
using layout::world::XYZ;
using layout::world::Box;
using layout::world::StaticObject;
namespace vm = layout::script;

// GR8E69 static EAGL meshes only. A part holds its local bounds, group
// visibility table and a counted list of GeoPrim pointers per group.
struct Mesh {
    unsigned type, bytes, storage, mode;
    std::byte gap[16];
    unsigned part, second;
};
struct Part {
    std::byte prefix[108];
    XYZ low;
    unsigned pad;
    XYZ high;
    std::byte gap[20];
    unsigned groups, unknown, animation[3], unused, name;
    std::byte gap2[12];
    unsigned visibility, active, primitives;
};
struct Primitive {
    unsigned method, code;
    layout::render::Parameter parameters[5];
};
static_assert(offsetof(Mesh, part) == 32 && sizeof(Mesh) == 40);
static_assert(offsetof(Part, high) == 124 && offsetof(Part, groups) == 0x9c && offsetof(Part, name) == 0xb4);
static_assert(offsetof(Part, visibility) == 0xc4 && offsetof(Part, primitives) == 0xcc);
static_assert(offsetof(Primitive, parameters[4]) == 40 && sizeof(Primitive) == 48);

inline bool named(Memory m, unsigned address, const char *name) {
    const auto bytes = std::strlen(name) + 1;
    return Memory::contains(address, bytes) && !std::memcmp(m.ram + (address - 0x80000000), name, bytes);
}
inline XYZ point(Memory m, unsigned address) {
    return {m.number(address), m.number(address + 4), m.number(address + 8)};
}
inline float dot(XYZ a, XYZ b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

template <class Real> struct Vec {
    Real x, y, z;
    Vec operator+(Vec p) const { return {x + p.x, y + p.y, z + p.z}; }
    Vec operator-(Vec p) const { return {x - p.x, y - p.y, z - p.z}; }
    Vec operator*(Real t) const { return {x * t, y * t, z * t}; }
    Real dot(Vec p) const { return x * p.x + y * p.y + z * p.z; }
    Vec cross(Vec p) const { return {y * p.z - z * p.y, z * p.x - x * p.z, x * p.y - y * p.x}; }
    Real squared() const { return dot(*this); }
    // Use the same two endpoints for both faces of a shared seam.
    // Independent barycentric sums can reject *both* faces.
    bool misses(Vec a, Vec b, Vec c) const {
        const Real ab = dot(a.cross(b)), bc = dot(b.cross(c)), ca = dot(c.cross(a));
        return std::min({ab, bc, ca}) < 0 && std::max({ab, bc, ca}) > 0;
    }
    bool valid() const { return std::isfinite(squared()); }
};

struct Reader {
    Memory m;
    unsigned part = 0, primitiveCount = 0, primitives[32]{};
    XYZ rows[4]{}, low{}, high{};

    bool matchesBox(unsigned object, unsigned box) {
        for (unsigned i = 0; i < 4; ++i)
            rows[i] = point(m, object + vm::Transform + i * sizeof(vm::Row));
        low = point(m, part + offsetof(Part, low));
        high = point(m, part + offsetof(Part, high));
        const XYZ mid{(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2};
        const float half[]{(high.x - low.x) / 2, (high.y - low.y) / 2, (high.z - low.z) / 2};
        for (unsigned i = 0; i < 3; ++i) {
            auto axis = point(m, box + offsetof(Box, axes) + i * sizeof(vm::Row));
            if (!(half[i] > 0 && half[i] < 128 &&
                  std::abs(half[i] - m.number(box + offsetof(Box, half) + 4 * i)) < .0001f &&
                  std::abs(axis.x - rows[i].x) < .0001f && std::abs(axis.y - rows[i].y) < .0001f &&
                  std::abs(axis.z - rows[i].z) < .0001f))
                return false;
            for (unsigned j = 0; j <= i; ++j)
                if (!(std::abs(dot(rows[i], rows[j]) - (i == j ? 1.f : 0.f)) < .001f))
                    return false;
        }
        const XYZ expected = transform(mid), actual = point(m, box + offsetof(Box, center));
        return std::abs(expected.x - actual.x) < .001f && std::abs(expected.y - actual.y) < .001f &&
               std::abs(expected.z - actual.z) < .001f;
    }
    XYZ transform(XYZ p) const {
        return {p.x * rows[0].x + p.y * rows[1].x + p.z * rows[2].x + rows[3].x,
                p.x * rows[0].y + p.y * rows[1].y + p.z * rows[2].y + rows[3].y,
                p.x * rows[0].z + p.y * rows[1].z + p.z * rows[2].z + rows[3].z};
    }

    // Fail back to the original volume for a script swap, hidden part,
    // scene change or partially streamed model. Never retain guest pointers.
    Model identify(unsigned object, unsigned box) {
        primitiveCount = 0;
        if (!m.ram || !Memory::contains(object, sizeof(StaticObject)) || !Memory::contains(box, sizeof(Box)) ||
            m.word(object) != 0x802e4920 || m.word(box) != 0x802e95d0 ||
            m.word(object + offsetof(StaticObject, worldVolume0)) != box ||
            m.word(object + offsetof(StaticObject, worldVolume3)) != box ||
            m.word(object + offsetof(StaticObject, collisionId)) ||
            m.word(object + offsetof(StaticObject, flags)) != 0x80000000 ||
            m.word(object + offsetof(StaticObject, flags) + 4) || m.word(object + offsetof(StaticObject, pathState)) ||
            m.word(object + offsetof(StaticObject, previousSpeed)) || m.word(object + offsetof(StaticObject, rotationTime)) ||
            m.word(layout::player::GameFlow + offsetof(layout::player::FlowPrefix, levelIsShell)) ||
            !m.soloPlayer() || m.word(layout::player::Coop) || m.leavingLevel())
            return Model::None;
        const auto progress = m.progress();
        if (progress.mission != 1 || (progress.level != 3 && progress.level != 9))
            return Model::None;
        const auto script = m.word(object + offsetof(StaticObject, script));
        if (!Memory::contains(script, sizeof(vm::Object)) || m.word(script + vm::Identity) == ~0u ||
            m.word(script + offsetof(vm::Object, dispatchGate)) != 1 ||
            !Memory::contains(m.word(script + vm::Threads), sizeof(vm::Thread)))
            return Model::None;
        const auto type = m.word(script + offsetof(vm::Object, scriptClass));
        if (!Memory::contains(type, sizeof(vm::ClassPrefix)) ||
            !named(m, type + offsetof(vm::ClassPrefix, nameArea), "TweakableExplodingMech"))
            return Model::None;
        const auto ref = m.word(object + offsetof(layout::render::AttachedObject, mesh));
        if (!Memory::contains(ref, 4))
            return Model::None;
        const auto mesh = m.word(ref);
        if (!Memory::contains(mesh, sizeof(Mesh)) || m.word(mesh) != 18 || m.word(mesh + offsetof(Mesh, mode)) != 4 ||
            m.word(mesh + offsetof(Mesh, second)))
            return Model::None;
        part = m.word(mesh + offsetof(Mesh, part));
        if (!Memory::contains(part, sizeof(Part)) || m.word(part + offsetof(Part, active)) != 1 ||
            m.word(part + offsetof(Part, animation[0])) || m.word(part + offsetof(Part, animation[1])) ||
            m.word(part + offsetof(Part, animation[2])))
            return Model::None;
        const auto name = m.word(part + offsetof(Part, name));
        constexpr struct {
            Model model;
            const char *name;
        } supported[] = {{Model::Generator, "1_3_Generator_Art_0"},
                         {Model::KateWings, "1_9_HangerKateWings_Art_0"},
                         {Model::KateProp, "1_9_HangerKateProp_Art_0"},
                         {Model::KateTail, "1_9_HangerKateRearAileron_Art_0"},
                         {Model::ZeroWings, "1_9_HangerZeroWings_Art_0"},
                         {Model::ZeroProp, "1_9_HangerZeroProp_Art_0"},
                         {Model::ZeroTail, "1_9_HangerZeroRearAileron_Art_0"}};
        Model which = Model::None;
        for (const auto &item : supported)
            if ((progress.level == 3) == (item.model == Model::Generator) && named(m, name, item.name))
                which = item.model;
        if (which == Model::None || !matchesBox(object, box))
            return Model::None;
        const auto groups = m.word(part + offsetof(Part, groups));
        const auto visible = m.word(part + offsetof(Part, visibility));
        auto table = m.word(part + offsetof(Part, primitives));
        if (!groups || groups > 16 || !Memory::contains(visible, 4 + groups * 4) ||
            !Memory::contains(table, 4 + groups * 8))
            return Model::None;
        table += 4;
        for (unsigned i = 0; i < groups; ++i) {
            if ((m.word(visible + 4 + i * 4) & 65535) != 1 || !Memory::contains(table, 4))
                return Model::None;
            const auto n = m.word(table);
            table += 4;
            if (!n || n > 2 || !Memory::contains(table, n * 4))
                return Model::None;
            for (unsigned j = 0; j < n; ++j, table += 4) {
                const auto prim = m.word(table);
                if (!Memory::contains(prim, sizeof(Primitive)))
                    return Model::None;
                primitives[primitiveCount++] = prim;
            }
        }
        return which;
    }

    static unsigned u16(const unsigned char *p) { return (unsigned(p[0]) << 8) | p[1]; }
    static unsigned u32(const unsigned char *p) { return (u16(p) << 16) | u16(p + 2); }

    template <class Emit> bool primitive(unsigned prim, unsigned &budget, Emit &emit) const {
        const auto method = m.word(prim), program = m.word(prim + offsetof(Primitive, code));
        constexpr unsigned color = 0x803feff8, texture1 = 0x803ff00c;
        if ((method != color && method != texture1) || !Memory::contains(program, 20))
            return false;
        // EAGL PCode for these two methods consists of an optional 04 00,
        // a display list and 08 commands selecting one-byte array indices.
        const auto *p = m.ram + (program - 0x80000000);
        if (p[0] == 4 && p[1] == 0)
            p += 2;
        if (*p != 7)
            return false;
        const auto list = u32(p + 1), length = u32(p + 5);
        if (!length || length > budget || ((list | length) & 31) || !Memory::contains(list, length))
            return false;
        budget -= length;
        p += 9;
        constexpr unsigned attributes[]{10, 14, 11, 16};
        unsigned stride = 0;
        const bool narrow = p[0] == 8 && p[1] == 10;
        for (unsigned i = 0; i < (method == color ? 2u : 4u); ++i) {
            const bool small = p[0] == 8 && p[1] == attributes[i];
            stride += small ? 1 : 2;
            p += small ? 2 : 0;
        }
        if (*p != 0)
            return false;
        constexpr unsigned pos = offsetof(Primitive, parameters[4]);
        const unsigned vertices = m.word(prim + pos), address = m.word(prim + pos + 4);
        if (vertices < 3 || vertices > (narrow ? 256u : 1024u) || !Memory::contains(address, vertices * 6))
            return false;
        const auto *points = m.ram + (address - 0x80000000);
        p = m.ram + (list - 0x80000000);
        const auto *end = p + length;
        // Only indexed GX triangle strips are present on these parts.
        do {
            if (end - p < 3 || *p != 0x98)
                return false;
            const auto count = u16(p + 1);
            p += 3;
            if (count < 3 || count * stride > unsigned(end - p))
                return false;
            XYZ a{}, b{};
            for (unsigned i = 0; i < count; ++i, p += stride) {
                const unsigned index = narrow ? *p : u16(p);
                if (index >= vertices)
                    return false;
                auto coord = [](const unsigned char *q) { return std::int16_t(u16(q)) / 256.f; };
                const auto *q = points + 6 * index;
                const XYZ local{coord(q), coord(q + 2), coord(q + 4)};
                if (local.x < low.x || local.x > high.x || local.y < low.y ||
                    local.y > high.y || local.z < low.z || local.z > high.z)
                    return false;
                const auto c = transform(local);
                if (i >= 2)
                    emit(i & 1 ? b : a, i & 1 ? a : b, c);
                a = b;
                b = c;
            }
        } while (p < end && *p);
        return end - p < 32 && std::all_of(p, end, [](auto byte) { return !byte; });
    }
};
} // namespace geometry

inline Model model(play::Memory m, unsigned object, unsigned box) {
    return geometry::Reader{m}.identify(object, box);
}

// Emit world-space triangles for an isolated narrow-phase test. The visitor
// must accumulate locally and discard its result if any later group fails.
template <class Emit> bool visitTriangles(play::Memory m, unsigned object, unsigned box, Emit &&emit) {
    geometry::Reader reader{m};
    if (reader.identify(object, box) == Model::None)
        return false;
    // The largest verified object uses 14 groups, 15 primitives and 44,544
    // bytes of display lists. Bound work even when guest counts are corrupt.
    unsigned budget = 65536;
    for (unsigned i = 0; i < reader.primitiveCount; ++i)
        if (!reader.primitive(reader.primitives[i], budget, emit))
            return false;
    return true;
}
} // namespace enhanced::props
