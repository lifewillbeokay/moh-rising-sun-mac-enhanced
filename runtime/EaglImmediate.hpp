// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Eagl.hpp"
#include "Presentation.hpp"

namespace enhanced::eagl::immediate {
// GR8E69 revision 0. The array and mesh sites are just after ProcessPCode.
// The font driver receives its own batch directly in r3, r4 and r5.
constexpr unsigned MshColor = 0x801c6dbc, ParticleGeometry = 0x801d951c;
constexpr unsigned Gouraud = 0x801d80b4, Textured = 0x801d8ac0, Font = 0x801e519c;
constexpr bool method(unsigned pc) {
    return pc == CptColor || pc == MshColor || pc == Gouraud || pc == Textured ||
           pc == ParticleGeometry || pc == Font;
}
constexpr Matrix Identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

inline bool solid(play::Memory m, Bytes ram, unsigned sp, unsigned pc, Draw &draw, Mesh &mesh,
                  Skeleton &light, PointLights &points) {
    const bool rigid = pc == MshColor;
    auto src = read(m, sp, {3, rigid});
    if (!src.size || (!rigid && pc != CptColor))
        return false;
    const auto params = m.word(sp + 8);
    if (!m.contains(params, rigid ? 56 : 64))
        return false;
    auto param = [&](unsigned slot) { return m.word(params + 8 * slot + 4); };
    draw.method = pc;
    draw.block = m.word(sp + 20);
    if ((!rigid && !param(7)) || !modelMatrix(m, param(rigid ? 1 : 2), rigid ? 0 : param(7), draw.model) ||
        !perspective(m, draw.projection) || !renderState(m, param(6), draw))
        return false;
    if (draw.block == 4 && !(rigid ? objectLights(m, params, light) :
                                     pointLights(m, params, draw, points)))
        return false;
    mesh = Mesh::build(src, ram);
    return bool(mesh.storage);
}

inline float horizontal(const Session &s) {
    return s.wide ? 1.f / play::widthFactor(s.activeAspect) : 1.f;
}

// The same EAGL method submits both world-space effects and screen sprites.
inline bool projection(play::Memory m, const Session &s, Draw &draw) {
    const auto view = currentView(m);
    if (!view)
        return false;
    if (!m.word(view + 16))
        return perspective(m, draw.projection);
    if (m.word(view + 16) != 1 || m.number(view + 400) != 0 || m.number(view + 404) != 1)
        return false;
    constexpr unsigned indices[]{0, 3, 5, 7, 10, 11};
    for (unsigned i = 0; i < draw.projection.size(); ++i) {
        const float v = m.number(view + 344 + 4 * indices[i]);
        if (!std::isfinite(v))
            return false;
        draw.projection[i] = v;
    }
    auto &p = draw.projection;
    if (p[0] <= 0 || p[2] >= 0 || p[4] >= 0)
        return false;
    p[0] *= horizontal(s);
    p[1] *= horizontal(s);
    draw.orthographic = true;
    return true;
}

using Vertex = presentation::HudVertex;
static_assert(sizeof(Vertex) == 24 && offsetof(Vertex, color) == 12);

inline bool allocate(Mesh &mesh, unsigned count, unsigned run, bool textured) {
    if (!count || count > MaxVertices || run < 3 || count % run)
        return false;
    mesh = {};
    mesh.src.format.fields = textured ? 4 : 3;
    mesh.vertices = count;
    mesh.runs = count / run;
    mesh.storage.reset(new(std::nothrow) uint8_t[count * mesh.src.format.stride()]{});
    mesh.strips.reset(new(std::nothrow) Strip[mesh.runs]);
    if (!mesh.storage || !mesh.strips)
        return false;
    for (unsigned i = 0; i < mesh.runs; ++i)
        mesh.strips[i].count = run;
    return true;
}

inline bool write(Mesh &mesh, unsigned index, const Vertex &v) {
    if (index >= mesh.vertices || !std::isfinite(v.x) || !std::isfinite(v.y) ||
        !std::isfinite(v.z) || !std::isfinite(v.u) || !std::isfinite(v.v))
        return false;
    auto *out = mesh.storage.get() + index * mesh.src.format.stride();
    std::memcpy(out, &v, 12);
    std::memcpy(out + 24, &v.color, 4);
    if (!mesh.src.format.colorOnly())
        std::memcpy(out + 28, &v.u, 8);
    return true;
}

// RenderParticle is a separate GeoPrim method from the gameplay emitter.
// ProcessPCode supplies F32 positions and UVs and signed 2.14 normals.
// The material uses white channel registers, with no vertex color stream.
inline bool particleGeometry(play::Memory m, const Session &session, unsigned sp, Draw &draw, Mesh &mesh) {
    if (!m.ram || !m.contains(sp, 200))
        return false;
    const unsigned r = sp + 8, params = m.word(r), arrays = m.word(r + 188);
    if (m.word(r + 12) || arrays > 1 || !m.contains(params, 64))
        return false;
    auto param = [&](unsigned slot) { return m.word(params + 8 * slot + 4); };
    if (!transpose(m, param(1), draw.model) || !projection(m, session, draw) ||
        !renderState(m, param(7), draw, true) || !readImage(m, param(6), draw.layers[0]))
        return false;
    draw.method = ParticleGeometry;
    draw.count = 1;
    draw.layers[0].uv = Identity;
    const unsigned primitive = m.word(param(7));
    const bool triangles = primitive == 0x90;
    const unsigned pos = param(3), normal = param(4), uv = param(5);
    if (!m.contains(pos, 12) || !m.contains(normal, 6) || !m.contains(uv, 8))
        return false;

    // The sequential form draws the arrays in parameter order. In the
    // indexed form each attribute can have a different index width.
    std::array<uint16_t, MaxVertices / 3> groups;
    unsigned vertices = 0, runs = 0, groupCount = 0;
    auto add = [&](unsigned count) {
        if (count < 3 || count > MaxVertices - vertices || (triangles && count % 3))
            return false;
        groups[groupCount++] = count;
        vertices += count;
        runs += triangles ? count / 3 : 1;
        return true;
    };
    std::array<unsigned, 3> width{};
    const uint8_t *indices = nullptr;
    if (arrays) {
        if (!m.contains(param(0), 4) || !add(m.word(param(0))))
            return false;
    } else {
        const unsigned address = m.word(r + 40), size = m.word(r + 44);
        if (!size || size > MaxList || ((address | size) & 31) || !m.contains(address, size))
            return false;
        constexpr unsigned offsets[]{120, 124, 144};
        unsigned step = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const unsigned narrow = m.word(r + offsets[i]);
            if (narrow > 1)
                return false;
            width[i] = 2 - narrow;
            step += width[i];
        }
        indices = m.ram + (address - Base);
        Bytes remaining{indices, size};
        while (remaining.size() >= 3 && remaining.front() == primitive) {
            unsigned count = u16be(remaining.data() + 1);
            if (!add(count) || count * step > remaining.size() - 3)
                return false;
            remaining = remaining.subspan(3 + count * step);
        }
        if (!runs || std::ranges::any_of(remaining, [](auto b) { return b != 0; }))
            return false;
    }
    mesh = {};
    mesh.src.format.fields = 4;
    mesh.vertices = vertices;
    mesh.runs = runs;
    const auto stride = mesh.src.format.stride();
    mesh.storage.reset(new(std::nothrow) uint8_t[vertices * stride]);
    mesh.strips.reset(new(std::nothrow) Strip[runs]{});
    if (!mesh.storage || !mesh.strips)
        return false;

