// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Two actors trade places and submission order. The first one loses a
// strip on the following update. Its whole palette must hold together.
void movingObjects(bool actor) {
    Fixture f;
    const auto matrix = Base + 2048, caller = Base + 512;
    f.word(f.sp, caller);
    f.word(caller + 4, 0x801da3c8);
    assert(modelOwner(f.memory, f.sp, matrix) == matrix);
    f.word(caller + 4, 0x801da440);
    assert(modelOwner(f.memory, f.sp, matrix) == matrix);
    f.word(caller + 4, 0x801da484);
    assert(!modelOwner(f.memory, f.sp, matrix));
    Mesh mesh = f.build();
    mesh.slots = actor ? 2 : 0;
    ViewHistory history;
    auto instance = [&](unsigned owner, unsigned first, float x, bool missing = false, bool jump = false) {
        Draw d{};
        d.method = actor ? 0x801d75d0 : 0x801c8554;
        d.motionOwner = owner;
        d.model = immediate::Identity;
        d.model[3] = x;
        d.model[11] = -200; // Screen-space proximity must not excuse a teleport.
        for (unsigned i = 0; i < (missing ? 3u : 4u); ++i) {
            mesh.src.address = 1024 + 64 * i;
            if (jump && i == 3)
                d.model[3] += 15.f;
            Skeleton skel{};
            skel.rows[0] = skel.rows[1] = d.model;
            skel.rows[1][7] = x;
            history.record(first + i, mesh, d, actor ? &skel : nullptr, f.ram);
        }
    };
    history.start(1, 60);
    instance(matrix, 0, -.5f);
    instance(matrix + 64, 4, .5f);
    assert(!history.finish(true, true));
    history.start(2, 60);
    instance(matrix + 64, 0, -.5f);
    instance(matrix, 4, .5f);
    assert(history.finish(true, true) == 1);
    assert(history.moves.size() == (actor ? 16 : 8));
    assert((actor ? history.objects.actors : history.objects.rigid) == 2);
    for (auto &move : history.moves) {
        const float expected = move.draw < 4 ? .5f : -.5f;
        assert(move.previous[3] == expected);
        if (move.slot == 1)
            assert(move.previous[7] == expected);
    }
    history.start(3, 60);
    instance(matrix, 0, .75f, true);
    instance(matrix + 64, 3, -.75f, false, true);
    assert(!history.finish(true, true) && history.moves.empty() && history.objects.held == 2);
    history.start(4, 60);
    instance(matrix + 128, 0, .75f); // New owner reusing the same geometry.
    assert(!history.finish(true, true) && history.moves.empty());
    history.start(6, 60);
    instance(matrix + 128, 0, .25f);
    assert(!history.finish(true, true) && history.moves.empty());
}

void effectVertices(Mesh &mesh, unsigned index, float x, float y, bool tracer) {
    for (unsigned j = 0; j < 4; ++j) {
        const auto half = tracer ? .25f : .125f;
        assert(immediate::write(mesh, index * 4 + j,
                     {x + (j < 2 ? -half : half), y + (j % 2 ? .125f : -.125f), 0,
                      texture::rgba(128, 128, 128), float(j / 2), float(j % 2)}));
    }
}

void movingEffects(bool tracer) {
    ImmediateFixture f;
    f.ram.resize(0x400000);
    f.memory.ram = f.ram.data();
    f.sprites();
    const unsigned renderer = Base + 8000;
    f.word(0x80330c20, renderer);
    const unsigned params = renderer + 0x58;
    f.word(renderer + 0x18, renderer + 0x50);
    f.word(params + 44, 0x80330b20);
    f.word(params + 52, renderer + 0x90);
    assert(immediate::tracerOwner(f.memory, params) == renderer);
    assert(!immediate::tracerOwner(f.memory, f.streams));
    f.word(params + 44, 0);
    assert(!immediate::tracerOwner(f.memory, params));
    f.word(params + 44, 0x80330b20);
    f.word(params + 52, renderer + 0x94);
    assert(!immediate::tracerOwner(f.memory, params));
    f.word(0x80330c20, 0);
    assert(!immediate::tracerOwner(f.memory, params));

    EffectHistory history;
    Draw d{};
    d.model = immediate::Identity;
    d.motionOwner = renderer;
    d.method = tracer ? immediate::Textured : ParticleVertex;
    d.count = 1;
    Mesh mesh;
    assert(immediate::allocate(mesh, tracer ? 4 : 8, 4, true));
    std::array<unsigned, 2> seeds{23, 45};
    mesh.seeds = seeds;
    auto submit = [&](float x, bool duplicate = false, bool cut = false, float y = 0.f) {
        history.start(false);
        effectVertices(mesh, 0, x, y, tracer);
        if (!tracer)
            effectVertices(mesh, 1, x + .75f, y, false);
        history.record(0, mesh, d);
        if (duplicate)
            history.record(1, mesh, d);
        enhanced::motion::Camera camera{};
        camera.cut = cut;
        return history.finish(camera);
    };
    assert(!submit(-.5f));
    seeds = {45, 67}; // Expired sprite and birth in the same batch.
    d.model[3] = .25f;
    assert(submit(.5f));
    assert((tracer ? history.tracers : history.particles) == 1);
    std::array<uint8_t, 2 * EffectHistory::BytesPerQuad> copy;
    const auto bytes = mesh.vertices * EffectHistory::Stride;
    std::memcpy(copy.data(), mesh.data(), bytes);
    history.blend(history.current.batches[0], copy.data(), .5f);
    float x;
    std::memcpy(&x, copy.data(), 4);
    assert(x == (tracer ? -.375f : .125f));
    assert(!std::memcmp(copy.data() + 12, mesh.data() + 12, 24));
    if (!tracer)
        assert(!std::memcmp(copy.data() + bytes / 2, mesh.data() + bytes / 2, bytes / 2));
    assert(!submit(1, true)); // One previous sample, two candidates.
    assert(!submit(1.5f));    // Two previous samples, one candidate.
    assert(!submit(20));      // Teleport.
    assert(!submit(20.5f, false, true));
    d.birth++;
    assert(!submit(21));
    ++d.layers[0].image.address;
    assert(!submit(21.5f));
    if (tracer) {
        assert(!submit(21));             // Backwards.
        assert(!submit(21.5f, false, false, .5f)); // Unrelated parallel shot.
    }
    d.orthographic = true;
    assert(!submit(22) && history.current.samples.empty());
    d.orthographic = false;
    d.motionOwner = 0;
    assert(!submit(22.5f) && history.current.samples.empty());
}

