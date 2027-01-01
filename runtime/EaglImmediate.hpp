// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Eagl.hpp"
#include "Presentation.hpp"

namespace enhanced::eagl::immediate {
// GR8E69 revision 0. The array and mesh sites are just after ProcessPCode.
// The font driver receives its own batch directly in r3, r4 and r5.
constexpr unsigned MshColor = 0x801c6dbc, ParticleGeometry = 0x801d951c;
constexpr unsigned Gouraud = 0x801d80b4, Textured = 0x801d8ac0, Font = 0x801e519c;
constexpr bool colorMethod(unsigned pc) { return pc == CptColor || pc == MshColor; }
constexpr bool arrayMethod(unsigned pc) { return pc == Gouraud || pc == Textured || pc == ParticleGeometry; }
constexpr bool method(unsigned pc) { return colorMethod(pc) || arrayMethod(pc) || pc == Font; }
constexpr Matrix Identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

inline bool solid(play::Memory m, Bytes ram, unsigned sp, unsigned pc, Draw &draw, Mesh &mesh,
                  Skeleton &light, PointLights &points) {
    const bool rigid = pc == MshColor;
    auto src = read(m, sp, {3, rigid});
    if (!src.size || (!rigid && pc != CptColor))
        return false;
    const auto record = sp + PCodeStackOffset;
    const auto params = m.word(record + offsetof(guest::PCode, parameters));
    if (!m.contains(params, (rigid ? 7 : 8) * sizeof(guest::Parameter)))
        return false;
    auto param = [&](unsigned slot) { return m.word(params + guest::parameterValueOffset(slot)); };
    draw.method = pc;
    draw.block = m.word(record + offsetof(guest::PCode, block));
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
    const auto type = m.word(view + offsetof(guest::Viewport, projectionType));
    if (!type)
        return perspective(m, draw.projection);
    if (type != 1 || m.number(view + guest::projectionCell(14)) != 0 ||
        m.number(view + guest::projectionCell(15)) != 1)
        return false;
    constexpr unsigned indices[]{0, 3, 5, 7, 10, 11};
    for (unsigned i = 0; i < draw.projection.size(); ++i) {
        const float v = m.number(view + guest::projectionCell(indices[i]));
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
    using guest::PCode;
    using guest::Point3;
    using guest::TexCoord;
    using guest::PackedNormal;
    if (!m.ram || !m.contains(sp, PCodeStackOffset + sizeof(PCode)))
        return false;
    const unsigned r = sp + PCodeStackOffset;
    const auto params = m.word(r + offsetof(PCode, parameters));
    const auto arrays = m.word(r + offsetof(PCode, drawArrays));
    if (m.word(r + offsetof(PCode, block)) || arrays > 1 ||
        !m.contains(params, 8 * sizeof(guest::Parameter)))
        return false;
    auto param = [&](unsigned slot) { return m.word(params + guest::parameterValueOffset(slot)); };
    if (!transpose(m, param(1), draw.model) || !projection(m, session, draw) ||
        !renderState(m, param(7), draw, true) || !readImage(m, param(6), draw.layers[0]))
        return false;
    draw.method = ParticleGeometry;
    draw.count = 1;
    draw.layers[0].uv = Identity;
    const unsigned primitive = m.word(param(7) + offsetof(guest::PrimitiveState, primitive));
    const bool triangles = primitive == 0x90;
    const unsigned pos = param(3), normal = param(4), uv = param(5);
    if (!m.contains(pos, sizeof(Point3)) || !m.contains(normal, sizeof(PackedNormal)) ||
        !m.contains(uv, sizeof(TexCoord)))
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
        if (!m.contains(param(0), sizeof(guest::Word)) || !add(m.word(param(0))))
            return false;
    } else {
        const unsigned address = m.word(r + offsetof(PCode, displayList));
        const unsigned size = m.word(r + offsetof(PCode, displayBytes));
        if (!size || size > MaxList || ((address | size) & 31) || !m.contains(address, size))
            return false;
        constexpr unsigned offsets[]{offsetof(PCode, narrowPosition), offsetof(PCode, narrowNormal),
                                     offsetof(PCode, narrowUV[0])};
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
            !m.contains(pos, sizeof(Point3) * (pi + 1)) ||
            !m.contains(normal, sizeof(PackedNormal) * (ni + 1)) ||
            !m.contains(uv, sizeof(TexCoord) * (ti + 1)))
            return false;
        const auto p = pos + sizeof(Point3) * pi, t = uv + sizeof(TexCoord) * ti;
        if (!write(mesh, i, {m.number(p + offsetof(Point3, x)), m.number(p + offsetof(Point3, y)),
                             m.number(p + offsetof(Point3, z)), 0xffffffffu,
                             m.number(t + offsetof(TexCoord, u)), m.number(t + offsetof(TexCoord, v))}))
            return false;
        auto &strip = mesh.strips[run];
        const auto *n = m.ram + (normal - Base) + sizeof(PackedNormal) * ni;
        for (unsigned j = 0; j < 3; ++j) {
            const auto value = u16be(n + offsetof(PackedNormal, xyz) + sizeof(int16_t) * j);
            strip.normal[j] = int16_t(value) / 16384.f;
        }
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
    using guest::TexturedDraw;
    const unsigned tracer = m.word(0x80330c20);
    if (!m.contains(tracer, sizeof(TexturedDraw)) ||
        params != tracer + offsetof(TexturedDraw, parameters) ||
        m.word(tracer + offsetof(TexturedDraw, primitive)) !=
            tracer + offsetof(TexturedDraw, primitiveHeader) ||
        m.word(params + guest::parameterValueOffset(6)) != tracer + offsetof(TexturedDraw, state) ||
        m.word(params + guest::parameterValueOffset(5)) != 0x80330b20)
        return 0;
    return tracer;
}

inline bool arrays(play::Memory m, const Session &s, uint32_t sp, unsigned pc, Draw &draw, Mesh &mesh) {
    using guest::PCode;
    using guest::Point3;
    using guest::TexCoord;
    const bool tex = pc == Textured;
    if (!m.ram || (!tex && pc != Gouraud) || !m.contains(sp, PCodeStackOffset + sizeof(PCode)))
        return false;
    const auto r = sp + PCodeStackOffset;
    const auto params = m.word(r + offsetof(PCode, parameters));
    const auto streams = m.word(r + offsetof(PCode, streams));
    const unsigned streamCount = tex ? 3 : 2;
    if (m.word(r + offsetof(PCode, block)) || m.word(r + offsetof(PCode, drawArrays)) != 1 ||
        m.word(r + offsetof(PCode, streamCount)) != streamCount ||
        !m.contains(params, (tex ? 7 : 5) * sizeof(guest::Parameter)) ||
        !m.contains(streams, streamCount * sizeof(guest::Word)))
        return false;
    auto param = [&](unsigned slot) { return m.word(params + guest::parameterValueOffset(slot)); };
    const auto state = param(tex ? 6 : 4);
    if (!m.contains(param(0), sizeof(guest::Word)) || !transpose(m, param(1), draw.model) ||
        !projection(m, s, draw) || !renderState(m, state, draw, true))
        return false;
    const auto count = m.word(param(0));
    const auto pos = m.word(streams), tint = m.word(streams + sizeof(guest::Word));
    const auto uv = tex ? m.word(streams + 2 * sizeof(guest::Word)) : 0;
    const bool triangles = m.word(state + offsetof(guest::PrimitiveState, primitive)) == 0x90;
    if (count > MaxVertices || !m.contains(pos, sizeof(Point3) * count) ||
        !m.contains(tint, sizeof(guest::Word) * count) ||
        (tex && !m.contains(uv, sizeof(TexCoord) * count)) || !allocate(mesh, count, triangles ? 3 : count, tex))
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
        const auto p = pos + sizeof(Point3) * i, t = uv + sizeof(TexCoord) * i;
        Vertex v{m.number(p + offsetof(Point3, x)), m.number(p + offsetof(Point3, y)),
                 m.number(p + offsetof(Point3, z)), __builtin_bswap32(m.word(tint + sizeof(guest::Word) * i)),
                 tex ? m.number(t + offsetof(TexCoord, u)) : 0, tex ? m.number(t + offsetof(TexCoord, v)) : 0};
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
    using guest::ShapeHeader;
    using guest::FontStates;
    if (!m.ram || !m.contains(font, sizeof(guest::Font)) ||
        m.word(font + offsetof(guest::Font, keepDepth)))
        return false;
    const auto states = m.word(font + offsetof(guest::Font, states));
    if (!m.contains(states, sizeof(FontStates)))
        return false;
    const auto shape = m.word(states + offsetof(FontStates, shape));
    const auto palette = m.word(states + offsetof(FontStates, palette));
    constexpr unsigned headerSize = sizeof(ShapeHeader);
    if (!m.contains(shape, headerSize) || !m.contains(palette, headerSize) ||
        uint64_t(font) + m.word(font + offsetof(guest::Font, shapeOffset)) != shape ||
        m.word(shape + offsetof(ShapeHeader, typeAndLink)) >> 24 != 0x19 ||
        ((m.word(shape + offsetof(ShapeHeader, flags)) |
          m.word(palette + offsetof(ShapeHeader, flags))) & 0x10000000))
        return false;
    const auto dims = m.word(shape + offsetof(ShapeHeader, dimensions));
    const auto paletteType = m.word(palette + offsetof(ShapeHeader, typeAndLink)) >> 24;
    const auto colors = m.word(palette + offsetof(ShapeHeader, dimensions)) >> 16;
    layer.image = {shape + headerSize - Base, palette + headerSize - Base, dims >> 16, dims & 65535,
                   9, 1, paletteType - 0x30, colors};
    layer.sampler = {0, 0, m.word(font + offsetof(guest::Font, linearFilter)) ? 2u : 1u, 0, 0};
    layer.uv = Identity;
    return layer.image.valid() && layer.image.colors <= 256;
}

inline bool text(play::Memory m, const Session &s, unsigned font, unsigned entries, unsigned count,
                 Draw &draw, Mesh &mesh) {
    using guest::GlyphEntry;
    using guest::Glyph;
    if (!count || count > MaxVertices / 4 || !m.contains(entries, count * sizeof(GlyphEntry)) ||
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
    const auto rgba = __builtin_bswap32(m.word(font + offsetof(guest::Font, rgba)));
    const float z = m.number(font + offsetof(guest::Font, depth));
    const float sy = m.number(font + offsetof(guest::Font, scaleY));
    const float sx = m.number(font + offsetof(guest::Font, scaleX));
    const float iw = m.number(font + offsetof(guest::Font, invWidth));
    const float ih = m.number(font + offsetof(guest::Font, invHeight));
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
    for (unsigned i = 0; i < count; ++i, entries += sizeof(GlyphEntry)) {
        const auto address = m.word(entries + offsetof(GlyphEntry, glyph));
        if (address < Base || address > Base + 0x1800000 - sizeof(Glyph))
            return false;
        const auto *g = m.ram + (address - Base);
        const float x = m.number(entries + offsetof(GlyphEntry, x)) - .5f +
                        int8_t(g[offsetof(Glyph, x)]) * sx;
        const float y = m.number(entries + offsetof(GlyphEntry, y)) - .5f +
                        int8_t(g[offsetof(Glyph, y)]) * sy;
        const float w = g[offsetof(Glyph, width)] + 1.f, h = g[offsetof(Glyph, height)] + 1.f;
        const float u = u16be(g + offsetof(Glyph, u)) + m.number(font + offsetof(guest::Font, offsetX));
        const float v = u16be(g + offsetof(Glyph, v)) + m.number(font + offsetof(guest::Font, offsetY));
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
        colorMethod(pc) ? solid(m, ram, r[1], pc, draw, mesh, light, points) :
        pc == ParticleGeometry ? particleGeometry(m, *s, r[1], draw, mesh) :
        arrays(m, *s, r[1], pc, draw, mesh);
    if (!valid) {
        rejectImmediate(*cache->scene);
        return;
    }
    if (pc == Textured && !draw.orthographic && mesh.vertices == 4) {
        const auto record = r[1] + PCodeStackOffset;
        draw.motionOwner = tracerOwner(m, m.word(record + offsetof(guest::PCode, parameters)));
    }
    if (pc == MshColor)
        modelIdentity(m, r[1], r[27], draw);
    if (encode(*cache->scene, mesh, draw, ram, pc == MshColor && draw.block == 4 ? &light : nullptr,
               pointMaterial(draw) ? &points : nullptr) && cache->fifo.active && draw.orthographic && s->wide) {
        // The reference projection hook never runs during decoder bypass.
        // Record the actual widened sprite or glyph only after submission.
        play::mark(*s, play::Ortho);
    }
}
} // namespace enhanced::eagl::immediate
