// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Gunfire.hpp"
#include "ScriptLayout.hpp"
#include "TriggerLayout.hpp"

namespace enhanced::audio::ambient {
namespace vm = enhanced::layout::script;
namespace trig = enhanced::layout::trigger;

// GR8E69 SoundDefTrigger inherits the same ProximityTrigger fields in all
// nine campaign levels. Sizes describe prefixes, without trailing group data.
struct Zone {
    trig::FlexPrefix transform;
    enum Shape : unsigned { Sphere, Cylinder, Box } shape;
    float radius, top, bottom;
    trig::Vector halfExtent;
    unsigned flags, alias, startEnabled, restart, group, ignoreProximity, oneShot;
};
static_assert(offsetof(Zone, shape) == 0x3c && offsetof(Zone, alias) == 0x5c);
static_assert(offsetof(Zone, oneShot) == 0x70 && sizeof(Zone) == 0x74);

// SoundDefTrigger ends its voice as soon as the listener leaves. Soften the
// last 40% of the approach, at most three world units. Preserve the original
// curve on faces where CalculateVolDistance already reaches zero.
inline float edge(float extent, float distance, float attenuation) {
    if (extent * attenuation >= 30.f)
        return 1;
    const float width = std::min(3.f, .4f * extent);
    const float t = std::clamp((extent - distance) / width, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline float envelope(play::Memory m, unsigned zone, simd_float3 delta, float attenuation) {
    if (!(attenuation > 0 && std::isfinite(attenuation) && simd_length_squared(delta) < 1.e10f))
        return 1;
    const auto shape = m.word(zone + offsetof(Zone, shape));
    if (shape == Zone::Box) {
        const auto extent = simd_abs(gunfire::point(m, zone + offsetof(Zone, halfExtent)));
        float gain = 1;
        for (unsigned i = 0; i < 3; ++i) {
            const auto axis = gunfire::point(m, zone + trig::Basis + i * sizeof(trig::Vector));
            if (!(extent[i] > 0 && std::isfinite(extent[i]) &&
                  std::abs(simd_length_squared(axis) - 1) < .02f))
                return 1;
            gain = std::min(gain, edge(extent[i], std::abs(simd_dot(delta, axis)), attenuation));
        }
        return gain;
    }
    const float radius = m.number(zone + offsetof(Zone, radius));
    if (!(radius > 0 && std::isfinite(radius)))
        return 1;
    if (shape == Zone::Sphere)
        return edge(radius, simd_length(delta), attenuation);
    if (shape != Zone::Cylinder)
        return 1;
    const float top = m.number(zone + offsetof(Zone, top));
    const float bottom = m.number(zone + offsetof(Zone, bottom));
    if (!(std::isfinite(top) && std::isfinite(bottom) && top > bottom && top >= 0 && bottom <= 0))
        return 1;
    const float side = edge(radius, simd_length(delta.xy), attenuation);
    // A cap at the source height can be the floor the player stands on.
    const float cap = delta.z < 0 ? -bottom : top;
    return cap > 0 ? std::min(side, edge(cap, std::abs(delta.z), attenuation)) : side;
}

// Only fixed, continuously enabled proximity loops. Follow the callback's
// owner back to the live trigger, so two placements of one alias can fade
// independently. No trigger state, sound handles or guest samples are edited.
inline float gain(play::Memory m, unsigned entry, unsigned player, unsigned origin) {
    constexpr unsigned ScriptNotify = 0x8016073c;
    if (m.word(entry + 0x0c) != 1 || m.word(entry + 0x84) != ScriptNotify)
        return 1;
    const unsigned owner = m.word(entry + 0x90); // ScriptSoundAliasEvent params[0]
    if (!m.contains(owner, sizeof(vm::Object)))
        return 1;
    const unsigned cls = m.word(owner + offsetof(vm::Object, scriptClass));
    const unsigned trigger = m.word(owner + vm::Trigger);
    constexpr char name[] = "SoundDefTrigger";
    if (!m.contains(cls, sizeof(vm::ClassPrefix)) ||
        std::memcmp(m.ram + (cls - 0x80000000u) + offsetof(vm::ClassPrefix, nameArea), name, sizeof(name)) ||
        !m.contains(trigger, sizeof(trig::Record)) || !(m.word(trigger + trig::Flags) & trig::Flex) ||
        m.word(trigger + trig::Script) != owner)
        return 1;
    const unsigned zone = m.word(trigger + trig::Properties);
    if (!m.contains(zone, sizeof(Zone)))
        return 1;
    const unsigned size = m.word(zone + offsetof(trig::FlexPrefix, recordSize));
    if (size < sizeof(Zone) || size > 0x81800000u - zone ||
        m.word(zone + offsetof(Zone, alias)) != m.word(entry + 0x9c) ||
        m.word(zone + offsetof(Zone, startEnabled)) != 1 ||
        m.word(zone + offsetof(Zone, ignoreProximity)) || m.word(zone + offsetof(Zone, oneShot)))
        return 1;
    const auto center = gunfire::point(m, zone + trig::FlexPosition);
    if (!simd_all(center == gunfire::point(m, origin)))
        return 1;
    return envelope(m, zone, gunfire::point(m, player + play::guest::WorldPosition) - center,
                    m.number(entry + 0x24));
}
}
