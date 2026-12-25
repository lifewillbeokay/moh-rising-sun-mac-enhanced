// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Play.hpp"

namespace enhanced::presentation {
struct Panel {
    float original = 0, bottom = 0, top = 0;
};

// Snapshot the four upper message slots on the guest thread. The stock
// background uses a different line advance from the laid-out messages.
inline Panel popup(play::Memory mem) {
    const auto base = mem.word(0x80326390);
    if (!mem.contains(base, 0x6c8))
        return {};
    const float height = mem.number(base + 0x6c4);
    const float scale = mem.number(0x802c1b94);
    const float offset = mem.number(0x802c1b9c);
    const float spacing = mem.number(0x80452580);
    if (!(height > 0 && height < 36 && scale > 0 && scale <= 2 &&
          offset >= 0 && offset < 100 && spacing > 0 && spacing <= 2))
        return {};
    unsigned rows = 0, first = 111, end = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const auto slot = base + 0x500 + 80 * i;
        const auto layout = mem.word(slot + 4);
        if (mem.word(slot + 24) >> 24 || ((layout >> 8) & 255) != 1)
            continue;
        const unsigned y = layout >> 16, size = mem.word(slot + 12) >> 16;
        if (!size || size > 48 || y > 110)
            return {};
        ++rows;
        first = std::min(first, static_cast<unsigned>(y));
        end = std::max(end, y + size);
    }
    if (!rows)
        return {};
    const auto snap = [=](float y) { return std::round(y * scale + offset); };
    // The font has a small inset at its baseline. Leave equal visible space
    // above the first glyph and below the last descender.
    return {snap((rows + 0.5f) * height * spacing), snap(end) + 3,
            std::max(0.f, snap(first) - 6)};
}

// Only the verified top-edge strip. Validate all four vertices before
// changing the vertical bounds. The fade, pause shade and font are separate.
inline bool expandPanel(Panel panel, unsigned char *data, int colorOffset) {
    constexpr int stride = 24;
    if (!(panel.original > 0 && panel.bottom >= panel.original && panel.bottom <= 128 &&
          panel.top > 0 && panel.top < panel.original) ||
        colorOffset < 8 || colorOffset > stride - 4)
        return false;
    for (int i = 0; i < 4; ++i) {
        const auto *v = data + stride * i;
        float xy[2];
        uint32_t color;
        std::memcpy(xy, v, sizeof(xy));
        std::memcpy(&color, v + colorOffset, sizeof(color));
        if (xy[0] != (i < 2 ? 0 : 640) || xy[1] != (i % 2 ? panel.original : 0) ||
            color != 0xc0808080u)
            return false;
    }
    for (int i = 0; i < 4; ++i) {
        const float y = i % 2 ? panel.bottom : panel.top;
        std::memcpy(data + i * stride + 4, &y, sizeof(y));
    }
    return true;
}
inline Panel panel; // Enhanced runs the CPU and FIFO on the same thread.

// CFader draws one untextured solid strip at z=1. Preserve the exact
// color/alpha animation. A partial quad, gradient or HUD element must fail.
inline bool widenFlash(const Session &s, unsigned char *data) {
    if (!s.single || !s.wide)
        return false;
    uint32_t first;
    std::memcpy(&first, data + 12, 4);
    for (int i = 0; i < 4; ++i) {
        float xyz[3];
        uint32_t color;
        std::memcpy(xyz, data + i * 16, 12);
        std::memcpy(&color, data + i * 16 + 12, 4);
        if (xyz[0] != (i % 2 ? 640.f : 0.f) || xyz[1] != (i < 2 ? 0.f : 448.f) ||
            xyz[2] != 1.f || color != first)
            return false;
    }
    const float half = 320.f * play::widthFactor(s.activeAspect);
    for (int i = 0; i < 4; ++i) {
        const float x = 320.f + (i % 2 ? half : -half);
        std::memcpy(data + 16 * i, &x, 4);
    }
    return true;
}

struct Size {
    unsigned w, h;
    bool operator==(const Size &other) const { return w == other.w && h == other.h; }
};
enum class Media { None, Movie, Loading };
struct Planes {
    std::array<Size, 7> source{};
    Media classify(unsigned mask) const {
        // The decoder binds four short auxiliary strips alongside the
        // three image planes. Verify the strips but never resample them.
        if (mask == 0x7f && source[0] == Size{160, 112} && source[1] == source[0] &&
            source[2] == Size{320, 224} && source[3] == Size{160, 4} && source[4] == source[3] &&
            source[5] == Size{320, 4} && source[6] == source[5])
            return Media::Movie;
        if (mask == 1 && source[0] == Size{640, 448})
            return Media::Loading;
        return Media::None;
    }
};
// Set only during BindTextures for the detected orthographic draw. Keep
// normalized UVs and the guest's aspect fit, including letterboxing.
inline thread_local Media binding = Media::None;
inline thread_local unsigned filtered = 0;

// Upscaled movie planes are in screen order. Use direct coordinates during
// just this draw, then restore the original indirect lookups for both the
// specialized and generic pipelines. Never change the game's FIFO or RAM.
template <class Stage, class Manager> struct MovieCoordinates {
    Stage *stages;
    Manager &manager;
    std::array<uint32_t, 5> saved;
    MovieCoordinates(Stage *source, Manager &shader, bool direct)
        : stages(direct ? source : nullptr), manager(shader) {
        if (!stages)
            return;
        for (unsigned i = 0; i < saved.size(); ++i) {
            saved[i] = stages[i].hex;
            stages[i].hex = 0;
        }
        manager.SetTevIndirectChanged();
    }
    ~MovieCoordinates() {
        if (!stages)
            return;
        for (unsigned i = 0; i < saved.size(); ++i)
            stages[i].hex = saved[i];
        manager.SetTevIndirectChanged();
    }
    MovieCoordinates(const MovieCoordinates &) = delete;
    MovieCoordinates &operator=(const MovieCoordinates &) = delete;
};
inline unsigned multiplier(Media media, unsigned unit, int scale) {
    if (scale < 1 || scale > MaxScale)
        return 1;
    if (media == Media::Movie && unit < 3)
        return 2 * scale;
    if (media == Media::Loading && unit == 0)
        return scale;
    return 1;
}
} // namespace enhanced::presentation
