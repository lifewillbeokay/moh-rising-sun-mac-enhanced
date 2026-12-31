// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Scenery.hpp"
#include "PropGeometryFixture.hpp"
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

// A standing player and a swept avoidance sphere should agree about the
// generator's open corner. A broad box still guards the whole scene object.
void compound(Memory m) {
    using namespace enhanced::props;
    prop_fixture::install(m);
    constexpr float x = 1265.f / 512, y = 1743.f / 512, z = 1937.f / 512;
    prop_fixture::dimensions(m, x, y, z);
    const Point3 a{3.835f, -4.75f, -3.22f}, b{1.574f, -1.949f, -3.22f};
    Contact contact{};
    auto stand = [&](Point3 p) {
        return capsule(m, prop_fixture::Object, prop_fixture::Box, p, {p.x, p.y, p.z + 1.1f}, .39f, contact);
    };
    assert(stand(b) == ShapeResult::Clear);
    assert(!blocked(m, a, b, .39f) && !blocked(m, b, a, .39f));
    assert(enhanced::scenery::clearPath(m, Point{a.x, a.y, a.z - .4f}, Point{b.x, b.y, b.z - .4f}));
    assert(enhanced::scenery::clearAt(m, Point{b.x, b.y, b.z - .4f}, 1.4f, .3f));
    assert(stand({1.4f, b.y, b.z}) == ShapeResult::Hit);
    assert(contact.normal.x > .99f && contact.depth > .1f && contact.depth < .2f);
    assert(blocked(m, b, Point3{1.4f, b.y, b.z}, .39f));
    assert(!blocked(m, Point3{1.4f, b.y, b.z}, b, .39f));
    // Moving toward the outer box's closest face can still hit the pipe.
    assert(blocked(m, Point3{.6f, -1.1f, 2.4f}, Point3{.6f, -3.f, 2.4f}, .3f));
    assert(!blocked(m, Point3{1.8f, -1.1f, 2.4f}, Point3{1.8f, -3.f, 2.4f}, .3f));
    // Swapping the script alone must immediately restore the whole box.
    for (auto script : {"DestructableOnObjective", "BasicNeutralObject", "Door", "FireTrigger"}) {
        prop_fixture::name(m, prop_fixture::Class + 8, script);
        assert(stand(b) == ShapeResult::Fallback && blocked(m, a, b, .39f));
    }
    prop_fixture::name(m, prop_fixture::Class + 8, "TweakableExplodingMech");
    prop_fixture::dimensions(m, x, y, z + .001f);
    assert(stand(b) == ShapeResult::Fallback && blocked(m, a, b, .39f));
}

void aircraft(Memory m) {
    using namespace enhanced::props;
    prop_fixture::install(m);
    m.putWord(prop_fixture::Profile + 0x31664, 0x01090000);
    // Quarter-turn and translate the whole object. Position and basis
    // must be re-read in world space for both the sphere and the capsule.
    for (auto offset : {prop_fixture::Object + 0x50, prop_fixture::Box + 16}) {
        m.put(offset, 0); m.put(offset + 4, 1);
        m.put(offset + 16, -1); m.put(offset + 20, 0);
        m.put(offset + 48, 7); m.put(offset + 52, 2);
    }
    struct Example {
        const char *name;
        Model model;
        Point3 solid, gap;
    };
    constexpr Example examples[] = {
        {"1_9_HangerZeroRearAileron_Art_0", Model::ZeroTail, {0, 0, .5f}, {.85f, 0, .5f}},
        {"1_9_HangerKateRearAileron_Art_0", Model::KateTail, {0, 0, .5f}, {.85f, 0, .5f}},
        {"1_9_HangerZeroProp_Art_0", Model::ZeroProp, {.15f, .65f, -.75f}, {-.75f, 0, -.75f}},
        {"1_9_HangerKateProp_Art_0", Model::KateProp, {.15f, .65f, -.75f}, {-.75f, 0, -.75f}},
        {"1_9_HangerZeroWings_Art_0", Model::ZeroWings, {.1f, 0, 0}, {-.85f, 0, -.85f}},
        {"1_9_HangerKateWings_Art_0", Model::KateWings, {.1f, 0, 0}, {.85f, 0, .9f}},
    };
    for (auto ex : examples) {
        prop_fixture::name(m, prop_fixture::Name, ex.name);
        auto h = shape::parts(ex.model).half;
        prop_fixture::dimensions(m, h.x/512, h.y/512, h.z/512);
        auto test = [&](Point3 q, bool hit) {
            Point3 p{7 - h.y*q.y/512, 2 + h.x*q.x/512, h.z*q.z/512};
            Contact c{};
            assert(capsule(m, prop_fixture::Object, prop_fixture::Box, p, p, .27f, c) == (hit ? ShapeResult::Hit : ShapeResult::Clear));
            assert(blocked(m, p, p, .27f) == hit);
            if (hit)
                assert(c.depth > 0 && std::abs(geometry::dot(c.normal, c.normal)-1) < .0001f);
        };
        test(ex.solid, true);
        test(ex.gap, false);
    }
}
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    std::vector<unsigned char> ram(0x1800000);
    Memory m{ram.data()};
    const std::string_view name{argv[1]};
    if (name != "compound" && name != "aircraft")
        box(m);
    if (name == "sweep")
        sweep(m);
    else if (name == "escape")
        escape(m);
    else if (name == "limits")
        limits(m);
    else if (name == "guards")
        guards(m);
    else if (name == "compound")
        compound(m);
    else if (name == "aircraft")
        aircraft(m);
    else
        return 1;
    return 0;
}