    unsigned left = 0, run = 0, group = 0;
    for (unsigned i = 0; i < vertices; ++i) {
        if (!left) {
            left = groups[group++];
            if (indices)
                indices += 3;
        }
        auto index = [&](unsigned slot) -> unsigned {
            if (!indices)
                return i;
            unsigned value = width[slot] == 1 ? *indices : u16be(indices);
            indices += width[slot];
            return value;
        };
        const unsigned pi = index(0), ni = index(1), ti = index(2);
        if ((indices && pi == (width[0] == 1 ? 0xffu : 0xffffu)) ||
            !m.contains(pos, 12 * (pi + 1)) || !m.contains(normal, 6 * (ni + 1)) ||
            !m.contains(uv, 8 * (ti + 1)))
            return false;
        const auto p = pos + 12 * pi, t = uv + 8 * ti;
        if (!write(mesh, i, {m.number(p), m.number(p + 4), m.number(p + 8),
                             0xffffffffu, m.number(t), m.number(t + 4)}))
            return false;
        auto &strip = mesh.strips[run];
        const auto *n = m.ram + (normal - Base) + 6 * ni;
        for (unsigned j = 0; j < 3; ++j)
            strip.normal[j] = int16_t(u16be(n + 2 * j)) / 16384.f;
        std::memcpy(mesh.storage.get() + i * stride + 12, strip.normal.data(), 12);
        ++strip.count;
        --left;
        if (!left || (triangles && strip.count == 3))
            ++run;
    }
    return run == runs;
}

