// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../runtime/BodyTracking.hpp"
#include "SceneryFixture.hpp"
#include <cassert>
#include <vector>

namespace fallen_fixture {
using namespace scenery_fixture;
using enhanced::bodies::Tracker;
using enhanced::bodies::Key;
using enhanced::bodies::State;
constexpr unsigned Area = Object - 0x40, Link = World + 0x180, Head = World + 0x60;
constexpr unsigned Factory = 0x803e6bc0, Record = 0x80500000, Actor = Record + 16, AI = 0x80600000;

// Synthetic guest addresses and literal GR8E69 offsets, independent of the
// field definitions under test. No guest data is extracted from a game.
struct Fixture {
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    Memory m{ram.data()};
    Tracker tracker;
    unsigned tick = 0;

    Fixture() {
        wall(m, -1, -1, 1, -1, 0, 0);
        m.put(Object + 36, 1);
        m.put(Group + 4, 0);
        m.put(Group + 8, 1);
        m.put(Group + 12, 0);
        m.put(Vertices + 28, 1);
        m.put(Vertices + 40, 1);
        m.putWord(Materials + 116, 7);
        m.putWord(World + 0x50, 1);
        m.putWord(Head, Link);
        m.putWord(Head + 4, Link);
        m.putWord(Link, Head);
        m.putWord(Link + 4, Head);
        m.putWord(Link + 8, Area);
        m.putWord(Area + 0xa0, 5);
        m.putWord(Area + 0xac, Db);
        m.putWord(Area + 0xb4, 1);

        m.putWord(Factory, 1);
        m.putWord(Factory + 12, 0x2400);
        m.putWord(Factory + 16, Record);
        m.putWord(Record, Factory);
        m.putWord(Record + 4, Actor + 0x3c);
        m.putWord(Record + 8, 72);
        m.putWord(Actor + 0x3c, Record);
        m.putWord(Actor + 0x120, AI + 0x2000);
        m.putWord(Actor + 0x124, 2);
        m.putWord(Actor + 0x2c0, 7 << 16);
        m.put(Actor + 0xffc, .3f);
        m.putWord(Actor + 0x15a8, AI);
        m.putWord(AI + 8, Actor);
        m.putWord(AI + 12, AI + 0x2000);
        m.putWord(AI + 0x598, 0x02040001);
        m.put(AI + 0x730, 8);
    }

    void step(unsigned n = 1) {
        while (n--)
            tracker.begin(m, ++tick);
    }

    void death() {
        m.putWord(AI + 0x618, 15);
        m.put(AI + 0x730, 0);
        m.putWord(Actor + 0x124, 25);
    }

    Key pending() {
        step();
        death();
        step(7);
        auto k = tracker.capture(Actor);
        assert(k && k.node == Actor && !k.slot && k.area == Area && k.generation);
        assert(tracker.state(k) == State::Pending);
        return k;
    }
};

} // namespace fallen_fixture
