// SPDX-License-Identifier: GPL-3.0-or-later
#import <Metal/Metal.h>
#include "EaglParticles.hpp"
#include "Gather.hpp"
#include "EaglMotion.hpp"
#include "EaglLive.hpp"
#include "EaglTexture.hpp"
#include "FreshLook.hpp"
#include "FallenFixture.hpp"
#include <cassert>
#include <vector>

namespace enhanced::eagl {
void samplingPolicy();
void queuePolicy(Mesh &mesh, Draw draw, Bytes ram);
void fittedViews(Mesh &mesh, Draw draw, Bytes ram, unsigned samples);
}

namespace transport_tests {
void deferredSave();
void videoSelection();
void scanoutRanges();
void fifoWindow();
void liveDimensions();
void testLivePreparation();
void liveSequence();
} // namespace transport_tests

using namespace enhanced::eagl;
namespace {
// A synthetic PCodeData, parameter table and two three-vertex strips.
struct Fixture {
    std::vector<uint8_t> ram = std::vector<uint8_t>(4096);
    enhanced::play::Memory memory{ram.data()};
    static constexpr unsigned sp = Base + 32, p = sp + 8, params = Base + 256;
    static constexpr unsigned list = 1024;
    Format format;
    void word(unsigned addr, uint32_t v) {
        v = __builtin_bswap32(v);
        std::memcpy(ram.data() + (addr - Base), &v, 4);
    }
    explicit Fixture(Format f = {4, true}) : format(f) {
        word(p, params);
        word(p + 12, 3);
        word(p + 40, Base + list);
        word(p + 44, 64);
        constexpr Streams offsets{120, 124, 136, 144, 148, 152};
        constexpr Streams slots{4, 6, 5, 7, 8, 9};
        for (unsigned i = 0; i < f.fields; ++i) {
            word(p + offsets[i], 1);
            word(params + slots[i] * 8 + 4, Base + 512 + i * 64);
        }
        const uint8_t positions[]{0xff,0, 0xff,0, 0,0,  1,0, 0xff,0, 0,0,
                                  0xff,0, 1,0, 0,0,     1,0, 1,0, 0,0};
        std::memcpy(ram.data() + 512, positions, sizeof(positions));
        word(Base + 576, 0xc020407f);
        word(Base + 640, 0x12345678);
        for (unsigned i = 3; i < f.fields; ++i)
            word(Base + 512 + i * 64, 0xfe000400 + (i - 3) * 1024);
        unsigned n = list;
        for (unsigned first = 0; first < 2; ++first) {
            ram[n] = 0x98;
            ram[n + 2] = 3;
            n += 3;
            for (unsigned i = 0; i < 3; ++i, n += f.fields)
                ram[n] = first + i;
        }
    }
    Source source() { return read(memory, sp, format); }
    Mesh build() { return Mesh::build(source(), ram); }
};

float component(const Mesh &m, unsigned vertex, unsigned offset) {
    float v;
    std::memcpy(&v, m.data() + vertex * m.src.format.stride() + offset, sizeof(v));
    return v;
}

void conversion() {
    assert(method(0x801b7e68).fields == 4 && !method(0x801b7e68).signedPosition);
    assert(method(0x801cbe5c).fields == 5 && method(0x801cbe5c).signedPosition);
    assert(method(0x801bef64).fields == 6 && !method(0x801b7e6c).fields);
    for (unsigned pc : {0x801cfab4u, 0x801d1340u, RigidFade1, RigidEnvironment})
        assert(method(pc) == method(0x801c8554));
    assert((method(0x801ce110) == Format{6, true}));
    assert(method(RigidFade2) == method(0x801cbe5c));
    assert(method(WorldEnvironment) == method(0x801b7e68));
    assert(method(WorldTwoUV) == method(0x801bceac));
    for (auto f : {method(0x801c8554), method(0x801b98a8), method(0x801bef64),
                   method(0x801ce110)}) {
        Fixture fixture(f);
        auto m = fixture.build();
        assert(m.storage && m.matches(fixture.ram));
        assert(m.runs == 2 && m.vertices == 6 && m.strips[0].count == 3 && m.strips[1].count == 3);
        assert(m.cycles() == 72 + 12 + 6 * (64 - 6 - 6 * f.fields));
        assert(component(m, 0, 0) == (f.signedPosition ? -1 : 255));
        assert(component(m, 1, 0) == 1 && component(m, 5, 4) == 1);
        assert(component(m, 0, 12) == -1 && component(m, 0, 16) == .5f && component(m, 0, 20) == 1);
        assert(!std::memcmp(m.data() + 24, "\x12\x34\x56\x78", 4));
        for (unsigned i = 3; i < f.fields; ++i) {
            assert(component(m, 0, 28 + (i - 3) * 8) == -.5f);
            assert(component(m, 1, 32 + (i - 3) * 8) == float(i - 2));
        }
        assert(m.strips[0].positions[2][3] == 1);
        assert(m.strips[1].positions[0][0] == 1 && m.strips[1].normal[3] == 127 / 64.f);
    }
}

void reject() {
    Fixture f;
    for (unsigned offset : {120, 124, 136, 144}) {
        f.word(f.p + offset, 2);
        assert(!f.source().size);
        f.word(f.p + offset, 1);
    }
    assert(!read(f.memory, 0xfffffffc, f.format).size);
    assert(!read(f.memory, f.sp, {}).size);
    f.word(f.p + 188, 1);
    assert(!f.source().size);
    f.word(f.p + 188, 0);
    auto src = f.source();
    for (auto [at, value] : {std::pair{0, 0x90}, {1, 1}, {2, 2}, {3, 0xff}, {15, 0}, {63, 1}}) {
        const auto old = std::exchange(f.ram[f.list + at], value);
        assert(!f.build().storage);
        f.ram[f.list + at] = old;
    }
    for (auto size : {0u, 1u, 2u, 14u, 17u, 29u, MaxList + 1, UINT32_MAX}) {
        auto bad = src;
        bad.size = size;
        assert(!Mesh::build(bad, f.ram).storage);
    }
    for (unsigned i = 0; i < src.format.fields; ++i) {
        auto bad = src;
        bad.bases[i] = UINT32_MAX;
        assert(!Mesh::build(bad, f.ram).storage);
    }
    f.word(f.p + 44, 0xffffffe0);
    assert(!f.source().size);
}

void mixed() {
    // Check every 8/16-bit combination with a valid 0x00ff position and
    // a distinct high byte in every other wide index.
    for (unsigned mask = 1; mask < 64; ++mask) {
        Fixture f({6, true});
        f.ram.resize(32768);
        f.memory.ram = f.ram.data();
        constexpr Streams offsets{120, 124, 136, 144, 148, 152};
        constexpr Streams slots{4, 6, 5, 7, 8, 9};
        for (unsigned i = 0; i < 6; ++i) {
            f.word(f.p + offsets[i], !(mask & (1 << i)));
            f.word(f.params + slots[i] * 8 + 4, Base + 4096 + i * 4096);
        }
        const auto src = f.source();
        assert(src.wide == mask && src.indexBytes() == 6u + std::popcount(mask));
        std::fill_n(f.ram.begin() + f.list, 64, 0);
        unsigned tail = f.list;
        f.ram[tail++] = 0x98;
        f.ram[tail++] = 0;
        f.ram[tail++] = 3;
        for (unsigned n = 0; n < 3; ++n) {
            for (unsigned i = 0; i < 6; ++i) {
                const bool wide = (mask & (1 << i)) != 0;
                const unsigned index = wide ? 255 + i + n : n;
                if (wide)
                    f.ram[tail++] = index >> 8;
                f.ram[tail++] = index;
                f.ram[src.bases[i] + strides[i] * index] = 1 + n;
            }
        }
        auto m = f.build();
        assert(m.storage && m.vertices == 3 && m.matches(f.ram));
        assert(component(m, 0, 0) == 1 && component(m, 2, 0) == 3);
        assert(component(m, 2, 12) == 3 / 64.f && m.data()[24] == 1);
        assert(component(m, 1, 44) == .5f);
        f.ram[f.list + 3] = f.ram[f.list + 4] = 255;
        assert(!f.build().storage);
    }
}

void instances() {
    Fixture f;
    auto src = f.source();
    Cache c;
    c.sync(12, 1);
    auto push = [&](unsigned i) {
        auto &item = c.enqueue(*c.prepare(src, f.ram));
        item.draw.block = i;
        item.valid = true;
    };
    for (unsigned i = 0; i < 800; ++i)
        push(i);
    for (unsigned i = 0; i < 800; ++i) {
        assert(c.claim(src.address, src.size, f.ram));
        assert(c.current && c.current->block == i);
    }
    for (unsigned i = 0; i <= c.instances.size(); ++i)
        push(i);
    assert(c.claim(src.address, src.size, f.ram) && !c.current);
    c.sync(12, 2);
    assert(!c.claim(src.address, src.size, f.ram));
}

void fieldBoundary() {
    Fixture f;
    auto src = f.source();
    Cache c;
    auto push = [&](unsigned tick, unsigned id) {
        c.sync(tick, 1);
        auto &item = c.enqueue(*c.prepare(src, f.ram));
        item.valid = true;
        item.draw.block = id;
    };
    auto take = [&](unsigned id) {
        assert(c.claim(src.address, src.size, f.ram));
        assert(c.current && c.current->block == id);
    };
    // Singapore reuses a mesh four times with a field event in the middle.
    push(142, 1);
    push(142, 2);
    push(143, 3);
    push(143, 4);
    for (unsigned id = 1; id <= 4; ++id)
        take(id);
    assert(!c.claim(src.address, src.size, f.ram));

    // Drop only the expired head, on either capture or consumption.
    push(144, 5);
    push(144, 6);
    push(145, 7);
    take(5);
    push(146, 8);
    take(7);
    push(147, 9);
    c.sync(148, 1);
    take(9);
    assert(!c.claim(src.address, src.size, f.ram));
    push(150, 10);
    push(153, 11);
    take(11);
    assert(!c.claim(src.address, src.size, f.ram));
}

void staticMaterials() {
    assert(Cache::texturedList(0x5400, 2));
    assert(Cache::texturedList(0x7e00, 0x3f));
    assert(!Cache::texturedList(0x1401, 2)); // actor
    assert(!Cache::texturedList(0x4400, 0)); // color strip
    assert(!Cache::texturedList(0x5400, 0));
    Cache::ListAudit audit;
    audit.pending = {{0x100, 32}, {0x100, 64}, {0x100, 32}};
    audit.observe(0x100, 32);
    assert(audit.differences() == 2);
    audit.observe(0x100, 64);
    audit.observe(0x100, 32);
    assert(!audit.differences());
    audit.observe(0x100, 32); // unknown extra call
    assert(audit.differences() == 1);
    audit = {};
    audit.pending = {{0x100, 32}, {0x200, 32}};
    audit.observe(0x200, 32);
    audit.observe(0x100, 32);
    assert(audit.differences() == 2);
    assert(!staticMaterial(0x801c8554)); // observed at an ARM64 block entry
    assert(!staticMaterial(0x801ce114));
    auto &cache = localCache();
    enhanced::Session session{};
    session.single = true;
    session.logical = 1;
    enhanced::play::session = &session;
    assert(!staticMaterial(RigidEnvironment));
    for (unsigned pc : {0x801cfab4u, 0x801d1340u, 0x801ce110u, RigidFade1, RigidFade2}) {
        Fixture f(method(pc));
        f.ram.resize(0x1800000);
        struct {
            unsigned pc, gpr[32]{};
            uint8_t *ram;
            unsigned ram_size;
            bool exception = false;
        } guest{pc, {0, Fixture::sp}, f.ram.data(), unsigned(f.ram.size())};
        cache.reset();
        session.pausedView = true;
        captureStatic(guest);
        session.pausedView = false;
        guest.exception = true;
        captureStatic(guest);
        guest.exception = false;
        guest.ram_size -= 1;
        captureStatic(guest);
        assert(!cache);
        ++guest.ram_size;
        captureStatic(guest);
        if (mode() == Mode::Off) {
            assert(!cache);
            continue;
        }
        // A missing material record can populate the immutable strip
        // cache but must never be accepted as a valid draw.
        assert(cache && cache->stats.captured == 1 && !cache->stats.state);
        assert(cache->claim(f.list, 64, f.ram) && !cache->current);
    }
    cache.reset();
    enhanced::play::session = nullptr;
}

void materials() {
    // Synthetic rigid object with a single 4x4 inline RGBA8 SHAPE.
    Fixture f;
    f.ram.resize(0x300000);
    f.memory.ram = f.ram.data();
    auto set = [&](unsigned slot, unsigned ptr) { f.word(f.params + 8 * slot + 4, ptr); };
    constexpr unsigned model = Base + 2048, state = model + 64, tar = state + 64;
    constexpr unsigned shape = tar + 112, fog = shape + 96, view = fog + 64;
    set(1, model);
    set(8, state);
    set(9, tar);
    set(10, fog);
    set(12, model);
    for (unsigned i = 0; i < 4; ++i)
        f.memory.put(model + 20 * i, 1);
    f.memory.put(model + 48, 42);
    f.word(state, 0x98);
    f.word(state + 4, 3);
    f.word(state + 8, 2);
    f.word(state + 12, 128);
    f.word(state + 16, 4);
    f.word(state + 20, 1);
    f.word(state + 48, 1);
    f.word(state + 52, 1);
    f.word(0x802ce2d4, 1);
    f.word(tar + 4, shape);
    f.word(tar + 8, 1);
    f.word(tar + 12, 6);
    f.word(tar + 16, 2);
    f.word(tar + 44, 0x600c03);
    f.word(tar + 48, (shape - Base + 16) >> 5);
    f.word(shape, 22 << 24);
    f.word(shape + 4, 0x40004);
    f.word(0x802d2a4c, view);
    f.memory.put(view + 344, 1);
    f.memory.put(view + 364, 2);
    f.memory.put(view + 400, -1);
    f.word(view + 408, 1);
    Draw d{};
    auto read = [&] { return drawState(f.memory, f.p, 0x801c8554, 4, true, d); };
    assert(read() && d.count == 1 && d.model[3] == 42 && d.projection[2] == 2);
    assert(d.depth == 3 && d.writeDepth && d.cull == 1 && d.blend == 2 && d.testAlpha);
    assert(d.alphaRef == 128 && d.alphaFunc == 4 && d.layers[0].image.format == 6);
    Matrix translated;
    f.memory.put(fog, 19);
    assert(modelMatrix(f.memory, model, fog, translated) && translated[3] == 61);
    // A weapon view can be active while gpFirstViewPort still points
    // at the now-inactive world camera.
    constexpr unsigned context = view + 480, privateData = context + 16, weapon = privateData + 16;
    f.word(view + 408, 0);
    assert(!read());
    f.word(view + 12, context);
    f.word(context + 8, privateData);
    f.word(privateData + 8, weapon);
    f.word(weapon + 12, context);
    f.word(weapon + 408, 1);
    f.memory.put(weapon + 344, 3);
    f.memory.put(weapon + 364, 4);
    f.memory.put(weapon + 400, -1);
    assert(read() && d.projection[0] == 3 && d.projection[2] == 4);
    f.word(weapon + 12, context + 32);
    assert(!read());
    f.word(view + 408, 1);
    f.word(state + 8, 6);
    f.word(state + 24, 3);
    assert(read() && d.blend == 5);
    f.word(tar + 48, 0);
    assert(!read());
    f.word(tar + 48, (shape - Base + 16) >> 5);
    f.word(tar + 4, UINT32_MAX);
    assert(!read());
    f.word(tar + 4, shape);
    f.word(model, 0x7fc00000);
    assert(!read());
}

void textures() {
    using namespace texture;
    std::array<uint8_t, 256> ram{};
    std::array<uint32_t, 128> pixels{};
    Image img{0, 128, 4, 4, 0, 1};
    auto read = [&](unsigned fmt) {
        img.format = fmt;
        assert(decode(img, 0, source(img, ram), pixels));
        return pixels[0];
    };
    ram[0] = 0xa5;
    ram[1] = 0x12;
    ram[32] = 0x34;
    ram[33] = 0x56;
    assert(read(0) == 0xaaaaaaaa && pixels[1] == 0x55555555);
    assert(read(1) == 0xa5a5a5a5);
    assert(read(2) == rgba(85, 85, 85, 170));
    assert(read(3) == rgba(18, 18, 18, 165));
    assert(read(6) == rgba(18, 52, 86, 165));
    ram[0] = 0xf8;
    ram[1] = 0;
    assert(read(4) == rgba(255, 0, 0));
    ram[3] = 31;
    ram[4] = 0x1b;
    assert(read(14) == rgba(255, 0, 0) && pixels[1] == rgba(0, 0, 255));
    assert(pixels[2] == rgba(159, 0, 95) && pixels[3] == rgba(95, 0, 159));
    ram[0] = 0;
    assert(read(14) == rgba(0, 0, 0) && pixels[3] == rgba(0, 0, 127, 0));
    ram[0] = 0x3f;
    assert(read(5) == rgba(255, 0, 0, 109));
    ram.fill(0);
    img.colors = 2;
    img.paletteFormat = 1;
    ram[130] = 0xf8;
    ram[0] = 0x10;
    assert(read(8) == rgba(255, 0, 0));
    ram[0] = 1;
    assert(read(9) == rgba(255, 0, 0));
    ram[0] = 0xc0;
    ram[1] = 1;
    assert(read(10) == rgba(255, 0, 0));
    ram[1] = 2;
    assert(!decode(img, 0, source(img, ram), pixels));
    img = {0, 0, 9, 5, 0, 3};
    assert(source(img, ram).tiles.size() == 128 && level(img, 0).paddedWidth == 16);
    ram[96] = 0x80;
    assert(decode(img, 2, source(img, ram), pixels) && pixels[0] == 0x88888888);
    assert(!decode(img, 3, source(img, ram), pixels));
    assert(!decode(img, 0, source(img, ram), std::span(pixels).first(127)));
    img.address = 129;
    assert(!source(img, ram));
    img.levels = 64;
    assert(!source(img, ram));
}

void surface(unsigned samples) {
    using namespace texture;
    assert(!makeScene({0, 32, 1}));
    auto scene = makeScene({32, 32, samples});
    assert(scene);
    Fixture f;
    f.word(Base + 640, 0x808080ff);
    auto mesh = f.build();
    Draw draw{};
    draw.count = 1;
    draw.depth = 3;
    draw.writeDepth = true;
    draw.projection = {1, 0, 1, 0, 0, -.1f};
    draw.model = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -1};
    auto &layer = draw.layers[0];
    layer.image = {2048, 2080, 4, 4, 8, 1, 1, 1};
    layer.sampler.filter = 2;
    layer.uv = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    auto put = [&](unsigned value) { f.word(Base + 2080, value << 16); };
    auto submit = [&] { return encode(*scene, mesh, draw, f.ram); };
    std::array<uint32_t, 32 * 32> pixels;
    SceneStats stats;
    assert(!submit() && !clearDepth(*scene));
    assert(begin(*scene) && !begin(*scene));
    put(0xf800);
    assert(submit());
    put(0x001f);
    draw.model[11] = -2;
    assert(submit());
    assert(finish(*scene, stats, pixels));
    assert(stats.meshes == 1 && stats.reused == 1 && stats.uploads == 2);
    assert(stats.draws == 2 && stats.triangles == 4 && !stats.skipped);
    // A palette change cannot alter a texture already bound to an earlier
    // draw. The smaller blue quad is occluded until a depth-only clear.
    assert(pixels[0] == rgba(255, 0, 0) && pixels[16 * 32 + 16] == pixels[0]);
    assert(begin(*scene));
    draw.model[11] = -1;
    put(0xf800);
    assert(submit() && clearDepth(*scene));
    draw.model[11] = -2;
    put(0x001f);
    assert(submit() && submit());
    assert(finish(*scene, stats, pixels));
    assert(stats.clears == 1 && stats.uploads == 2 && stats.hits == 1 && stats.reused == 3);
    assert(pixels[0] == rgba(255, 0, 0) && pixels[16 * 32 + 16] == rgba(0, 0, 255));
    assert(begin(*scene));
    draw.testAlpha = true;
    draw.alphaFunc = 4;
    draw.alphaRef = 255;
    assert(submit());
    f.ram[2048] = 0x11;
    assert(!submit());
    assert(finish(*scene, stats, pixels) && stats.skipped == 1);
    assert(std::ranges::all_of(pixels, [](auto pixel) { return !pixel; }));
}

