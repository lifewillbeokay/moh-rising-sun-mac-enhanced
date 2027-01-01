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
                   Table = Object + 0x500, GetPosition = Table + 21 * 8 + 4,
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
    m.putWord(Object, Table);
    m.putWord(GetPosition, 0x800a52c4);
    m.put(Object + 0x108, -5);
    assert(read().direction.elevation == -90);
    m.put(Object + 0x108, NAN);
    assert(read().direction.elevation == 0);
    m.put(Object + 0x88, 5);
    assert(read().direction.elevation == 0);
    m.putWord(GetPosition, 0x800a8d6c);
    assert(read().direction.elevation == 90);
    m.putWord(GetPosition - 4, 8 << 16);
    assert(read().direction.elevation == 0);
    m.putWord(GetPosition - 4, 0);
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

void boundaries(Memory m) {
    // Synthetic ProximityTrigger payload. Use the serialized offsets
    // independently of the reader, including asymmetric floor/ceiling heights.
    m.put(Object + 0x40, 5);
    m.put(Object + 0x44, 2);
    m.put(Object + 0x48, -1);
    auto gain = [&](float x, float y, float z, float attenuation = 1) {
        return ambient::envelope(m, Object, simd_make_float3(x, y, z), attenuation);
    };
    assert(gain(0, 0, 0) == 1 && gain(0, 0, 4) == .5f && gain(3, 0, 4) == 0);
    assert(gain(4, 0, 0, 6) == 1); // the game already fades to zero at five
    m.putWord(Object + 0x3c, 1);
    assert(gain(0, 0, 0) == 1 && gain(4, 0, 0) == .5f && gain(0, 5, 0) == 0);
    assert(gain(0, 0, 2) == 0 && gain(0, 0, -1) == 0 && gain(0, 0, 2.1f) == 0);
    assert(std::abs(gain(4, 0, -.8f) - .5f) < .0001f); // closest boundary, no double fade
    float last = 1;
    for (int i = 0; i <= 510; ++i) {
        const float g = gain(i * .01f, 0, 0);
        assert(g >= 0 && g <= last && last - g < .01f);
        last = g;
    }
    assert(last == 0 && gain(NAN, 0, 0) == 1 && gain(4, 0, 0, NAN) == 1);
    m.put(Object + 0x48, 0);
    assert(gain(0, 0, 0) == 1); // source on the floor
    m.putWord(Object + 0x3c, 2);
    m.put(Object + 0x10, 1); // local X along world Y
    m.put(Object + 0x18, -1);
    m.put(Object + 0x2c, 1);
    m.put(Object + 0x4c, -5);
    m.put(Object + 0x50, 10);
    m.put(Object + 0x54, 2);
    assert(gain(4, 0, 0) == 1 && gain(0, 4, 0) == .5f && gain(0, 0, 2) == 0);
    m.put(Object + 0x2c, NAN);
    assert(gain(0, 4, 0) == 1);
}

