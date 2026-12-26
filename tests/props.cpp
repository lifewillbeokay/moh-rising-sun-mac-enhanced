// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Scenery.hpp"
#include <cassert>
#include <vector>

namespace {
using enhanced::play::Memory;
using enhanced::props::blocked;
constexpr unsigned Object = 0x80500000, Box = Object + 0x240;
struct Point { float x, y, z; };

void box(Memory m) {
    m.putWord(0x803e6db4, Object);
    m.putWord(Object, 0x802e4920);
    m.putWord(Object + 0x13c, Box);
    m.putWord(Box, 0x802e95d0);
    m.put(Box + 4, 1);
    m.put(Box + 8, .5f);
    m.put(Box + 12, .5f);
    m.put(Box + 16, 1);
    m.put(Box + 36, 1);
    m.put(Box + 56, 1);
    m.put(Box + 72, .5f);
}

void sweep(Memory m) {
    const Point a{-2, 0, .5f}, b{2, 0, .5f};
    assert(blocked(m, a, b, .3f));
    assert(!enhanced::scenery::clearPath(m, Point{-2, 0, 0}, Point{2, 0, 0}));
    assert(!blocked(m, Point{-2, .8f, .5f}, Point{2, .8f, .5f}, .3f));
    assert(blocked(m, Point{-2, .799f, .5f}, Point{2, .799f, .5f}, .3f));
    // The center always stays outside the box. The nearest point to the
    // corner is halfway along the path, not at a face crossing or endpoint.
    assert(!blocked(m, Point{1, .95f, .5f}, Point{1.45f, .5f, .5f}, .3f));
    assert(blocked(m, Point{1, .9f, .5f}, Point{1.4f, .5f, .5f}, .3f));
    assert(!blocked(m, Point{-2, 0, 1.3f}, Point{2, 0, 1.3f}, .3f));
    assert(blocked(m, Point{-2, 0, 1.3f}, Point{2, 0, 1.1f}, .3f));

    // Rotate the long axis 45 degrees and offset the center in world space.
    constexpr float k = .70710678f;
    m.put(Box + 16, k); m.put(Box + 20, k);
    m.put(Box + 32, -k); m.put(Box + 36, k);
    m.put(Box + 64, 10); m.put(Box + 68, 5);
    const Point along{10.8f, 5.8f, .5f}, across{10.8f, 4.2f, .5f};
    assert(blocked(m, along, along, .25f));
    assert(!blocked(m, across, across, .25f));
    assert(blocked(m, across, Point{9.2f, 5.8f, .5f}, .25f));
    assert(!blocked(m, a, b, .3f)); // no stale position
}

void escape(Memory m) {
    const Point near{-1.1f, 0, .5f}, inside{-.95f, 0, .5f};
    for (auto p : {near, inside}) {
        assert(blocked(m, p, p, .3f));
        assert(!blocked(m, p, Point{-1.2f, 0, .5f}, .3f));
        assert(blocked(m, p, Point{-.9f, 0, .5f}, .3f));
        assert(blocked(m, p, Point{2, 0, .5f}, .3f));
    }
    assert(blocked(m, Point{0, 0, .5f}, Point{0, 0, .5f}, .3f));
    const Point upper{0, 0, 1.25f};
    assert(!blocked(m, upper, upper, .25f));
    m.put(Box + 72, 1.5f);
    assert(!blocked(m, Point{0, 0, .3f}, Point{0, 0, .3f}, .3f));
    assert(blocked(m, upper, upper, .25f));
    assert(!enhanced::scenery::clearAt(m, Point{}, 1.25f, .25f));
}

void limits(Memory m) {
    constexpr unsigned end = 0x81800000, prop = end - 0x210, volume = end - 80;
    const Point point{0, 0, .5f};
    auto check = [&] { return blocked(m, point, point, .3f); };
    // The scene query only needs the prefix through the collision ID.
    m.putWord(0x803e6db4, prop);
    m.putWord(prop, 0x802e4920);
    m.putWord(prop + 0x138, Box);
    assert(!check()); // wrong volume type
    m.putWord(prop + 0x13c, Box);
    assert(check());
    m.putWord(prop + 0x20c, ~0u);
    assert(!check());

    // The center's fourth lane is never sampled, but the checked extent
    // still includes it. Retain the original fallback for short boxes.
    m.putWord(0x803e6db4, Object);
    m.putWord(Object + 0x13c, volume);
    for (unsigned i = 0; i < 80; i += 4)
        m.putWord(volume + i, m.word(Box + i));
    m.put(volume + 76, NAN);
    assert(check());
    m.putWord(Object + 0x13c, volume + 4);
    for (unsigned i = 0; i < 76; i += 4)
        m.putWord(volume + 4 + i, m.word(Box + i));
    assert(!check());
}

void guards(Memory m) {
    const Point p{0, 0, .5f};
    auto check = [&] { return blocked(m, p, p, .3f); };
    assert(check());
    for (unsigned id : {14u, 16u, 22u, ~0u}) {
        m.putWord(Object + 0x20c, id);
        assert(!check());
    }
    m.putWord(Object + 0x20c, 0);
    m.putWord(Object, 0x802e50a8); // moving attachable
    assert(!check());
    m.putWord(Object, 0x802e4920);
    m.putWord(Box, 0x802e9520); // sphere
    assert(!check());
    m.putWord(Box, 0x802e95d0);
    m.put(Box + 36, 0);
    m.put(Box + 32, 1);
    assert(!check()); // collapsed basis
    m.put(Box + 36, 1);
    m.put(Box + 32, 0);
    m.put(Box + 64, NAN);
    assert(!check());
    m.put(Box + 64, 0);
    m.putWord(0x803e6db4, Object + 0x400);
    m.putWord(Object + 0x448, Object);
    assert(check());
    m.putWord(Object + 0x13c, 0x817ffffc);
    m.putWord(Object + 0x48, Object + 0x400);
    assert(!check()); // bad volume and a cyclic scene list
    m.putWord(0x803e6db4, 0x817ffffc);
    assert(!check());
}
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    std::vector<unsigned char> ram(0x1800000);
    Memory m{ram.data()};
    box(m);
    const std::string_view name{argv[1]};
    if (name == "sweep")
        sweep(m);
    else if (name == "escape")
        escape(m);
    else if (name == "limits")
        limits(m);
    else if (name == "guards")
        guards(m);
    else
        return 1;
    return 0;
}
