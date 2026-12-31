// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Play.hpp"
#include <array>
#include <numbers>
#include <simd/simd.h>

namespace enhanced::audio {
struct Direction {
    float azimuth = 0, elevation = 0;
};
constexpr float Degrees = 180.f / std::numbers::pi_v<float>;

// Core Motion headphone axes and the game's listener axes are both
// right (+x), forward (+y), up (+z). Rotate the source opposite the head.
struct Pose {
    simd_quatf rotation = simd_quaternion(0.f, 0.f, 0.f, 1.f);
    bool active = false;
    Direction apply(Direction d) const {
        if (!active)
            return d;
        float a = d.azimuth / Degrees, e = d.elevation / Degrees;
        simd_float3 v = simd_act(rotation, simd_make_float3(std::sin(a) * std::cos(e),
                                                          std::cos(a) * std::cos(e), std::sin(e)));
        return {Degrees * std::atan2(v.x, v.y), Degrees * std::atan2(v.z, std::hypot(v.x, v.y))};
    }
};

struct Tracker {
    simd_quatf center{};
    double last = -1;
    Pose pose;
    void reset() { *this = {}; }
    // Timestamps advance on the device clock (seconds since boot).
    void update(simd_quatf q, double timestamp, double now) {
        float length = simd_length(q.vector);
        if (!(length > .99f && length < 1.01f && timestamp <= now + .05 && now - timestamp < .25)) {
            reset();
            return;
        }
        q = simd_normalize(q);
        if (!pose.active || timestamp < last || timestamp - last >= .25)
            center = q;
        last = timestamp;
        pose = {simd_mul(simd_inverse(q), center), true};
    }
};

// GR8E69 rev 0, read-only. SoundManager::schedule.entries is a circular
// dwi::list. A bank entry names an EA voice by generation and slot, not an
// AX index. Follow its single driver channel to the AXVPB and then __AXPB.
namespace layout {
constexpr unsigned Entries = 0x80330c60 + 0x837c + 0x208;
constexpr unsigned Bank = 0x802ea998, Position = 0x802eada8, Node = 0x802eadf0;
constexpr unsigned Globals = 0x804108fc, OutputChannels = 0x8041e434, Driver = 0x80410c40;
constexpr unsigned VoiceSize = 140, DriverChannels = 48, AXVoices = 64;
constexpr unsigned VPBs = 0x8042fa00, VPBSize = 0x22c, PBs = 0x426d00, PBSize = 244;
}

struct Source {
    unsigned channel = layout::DriverChannels;
    Direction direction;
    bool present = false, duplicate = false;
};
using Sources = std::array<Source, layout::AXVoices>;

inline unsigned axIndex(uint32_t addr) {
    if (addr >= 0x80000000u)
        addr -= 0x80000000u;
    unsigned delta = addr - layout::PBs;
    return delta < layout::PBSize * layout::AXVoices && delta % layout::PBSize == 0 ?
        delta / layout::PBSize : layout::AXVoices;
}

inline float elevation(play::Memory m, unsigned player, unsigned emitter, float distance) {
    // Short-lived events (including projectile impacts and voices) can
    // supply just a distance and azimuth with no persistent emitter.
    if (!emitter)
        return 0;
    const unsigned origin = player + play::guest::WorldPosition;
    float best = std::min(20.f, .1f * distance + .05f), angle = 0;
    auto consider = [&](unsigned pos) {
        float dx = m.number(pos) - m.number(origin), dy = m.number(pos + 4) - m.number(origin + 4);
        float dz = m.number(pos + 8) - m.number(origin + 8);
        float xy = std::hypot(dx, dy), error = std::abs(std::hypot(xy, dz) - distance);
        if (error < best) {
            angle = Degrees * std::atan2(dz, xy);
            best = error;
        }
    };
    if (m.word(emitter) == layout::Position) {
        consider(emitter + 4);
    } else if (m.word(emitter) == layout::Node) {
        const auto obj = m.word(emitter + 24); // WeakPtr<ISceneNode>
        if (m.contains(obj, 0x10c)) {
            consider(obj + 0x80);  // CStaticObject
            consider(obj + 0x100); // CAnimObject
        }
    }
    return angle;
}

inline bool collect(play::Memory m, unsigned player, Sources &sources) {
    using namespace layout;
    auto half = [&](unsigned addr) { return (m.word(addr & ~3u) >> ((addr & 2) ? 0 : 16)) & 65535; };
    auto byte = [&](unsigned addr) { return m.ram[addr - 0x80000000u]; };
    unsigned count = m.word(Entries), voices = m.word(Globals + 0x1f0), size = half(Globals + 0x17e);
    if (m.word(OutputChannels) != 2 || byte(Globals + 0x47) != 2 || count > 128 ||
        !size || size > 256 || !m.contains(voices, size * VoiceSize))
        return false;
    const unsigned sentinel = Entries + 16;
    unsigned node = m.word(sentinel + 4);
    for (unsigned i = 0; i < count; ++i) {
        if (node == sentinel || !m.contains(node, 12))
            return false;
        unsigned entry = m.word(node + 8);
        node = m.word(node + 4);
        if (!m.contains(entry, 0xd8) || m.word(entry + 0xd4) != Bank || m.word(entry + 8) != 1)
            continue;
        unsigned emitter = m.word(entry + 0x50), handle = m.word(entry + 0xa4), slot = handle & 255;
        float distance = m.number(entry + 0x54);
        if (handle >= 0x80000000u || slot >= size || (emitter && !m.contains(emitter, 28)) ||
            !(distance > .05f && distance < 100000.f))
            continue;
        unsigned voice = voices + slot * VoiceSize;
        if (m.word(voice) != handle || !byte(voice + 0x69) || byte(voice + 35) != 1)
            continue;
        unsigned channel = half(voice + 4);
        if (channel >= DriverChannels)
            continue;
        unsigned ax = m.word(Driver + 64 * channel + 60);
        if (!m.contains(ax, 28))
            continue;
        unsigned idx = m.word(ax + 24);
        if (idx >= AXVoices || ax != VPBs + idx * VPBSize)
            continue;
        auto &s = sources[idx];
        if (s.present) {
            s.duplicate = true;
            continue;
        }
        int azimuth = int16_t(m.word(entry + 0x58));
        s = {channel, {azimuth * (360.f / 65536.f), elevation(m, player, emitter, distance)}, true};
    }
    return node == sentinel;
}
}
