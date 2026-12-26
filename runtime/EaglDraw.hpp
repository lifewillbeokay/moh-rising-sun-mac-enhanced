// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include "RenderLayout.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace enhanced::eagl {
namespace guest = layout::render;
using Matrix = std::array<float, 12>;
using Projection = std::array<float, 6>;

// All addresses below are offsets into MEM1. Never retain host pointers
// into a game's mutable scene graph or assume a TAR is immutable.
struct Image {
    uint32_t address = 0, palette = 0;
    unsigned width = 0, height = 0, format = 0, levels = 0;
    unsigned paletteFormat = 0, colors = 0;
    bool operator==(const Image &) const = default;
    bool valid() const {
        if (!width || !height || width > 1024 || height > 1024 || !levels ||
            levels > unsigned(std::bit_width(std::max(width, height))))
            return false;
        if (format == 8 || format == 9 || format == 10)
            return paletteFormat <= 2 && colors && colors <= (format == 8 ? 16u : format == 9 ? 256u : 16384u);
        return colors == 0 && (format <= 6 || format == 14);
    }
};
struct Sampler {
    unsigned u = 0, v = 0, filter = 0, mip = 0;
    float bias = 0;
    bool operator==(const Sampler &) const = default;
    unsigned anisotropy(int setting) const {
        if (setting >= 1 && setting <= 4 && mip && filter >= 2)
            return 1u << setting;
        return filter == 3 ? 4u : 1u;
    }
};
struct Layer {
    Image image;
    Sampler sampler;
    Matrix uv;
};
struct Draw {
    Matrix model, normal{};
    bool orthographic = false;
    float fogStart = 0, fogEnd = 0;
    uint32_t fogRGBA = 0;
    Projection projection;
    std::array<Layer, 3> layers;
    unsigned method = 0, block = 0, count = 0;
    unsigned depth = 0, blend = 0, alphaRef = 0, alphaFunc = 0, cull = 0;
    bool writeDepth = false, testAlpha = false, fog = false, specialLayer = false;
    // Capture-only identities. Never forwarded to the shader or dereferenced on replay.
    uint32_t motionOwner = 0, birth = 0;
    bool attachment = false;
};

// In the two GR8E69 Model::Draw primitive loops r27 holds the incoming
// instance transform. Check the saved return address first, since static
// scenery and other callers can reuse the very same material methods.
inline unsigned modelOwner(play::Memory m, unsigned sp, unsigned transform) {
    if (!m.ram || !m.contains(transform, sizeof(guest::Matrix4)) || !m.contains(sp, 4))
        return 0;
    const unsigned caller = m.word(sp);
    if (!m.contains(caller, 8))
        return 0;
    const unsigned link = m.word(caller + 4);
    return link == 0x801da3c8 || link == 0x801da440 ? transform : 0;
}

inline void modelIdentity(play::Memory m, unsigned sp, unsigned transform, Draw &d) {
    using namespace guest;
    d.attachment = false;
    d.motionOwner = modelOwner(m, sp, transform);
    if (!d.motionOwner || !m.contains(transform, sizeof(StaticMeshCommand)))
        return;
    // Validate Model::Draw <- CStaticMesh::DrawMesh <- ExecCommands.
    const auto model = m.word(sp);
    const auto caller = model + sizeof(ModelDrawFrame);
    const auto bin = caller + sizeof(StaticMeshFrame);
    if (!m.contains(model, sizeof(ModelDrawFrame) + sizeof(StaticMeshFrame) + sizeof(DrawMeshLinkage)) ||
        m.word(model) != caller || m.word(caller) != bin ||
        m.word(caller + offsetof(StaticMeshFrame, modelLink)) != 0x8019f650 ||
        m.word(bin + offsetof(DrawMeshLinkage, characterLink)) != 0x8012ee84 ||
        m.word(transform + offsetof(StaticMeshCommand, execute)) != 0x8019f52c)
        return;
    const auto node = m.word(transform + offsetof(StaticMeshCommand, node));
    const auto mesh = m.word(transform + offsetof(StaticMeshCommand, mesh));
    const auto mode = m.word(transform + offsetof(StaticMeshCommand, mode));
    if (!m.contains(node, sizeof(SoldierAttachments)) || !m.contains(mesh, 4) ||
        (mode != 3 && mode != 4) || m.word(transform + offsetof(StaticMeshCommand, part)) > 1)
        return;
    // Shells can also carry a lighting node. Require the actual soldier
    // slot to reference this mesh directly or through its weapon object.
    for (auto slot = node + offsetof(SoldierAttachments, slots);
         slot < node + sizeof(SoldierAttachments); slot += sizeof(AttachSlot)) {
        if (!m.word(slot + offsetof(AttachSlot, active)))
            continue;
        const auto object = m.word(slot + offsetof(AttachSlot, object));
        if (m.word(slot + offsetof(AttachSlot, keepObject)) ? object == mesh :
            m.contains(object, sizeof(AttachedObject)) && m.word(object + offsetof(AttachedObject, mesh)) == mesh) {
            d.motionOwner = node;
            d.attachment = true;
            return;
        }
    }
}