// ProcessPCode copies the tracer vertices into rotating upload buffers.
// Identify the renderer by the DrawTextured parameter block and its own
// state and texture. Ordinary textured strips must never become tracers.
inline unsigned tracerOwner(play::Memory m, unsigned params) {
    const unsigned tracer = m.word(0x80330c20);
    if (!m.contains(tracer, 220) || params != tracer + 0x58 ||
        m.word(tracer + 0x18) != tracer + 0x50 || m.word(params + 52) != tracer + 0x90 ||
        m.word(params + 44) != 0x80330b20)
        return 0;
    return tracer;
}

inline bool arrays(play::Memory m, const Session &s, uint32_t sp, unsigned pc, Draw &draw, Mesh &mesh) {
    const bool tex = pc == Textured;
    if (!m.ram || (!tex && pc != Gouraud) || !m.contains(sp, 200))
        return false;
    const auto r = sp + 8, params = m.word(r), streams = m.word(r + 16);
    if (m.word(r + 12) || m.word(r + 188) != 1 || m.word(r + 24) != (tex ? 3u : 2u) ||
        !m.contains(params, tex ? 56 : 40) || !m.contains(streams, tex ? 12 : 8))
        return false;
    auto param = [&](unsigned slot) { return m.word(params + 8 * slot + 4); };
    const auto state = param(tex ? 6 : 4);
    if (!m.contains(param(0), 4) || !transpose(m, param(1), draw.model) ||
        !projection(m, s, draw) || !renderState(m, state, draw, true))
        return false;
    const auto count = m.word(param(0)), pos = m.word(streams), tint = m.word(streams + 4);
    const auto uv = tex ? m.word(streams + 8) : 0;
    if (count > MaxVertices || !m.contains(pos, 12 * count) || !m.contains(tint, 4 * count) ||
        (tex && !m.contains(uv, 8 * count)) ||
        !allocate(mesh, count, m.word(state) == 0x90 ? 3 : count, tex))
        return false;
    draw.method = pc;
    if (tex) {
        draw.count = 1;
        draw.layers[0].uv = Identity;
        if (!readImage(m, param(5), draw.layers[0]))
            return false;
    }
    // Apply Enhanced layout to a private copy before expanding the common
    // Metal vertex layout. Never move the original HUD's input arrays.
    std::array<Vertex, 24> local;
    for (unsigned i = 0; i < count; ++i) {
        const auto p = pos + 12 * i;
        Vertex v{m.number(p), m.number(p + 4), m.number(p + 8), __builtin_bswap32(m.word(tint + 4 * i)),
                 tex ? m.number(uv + 8 * i) : 0, tex ? m.number(uv + 8 * i + 4) : 0};
        if (count <= local.size())
            local[i] = v;
        else if (!write(mesh, i, v))
            return false;
    }
    if (count <= local.size()) {
        auto *bytes = reinterpret_cast<uint8_t *>(local.data());
        if (tex && draw.orthographic) {
            if (!presentation::anchorHud(s, bytes, count) && count == 4 &&
                !presentation::fitSubtitle(presentation::dialogue, bytes, 12))
                presentation::expandPanel(presentation::panel, bytes, 12);
        } else if (!tex && draw.orthographic && count == 4) {
            std::array<uint8_t, 64> compact;
            for (unsigned i = 0; i < 4; ++i)
                std::memcpy(compact.data() + 16 * i, &local[i], 16);
            if (presentation::widenFlash(s, compact.data()))
                for (unsigned i = 0; i < 4; ++i)
                    std::memcpy(&local[i].x, compact.data() + 16 * i, 4);
        }
        for (unsigned i = 0; i < count; ++i)
            if (!write(mesh, i, local[i]))
                return false;
    }
    return true;
}