void effectViews(bool paired) {
    Fixture f;
    auto scene = makeScene({64, 32, paired ? 2u : 1u}, nullptr, Output::Private);
    Mesh mesh = f.build(), smoke, bolt, dense;
    assert(scene && immediate::allocate(smoke, 4, 4, true) && immediate::allocate(bolt, 4, 4, true));
    if (paired)
        assert(immediate::allocate(dense, MaxVertices, 4, true));
    constexpr uint32_t seed = 93;
    smoke.seeds = {&seed, 1};
    Draw background{};
    background.method = 0x801c8554;
    background.depth = 7;
    background.projection = {1, 0, 1, 0, 0, -.1f};
    background.model = immediate::Identity;
    background.model[3] = 8;
    background.model[11] = -1;
    auto d = background;
    d.model[3] = 0;
    d.blend = 1;
    d.count = 1;
    d.layers[0].uv = immediate::Identity;
    d.layers[0].image = {2048, 0, 4, 4, 3, 1, 0, 0};
    d.layers[0].sampler.filter = 2;
    std::fill_n(f.ram.data() + 2048, 32, 255);
    background.count = 1;
    background.layers = d.layers;
    for (unsigned tick : {1, 2}) {
        assert(begin(*scene, tick, 60, true));
        for (unsigned i = 0; i < 8; ++i)
            assert(encode(*scene, mesh, background, f.ram));
        assert(clearDepth(*scene));
        const auto x = tick == 1 ? -.5f : .5f;
        d.method = ParticleVertex;
        d.motionOwner = Base + 7000;
        effectVertices(smoke, 0, x, .5f, false);
        assert(encode(*scene, smoke, d, f.ram));
        if (paired)
            assert(encode(*scene, dense, d, f.ram));
        d.method = immediate::Textured;
        d.motionOwner = Base + 8000;
        effectVertices(bolt, 0, x, -.5f, true);
        assert(encode(*scene, bolt, d, f.ram));
        SceneStats stats{};
        assert(finish(*scene, stats, {}) && stats.views == tick - 1);
        assert(stats.paired == (paired && tick == 2));
        assert(stats.moving == (tick == 1 ? 0u : paired ? 1u : 2u));
    }
    assert(drain(*scene).completed == 2);
    std::array<uint32_t, 64 * 32> pixels;
    assert(copyResolved(*scene, pixels, 1));
    // Fast dense smoke shares the real pose. A general tracer still has
    // its own intermediate positions inside that same paired render pass.
    const auto lit = [&](unsigned x, unsigned y) { return pixels[y * 64 + x] & 0xffffff; };
    assert(lit(paired ? 48 : 32, 8) && !lit(16, 8));
    assert(lit(32, 24) && !lit(16, 24) && !lit(48, 24));
    assert(copyResolved(*scene, pixels));
    assert(lit(48, 8) && !lit(32, 8) && lit(48, 24) && !lit(32, 24));
}

void fogParticleChannels(Fixture &f, Mesh &mesh, Draw fog, unsigned side, std::vector<uint32_t> &pixels) {
    SceneStats stats{};
    // A passing alpha test routes the same quad through the general
    // material. Compare RGBA at 1x so discard cannot affect MSAA
    // coverage. Exercise transformed UVs and both fog calculations.
    auto fogScene = makeScene({side, side, 1});
    std::vector<uint32_t> reference(pixels.size());
    fog.fog = true;
    fog.fogRGBA = 0x204060ff;
    fog.fogStart = -.25f;
    fog.fogEnd = 2;
    fog.layers[0].uv[3] = -.125f;
    fog.alphaFunc = 7;
    for (float z : {0.f, -.01f}) {
        fog.projection[4] = z;
        fog.testAlpha = true;
        assert(fogScene && begin(*fogScene) && encode(*fogScene, mesh, fog, f.ram));
        assert(finish(*fogScene, stats, reference));
        fog.testAlpha = false;
        assert(begin(*fogScene) && encode(*fogScene, mesh, fog, f.ram));
        assert(finish(*fogScene, stats, pixels) && pixels == reference);
        assert(pixels.front() != pixels.back());
    }
}

