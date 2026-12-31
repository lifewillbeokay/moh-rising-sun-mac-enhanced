// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Play.hpp"
#include <array>
#include <cmath>
#include <simd/simd.h>

namespace enhanced::audio::gunfire {
// GR8E69 rev 0. The first GetAzimuth in each caller uses the shooter's
// position. The second uses the projectile and must not replace the origin.
constexpr unsigned Azimuth = 0x80157054, Scheduled = 0x801626d8;
constexpr unsigned Callback = 0x80162934;
constexpr bool boundary(unsigned pc) { return pc == Azimuth || pc == Scheduled; }

struct CallSite {
    unsigned azimuthReturn, sendReturn, positionOffset, eventOffset;
};
inline constexpr CallSite FireBullet{0x8014ccb0, 0x8014ce00, 152, 72};
inline constexpr CallSite FireAllGuns{0x8010e438, 0x8010e558, 40, 136};

inline simd_float3 point(play::Memory m, unsigned p) {
    return simd_make_float3(m.number(p), m.number(p + 4), m.number(p + 8));
}

struct Context {
    unsigned player, restore, generation, level;
    bool operator==(const Context &) const = default;
};

struct Shot {
    simd_float3 origin{};
    unsigned id{}, frame{}, bearing{};
    float distance{};
};

// CPU only. The sound event lives on the caller's stack. Validate its
// identity after SoundSchedule::AddSounds returns a real event number.
struct Pending {
    Context context{};
    unsigned stack{}, frame{};
    const CallSite *site{};
    simd_float3 origin{};

    void capture(play::Memory m, Context ctx, unsigned tick, unsigned sp, unsigned lr,
                 unsigned position, unsigned listener) {
        const auto *source = lr == FireBullet.azimuthReturn ? &FireBullet :
                             lr == FireAllGuns.azimuthReturn ? &FireAllGuns : nullptr;
        if (!source)
            return;
        *this = {};
        if (listener != ctx.player || !m.contains(sp, source->positionOffset + 12) ||
            position != sp + source->positionOffset)
            return;
        *this = {ctx, sp, tick, source, point(m, position)};
    }

    Shot finish(play::Memory m, Context ctx, unsigned tick, unsigned sp, unsigned event, unsigned id) {
        // SendEvent saves LR at +68 in a 64-byte frame and keeps this in r29.
        const unsigned parent = stack;
        stack = 0;
        if (!id || !parent || context != ctx || frame != tick || !m.contains(sp, 72) ||
            sp + 64 != parent || m.word(sp + 68) != site->sendReturn ||
            event != parent + site->eventOffset ||
            !m.contains(event, 0x3c) || m.word(event + 0x38))
            return {};
        const float distance = m.number(event + 0x28);
        const auto delta = origin - point(m, ctx.player + play::guest::WorldPosition);
        if (!(distance > .05f && distance < 100000.f &&
              std::abs(simd_length(delta) - distance) < .01f))
            return {};
        return {origin, id, frame, m.word(event + 0x24), distance};
    }
};

struct History {
    // The game limits non-player gunshots to six concurrent events.
    // Keep room for handoff and delayed voices, independent of AX slot reuse.
    std::array<Shot, 16> shots{};
    unsigned next{};
    Context context{};
    void add(Context ctx, Shot shot) {
        if (!shot.id)
            return;
        if (context != ctx) {
            *this = {};
            context = ctx;
        }
        shots[next++ % shots.size()] = shot;
    }
    const Shot *find(unsigned frame, unsigned id, unsigned bearing, float distance) const {
        if (!id)
            return nullptr;
        for (unsigned i = 0; i < shots.size(); ++i) {
            const auto &s = shots[(next - 1 - i) % shots.size()];
            if (s.id == id && frame - s.frame <= 240 &&
                s.bearing == bearing && s.distance == distance)
                return &s;
        }
        return nullptr;
    }
};

void observe(play::Memory m, unsigned pc, unsigned lr, unsigned sp, unsigned arg, unsigned listener,
             unsigned event);
}