// Use the split-pass reference as an oracle for all covered samples,
// including the edges between overlapping near and far quads.
void depthClears(unsigned samples) {
    Fixture f;
    std::array<uint32_t, 65 * 33> expected{}, actual{};
    for (auto output : {Output::CompareRGB, Output::Private}) {
        auto scene = makeScene({65, 33, samples}, nullptr, output);
        assert(scene && begin(*scene));
        Draw d{};
        d.method = immediate::Gouraud;
        d.depth = 3;
        d.writeDepth = true;
        d.projection = {1, 0, 1, 0, 0, -.1f};
        d.model = immediate::Identity;
        auto quad = [&](float z, uint32_t color) {
            Mesh mesh;
            assert(immediate::allocate(mesh, 4, 4, false));
            for (unsigned j = 0; j < 4; ++j)
                assert(immediate::write(mesh, j, {j % 2 ? 1.f : -1.f, j < 2 ? -1.f : 1.f, 0, color, 0, 0}));
            d.model[11] = -z;
            assert(encode(*scene, mesh, d, f.ram));
        };
        using texture::rgba;
        assert(clearDepth(*scene)); // already clear
        quad(1, rgba(255, 0, 0));
        assert(clearDepth(*scene));
        quad(2, rgba(0, 255, 0));
        quad(3, rgba(255, 255, 255)); // occluded
        assert(clearDepth(*scene) && clearDepth(*scene));
        quad(4, rgba(0, 0, 255));
        SceneStats stats;
        if (output == Output::CompareRGB) {
            assert(finish(*scene, stats, expected) && stats.replayDraws == 4 && !stats.changedRGB);
            assert(expected[0] == rgba(255, 0, 0));
            assert(expected[16 * 65 + 20] == rgba(0, 255, 0));
            assert(expected[16 * 65 + 32] == rgba(0, 0, 255));
        } else {
            assert(finish(*scene, stats, {}) && drain(*scene).completed == 1);
            assert(copyResolved(*scene, actual) && actual == expected);
        }
        assert(stats.clears == 3 && stats.draws == 4);
    }
}

void pixelCenters() {
    Fixture f;
    constexpr unsigned width = 64, height = 32;
    auto scene = makeScene({width, height, 1});
    Draw d{};
    d.method = immediate::Gouraud;
    d.depth = 7;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    for (bool ortho : {false, true}) {
        d.orthographic = ortho;
        d.model[11] = -4;
        for (float edge : {.54f, .62f}) {
            Mesh mesh;
            assert(immediate::allocate(mesh, 4, 4, false));
            const float w = ortho ? 1.f : 4.f;
            for (unsigned j = 0; j < 4; ++j) {
                const float x = j % 2 ? 1.f : 2 * (8 + edge) / width - 1;
                const float y = j < 2 ? -1.f : 1 - 2 * (8 + edge) / height;
                assert(immediate::write(mesh, j, {x*w, y*w, 0, 0xffffffff, 0, 0}));
            }
            assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
            SceneStats stats;
            std::array<uint32_t, width * height> pixels;
            assert(finish(*scene, stats, pixels));
            // The sample at pixel 8 lies between the two edges on each
            // axis, regardless of clip W and the target aspect ratio.
            const bool inside = edge < 7.f / 12.f;
            assert(bool(pixels[8 * width + 9]) == inside);
            assert(bool(pixels[9 * width + 8]) == inside);
            assert(!pixels[7 * width + 7] && pixels[9 * width + 9]);
        }
    }
}

// A narrow additive billboard crosses a pixel center. At 2x each
// triangle covers one sample there. The middle two rows are white and
// evaluating each triangle at its own sample yields black instead.
Draw sparkQuads(Fixture &f, Mesh &mesh, unsigned width, unsigned height, unsigned count = 1) {
    Draw d{};
    d.blend = 2;
    d.method = ParticleVertex;
    d.depth = 7;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    d.count = 1;
    auto &l = d.layers[0];
    l.image = {3072, 0, 8, 8, 1, 1, 0, 0};
    l.uv = immediate::Identity;
    for (unsigned i = 0; i < 64; ++i)
        f.ram[3072 + i] = i / 8 == 3 || i / 8 == 4 ? 255 : 0;

    assert(immediate::allocate(mesh, 4 * count, 4, true));
    for (unsigned j = 0; j < mesh.vertices; ++j) {
        const unsigned q = j / 4;
        const float u = j % 2, v = (j / 2) % 2;
        // Vary position within a pixel and the angle of the diagonal.
        const float x = 6.5f + 4.f * u + 1.f / 12 + 7.f * (q % 8) + .17f * (q % 5) * v;
        // Leave the existing motion probes on row 16 unobscured.
        const float row = 4.f * (q / 8) + (q >= 16 ? 2.f : 0.f);
        const float y = 7.75f + 1.5f * v + 1.f / 12 + row + .11f * (q % 7) * u;
        assert(immediate::write(mesh, j, {2 * x / width - 1, 1 - 2 * y / height, 0, 0xffffffff, u, v}));
    }
    return d;
}

void spark() {
    Fixture f;
    Mesh mesh;
    auto d = sparkQuads(f, mesh, 32, 32);
    auto scene = makeScene({32, 32, 2}, nullptr, Output::CompareRGB);
    for (unsigned filter : {1u, 2u}) {
        d.layers[0].sampler.filter = filter;
        assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
        std::array<uint32_t, 1024> pixels;
        SceneStats stats;
        assert(finish(*scene, stats, pixels));
        assert(stats.fastQuads == 1 && stats.replayDraws == 1 && !stats.changedRGB);
        assert((pixels[8*32+8] & 0xffffff) == 0xffffff);
        assert(!(pixels[7*32+8] & 0xffffff) && !(pixels[9*32+8] & 0xffffff));
    }
}

void streamedGeometry() {
    Fixture f;
    Mesh small, large;
    auto d = sparkQuads(f, small, 32, 32);
    d.layers[0].sampler.filter = 1;
    assert(immediate::allocate(large, MaxVertices, 4, true));
    auto stripe = [&](unsigned x) {
        for (unsigned j = MaxVertices - 4; j < MaxVertices; ++j)
            assert(immediate::write(large, j, {(x + (j % 2) * 2) / 16.f - 1,
                                              j < MaxVertices - 2 ? -1.f : 1.f,
                                              0, 0xffffffff, .5f, .5f}));
    };
    auto scene = makeScene({32, 32, 2}, nullptr, Output::CompareRGB);
    assert(scene);
    for (unsigned pass = 0; pass < 2; ++pass) {
        assert(begin(*scene));
        // Thirteen 156 KiB batches fit. The fourteenth must spill
        // without overwriting the first. A small batch still fits.
        for (unsigned i = 0; i < 14; ++i) {
            stripe(i == 0 ? 2 : i == 13 ? 28 : 16);
            assert(encode(*scene, large, d, f.ram) && !large.gpu);
        }
        assert(encode(*scene, small, d, f.ram) && !small.gpu);
        stripe(22); // mutating the CPU source must not change a queued draw
        std::array<uint32_t, 1024> pixels;
        SceneStats stats;
        assert(finish(*scene, stats, pixels) && !stats.changedRGB);
        assert(stats.streamed == 14 && stats.meshes == 15 && stats.fastQuads == 14 * MaxVertices / 4 + 1);
        for (unsigned x : {2u, 8u, 16u, 28u})
            assert((pixels[8*32 + x] & 0xffffff) == 0xffffff);
        assert(!(pixels[8*32 + 22] & 0xffffff));
    }

    // Cycle through all three GPU slots twice with different positions.
    // Keeping prior packets or recycling a page early can move a stripe.
    scene = makeScene({32, 32, 2}, nullptr, Output::Private);
    assert(scene);
    for (unsigned tick = 1; tick <= 6; ++tick) {
        assert(begin(*scene, tick, 60));
        stripe(tick * 4);
        assert(encode(*scene, large, d, f.ram));
        SceneStats stats;
        assert(finish(*scene, stats, {}) && stats.streamed == 1);
    }
    const auto done = drain(*scene);
    std::array<uint32_t, 1024> pixels;
    assert(done.completed == 6 && !done.failed && copyResolved(*scene, pixels));
    for (unsigned tick = 1; tick <= 6; ++tick)
        assert(bool(pixels[8*32 + tick*4] & 0xffffff) == (tick == 6));
}

void fogParticles() {
    Fixture f;
    Mesh mesh;
    auto d = sparkQuads(f, mesh, 32, 32);
    d.fog = true;
    d.fogEnd = 2;
    d.fogRGBA = 0x204060ff;
    d.layers[0].sampler.filter = 1;
    auto scene = makeScene({32, 32, 2});
    std::array<uint32_t, 1024> pixels;
    for (unsigned blend : {1u, 2u}) {
        d.blend = blend;
        for (bool test : {false, true}) {
            d.testAlpha = test;
            d.alphaFunc = 4;
            d.alphaRef = 255;
            SceneStats stats;
            assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
            assert(finish(*scene, stats, pixels) && !stats.fastQuads && stats.quads == 1);
            // At distance one the white stripe gets half fog. Its
            // center lies on the shared diagonal. With an explicit
            // greater-than-255 test both triangles must disappear.
            auto expected = test ? 0u : texture::rgba(143, 159, 175);
            for (unsigned x : {7u, 8u, 9u})
                assert(pixels[8 * 32 + x] == expected);
            assert(!pixels[7 * 32 + 8] && !pixels[9 * 32 + 8]);
        }
    }
}

void additiveEdges() {
    Fixture f;
    Mesh mesh;
    auto d = sparkQuads(f, mesh, 32, 32);
    // A vertical edge lies just inside the pixel. Only the right-hand
    // samples land on the quad. At its center the texture is black.
    // Each covered sample sees white. Also mirror the quad and texture.
    auto &l = d.layers[0];
    l.sampler.filter = 1;
    for (unsigned i = 0; i < 64; ++i)
        f.ram[3072 + i] = i % 8 < 4 ? 0 : 255;
    for (bool flip : {false, true}) {
        mesh.gpu.reset();
        for (unsigned j = 0; j < 4; ++j) {
            const float x = j % 2 ? (flip ? 8.5625f : 12.f) : (flip ? 5.f : 8.4375f);
            const float u = .5f + (flip ? 8.4375f - x : x - 8.5625f);
            assert(immediate::write(mesh, j, {(x + 1.f/12) / 16 - 1, j < 2 ? 1.f : -1.f, 0,
                                              0xffffffff, u, .5f}));
        }
        for (unsigned samples : {1u, 2u, 4u}) {
            auto scene = makeScene({32, 32, samples}, nullptr, Output::CompareRGB);
            assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
            std::array<uint32_t, 1024> pixels;
            SceneStats stats;
            assert(finish(*scene, stats, pixels) && stats.fastQuads == 1 && !stats.changedRGB);
            const auto edge = pixels[8*32 + 8] & 255;
            assert(samples == 1 ? edge == 0 : edge == 128);
            assert((pixels[8*32 + (flip ? 7 : 9)] & 255) == 255);
            assert(!(pixels[8*32 + (flip ? 9 : 7)] & 255));
        }
    }
}

void spriteSampling() {
    Fixture f;
    Mesh mesh;
    auto d = sparkQuads(f, mesh, 32, 32);
    d.orthographic = true;
    d.method = immediate::Textured;
    d.blend = 1;
    d.layers[0].sampler.filter = 1;
    std::array<uint32_t, 1024> pixels;
    SceneStats stats;
    for (unsigned samples : {1u, 2u, 4u}) {
        auto scene = makeScene({32, 32, samples});
        assert(scene);
        auto render = [&] {
            assert(begin(*scene) && encode(*scene, mesh, d, f.ram));
            assert(finish(*scene, stats, pixels));
            return pixels[8*32 + 8] & 255;
        };
        // The two triangles share one continuous stripe. The center
        // of the diagonal must be as bright as its neighbors.
        for (bool transpose : {false, true}) {
            for (unsigned j = 0; j < 4; ++j) {
                float u = transpose ? j / 2 : j % 2;
                float v = transpose ? j % 2 : j / 2;
                float x = 6.5f + 4.f * u + 1.f/12, y = 7.75f + 1.5f * v + 1.f/12;
                assert(immediate::write(mesh, j, {x / 16 - 1, 1 - y / 16, 0, 0xffffffff, u, v}));
            }
            assert(render() == 255);
            assert((pixels[8*32 + 7] & 255) == 255 && (pixels[8*32 + 9] & 255) == 255);
            if (samples == 2) {
                // Break the UV continuity of the two triangle planes.
                // Their covered samples still see black on both sides.
                assert(immediate::write(mesh, 0, {(6.5f + 1.f/12) / 16 - 1,
                                                  1 - (7.75f + 1.f/12) / 16,
                                                  0, 0xffffffff, 0, .01f}));
                assert(render() == 0);
            }
        }
        // On the outer edge only the samples to the right see white.
        // Sampling the black center unconditionally would lose the edge.
        for (unsigned j = 0; j < 4; ++j) {
            float x = j % 2 ? 12.f : 8.4375f;
            assert(immediate::write(mesh, j, {(x + 1.f/12) / 16 - 1, j < 2 ? 1.f : -1.f, 0,
                                              0xffffffff, .5f, .5f + (x - 8.8125f) * .5f}));
        }
        assert(render() == (samples == 1 ? 0 : 128));
    }
}

void coveredTexels() {
    Fixture f;
    Draw d{};
    d.depth = 7;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    d.count = 1;
    auto &l = d.layers[0];
    l.image = {2048, 0, 8, 4, 1, 1, 0, 0};
    l.uv = immediate::Identity;
    l.sampler.filter = 1;
    for (unsigned i = 0; i < 32; ++i)
        f.ram[2048 + i] = i % 8 < 4 ? 0 : 255;
    // Pixel 8 has one covered sample. Its center is outside the
    // triangle and points to black. The covered sample is white.
    Mesh mesh;
    assert(immediate::allocate(mesh, 4, 4, true));
    for (unsigned j = 0; j < 4; ++j) {
        const float x = j % 2 ? 32.f : 8.65f;
        assert(immediate::write(mesh, j, {x / 16 - 1, j < 2 ? -1.f : 1.f, 0,
                                          0xffffffff, .5f + (x - 8.65f) * .5f, .5f}));
    }
    auto scene = makeScene({32, 32, 2}, nullptr, Output::CompareRGB);
    for (unsigned blend : {0u, 1u, 2u}) {
        d.method = blend ? ParticleVertex : immediate::Textured;
        d.blend = blend;
        assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
        std::array<uint32_t, 1024> pixels;
        SceneStats stats;
        assert(finish(*scene, stats, pixels) && !stats.changedRGB);
        const auto edge = pixels[8 * 32 + 8] & 255;
        assert(edge >= 127 && edge <= 128 && (pixels[8 * 32 + 9] & 255) == 255);
    }
}