// The observed HUD fonts have a single inline C8 atlas and a SHAPE palette.
// Read the original image and glyph metrics, without the GX texture object.
inline bool atlas(play::Memory m, uint32_t font, Layer &layer) {
    if (!m.ram || !m.contains(font, 128) || m.word(font + 76))
        return false;
    const auto states = m.word(font + 124);
    if (!m.contains(states, 80))
        return false;
    const auto shape = m.word(states + 76), palette = m.word(states + 72);
    if (!m.contains(shape, 16) || !m.contains(palette, 16) ||
        uint64_t(font) + m.word(font + 28) != shape || m.word(shape) >> 24 != 0x19 ||
        ((m.word(shape + 12) | m.word(palette + 12)) & 0x10000000))
        return false;
    const auto dims = m.word(shape + 4);
    layer.image = {shape + 16 - Base, palette + 16 - Base, dims >> 16, dims & 65535,
                   9, 1, (m.word(palette) >> 24) - 0x30, m.word(palette + 4) >> 16};
    layer.sampler = {0, 0, m.word(font + 72) ? 2u : 1u, 0, 0};
    layer.uv = Identity;
    return layer.image.valid() && layer.image.colors <= 256;
}

inline bool text(play::Memory m, const Session &s, unsigned font, unsigned entries, unsigned count,
                 Draw &draw, Mesh &mesh) {
    if (!count || count > MaxVertices / 4 || !m.contains(entries, count * 12) ||
        !atlas(m, font, draw.layers[0]) || !allocate(mesh, count * 4, 4, true))
        return false;
    draw.method = Font;
    draw.model = Identity;
    draw.orthographic = true;
    const auto width = horizontal(s);
    draw.projection = {width / 320, -width, -1.f / 224, 1, -1, -1};
    draw.count = 1;
    draw.depth = 7;
    draw.blend = 1;
    // EAGLFont::startdraw creates a fresh GeoPrimState. Its default
    // alpha test survives the font's depth and blending overrides.
    draw.testAlpha = true;
    draw.alphaFunc = 4; // greater than, after texture and vertex modulation
    draw.alphaRef = 16;
    const auto rgba = __builtin_bswap32(m.word(font + 32));
    const float z = m.number(font + 40);
    const float sy = m.number(font + 60), sx = m.number(font + 56);
    const float iw = m.number(font + 68), ih = m.number(font + 64);
    if (!(iw > 0 && ih > 0))
        return false;
    // Validate the whole run in GX quad order. Never shift just the
    // beginning of a longer string. Large non-HUD runs stream as before.
    std::array<Vertex, 4 * presentation::MaxHudGlyphs> run;
    const bool layout = count <= presentation::MaxHudGlyphs && presentation::hudMarginShift(s) != 0;
    auto emit = [&](unsigned i, const Vertex *q) {
        // Keep the original top-left to bottom-right diagonal in Metal.
        return write(mesh, 4 * i, q[1]) && write(mesh, 4 * i + 1, q[2]) &&
               write(mesh, 4 * i + 2, q[0]) && write(mesh, 4 * i + 3, q[3]);
    };
    for (unsigned i = 0; i < count; ++i, entries += 12) {
        const auto address = m.word(entries);
        if (address < Base || address > Base + 0x1800000 - 12)
            return false;
        const auto *g = m.ram + (address - Base);
        const float x = m.number(entries + 4) - .5f + int8_t(g[9]) * sx;
        const float y = m.number(entries + 8) - .5f + int8_t(g[10]) * sy;
        const float w = g[2] + 1.f, h = g[3] + 1.f;
        const float u = u16be(g + 4) + m.number(font + 52);
        const float v = u16be(g + 6) + m.number(font + 48);
        const float right = x + w * sx, bottom = y + h * sy;
        const float u0 = (u - .5f) * iw, v0 = (v - .5f) * ih;
        const float u1 = (u + w - .5f) * iw, v1 = (v + h - .5f) * ih;
        Vertex local[4];
        auto *q = layout ? run.data() + 4 * i : local;
        q[0] = {x, y, z, rgba, u0, v0};
        q[1] = {right, y, z, rgba, u1, v0};
        q[2] = {right, bottom, z, rgba, u1, v1};
        q[3] = {x, bottom, z, rgba, u0, v1};
        if (!layout && !emit(i, q))
            return false;
    }
    if (layout) {
        presentation::anchorHud(s, reinterpret_cast<uint8_t *>(run.data()), 4 * count);
        for (unsigned i = 0; i < count; ++i)
            if (!emit(i, run.data() + 4 * i))
                return false;
    }
    return true;
}