void ambientPlayback(Memory m) {
    constexpr unsigned Script = 0x80900000, Class = Script + 128, Trigger = Class + 128,
                       Zone = Trigger + 16, Alias = 123, Listener = Player + 0x80;
    populate(m);
    m.put(Emitter + 12, 0);
    m.put(Entry + 0x54, 4);
    m.putWord(Entry + 12, 1);
    m.put(Entry + 0x24, 1);
    m.putWord(Entry + 0x84, 0x8016073c);
    m.putWord(Entry + 0x90, Script);
    m.putWord(Entry + 0x9c, Alias);
    m.putWord(Script, Class);
    m.putWord(Script + 8, Trigger);
    std::memcpy(m.ram + (Class - 0x80000000u) + 8, "SoundDefTrigger", 16);
    m.putWord(Trigger, 1u << 30);
    m.putWord(Trigger + 4, Script);
    m.putWord(Trigger + 8, Zone);
    m.putWord(Zone + 8, 0x7c);
    m.put(Zone + 0x30, 4);
    m.put(Zone + 0x40, 5);
    m.putWord(Zone + 0x5c, Alias);
    m.putWord(Zone + 0x60, 1);

    enhanced::Session session;
    auto run = [&] { return begin(m.ram, 0x1800000); };
    assert(!enabled() && !run()); // Classic
    enhanced::play::session = &session;
    auto excluded = [&](unsigned address, unsigned invalid) {
        const auto old = m.word(address);
        m.putWord(address, invalid);
        assert(!run());
        m.putWord(address, old);
    };
    excluded(Entry + 12, 0);      // nonlooping
    excluded(Entry + 0x84, gunfire::Callback);
    excluded(Entry + 0x90, 0x817ffffc);
    excluded(Emitter, Node);
    excluded(Class + 8, 0);
    excluded(Trigger, 0);
    excluded(Trigger + 4, 0);
    excluded(Trigger + 8, 0x817ffffc);
    excluded(Zone + 8, 16);
    excluded(Zone + 0x30, 0);    // stale placement
    excluded(Zone + 0x5c, 456);  // different alias
    excluded(Zone + 0x60, 0);    // mission-started cue
    excluded(Zone + 0x6c, 1);    // ignores proximity
    excluded(Zone + 0x70, 1);    // one-shot script
    excluded(enhanced::play::guest::Coop, 1);

    auto stereo = [&](int first, int last) {
        auto *block = run();
        assert(block && block->output == Output::Stereo);
        int left[Frames]{}, right[Frames]{};
        int *l = left, *r = right;
        block->route(PB, l, r);
        assert(l != left && r != right);
        std::fill_n(l, Frames, 1600);
        std::fill_n(r, Frames, -3200);
        left[0] = 13; // another voice stays independent
        block->finish(left, right);
        assert(left[0] == 13 + first && right[0] == -2 * first);
        assert(left[Frames - 1] == last && right[Frames - 1] == -2 * last);
    };
    const std::vector<unsigned char> before(m.ram, m.ram + 0x1800000);
    stereo(800, 800);
    assert(!std::memcmp(before.data(), m.ram, before.size()));
    m.put(Listener, -1);
    stereo(795, 0);
    m.put(Listener, 0);
    ++session.restoreEpoch;
    stereo(800, 800);
    m.put(Listener, -1);
    m.putWord(Entry + 0xa4, 0xa03);
    m.putWord(Voice, 0xa03); // reusing the same slot cannot inherit a ramp
    stereo(0, 0);
    m.put(Listener, 0);
    enable(true);
    auto *block = run();
    assert(block && block->output == Output::Headphones);
    int left[Frames]{}, right[Frames]{};
    int *l = left, *r = right;
    block->route(PB, l, r);
    l[0] = 600;
    r[0] = -800;
    block->fade();
    Failure failure;
    assert(!block->mix(failure, left, right));
    assert(failure.inputs[13][0] * 32768 == -500);
    assert(left[0] == 300 && right[0] == -400);
    enable(false);
    enhanced::play::session = nullptr;
}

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