void mipEdges() {
    Fixture f;
    Draw d{};
    d.method = immediate::Textured;
    d.depth = 7;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    d.count = 1;
    auto &l = d.layers[0];
    l.image = {2048, 0, 8, 4, 1, 2, 0, 0};
    l.uv = immediate::Identity;
    l.sampler.filter = 2;
    l.sampler.mip = 1;
    std::fill_n(f.ram.begin() + 2048, 32, 255);
    std::fill_n(f.ram.begin() + 2080, 32, 0);
    auto scene = makeScene({32, 32, 2}, nullptr, Output::CompareRGB);
    // The first column is half covered. At 1.6 texels per pixel the
    // nearest mip must be black there and throughout the interior. A
    // footprint measured from the covered sample can shrink to 1.2
    // texels and incorrectly select the white full-resolution level.
    Mesh mesh;
    assert(immediate::allocate(mesh, 4, 4, true));
    for (unsigned j = 0; j < 4; ++j) {
        const float x = j % 2 ? 32.f : 8.65f;
        assert(immediate::write(mesh, j, {x / 16 - 1, j < 2 ? -1.f : 1.f, 0,
                                          0xffffffff, (x - 8.65f) * .2f, .5f}));
    }
    for (float bias : {0.f, -1.f}) {
        l.sampler.bias = bias;
        assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
        std::array<uint32_t, 1024> pixels;
        SceneStats stats;
        assert(finish(*scene, stats, pixels) && !stats.changedRGB);
        for (unsigned y = 1; y < 31; ++y) {
            const auto edge = pixels[y*32 + 8] & 255;
            const auto inside = pixels[y*32 + 9] & 255;
            if (bias == 0.f)
                assert(!edge && !inside);
            else
                assert(edge >= 127 && edge <= 128 && inside == 255);
        }
    }
}

void resourceBindings() {
    Fixture f;
    f.word(Base + 640, 0x808080ff);
    std::fill_n(f.ram.begin() + 2048, 32, 0x01);
    f.word(Base + 2080, 0xf80007e0); // alternating red and green
    auto mesh = f.build();
    Draw d{};
    d.method = 0x801c8554;
    d.count = 1;
    d.depth = 7;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[0] = .25f;
    d.model[11] = -1;
    d.layers[0].image = {2048, 2080, 4, 4, 8, 1, 1, 2};
    d.layers[0].uv = {0, 0, 0, .25f, 0, 0, 0, .125f, 0, 0, 0, 1};
    auto scene = makeScene({64, 32, 2}, nullptr, Output::CompareRGB);
    assert(scene && begin(*scene));
    // Same geometry throughout. Only the constant offset, then the filter
    // and finally the palette change. The two encoders must agree.
    for (unsigned i = 0; i < 4; ++i) {
        d.model[3] = -.75f + .5f * i;
        d.layers[0].sampler.filter = i < 2 ? 1 : 2;
        if (i == 3)
            f.word(Base + 2080, 0x001f001f);
        assert(encode(*scene, mesh, d, f.ram));
    }
    std::array<uint32_t, 64 * 32> pixels;
    SceneStats stats;
    assert(finish(*scene, stats, pixels) && stats.replayDraws == 4 && !stats.changedRGB);
    assert(stats.hits == 2 && stats.uploads == 2 && stats.reused == 3);
    assert(pixels[8] == pixels[24] && pixels[8] != pixels[40]);
    assert((pixels[40] & 255) && (pixels[40] & 0xff00));
    assert(pixels[56] == texture::rgba(0, 0, 255));
}

void worldLighting() {
    Fixture f({4, false});
    for (unsigned i = 0; i < 6; ++i)
        for (unsigned k : {0u, 2u})
            ++f.ram[512 + 6*i + k]; // Cpt coordinates in [0, 2]
    constexpr unsigned matrix = Base + 2240, view = matrix + 64;
    constexpr unsigned data = Base + 2600, list = data + 160;
    auto arg = [&](unsigned slot, unsigned value) { f.word(f.params + 8*slot + 4, value); };
    arg(1, matrix);
    arg(2, view);
    arg(3, data);
    for (unsigned j = 0; j < 4; ++j) {
        f.memory.put(matrix + 20*j, 1);
        f.memory.put(view + 20*j, 1);
    }
    f.memory.put(view + 48, -2);
    f.memory.put(data, 100.9f);
    f.memory.put(data + 4, -10);
    f.memory.put(data + 12, 6);
    f.memory.put(data + 16, 2);
    f.word(list, 0);
    f.word(list + 4, UINT32_MAX);
    Draw d{};
    d.block = 4;
    PointLights lights;
    auto parse = [&] { return pointLights(f.memory, f.params, d, lights); };
    for (unsigned pc : {WorldTwoUV, 0x801bef64u, 0x801bceacu, 0x801b98a8u, 0x801c5704u, 0x801b7e68u}) {
        d.count = method(pc).fields - 3;
        d.method = pc;
        arg(10 + 2*d.count, list);
        assert(parse() && lights.count == 1 && lights.rgb[0] == 100);
        assert(lights.positions[0][0] == 0 && lights.positions[0][3] == 1.f/3);
    }
    f.word(Base + 576, 0x00004000);
    f.word(Base + 640, 0x0a141eff);
    std::fill_n(f.ram.begin() + 2048, 32, 255);
    auto mesh = f.build();
    d.depth = 3;
    d.model = immediate::Identity;
    d.model[3] = d.model[7] = d.model[11] = -1;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.layers[0].image = {2048, 0, 8, 8, 0, 1, 0, 0};
    d.layers[0].sampler.filter = 2;
    d.layers[0].uv = immediate::Identity;
    auto scene = makeScene({32, 32, 2});
    assert(scene && begin(*scene) && !encode(*scene, mesh, d, f.ram));
    assert(encode(*scene, mesh, d, f.ram, nullptr, &lights));
    SceneStats stats{};
    std::array<uint32_t, 1024> pixels;
    assert(finish(*scene, stats, pixels) && pixels[528] == texture::rgba(78, 40, 60));
    f.word(list, UINT32_MAX);
    assert(parse() && !lights.count);
    assert(begin(*scene) && encode(*scene, mesh, d, f.ram, nullptr, &lights));
    assert(finish(*scene, stats, pixels) && pixels[528] == texture::rgba(20, 40, 60));
    for (unsigned i = 0; i < 4; ++i)
        f.word(list + 4*i, 0);
    assert(parse() && lights.count == 4);
    f.word(list + 12, 0x80000000);
    assert(!parse());
    f.word(list + 12, UINT32_MAX);
    f.memory.put(data + 12, NAN);
    assert(!parse());
    f.memory.put(data + 12, -1);
    assert(parse() && lights.positions[0][3] == 0);
    d.method = 0x801c22cc;
    assert(!parse()); // falloff uses the normal matrix for opacity
}

void actors() {
    Fixture f;
    auto src = f.source();
    src.format.skinned = true;
    src.bases[2] = src.bases[0];
    // Direct row selector, position, normal, UV. The positions are
    // signed 10-bit fractions, four times smaller than rigid vertices.
    for (unsigned first = 0; first < 2; ++first) {
        for (unsigned i = 0; i < 3; ++i) {
            auto v = f.ram.data() + f.list + 15 * first + 3 + 4 * i;
            v[1] = v[0];
            v[0] = 3;
        }
    }
    auto mesh = Mesh::build(src, f.ram);
    assert(mesh.slots == 2 && component(mesh, 0, 0) == -.25f);
    auto cache = std::make_unique<Cache>();
    cache->sync(10, 1);
    cache->fifo.boundary(true, 0);
    auto *cached = cache->prepare(src, f.ram);
    assert(cached && cached->slots == 2);
    assert(!cache->claim(src.address, src.size, f.ram));
    auto *original = cached->data();
    assert(cache->prepare(src, f.ram)->data() == original && cache->stats.reused == 1);
    f.ram[512] ^= 1;
    assert(cache->prepare(src, f.ram) && cache->stats.built == 2);
    f.ram[512] ^= 1;
    f.ram[f.list + 3] = 4;
    assert(!cache->prepare(src, f.ram));
    assert(!Mesh::build(src, f.ram).storage);
    f.ram[f.list + 3] = 30;
    assert(!Mesh::build(src, f.ram).storage);
    enhanced::skin::Packet packet{};
    packet.count = 2;
    auto &joint = packet.slots[1];
    joint.weights = {.25f, .75f, 0, 1};
    for (unsigned i = 0; i < 4; ++i) {
        packet.transform[i][i] = 1;
        joint.bones[0][i][i] = joint.bones[1][i][i] = 1;
    }
    joint.bones[0][0][3] = -.25f;
    joint.bones[1][0][3] = .75f;
    packet.transform[3][2] = -1;
    Skeleton actor{};
    pose(packet, actor);
    assert(actor.rows[1][3] == .5f && actor.rows[1][11] == -1);
    actor.ambient = {255, 0, 0};
    f.word(Base + 2080, 0xffff0000);
    Draw draw{};
    draw.count = 1;
    draw.depth = 3;
    draw.projection = {1, 0, 1, 0, 0, -.1f};
    draw.layers[0].image = {2048, 2080, 4, 4, 8, 1, 1, 1};
    draw.layers[0].sampler.filter = 2;
    auto scene = makeScene({32, 32, 1});
    assert(scene && begin(*scene));
    assert(encode(*scene, mesh, draw, f.ram, &actor));
    std::array<uint32_t, 32 * 32> pixels;
    SceneStats stats;
    assert(finish(*scene, stats, pixels) && stats.actors == 1);
    assert(pixels[16 * 32 + 24] == texture::rgba(255, 0, 0) && pixels[16 * 32 + 16] == 0);
}

void quad(bool interrupt = false) {
    Fixture f;
    f.ram.resize(0x400000);
    f.memory.ram = f.ram.data();
    ParticleBatch batch;
    assert(!batch.start(f.memory, 0) && !batch.append(f.memory, {}));
    constexpr unsigned view = Base + 3000, state = Base + 3600, def = Base + 3700;
    constexpr unsigned emitter = Base + 4000, tar = Base + 4500, shape = Base + 4624;
    f.word(0x802d2a4c, view);
    f.word(view + 408, 1);
    f.memory.put(view + 344, 1);
    f.memory.put(view + 364, 1);
    f.memory.put(view + 388, -.1f);
    f.memory.put(view + 400, -1);
    f.word(0x802c1c04, state);
    f.word(state, 0x98);
    f.word(state + 4, 3);
    f.word(state + 8, 2);
    f.word(state + 20, 1);
    f.word(state + 44, 2);
    f.word(emitter + 320, def);
    f.word(def + 16, tar);
    f.word(tar + 4, shape);
    f.word(tar + 8, 1);
    f.word(tar + 16, 2);
    f.word(tar + 44, (7 << 10) | 7);
    f.word(tar + 48, (shape - Base + 16) >> 5);
    f.word(shape, 16 << 24);
    f.word(shape + 4, 0x80008);
    std::fill_n(f.ram.begin() + (shape - Base + 16), 32, 255);
    for (unsigned i = 0; i < 4; ++i)
        f.memory.put(0x803ff274 + 20 * i, 1);
    constexpr unsigned sp = Base + 6000;
    f.memory.put(sp + 760, -1);
    f.memory.put(sp + 768, 1);
    f.memory.put(sp + 788, 1);
    auto tint = [&](float r, float g, float b) {
        f.memory.put(sp + 720, r);
        f.memory.put(sp + 724, g);
        f.memory.put(sp + 728, b);
        f.memory.put(sp + 732, 128);
    };
    tint(127, 0, 0);
    if (interrupt) {
        // A pending external interrupt is not a fault in the vertex stores.
        // The observer must capture the quad without acknowledging the bit.
        f.ram.resize(0x1800000);
        struct System {
            uint8_t *ram;
            unsigned Exceptions = 0, gpr[32]{};
            bool m_enable_dcache = false;
            System &GetMemory() { return *this; }
            System &GetPPCState() { return *this; }
            unsigned GetRamSizeReal() const { return 0x1800000; }
            uint8_t *GetRAM() { return ram; }
        } system{f.ram.data()};
        constexpr unsigned external = 4, storageFault = 8;
        system.gpr[1] = sp;
        system.gpr[24] = ParticleVertices;
        system.gpr[31] = emitter;
        // The final tint registers have not been populated yet.
        system.gpr[8] = system.gpr[9] = 0;
        enhanced::Session session{};
        enhanced::play::session = &session;
        auto &owner = localCache();
        owner = std::make_unique<Cache>();
        owner->phase = Cache::Phase::Drawing;
        owner->live.stage = Cache::Live::Playing;
        owner->scene = makeScene({32, 32, 1});
        assert(owner->scene && begin(*owner->scene));
        for (unsigned bits : {storageFault, storageFault | external, 1u, 0x200u}) {
            system.Exceptions = bits;
            particles<System, external>(&system, ParticleVertex);
            assert(system.Exceptions == bits && !owner->particles);
        }
        system.Exceptions = external;
        system.m_enable_dcache = true;
        particles<System, external>(&system, ParticleVertex);
        assert(!owner->particles);
        system.m_enable_dcache = false;
        particles<System, external>(&system, ParticleVertex);
        assert(owner->particles && owner->particles->mesh.runs == 1);
        particles<System, external>(&system, ParticleReturn);
        assert(system.Exceptions == external && !owner->particles->owner && !owner->particleMisses);
        SceneStats stats;
        std::array<uint32_t, 1024> pixels;
        assert(finish(*owner->scene, stats, pixels) && stats.quads == 1 && stats.draws == 1);
        assert(std::ranges::all_of(pixels, [](auto p) { return p == texture::rgba(254, 0, 0); }));
        owner.reset();
        enhanced::play::session = nullptr;
        return;
    }
    auto scene = makeScene({32, 32, 1});
    assert(scene && begin(*scene));
    f.word(emitter + 0x14c, 0x40500000);
    f.word(0x802c1c00, 356);
    assert(batch.start(f.memory, emitter));
    assert(batch.draw.motionOwner == emitter && batch.draw.birth == 0x40500000);
    assert(batch.append(f.memory, sp) && batch.seeds[0] == 356);
    tint(0, 127, 0);
    assert(batch.append(f.memory, sp));
    batch.flush(*scene, f.ram);
    assert(!batch.mesh.vertices && !batch.owner && !batch.mesh.gpu);
    assert(batch.start(f.memory, emitter));
    tint(0, 0, 64);
    assert(batch.append(f.memory, sp));
    f.word(sp + 768, 0x7fc00000);
    assert(!batch.append(f.memory, sp));
    batch.flush(*scene, f.ram);
    std::array<uint32_t, 32 * 32> pixels;
    SceneStats stats;
    assert(finish(*scene, stats, pixels));
    assert(stats.quads == 3 && stats.draws == 2 && stats.triangles == 6);
    assert(std::ranges::all_of(pixels, [](auto p) { return p == texture::rgba(254, 254, 128); }));

    // Consecutive particle systems can share geometry and texture but
    // switch the current context's fog flag. Only the first is fogged.
    constexpr unsigned context = Base + 5000, ext = context + 16;
    f.word(view + 12, context);
    f.word(context, ext);
    f.word(ext + 12, 2);
    f.word(ext + 16, 0x000080ff);
    f.memory.put(ext + 8, 2);
    f.memory.put(sp + 768, 1);
    tint(127, 0, 0);
    f.memory.put(view + 384, -.001416f);
    f.memory.put(view + 388, -.2832f);
    for (bool fog : {true, false}) {
        f.word(ext, fog);
        assert(begin(*scene) && batch.start(f.memory, emitter));
        assert(batch.draw.fog == fog && batch.draw.fogEnd == (fog ? 2 : 0));
        assert(batch.append(f.memory, sp));
        f.word(ext, !fog);
        batch.flush(*scene, f.ram);
        assert(finish(*scene, stats, pixels));
        assert(pixels[512] == (fog ? texture::rgba(127, 0, 64) : texture::rgba(254, 0, 0)));
    }
    // Fall's lens, fog interval and the reference's packed coefficients.
    Draw d = batch.draw;
    d.fogStart = -10;
    d.fogEnd = 150;
    float fog[4]{};
    fogConstants(d, fog);
    assert(fog[0] == 7422 && fog[1] == -.0625f && fog[3] == 4200258);
    d.orthographic = true;
    fogConstants(d, fog);
    assert(fog[0] == -10 && fog[1] == 150 && !fog[3]);
}

