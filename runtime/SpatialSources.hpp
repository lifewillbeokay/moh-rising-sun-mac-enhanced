// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Ambient.hpp"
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

enum class Output { Stereo, Headphones };

struct Source {
    unsigned channel = layout::DriverChannels;
    Direction direction;
    bool present = false, duplicate = false;
    unsigned handle = 0;
    float gain = 1;
};
using Sources = std::array<Source, layout::AXVoices>;

inline unsigned axIndex(uint32_t addr) {
    if (addr >= 0x80000000u)
        addr -= 0x80000000u;
    unsigned delta = addr - layout::PBs;
    return delta < layout::PBSize * layout::AXVoices && delta % layout::PBSize == 0 ?
        delta / layout::PBSize : layout::AXVoices;
}

// GR8E69 ISceneNode::GetPosition is slot 21. Read the target, never call
// guest code. The two overrides have different local-to-world matrices.
// Distance alone cannot distinguish a stale or unrelated transform.
inline unsigned emitterPosition(play::Memory m, unsigned emitter) {
    if (!m.contains(emitter, 28))
        return 0;
    if (m.word(emitter) == layout::Position)
        return emitter + 4;
    if (m.word(emitter) != layout::Node)
        return 0;
    const unsigned obj = m.word(emitter + 24); // WeakPtr<ISceneNode>
    if (!m.contains(obj, 4))
        return 0;
    const unsigned table = m.word(obj);
    constexpr unsigned slot = 21 * 8;
    if (!m.contains(table, slot + 8) || m.word(table + slot) != 0)
        return 0;
    switch (m.word(table + slot + 4)) {
    case 0x800a8d6c: // CStaticObject::GetPosition
        return m.contains(obj, 0x8c) ? obj + 0x80 : 0;
    case 0x800a52c4: // CAnimObject::GetPosition
        return m.contains(obj, 0x10c) ? obj + 0x100 : 0;
    default:
        return 0;
    }
}

// The player body can face a different direction on a mounted gun. Project
// the fixed launch point into the current view before applying head tracking.
inline bool relativeToCamera(play::Memory m, unsigned player, simd_float3 origin, Direction &direction) {
    const auto right = gunfire::point(m, player + offsetof(play::PlayerPrefix, camera.localToWorld[0]));
    const auto front = gunfire::point(m, player + play::guest::CameraForward);
    const auto up = gunfire::point(m, player + offsetof(play::PlayerPrefix, camera.localToWorld[2]));
    const auto delta = origin - gunfire::point(m, player + play::guest::CameraEye);
    const float distance = simd_length(delta);
    if (!(distance > .05f && distance < 100000.f &&
          std::abs(simd_length_squared(right) - 1.f) < .02f &&
          std::abs(simd_length_squared(front) - 1.f) < .02f &&
          std::abs(simd_length_squared(up) - 1.f) < .02f &&
          simd_dot(simd_cross(right, front), up) > .98f))
        return false;
    const float x = simd_dot(delta, right), y = simd_dot(delta, front), z = simd_dot(delta, up);
    direction = {Degrees * std::atan2(x, y), Degrees * std::atan2(z, std::hypot(x, y))};
    return true;
}

inline bool collect(play::Memory m, unsigned player, Sources &sources,
                    const gunfire::History *history = nullptr, Output output = Output::Headphones) {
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
        s = {channel, {}, true, false, handle};
        if (emitter && m.word(emitter) == Position)
            s.gain = ambient::gain(m, entry, player, emitter + 4);
        if (output == Output::Stereo)
            continue;
        const unsigned bearing = m.word(entry + 0x58);
        Direction d{int16_t(bearing) * (360.f / 65536.f), 0};
        if (!emitter && history && m.word(entry + 0x84) == gunfire::Callback) {
            if (const auto *shot = history->find(m.word(play::guest::LogicalFrame),
                                                m.word(entry + 0x78), bearing, distance))
                relativeToCamera(m, player, shot->origin, d);
        } else if (const unsigned pos = emitterPosition(m, emitter)) {
            const auto point = gunfire::point(m, pos);
            const auto delta = point - gunfire::point(m, player + play::guest::WorldPosition);
            // The game refreshes a moving node's distance on its own tick.
            // Reject stale coordinates without changing attenuation or pan
            // on events that supply only a bearing.
            const float error = std::abs(simd_length(delta) - distance);
            if (error < std::min(20.f, .1f * distance + .05f)) {
                if (!relativeToCamera(m, player, point, d))
                    d.elevation = Degrees * std::atan2(delta.z, std::hypot(delta.x, delta.y));
            }
        }
        s.direction = d;
    }
    return node == sentinel;
}
}