void flatFogComparison() {
    Fixture f;
    Mesh mesh;
    auto d = sparkQuads(f, mesh, 65, 33, 16);
    d.layers[0].sampler.filter = 2;
    d.fog = true;
    d.fogStart = -15;
    d.fogEnd = 50;
    d.fogRGBA = 0x204060ff;
    std::vector<uint32_t> pixels(65 * 33);
    for (unsigned samples : {1u, 2u, 4u}) {
        auto scene = makeScene({65, 33, samples}, nullptr, Output::CompareRGB);
        assert(scene);
        for (unsigned blend : {1u, 2u}) {
            d.blend = blend;
            for (auto alpha : {0u, 1u, 3u, 128u, 255u}) {
                for (unsigned j = 0; j < mesh.vertices; ++j) {
                    auto color = texture::rgba(112, 126, 131, alpha);
                    std::memcpy(mesh.storage.get() + j * mesh.src.format.stride() + 24, &color, 4);
                }
                SceneStats stats;
                assert(begin(*scene) && encode(*scene, mesh, d, f.ram));
                assert(finish(*scene, stats, pixels));
                assert(stats.flatFogQuads == 16 && stats.replayDraws && !stats.changedRGB);
            }
        }
        // One nonuniform corner must route the whole batch through the
        // original fog pipeline. No clipping a quad by a single vertex.
        mesh.storage.get()[27] = 0;
        SceneStats stats;
        assert(begin(*scene) && encode(*scene, mesh, d, f.ram));
        assert(finish(*scene, stats, pixels) && !stats.flatFogQuads);
    }
}

// Build overlapping, rotated sheets in front of the camera. A thin
// diagonal and a screen-filling cloud have very different fill costs.
void particleOverdraw(bool fullSize, bool fog) {
    Fixture f;
    Mesh mesh;
    constexpr unsigned layers = 48;
    const unsigned width = fullSize ? 2560 : 129, height = fullSize ? 1792 : 81;
    auto d = sparkQuads(f, mesh, width, height, layers);
    d.fog = fog;
    d.fogStart = fog ? -15 : 0;
    d.fogEnd = fog ? 50 : 0;
    d.fogRGBA = 0x507496ff;
    d.layers[0].sampler.filter = 2;
    for (unsigned i = 0; i < 64; ++i)
        f.ram[3072 + i] = (i * 37) % 223;
    for (unsigned i = 0; i < layers; ++i) {
        const float angle = i * .28f;
        const float x = std::cos(angle), y = std::sin(angle);
        const auto tint = texture::rgba(135, 127, 119, i % 13);
        for (unsigned j = 0; j < 4; ++j) {
            const float u = j % 2, v = j / 2;
            const float a = 2 * u - 1, b = 2 * v - 1;
            assert(immediate::write(mesh, i * 4 + j,
                {a * x - b * y, a * y + b * x, .02f * a, tint, 1.f - u, v}));
        }
    }
    std::vector<uint32_t> pixels(width * height);
    for (unsigned samples : {1u, 2u, 4u}) {
        auto scene = makeScene({width, height, samples}, nullptr, Output::CompareRGB);
        for (unsigned blend : {1u, 2u}) {
            d.blend = blend;
            for (float projection : {0.f, -.01f}) {
                d.projection[4] = projection;
                SceneStats stats;
                assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
                assert(finish(*scene, stats, pixels));
                assert(pixels[(height / 2) * width + width / 2] & 0xffffff);
                // Timings vary across hardware. Gate on RGB and report
                // GPU cost independently, with no display or game input.
                if (fullSize && std::getenv("RISING_SUN_STRESS_4X"))
                    std::fprintf(stderr, "overdraw %ux%u layers=%u msaa=%u blend=%u fog=%d projection=%.2f "
                                "optimized_us=%u reference_us=%u changed_rgb=%u\n",
                                width, height, layers, samples, blend, int(fog), projection,
                                stats.optimizedUs, stats.generalUs, stats.changedRGB);
                assert((fog ? stats.flatFogQuads : stats.fastQuads) == layers &&
                       stats.replayDraws && !stats.changedRGB);
            }
        }
    }
}

// Fixed GPU intervals exercise the real decision path without depending
// on the test device's speed, display timestamps or any game assets.
void loadRecovery() {
    for (unsigned rate : {60u, 90u, 120u}) {
        ViewHistory history;
        unsigned tick = 0;
        auto frame = [&](unsigned us, bool shared = false) {
            history.start(++tick, rate);
            history.timing(us, 0);
            history.moves.emplace_back();
            history.history.accepted = history.history.attempted = 8;
            return history.finish(true, false, shared);
        };
        assert(!frame(6000));
        assert(frame(6000) == enhanced::motion::extraViews(rate));
        for (unsigned peak : {34000u, 75000u, 160000u}) {
            for (int i = 0; i < 8; ++i)
                assert(!frame(peak));
            // A couple of fast completions between heavy ones must
            // not bring the extra frames back too early.
            assert(!frame(6000) && !frame(6000) && !frame(peak));
            for (int i = 0; i < 3; ++i)
                assert(!frame(6000));
            assert(frame(6000) == enhanced::motion::extraViews(rate));
        }
        assert(!frame(90000));
        for (int i = 0; i < 4; ++i)
            assert(!frame(21000, true));
        assert(!frame(18000, true));
        assert(!frame(18000, true));
        assert(!frame(18000, true));
        assert(frame(18000, true) == unsigned(rate == 60));
        if (rate == 60) {
            history.timing(34000, 1, true);
            for (int i = 0; i < 6; ++i)
                assert(!frame(6000, true));
        } else {
            for (int i = 0; i < 4; ++i)
                frame(6000);
        }
        assert(frame(6000) == enhanced::motion::extraViews(rate));
        history.start(tick + 20, rate);
        assert(!history.singles.front());
    }
}