// Private copies of a viewport, an object transform and live EAGL streams.
// The reference command decoder is not linked into this executable.
struct ImmediateFixture : Fixture {
    static constexpr unsigned view = Base + 5000, model = Base + 5504, state = Base + 5600;
    static constexpr unsigned streams = Base + 5700, count = Base + 5800, pos = Base + 5900;
    static constexpr unsigned tint = Base + 6000, uv = Base + 6100, lights = Base + 6200;
    static constexpr unsigned tar = Base + 4500, shape = Base + 4624;
    enhanced::Session session{};
    void param(unsigned slot, unsigned address) { word(params + 8 * slot + 4, address); }
    explicit ImmediateFixture() : Fixture({3, true}) {
        ram.resize(0x300000);
        memory.ram = ram.data();
        word(0x802d2a4c, view);
        word(view + 408, 1);
        memory.put(view + 344, 1);
        memory.put(view + 364, 1);
        memory.put(view + 388, -.1f);
        memory.put(view + 400, -1);
        for (unsigned i = 0; i < 4; ++i)
            memory.put(model + 20 * i, 1);
        memory.put(model + 56, -1);
        param(1, model);
        param(2, model);
        param(3, lights);
        param(6, state);
        word(state, 0x98);
        word(state + 4, 7);
        word(state + 44, 2);
        session.single = session.wide = true;
        session.logical = 1;
        session.activeAspect = 2;
    }
    void sprites() {
        word(p + 12, 0);
        word(p + 16, streams);
        word(p + 24, 3);
        word(p + 188, 1);
        param(0, count);
        param(4, state);
        param(5, tar);
        word(streams, pos);
        word(streams + 4, tint);
        word(streams + 8, uv);
        word(tar + 4, shape);
        word(tar + 8, 1);
        word(tar + 16, 2);
        word(tar + 44, (7 << 10) | 7);
        word(tar + 48, (shape - Base + 16) >> 5);
        word(shape, 16 << 24);
        word(shape + 4, 0x80008);
        std::fill_n(ram.begin() + (shape - Base + 16), 32, 255);
    }
    void ortho() {
        word(view + 16, 1);
        memory.put(view + 344, 1.f / 320);
        memory.put(view + 356, -1);
        memory.put(view + 364, -1.f / 224);
        memory.put(view + 372, 1);
        memory.put(view + 384, -.0001f);
        memory.put(view + 388, -1);
        memory.put(view + 400, 0);
        memory.put(view + 404, 1);
    }
};

void environmentAndFade() {
    ImmediateFixture f;
    f.sprites(); // 8x8 intensity texture, plus a second one with a bright right half
    constexpr auto map = f.tar + 3072, shape = f.shape + 3072;
    std::fill_n(f.ram.begin() + (f.shape - Base + 16), 32, 0x22);
    std::memcpy(f.ram.data() + (map - Base), f.ram.data() + (f.tar - Base), 88);
    std::memcpy(f.ram.data() + (shape - Base), f.ram.data() + (f.shape - Base), 16);
    f.word(map + 4, shape);
    f.word(map + 48, (shape - Base + 16) >> 5);
    f.word(map + 16, 1);
    f.word(map + 28, 1);
    for (unsigned i = 0; i < 32; ++i)
        f.ram[shape - Base + 16 + i] = i % 4 < 2 ? 0x44 : 0xff;
    f.memory.put(f.pos, -1);
    f.memory.put(f.pos + 4, -1);
    f.word(f.streams, UINT32_MAX);
    auto scene = makeScene({32, 32, 2});
    assert(scene);
    for (auto pc : {WorldEnvironment, WorldTwoUV, RigidFade1, RigidFade2, RigidEnvironment}) {
        const auto format = method(pc);
        const bool rigid = format.signedPosition;
        const auto layers = pc == WorldEnvironment ? 2u : format.fields - 3;
        const auto state = format.fields + 4;
        f.param(state, f.state);
        f.param(state + 1, f.tar);
        if (layers == 2)
            f.param(state + 2, map);
        const auto origin = state + 1 + layers;
        if (!rigid)
            f.param(origin, f.pos);
        const auto fog = origin + !rigid;
        f.param(fog, f.tint);
        f.param(fog + 1, f.streams);
        f.param(fog + 2, f.model);
        f.param(fog + 3, f.model);
        Fixture data(format);
        if (!rigid)
            for (unsigned i = 0; i < 4; ++i)
                for (unsigned k : {0u, 2u})
                    ++data.ram[512 + 6*i + k];
        data.word(Base + 640, 0x402010ff);
        auto capture = [&](Draw &d) {
            return drawState(f.memory, f.p, pc, format.fields, rigid, d);
        };
        auto pixel = [&](unsigned block, unsigned normal) {
            f.word(f.p + 12, block);
            data.word(Base + 576, normal);
            auto mesh = data.build();
            Draw d{};
            assert(capture(d) && d.count == layers);
            if (pc == WorldEnvironment) {
                assert(d.layers[1].sampler.u == 0 && d.layers[1].sampler.filter == 2);
                assert(d.layers[1].uv[0] == .5f && d.layers[1].uv[5] == -.5f);
            }
            PointLights lights;
            const bool points = !rigid && block == 4;
            assert(pointMaterial(d) == points);
            if (points)
                assert(pointLights(f.memory, f.params, d, lights) && !lights.count);
            assert(begin(*scene) && encode(*scene, mesh, d, f.ram, nullptr, points ? &lights : nullptr));
            std::array<uint32_t, 1024> pixels;
            SceneStats stats;
            assert(finish(*scene, stats, pixels) && !stats.skipped);
            return pixels[528];
        };
        if (pc == WorldEnvironment) {
            // A single UV stream, opposite X normals and clamped addition.
            assert(pixel(3, 0xc0000000) == texture::rgba(51, 26, 13, 34));
            assert(pixel(4, 0x40000000) == texture::rgba(128, 64, 32, 34));
            Draw invalid{};
            f.param(10, 0);
            assert(!capture(invalid));
        } else if (pc == RigidFade1 || pc == RigidFade2) {
            // Block 4 here still uses the camera light, never object lights.
            assert((pixel(3, 0x00004000) >> 24) == 12);
            assert((pixel(4, 0x0000c000) >> 24) == 0);
        } else {
            assert((pixel(3, 0x0000c000) >> 24) == 34);
        }
    }
}

void colors() {
    ImmediateFixture f;
    std::fill_n(f.ram.begin() + f.list, 992, 0);
    f.ram[f.list] = 0x98;
    f.ram[f.list + 1] = 1;
    f.ram[f.list + 2] = 236;
    for (unsigned i = 0; i < 492; ++i)
        f.ram[f.list + 3 + 2 * i] = i % 4;
    f.word(f.p + 44, 992);
    f.word(Base + 640, 0x202832ff);
    Draw d{};
    Mesh mesh;
    Skeleton light{};
    PointLights points;
    auto solid = [&](unsigned method) {
        d = {};
        return immediate::solid(f.memory, f.ram, f.sp, method, d, mesh, light, points);
    };
    assert(solid(immediate::MshColor));
    assert(!d.count && mesh.runs == 1 && mesh.vertices == 492);
    assert(component(mesh, 0, 0) == -1 && component(mesh, 491, 4) == 1);
    assert(component(mesh, 0, 12) == 0 && !std::memcmp(mesh.data() + 24, "\x20\x28\x32\xff", 4));
    f.word(f.p + 44, 960);
    assert(!solid(immediate::MshColor));
    f.word(f.p + 44, 992);
    f.ram[f.list + 3] = 255;
    assert(!solid(immediate::MshColor));
    f.ram[f.list + 3] = 0;
    assert(!solid(immediate::CptColor));
    f.param(7, f.model);
    assert(solid(immediate::CptColor) && component(mesh, 0, 0) == 255 && d.model[3] == 1);
    assert(solid(immediate::MshColor));
    auto scene = makeScene({32, 32, 2});
    std::array<uint32_t, 32 * 32> pixels;
    SceneStats stats;
    assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
    assert(finish(*scene, stats, pixels) && stats.colors == 1 && !stats.uploads);
    assert(pixels[528] == texture::rgba(64, 80, 100));

    // A missing normal in a lit color strip inherits the last mesh normal,
    // never the last value from a previous independent frame.
    f.word(f.p + 12, 4);
    f.memory.put(f.lights + 8, 1);
    f.memory.put(f.lights + 48, 1);
    assert(!solid(immediate::CptColor) && solid(immediate::MshColor));
    assert(begin(*scene) && encode(*scene, mesh, d, f.ram, &light));
    assert(finish(*scene, stats, pixels) && pixels[528] == texture::rgba(0, 0, 0));
    Fixture seed;
    seed.word(Base + 576, 0x00004000);
    auto textured = seed.build();
    Draw previous = d;
    previous.method = 0x801c8554;
    previous.block = 3;
    previous.count = 1;
    previous.layers[0].image = {2048, 0, 8, 8, 0, 1, 0, 0};
    previous.layers[0].sampler.filter = 2;
    previous.layers[0].uv = immediate::Identity;
    assert(begin(*scene) && encode(*scene, textured, previous, seed.ram));
    assert(encode(*scene, mesh, d, f.ram, &light) && finish(*scene, stats, pixels));
    assert(pixels[528] == texture::rgba(64, 0, 0) && !stats.actors);
    previous.block = 4;
    std::fill_n(seed.ram.begin() + 2048, 32, 255);
    seed.word(Base + 640, 0x204080ff);
    textured = seed.build();
    assert(begin(*scene) && !encode(*scene, textured, previous, seed.ram));
    assert(encode(*scene, textured, previous, seed.ram, &light));
    assert(finish(*scene, stats, pixels) && stats.skipped == 1 && !stats.actors);
    assert(pixels[528] == texture::rgba(64, 0, 0)); // vertex normal, no preceding draw
    f.param(2, 0);
    assert(!objectLights(f.memory, f.params, light));
    assert(begin(*scene) && encode(*scene, mesh, d, f.ram, &light));
    assert(finish(*scene, stats, pixels) && pixels[528] == texture::rgba(0, 0, 0));

    // Day of Infamy also draws untextured world strips with point lights.
    // The unsigned positions are relative to a separate origin. The list
    // follows the origin without the extra texture arguments.
    for (unsigned i = 0; i < 4; ++i)
        for (unsigned k : {0u, 2u})
            ++f.ram[512 + 6*i + k];
    f.param(2, f.model);
    f.param(7, f.pos);
    f.memory.put(f.pos, -1);
    f.memory.put(f.pos + 4, -1);
    f.param(8, f.streams);
    f.word(f.streams, 0x80000000);
    assert(!solid(immediate::CptColor));
    f.word(f.streams, UINT32_MAX);
    assert(solid(immediate::CptColor) && !points.count);
    f.word(f.streams, 0);
    f.word(f.streams + 4, UINT32_MAX);
    f.memory.put(f.lights, 50);
    f.memory.put(f.lights + 8, 0);
    f.memory.put(f.lights + 12, -1);
    f.memory.put(f.lights + 24, 512);
    assert(solid(immediate::CptColor) && points.count == 1);
    previous.block = 3;
    assert(begin(*scene) && encode(*scene, textured, previous, seed.ram));
    assert(encode(*scene, mesh, d, f.ram, nullptr, &points) && finish(*scene, stats, pixels));
    assert(pixels[528] == texture::rgba(164, 80, 100));
    assert(begin(*scene) && encode(*scene, mesh, d, f.ram, nullptr, &points));
    assert(finish(*scene, stats, pixels) && pixels[528] == texture::rgba(64, 80, 100));
}

// Drive Direct through the real sprite and font readers. Match the decoded
// Reference vertices as well as the original margin, so a shared no-op fails.
void ammoHud(bool text) {
    using enhanced::presentation::HudVertex;
    ImmediateFixture f;
    f.sprites();
    f.ortho();
    f.word(f.count, 4);
    constexpr unsigned font = Base + 2400, state = Base + 2600, shape = Base + 2800;
    constexpr unsigned palette = Base + 2900, glyph = Base + 3000, entry = Base + 3100;
    f.word(font + 28, shape - font);
    f.word(font + 32, 0xffffff7f);
    f.memory.put(font + 56, 1);
    f.memory.put(font + 60, 1);
    f.memory.put(font + 64, 1.f / 64);
    f.memory.put(font + 68, 1.f / 64);
    f.word(font + 124, state);
    f.word(state + 76, shape);
    f.word(state + 72, palette);
    f.word(shape, 0x19000000);
    f.word(shape + 4, 0x400040);
    f.word(palette, 0x31000000);
    f.word(palette + 4, 0x10001);
    f.word(glyph + 4, 0x00010001);

    auto check = [&](float x, unsigned n, bool move, bool name = false) {
        std::vector<HudVertex> reference;
        if (text) {
            const unsigned w = name ? 11 : 18, h = name ? 16 : 24;
            const float y = name ? 353.5f : 396.5f;
            f.word(glyph, ((w - 1) << 8) | (h - 1));
            const float u = .5f / 64, u1 = u + w / 64.f, v1 = u + h / 64.f;
            for (unsigned i = 0; i < n; ++i, x += w) {
                f.word(entry + i * 12, glyph);
                f.memory.put(entry + i * 12 + 4, x + .5f);
                f.memory.put(entry + i * 12 + 8, y + .5f);
                reference.insert(reference.end(), {{x, y, 0, 0x7fffffff, u, u},
                    {x + w, y, 0, 0x7fffffff, u1, u}, {x + w, y + h, 0, 0x7fffffff, u1, v1},
                    {x, y + h, 0, 0x7fffffff, u, v1}});
            }
        } else {
            for (unsigned i = 0; i < 4; ++i) {
                const float u = i / 2, v = i % 2;
                reference.push_back({x + 48 * u, 380 + 48 * v, 0, 0x80808080, u, v});
                f.memory.put(f.pos + 12 * i, reference.back().x);
                f.memory.put(f.pos + 12 * i + 4, reference.back().y);
                f.memory.put(f.uv + 8 * i, u);
                f.memory.put(f.uv + 8 * i + 4, v);
                f.word(f.tint + 4 * i, 0x80808080);
            }
        }
        const auto original = reference;
        const auto saved = f.ram;
        auto *bytes = reinterpret_cast<unsigned char *>(reference.data());
        assert(enhanced::presentation::anchorHud(f.session, bytes, reference.size()) == move);
        Draw draw{};
        Mesh mesh;
        assert(text ? immediate::text(f.memory, f.session, font, entry, n, draw, mesh) :
                      immediate::arrays(f.memory, f.session, f.sp, immediate::Textured, draw, mesh));
        assert(f.ram == saved && mesh.vertices == reference.size());
        const float delta = move ? 320 * (enhanced::play::widthFactor(f.session.activeAspect) - 1) : 0;
        for (unsigned i = 0; i < mesh.vertices; ++i) {
            constexpr unsigned stripOrder[]{1, 2, 0, 3};
            const auto j = text ? (i / 4) * 4 + stripOrder[i % 4] : i;
            const auto &v = reference[j];
            assert(component(mesh, i, 0) == v.x && v.x == original[j].x + delta);
            assert(component(mesh, i, 4) == v.y && component(mesh, i, 8) == v.z);
            assert(!std::memcmp(mesh.data() + i * mesh.src.format.stride() + 24, &v.color, 4));
            assert(component(mesh, i, 28) == v.u && component(mesh, i, 32) == v.v);
        }
    };
    for (int ratio : {0, 1, 2, 3}) {
        f.session.activeAspect = ratio;
        const bool wide = ratio != 0;
        f.session.wide = wide;
        if (text) {
            check(407.5f, 2, wide); // grenades
            check(469.5f, 2, wide); // clip
            check(553.5f, 3, wide); // reserve
            check(473.5f, 10, wide, true); // weapon name
            check(553.5f, 6, false); // reject whole run, even with a valid prefix
            check(300.5f, 2, false);
            check(553.5f, 41, false); // long strings bypass the HUD buffer
        } else {
            check(360, 1, wide);
            check(506, 1, wide);
            check(505, 1, false);
        }
    }
    f.session.pausedView = true;
    check(text ? 553.5f : 506, 1, false);
    f.session.pausedView = false;
    f.session.single = false;
    check(text ? 553.5f : 506, 1, false);
}

void sprites() {
    ImmediateFixture f;
    f.sprites();
    f.word(f.state, 0x90);
    f.word(f.count, 3);
    for (unsigned i = 0; i < 3; ++i) {
        f.memory.put(f.pos + 12 * i, i == 0 ? 72 : i == 1 ? 8 : 136);
        f.memory.put(f.pos + 12 * i + 4, i == 0 ? 384 : 320);
        f.memory.put(f.uv + 8 * i, i == 0 ? .5f : i == 1 ? 0 : 1);
        f.memory.put(f.uv + 8 * i + 4, i == 0 ? .5f : 0);
    }
    Draw draw{};
    Mesh mesh;
    auto read = [&](unsigned pc = immediate::Textured) {
        draw = {};
        return immediate::arrays(f.memory, f.session, f.sp, pc, draw, mesh);
    };
    assert(read() && !draw.orthographic && component(mesh, 0, 0) == 72);
    f.ortho();
    const auto saved = f.ram;
    assert(read() && draw.orthographic && mesh.vertices == 3);
    assert(std::abs(component(mesh, 0, 0) + 34.66667f) < .001f && saved == f.ram);
    f.session.wide = false;
    assert(read() && component(mesh, 0, 0) == 72 && draw.projection[1] == -1);
    f.session.wide = true;
    f.word(f.count, 4);
    assert(!read()); // list requires whole triangles
    f.word(f.state, 0x98);
    for (unsigned i = 0; i < 4; ++i) {
        f.memory.put(f.pos + 12 * i, i < 2 ? 0 : 640);
        f.memory.put(f.pos + 12 * i + 4, i % 2 ? 64 : 0);
        f.word(f.tint + 4 * i, 0x808080c0);
    }
    enhanced::presentation::panel = {64, 76, 9};
    assert(read() && component(mesh, 0, 4) == 9 && component(mesh, 1, 4) == 76);
    assert(f.memory.number(f.pos + 4) == 0 && f.memory.number(f.pos + 16) == 64);
    // Both strips can be submitted on the same frame, in either aspect.
    for (unsigned i = 0; i < 4; ++i)
        f.memory.put(f.pos + 12 * i + 4, i % 2 ? 448 : 307);
    enhanced::presentation::dialogue = {393, 425};
    for (bool wide : {true, false}) {
        f.session.wide = wide;
        assert(read() && component(mesh, 0, 4) == 393 && component(mesh, 1, 4) == 425);
        assert(f.memory.number(f.pos + 4) == 307 && f.memory.number(f.pos + 16) == 448);
    }
    f.session.wide = true;
    enhanced::presentation::dialogue = {};
    assert(read() && component(mesh, 0, 4) == 307 && component(mesh, 1, 4) == 448);
    enhanced::presentation::panel = {};
    f.word(f.p + 24, 2);
    for (unsigned i = 0; i < 4; ++i) {
        f.memory.put(f.pos + 12 * i, i % 2 ? 640 : 0);
        f.memory.put(f.pos + 12 * i + 4, i < 2 ? 0 : 448);
        f.memory.put(f.pos + 12 * i + 8, 1);
        f.word(f.tint + 4 * i, 0x405060ff);
    }
    assert(read(immediate::Gouraud) && !draw.count && component(mesh, 0, 0) < -106);
    auto scene = makeScene({32, 32, 2});
    SceneStats stats;
    std::array<uint32_t, 1024> pixels;
    assert(scene && begin(*scene) && encode(*scene, mesh, draw, f.ram));
    assert(finish(*scene, stats, pixels) && stats.hud == 1 && stats.arrays == 1);
    assert(std::ranges::all_of(pixels, [](auto x) { return x == texture::rgba(64, 80, 96); }));
    f.word(f.p + 24, 3);
    f.memory.put(f.pos + 8, 0);
    assert(read() && component(mesh, 0, 0) == 0); // textured quad stays centered
    assert(begin(*scene) && encode(*scene, mesh, draw, f.ram));
    assert(finish(*scene, stats, pixels) && !pixels[0] && pixels[528] == texture::rgba(64, 80, 96));
    f.word(f.count, MaxVertices + 1);
    assert(!read());
    f.word(f.count, 4);
    f.word(f.uv, 0x7fc00000);
    assert(!read());
    f.word(f.uv, 0);
    f.word(f.streams + 8, 0);
    assert(!read());
}

