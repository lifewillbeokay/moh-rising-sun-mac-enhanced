// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Native60Weapons.hpp"
#include <cstdio>

namespace enhanced::native60 {
// After the repeatable flat sweep, correct for recoil like a player. The
// test follows a fixed arc in world space using only the camera direction.
// It never reads targets or writes to game state.
struct SweepStick { int8_t x, y; };
inline std::atomic<SweepStick> sweepStick{};
inline SweepStick scan(unsigned field, float x, float y, float z) {
    if (field < 684)
        return {};
    const unsigned elapsed = field - 684;
    const float yaw = std::atan2(y, x) * 57.29578f;
    const float pitch = std::atan2(z, std::hypot(x, y)) * 57.29578f;
    // The follow-up uses fixed aim directions observed during the
    // firefight. Sweep vertically between the two edges of each band.
    struct Band { unsigned end; float yaw, low, high; };
    constexpr Band bands[] = {
        {26, -6.3, -15.5, -11.1}, {42, -6.2, -23.0, -15.4}, {90, 15, -24, -18},
        {110, 22, -13, -9}, {180, -21, -16, -13}, {270, 5.5, -16.8, -14},
        {360, -17, -14, -10.6}, {450, -26.5, -15, -13}, {530, 12, -22, -16.5},
        {640, -27, -14.5, -12},
    };
    const float weight = std::abs(int((field - 1) % 60) - 30) / 30.f;
    const auto steer = [](float gap) { return int8_t((gap > .43f) - (gap < -.43f)); };
    for (const auto &band : bands) {
        if (elapsed % 640 < band.end)
            return {steer(yaw - band.yaw), steer(band.low + weight * (band.high - band.low) - pitch)};
    }
    return {};
}

// Only disposable --smoke replays set this mode. Use the VI clock so the
// action lasts the same number of fields at either simulation frequency.
inline Pad controls(std::string_view mode, unsigned field) {
    Pad p{};
    // A separate, longer mounted-gun objective test starts at restore.
    if (mode == "sweep") {
        if (field && field < 2100) {
            p.cx = ((field + 38) / 76) % 2 ? -.6 : .6;
            if (field >= 684) {
                const auto stick = sweepStick.load();
                p.cx = stick.x * .30;
                p.cy = stick.y * .40;
            }
            p.buttons[RightTrigger] = 1;
        }
        return p;
    }
    if (field < 60 || field >= 420)
        return p;
    if (mode == "jump") {
        p.buttons[Y] = field >= 80 && field < 90;
        if (field >= 76 && field < 150)
            p.x = .75;
    }
    if (mode == "fire" || (mode == "burst" && field % 24 < 12))
        p.buttons[RightTrigger] = 1;
    if (mode == "move" || mode == "action") {
        if (field < 120)
            p.y = .75;
        if (field >= 158 && field < 218)
            p.cx = .58;
        if (mode == "action" && field >= 240 && field < 360)
            p.buttons[RightTrigger] = 1;
    }
    return p;
}
inline void record(Session &s, play::Memory m, unsigned logical, uint64_t micros) {
    const auto player = m.player();
    if (player && s.fieldReplay == "sweep")
        sweepStick = scan(s.testField + 1, m.number(player + weapon::CameraForward),
                          m.number(player + weapon::CameraForward + 4),
                          m.number(player + weapon::CameraForward + 8));
    const auto progress = m.progress();
    const auto gun = player ? WeaponClock::selected(m, player, m.pathFlags(player) & 0x8000) : 0u;
    const bool valid = m.contains(gun, sizeof(weapon::FiringWeaponPrefix));
    std::fprintf(stderr, "[native-field] field=%u update=%u native=%d wall=%llu wait=%u "
                         "timer=%u dt=%.2f shots=%u won=%u fired=%u cooldown=%.1f fx=%.6f fy=%.6f fz=%.6f\n",
                 ++s.testField, logical, int(s.native60Active.load()),
                 static_cast<unsigned long long>(micros), m.word(0x802c1b5c),
                 progress.timer, m.number(WeaponClock::NumTicks), progress.shots, unsigned(progress.won),
                 unsigned(valid && (m.word(gun + offsetof(weapon::FiringWeaponPrefix, status)) &
                                    WeaponClock::Fired)),
                 valid ? m.number(gun + offsetof(WeaponTiming, cooldown)) : 0.f,
                 player ? m.number(player + weapon::CameraForward) : 0.f,
                 player ? m.number(player + weapon::CameraForward + 4) : 0.f,
                 player ? m.number(player + weapon::CameraForward + 8) : 0.f);
}
} // namespace enhanced::native60