void stress() {
    flatFogComparison();
    // Unfogged bursts compare the fast interior bound to the general
    // material's explicit MSAA offsets. Small grids can miss single
    // pixel differences around the diagonals of large rotated sheets.
    for (bool fog : {true, false}) {
        particleOverdraw(false, fog);
        particleOverdraw(true, fog);
    }
    loadRecovery();
}

void fogBudget() {
    // At Guadalcanal's mounted gun the fogged batches contain a few
    // hundred quads and a single scene can cost more than 15 ms.
    ViewHistory smoke;
    smoke.start(1, 60);
    smoke.fogQuads = 500;
    smoke.timing(30000, 1);
    assert(!smoke.shareFog());
    smoke.timing(17114, 0);
    assert(smoke.shareFog());
    smoke.start(2, 60);
    assert(!smoke.shareFog() && !smoke.fogQuads);
    smoke.fogQuads = 255;
    assert(!smoke.shareFog());
    ++smoke.fogQuads;
    assert(smoke.shareFog());
    smoke.timing(19200, 1, true);
    assert(smoke.shareFog());
    smoke.timing(14900, 1, true);
    assert(!smoke.shareFog() && smoke.independentUs() == 14900 && smoke.costUs == 17114);
    smoke.start(3, 120);
    smoke.fogQuads = 500;
    assert(!smoke.shareFog());
}

