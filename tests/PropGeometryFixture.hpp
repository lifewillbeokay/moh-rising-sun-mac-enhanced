// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "../runtime/Play.hpp"

namespace prop_fixture {
using enhanced::play::Memory;
constexpr unsigned Object = 0x80500000, Box = Object + 0x240, Script = Object + 0x300,
                   Class = Object + 0x400, Mesh = Object + 0x500, Part = Object + 0x600,
                   Name = Object + 0x700, Groups = Object + 0x800, Table = Object + 0x900,
                   Pr = Object + 0xc00, Code = Object + 0xd00, Positions = Object + 0xe00,
                   List = Object + 0xf00, Profile = 0x81000000;
inline void dimensions(Memory m, float x, float y, float z) {
    unsigned d = 0;
    for (float half : {x, y, z}) {
        m.put(Box + 4 + d, half);
        m.put(Part + 108 + d, -half);
        m.put(Part + 124 + d, half);
        d += 4;
    }
}
inline void name(Memory m, unsigned address, const char *text) {
    std::memcpy(m.ram + (address - 0x80000000), text, std::strlen(text) + 1);
}
// A square on x = 0 with half-height and half-width 0.5, in a unit half-box.
inline void install(Memory m) {
    m.putWord(0x802c1b3c, 1);
    m.putWord(0x803e6d98, 0x80800000);
    m.putWord(0x802f80c8, Profile);
    m.putWord(Profile + 0x31664, 0x01030000);
    m.putWord(0x803e6db4, Object);
    m.putWord(Object, 0x802e4920);
    m.putWord(Object + 0x4c, Mesh + 0x40);
    m.putWord(Mesh + 0x40, Mesh);
    m.putWord(Mesh, 18);
    m.putWord(Mesh + 12, 4);
    m.putWord(Mesh + 32, Part);
    m.putWord(Object + 0x138, Box);
    m.putWord(Object + 0x13c, Box);
    m.putWord(Object + 0x140, Script);
    m.putWord(Object + 0x218, 0x80000000);
    m.putWord(Script, Class);
    m.putWord(Script + 4, Script + 0x40);
    m.putWord(Script + 36, 1);
    m.putWord(Script + 40, 1);
    name(m, Class + 8, "TweakableExplodingMech");
    m.putWord(Box, 0x802e95d0);
    dimensions(m, 1, 1, 1);
    for (unsigned i : {0, 20, 40}) {
        m.put(Box + 16 + i, 1);
        m.put(Object + 0x50 + i, 1);
    }
    name(m, Name, "1_3_Generator_Art_0");
    m.putWord(Part + 0xb4, Name);
    m.putWord(Part + 0x9c, 1);
    m.putWord(Part + 0xc4, Groups);
    m.putWord(Part + 0xc8, 1);
    m.putWord(Part + 0xcc, Table);
    m.putWord(Groups + 4, 1);
    m.putWord(Table + 4, 1);
    m.putWord(Table + 8, Pr);
    m.putWord(Pr, 0x803feff8);
    m.putWord(Pr + 4, Code);
    m.putWord(Pr + 40, 4);
    m.putWord(Pr + 44, Positions);
    const unsigned char program[] = {7, 0x80, 0x50, 0x0f, 0, 0, 0, 0, 32, 8, 10, 8, 14, 0};
    const unsigned char list[] = {0x98, 0, 4, 0, 0, 1, 0, 2, 0, 3, 0};
    std::memcpy(m.ram + (Code - 0x80000000), program, sizeof(program));
    std::memcpy(m.ram + (List - 0x80000000), list, sizeof(list));
    for (unsigned i = 0; i < 4; ++i) {
        auto *p = m.ram + (Positions - 0x80000000) + 6 * i;
        p[2] = i & 1 ? 0 : 255;
        p[3] = 128;
        p[4] = i & 2 ? 0 : 255;
        p[5] = 128;
    }
}
} // namespace prop_fixture