template<class System> void capture(System *system, unsigned pc) {
    auto &cache = localCache();
    auto *s = play::session;
    if (!s || !cache || cache->phase != Cache::Phase::Drawing)
        return;
    cache->sync(s->logical, s->motionEpoch);
    if (cache->phase != Cache::Phase::Drawing)
        return;
    auto &cpu = system->GetPPCState();
    auto &memory = system->GetMemory();
    if (!captureGameplay(*s) || cpu.m_enable_dcache || cpu.Exceptions ||
        memory.GetRamSizeReal() < 0x1800000) {
        rejectImmediate(*cache->scene);
        return;
    }
    const play::Memory m{memory.GetRAM()};
    const Bytes ram{m.ram, 0x1800000};
    const auto &r = cpu.gpr;
    Mesh mesh;
    Draw draw{};
    Skeleton light{};
    PointLights points{};
    const bool valid = pc == Font ? text(m, *s, r[3], r[4], r[5], draw, mesh) :
        pc == MshColor || pc == CptColor ? solid(m, ram, r[1], pc, draw, mesh, light, points) :
        pc == ParticleGeometry ? particleGeometry(m, *s, r[1], draw, mesh) :
        arrays(m, *s, r[1], pc, draw, mesh);
    if (valid && pc == Textured && !draw.orthographic && mesh.vertices == 4)
        draw.motionOwner = tracerOwner(m, m.word(r[1] + 8));
    if (valid && pc == MshColor)
        draw.motionOwner = modelOwner(m, r[1], r[27]);
    if (!valid)
        rejectImmediate(*cache->scene);
    else if (encode(*cache->scene, mesh, draw, ram,
                    pc == MshColor && draw.block == 4 ? &light : nullptr,
                    pointMaterial(draw) ? &points : nullptr) &&
             cache->fifo.active && draw.orthographic && s->wide) {
        // The reference projection hook never runs during decoder bypass.
        // Record the actual widened sprite or glyph only after submission.
        play::mark(*s, play::Ortho);
    }
}
} // namespace enhanced::eagl::immediate