// Two strips share a palette. Four vertices per strip use the two
// fast-turning slots. The rest move with the body, rifle and helmet.
void boundedSkinMotion() {
    enum Case {
        Walk, Idle, Pan, Distant, Wide, FastBody, LargeTurn, TooMany, Mirror, Collapse, Invalid,
        UnknownCamera, Cut, Restore, Skip, Owner, Missing, Swap, Lens, Reused, Remapped, Teleport,
        RifleJump, RifleTurn, Dropped, NoBounds
    };
    auto run = [](Case fault, unsigned hz = 60u) {
        Fixture f;
        auto gear = f.build();
        auto src = f.source();
        src.format.skinned = true;
        src.bases[2] = src.bases[0];
        src.size = 544;
        std::fill_n(f.ram.begin() + f.list, src.size, 0);
        f.ram[f.list] = 0x98;
        f.ram[f.list + 2] = 128;
        for (unsigned i = 0; i < 128; ++i) {
            auto p = f.ram.data() + f.list + 3 + i * 4;
            p[0] = i < (fault == TooMany ? 5u : 4u) ? 3 * (1 + i % 2) : 0;
            p[1] = i < 2 ? 0 : 1;
        }
        // In model space the joint turns around (1,0,0). Keep one point
        // at the pivot. A distant second point must still veto the turn.
        f.word(Base + 512, 0x04000000);
        f.word(Base + 516, fault == Distant ? 0x00000800 : 0x00000450);
        f.word(Base + 520, 0);
        auto mesh = Mesh::build(src, f.ram);
        assert(mesh.slots == 3 && mesh.vertices == 128);
        SkinBounds boxes(mesh);
        assert(boxes.signature && boxes.slots[2].count == 2 && boxes.slots[1].low[0] == 1);
        ViewHistory view;
        const float travel = fault == Idle ? 0 : fault == FastBody ? .6f : .125f;
        const float camera = fault == Pan ? 1.5f : fault == Cut ? 10 : 0;
        auto frame = [&](bool next) {
            view.start(next ? (fault == Restore ? 1 : fault == Skip ? 3 : 2) : 1, hz);
            auto eye = immediate::Identity;
            if (next)
                eye[3] = camera;
            if (fault != UnknownCamera)
                view.history.camera.observe(std::bit_cast<enhanced::motion::Pose>(eye));
            Draw d{};
            d.method = 0x801d75d0;
            d.motionOwner = Base + (next && fault == Owner ? 8192 : 4096);
            d.model = eye;
            d.model[3] += next ? travel : 0;
            if (next && fault == Lens)
                d.projection[0] = 2;
            Skeleton actor{};
            actor.rows[0] = actor.rows[1] = actor.rows[2] = d.model;
            if (next) {
                auto &joint = actor.rows[1];
                // cos = .6 gives squared basis change 1.6. Compensating
                // translation means the vertices actually travel very little.
                joint[0] = joint[5] = fault == LargeTurn ? 0 : .6f;
                joint[4] = fault == LargeTurn ? 1 : .8f;
                joint[1] = -joint[4];
                joint[3] += 1 - joint[0];
                joint[7] = -joint[4];
                if (fault == Wide)
                    joint[7] += .28f;
                if (fault == Invalid)
                    joint[0] = NAN;
                if (fault == Mirror)
                    actor.rows[0][10] = -.01f;
                if (fault == Teleport)
                    actor.rows[0][3] += 10;
                actor.rows[2] = joint;
            }
            // Even a different slot below the old turn limit can reverse
            // orientation, or fold at a midpoint with proper endpoints.
            if (fault == Mirror && !next)
                actor.rows[0][10] = .5f;
            if (fault == Collapse) {
                actor.rows[0][0] = actor.rows[0][5] = next ? -.35f : .35f;
                actor.rows[0][10] = 1.1f;
                assert(ObjectHistory::oriented(actor.rows[0], actor.rows[0]));
            }
            if (next && (fault == Reused || fault == Remapped)) {
                if (fault == Reused)
                    f.word(Base + 516, 0x00000460);
                else
                    f.ram[f.list + 3] = 6;
                mesh = Mesh::build(src, f.ram);
                boxes = SkinBounds(mesh);
            }
            for (unsigned j = 0; j < (next && fault == Missing ? 1u : 2u); ++j) {
                mesh.src.address = 4096 + 64 * (next && fault == Swap ? 1-j : j);
                view.record(j, mesh, d, &actor, f.ram, 0, fault == NoBounds ? nullptr : &boxes);
            }
            d.method = 0x801c8554;
            d.attachment = true;
            for (unsigned j = 0; j < (next && fault == Dropped ? 1u : 2u); ++j) {
                gear.src.address = 8192 + 64 * j;
                if (next && fault == RifleJump)
                    d.model[7] = 9;
                if (next && fault == RifleTurn)
                    d.model = actor.rows[1];
                view.record(2 + j, gear, d, nullptr, f.ram);
            }
            return view.finish(true, true);
        };
        assert(!frame(false));
        auto extra = frame(true);
        if (fault != Walk && fault != Idle && fault != Pan) {
            assert(!extra && view.moves.empty() && !view.objects.actors);
            return;
        }
        assert(extra == enhanced::motion::extraViews(hz) && view.objects.actors == 1);
        assert(view.moves.size() == (fault == Idle ? 4 : 8));
        for (auto &move : view.moves) {
            assert(move.previous == immediate::Identity);
            const auto &samples = view.objects.prior.samples;
            const auto sample = std::find_if(samples.begin(), samples.end(), [&](const auto &s) {
                return s.draw == move.draw && s.slot == move.slot;
            });
            assert(sample != samples.end());
            assert((move.slot == ViewHistory::Model) == (move.draw >= 2));
            for (unsigned i = 0; i < extra; ++i) {
                const auto t = enhanced::motion::phase(i, extra);
                const auto mid = ViewHistory::at(move.previous, sample->pose, t);
                // The rotating pivot tracks the body's movement at every
                // phase. Neither a held limb nor a frozen weapon can pass.
                assert(std::abs(mid[0] + mid[3] - (1 + t*(travel + camera))) < 1e-5f);
                assert(std::abs(mid[4] + mid[7]) < 1e-5f);
            }
        }
    };
    for (auto hz : {60, 90, 120})
        run(Walk, hz);
    for (auto c : {Idle, Pan, Distant, Wide, FastBody, LargeTurn, TooMany, Mirror, Collapse, Invalid,
                   UnknownCamera, Cut, Restore, Skip, Owner, Missing, Swap, Lens, Reused, Remapped, Teleport,
                   RifleJump, RifleTurn, Dropped, NoBounds})
        run(c);
}

