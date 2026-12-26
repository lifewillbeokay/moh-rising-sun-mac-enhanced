// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglDraw.hpp"
#include "Skinning.hpp"

namespace enhanced::eagl {
constexpr bool actorMethod(unsigned pc) { return pc == 0x801d6c5c || pc == 0x801d75d0; }

// One EAGL skin material binds up to ten blended matrix slots. The
// independent pass reads the parameter table before the matrix upload.
struct alignas(16) Skeleton {
    std::array<Matrix, skin::Slots> rows;
    skin::Row ambient, colors[3], directions[3];
};
static_assert(sizeof(Skeleton) == 592);

inline void pose(const skin::Packet &packet, Skeleton &s) {
    for (unsigned j = 0; j < packet.count; ++j) {
        const auto &slot = packet.slots[j];
        auto &out = s.rows[j];
        for (unsigned col = 0; col < 4; ++col) {
            float blended[4];
            for (unsigned i = 0; i < 4; ++i) {
                float v = slot.bones[0][i][col] * slot.weights[0];
                if (slot.weights[3]) {
                    v = std::fma(slot.bones[1][i][col], slot.weights[1], v);
                    v = std::fma(slot.bones[2][i][col], slot.weights[2], v);
                }
                blended[i] = v;
            }
            for (unsigned r = 0; r < 3; ++r) {
                float v = blended[0] * packet.transform[0][r];
                for (unsigned i = 1; i < 4; ++i)
                    v = std::fma(blended[i], packet.transform[i][r], v);
                out[4 * r + col] = v;
            }
        }
    }
}

// Actors and lit color geometry share the same directional-light record.
// Callers have checked the complete 108-byte record and its view matrix.
inline void lighting(play::Memory m, uint32_t lights, const Matrix &view, Skeleton &s) {
    auto intensity = [&](uint32_t addr) {
        const auto value = m.number(addr);
        return std::isfinite(value) ? std::trunc(std::clamp(value, 0.f, 1.f) * 255.f) : 0.f;
    };
    for (unsigned j = 0; j < 3; ++j) {
        s.ambient[j] = intensity(lights + 96 + j * 4);
        for (unsigned i = 0; i < 3; ++i) {
            s.colors[i][j] = intensity(lights + 48 + i * 16 + j * 4);
            float v = 0;
            for (unsigned k = 0; k < 3; ++k)
                v += view[4 * j + k] * m.number(lights + i * 16 + k * 4);
            s.directions[i][j] = std::isfinite(v) ? v * 1048576.f : 0.f;
        }
    }
}

// Both Msh_Color and the rigid Msh_Texture families use block 4
// for three directional lights in view space.
inline bool objectLights(play::Memory m, uint32_t params, Skeleton &out) {
    if (!m.contains(params, 32))
        return false;
    const auto view = m.word(params + 20), lights = m.word(params + 28);
    Matrix basis;
    if (!m.contains(lights, 108) || !transpose(m, view, basis))
        return false;
    lighting(m, lights, basis, out);
    return true;
}

inline bool actorState(play::Memory m, uint32_t record, unsigned pc, unsigned slots,
                       Skeleton &s, Draw &draw) {
    if (!m.ram || !actorMethod(pc) || !m.contains(record, 192))
        return false;
    const auto params = m.word(record);
    if (!m.contains(params, 88) || m.word(record + 12) != 0)
        return false;
    const auto param = [&](unsigned i) { return m.word(params + 8 * i + 4); };
    const auto lights = param(5);
    Matrix view;
    skin::Packet palette;
    draw.method = pc;
    draw.fog = pc == 0x801d6c5c;
    draw.count = 1;
    draw.layers[0].uv = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    if (!perspective(m, draw.projection) || !renderState(m, param(10), draw) ||
        !readImage(m, param(9), draw.layers[0]) || !m.contains(lights, 108) ||
        !transpose(m, param(4), view) || !slots || slots > m.word(params + 16) ||
        !skin::unpack(m, param(2), m.word(params + 16), param(1), param(3), palette))
        return false;
    draw.motionOwner = param(1); // Instance bone palette, shared by this actor's strips.
    pose(palette, s);
    lighting(m, lights, view, s);
    return true;
}
} // namespace enhanced::eagl