void particleInputs() {
    static_assert(ParticleVertex == 0x80060e3c && ParticleVertex < 0x80060eb0);
    Fixture f;
    f.ram.resize(0x300000);
    f.memory.ram = f.ram.data();
    constexpr unsigned sp = Base + 6000;
    ParticleBatch batch;
    batch.owner = Base;
    Mesh &mesh = batch.mesh;
    assert(immediate::allocate(mesh, 8, 4, true));
    mesh.vertices = mesh.runs = 0;
    // Non-axis-aligned billboard. At 2^24, (x+1)+1 is still x in single
    // precision. Adding both axes first would move it two units.
    constexpr float center[]{16777216, -4.25f, 7}, a[]{1, .75f, -2.5f}, b[]{1, 2, .5f};
    constexpr float positions[4][3]{{16777216, -3, 10}, {16777216, -1.5f, 5},
                                    {16777215, -5.5f, 4}, {16777214, -7, 9}};
    constexpr float colors[]{6.9f, 275.25f, -11.75f, 255.5f};
    constexpr std::array<uint8_t, 4> tint{6, 19, 245, 255};
    for (unsigned i = 0; i < 3; ++i) {
        f.memory.put(sp + 752 + i * 4, center[i]);
        f.memory.put(sp + 768 + i * 4, a[i]);
        f.memory.put(sp + 784 + i * 4, b[i]);
    }
    for (unsigned i = 0; i < 4; ++i) {
        f.memory.put(sp + 720 + i * 4, colors[i]);
        const auto v = ParticleVertices + 32 * i;
        // Old positions are invalid. Only UVs predate the first store.
        f.word(v, 0x7fc00000);
        f.memory.put(v + 16, i * .25f);
        f.memory.put(v + 20, 1.f - i * .125f);
    }
    const auto before = f.ram;
    assert(!batch.append(f.memory, sp + 1) && !batch.append(f.memory, 0x81800000 - 792));
    assert(batch.append(f.memory, sp));
    assert(mesh.vertices == 4 && mesh.runs == 1 && mesh.strips[0].count == 4 && before == f.ram);
    constexpr unsigned order[]{1, 2, 0, 3};
    for (unsigned i = 0; i < 4; ++i) {
        ParticleBatch::Corner corner;
        std::memcpy(&corner, mesh.data() + i * sizeof(corner), sizeof(corner));
        const unsigned v = order[i];
        assert(!std::memcmp(positions[v], corner.position, 12) && corner.tint == tint);
        assert(corner.uv[0] == v * .25f && corner.uv[1] == 1.f - v * .125f);
    }
    for (unsigned addr : {sp + 724, sp + 752, sp + 772, sp + 792, ParticleVertices + 116}) {
        const auto save = f.memory.word(addr);
        f.word(addr, 0x7fc00000);
        assert(!batch.append(f.memory, sp) && mesh.vertices == 4 && mesh.runs == 1);
        f.word(addr, save);
    }
    f.memory.put(sp + 732, 0x1p31f);
    assert(!batch.append(f.memory, sp) && mesh.vertices == 4 && mesh.runs == 1);
}

void particlePackets() {
    using enhanced::gather::particleStore;
    // Only the byte tint and float XYZ/UV stores in this loop target the port.
    assert(particleStore(0x80060eb0, 0xd3ba8000) == 4);
    constexpr unsigned tintStore = 0x80060f54;
    assert(!particleStore(ParticleVertex, 0x993a8000));
    assert(particleStore(tintStore, 0x993a8000) == 1);
    assert(particleStore(ParticleEnd - 4, 0xd01a8000) == 4);
    assert(!particleStore(0x80060eac, 0xd3ba8000));
    assert(!particleStore(ParticleEnd, 0xd01a8000));
    assert(!particleStore(tintStore + 1, 0x993a8000));
    for (auto bad : {0x993b8000u, 0x993a8001u, 0x9d3a8000u, 0x913a8000u, 0xd43a8000u})
        assert(!particleStore(tintStore, bad));

    uint8_t vertices[128]{}, packet[96]{};
    const std::array<uint8_t, 4> tint{6, 19, 245, 255};
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned b = 0; b < 24; ++b) {
            const auto value = uint8_t(i * 24 + b);
            vertices[32 * i + b] = value;
            packet[24 * i + b] = b >= 12 && b < 16 ? tint[b - 12] : value;
        }
    }
    Mesh mesh;
    assert(immediate::allocate(mesh, 4, 4, true));
    constexpr unsigned strip[]{2, 0, 1, 3};
    for (unsigned i = 0; i < 4; ++i) {
        auto *v = mesh.storage.get() + strip[i] * ParticleBatch::Stride;
        for (unsigned j = 0; j < 12; ++j)
            v[j] = vertices[32 * i + (j ^ 3)];
        std::memcpy(v + 24, tint.data(), 4);
        for (unsigned j = 0; j < 8; ++j)
            v[28 + j] = vertices[32 * i + 16 + (j ^ 3)];
    }
    // All valid spill lengths, aligned and wrapped FIFO tails. A mismatched
    // byte in any position, including each color component, must be detected.
    for (unsigned spill = 0; spill < 32; ++spill) {
        for (unsigned write : {32u, 64u, 128u}) {
            uint8_t ram[160]{}, partial[32]{};
            auto at = [&](unsigned b) -> uint8_t & {
                const unsigned offset = b + spill;
                return offset >= 96 ? partial[offset - 96] :
                    ram[32 + (write - 32 + 128 - 96 + offset) % 128];
            };
            for (unsigned i = 0; i < 96; ++i)
                at(i) = packet[i];
            auto check = [&] {
                return packetMatches(mesh, vertices, tint, ram, 32, 128, write, partial, spill);
            };
            assert(check());
            for (unsigned i = 0; i < 96; ++i) {
                // Corrupt the native strip while guest vertices and packet
                // still agree, then independently corrupt the guest packet.
                const auto j = i % 24;
                auto &byte = mesh.storage[strip[i / 24] * ParticleBatch::Stride + j + (j >= 12 ? 12 : 0)];
                byte ^= 1;
                assert(!check());
                byte ^= 1;
                at(i) ^= 1;
                assert(!check());
                at(i) ^= 1;
            }
            assert(!packetMatches(mesh, vertices, tint, ram, 32, 128, write, partial, 32));
            assert(!packetMatches(mesh, vertices, tint, ram, 32, 128, write, partial, ~uintptr_t{}));
        }
    }
}

void particleGeometry() {
    ImmediateFixture f;
    f.sprites();
    f.param(3, f.pos);
    f.param(4, f.tint); // signed 2.14 normal, not a vertex tint
    f.param(5, f.uv);
    f.param(6, f.tar);
    f.param(7, f.state);
    f.word(f.p + 16, 0); // no volatile sprite array
    f.word(f.count, 4);
    std::fill_n(f.ram.begin() + (f.shape - Base + 16), 32, 0x77);
    for (unsigned i = 0; i < 4; ++i) {
        f.memory.put(f.pos + 12 * i, i & 1 ? 1 : -1);
        f.memory.put(f.pos + 12 * i + 4, i & 2 ? 1 : -1);
        f.memory.put(f.uv + 8 * i, i & 1);
        f.memory.put(f.uv + 8 * i + 4, i >> 1);
    }
    f.word(f.tint, 0xc0002000);
    f.word(f.tint + 4, 0x10000000);
    f.word(f.tint + 8, 0x4000c000);
    Draw d{};
    Mesh mesh;
    auto read = [&] {
        d = {};
        return immediate::particleGeometry(f.memory, f.session, f.sp, d, mesh);
    };
    const auto saved = f.ram;
    assert(immediate::method(0x801d951c) && !immediate::method(0x801d9520));
    assert(read() && d.method == 0x801d951c && d.count == 1 && !d.orthographic && saved == f.ram);
    assert(mesh.runs == 1 && mesh.vertices == 4 && mesh.strips[0].count == 4);
    assert(component(mesh, 0, 12) == -1 && component(mesh, 0, 16) == .5f && component(mesh, 0, 20) == .25f);
    assert(component(mesh, 1, 16) == 1 && component(mesh, 1, 20) == -1);
    assert(component(mesh, 3, 28) == 1 && component(mesh, 3, 32) == 1);
    auto render = [&] {
        for (unsigned samples : {1u, 2u}) {
            auto scene = makeScene({32, 32, samples});
            SceneStats stats;
            std::array<uint32_t, 1024> pixels;
            assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
            assert(finish(*scene, stats, pixels) && stats.triangles == 2 && stats.arrays == 1);
            assert(std::ranges::all_of(pixels, [](auto v) { return v == texture::rgba(119, 119, 119, 119); }));
        }
    };
    render();
    f.word(f.state, 0x90);
    assert(!read()); // incomplete triangle
    f.word(f.count, MaxVertices + 1);
    assert(!read());
    f.word(f.p + 188, 0);
    f.word(f.p + 144, 1);
    f.word(f.p + 124, 0);
    f.word(f.p + 44, 32);
    const uint8_t indices[]{
        0x90,0,3, 0,0,0,2, 1,0,0,1, 2,0,0,0,
        0x90,0,3, 2,0,0,0, 1,0,0,1, 3,0,1,3, 0,0};
    std::memcpy(f.ram.data() + f.list, indices, sizeof(indices));
    assert(read() && mesh.vertices == 6 && mesh.runs == 2);
    assert(component(mesh, 0, 32) == 1 && mesh.strips[1].normal[2] == -1);
    render();
    f.ram[f.list + 31] = 1;
    assert(!read());
    f.ram[f.list + 31] = 0;
    f.ram[f.list + 17] = 6;
    assert(!read());
    f.ram[f.list + 17] = 3;
    f.ram[f.list + 3] = 255;
    assert(!read());
    f.ram[f.list + 3] = 0;
    f.ram[f.list + 5] = 1;
    f.param(4, 0x817ffff8);
    assert(!read());
    f.param(4, f.tint);
    f.word(f.uv, 0x7fc00000);
    assert(!read());
}

void glyphs() {
    Fixture f;
    enhanced::Session session{};
    constexpr unsigned font = Base + 2400, state = Base + 2600, shape = Base + 2800;
    constexpr unsigned palette = Base + 2900, glyph = Base + 3000, entry = Base + 3100;
    f.word(font + 28, shape - font);
    f.word(font + 32, 0x80ffffff);
    f.memory.put(font + 56, 80);
    f.memory.put(font + 60, 112);
    f.memory.put(font + 64, .25f);
    f.memory.put(font + 68, .125f);
    f.word(font + 124, state);
    f.word(state + 76, shape);
    f.word(state + 72, palette);
    f.word(shape, 0x19000000);
    f.word(shape + 4, 0x80004);
    f.word(palette, 0x31000000);
    f.word(palette + 4, 0x10001);
    f.word(palette + 16, 0xf8000000);
    f.word(glyph, 0x703);
    f.word(glyph + 8, 0x00ff0100);
    f.word(entry, glyph);
    f.memory.put(entry + 4, 80.5f);
    f.memory.put(entry + 8, -111.5f);
    Draw draw{};
    Mesh mesh;
    const auto saved = f.ram;
    auto read = [&](unsigned n = 1) {
        draw = {};
        return immediate::text(f.memory, session, font, entry, n, draw, mesh);
    };
    assert(read() && f.ram == saved && draw.orthographic && mesh.vertices == 4);
    assert(component(mesh, 0, 0) == 640 && component(mesh, 0, 4) == 0);
    assert(component(mesh, 3, 0) == 0 && component(mesh, 3, 4) == 448);
    assert(component(mesh, 3, 28) == -.0625f && component(mesh, 3, 32) == .875f);
    auto scene = makeScene({32, 32, 2});
    SceneStats stats;
    std::array<uint32_t, 1024> pixels;
    assert(scene && begin(*scene) && encode(*scene, mesh, draw, f.ram));
    assert(finish(*scene, stats, pixels) && stats.glyphs == 1 && stats.hud == 1);
    assert(std::ranges::all_of(pixels, [](auto v) { return v == texture::rgba(128, 0, 0); }));
    // Scale a half-opaque IA8 glyph by the text fade. Both factors
    // independently clear 16. Only their rounded product is tested.
    f.word(palette, 0x30000000);
    f.word(palette + 16, 0x80ff0000);
    for (unsigned samples : {1u, 2u}) {
        auto faded = makeScene({32, 32, samples});
        for (unsigned alpha : {30u, 32u, 34u}) {
            f.word(font + 32, 0xffffff00 | alpha);
            assert(read());
            assert(faded && begin(*faded) && encode(*faded, mesh, draw, f.ram));
            assert(finish(*faded, stats, pixels));
            const unsigned level = alpha == 34 ? 17 : 0;
            assert(std::ranges::all_of(pixels, [=](auto v) {
                return v == texture::rgba(level, level, level, level);
            }));
        }
    }
    assert(!read(0) && !read(MaxVertices / 4 + 1));
    f.word(entry, Base + 0x1800000 - 8);
    assert(!read());
    f.word(entry, glyph);
    f.word(palette + 4, 257 << 16);
    assert(!read());
    f.word(palette + 4, 0x10001);
    f.word(font + 124, 0);
    assert(!read());
}

// Full-screen quads with per-draw immutable data. All guest buffers and
// Mesh instances have been destroyed before either Metal submission.
void particleReplay() {
    using texture::rgba;
    Draw d{};
    d.method = ParticleVertex;
    d.depth = 7;
    d.count = 1;
    d.blend = 1;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    auto &l = d.layers[0];
    l.image = {2048, 0, 4, 4, 3, 1, 0, 0}; // IA8
    l.sampler.filter = 2;
    l.uv = immediate::Identity;
    auto add = [&](Scene &scene, Draw draw, uint32_t color, unsigned alpha, bool mixed = false) {
        Mesh mesh;
        assert(immediate::allocate(mesh, 4, 4, true));
        for (unsigned j = 0; j < 4; ++j)
            assert(immediate::write(mesh, j, {j % 2 ? 1.f : -1.f, j < 2 ? -1.f : 1.f, 0,
                                              mixed && !j ? 0u : color, .5f, .5f}));
        Fixture f;
        for (unsigned i = 0; i < 16; ++i) {
            f.ram[2048 + 2 * i] = alpha;
            f.ram[2049 + 2 * i] = 255;
        }
        assert(encode(scene, mesh, draw, f.ram));
    };
    for (auto samples : {1u, 2u}) {
        auto scene = makeScene({32, 32, samples}, nullptr, Output::CompareRGB);
        assert(scene && begin(*scene));
        add(*scene, d, rgba(127, 0, 0, 128), 255);
        assert(clearDepth(*scene));
        add(*scene, d, rgba(0, 127, 0, 128), 0);
        // The general shader maps this rounded alpha of 1 to 0.
        add(*scene, d, rgba(0, 127, 0, 1), 128);
        Draw glow = d;
        glow.blend = 2;
        add(*scene, glow, rgba(0, 0, 64, 128), 255);
        std::array<uint32_t, 1024> pixels;
        SceneStats stats;
        assert(finish(*scene, stats, pixels));
        assert(stats.draws == 4 && stats.fastQuads == 4 && stats.clears == 1);
        assert(stats.replayDraws == 4 && !stats.changedRGB && stats.uploads == 4);
        for (auto p : pixels)
            assert((p & 0xffffff) == (rgba(254, 0, 128) & 0xffffff));
        // An invisible billboard can be culled. A single zero vertex
        // or non-identity texture transform needs the general pipeline.
        assert(begin(*scene));
        add(*scene, d, rgba(0, 0, 127, 0), 255);
        add(*scene, d, rgba(127, 0, 0), 255, true);
        auto mapped = d;
        mapped.layers[0].uv[3] = .125f;
        add(*scene, mapped, rgba(0, 127, 0, 0), 255);
        assert(finish(*scene, stats, pixels));
        assert(stats.draws == 3 && stats.fastQuads == 1 && !stats.changedRGB);
        assert(std::ranges::any_of(pixels, [](auto p) { return (p & 255) != 0; }));
        // None of these states permits ignoring a zero-alpha fragment.
        assert(begin(*scene));
        auto test = d;
        test.writeDepth = true;
        add(*scene, test, rgba(0, 0, 0), 0);
        test = d;
        test.testAlpha = true;
        add(*scene, test, rgba(255, 0, 0), 0);
        test = d;
        test.blend = 0;
        add(*scene, test, rgba(0, 127, 0), 0);
        test = d;
        test.fog = true;
        add(*scene, test, rgba(127, 0, 0), 0);
        assert(finish(*scene, stats, pixels) && !stats.fastQuads && stats.replayDraws == 4);
        assert(!stats.changedRGB && (pixels[0] & 0xffffff) == (rgba(0, 254, 0) & 0xffffff));
        assert(!finish(*scene, stats, pixels));
        assert(begin(*scene) && !finish(*scene, stats, {}));
        // An RGBA consumer must still see alpha overwritten by a transparent draw.
        scene = makeScene({32, 32, samples});
        assert(scene && begin(*scene));
        add(*scene, d, rgba(127, 0, 0), 255);
        add(*scene, d, rgba(0, 127, 0), 0);
        assert(finish(*scene, stats, pixels) && !stats.fastQuads && !stats.replayDraws);
        assert(pixels[0] == rgba(254, 0, 0, 0));
    }
}

