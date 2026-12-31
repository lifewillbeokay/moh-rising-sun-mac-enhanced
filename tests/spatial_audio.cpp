// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic memory and impulses only. No sound device or motion access.
#include "SpatialMixer.hpp"
#include <cassert>
#include <vector>

namespace {
using namespace enhanced::audio;
using namespace enhanced::audio::layout;
using enhanced::play::Memory;
constexpr unsigned Player = 0x80500000, ListNode = 0x80600000, Entry = 0x80600100,
                   Voices = 0x80700000, Emitter = Entry + 0x5c, Object = 0x80800000,
                   Voice = Voices + 3 * VoiceSize, Index = 57, Ax = VPBs + Index * VPBSize,
                   PB = PBs + Index * PBSize;

void populate(Memory m) {
    m.putWord(enhanced::play::guest::PlayerCount, 1);
    m.putWord(enhanced::play::guest::Players, Player);
    m.putWord(enhanced::play::guest::Scene + 8, Player);
    m.putWord(enhanced::play::guest::LogicalFrame, 25);
    m.putWord(enhanced::play::guest::LoopState, 2);
    m.putWord(Entries, 1);
    m.putWord(Entries + 20, ListNode);
    m.putWord(ListNode + 4, Entries + 16);
    m.putWord(ListNode + 8, Entry);
    m.putWord(Entry + 0xd4, Bank);
    m.putWord(Entry + 8, 1);
    m.putWord(Entry + 0x50, Emitter);
    m.putWord(Emitter, Position);
    m.put(Emitter + 4, 4);
    m.put(Emitter + 12, 3);
    m.put(Entry + 0x54, 5);
    m.putWord(Entry + 0x58, 0x4000);
    m.putWord(Entry + 0xa4, 0x903);
    m.putWord(Globals + 0x17c, 60);
    m.putWord(Globals + 0x1f0, Voices);
    m.putWord(Globals + 0x44, 2);
    m.putWord(OutputChannels, 2);
    m.putWord(Voice, 0x903);
    m.putWord(Voice + 4, 13 << 16);
    m.putWord(Voice + 32, 1);
    m.putWord(Voice + 104, 1 << 16);
    m.putWord(Driver + 64 * 13 + 60, Ax);
    m.putWord(Ax + 24, Index);
}

void mapping(Memory m) {
    auto read = [&] {
        Sources s{};
        return collect(m, Player, s) ? s[Index] : Source{};
    };
    assert(axIndex(PB) == Index && axIndex(PB + 0x80000000) == Index);
    assert(axIndex(PB + 1) == AXVoices && axIndex(PBs - 4) == AXVoices);
    assert(axIndex(PBs + AXVoices * PBSize) == AXVoices);
    assert(read().present && read().direction.azimuth == 90);
    assert(std::abs(read().direction.elevation - 36.87f) < .01f);
    m.putWord(Entry + 0x58, 0xc000);
    assert(read().direction.azimuth == -90);
    m.putWord(Entry + 0x58, 0x8000);
    assert(std::abs(read().direction.azimuth) == 180);
    m.putWord(Entry + 0x50, 0);
    assert(read().present && std::abs(read().direction.azimuth) == 180 && read().direction.elevation == 0);
    m.putWord(Entry + 0x50, Emitter);
    m.putWord(Emitter, Node);
    m.putWord(Emitter + 24, Object);
    m.put(Object + 0x108, -5);
    assert(read().direction.elevation == -90);
    m.put(Object + 0x108, NAN);
    assert(read().direction.elevation == 0);
    m.put(Object + 0x88, 5);
    assert(read().direction.elevation == 90);
    m.put(Object + 0x88, 55);
    assert(read().direction.elevation == 0);
    m.putWord(Emitter + 24, 0x817ffffc);
    assert(read().direction.elevation == 0);
    populate(m);
    auto exclude = [&](unsigned addr, unsigned value) {
        auto saved = m.word(addr);
        m.putWord(addr, value);
        assert(!read().present);
        m.putWord(addr, saved);
    };
    exclude(Entry + 8, 0);            // centered or interface
    exclude(Entry + 0xd4, 0x802eaa00); // stream
    exclude(Entry + 0x50, 0xfffffff0);
    exclude(Voice, 0xa03);            // reused slot
    exclude(Voice + 104, 0);         // stopped
    exclude(Voice + 32, 2);          // stereo
    exclude(Voice + 4, 48 << 16);
    exclude(Ax + 24, 58);
    exclude(OutputChannels, 1);
    exclude(Globals + 0x44, 4);
    exclude(Globals + 0x1f0, 0x817ffffc);
    exclude(Entries, 999);
    exclude(ListNode + 4, ListNode);
    m.putWord(Entries, 2);
    m.putWord(ListNode + 4, ListNode + 12);
    m.putWord(ListNode + 16, Entries + 16);
    m.putWord(ListNode + 20, Entry);
    assert(read().duplicate);
    populate(m);
}

void motion() {
    Tracker t;
    auto yaw = [](float a) { return simd_quaternion(a / Degrees, simd_make_float3(0, 0, 1)); };
    t.update(yaw(35), 5, 5);
    assert(t.pose.active && std::abs(t.pose.apply({}).azimuth) < .01f);
    t.update(yaw(125), 5.1, 5.1);
    assert(std::abs(t.pose.apply({}).azimuth - 90.f) < .01f);
    t.update(yaw(-55), 5.2, 5.2);
    assert(std::abs(t.pose.apply({}).azimuth + 90.f) < .01f);
    t.update(yaw(-55), 5.2, 5.6);
    assert(!t.pose.active && t.pose.apply({-20, 0}).azimuth == -20);
    t.update(yaw(0), 6, 6);
    t.update(simd_quaternion(30.f / Degrees, simd_make_float3(1, 0, 0)), 6.1, 6.1);
    assert(std::abs(t.pose.apply({}).elevation + 30.f) < .01f);
    t.reset();
    t.update(yaw(10), 7, 7);
    assert(std::abs(t.pose.apply({}).azimuth) < .01f);
    t.update(yaw(NAN), 7.1, 7.1);
    assert(!t.pose.active);
}

struct Failure {
    std::array<Samples, Buses> inputs{};
    Samples left{}, right{};
    bool silence(unsigned) { return true; }
    bool point(unsigned, Direction) { return true; }
    bool render() { return false; }
};

void fallback() {
    Sources s{};
    for (unsigned i = 0; i < Buses; ++i)
        s[i] = {i, {90, 0}, true};
    Block b;
    assert(b.prepare(s, {}) && b.peak == Buses);
    int l[Frames]{40}, r[Frames]{50};
    int *a = l, *c = r;
    b.route(PBs + Buses * PBSize, a, c);
    assert(a == l && c == r);
    b.route(PBs, a, c);
    assert(a != l && c != r);
    a[0] = -300;
    c[0] = -400;
    Failure mixer;
    assert(!b.mix(mixer, l, r) && l[0] == -260 && r[0] == -350);
    assert(mixer.inputs[0][0] * 32768 == -500);
    s[0].duplicate = true;
    assert(b.prepare(s, {}) && b.channels[0] == Buses && b.channels[1] == 1);
    assert(!b.prepare({}, {}));
}

void headphones() {
    SpatialMixer mixer;
    assert(mixer.init());
    auto impulse = [&](Direction direction) {
        assert(mixer.reset() && mixer.point(0, direction));
        for (unsigned i = 0; i < 5; ++i) {
            mixer.inputs[0][1] = i == 4 ? 1 : 0;
            assert(mixer.render());
        }
        float l = 0, r = 0;
        for (unsigned i = 0; i < Frames; ++i) {
            l += mixer.left[i] * mixer.left[i];
            r += mixer.right[i] * mixer.right[i];
        }
        assert(l + r > 1e-6);
        return std::pair(l, r);
    };
    auto [l, r] = impulse({90, 0});
    assert(r > l);
    auto [l2, r2] = impulse({-90, 0});
    assert(l2 > r2);
    auto response = [&](Direction d) {
        impulse(d);
        return mixer.left;
    };
    assert(response({0, 0}) != response({180, 0}));
    assert(response({0, 60}) != response({0, -60}));
    for (unsigned i = 0; i < Buses; ++i) {
        assert(mixer.point(i, {90, 0}));
        mixer.inputs[i][10] = .01f;
    }
    assert(mixer.render());
    for (int pass = 0; pass < 2; ++pass) {
        for (unsigned i = 0; i < Buses; ++i)
            assert(mixer.silence(i));
        assert(mixer.render());
    }
    assert(std::all_of(mixer.right.begin(), mixer.right.end(), [](float v) { return std::abs(v) < 1e-6; }));
    auto [againL, againR] = impulse({90, 0});
    assert(againR > againL);
}

void integration(Memory m) {
    assert(!begin(m.ram, 0x1800000));
    enable(true);
    assert(enabled() && !begin(m.ram, 0x1800000)); // Classic
    enhanced::Session session;
    enhanced::play::session = &session;
    assert(!begin(m.ram, 16));
    auto run = [&] { return begin(m.ram, 0x1800000); };
    auto *b = run();
    assert(b);
    int l[Frames]{}, r[Frames]{};
    int *a = l, *c = r;
    b->route(PB, a, c);
    c[1] = 4000;
    b->finish(l, r);
    assert(b->audible == 1 && b->above == 1 && !failed());
    assert(std::any_of(r, r + Frames, [](int x) { return x != 0; }));
    ++session.restoreEpoch;
    publish({simd_quaternion(-90.f / Degrees, simd_make_float3(0, 0, 1)), true});
    assert(run() && std::abs(std::abs(b->buses[13].direction.azimuth) - 180) < .01f);
    publish({});
    assert(run() && b->buses[13].direction.azimuth == 90);
    m.putWord(Player + offsetof(enhanced::play::PlayerPrefix, hud.letterboxState), 1);
    assert(!run()); // letterboxed
    m.putWord(Player + offsetof(enhanced::play::PlayerPrefix, hud.letterboxState), 0);
    m.putWord(enhanced::play::guest::StopSimulation, 1);
    assert(!run());
    m.putWord(enhanced::play::guest::StopSimulation, 0);
    m.putWord(enhanced::play::guest::Coop, 1);
    assert(!run());
    m.putWord(enhanced::play::guest::Coop, 0);
    m.putWord(enhanced::play::guest::LoopState, 0);
    assert(!run());
    enable(false);
    populate(m);
    assert(!run() && !failed());
    enhanced::play::session = nullptr;
}
}

int main() {
    std::vector<unsigned char> ram(0x1800000);
    Memory m{ram.data()};
    populate(m);
    mapping(m);
    motion();
    fallback();
    headphones();
    integration(m);
}