// For the campaign perspective projection, B = far / (far - near)
// lies between 1 and 2. The game shifts depth by two bits, keeps the
// high 20 bits of A and C and scales B by 8388638 (not a power of two).
// Derive them from the EAGL lens before any graphics commands are issued.
// Other projections retain the eye-space interpolation.
inline void fogConstants(const Draw &draw, float (&out)[4]) {
    out[0] = draw.fogStart;
    out[1] = draw.fogEnd;
    out[2] = std::bit_cast<float>(draw.fogRGBA);
    out[3] = 0;
    const float range = draw.fogEnd - draw.fogStart;
    const float b = 1.f - draw.projection[4];
    if (draw.orthographic || !(range > 0 && b > 1 && b < 2 && draw.projection[5] < 0))
        return;
    const auto truncate = [](float n) {
        return std::bit_cast<float>(std::bit_cast<uint32_t>(n) & 0xfffff000u);
    };
    out[0] = truncate(-draw.projection[5] / (4 * range)) * 16777216.f;
    out[1] = truncate(draw.fogStart / range);
    out[3] = std::trunc(b * 4194319.f);
}

inline bool transpose(play::Memory m, uint32_t address, Matrix &matrix) {
    if (!m.contains(address, sizeof(guest::Matrix4)))
        return false;
    for (unsigned r = 0; r < 3; ++r)
        for (unsigned c = 0; c < 4; ++c) {
            auto &value = matrix[4 * r + c];
            value = m.number(address + guest::matrixCell(4 * c + r));
            if (!(std::abs(value) < 1e7f))
                return false;
        }
    return true;
}

// GR8E69 multiplies a translated identity by the view matrix for Cpt
// materials. Its paired-single dot product starts at Y, then fuses X and Z.
// Msh receives the combined object-to-view transform directly.
inline bool modelMatrix(play::Memory m, uint32_t matrix, uint32_t origin, Matrix &out) {
    if (!transpose(m, matrix, out))
        return false;
    if (!origin)
        return true;
    using guest::Point3;
    if (!m.contains(origin, sizeof(Point3)))
        return false;
    const float x = m.number(origin + offsetof(Point3, x));
    const float y = m.number(origin + offsetof(Point3, y));
    const float z = m.number(origin + offsetof(Point3, z));
    for (unsigned i = 0; i < 12; i += 4) {
        const float xy = std::fma(x, out[i], y * out[i + 1]);
        out[i + 3] = std::fma(z, out[i + 2], xy) + out[i + 3];
        if (!(std::abs(out[i + 3]) < 1e7f))
            return false;
    }
    return true;
}

// The world and the first-person model share a render context. Follow
// RenderContextBase::GetCurrentViewPort when the world view has ended.
inline uint32_t currentView(play::Memory m) {
    using guest::Viewport;
    using guest::ContextBase;
    using guest::ContextPrivateBase;
    const auto first = m.word(0x802d2a4c);
    if (!m.contains(first, sizeof(Viewport)))
        return 0;
    if (m.word(first + offsetof(Viewport, active)))
        return first;
    const auto owner = m.word(first + offsetof(Viewport, context));
    const auto data = m.contains(owner, sizeof(ContextBase)) ?
        m.word(owner + offsetof(ContextBase, privateData)) : 0;
    const auto view = m.contains(data, sizeof(ContextPrivateBase)) ?
        m.word(data + offsetof(ContextPrivateBase, currentViewport)) : 0;
    return m.contains(view, sizeof(Viewport)) && m.word(view + offsetof(Viewport, context)) == owner &&
           m.word(view + offsetof(Viewport, active)) ? view : 0;
}

