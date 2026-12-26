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
