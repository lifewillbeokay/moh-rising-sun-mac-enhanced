// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Play.hpp"

namespace enhanced::probes {
namespace npc = layout::ai;
using play::Memory;
using Address = std::uint32_t;

// GR8E69 rev 0. GetCollisionDistLineToEnvironment and its return from
// VisitAllStaticObjects. Both points have a live frame, even across a save.
constexpr Address Query = 0x800d8c58, Visited = 0x800d8dbc, LowerRay = 0x800da6d4;
constexpr bool boundary(Address pc) { return pc == Query || pc == Visited; }
inline bool enabled = true;
struct Counters {
    unsigned lower = 0, mixed = 0;
};
inline Counters counters;

// PerformCollisionTest styles 2 and 3 reuse the high ray's miss sentinel
// as the low ray's range. Reconstruct the length from the two live points.
// The single-ray style and the separate negative floor probe stay intact.
template <class Guest> void lowerRay(Guest &cpu, Memory m) {
    const auto sp = cpu.gpr[1], style = cpu.gpr[29];
    if (cpu.lr != LowerRay || (style != 2 && style != 3) || cpu.fpr[1] != -1 ||
        !Memory::contains(sp, 0x28) || cpu.gpr[3] != sp + 0x18 || cpu.gpr[4] != sp + 8)
        return;
    const auto delta = [&](unsigned i) { return m.number(sp + 8 + i) - m.number(sp + 0x18 + i); };
    const float dx = delta(offsetof(npc::XYZ, x)), dy = delta(offsetof(npc::XYZ, y));
    const float dz = delta(offsetof(npc::XYZ, z));
    const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (length > 0 && std::isfinite(length)) {
        cpu.fpr[1] = length;
        ++counters.lower;
    }
}

// The world test shortened the range by the wall's fractional depth.
// MechanicCollisionChecker then scaled *full segment* prop fractions by
// that shortened range. Undo the extra factor for the closest prop only,
// before the original comparison with f31. Keep the wall if it is nearer.
template <class Guest> void mixedHits(Guest &cpu, Memory m) {
    const auto sp = cpu.gpr[1];
    const Address collision = sp + 0x48, checker = sp + 0xc0;
    if (cpu.lr != Visited || cpu.gpr[31] != 1 || !Memory::contains(sp, 0x168) ||
        cpu.gpr[30] != checker || m.word(checker + offsetof(npc::CollisionChecker, table)) != 0x802e7850)
        return;
    const float wall = m.number(checker + offsetof(npc::CollisionChecker, distance));
    const float nearest = m.number(checker + offsetof(npc::CollisionChecker, nearest));
    const float depth = m.number(collision + offsetof(npc::Collision, depth));
    if (!(wall > 0 && std::isfinite(wall) && nearest > 0 && nearest < wall &&
          depth > 0 && depth < 1))
        return;
    m.put(checker + offsetof(npc::CollisionChecker, nearest), std::min(wall, nearest / depth));
    ++counters.mixed;
}

// Only adjust arguments or local data. Always dispatch the original code.
template <class Guest> bool intercept(Guest &cpu) {
    if (!enabled || !play::session || !play::session->logical || !cpu.ram ||
        cpu.ram_size < 0x1800000 || cpu.exception)
        return false;
    Memory m{cpu.ram};
    if (m.player() && !m.word(layout::player::Multiplayer)) {
        if (cpu.pc == Query)
            lowerRay(cpu, m);
        else if (cpu.pc == Visited)
            mixedHits(cpu, m);
    }
    return false;
}
} // namespace enhanced::probes