inline bool perspective(play::Memory m, Projection &out) {
    using guest::Viewport;
    const uint32_t v = currentView(m);
    if (!m.contains(v, sizeof(Viewport)) || m.word(v + offsetof(Viewport, projectionType)) ||
        !m.word(v + offsetof(Viewport, active)) || m.number(v + guest::projectionCell(14)) != -1 ||
        m.number(v + guest::projectionCell(15)) != 0)
        return false;
    constexpr unsigned indices[]{0, 2, 5, 6, 10, 11};
    for (unsigned i = 0; i < out.size(); ++i) {
        out[i] = m.number(v + guest::projectionCell(indices[i]));
        if (!std::isfinite(out[i]))
            return false;
    }
    return out[0] > 0 && out[2] > 0;
}

namespace immediate {
constexpr unsigned CptColor = 0x801b68cc;
}

// Return addresses after ProcessPCode in GR8E69. Only Cpt_Texture1Envmap
// generates a second set of coordinates from the normal. The other named
// environment variants retain their authored streams.
constexpr unsigned WorldEnvironment = 0x801bb46c, WorldTwoUV = 0x801c08a4;
constexpr unsigned RigidFade1 = 0x801d2c78, RigidFade2 = 0x801d4930, RigidEnvironment = 0x801d624c;
constexpr bool cameraFade(unsigned method) {
    return method == 0x801c22cc || method == 0x801c3fe4 || method == RigidFade1 || method == RigidFade2;
}

// Block 4 world strips use vertex RGB as ambient and up to four
// positional lights. Falloff materials use a different parameter layout.
constexpr bool pointMaterial(const Draw &draw) {
    return draw.block == 4 && (draw.method == WorldEnvironment || draw.method == WorldTwoUV ||
                               draw.method == immediate::CptColor || draw.method == 0x801c5704 ||
                               draw.method == 0x801b7e68 || draw.method == 0x801b98a8 ||
                               draw.method == 0x801bceac || draw.method == 0x801bef64);
}
struct alignas(16) PointLights {
    std::array<std::array<float, 4>, 4> positions{};
    std::array<unsigned, 4> rgb{};
    unsigned count = 0;
    std::array<float, 3> inheritedNormal{};
};
static_assert(sizeof(PointLights) == 96 && offsetof(PointLights, inheritedNormal) == 84);

inline bool pointLights(play::Memory m, unsigned params, Draw &draw, PointLights &out) {
    // CompBlock004Moh3_Cpt_Color places the light list right after
    // the origin. Textured strips also have UV and material arguments.
    using guest::PointLight;
    const bool color = draw.method == immediate::CptColor;
    if (!pointMaterial(draw) || color != (draw.count == 0) || draw.count > 3)
        return false;
    const auto slot = color ? 8u : draw.method == WorldEnvironment ? 13u : 10 + draw.count * 2;
    if (!m.contains(params, (slot + 1) * sizeof(guest::Parameter)))
        return false;
    const auto arg = [&](unsigned i) { return m.word(params + guest::parameterValueOffset(i)); };
    const auto lights = arg(3), indices = arg(slot);
    Matrix view;
    if (!m.contains(indices, sizeof(guest::Word)) || !transpose(m, arg(1), draw.normal) ||
        !transpose(m, arg(2), view))
        return false;
    out = {};
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned address = indices + sizeof(guest::Word) * i;
        if (!m.contains(address, sizeof(guest::Word)))
            return false;
        const unsigned index = m.word(address);
        if (index == UINT32_MAX)
            break;
        if (!m.contains(lights, sizeof(PointLight)) ||
            index >= (0x81800000u - lights) / sizeof(PointLight))
            return false;
        const unsigned entry = lights + sizeof(PointLight) * index;
        const float radius = m.number(entry + offsetof(PointLight, radius));
        if (!std::isfinite(radius) || radius == 0)
            return false;
        const auto position = entry + offsetof(PointLight, position);
        auto &p = out.positions[i];
        for (unsigned j = 0; j < 3; ++j) {
            const float channel = m.number(entry + offsetof(PointLight, rgb) + sizeof(float) * j);
            if (!std::isfinite(channel))
                return false;
            out.rgb[i] |= unsigned(std::clamp(channel, 0.f, 255.f)) << (8 * j);
            float value = view[4*j+3];
            for (unsigned k = 0; k < 3; ++k)
                value = std::fma(view[4*j+k], m.number(position + sizeof(float) * k), value);
            if (!std::isfinite(value))
                return false;
            p[j] = value;
        }
        // At half the radius the game requests a quarter of the
        // intensity. A negative reference distance disables attenuation.
        p[3] = radius < 0 ? 0 : 12.f / (radius * radius);
        if (!std::isfinite(p[3]))
            return false;
        ++out.count;
    }
    return true;
}

