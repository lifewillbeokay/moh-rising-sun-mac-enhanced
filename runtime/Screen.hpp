// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>

struct ImDrawData;

namespace enhanced::motion {
// Pixel bounds after VI crop and aspect correction. The right and bottom
// edges are exclusive, just like Metal's viewport and scissor.
struct ScreenRect {
    int x, y, right, bottom;
    bool operator==(const ScreenRect &) const = default;
    int width() const { return right - x; }
    int height() const { return bottom - y; }
    bool fits(unsigned w, unsigned h) const {
        return x >= 0 && y >= 0 && x < right && y < bottom &&
               unsigned(right) <= w && unsigned(bottom) <= h;
    }
};

struct ScreenCrop {
    int left = 0, top = 0, right = 0, bottom = 0;
};

struct ScreenLayout {
    ScreenRect source, target, viewport;
    int width, height;
    float inputScale;
};

// Enhanced uses the VI active picture for Original and an explicit lens
// for each wide mode. Work in drawable pixels, including the backing scale.
// The input rectangle is the full VI selection, before any presenter crop.
inline std::optional<ScreenLayout> screenLayout(ScreenRect image, int width, int height, int scale,
                                                float vi, float lens, ScreenCrop cut = {},
                                                bool cropToAspect = false) {
    constexpr int limit = 16384;
    if (!image.fits(limit, limit) || width < 1 || height < 1 || width > limit || height > limit ||
        scale < 1 || scale > 4 || !(vi >= .25f && vi <= 4.f) ||
        !(lens == 0 || (lens >= 1.f && lens <= 4.f)))
        return {};
    for (int edge : {cut.left, cut.top, cut.right, cut.bottom})
        if (edge < 0 || edge > limit)
            return {};
    ScreenRect src{image.x + scale * cut.left, image.y + scale * cut.top,
                   image.right - scale * cut.right, image.bottom - scale * cut.bottom};
    if (!src.fits(limit, limit))
        return {};

    const float horizontal = float(src.width()) / image.width();
    const float vertical = float(src.height()) / image.height();
    const float aspect = lens ? lens : vi * (horizontal / vertical);
    if (!(aspect >= .125f && aspect <= 8.f))
        return {};
    const float window = float(width) / height;
    const float fit = cropToAspect ? (lens ? lens : 4.f / 3.f) : aspect;
    const float unit = window >= fit ? height / std::min(1.f, aspect / fit)
                                     : width / std::min(aspect, fit);
    const float w = aspect * unit, h = unit;
    if (w < 1 || h < 1 || w > limit || h > limit)
        return {};

    // Independently rounding both axes can change which column receives
    // a thin bar. Choose the closest shape, preferring the larger tie.
    int dx = 0, dy = 0;
    float error = 1.f;
    for (int x : {int(std::ceil(w)), int(w)})
        for (int y : {int(std::ceil(h)), int(h)}) {
            const float e = std::abs((float(x) / y) / (w / h) - 1.f);
            if (e < error) {
                dx = x;
                dy = y;
                error = e;
            }
        }
    if (!cropToAspect) {
        // A discrepancy of one VI pixel on just one axis can be caused
        // by the analog timing ratio. Keep exact texels when possible.
        if (dy == src.height() && std::abs(dx - src.width()) <= scale)
            dx = src.width();
        else if (dx == src.width() && std::abs(dy - src.height()) <= scale)
            dy = src.height();
        dx = std::min(dx, width);
        dy = std::min(dy, height);
    }
    const int x = int(std::round((width - dx) * .5f)), y = int(std::round((height - dy) * .5f));
    ScreenRect dst{std::max(x, 0), std::max(y, 0), std::min(x + dx, width), std::min(y + dy, height)};
    if (!dst.fits(width, height))
        return {};
    // A forced crop can center a viewport larger than the drawable.
    // Clip both sides against the same unmodified source extent.
    const int sx = src.width(), sy = src.height();
    src.x += (dst.x - x) * sx / dx;
    src.y += (dst.y - y) * sy / dy;
    src.right -= (x + dx - dst.right) * sx / dx;
    src.bottom -= (y + dy - dst.bottom) * sy / dy;
    if (!src.fits(limit, limit))
        return {};
    return ScreenLayout{src, dst, {x, y, x + dx, y + dy}, width, height, aspect / window};
}

// The VI sets the deadline for a game image. Extra drawable spacing
// belongs to the Metal worker. Carry the early-arrival history across
// the handoff to menus or a reference frame, never across another app.
inline auto screenDeadline(std::chrono::steady_clock::time_point now,
                           std::chrono::steady_clock::time_point due,
                           std::chrono::steady_clock::duration &offset, bool rush, bool smooth) {
    const auto early = std::min(now, due) - due;
    if (!smooth) {
        offset = early;
        return rush ? now : due;
    }
    // Ease into earlier presentation but recover quickly after a late frame.
    const auto change = early - offset;
    offset += change / (change.count() < 0 ? 100 : 2);
    return due + offset;
}

std::optional<ScreenRect> screenSource(std::uint64_t serial);
bool composeScreen(std::uint64_t serial, const ScreenLayout &layout,
                   const ImDrawData *ui, const std::function<void()> &reference);
void submitScreen(const ScreenLayout &layout, bool timed, bool compared, bool equal);
} // namespace enhanced::motion