void sessionOutput() {
    assert(!enhancedOutput() && !outputLimiter()); // Classic
    enhanced::Session session;
    enhanced::play::session = &session;
    assert(enhancedOutput());
    for (unsigned i = 0; i < Frames; ++i)
        outputLimiter()->process(100000, -80000);
    ++session.restoreEpoch;
    // Never play delayed samples from the previous save.
    for (unsigned i = 0; i < PeakLimiter::Lookahead; ++i)
        assert(outputLimiter()->process(1000, 0).left == 0);
    assert(outputLimiter()->process(1000, 0).left == 1000);
    enhanced::play::session = nullptr;
    assert(!outputLimiter());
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
    auto finalImpulse = [&] {
        m.putWord(Entry + 8, 1);
        assert(run());
        a = l;
        c = r;
        b->route(PB, a, c);
        c[Frames - 1] = 14000;
        b->finish(l, r);
        m.putWord(Entry + 8, 0);
    };
    finalImpulse();
    assert(run() && b->channels[Index] == Buses);
    std::fill_n(r, Frames, 0);
    b->finish(l, r);
    assert(std::any_of(r, r + Frames, [](int x) { return x != 0; }));
    assert(!run());
    finalImpulse();
    ++session.restoreEpoch;
    assert(!run()); // never drain a previous save
    m.putWord(Entry + 8, 1);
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

void shotValidation(Memory m) {
    using namespace gunfire;
    constexpr Context ctx{Player, 1, 1, 2};
    constexpr unsigned sp = 0x8049bc88, pos = sp + 152, event = sp + 72;
    m.put(pos, 5);
    m.putWord(sp + 4, FireBullet.sendReturn);
    m.put(event + 0x28, 5);
    Pending pending;
    auto capture = [&] { pending.capture(m, ctx, 1, sp, FireBullet.azimuthReturn, pos, Player); };
    auto finish = [&] { return pending.finish(m, ctx, 1, sp - 64, event, 42).id; };
    capture();
    assert(finish() == 42 && !finish());
    pending.capture(m, ctx, 1, 0x817ffff0, FireBullet.azimuthReturn, 0x81800088, Player);
    assert(!pending.stack);
    pending.capture(m, ctx, 1, sp, FireBullet.azimuthReturn, pos, Player + 4);
    assert(!finish());
    capture();
    assert(!pending.finish(m, ctx, 2, sp - 64, event, 42).id);
    capture();
    assert(!pending.finish(m, ctx, 1, sp - 64, event + 4, 42).id);
    capture();
    auto afterLoad = ctx;
    ++afterLoad.restore;
    assert(!pending.finish(m, afterLoad, 1, sp - 64, event, 42).id);
    capture();
    m.put(event + 0x28, 7);
    assert(!finish());
    m.put(event + 0x28, 5);
    capture();
    m.putWord(sp + 4, FireAllGuns.sendReturn);
    assert(!finish());
    m.putWord(sp + 4, FireBullet.sendReturn);
    m.put(pos, NAN);
    capture();
    assert(!finish());
}

void gunshots(Memory m) {
    namespace guest = enhanced::play::guest;
    using namespace gunfire;
    static_assert(boundary(0x80157054) && boundary(0x801626d8) && !boundary(0x801626dc));
    enhanced::Session session;
    enhanced::play::session = &session;
    enable(true);
    populate(m);
    constexpr unsigned sp = 0x8049bc88, camera = Player + guest::CameraForward - 16;
    auto put = [&](unsigned addr, float x, float y, float z) {
        m.put(addr, x);
        m.put(addr + 4, y);
        m.put(addr + 8, z);
    };
    put(camera, 1, 0, 0);
    put(camera + 16, 0, 1, 0);
    put(camera + 32, 0, 0, 1);
    m.putWord(Entry + 0x50, 0);
    m.putWord(Entry + 0x84, 0x80162934);
    auto direction = [&] {
        auto *b = begin(m.ram, 0x1800000);
        assert(b && b->channels[Index] == 13);
        return b->buses[13].direction;
    };
    auto check = [&](float az, float el) {
        auto d = direction();
        assert(std::abs(d.azimuth - az) < .01f && std::abs(d.elevation - el) < .01f);
    };
    auto send = [&](unsigned id, bool aircraft, bool local = false) {
        const unsigned pos = sp + (aircraft ? 40 : 152), event = sp + (aircraft ? 136 : 72);
        put(pos, 3, 0, aircraft ? -4 : 4);
        observe(m, Azimuth, aircraft ? 0x8010e438 : 0x8014ccb0, sp, pos, Player, 0);
        // Same stack slot reused for the projectile before SendEvent.
        put(pos, -3, 0, 4);
        observe(m, Azimuth, 0, sp, pos, Player, 0);
        m.putWord(sp + 4, aircraft ? 0x8010e558 : 0x8014ce00);
        m.putWord(event + 0x24, 0x4000);
        m.put(event + 0x28, 5);
        m.putWord(event + 0x38, local);
        observe(m, Scheduled, 0, sp - 64, id, 0, event);
        m.putWord(Entry + 0x78, id);
    };
    send(7, false);
    check(90, 53.13f);
    put(camera, 0, -1, 0);
    put(camera + 16, 1, 0, 0);
    check(0, 53.13f); // camera turns independently of the player body
    put(camera + 16, .6f, 0, .8f);
    put(camera + 32, -.8f, 0, .6f);
    check(0, 0); // look straight at the elevated source
    put(camera + 16, 1, 0, 0);
    put(camera + 32, 0, 0, 1);
    put(camera + 48, 0, 0, 4);
    check(0, 0);
    publish({simd_quaternion(-90.f / Degrees, simd_make_float3(0, 0, 1)), true});
    check(90, 0);
    publish({});
    put(camera + 48, 0, 0, 0);
    send(8, true);
    check(0, -53.13f);
    m.putWord(Entry + 0x78, 7);
    check(0, 53.13f); // overlapping shots keep independent positions
    m.putWord(Entry + 0x84, 0);
    check(90, 0);
    m.putWord(Entry + 0x84, Callback);
    m.put(Entry + 0x54, 6);
    check(90, 0);
    m.put(Entry + 0x54, 5);
    m.putWord(Entry + 0x58, 0xc000);
    check(-90, 0);
    m.putWord(Entry + 0x58, 0x4000);
    put(camera + 32, NAN, 0, 1);
    check(90, 0);
    put(camera + 32, 0, 0, 1);
    check(0, 53.13f);
    ++session.restoreEpoch;
    check(90, 0); // saved voices have no live capture
    send(9, true);
    check(0, -53.13f);
    enable(false);
    enable(true);
    check(90, 0);
    send(10, false, true);
    check(90, 0); // player flag prevents capture even with a plausible distance
    m.putWord(Entry + 8, 0);
    assert(!begin(m.ram, 0x1800000)); // centered player mix
    m.putWord(Entry + 8, 1);
    m.putWord(guest::Coop, 1);
    send(11, false);
    m.putWord(guest::Coop, 0);
    check(90, 0);
    send(12, false);
    m.putWord(guest::LogicalFrame, 266);
    check(90, 0);
    m.putWord(Entry + 0x50, Emitter);
    m.putWord(Entry + 0x9c, 0xec42ba2e); // tank turret
    check(0, 36.87f);
    m.putWord(Entry + 0x9c, 0);
    check(0, 36.87f); // fixed effects use the same listener
    put(camera + 48, 0, 0, 3);
    check(0, 0);
    m.putWord(Emitter, Node);
    m.putWord(Emitter + 24, Object);
    m.putWord(Object, Table);
    put(Object + 0x80, 4, 0, 3);
    put(Object + 0x100, 0, 4, 3); // same distance, different direction
    m.putWord(GetPosition, 0x800a8d6c);
    check(0, 0);
    m.putWord(GetPosition, 0x800a52c4);
    check(-90, 0);
    put(Object + 0x100, 0, -4, 3);
    check(90, 0);
    put(Object + 0x100, 4, 0, 3);
    put(camera + 16, .6f, 0, .8f);
    put(camera + 32, -.8f, 0, .6f);
    check(0, -53.13f);
    publish({simd_quaternion(-90.f / Degrees, simd_make_float3(0, 0, 1)), true});
    check(90, -53.13f);
    publish({});
    put(Object + 0x100, 500, 0, 3);
    check(90, 0); // stale or unrecognized sources retain the original bearing
    put(Object + 0x100, 4, 0, 3);
    m.putWord(GetPosition, 0);
    check(90, 0);
    m.putWord(Object, 0x817ffffc);
    check(90, 0);
    enable(false);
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
    sessionOutput();
    integration(m);
    shotValidation(m);
    gunshots(m);
    std::fill(ram.begin(), ram.end(), 0);
    boundaries(m);
    ambientPlayback(m);
}
