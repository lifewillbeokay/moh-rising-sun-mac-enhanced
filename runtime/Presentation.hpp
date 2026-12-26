// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Play.hpp"
#include "UILayout.hpp"

namespace enhanced::presentation {
namespace ui = layout::ui;
using ui::Message;
struct Panel {
    float original = 0, bottom = 0, top = 0;
};

// PopUpMessage::GetString returns the inline 48-byte text at +30. Only
// annotate live US tutorial instructions. Mission/subtitle text stays untouched.
inline int promptAction(play::Memory mem) {
    auto base = mem.word(ui::HandlerPointer);
    if (!mem.contains(base, sizeof(ui::Handler::groups)))
        return Unbound;
    for (unsigned i = 0; i < ui::Slots; ++i) {
        const uint32_t slot = base + ui::Upper + sizeof(Message) * i;
        if (mem.word(slot + offsetof(Message, available)) >> 24 ||
            ((mem.word(slot + offsetof(Message, screenY)) >> 8) & 255) != 1)
            continue;
        const auto *text = reinterpret_cast<const char *>(
            mem.ram + (slot - 0x80000000u) + offsetof(Message, text));
        const auto *end = static_cast<const char *>(std::memchr(text, 0, sizeof(Message::text)));
        if (!end)
            continue;
        const std::string_view line(text, end - text);
        constexpr std::pair<std::string_view, int> cues[] = {
            {"Press ACTION", A}, {"Hold ACTION", A}, {"Press JUMP", Y}, {"Press CROUCH", B},
            {"Use AIM", LeftTrigger}, {"Press FIRE", RightTrigger}
        };
        for (auto [prefix, button] : cues)
            if (line.find(prefix) == 0 && (line == prefix || line[prefix.size()] == ' '))
                return button;
    }
    return Unbound;
}

// Snapshot the four upper message slots on the guest thread. The stock
// background uses a different line advance from the laid-out messages.
inline Panel popup(play::Memory mem) {
    const auto base = mem.word(ui::HandlerPointer);
    if (!mem.contains(base, sizeof(ui::Handler)))
        return {};
    const float height = mem.number(base + offsetof(ui::Handler, lineHeight));
    const float scale = mem.number(ui::ScaleY);
    const float offset = mem.number(ui::OffsetY);
    const float spacing = mem.number(ui::HeightScale);
    if (!(height > 0 && height < 36 && scale > 0 && scale <= 2 &&
          offset >= 0 && offset < 100 && spacing > 0 && spacing <= 2))
        return {};
    unsigned rows = 0, first = 111, end = 0;
    for (unsigned i = 0; i < ui::Slots; ++i) {
        const uint32_t slot = base + ui::Upper + sizeof(Message) * i;
        const auto layout = mem.word(slot + offsetof(Message, screenY));
        if (mem.word(slot + offsetof(Message, available)) >> 24 || ((layout >> 8) & 255) != 1)
            continue;
        const unsigned y = layout >> 16;
        const unsigned size = mem.word(slot + offsetof(Message, textSize)) >> 16;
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

// Gameplay subtitles use four independent slots in group 1. The original
// backdrop always reserves every row. The subtitle font uses the stored Y
// directly, unlike the snapped upper messages. Leave the text itself alone.
struct Subtitle {
    float top = 0, bottom = 0;
};
inline Subtitle subtitle(play::Memory mem) {
    const auto base = mem.word(ui::HandlerPointer);
    if (!mem.contains(base, sizeof(ui::Handler)))
        return {};
    unsigned first = 448, last = 0;
    for (unsigned i = 0; i < ui::Slots; ++i) {
        const uint32_t slot = base + ui::Subtitles + sizeof(Message) * i;
        if (mem.word(slot + offsetof(Message, available)) >> 24)
            continue;
        const auto layout = mem.word(slot + offsetof(Message, screenY));
        const unsigned property = (layout >> 8) & 255;
        // Scroll (4) copies the pending top to screenLocY on the next draw.
        const unsigned y = property == 4 ? mem.word(slot + ui::TopWord) & 0xffff : layout >> 16;
        const auto placement = mem.word(slot + offsetof(Message, placement));
        if ((placement >> 24) != 1 || (placement & 0xffff) != 93 ||
            (property != 1 && property != 4) ||
            mem.word(slot + offsetof(Message, textSize)) >> 16 != 22 ||
            y < 335 || y > 401 || (401 - y) % 22)
            return {};
        first = std::min(first, y);
        last = std::max(last, y);
    }
    // Visible glyphs start about two units above the line origin.
    return last ? Subtitle{float(first) - 8, float(last) + 24} : Subtitle{};
}

// Validate all four vertices before changing either edge of a background.
// The fade, pause shade and font are separate.
inline bool fitStrip(unsigned char *data, int colorOffset, float oldTop, float oldBottom,
                     float top, float bottom) {
    constexpr int stride = 24;
    if (colorOffset < 8 || colorOffset > stride - 4)
        return false;
    for (int i = 0; i < 4; ++i) {
        const auto *v = data + stride * i;
        float xy[2];
        uint32_t color;
        std::memcpy(xy, v, sizeof(xy));
        std::memcpy(&color, v + colorOffset, sizeof(color));
        if (xy[0] != (i < 2 ? 0 : 640) || xy[1] != (i % 2 ? oldBottom : oldTop) ||
            color != 0xc0808080u)
            return false;
    }
    for (int i = 0; i < 4; ++i) {
        const float y = i % 2 ? bottom : top;
        std::memcpy(data + i * stride + 4, &y, sizeof(y));
    }
    return true;
}
inline bool expandPanel(Panel panel, unsigned char *data, int colorOffset) {
    return panel.original > 0 && panel.bottom >= panel.original && panel.bottom <= 128 &&
           panel.top > 0 && panel.top < panel.original &&
           fitStrip(data, colorOffset, 0, panel.original, panel.top, panel.bottom);
}
inline bool fitSubtitle(Subtitle box, unsigned char *data, int colorOffset) {
    // GR8E69 snaps 322 to 307 for the background only. Keep other layouts intact.
    return box.top >= 327 && box.bottom <= 425 && box.bottom - box.top >= 32 &&
           fitStrip(data, colorOffset, 307, 448, box.top, box.bottom);
}
// Enhanced runs the CPU and FIFO on the same thread.
inline Panel panel;
inline Subtitle dialogue;

struct HudVertex { float x, y, z; uint32_t color; float u, v; };
static_assert(sizeof(HudVertex) == 24);

inline float hudMarginShift(const Session &s) {
    const int ratio = s.activeAspect;
    if (!s.single || !s.wide || !s.logical || s.pausedView || ratio < 1 || ratio > 3)
        return 0;
    return 320.f * (play::widthFactor(ratio) - 1.f);
}

inline void shiftHud(unsigned char *data, unsigned count, float offset) {
    for (unsigned i = 0; i < count; ++i) {
        float x;
        std::memcpy(&x, data + i * sizeof(HudVertex), sizeof(x));
        x += offset;
        std::memcpy(data + i * sizeof(HudVertex), &x, sizeof(x));
    }
}

// The dial, rim and health arc each submit eight textured triangles.
// Damage wedges can share a draw. All pivot on the same 640x448 HUD point.
// Validate the complete fan before moving any vertex in the decoded buffer.
inline bool anchorCompass(const Session &s, unsigned char *data, unsigned count) {
    if (count != 24 && (!count || count > 12 || count % 3))
        return false;
    const float offset = hudMarginShift(s);
    if (!offset)
        return false;
    for (unsigned i = 0; i < count; ++i) {
        HudVertex p;
        std::memcpy(&p, data + i * sizeof(p), sizeof(p));
        if (p.z != 0)
            return false;
        if (i % 3 == 0) {
            if (p.x != 72 || p.y != 384 || p.u != .5f || p.v != .5f)
                return false;
        } else if (count == 24) {
            // The face rotates and a partially filled meter clips one edge.
            const float dx = p.x - 72, dy = p.y - 384;
            const float r2 = dx * dx + dy * dy;
            if (!(r2 >= 4095 && r2 <= 8193 && p.u >= 0 && p.u <= 1 && p.v >= 0 && p.v <= 1 &&
                  (p.u == 0 || p.u == 1 || p.v == 0 || p.v == 1)))
                return false;
        } else if ((p.x != 8 && p.x != 136) || (p.y != 320 && p.y != 448) ||
                   p.u != (p.x - 8) / 128 || p.v != (p.y - 320) / 128) {
            return false;
        }
    }
    shiftHud(data, count, -offset);
    return true;
}

// DrawBulletStats uses two 48-unit strips and separate runs for the clip,
// reserve and grenades. DrawWeaponName is right-justified above them.
// Match whole draws in 640x448 space before touching the decoded buffer.
inline bool ammoIcon(const HudVertex *v) {
    const float left = v[0].x;
    if (left != 360 && left != 506)
        return false;
    for (unsigned i = 0; i < 4; ++i) {
        const float u = i / 2, t = i % 2;
        if (v[i].x != left + 48 * u || v[i].y != 380 + 48 * t || v[i].z != 0 ||
            v[i].u != u || v[i].v != t || (v[i].color & 0xffffff) != 0x808080)
            return false;
    }
    return true;
}

inline constexpr unsigned MaxHudGlyphs = 40;

inline bool anchorAmmo(const Session &s, unsigned char *data, unsigned count) {
    if (!count || count % 4 || count > 4 * MaxHudGlyphs)
        return false;
    const float offset = hudMarginShift(s);
    if (!offset)
        return false;
    HudVertex quad[4];
    std::memcpy(quad, data, sizeof(quad));
    if (count == 4 && ammoIcon(quad)) {
        shiftHud(data, count, offset);
        return true;
    }

    // The font sometimes prefixes a run with two empty quads. Keep those
    // vertices intact. Visible glyphs use half-pixel positions and winding
    // different from the icon strips.
    const HudVertex empty[8]{};
    const unsigned first = count > 8 && !std::memcmp(data, empty, sizeof(empty)) ? 8 : 0;
    float left = 0, right = 0;
    bool digits = false;
    for (unsigned i = first; i < count; i += 4) {
        std::memcpy(quad, data + i * sizeof(HudVertex), sizeof(quad));
        const auto &[a, b, c, d] = quad;
        if (i == first) {
            left = a.x;
            digits = a.y == 396.5f;
        }
        if (!(a.x >= 200 && a.x < b.x && b.x <= 640 && a.x > right - 4 &&
              a.y < d.y && a.x == d.x && b.x == c.x && a.y == b.y && d.y == c.y &&
              a.u >= 0 && a.u < b.u && b.u <= 1 && a.u == d.u && b.u == c.u &&
              a.v >= 0 && a.v < d.v && d.v <= 1 && a.v == b.v && d.v == c.v))
            return false;
        if (digits ? (a.y != 396.5f || d.y != 420.5f || b.x - a.x > 20)
                   : (a.y < 350.5f || d.y > 375.5f))
            return false;
        for (const auto &v : quad)
            if (v.z != 0 || (v.color & 0xffffff) != 0xffffff ||
                v.x - std::floor(v.x) != .5f || v.y - std::floor(v.y) != .5f)
                return false;
        right = b.x;
    }
    if (digits) {
        if (count - first > 20 || !(std::abs(right - 506) <= 3 || std::abs(left - 554) <= 3 ||
                                    std::abs(left - 408) <= 3))
            return false;
    } else if (std::abs(right - 584) > 3) {
        return false;
    }
    shiftHud(data + first * sizeof(HudVertex), count - first, offset);
    return true;
}

// Both the decoded Reference buffer and Direct's private orthographic
// vertices enter here, before conversion to renderer-specific strips.
inline bool anchorHud(const Session &s, unsigned char *data, unsigned count) {
    return anchorCompass(s, data, count) || anchorAmmo(s, data, count);
}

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