void rigidAttachmentOwner() {
    Fixture f;
    f.ram.resize(16384);
    f.memory.ram = f.ram.data();
    constexpr unsigned model = Base + 1600, caller = model + 128, bin = caller + 48;
    constexpr unsigned command = Base + 2048, mesh = Base + 2304, weapon = Base + 2560;
    constexpr unsigned soldier = Base + 4096, other = Base + 8192;
    constexpr unsigned helmet = soldier + 0xba0, rifle = other + 0xba0 + 7 * 0x70;
    f.word(f.sp, model);
    f.word(model + 4, 0x801da440);
    f.word(model, caller);
    f.word(caller + 4, 0x8019f650);
    f.word(caller, bin);
    f.word(bin + 4, 0x8012ee84);
    f.word(command + 76, mesh);
    f.word(command + 80, 3);
    f.word(command + 84, soldier);
    f.word(command + 92, 0x8019f52c);
    f.word(helmet, mesh);
    f.word(helmet + 0x58, 1);
    f.word(helmet + 0x5c, 1);
    Draw d{};
    modelIdentity(f.memory, f.sp, command, d);
    assert(d.attachment && d.motionOwner == soldier);

    // The same sorted queue entry can now belong to a different soldier.
    f.word(model + 4, 0x801da3c8);
    f.word(command + 80, 4);
    f.word(command + 84, other);
    f.word(command + 88, 1);
    f.word(rifle, weapon);
    f.word(rifle + 0x58, 1);
    f.word(weapon + 0x4c, mesh);
    modelIdentity(f.memory, f.sp, command, d);
    assert(d.attachment && d.motionOwner == other);

    // A rigid weapon still uses its model matrix. A discontinuity in
    // that matrix must also hold the soldier's entire skin palette.
    ViewHistory poses;
    auto body = f.build(), equipment = f.build();
    body.slots = 7;
    auto sample = [&](unsigned tick, float x, float gun) {
        poses.start(tick, 60);
        Draw uniform{};
        uniform.method = 0x801d75d0;
        uniform.motionOwner = other;
        Skeleton actor{};
        for (unsigned i = 0; i < body.slots; ++i) {
            actor.rows[i] = immediate::Identity;
            actor.rows[i][3] = x;
        }
        poses.record(0, body, uniform, &actor, f.ram);
        d.method = 0x801c8554;
        d.model = immediate::Identity;
        d.model[3] = gun;
        poses.record(1, equipment, d, nullptr, f.ram);
        return poses.finish(true, true);
    };
    assert(!sample(1, 0, .3f));
    assert(sample(2, .1f, .4f) == 1 && poses.objects.actors == 1 && poses.objects.rigid == 0);
    assert(poses.moves.size() == 8 && poses.moves.back().slot == ViewHistory::Model &&
           poses.moves.back().previous[3] == .3f);
    assert(!sample(3, .2f, 9) && poses.moves.empty() && poses.objects.held == 1);

    // A lighting node alone (e.g. a spent shell) is not an attachment.
    auto reject = [&](unsigned address, unsigned value) {
        const auto saved = f.memory.word(address);
        f.word(address, value);
        modelIdentity(f.memory, f.sp, command, d);
        assert(!d.attachment && d.motionOwner == command);
        f.word(address, saved);
    };
    for (unsigned address : {model, caller, caller + 4, bin + 4, command + 76, command + 80,
                             command + 84, command + 92, rifle + 0x58, weapon + 0x4c})
        reject(address, 0);
    reject(command + 88, 2);
    reject(command + 84, 0x817ffffc);
    reject(rifle, 0x817ffffc);
    reject(rifle + 0x5c, 1);
    modelIdentity(f.memory, f.sp, 0x817fffc0, d);
    assert(!d.attachment && d.motionOwner == 0x817fffc0);
    modelIdentity({}, f.sp, command, d);
    assert(!d.attachment && !d.motionOwner);
}

// DrawMesh keeps one scene node in r31 across all strips and passes the
// same palette storage and transform through consecutive actors.
void sharedActorPalette() {
    rigidAttachmentOwner();
    Fixture f;
    constexpr auto model = Base + 1600, character = model + 128, mesh = character + 16;
    constexpr auto a = Base + 2048, b = Base + 2560, transform = Base + 3008;
    f.word(f.sp, model);
    f.word(model, character);
    f.word(model + 4, 0x801da440);
    f.word(character, mesh);
    f.word(character + 4, 0x80081cd8);
    f.word(character + 12, a);
    f.word(mesh + 4, 0x800a3d64);
    assert(actorOwner(f.memory, f.sp) == a);
    for (const unsigned address : {model, model + 4, character, character + 4, character + 12, mesh + 4}) {
        auto before = f.memory.word(address);
        f.word(address, 0);
        assert(!actorOwner(f.memory, f.sp));
        f.word(address, before);
    }
    f.word(f.sp, 0x817fffe0);
    assert(!actorOwner(f.memory, f.sp) && !actorOwner({}, f.sp));
    f.word(f.sp, model);
    f.word(model + 4, 0x801da3c8);
    auto skin = f.build();
    skin.slots = 2;
    ViewHistory poses;
    auto draw = [&](unsigned node, unsigned first, float x, bool jump = false) {
        f.word(character + 12, node);
        Draw d{};
        d.method = 0x801d75d0;
        assert(modelOwner(f.memory, f.sp, transform) == transform);
        d.motionOwner = actorOwner(f.memory, f.sp);
        assert(d.motionOwner == node);
        for (unsigned i = 0; i < 4; ++i) {
            skin.src.address = 1024 + i * 32;
            Skeleton actor{};
            actor.rows[0] = actor.rows[1] = immediate::Identity;
            actor.rows[0][3] = actor.rows[1][3] = x;
            if (jump && i == 3)
                actor.rows[1][7] = 10;
            poses.record(first + i, skin, d, &actor, f.ram);
        }
    };
    poses.start(10, 60);
    draw(a, 0, -.3f);
    draw(b, 4, .3f);
    assert(!poses.finish(true, true));
    poses.start(11, 60);
    draw(b, 0, -.2f, true);
    draw(a, 4, .2f);
    draw(0, 8, -.1f);
    assert(poses.finish(true, true) == 1 && poses.objects.held == 1);
    assert(poses.moves.size() == 8 && poses.objects.actors == 1);
    for (const auto &move : poses.moves)
        assert(move.draw >= 4 && move.draw < 8 && move.previous[3] == -.3f);
    poses.start(12, 60);
    draw(a, 0, .3f);
    draw(b, 4, -.1f);
    assert(poses.finish(true, true) && poses.objects.held == 1);
    poses.start(13, 60);
    draw(b, 0, .1f);
    draw(a, 4, .1f);
    assert(poses.finish(true, true) && poses.objects.actors == 2 && poses.moves.size() == 16);
    for (const auto &move : poses.moves)
        assert(move.previous[3] == (move.draw < 4 ? -.1f : .3f));
}

