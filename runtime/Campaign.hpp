// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include <cstdio>

namespace enhanced::campaign {
// Test-only. Pad polling can run several times per tick. Choose the burst
// from the update and seed alone, independent of poll count and frame rate.
inline Pad controls(unsigned update, unsigned start, unsigned seed) {
    if (!seed || !start || update < start)
        return replayPad(update, start);
    const unsigned elapsed = update - start;
    unsigned value = seed + (1 + elapsed / 24) * 0x9e3779b9u;
    value = (value ^ (value >> 16)) * 0x7feb352du;
    value = (value ^ (value >> 15)) * 0x846ca68bu;
    value ^= value >> 16;
    Pad p{};
    if (elapsed % 24 < 20) {
        p.y = (value & 3) == 0 ? 0 : 0.65;
        p.x = ((int(value >> 2) & 3) % 3 - 1) * 0.45;
        p.cx = (int((value >> 4) % 5) - 2) * 0.18;
        p.buttons[LeftTrigger] = (value >> 8) & 1;
        p.buttons[RightTrigger] = ((value & 512) || elapsed < 24) && elapsed % 24 < 8;
    }
    return p;
}

struct Snapshot {
    unsigned living = 0, friendly = 0, moving = 0, cover = 0, actors = 0;
    unsigned long long decisions = 14695981039346656037ull, positions = decisions;
    bool valid = true;

    static void add(unsigned long long &hash, unsigned v) {
        hash = (hash ^ v) * 1099511628211ull;
    }
    int fixed(float value) {
        if (!std::isfinite(value) || std::abs(value) > 1000000) {
            valid = false;
            return 0;
        }
        return int(std::round(value * 1000.f));
    }
    // Stable within one checkpoint. Keep game addresses and RAM private.
    void read(play::Memory m) {
        auto ai = m.word(0x802c344c);
        for (unsigned i = 0; ai && i < 128; ++i, ai = m.word(ai)) {
            if (!m.contains(ai, 0x734)) {
                valid = false;
                return;
            }
            const unsigned kind = m.word(ai + 0x598) >> 16;
            if (kind != 0x0104 && kind != 0x0204 && kind != 0x0207)
                continue;
            ++actors;
            const auto hp = fixed(m.number(ai + 0x730));
            const auto behavior = m.word(ai + 0x378);
            const auto walk = m.word(ai + 0x1ec);
            if (hp > 0) {
                ++living;
                friendly += kind == 0x0104;
                moving += walk != 0;
                cover += behavior == ai + 0xd10;
            }
            add(decisions, kind);
            add(decisions, hp);
            add(decisions, behavior ? behavior - ai : 0);
            add(decisions, walk);
            for (int j = 0; j < 3; ++j)
                add(positions, fixed(m.number(ai + 0x30 + 4 * j)));
        }
        valid &= !ai;
    }
};

inline void record(play::Memory m, unsigned player, unsigned update, int aspect, unsigned seed) {
    Snapshot s;
    s.read(m);
    s.valid &= player != 0;
    auto field = [&](unsigned offset) { return player ? s.fixed(m.number(player + offset)) : 0; };
    const auto x = field(128), y = field(132), z = field(136);
    const auto yaw = field(0x274), pitch = field(0x278);
    std::fprintf(stderr, "[campaign] update=%u ratio=%d seed=%u valid=%d x=%d y=%d z=%d "
                 "yaw=%d pitch=%d actors=%u living=%u friendly=%u moving=%u cover=%u "
                 "decisions=%llu positions=%llu buttons=%u sticks=%u pressure=%u\n",
                 update, aspect, seed, int(s.valid), x, y, z, yaw, pitch, s.actors, s.living,
                 s.friendly, s.moving, s.cover, s.decisions, s.positions,
                 m.word(0x8040f398) >> 16, (m.word(0x8040f398) << 16) | (m.word(0x8040f39c) >> 16),
                 m.word(0x8040f39c) & 0xffff);
}
} // namespace enhanced::campaign
