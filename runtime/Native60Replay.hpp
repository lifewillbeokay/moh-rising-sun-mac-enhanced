// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Play.hpp"
#include <cstdio>

namespace enhanced::native60 {
// Only disposable --smoke replays set this mode. Use the VI clock so the
// action lasts the same number of fields at either simulation frequency.
inline Pad controls(std::string_view mode, unsigned field) {
    Pad p{};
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
    const auto progress = m.progress();
    std::fprintf(stderr, "[native-field] field=%u update=%u native=%d wall=%llu wait=%u "
                         "timer=%u dt=%.2f shots=%u won=%u\n",
                 ++s.testField, logical, int(s.native60Active.load()),
                 static_cast<unsigned long long>(micros), m.word(0x802c1b5c),
                 progress.timer, m.number(0x802c51ec), progress.shots, int(progress.won));
}
} // namespace enhanced::native60
