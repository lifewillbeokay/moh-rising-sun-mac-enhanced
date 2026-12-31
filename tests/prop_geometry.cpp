// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/PropGeometry.hpp"
#include "PropGeometryFixture.hpp"
#include <cassert>
#include <vector>

namespace {
using namespace prop_fixture;
using enhanced::layout::world::XYZ;
using enhanced::props::model;
using enhanced::props::Model;
using enhanced::props::visitTriangles;

bool read(Memory m) {
    return visitTriangles(m, Object, Box, [](XYZ, XYZ, XYZ) {});
}

// Each replacement is temporary, including invalid guest pointers.
void reject(Memory m, unsigned address, unsigned value, bool header = true) {
    const auto before = m.word(address);
    m.putWord(address, value);
    if (header)
        assert(model(m, Object, Box) == Model::None);
    assert(!read(m));
    m.putWord(address, before);
}

void scope(Memory m) {
    assert(model(m, Object, Box) == Model::Generator);
    assert(model({nullptr}, Object, Box) == Model::None);
    assert(model(m, 0x817ffffc, Box) == Model::None);
    assert(model(m, Object, 0x817ffffc) == Model::None);
    for (auto flags : {0x802c1b30u, 0x802c1b2cu, 0x802f9ce4u, 0x802f9ce8u, 0x802f9cf0u})
        reject(m, flags, 1);
    reject(m, 0x802c1b3c, 2);
    reject(m, Profile + 0x31664, 0x01090000);
    reject(m, Profile + 0x31664, 0x02030000);
    reject(m, Script + 4, 0x817ffffc);
    reject(m, Script + 36, ~0u);
    reject(m, Script + 40, 0);
    reject(m, Object + 0x218, 0); // hidden
    reject(m, Object + 0x21c, 1); // bullet penetration
    reject(m, Object + 0x12c, 1); // script owns the path
    reject(m, Object + 0x20c, 14); // pickup
    reject(m, Object + 0x138, Box + 4);
    reject(m, Object + 0x13c, Box + 4);
    reject(m, Mesh + 36, Part); // second model
    reject(m, Part + 0xa4, 1);
    for (auto script : {"DestructableOnObjective", "BasicNeutralObject", "Door", "FireTrigger"}) {
        name(m, Class + 8, script);
        assert(model(m, Object, Box) == Model::None && !read(m));
    }
    name(m, Class + 8, "TweakableExplodingMech");
    for (auto other : {"1_3_Generator_Art_01", "1_1_Cargo_Net_Art_0", "1_02_Roadblock_Art_0"}) {
        name(m, Name, other);
        assert(!read(m));
    }
    m.putWord(Profile + 0x31664, 0x01090000);
    constexpr struct {
        const char *part;
        Model kind;
    } cases[] = {{"1_9_HangerKateWings_Art_0", Model::KateWings},
                 {"1_9_HangerKateProp_Art_0", Model::KateProp},
                 {"1_9_HangerKateRearAileron_Art_0", Model::KateTail},
                 {"1_9_HangerZeroWings_Art_0", Model::ZeroWings},
                 {"1_9_HangerZeroProp_Art_0", Model::ZeroProp},
                 {"1_9_HangerZeroRearAileron_Art_0", Model::ZeroTail}};
    for (auto c : cases) {
        name(m, Name, c.part);
        assert(model(m, Object, Box) == c.kind && read(m));
    }
    name(m, Name, "1_9_HangerZeroFuelsalage_Art_0");
    assert(!read(m));
}

void invalid(Memory m) {
    for (unsigned field : {Object + 0x4c, Mesh + 0x40, Mesh + 32, Part + 0xb4, Part + 0xc4,
                           Part + 0xcc, Table + 8, Object + 0x140, Script})
        reject(m, field, 0x817ffffc);
    reject(m, Box + 4, 0x40000000); // volume and part disagree
    reject(m, Object + 0x80, 0x7fc00000);
    reject(m, Object + 0x50, 0);
    reject(m, Box + 64, 0x3f800000);
    reject(m, Part + 0x9c, 17);
    reject(m, Part + 0xc8, 0);
    reject(m, Groups + 4, 0);
    reject(m, Table + 4, 3);
    reject(m, Pr, 0, false);
    reject(m, Pr + 4, 0x817ffffc, false);
    reject(m, Pr + 44, 0x817ffffc, false);
    reject(m, Pr + 40, 257, false);
    reject(m, Positions, 0x7fffff80, false); // outside the part
    reject(m, Code, 0x07817fff, false); // display list out of bounds
    reject(m, Code + 4, 0x00ffffff, false); // oversized byte count
    reject(m, Code + 8, 0x20080b08, false); // unsupported attribute
    reject(m, List, 0x98000505, false); // invalid vertex index
    reject(m, List, 0x98ffff00, false); // truncated strip
    reject(m, List, 0x98000200, false); // no triangles
    reject(m, List, 0x90000400, false); // unsupported opcode
    reject(m, List + 28, 1, false); // nonzero padding
    assert(read(m));
    // A valid first primitive is insufficient if the next one is corrupt.
    m.putWord(Table + 4, 2);
    m.putWord(Table + 12, Pr + 0x80);
    int count = 0;
    assert(!visitTriangles(m, Object, Box, [&](XYZ, XYZ, XYZ) { ++count; }));
    assert(count == 2);
}

void triangles(Memory m) {
    // Rotate around Z and translate. Transform changes must take effect
    // immediately, even with all guest mesh addresses reused.
    assert(read(m));
    for (unsigned at : {Object + 0x50, Box + 16}) {
        m.put(at, 0);
        m.put(at + 4, 1);
        m.put(at + 16, -1);
        m.put(at + 20, 0);
        m.put(at + 48, 12);
        m.put(at + 52, -3);
    }
    int count = 0;
    auto check = [&](XYZ a, XYZ b, XYZ c) {
        for (XYZ p : {a, b, c})
            assert(std::abs(p.x - 12) == .5f && p.y == -3 && std::abs(p.z) == .5f);
        assert((b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z) == 1);
        ++count;
    };
    assert(visitTriangles(m, Object, Box, check) && count == 2);
    // Wide position, color and normal indices plus a narrow UV index.
    const unsigned char program[]{4, 0, 7, 0x80, 0x50, 0x0f, 0, 0, 0, 0, 32, 8, 16, 0};
    unsigned char list[32]{0x98, 0, 4};
    for (unsigned i = 0; i < 4; ++i)
        list[4 + i * 7] = i;
    m.putWord(Pr, 0x803ff00c);
    std::memcpy(m.ram + (Code - 0x80000000), program, sizeof(program));
    std::memcpy(m.ram + (List - 0x80000000), list, sizeof(list));
    assert(visitTriangles(m, Object, Box, check) && count == 4);
}
} // namespace

int main() {
    std::vector<unsigned char> ram(0x1800000);
    for (auto test : {scope, invalid, triangles}) {
        std::fill(ram.begin(), ram.end(), 0);
        prop_fixture::install({ram.data()});
        test({ram.data()});
    }
}
