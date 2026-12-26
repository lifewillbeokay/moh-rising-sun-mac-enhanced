// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "../runtime/Play.hpp"

namespace scenery_fixture {
using enhanced::play::Memory;
constexpr unsigned World = 0x81670000, Object = World + 0x200, Node = World + 0x280,
                   Db = World + 0x300, Leaf = Db + 0x80, Group = Db + 0x100,
                   Tris = Db + 0x140, Vertices = Db + 0x180, Materials = World + 0x600;

// A streamed CDB with one plane group spanning two triangles.
inline void wall(Memory m, float x0, float y0, float x1, float y1,
                 float lowZ, float highZ, unsigned flags = 0) {
    std::memset(m.ram + (World - 0x80000000u), 0, 0x800);
    m.putWord(0x803e6da8, World);
    m.putWord(World + 0xd4, 1);
    m.putWord(World + 0xe8, Node);
    m.putWord(Node + 4, World + 0xe4);
    m.putWord(Node + 8, Object);
    m.putWord(Object + 4, Db);
    m.putWord(Db, 14);
    m.putWord(Db + 4, 0x300);
    m.putWord(Db + 16, 2);
    m.putWord(Db + 20, 1);
    m.putWord(Db + 24, 1);
    m.putWord(Db + 36, Tris);
    m.putWord(Db + 40, Group);
    m.putWord(Db + 44, Leaf);
    m.putWord(Leaf, 2);
    m.putWord(Leaf + 64, 1);
    m.putWord(Leaf + 68, Group);
    const float length = std::hypot(x1 - x0, y1 - y0);
    const float nx = (y1 - y0) / length, ny = (x0 - x1) / length;
    m.put(Group, nx);
    m.put(Group + 4, ny);
    m.put(Group + 12, x0 * nx + y0 * ny);
    m.putWord(Group + 16, 2);
    m.putWord(Group + 20, Tris);
    m.putWord(Group + 24, Tris + 16);
    auto vertex = [&](unsigned address, float x, float y, float z) {
        m.put(address, x);
        m.put(address + 4, y);
        m.put(address + 8, z);
    };
    vertex(Object + 16, std::min(x0, x1), std::min(y0, y1), lowZ);
    vertex(Object + 32, std::max(x0, x1), std::max(y0, y1), highZ);
    vertex(Vertices, x0, y0, lowZ);
    vertex(Vertices + 12, x1, y1, lowZ);
    vertex(Vertices + 24, x1, y1, highZ);
    vertex(Vertices + 36, x0, y0, highZ);
    for (unsigned index = 0; index < 2; ++index) {
        const unsigned tri = Tris + index * 16;
        m.putWord(tri, Vertices);
        m.putWord(tri + 4, Vertices + (1 + index) * 12);
        m.putWord(tri + 8, Vertices + (2 + index) * 12);
        m.putWord(tri + 12, 0xffff0000);
    }
    m.putWord(0x802c1bc0, Materials);
    m.putWord(Materials + 32, 1);
    m.putWord(Materials + 52, Materials + 116);
    m.putWord(Materials + 116, flags << 16);
}
} // namespace scenery_fixture