inline bool readImage(play::Memory m, uint32_t tar, Layer &out) {
    using guest::Tar;
    using guest::ShapeHeader;
    if (!m.contains(tar, sizeof(Tar)))
        return false;
    const auto shape = m.word(tar + offsetof(Tar, shape));
    if (!m.contains(shape, sizeof(ShapeHeader) + sizeof(guest::Word)))
        return false;
    // EAGL SHAPE pixels are inline or at a relative offset. Check the
    // authored header against the TAR in case the shape was just swapped.
    const auto dims = m.word(shape + offsetof(ShapeHeader, dimensions));
    const auto id = m.word(shape + offsetof(ShapeHeader, typeAndLink)) >> 24;
    const auto d = m.word(tar + offsetof(Tar, image0));
    const bool indirect = m.word(shape + offsetof(ShapeHeader, flags)) & 0x10000000;
    const uint64_t pixels = uint64_t(shape) +
        (indirect ? m.word(shape + sizeof(ShapeHeader)) : sizeof(ShapeHeader));
    auto &img = out.image;
    img.width = dims >> 16;
    img.height = dims & 65535;
    img.format = m.word(tar + offsetof(Tar, format));
    img.levels = m.word(tar + offsetof(Tar, levels));
    img.address = (m.word(tar + offsetof(Tar, image3)) & 0xffffff) << 5;
    if (id != 16 + img.format || pixels != uint64_t(0x80000000) + img.address ||
        (d & 0xffffff) != ((img.format << 20) | ((img.height - 1) << 10) | (img.width - 1)))
        return false;
    if (m.word(tar + offsetof(Tar, usesPalette))) {
        img.paletteFormat = (m.word(tar + offsetof(Tar, tlut)) >> 10) & 3;
        img.palette = (m.word(tar + offsetof(Tar, loadTlut)) & 0x1fffff) << 5;
        img.colors = m.word(tar + offsetof(Tar, paletteCountAndPadding)) >> 16;
    }
    auto &s = out.sampler;
    s = {m.word(tar + offsetof(Tar, wrapU)), m.word(tar + offsetof(Tar, wrapV)),
         m.word(tar + offsetof(Tar, filter)), m.word(tar + offsetof(Tar, mip)),
         m.number(tar + offsetof(Tar, bias))};
    return img.valid() && img.address < 0x1800000 && img.palette < 0x1800000 &&
           s.u <= 2 && s.v <= 2 && s.filter >= 1 && s.filter <= 3 && s.mip <= 2 &&
           std::isfinite(s.bias) && std::abs(s.bias) <= 8;
}

