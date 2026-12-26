// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Play.hpp"
#include <cstdio>

namespace enhanced::campaign {
namespace npc = layout::ai;
// Test-only. Pad polling can run several times per tick. Choose the burst
// from the update and seed alone, independent of poll count and frame rate.
inline Pad controls(unsigned update, unsigned start, unsigned seed, bool sustained = false) {
    if (sustained && !seed) {
        Pad p{};
        p.buttons[RightTrigger] = start && update >= start;
        return p;
    }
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
        auto ai = m.word(npc::FirstActor);
        for (unsigned i = 0; ai && i < 128; ++i, ai = m.word(ai + npc::NextGlobal)) {
            if (!m.contains(ai, sizeof(npc::Actor))) {
                valid = false;
                return;
            }
            const unsigned kind = m.word(ai + npc::Team) >> 16;
            if (kind != 0x0104 && kind != 0x0204 && kind != 0x0207)
                continue;
            ++actors;
            const auto hp = fixed(m.number(ai + offsetof(npc::Actor, health)));
            const auto behavior = m.word(ai + npc::CurrentBehavior);
            const auto walk = m.word(ai + npc::WalkType);
            if (hp > 0) {
                ++living;
                friendly += kind == 0x0104;
                moving += walk != 0;
                cover += behavior == ai + offsetof(npc::SoldierAI, cover);
            }
            add(decisions, kind);
            add(decisions, hp);
            add(decisions, behavior ? behavior - ai : 0);
            add(decisions, walk);
            for (int j = 0; j < 3; ++j)
                add(positions, fixed(m.number(ai + npc::Position + sizeof(float) * j)));
        }
        valid &= !ai;
    }
};

inline void record(play::Memory m, unsigned player, unsigned update, int aspect, unsigned seed) {
    Snapshot s;
    s.read(m);
    s.valid &= player != 0;
    auto field = [&](unsigned offset) { return player ? s.fixed(m.number(player + offset)) : 0; };
    using layout::player::PlayerPrefix;
    const auto x = field(offsetof(PlayerPrefix, localToWorld[3].x));
    const auto y = field(offsetof(PlayerPrefix, localToWorld[3].y));
    const auto z = field(offsetof(PlayerPrefix, localToWorld[3].z));
    const auto yaw = field(offsetof(PlayerPrefix, yaw)), pitch = field(offsetof(PlayerPrefix, pitch));
    std::fprintf(stderr, "[campaign] update=%u ratio=%d seed=%u valid=%d x=%d y=%d z=%d "
                 "yaw=%d pitch=%d actors=%u living=%u friendly=%u moving=%u cover=%u "
                 "decisions=%llu positions=%llu buttons=%u sticks=%u pressure=%u\n",
                 update, aspect, seed, int(s.valid), x, y, z, yaw, pitch, s.actors, s.living,
                 s.friendly, s.moving, s.cover, s.decisions, s.positions,
                 m.word(0x8040f398) >> 16, (m.word(0x8040f398) << 16) | (m.word(0x8040f39c) >> 16),
                 m.word(0x8040f39c) & 0xffff);
}
} // namespace enhanced::campaign