// Compare actual resolved Metal pixels after releasing a guest actor,
// reusing its texture and moving the camera. A later eviction must leave
// no trace of the frozen mesh, even with the same address still loaded.
void frozenBodies() {
    namespace ff = fallen_fixture;
    namespace player = enhanced::layout::player;
    ff::Fixture world;
    auto ram = world.m;
    ram.putWord(player::PlayerCount, 1);
    ram.putWord(player::Scene + offsetof(player::ScenePrefix, players), Base + 0x100000);
    ram.putWord(0x802d2a4c, Base + 0x110000);
    ram.putWord(Base + 0x110000 + offsetof(guest::Viewport, active), 1);
    for (unsigned i = 0; i < 3; ++i)
        ram.put(guest::GlobalView + guest::viewCell(i, i), 1);
    Fixture f;
    auto src = f.source();
    src.format.skinned = true;
    src.bases[2] = src.bases[0];
    for (unsigned first = 0; first < 2; ++first) {
        for (unsigned i = 0; i < 3; ++i) {
            auto v = f.ram.data() + f.list + 15 * first + 3 + 4 * i;
            v[1] = v[0];
            v[0] = 3;
        }
    }
    f.word(Base + 2080, 0xffff0000);
    std::copy(f.ram.begin(), f.ram.end(), world.ram.begin());
    auto mesh = Mesh::build(src, world.ram);
    assert(mesh.slots == 2);
    auto device = MTLCreateSystemDefaultDevice();
    auto queue = [device newCommandQueue];
    auto scene = prepareDisplay({32, 32, 1});
    assert(scene && attachQueue(*scene, (__bridge void *)queue));
    Draw d{};
    d.method = 0x801d75d0;
    d.depth = 3;
    d.writeDepth = true;
    d.count = 1;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.layers[0].image = {2048, 2080, 4, 4, 8, 1, 1, 1};
    d.layers[0].sampler.filter = 2;
    const auto frame = [&](unsigned tick, bool original, unsigned expected = 0) {
        bodyFrame(*scene, ram, tick);
        assert(begin(*scene, tick));
        Skeleton actor{};
        actor.ambient = {255, 0, 0};
        actor.rows[0] = actor.rows[1] = immediate::Identity;
        actor.rows[1][11] = -1;
        actor.rows[1][3] = original ? .5f : -4.f;
        d.motionOwner = original ? ff::Actor : 0;
        assert(encode(*scene, mesh, d, world.ram, &actor));
        if (original) {
            // Two strips with different joints and a third with a different
            // material. Only the first two can share a frozen draw.
            actor.rows[1][3] = -.5f;
            assert(encode(*scene, mesh, d, world.ram, &actor));
            actor.rows[1][3] = 0;
            actor.ambient = {80, 0, 0, 0};
            assert(encode(*scene, mesh, d, world.ram, &actor));
        }
        SceneStats stats{};
        assert(finish(*scene, stats, {}));
        assert(stats.frozenDraws == 2 * expected);
        drain(*scene);
        std::array<uint32_t, 1024> pixels{};
        assert(copyResolved(*scene, pixels, 0));
        return pixels;
    };
    const auto prior = frame(1, true);
    assert(prior[16 * 32 + 24] == texture::rgba(255, 0, 0));
    assert(prior[16 * 32 + 8] == texture::rgba(255, 0, 0));
    world.death();
    for (unsigned tick = 2; tick <= 11; ++tick)
        assert(frame(tick, true) == prior);
    assert(frame(11, true) == prior);
    bodyEvent(*scene, BodyRemove, 0x800a55f0, ff::Actor);
    auto blank = frame(12, false);
    assert(blank != prior);
    bodyEvent(*scene, BodyUnlink, 0, ff::Actor);
    ram.putWord(ff::Record + 8, 0);
    ram.putWord(Base + 2080, 0xff00ff00);
    assert(frame(13, false, 1) == prior);
    std::shared_ptr<Remains> paused;
    swapBodies(*scene, paused);
    scene = prepareDisplay({32, 32, 1});
    assert(paused && scene && attachQueue(*scene, (__bridge void *)queue));
    swapBodies(*scene, paused);
    assert(!paused && frame(13, false, 1) == prior);
    assert(frame(14, false, 1) == prior);
    ram.put(guest::GlobalView + guest::viewCell(0, 3), -.5f);
    const auto moved = frame(15, false, 1);
    assert(moved[16 * 32 + 16] == texture::rgba(255, 0, 0) && moved[16 * 32 + 24] == 0);
    bodyEvent(*scene, BodyVolume, 0x800c571c, ff::Area);
    assert(frame(16, false) == blank);

    // Reuse one pool slot for distinct deaths. Two groups on opposite
    // sides of the camera test that all 32 survive the 16-copy draw cap.
    const auto pan = [&](float x) { ram.put(guest::GlobalView + guest::viewCell(0, 3), x); };
    unsigned tick = 16;
    const auto casualty = [&](float x, unsigned before, unsigned after, float camera, unsigned frames = 9) {
        pan(0);
        ram.putWord(ff::Record + 8, 100 + tick);
        ram.putWord(ff::AI + 0x618, 0);
        ram.put(ff::AI + 0x730, 8);
        ram.put(ff::Actor + 0x100, x);
        frame(++tick, true, before);
        world.death();
        for (unsigned j = 0; j < frames; ++j)
            frame(++tick, true, before);
        bodyEvent(*scene, BodyRemove, 0x800a55f0, ff::Actor);
        bodyEvent(*scene, BodyUnlink, 0, ff::Actor);
        ram.putWord(ff::Record + 8, 0);
        pan(camera);
        frame(++tick, false, after);
    };
    for (unsigned i = 0; i < 32; ++i)
        casualty(i < 16 ? -.25f : .25f, std::min(i, 16u), std::min(i + 1, 16u), 0);
    // More rejected handoffs than the tracker has spare slots. They must
    // release their keys and leave the two existing groups intact.
    for (unsigned i = 0; i < 33; ++i)
        casualty(-.25f, 16, 16, 0);
    pan(6);
    frame(++tick, false, 16);
    pan(-6);
    frame(++tick, false, 16);
    // A single pose at unlink cannot displace even an off-screen body.
    casualty(-.25f, 16, 16, 6, 7);
    pan(-6);
    frame(++tick, false, 16);
    // The camera changes after capture. Only the group at positive X
    // is now outside the conservative projection bounds.
    casualty(-.25f, 16, 16, 6);
    pan(-6);
    frame(++tick, false, 15);
    bodyEvent(*scene, BodyVolume, 0x800c571c, ff::Area);
    pan(0);
    assert(frame(++tick, false) == blank);
}