// Pre-expanded triangle arrays use the same state layout as authored strips.
inline bool renderState(play::Memory m, uint32_t state, Draw &out, bool arrays = false,
                        bool emitter = false) {
    using guest::PrimitiveState;
    using guest::FogSettings;
    if (!m.contains(state, sizeof(PrimitiveState)))
        return false;
    const auto primitive = m.word(state + offsetof(PrimitiveState, primitive));
    if (primitive != 0x98 && !(arrays && primitive == 0x90))
        return false;
    if (out.fog || emitter) {
        const auto view = currentView(m);
        const auto context = view ? m.word(view + offsetof(guest::Viewport, context)) : 0;
        const auto ext = m.contains(context, sizeof(guest::ContextBase::extension)) ?
            m.word(context + offsetof(guest::ContextBase, extension)) : 0;
        // ParticleRender switches the active context per emitter, even
        // when two consecutive systems share the same texture.
        const bool hasFog = m.contains(ext, sizeof(FogSettings));
        if (emitter)
            out.fog = hasFog && m.word(ext + offsetof(FogSettings, enabled)) != 0;
        if (out.fog && hasFog && m.word(ext + offsetof(FogSettings, mode)) == 2) {
            const float start = m.number(ext + offsetof(FogSettings, start));
            const float end = m.number(ext + offsetof(FogSettings, end));
            if (std::isfinite(start) && std::isfinite(end) && end > start) {
                out.fogStart = start;
                out.fogEnd = end;
                out.fogRGBA = m.word(ext + offsetof(FogSettings, rgba));
            }
        }
    }
    out.depth = m.word(state + offsetof(PrimitiveState, depth));
    out.blend = m.word(state + offsetof(PrimitiveState, transparency)) == 1 ?
        m.word(state + offsetof(PrimitiveState, blend)) : 0;
    // Custom GX_BM_SUBTRACT ignores the supplied factors and always
    // subtracts source from destination. This occurs on carrier decals.
    if (out.blend == 6 && m.word(state + offsetof(PrimitiveState, customMode)) == 3)
        out.blend = 5;
    out.alphaRef = m.word(state + offsetof(PrimitiveState, alphaRef));
    out.alphaFunc = m.word(state + offsetof(PrimitiveState, alphaFunc));
    out.testAlpha = m.word(state + offsetof(PrimitiveState, testAlpha)) != 0;
    const auto direction = m.word(state + offsetof(PrimitiveState, direction));
    const auto writes = m.word(state + offsetof(PrimitiveState, depthWrites));
    const bool clockwise = direction ? direction == 2 : m.word(0x802ce2d0) != 0;
    out.cull = !m.word(state + offsetof(PrimitiveState, cull)) ? 0 : clockwise ? 2 : 1;
    out.writeDepth = writes ? writes == 1 : m.word(0x802ce2d4) != 0;
    if (out.depth > 7 || out.alphaFunc > 7 || out.alphaRef > 255 ||
        out.blend > 6 || direction > 2 || writes > 2)
        return false;
    return true;
}

inline bool drawState(play::Memory m, uint32_t record, uint32_t pc, unsigned fields,
                      bool rigid, Draw &out) {
    if (!m.ram || fields < 4 || fields > 6 || !m.contains(record, sizeof(guest::PCode)))
        return false;
    const uint32_t params = m.word(record + offsetof(guest::PCode, parameters));
    const unsigned n = fields - 3, stateSlot = 7 + n;
    const bool environment = pc == WorldEnvironment;
    if (environment && (rigid || n != 1))
        return false;
    const unsigned origin = stateSlot + 1 + n + environment;
    const unsigned fogSlot = origin + !rigid;
    const unsigned uvSlot = fogSlot + 2;
    if (!m.contains(params, (uvSlot + n) * sizeof(guest::Parameter)))
        return false;
    const auto param = [&](unsigned slot) { return m.word(params + guest::parameterValueOffset(slot)); };
    const auto state = param(stateSlot), fog = param(fogSlot);
    if (!m.contains(fog, sizeof(guest::MaterialFlags)) ||
        (!rigid && !param(origin)) || !modelMatrix(m, param(rigid ? 1 : 2),
                                                  rigid ? 0 : param(origin), out.model) ||
        !perspective(m, out.projection))
        return false;
    out.method = pc;
    out.block = m.word(record + offsetof(guest::PCode, block));
    out.count = n;
    out.fog = m.number(fog + offsetof(guest::MaterialFlags, fog)) == 1;
    if ((cameraFade(pc) || environment) && !transpose(m, param(1), out.normal))
        return false;
    out.specialLayer = n == 3 && m.number(fog + offsetof(guest::MaterialFlags, layerMode)) == 6;
    if (!renderState(m, state, out))
        return false;
    for (unsigned i = 0; i < n; ++i)
        if (!transpose(m, param(uvSlot + i), out.layers[i].uv) ||
            !readImage(m, param(stateSlot + 1 + i), out.layers[i]))
            return false;
    if (environment) {
        auto &reflection = out.layers[1];
        if (!readImage(m, param(10), reflection))
            return false;
        reflection.sampler.u = reflection.sampler.v = 0;
        reflection.sampler.filter = 2;
        // TEXMTX9 maps signed normal X and inverted Y into the unit square.
        reflection.uv = {0, 0, 0, .5f, 0, 0, 0, .5f, 0, 0, 0, 1};
        for (unsigned i = 0; i < 3; ++i) {
            reflection.uv[i] = .5f * out.normal[i];
            reflection.uv[4+i] = -.5f * out.normal[4+i];
        }
        out.count = 2;
    }
    return true;
}
} // namespace enhanced::eagl
