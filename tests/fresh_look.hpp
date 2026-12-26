// SPDX-License-Identifier: GPL-3.0-or-later
// Included by eagl.mm to use its synthetic draw fixture.
void freshLook() {
    Fixture f({3, true});
    std::fill_n(f.ram.begin() + f.list, 64, 0);
    f.ram[f.list] = 0x98;
    f.ram[f.list + 2] = 4;
    for (unsigned i = 0; i < 4; ++i)
        f.ram[f.list + 3 + i * 2] = i;
    f.ram.resize(0x1800000);
    f.memory.ram = f.ram.data();
    Mesh mesh = f.build();
    Draw d{};
    d.method = immediate::MshColor;
    d.depth = 7;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[0] = .012f;
    d.model[11] = -1;
    constexpr unsigned player = Base + 65536, view = Base + 4096;
    f.word(player + 0xd4c, 0x80000000);
    f.word(0x802d2a4c, view);
    f.memory.put(0x803ff1f4, 1);
    f.memory.put(0x803ff1f4 + 4 * 9, 1);
    f.memory.put(0x803ff1f4 + 4 * 6, -1);

    enhanced::Session s{};
    auto *old = std::exchange(enhanced::play::session, &s);
    s.single = s.onFoot = true;
    s.input.native = true;
    s.logical = 10;
    s.presentation = enhanced::motion::Native;
    auto scene = makeScene({256, 32, 1}, nullptr, Output::Private);
    auto draw = [&](unsigned tick, bool turn) {
        enhanced::play::facing(s, f.memory, player);
        assert(begin(*scene, tick, 60, false));
        for (unsigned i = 0; i < 9; ++i) {
            f.word(view + 408, i < 8);
            d.model[3] = i < 8 ? 0.f : .5f; // same lens, separate gun view
            assert(encode(*scene, mesh, d, f.ram));
        }
        if (turn)
            s.input.motion(16, 0); // input delivered after all draws
        SceneStats stats{};
        assert(finish(*scene, stats, {}) && drain(*scene).completed == tick);
        std::array<uint32_t, 256*32> pixels{};
        assert(copyResolved(*scene, pixels));
        assert(pixels[16*256+192]);
        assert(bool(pixels[16*256+124]) == turn && bool(pixels[16*256+128]) != turn);
    };
    draw(1, false);
    draw(2, true);
    assert(f.memory.number(player + 0x274) == 0 && s.input.dx == 16);
    enhanced::play::facing(s, f.memory, player);
    assert(f.memory.number(player + 0x274) == -.032f && !s.input.dx);
    enhanced::play::facing(s, f.memory, player);
    assert(f.memory.number(player + 0x274) == -.032f);

    // Carry the previous preview through the midpoint when the mouse
    // stops. The new guest pose has already absorbed the full turn.
    f.memory.put(player + 0x274, 0);
    enhanced::play::facing(s, f.memory, player);
    FreshLook look;
    enhanced::motion::History h;
    h.accepted = h.attempted = 8;
    h.last = 1;
    h.camera.known = h.camera.seen = true;
    auto &v = h.camera.current;
    v[0][0] = v[1][2] = 1;
    v[2][1] = -1;
    f.word(view + 408, 1);
    auto sample = [&] {
        look.begin(true);
        look.record(0, d, f.ram);
        return look.sample(h, h.last + 1, true);
    };
    s.input.motion(16, -3);
    assert(sample() && look.current.x == -.032f && look.current.y == -.006f);
    enhanced::play::facing(s, f.memory, player);
    const double readTime = s.input.facing.sample;
    enhanced::play::facing(s, f.memory, player);
    assert(readTime > 0 && s.input.facing.sample == readTime);
    const float x = s.input.facing.yaw, y = s.input.facing.pitch;
    v[0][0] = std::cos(x);
    v[0][1] = std::sin(x);
    v[1][2] = std::cos(y);
    v[2][2] = std::sin(y);
    ++h.last;
    assert(sample() && !look.current.moved());
    struct { Uniforms value{}; } pose;
    pose.value.model[11] = -1;
    look.rotate(&pose, .5f);
    assert(std::abs(pose.value.model[3] - x / 2) < .00001f);
    assert(std::abs(pose.value.model[7] - y / 2) < .00001f);
    look.rotate(&pose, 1);
    assert(std::abs(pose.value.model[3] - x / 2) < .00001f);

    s.input.motion(-100, 0);
    assert(sample() && look.current.x == .04f && s.input.dx == -100);
    h.camera.cut = true;
    assert(!sample());
    h.camera.cut = false;
    s.input.facing.scoped = true;
    assert(!sample());
    s.input.facing.scoped = false;
    s.single = false;
    assert(!sample());
    s.single = true;
    s.onFoot = false;
    assert(!sample());
    s.onFoot = true;
    s.presentation = enhanced::motion::Direct;
    assert(!sample());
    s.presentation = enhanced::motion::Native;
    s.freshLook = false;
    assert(!sample());
    s.freshLook = true;
    ++s.motionEpoch;
    assert(!sample());
    s.input.facing.epoch = s.motionEpoch;
    s.input.arrived -= 1;
    assert(!sample());
    s.input.releaseMouse();
    s.input.motion(5, 1);
    assert(!sample());

    // Controller preview works with simulated mouse look selected. The
    // verified profile, manager and axes are independent guest fixtures.
    s.input.reset();
    s.input.native = false;
    s.input.padTime = enhanced::Input::now();
    constexpr unsigned profile = Base + 0x50000, manager = 0x803077c4, map = 0x802c2f2c;
    f.word(0x802f80c8, profile);
    f.memory.put(profile + 0x24, .3f);
    f.memory.put(profile + 0x28, .5f);
    f.word(manager + 0x23c0, map);
    f.word(manager + 0xc0, 0x0d080000);
    f.word(manager + 0xcc, 0x0d080000);
    f.word(map + 12, 0x0008000f);
    f.word(map + 16, 0x00090010);
    f.memory.put(player + 0x274, 0);
    f.memory.put(player + 0x278, 0);
    enhanced::play::facing(s, f.memory, player);
    assert(s.input.facing.curve.valid() && s.input.facing.yaw == 0);
    v[0][0] = 1;
    v[0][1] = 0;
    v[1][2] = 1;
    v[2][2] = 0;
    auto &in = s.input;
    // In the second facing step the player is already half a turn
    // ahead of the submitted world. A held turn must keep its preview.
    f.memory.put(player + 0x274, -.025f);
    enhanced::play::facing(s, f.memory, player);
    assert(in.facing.yaw == -.025f && in.facing.firstYaw == 0);
    // An event after both reads is visible before any further poll.
    in.physical.cx = .65;
    in.physical.cy = .48;
    const auto original = f.ram;
    in.padTime = enhanced::Input::now();
    assert(sample() && look.current.x < 0 && look.current.y < 0);
    const auto firstTurn = look.current.x;
    assert(sample() && look.current.x == firstTurn && original == f.ram);
    struct { Uniforms value{}; } layers[2];
    for (auto &layer : layers)
        layer.value.model[11] = -1;
    look.rotate(layers, 1);
    assert(layers[0].value.model[3] < 0 && layers[0].value.model[7] < 0);
    assert(!layers[1].value.model[3] && !layers[1].value.model[7]); // separate weapon
    in.lookGain = .5;
    in.padTime = enhanced::Input::now();
    assert(sample() && look.current.x > firstTurn);
    ++s.logical;
    enhanced::play::facing(s, f.memory, player);
    assert(!sample()); // No matching pose in the new update.
    f.memory.put(player + 0x274, 0);
    ++s.logical;
    in.lookGain = 1;
    in.physical.cx = -.65;
    f.word(manager + 0x23f4, 1);
    enhanced::play::facing(s, f.memory, player);
    in.padTime = enhanced::Input::now();
    assert(sample() && look.current.x > 0 && look.current.y > 0);
    s.presentation = enhanced::motion::Direct;
    assert(!sample());
    s.presentation = enhanced::motion::Native;
    in.facing.scoped = true;
    assert(!sample());
    in.facing.scoped = false;
    ++s.motionEpoch;
    assert(!sample());
    enhanced::play::facing(s, f.memory, player);
    in.physical.cx = .1;
    in.physical.cy = 0;
    assert(!sample());
    in.physical.cx = 1;
    in.padTime -= .1;
    assert(!sample());
    in.padTime = enhanced::Input::now();
    in.held[in.bindings[enhanced::LookLeft]] = true;
    assert(!sample());
    in.held.fill(false);
    in.native = true;
    in.motion(-4, 0);
    assert(sample() && look.current.x == .008f && in.dx == -4);
    in.reset();
    assert(!sample() && !in.padTime);
    f.word(map + 12, 0x00080011);
    assert(!f.memory.stickCurve().valid());
    f.word(map + 12, 0x0008000f);
    f.word(profile + 0x321e0, 0xff000000);
    assert(!f.memory.stickCurve().valid());
    enhanced::play::session = old;
}