// Compare the production Metal conversions to the original round()
// and wide fog math at each transition, including the floats on either side.
void channelRounding(id<MTLDevice> device) {
    std::string code = shader;
    code += R"metal(
kernel void checkChannels(device const float4 *values [[buffer(0)]],
                          device uint *errors [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    float4 v = values[i];
    uint failure = any(channel8(v) != ushort4(round(v * 255.f)));
    int3 color = int3(255, 0, 255), fog = int3(0, 255, 255);
    for (uint j = 0; j < 4; ++j) {
        int w = int(round(saturate(v[j]) * 256.f));
        int3 ref = (color * (256 - w) + fog * w) >> 8;
        failure |= any(mixFog(ushort3(color), ushort3(fog), v[j]) != ushort3(ref)) ? 2u : 0u;
    }
    errors[i] = failure;
}
)metal";
    auto library = [device newLibraryWithSource:[NSString stringWithUTF8String:code.c_str()]
                                        options:nil error:nullptr];
    auto pipeline = [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"checkChannels"]
                                                         error:nullptr];
    assert(pipeline);
    std::vector<std::array<float, 4>> values;
    for (unsigned scale : {255, 256}) {
        for (unsigned i = 0; i < scale; ++i) {
            float mid = (i + .5f) / scale;
            values.push_back({std::nextafter(mid, 0.f), mid, std::nextafter(mid, 1.f), float(i) / scale});
        }
    }
    values.push_back({0, 1, .5f, 1.f/255});
    auto src = [device newBufferWithBytes:values.data() length:values.size() * sizeof(values[0])
                                  options:MTLResourceStorageModeShared];
    auto dst = [device newBufferWithLength:values.size() * sizeof(unsigned) options:MTLResourceStorageModeShared];
    auto cmd = [[device newCommandQueue] commandBuffer];
    auto encoder = [cmd computeCommandEncoder];
    [encoder setComputePipelineState:pipeline];
    [encoder setBuffer:src offset:0 atIndex:0];
    [encoder setBuffer:dst offset:0 atIndex:1];
    [encoder dispatchThreadgroups:MTLSizeMake(values.size() / 32, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
    [encoder endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    assert(cmd.status == MTLCommandBufferStatusCompleted);
    for (unsigned i = 0; i < values.size(); ++i)
        assert(!static_cast<unsigned *>(dst.contents)[i]);
}

// Exercise the signed 24-bit transition, negative fractional coordinates
// and ordinary bilinear sampling against the integer general material.
void particleCoordinates() {
    Fixture f;
    Draw d{};
    d.method = ParticleVertex;
    d.depth = 7;
    d.count = d.blend = 1;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    auto &l = d.layers[0];
    l.image = {2048, 0, 4, 4, 3, 1, 0, 0};
    l.uv = immediate::Identity;
    for (unsigned i = 0; i < 16; ++i) {
        f.ram[2048 + 2*i] = i == 5 ? 0 : 255;
        f.ram[2049 + 2*i] = i * 13 + 10;
    }
    auto scene = makeScene({32, 32, 2}, nullptr, Output::CompareRGB);
    assert(scene);
    auto sample = [&](float u, float v, float span = 0.f, bool bounded = true) {
        Mesh mesh;
        assert(immediate::allocate(mesh, 4, 4, true));
        for (unsigned j = 0; j < 4; ++j)
            assert(immediate::write(mesh, j, {j % 2 ? 1.f : -1.f, j < 2 ? -1.f : 1.f, 0,
                                              texture::rgba(128, 128, 128), u + (j % 2) * span,
                                              v + (j / 2) * span}));
        SceneStats stats{};
        std::array<uint32_t, 1024> pixels;
        assert(begin(*scene) && encode(*scene, mesh, d, f.ram));
        assert(finish(*scene, stats, pixels));
        assert(stats.fastQuads == unsigned(bounded) && stats.replayDraws == 1 && !stats.changedRGB);
        return pixels[512] & 255u;
    };
    l.sampler.filter = 1;
    constexpr float edge = 16384.f, step = 1.f / 512;
    assert(sample(edge - step, 0, 0, false) != sample(edge, 0, 0, false));
    assert(sample(0, -edge - step, 0, false) != sample(0, -edge, 0, false));
    assert(sample(edge * 2 + .375f, .375f, 0, false) == 0);
    sample(-32, 32);
    sample(0, 32, step, false);
    sample(-32, 0, -step, false);
    l.sampler.filter = 2;
    for (unsigned mode : {0u, 1u, 2u}) {
        l.sampler.u = l.sampler.v = mode;
        sample(-.3181f, .2317f, 1.1485f);
        sample(.2291f, -.2258f, -.6192f);
    }
}

#include "eagl_objects.hpp"

// Cover every pair of 7-bit fractional texture coordinates on actual
// filtered IA8 samples. A buffer of float inputs alone does not exercise
// contraction differences between the particle and general fragment stages.
void filteredParticleChannels() {
    Fixture f;
    Draw d{};
    d.method = ParticleVertex;
    d.depth = 7;
    d.count = 1;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    auto &l = d.layers[0];
    l.image = {2048, 0, 4, 4, 3, 1, 0, 0};
    l.uv = immediate::Identity;
    l.sampler.filter = 2;
    for (unsigned i = 0; i < 16; ++i) {
        f.ram[2048 + 2*i] = (37 * i + 11) & 255;
        f.ram[2049 + 2*i] = (97 * i + 13) & 255;
    }
    constexpr unsigned side = 4 * 128;
    auto scene = makeScene({side, side, 2}, nullptr, Output::CompareRGB);
    std::vector<uint32_t> pixels(side * side);
    for (unsigned blend : {1u, 2u}) {
        d.blend = blend;
        Mesh mesh;
        assert(immediate::allocate(mesh, 4, 4, true));
        for (unsigned j = 0; j < 4; ++j)
            assert(immediate::write(mesh, j, {j % 2 ? 1.f : -1.f, j < 2 ? -1.f : 1.f, 0,
                texture::rgba(252, 78, 78, 200), float(j % 2), float(j / 2)}));
        assert(scene && begin(*scene) && encode(*scene, mesh, d, f.ram));
        SceneStats stats{};
        assert(finish(*scene, stats, pixels));
        assert(stats.fastQuads == 1 && stats.replayDraws == 1 && !stats.changedRGB);
        assert((pixels[0] & 0xffffff) != (pixels.back() & 0xffffff));
        fogParticleChannels(f, mesh, d, side, pixels);
    }
}

void historySampling() {
    Fixture f;
    Draw d{};
    d.depth = 7;
    d.method = immediate::Gouraud;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    constexpr unsigned w = 640, h = 448;
    for (bool half : {false, true}) {
        auto scene = makeScene({w, h, 2, true}, nullptr, Output::Private);
        assert(scene);
        for (unsigned pass : {0u, 1u}) {
            Mesh mesh;
            assert(immediate::allocate(mesh, 4, 4, false));
            // White in the lower right quadrant, then black everywhere.
            for (unsigned j = 0; j < 4; ++j) {
                float x = j % 2 ? 1.f : (pass ? -1.f : 0.f);
                float y = j < 2 ? -1.f : (pass ? 1.f : 0.f);
                assert(immediate::write(mesh, j, {x, y, 0, pass ? 0xff000000u : 0xffffffffu, 0, 0}));
            }
            assert(begin(*scene) && encode(*scene, mesh, d, f.ram));
            assert(setBlur(*scene, {4, pass * 224, half}));
            SceneStats stats;
            assert(finish(*scene, stats, {}) && stats.historyBlends == pass);
        }
        std::vector<uint32_t> pixels(w * h);
        assert(drain(*scene).completed == 2 && copyResolved(*scene, pixels));
        // At the last dark pixel the fraction of white is 10/128
        // at full size or 37/128 at half size, before 224/255 alpha.
        auto check = [&](unsigned index, unsigned fraction) {
            const int texel = int(std::round(fraction * 255.f / 128));
            const int expected = int(std::round(texel * 224.f / 255));
            assert(std::abs(int(pixels[index] & 255) - expected) <= 1);
        };
        check(300 * w + 319, half ? 37 : 10);
        check(223 * w + 400, half ? 37 : 10);
        check(300 * w + 318, 0);
        check(300 * w + 322, 128);
    }
}

void history() {
    Fixture f;
    auto context = Base + 1024;
    auto p = context + 56;
    Blur b;
    assert(!readBlur(f.memory, 0, b));
    assert(readBlur(f.memory, context, b) && !b.texture);
    constexpr unsigned tar = Base + 2048, shape = Base + 3056;
    f.word(p + 148, tar);
    f.memory.put(p + 28, 640);
    f.memory.put(p + 32, 448);
    f.memory.put(p + 152, .5f);
    assert(!readBlur(f.memory, context, b)); // missing SHAPE
    f.word(tar + 4, shape);
    f.word(tar + 8, 1);
    f.word(tar + 16, 2);
    auto image = [&](unsigned w, unsigned h, unsigned fmt, unsigned offset = 16) {
        f.word(tar + 12, fmt);
        f.word(tar + 44, (fmt << 20) | ((h - 1) << 10) | (w - 1));
        f.word(tar + 48, (shape - Base + offset) >> 5);
        f.word(shape, (16 + fmt) << 24);
        f.word(shape + 4, (w << 16) | h);
        f.word(shape + 12, offset == 16 ? 0 : 0x10000000);
        f.word(shape + 16, offset);
    };
    image(640, 448, 4);
    assert(readBlur(f.memory, context, b) && b.texture == tar && !b.alpha && b.pixels == shape + 16);
    f.word(p + 156, 1);
    f.word(p + 160, 1);
    assert(!readBlur(f.memory, context, b)); // stale dimensions
    image(320, 224, 6);
    assert(!readBlur(f.memory, context, b)); // non-RGB565
    image(320, 224, 4, Base + 0x17fffe0 - shape);
    assert(!readBlur(f.memory, context, b)); // starts in MEM1 but would run past its end
    image(320, 224, 4, 48);
    assert(readBlur(f.memory, context, b) && b.alpha == 112 && b.half && b.pixels == shape + 48);
    f.memory.put(p + 152, .001f);
    assert(readBlur(f.memory, context, b) && b.texture && !b.alpha);
    f.memory.put(p + 152, 2);
    assert(!readBlur(f.memory, context, b));
    f.memory.put(p + 152, 0);
    assert(readBlur(f.memory, context, b) && !b.texture);

    Mesh mesh;
    assert(immediate::allocate(mesh, 4, 4, false));
    Draw d{};
    d.depth = 7;
    d.method = immediate::Gouraud;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    for (unsigned samples : {1, 2}) {
        auto scene = makeScene({33, 32, samples}, nullptr, Output::Private);
        std::vector<uint32_t> pixels(33 * 32);
        unsigned count = 0;
        auto draw = [&](uint32_t color, Blur blur, bool blended) {
            mesh.gpu.reset();
            for (unsigned j = 0; j < 4; ++j)
                assert(immediate::write(mesh, j, {j % 2 ? 1.f : -1.f, j < 2 ? -1.f : 1.f, 0, color, 0, 0}));
            assert(scene && begin(*scene));
            assert(encode(*scene, mesh, d, f.ram));
            assert(setBlur(*scene, blur));
            SceneStats stats;
            assert(finish(*scene, stats, {}));
            assert(stats.historyCopies == bool(blur.texture) && stats.historyBlends == blended);
            assert(drain(*scene).completed == ++count);
            assert(copyResolved(*scene, pixels));
            const auto rgb = pixels.front() & 0xffffff;
            for (auto v : pixels)
                assert((v & 0xffffff) == rgb);
            return rgb;
        };
        const auto red = texture::rgba(248, 0, 0);
        const auto black = texture::rgba(0, 0, 0);
        // The red channel becomes 255 in the RGB565 history, then
        // contributes exactly 112 at the game's 0.5 blur setting.
        assert(draw(red, {4, 112, true}, false) == 248);
        assert(draw(black, {4, 112, true}, true) == 112);
        assert(draw(black, {4, 112, false}, false) == 0);
        assert(draw(red, {4, 0, false}, false) == 248);
        assert(draw(black, {8, 112, false}, false) == 0);
        assert(draw(red, {8, 0, false}, false) == 248);
        assert(draw(black, {8, 112, false}, true) == 112);
        // SwapShape can change the backing storage without replacing the TAR.
        assert(draw(red, {8, 0, false, Base + 32}, false) == 248);
        assert(draw(black, {8, 112, false, Base + 64}, false) == 0);
        assert(draw(red, {8, 0, false, Base + 64}, false) == 248);
        assert(draw(black, {8, 112, false, Base + 64}, true) == 112);
        assert(draw(red, {}, false) == 248);
        assert(draw(black, {8, 112, false}, false) == 0);

        // With true color the history must keep red at 248 rather than
        // expanding it to 255. Exercise both the full and half-size copy.
        scene = makeScene({33, 32, samples, true}, nullptr, Output::Private);
        count = 0;
        for (bool half : {false, true}) {
            assert(draw(red, {8, 0, half}, false) == 248);
            assert(draw(black, {8, 112, half}, true) == 109);
        }
    }
}

void isolate() {
    auto &c = localCache();
    c = std::make_unique<Cache>();
    c->sync(3, 1);
    Fixture f;
    const auto src = f.source();
    auto *mesh = c->prepare(src, f.ram);
    assert(mesh);
    c->enqueue(*mesh).valid = true;
    const auto *p = f.ram.data() + src.address;
    auto skip = [&] {
        return c->bypassList(Base + src.address, p, src.size, src.indexBytes(), f.ram);
    };
    c->stream.active = true;
    assert(!c->stream.done(89) && c->stream.done(90));
    c->stream.historyLive = true;
    assert(c->stream.done(90)); // ordinary private benchmark
    c->stream.checkRestore = true;
    assert(!c->stream.done(90) && !c->stream.done(209) && c->stream.done(210));
    c->stream.historyLive = false;
    assert(c->stream.done(93));
    c->stream.window = 489;
    assert(!c->stream.done(488) && c->stream.done(489));
    c->stream.historyLive = true;
    assert(!c->stream.done(608) && c->stream.done(609));
    c->stream.historyLive = false;
    assert(!isolatedStream() && !skip());
    c->stream.isolated = true;
    assert(bool(isolatedStream()) == (mode() == Mode::Verify));
    assert(!c->bypassList(src.address, p + 1, src.size, src.indexBytes(), f.ram));
    assert(!c->bypassList(src.address, p, src.size + 32, src.indexBytes(), f.ram));
    assert(skip() == mesh->cycles() && !skip());
    assert(c->stream.lists == 1 && c->stream.vertices == 6);
    c->prepare(src, f.ram);
    assert(!c->bypassList(src.address, p, src.size, src.indexBytes() + 1, f.ram));
    c->prepare(src, f.ram);
    f.ram[src.address] = 0x61; // now contains a state command
    assert(!skip() && c->stream.lists == 1);
    f.ram[src.address] = 0x98;
    c->prepare(src, f.ram);
    c->enqueue(*mesh).valid = true;
    c->clearPending();
    assert(!skip() && !c->current && !mesh->firstDraw && !mesh->lastDraw);
    c->sync(4, 2);
    assert(!isolatedStream() && !c->stream.active && !c->stream.lists);
}

void directGeometry() {
    auto cache = std::make_unique<Cache>();
    Fixture f;
    auto src = f.source();
    cache->sync(1, 1);
    cache->fifo.boundary(true, 0);
    for (unsigned i = 0; i < 10; ++i)
        assert(cache->prepare(src, f.ram));
    assert(!cache->claim(src.address, src.size, f.ram));
    cache->fifo.boundary(false, 0);
    auto *mesh = cache->prepare(src, f.ram);
    cache->enqueue(*mesh).valid = true;
    assert(cache->claim(src.address, src.size, f.ram) == mesh && cache->current);
    assert(!cache->claim(src.address, src.size, f.ram));
}

void scrollHistory() {
    Fixture f;
    Mesh mesh = f.build();
    Draw d{};
    d.method = 0x801b7e68; // Cpt_Texture1
    d.block = 3;
    d.count = 1;
    auto &l = d.layers[0];
    l.sampler.u = l.sampler.v = 1;
    l.uv = immediate::Identity;
    ViewHistory history;
    auto frame = [&](unsigned tick, float u, uintptr_t image = 1, bool cut = false) {
        history.start(tick, 60);
        history.history.camera.cut = cut;
        l.uv[3] = u;
        for (unsigned i = 0; i < 8; ++i)
            history.record(i, mesh, d, nullptr, f.ram, image);
        return history.finish(true, true);
    };
    constexpr float delta = 1.f / 64;
    assert(!frame(1, 0) && !frame(2, delta));
    assert(frame(3, delta * 2) && history.moves.size() == 8);
    assert(history.moves[0].slot == ViewHistory::Texture && history.moves[0].previous[3] == delta);
    assert(!frame(4, delta * 2)); // stopped
    assert(!frame(5, delta * 3) && !frame(6, delta * 4, 2)); // replaced image
    assert(!frame(7, delta * 5, 2) && frame(8, delta * 6, 2));
    assert(!frame(9, delta * 7, 2, true) && !frame(10, delta * 8, 2)); // cut
    assert(!frame(11, .99f) && !frame(12, .01f) && !frame(13, .02f)); // wrap
    assert(!frame(14, .12f) && !frame(15, .22f)); // large regular steps
    assert(!frame(18, .23f) && !frame(19, .24f)); // discontinuity
    ++d.projection[0];
    assert(!frame(20, .25f) && !frame(21, .26f)); // new lens
    l.uv[0] = .9f;
    assert(!frame(22, .27f));
    l.uv[0] = 1;
    l.sampler.v = 0;
    assert(!frame(23, .28f) && !frame(24, .29f) && !frame(25, .30f));
    l.sampler.v = 1;
    d.orthographic = true;
    assert(!frame(26, .31f) && !frame(27, .32f) && !frame(28, .33f));
}

void scrollPixels(unsigned samples) {
    Fixture f;
    Mesh mesh = f.build();
    // Two triangles, fixed camera and a single filtered black/white edge.
    unsigned i = 0;
    for (unsigned j : {0, 1, 2, 1, 2, 3}) {
        float v[9]{j % 2 ? 1.f : -1.f, j < 2 ? -1.f : 1.f, 0, 0, 0, 0, 0, .453125f, .5f};
        const uint32_t tint = 0xff808080;
        std::memcpy(v + 6, &tint, 4);
        std::memcpy(mesh.storage.get() + mesh.src.size + mesh.span + i++ * sizeof(v), v, sizeof(v));
    }
    Draw d{};
    d.depth = 7;
    d.method = 0x801b7e68;
    d.block = 3;
    d.count = 1;
    d.model = immediate::Identity;
    d.model[11] = -1;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    auto &l = d.layers[0];
    l.image = {2048, 0, 8, 4, 1, 1, 0, 0};
    l.uv = immediate::Identity;
    l.sampler = {1, 1, 2, 0, 0};
    for (unsigned j = 0; j < 32; ++j)
        f.ram[2048 + j] = j % 8 < 4 ? 0 : 255;
    auto scene = makeScene({32, 32, samples}, nullptr, Output::Private);
    auto submit = [&](unsigned tick, float u, unsigned hz) {
        assert(scene && begin(*scene, tick, hz, true));
        l.uv[3] = u;
        for (unsigned j = 0; j < 8; ++j)
            assert(encode(*scene, mesh, d, f.ram));
        SceneStats stats;
        assert(finish(*scene, stats, {}) && !drain(*scene).failed);
        return stats;
    };
    assert(!submit(1, 0, 60).views);
    assert(!submit(2, 1.f / 32, 60).views);
    std::array<uint32_t, 1024> previous, middle, current, expected;
    assert(copyResolved(*scene, previous));
    auto stats = submit(3, 2.f / 32, 60);
    assert(stats.views == 1 && stats.moving == 8);
    assert(copyResolved(*scene, middle, true) && copyResolved(*scene, current));
    assert((previous[528] & 255) < (middle[528] & 255) && (middle[528] & 255) < (current[528] & 255));
    assert(!submit(4, 1.5f / 32, 0).views && copyResolved(*scene, expected) && expected == middle);
    assert(!submit(5, 2.f / 32, 0).views && copyResolved(*scene, expected) && expected == current);
}

void viewHistory() {
    samplingPolicy();
    Fixture fixture;
    Mesh mesh = fixture.build();
    mesh.slots = 2;
    Draw draw{};
    draw.method = 0x801d75d0;
    draw.motionOwner = Base + 2048;
    draw.projection = {1, 0, 1, 0, 0, -.1f};
    queuePolicy(mesh, draw, fixture.ram);
    Skeleton actor{};
    actor.rows[0] = actor.rows[1] = immediate::Identity;
    ViewHistory poses;
    poses.timing(6500, 0);
    auto frame = [&](unsigned n, bool complete = true) {
        poses.start(n, 120);
        for (unsigned j = 0; j < 4; ++j)
            poses.record(j, mesh, draw, &actor, fixture.ram);
        return poses.finish(complete);
    };
    assert(!frame(1));
    actor.rows[0][3] = .5f;
    actor.rows[1][3] = -.25f;
    assert(frame(2) == 3 && poses.moves.size() == 8);
    assert(poses.moves[0].slot == 0 && poses.moves[1].slot == 1);
    assert(poses.moves[1].previous == immediate::Identity);
    assert(!frame(3)); // unchanged poses
    ++draw.projection[0];
    actor.rows[0][3] += .1f;
    assert(!frame(4)); // lens change
    draw.orthographic = true;
    actor.rows[1][3] += .2f;
    assert(!frame(5) && poses.moves.empty());
    draw.orthographic = false;
    assert(!frame(6));
    actor.rows[1][3] += .2f;
    assert(!frame(8)); // skipped update
    actor.rows[1][3] += .2f;
    poses.timing(23000, 0);
    assert(!frame(9) && !poses.moves.empty());
    actor.rows[0][3] += .1f;
    poses.timing(24000, 2);
    assert(!frame(10, false) && !poses.history.last);
    fogBudget();

    ViewHistory dense;
    dense.timing(19000, 0);
    auto pair = [&](unsigned tick, bool shareable) {
        dense.start(tick, 60);
        actor.rows[0][3] += .1f;
        for (unsigned j = 0; j < 4; ++j)
            dense.record(j, mesh, draw, &actor, fixture.ram);
        return dense.finish(true, false, shareable);
    };
    assert(!pair(1, true) && !pair(2, false) && pair(3, true) == 1);
    // Two isolated spikes measured in the boat sequence used to
    // suppress twelve views even with a fast pair between them.
    dense.timing(30529, 1, true);
    assert(pair(4, true) == 1);
    dense.timing(27000, 1, true);
    assert(pair(5, true) == 1);
    dense.timing(30224, 1, true);
    assert(pair(6, true) == 1);
    dense.timing(31000, 1, true);
    for (unsigned tick = 7; tick < 13; ++tick) {
        dense.timing(17000, 0);
        assert(!pair(tick, true));
    }
    assert(pair(13, true) == 1);
    dense.timing(31000, 1, true);
    assert(pair(14, true) == 1);
    dense.timing(30000, 1, true);
    dense.timing(32000, 1, true);
    assert(pair(15, true) == 1);
    dense.timing(33333, 1, true);
    assert(!pair(16, true));
    dense.start(20, 60);
    assert(!dense.pairCooldown && !dense.pairOverrun);
    dense.timing(33333, 1, true);
    assert(dense.pairCooldown == 6);
    dense.start(21, 0);
    assert(!dense.pairCooldown && !dense.pairOverrun);
    assert(!pair(22, true) && pair(23, true) == 1 && !pair(24, false));
    dense.timing(26000, 0);
    assert(!pair(25, true));

    // Fresh on-screen feedback can request two poses on a 60 Hz panel.
    // The same observation must not override the GPU budget or a load.
    enhanced::Session session{};
    auto *saved = std::exchange(enhanced::play::session, &session);
    session.motionEpoch = 5;
    session.presentation = enhanced::motion::Native;
    auto slipping = [&](unsigned tick) {
        enhanced::motion::lastPair.store({tick - 2, 5, .040});
        return pair(tick, false);
    };
    dense = {};
    dense.timing(11000, 0);
    assert(!slipping(30));
    for (unsigned i = 31; i < 36; ++i)
        assert(slipping(i) == 1);
    dense.timing(6000, 0);
    for (unsigned i = 36; i < 49; ++i) {
        dense.timing(6000, 0);
        const unsigned count = slipping(i);
        assert(count == (dense.drift.corrected == i ? 2 : 1));
    }
    assert(dense.drift.corrected);
    dense = {};
    dense.timing(6500, 0);
    assert(!slipping(50) && slipping(51) == 1 && slipping(52) == 1 && slipping(53) == 1);
    assert(slipping(54) == 2 && slipping(55) == 1);
    session.motionEpoch = 6;
    assert(!slipping(80));
    for (unsigned i = 81; i < 90; ++i)
        assert(slipping(i) == 1);
    // The fixed 60 FPS setting always has exactly one midpoint.
    session.motionEpoch = 5;
    session.presentation = enhanced::motion::Smooth;
    dense = {};
    dense.timing(6000, 0);
    assert(!slipping(100));
    for (unsigned i = 101; i < 110; ++i)
        assert(slipping(i) == 1);

    // The shared particle pass must also fit the estimated third image.
    dense = {};
    dense.timing(15000, 0);
    session.presentation = enhanced::motion::Native;
    auto crowded = [&](unsigned i, unsigned us) {
        dense.timing(us, 1, true);
        enhanced::motion::lastPair.store({i - 2, 5, .040});
        return pair(i, true);
    };
    assert(!crowded(120, 13000));
    for (unsigned i = 121; i < 127; ++i)
        assert(crowded(i, 13000) == 1);
    assert(crowded(127, 12000) == 1 && crowded(128, 12000) == 1);
    assert(crowded(129, 12000) == 1 && crowded(130, 12000) == 2);
    // Catch-up after a restore may queue several real frames. Trim only
    // one midpoint before waiting for the new queue depth to be observed.
    dense = {};
    dense.timing(6000, 0);
    assert(!pair(201, false));
    for (unsigned i = 202; i < 214; ++i) {
        enhanced::motion::lastPair.store({i - 4, 5, .105});
        assert(pair(i, false) == (i == 205 ? 0 : 1));
    }
    enhanced::motion::lastPair.store({});
    enhanced::play::session = saved;
}

void pairedViews() {
    Fixture f({3, true});
    std::fill_n(f.ram.begin() + f.list, 64, 0);
    f.ram[f.list] = 0x98;
    f.ram[f.list + 2] = 4;
    for (unsigned i = 0; i < 4; ++i)
        f.ram[f.list + 3 + i * 2] = i;
    Mesh mesh = f.build();
    assert(mesh.storage && mesh.vertices == 4);
    Draw d{};
    d.method = immediate::MshColor;
    d.depth = 7;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[0] = .0625f;
    d.model[11] = -1;
    d.writeDepth = true;
    Draw smoke{};
    smoke.method = ParticleVertex;
    smoke.count = 1;
    smoke.depth = 3;
    smoke.blend = 1;
    smoke.projection = d.projection;
    smoke.model = immediate::Identity;
    smoke.model[11] = -2;
    auto &l = smoke.layers[0];
    l.image = {2048, 0, 4, 4, 3, 1, 0, 0};
    l.sampler.filter = 2;
    l.uv = immediate::Identity;
    for (unsigned i = 0; i < 16; ++i) {
        f.ram[2048 + 2 * i] = i % 4 == 0 ? 0 : 157;
        f.ram[2049 + 2 * i] = 247;
    }
    auto render = [&](bool dense, bool blur, unsigned samples, bool fog = false, unsigned hz = 60) {
        auto scene = makeScene({65, 33, samples}, nullptr, Output::Private);
        Mesh sparkMesh;
        auto spark = sparkQuads(f, sparkMesh, 65, 33, 48);
        if (fog) {
            spark.blend = 1;
            spark.fog = true;
            spark.fogEnd = 2;
            spark.fogRGBA = 0x204060ff;
        }
        spark.layers[0].sampler.filter = 2;
        Mesh particles;
        assert(scene && immediate::allocate(particles, dense ? MaxVertices : 4, 4, true));
        for (unsigned i = 0; i < particles.vertices; ++i) {
            unsigned j = i % 4;
            auto rgba = i < 4 ? texture::rgba(73, 9, 44, 81) : 0u;
            assert(immediate::write(particles, i, {j % 2 ? 2.f : -2.f, j < 2 ? -2.f : 2.f,
                                                   0, rgba, float(j % 2), float(j / 2)}));
        }
        for (unsigned tick : {1, 2}) {
            assert(begin(*scene, tick, hz, true));
            d.model[3] = tick == 1 ? -.75f : .762f;
            for (unsigned j = 0; j < 8; ++j) {
                if (j == 4)
                    assert(clearDepth(*scene));
                assert(encode(*scene, mesh, d, f.ram));
            }
            // The same smoke passes behind the moving box in each view.
            // Also exercise the general textured shader with a UV transform.
            assert(encode(*scene, particles, smoke, f.ram));
            auto glow = smoke;
            glow.blend = 2;
            glow.layers[0].uv[3] = .25f;
            // General draws write destination alpha even for transparent
            // texels. Use the same single quad on both sides of the test.
            Mesh overlay;
            assert(immediate::allocate(overlay, 4, 4, true));
            std::memcpy(overlay.storage.get(), particles.data(), 4 * overlay.src.format.stride());
            assert(encode(*scene, overlay, glow, f.ram));
            // Identical blend mode and vertex program, different depth
            // writes. Reusing the read-only shader here would let rejected
            // samples occlude the second glow before the alpha test runs.
            auto cutout = glow;
            cutout.model[11] = -.5f;
            cutout.writeDepth = cutout.testAlpha = true;
            cutout.alphaFunc = 4;
            cutout.alphaRef = 255;
            assert(encode(*scene, overlay, cutout, f.ram));
            assert(encode(*scene, overlay, glow, f.ram));
            auto rain = smoke;
            rain.fog = true;
            rain.fogEnd = 4;
            rain.fogRGBA = 0x304050ff;
            assert(encode(*scene, overlay, rain, f.ram));
            // A shared set of four samples must keep the same bright
            // diagonal as two independent two-sample render passes.
            if (samples == 2 && !blur)
                assert(encode(*scene, sparkMesh, spark, f.ram));
            if (blur)
                assert(setBlur(*scene, {4, 112, true}));
            SceneStats stats{};
            assert(finish(*scene, stats, {}) && stats.views == (tick - 1) * enhanced::motion::extraViews(hz));
            assert(stats.paired == (dense && !blur && samples == 2 && tick == 2));
        }
        assert(drain(*scene).completed == 2);
        std::vector<std::array<uint32_t, 65 * 33>> result(1 + enhanced::motion::extraViews(hz));
        for (unsigned i = 0; i < result.size(); ++i)
            assert(copyResolved(*scene, result[i], i));
        assert(!copyResolved(*scene, result[0], unsigned(result.size())));
        if (samples == 2 && !blur)
            for (const auto &view : result)
                assert((view[8*65+8] & 0xffffff) == (fog ? 0xaf9f8f : 0xffffff));
        for (unsigned i = 1; i < result.size(); ++i) {
            const float x = -.75f + (1.512f * i) / result.size();
            const unsigned column = unsigned((1.f + x) * 32.5f);
            assert(result[0][16*65+column] != result[i][16*65+column]);
            assert(result[0][16*65+57] != result[i][16*65+57]);
            if (i > 1)
                assert(result[i] != result[i - 1]);
        }
        return result;
    };
    for (auto samples : {1u, 2u})
        for (bool blur : {false, true})
            assert(render(false, blur, samples) == render(true, blur, samples));
    assert(render(false, false, 2, true) == render(true, false, 2, true));
    for (unsigned hz : {90u, 120u})
        assert(render(false, false, 2, false, hz) == render(true, false, 2, false, hz));
}

#include "fresh_look.hpp"

void nativeViews(unsigned hz, unsigned samples) {
    ViewStrip f;
    auto &mesh = f.mesh;
    auto &d = f.d;
    auto device = MTLCreateSystemDefaultDevice();
    auto queue = [device newCommandQueue];
    auto scene = prepareDisplay({64, 32, samples});
    assert(scene && attachQueue(*scene, (__bridge void *)queue));
    auto submit = [&](unsigned tick, float x, Blur blur = {}, bool moving = true) {
        assert(begin(*scene, tick, moving ? hz : 0, true));
        d.model[3] = x;
        for (unsigned i = 0; i < 8; ++i) {
            if (i == 4)
                assert(clearDepth(*scene));
            assert(encode(*scene, mesh, d, f.ram));
        }
        assert(setBlur(*scene, blur));
        SceneStats stats{};
        assert(finish(*scene, stats, {}) && stats.draws == 8 && stats.clears == 1);
        return stats;
    };
    assert(!submit(1, -.75f).views && !intermediate(*scene, 0));
    assert(drain(*scene).completed == 1);
    auto result = submit(2, .75f);
    auto count = enhanced::motion::extraViews(hz);
    assert(result.views == count && result.moving == 8 && !intermediate(*scene, count));
    auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                 width:64 height:32 mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    auto dest = [device newTextureWithDescriptor:desc];
    std::array<uint32_t, 64*32> pixels{};
    for (unsigned i = 0; i < count; ++i) {
        auto sample = (__bridge id<MTLTexture>)intermediate(*scene, i);
        auto cmd = [queue commandBuffer];
        auto blit = [cmd blitCommandEncoder];
        [blit copyFromTexture:sample toTexture:dest];
        [blit endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        assert(cmd.status == MTLCommandBufferStatusCompleted);
        [dest getBytes:pixels.data() bytesPerRow:64*4 fromRegion:MTLRegionMake2D(0,0,64,32) mipmapLevel:0];
        auto x = 8 + 48 * (i + 1) / (count + 1);
        assert(pixels[16*64+x] && !pixels[16*64+8] && !pixels[16*64+56]);
    }
    assert(drain(*scene).completed == 2 && copyResolved(*scene, pixels));
    assert(pixels[16*64+56] && !pixels[16*64+32] && !intermediate(*scene, 0));
    assert(!submit(3, .75f).views && !intermediate(*scene, 0));
    assert(!submit(5, 0).views && !drain(*scene).failed);

    // Reuse a live history texture. Compare each real resolve to a
    // separate render with no intermediate poses. The third frame catches
    // any feedback mistakenly taken from a prior intermediate resolve.
    decltype(pixels) control[3]{};
    for (bool moving : {false, true}) {
        scene = prepareDisplay({64, 32, samples});
        assert(scene && attachQueue(*scene, (__bridge void *)queue));
        for (unsigned i = 0; i < 3; ++i) {
            auto stats = submit(i + 1, .75f * (float(i) - 1), {4, 112, true}, moving);
            assert(stats.historyCopies == 1 && stats.historyBlends == (i != 0));
            assert(stats.views == (moving && i ? count : 0));
            assert(!drain(*scene).failed);
            if (stats.views == 1) {
                assert(copyResolved(*scene, pixels, true));
                assert(pixels[16*64 + 8 + 24*(i-1)] & 0xffffff);
            }
            assert(copyResolved(*scene, pixels));
            if (moving)
                assert(pixels == control[i]);
            else
                control[i] = pixels;
        }
    }
}

void transfer(unsigned samples, bool pooled = false) {
    auto device = MTLCreateSystemDefaultDevice();
    auto queue = [device newCommandQueue];
    assert(!prepareDisplay({0, 32, 2}));
    // Reuse across dimensions, including returning to a previous MSAA
    // configuration. A different copy shader needs a separate recipe.
    auto warm = prepareDisplay({32, 32, samples});
    assert(warm);
    Sampler sampler{0, 0, 2, 2};
    assert(sampler.anisotropy(0) == 1 && sampler.anisotropy(4) == 16);
    sampler.mip = 0;
    assert(sampler.anisotropy(4) == 1);
    sampler.filter = 3;
    assert(sampler.anisotropy(0) == 4 && sampler.anisotropy(99) == 4);
    sampler.mip = 2;
    assert(sampler.anisotropy(1) == 2);
    sampler.filter = 1;
    assert(sampler.anisotropy(4) == 1);
    const auto cold = pipelineStats();
    auto rgb = prepareDisplay({32, 32, samples, true});
    assert(rgb && pipelineStats().builds <= cold.builds + 1);
    const auto before = pipelineStats();
    assert(prepareDisplay({40, 40, samples}));
    assert(pipelineStats().builds == before.builds && pipelineStats().hits > before.hits);
    // Exercise both cold pipeline creation and the prewarmed visible path.
    auto scene = samples == 1 ? makeScene({32, 32, 1}, nullptr, Output::Private) :
                                prepareDisplay({32, 32, samples});
    auto handle = (__bridge void *)queue;
    assert(scene && !attachQueue(*scene, nullptr) && attachQueue(*scene, handle));
    auto texture = [&](unsigned width, MTLPixelFormat format, bool readOnly = false) {
        auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                           width:width height:32 mipmapped:NO];
        desc.textureType = MTLTextureType2DArray;
        desc.storageMode = MTLStorageModePrivate;
        desc.usage = readOnly ? MTLTextureUsageShaderRead :
                                MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
        return [device newTextureWithDescriptor:desc];
    };
    auto spare = texture(32, MTLPixelFormatRGBA8Unorm);
    auto small = texture(16, MTLPixelFormatRGBA8Unorm);
    auto bgra = texture(32, MTLPixelFormatBGRA8Unorm);
    auto readOnly = texture(32, MTLPixelFormatRGBA8Unorm, true);
    assert(spare && small && bgra && readOnly && !exchangeOutput(*scene, (__bridge void *)spare));
    if (pooled)
        spare = nil;
    id<MTLTexture> first = nil, current = nil, next = nil;
    Draw d{};
    d.depth = 7;
    d.method = immediate::Gouraud;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    Fixture fixture;
    assert(begin(*scene));
    for (unsigned i = 0; i < 7; ++i) {
        Mesh mesh;
        assert(immediate::allocate(mesh, 4, 4, false));
        const auto color = texture::rgba(i + 12, 5, 74);
        for (unsigned j = 0; j < 4; ++j)
            assert(immediate::write(mesh, j, {j % 2 ? 1.f : -1.f, j < 2 ? -1.f : 1.f, 0, color, 0, 0}));
        SceneStats stats;
        assert(encode(*scene, mesh, d, fixture.ram) && finish(*scene, stats, {}));
        assert(!attachQueue(*scene, handle));
        // In the game BeginFrame can precede the preceding frame's VI request.
        if (i < 6)
            assert(begin(*scene));
        for (id<MTLTexture> bad : {id<MTLTexture>(nil), small, bgra, readOnly, next}) {
            assert(!exchangeOutput(*scene, (__bridge void *)bad));
            assert(!recycleOutput(*scene, (__bridge void *)bad));
        }
        bool reused = false;
        auto image = (__bridge id<MTLTexture>)(pooled ? rotateOutput(*scene, reused) :
            exchangeOutput(*scene, (__bridge void *)spare));
        assert(image && image != spare && image.textureType == MTLTextureType2DArray);
        assert(!exchangeOutput(*scene, (__bridge void *)spare));
        if (next)
            assert(image == next);
        if (i)
            assert(image != first && image != current);
        else
            first = image; // keep the first VI image locked across both ring wraps
        next = spare;
        if (pooled) {
            assert(reused == (i >= 3));
            spare = current;
            if (spare) {
                assert(recycleOutput(*scene, (__bridge void *)spare));
                assert(!recycleOutput(*scene, (__bridge void *)spare));
            }
            assert(!rotateOutput(*scene, reused) && !reused);
        } else {
            spare = current ?: texture(32, MTLPixelFormatRGBA8Unorm);
        }
        current = i ? image : nil;
    }
    auto gpu = drain(*scene);
    assert(gpu.completed == 7 && gpu.published == 7 && !gpu.failed);
    assert(!exchangeOutput(*scene, (__bridge void *)spare));
    std::array<uint32_t, 32 * 32> source{}, pixels{};
    assert(copyResolved(*scene, source));
    scene.reset();
    // After teardown the old and new VI owners must each see their own image.
    auto buffer = [device newBufferWithLength:sizeof(pixels) options:MTLResourceStorageModeShared];
    auto check = [&](id<MTLTexture> image, unsigned red) {
        auto cmd = [queue commandBuffer];
        auto blit = [cmd blitCommandEncoder];
        [blit copyFromTexture:image sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(32, 32, 1) toBuffer:buffer destinationOffset:0
               destinationBytesPerRow:128 destinationBytesPerImage:sizeof(pixels)];
        [blit endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        assert(cmd.status == MTLCommandBufferStatusCompleted);
        std::memcpy(pixels.data(), buffer.contents, sizeof(pixels));
        assert(pixels[528] == texture::rgba(red, 5, 74));
    };
    check(first, 12);
    check(current, 18);
    assert(pixels == source);
}

void stream() {
    auto c = std::make_unique<Cache>();
    c->scene = makeScene({32, 32, 2}, nullptr, Output::Private);
    assert(c->scene);
    c->phase = Cache::Phase::Waiting;
    c->last = c->recording = 151;
    c->stream.active = true;
    Fixture f;
    auto mesh = f.build();
    Draw d{};
    d.count = 1;
    d.depth = 7;
    d.projection = {1, 0, 1, 0, 0, -.1f};
    d.model = immediate::Identity;
    d.model[11] = -1;
    auto &l = d.layers[0];
    l.image = {2048, 0, 8, 8, 0, 1, 0, 0};
    l.sampler.filter = 2;
    l.uv = immediate::Identity;
    // Cross the three-command queue boundary repeatedly and mutate a
    // texture in flight. A reused mesh must survive the command retires.
    for (unsigned i = 0; i < 10; ++i) {
        c->frame(BeginFrame, false);
        assert(c->phase == Cache::Phase::Drawing);
        // The prior display request can retire in this interval.
        c->stream.writing = {3 * (i + 1), i + 1};
        assert(c->stream.submittedPackets.count == 3 * i && c->stream.submittedPackets.errors == i);
        f.ram[2048] = i / 2;
        assert(encode(*c->scene, mesh, d, f.ram));
        c->frame(ClearView, true);
        c->frame(EndFrame, false);
        assert(c->phase == Cache::Phase::Waiting);
    }
    std::array<uint32_t, 32 * 32> pixels{};
    assert(!copyResolved(*c->scene, pixels));
    auto gpu = drain(*c->scene);
    assert(!copyResolved(*c->scene, {}));
    assert(copyResolved(*c->scene, pixels));
    auto again = pixels;
    pixels.fill(0xffffffff);
    assert(again != pixels && copyResolved(*c->scene, pixels) && again == pixels);
    assert(gpu.completed == 10 && !gpu.failed && gpu.timed <= 10);
    assert(drain(*c->scene).completed == 10);
    assert(c->stream.submitted == 10 && c->stream.begun == 10 && c->stream.reused == 9);
    assert(c->stream.submittedPackets.count == 30 && c->stream.submittedPackets.errors == 10);
    assert(c->stream.hits == 5 && !c->stream.skipped && !c->stream.failures);
    c->frame(BeginFrame, false);
    c->frame(BeginFrame, false);
    assert(c->stream.failures == 1);
    c->last += 90;
    c->frame(EndFrame, false);
    c->frame(BeginFrame, false);
    assert(c->phase == Cache::Phase::Waiting && c->stream.begun == 12);
    assert(c->stream.failures == 2); // no draws
    c->sync(0, 1);
    assert(!c->scene && !c->stream.active && !c->recording && c->phase == Cache::Phase::Idle);
}

void pressure() {
    Fixture f;
    auto src = f.source();
    src.size = 3104;
    // 4 strips of 192 vertices each, followed by padding. These meshes
    // exceed the cache's byte budget before they fill its entry table.
    std::vector<uint8_t> bytes(src.size);
    for (unsigned i = 0; i < 4; ++i) {
        const auto start = i * (3 + 192 * 4);
        bytes[start] = 0x98;
        bytes[start + 2] = 192;
    }
    f.ram.resize(f.list);
    Cache c;
    for (unsigned i = 1; i <= 1400; ++i) {
        c.sync(i, 0);
        src.address = f.ram.size();
        f.ram.insert(f.ram.end(), bytes.begin(), bytes.end());
        auto *m = c.prepare(src, f.ram);
        assert(m && m->vertices == 768 && c.resident <= c.Budget);
        assert(c.claim(src.address, src.size, f.ram) == m);
    }
    assert(c.hand && c.stats.built == 1400);
    c.sync(1, 1);
    assert(!c.resident);
}

void lifecycle() {
    Fixture f;
    auto src = f.source();
    Cache c;
    auto claim = [&] { return c.claim(src.address, src.size, f.ram); };
    c.sync(12, 0);
    assert(!claim());
    c.prepare(src, f.ram);
    assert(!c.claim(src.address, src.size - 1, f.ram));
    assert(claim() && !claim());
    c.prepare(src, f.ram);
    assert(c.stats.reused == 1);
    f.ram[576] = 32;
    assert(!claim() && c.stats.stale == 1);
    c.prepare(src, f.ram);
    assert(component(*claim(), 0, 12) == .5f);
    c.prepare(src, f.ram);
    f.ram[f.list + 3] = 1;
    assert(!claim());
    c.prepare(src, f.ram);
    c.sync(13, 0);
    assert(component(*claim(), 0, 0) == 1);
    c.prepare(src, f.ram);
    c.sync(15, 0);
    assert(!claim());
    c.prepare(src, f.ram);
    c.sync(15, 1);
    assert(!claim() && !c.resident);
    c.prepare(src, f.ram);
    c.sync(1, 1);
    assert(!claim() && !c.resident);
}
} // namespace

int main(int argc, char **argv) {
    assert(argc == 2);
    std::string_view action(argv[1]);
    if (action == "history") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        history();
    } else if (action == "history-sampling") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        historySampling();
    } else if (action == "isolate")
        isolate();
    else if (action == "mixed")
        mixed();
    else if (action == "field")
        fieldBoundary();
    else if (action == "instances")
        instances();
    else if (action == "materials")
        materials();
    else if (action == "static-materials")
        staticMaterials();
    else if (action == "textures")
        textures();
    else if (action == "convert")
        conversion();
    else if (action == "reject")
        reject();
    else if (action == "pressure")
        pressure();
    else if (action == "cache")
        lifecycle();
    else if (action == "deferred-save")
        transport_tests::deferredSave();
    else if (action == "video-selection")
        transport_tests::videoSelection();
    else if (action == "scanout-ranges")
        transport_tests::scanoutRanges();
    else if (action == "fifo")
        transport_tests::fifoWindow();
    else if (action == "direct-geometry")
        directGeometry();
    else if (action == "environment-fade") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        environmentAndFade();
    } else if (action == "world-lighting") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        worldLighting();
    } else if (action == "moving-actors" || action == "moving-vehicles")
        movingObjects(action == "moving-actors");
    else if (action == "moving-tracers" || action == "moving-particles")
        movingEffects(action == "moving-tracers");
    else if (action == "effect-views") {
        auto device = MTLCreateSystemDefaultDevice();
        if (![device supportsFamily:MTLGPUFamilyApple1] ||
            !device.programmableSamplePositionsSupported || ![device supportsTextureSampleCount:4])
            return 77;
        effectViews(false);
        effectViews(true);
    } else if (action == "actor-owner")
        sharedActorPalette();
    else if (action == "bounded-skin")
        boundedSkinMotion();
    else if (action == "bodies")
        frozenBodies();
    else if (action == "stress")
        stress();
    else if (action == "view-history")
        viewHistory();
    else if (action == "rounding") {
        auto device = MTLCreateSystemDefaultDevice();
        if (!device)
            return 77;
        channelRounding(device);
    } else if (action == "paired-views") {
        auto device = MTLCreateSystemDefaultDevice();
        if (![device supportsFamily:MTLGPUFamilyApple1] ||
            !device.programmableSamplePositionsSupported || ![device supportsTextureSampleCount:4])
            return 77;
        pairedViews();
    } else if (action == "fresh-look") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        freshLook();
    } else if (action == "fitted-views") {
        return testFittedViews();
    } else if (action == "native-views") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        nativeViews(60, 1);
        nativeViews(90, 2);
        nativeViews(120, 2);
    } else if (action == "scroll-history") {
        scrollHistory();
    } else if (action == "scroll-pixels") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        scrollPixels(1);
        scrollPixels(2);
    } else if (action == "delayed-copies") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        delayedCopies(1);
        delayedCopies(2);
    } else if (action == "transfer" || action == "recycle") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        transfer(1, action == "recycle");
        transfer(2, action == "recycle");
    } else if (action == "particle-replay") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        particleReplay();
    } else if (action == "particle-coordinates") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        particleCoordinates();
    } else if (action == "filtered-channels") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        filteredParticleChannels();
    } else if (action == "stream") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        stream();
    } else if (action == "ammo-icons" || action == "ammo-text") {
        ammoHud(action == "ammo-text");
    } else if (action == "colors" || action == "sprites" || action == "glyphs") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        if (action == "colors")
            colors();
        else if (action == "sprites")
            sprites();
        else
            glyphs();
    } else if (action == "fog-particles") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        fogParticles();
    } else if (action == "particle-inputs") {
        particleInputs();
    } else if (action == "particle-packets") {
        particlePackets();
    } else if (action == "particle-geometry") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        particleGeometry();
    } else if (action == "quad" || action == "particle-interrupt") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        quad(action == "particle-interrupt");
    } else if (action == "actors") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        actors();
    } else if (action == "live-dimensions") {
        transport_tests::liveDimensions();
    } else if (action == "prepare-live") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        transport_tests::testLivePreparation();
    } else if (action == "mip-edges") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        mipEdges();
    } else if (action == "spark") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        spark();
    } else if (action == "additive-edges") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        additiveEdges();
    } else if (action == "streamed-geometry") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        streamedGeometry();
    } else if (action == "sprite-sampling") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        spriteSampling();
    } else if (action == "covered-texels") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        coveredTexels();
    } else if (action == "pixel-centers") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        pixelCenters();
    } else if (action == "resource-bindings") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        resourceBindings();
    } else if (action == "depth-clears") {
        auto device = MTLCreateSystemDefaultDevice();
        if (!device)
            return 77;
        for (unsigned samples : {1, 2, 4})
            if ([device supportsTextureSampleCount:samples])
                depthClears(samples);
    } else if (action == "surface") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        surface(1);
        surface(2);
    } else if (action == "metal") {
        if (!MTLCreateSystemDefaultDevice())
            return 77;
        auto mesh = Fixture().build(); // release all source bytes before submission
        assert(checkMetal(mesh) == 64 * 64);
        assert(checkMetal({}) == 0);
    } else {
        if (action == "direct") {
            transport_tests::liveSequence();
        } else if (action == "present") {
            assert(mode() == Mode::Native && sceneReplay() && displayTest() && !isolatedStream());
        } else {
            assert(!displayTest() && sceneReplay() == (mode() == Mode::Verify));
            assert(action == (mode() == Mode::Native ? "native" : mode() == Mode::Verify ? "verify" : "off"));
        }
    }
}