// The same moving strip for the fixed-size and adaptive resolve tests.
struct ViewStrip : Fixture {
    Mesh mesh;
    Draw d{};
    ViewStrip() : Fixture({3, true}) {
        std::fill_n(ram.begin() + list, 64, 0);
        ram[list] = 0x98;
        ram[list + 2] = 4;
        for (unsigned i = 0; i < 4; ++i)
            ram[list + 3 + i * 2] = i;
        mesh = build();
        assert(mesh.storage && mesh.vertices == 4);
        d.method = immediate::MshColor;
        d.depth = 7;
        d.projection = {1, 0, 1, 0, 0, -.1f};
        d.model = immediate::Identity;
        d.model[0] = .0625f;
        d.model[11] = -1;
    }
};

// Pause can put a second EndFrame ahead of the first GXCopyDisp.
// Check both real images, including a batch straddling the slot wrap.
void delayedCopies(unsigned samples) {
    auto device = MTLCreateSystemDefaultDevice();
    auto queue = [device newCommandQueue];
    auto scene = prepareDisplay({64, 32, samples});
    assert(scene && attachQueue(*scene, (__bridge void *)queue));
    ViewStrip strip;
    Cache::Stream stream;
    stream.direct = true;
    std::array<uint32_t, 64 * 32> pixels{};
    auto buffer = [device newBufferWithLength:sizeof(pixels) options:MTLResourceStorageModeShared];
    for (unsigned batch : {2u, 3u}) {
        for (unsigned i = 0; i < batch; ++i) {
            assert(begin(*scene, i + 1, i < 2 ? 60 : 0, true));
            strip.d.model[3] = -.75f + .75f * i;
            for (unsigned j = 0; j < 8; ++j)
                assert(encode(*scene, strip.mesh, strip.d, strip.ram));
            stream.submit(*scene);
            assert(!stream.failures);
        }
        bool reused = false;
        id<MTLTexture> spare = nil;
        for (unsigned i = 0; i < batch; ++i) {
            // The overlapping-address fallback supplies its own spare.
            auto image = (__bridge id<MTLTexture>)(spare ? exchangeOutput(*scene, (__bridge void *)spare) :
                                                   rotateOutput(*scene, reused));
            assert(image && bool(intermediate(*scene, 0)) == (i == 1));
            ++stream.outputs;
            auto cmd = [queue commandBuffer];
            auto blit = [cmd blitCommandEncoder];
            [blit copyFromTexture:image sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(64, 32, 1) toBuffer:buffer destinationOffset:0
                       destinationBytesPerRow:256 destinationBytesPerImage:sizeof(pixels)];
            [blit endEncoding];
            [cmd commit];
            [cmd waitUntilCompleted];
            assert(cmd.status == MTLCommandBufferStatusCompleted);
            std::memcpy(pixels.data(), buffer.contents, sizeof(pixels));
            for (unsigned j = 0; j < 3; ++j)
                assert(bool(pixels[16 * 64 + 8 + 24 * j]) == (i == j));
            if (i == batch - 1)
                assert(recycleOutput(*scene, (__bridge void *)image));
            else
                spare = image;
        }
        assert(!rotateOutput(*scene, reused));
    }
    auto gpu = drain(*scene);
    assert(gpu.completed == 5 && gpu.published == 5 && !gpu.failed);
}

int testFittedViews() {
    auto device = MTLCreateSystemDefaultDevice();
    if (![device supportsFamily:MTLGPUFamilyApple1])
        return 77;
    for (unsigned samples : {1, 2, 4}) {
        if (![device supportsTextureSampleCount:samples])
            continue;
        ViewStrip f;
        fittedViews(f.mesh, f.d, f.ram, samples);
    }
    return 0;
}
