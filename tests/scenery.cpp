// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/WorldLayout.hpp"
#include "../runtime/Scenery.hpp"
#include "SceneryFixture.hpp"
#include <cassert>
#include <string_view>
#include <vector>

using namespace scenery_fixture;
using namespace enhanced::scenery;
using Point = detail::Vec;

static void path(Memory m) {
    const Point a{-1, 0, 0}, b{1, 0, 0};
    assert(clearPath(m, a, b));
    wall(m, 0, -1, 0, 1, 0, 2);
    assert(clearAt(m, a, .30f, .30f) && clearAt(m, b, .30f, .30f));
    assert(!clearPath(m, a, b) && !clearPath(m, b, a));
    assert(!clearPath(m, a, Point{-.10f, 0, 0}));
    assert(clearPath(m, a, Point{-.30f, 0, 0}));
    assert(!clearPath(m, a, Point{-.30f, 0, 0}, .32f));
    // A thin wall, parallel travel, and grazing the corner of the mesh.
    wall(m, 0, 0, 0, .05f, .29f, .31f);
    assert(!clearPath(m, Point{-1, -.28f, 0}, Point{1, -.28f, 0}));
    assert(clearPath(m, Point{-1, -.30f, 0}, Point{1, -.30f, 0}));
    assert(!clearPath(m, Point{.1f, -1, 0}, Point{.1f, 1, 0}));
    assert(clearPath(m, Point{.1f, 0, 0}, b));
    assert(!clearPath(m, Point{.1f, 0, 0}, a));
    assert(!clearPath(m, Point{.1f, 0, 0}, Point{.05f, 0, 0}));
    assert(clearPath(m, Point{-1, 0, 1}, Point{1, 0, 1}));
}

static void pose(Memory m) {
    const Point a{-.1f, 0, 0};
    wall(m, 0, -1, 0, 1, 1.2f, 1.5f);
    assert(clearAt(m, a, .30f, .30f));
    assert(clearAt(m, a, .90f, .25f));
    assert(!clearAt(m, a, 1.25f, .25f));
    // A state load can replace a compartment in-place. No stale decisions.
    wall(m, 0, -1, 0, 1, 0, 2, 2);
    assert(clearAt(m, a, 1.25f, .25f));
    assert(clearPath(m, a, Point{1, 0, 0}));
    m.putWord(Materials + 116, 0x50000); // can shoot and see through, still solid
    assert(!clearAt(m, a, 1.25f, .25f));
    m.putWord(0x802c1bc4, Materials);
    m.putWord(0x802c1bc0, 0);
    m.putWord(Tris + 12, 0);
    m.putWord(Tris + 28, 0);
    m.putWord(Materials + 116, 2u << 16);
    assert(clearAt(m, a, 1.25f, .25f));
}

static void limits(Memory m) {
    constexpr unsigned end = 0x81800000;
    const Point a{-1, 0, 0}, b{1, 0, 0};
    wall(m, 0, -1, 0, 1, 0, 2);
    // A nonzero surface index checks both the packed halfwords and stride.
    m.putWord(Tris + 12, 0x80000001);
    m.putWord(Tris + 28, 0x80000001);
    m.putWord(Materials + 32, 2);
    m.putWord(Materials + 52, end - 24);
    m.putWord(end - 24, 0x00050002); // only the low half has bit one
    m.putWord(end - 12, 0x00020000);
    assert(clearPath(m, a, b));
    m.putWord(Materials + 32, 1);
    assert(!clearPath(m, a, b));
    m.putWord(Materials + 32, 2);
    m.putWord(Materials + 52, end - 20);
    m.putWord(end - 8, 0x00020000);
    assert(!clearPath(m, a, b)); // last record truncated, no pass-through

    // The leaf has one trailing pointer. Changing just its count must
    // reject a new path while preserving an existing cover selection.
    constexpr unsigned leaf = end - 72;
    m.putWord(Db + 44, leaf);
    m.putWord(leaf, 2);
    m.putWord(leaf + 64, 1);
    m.putWord(leaf + 68, Group);
    m.putWord(Group + 16, 0xfffffffe);
    assert(!clearAt(m, Point{}, 1, .25f));
    assert(m.word(Group + 16) == 0xfffffffe);
    m.putWord(leaf + 64, 2);
    assert(!clearPath(m, a, b));
    assert(clearAt(m, Point{}, 1, .25f));
}

static void hierarchy(Memory m) {
    const Point a{-1, 0, 0}, b{1, 0, 0};
    wall(m, 0, -1, 0, 1, 0, 2);
    constexpr unsigned branch = Db + 0x1c0;
    m.putWord(Db + 28, 1);
    m.putWord(Db + 48, branch);
    m.putWord(branch, 1);
    m.put(branch + 12, 1.f);
    m.putWord(branch + 4, Leaf);
    m.putWord(Group + 16, 0xfffffffe); // marked while the guest is testing
    assert(!clearPath(m, a, b));
    assert(m.word(Group + 16) == 0xfffffffe);
    m.putWord(branch + 4, 0);
    m.putWord(branch + 8, Leaf);
    assert(!clearPath(m, a, b));
    // Invalid queries cannot veto an existing cover choice or start a detour.
    m.putWord(branch + 8, branch);
    assert(!clearPath(m, a, b));
    assert(clearAt(m, Point{0, 0, 0}, 1, .25f));
    m.putWord(branch + 8, Leaf);
    m.putWord(Leaf + 64, 0xffffffff);
    assert(!clearPath(m, a, b));
    assert(clearAt(m, Point{0, 0, 0}, 1, .25f));
    m.putWord(Leaf + 64, 1);
    m.putWord(Tris, 0x817ffffc);
    assert(!clearPath(m, a, b));
    assert(clearAt(m, Point{0, 0, 0}, 1, .25f));
}

int main(int argc, char **argv) {
    assert(argc == 2);
    std::vector<unsigned char> ram(0x1800000);
    Memory m{ram.data()};
    const std::string_view test = argv[1];
    if (test == "path") path(m);
    else if (test == "pose") pose(m);
    else if (test == "limits") limits(m);
    else if (test == "hierarchy") hierarchy(m);
    else return 1;
}
