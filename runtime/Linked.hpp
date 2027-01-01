// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include "Interrupts.hpp"
#include "Native60.hpp"
#include "Native.hpp"
#include "Navigation.hpp"
#include "Behavior.hpp"
#include "Progression.hpp"
#include "Companions.hpp"
#include "CollisionProbes.hpp"
#include "PropProjectiles.hpp"
#include "PropMovement.hpp"
#include "CoverClearance.hpp"
#include "Scoring.hpp"
#include "SoldierCapacity.hpp"
#include "Gunfire.hpp"
#include "MovieClock.hpp"
#include "Eagl.hpp"

namespace enhanced {
// Called only for statically linked code outside lockstep. Check debug/cache
// state lazily, after matching a PC. Observers run before any replacement.
template <class Guest, class Ready>
inline bool interceptLinked(Guest &cpu, uint32_t pc, bool direct, Ready ready) {
    if (!direct) {
        if (!cpu.host_call) {
            if (eagl::staticMaterial(pc) && dispatch::active && ready())
                eagl::captureStatic(cpu);
            if (soldiers::boundary(pc) && ready())
                soldiers::prepare(cpu);
            if (audio::gunfire::boundary(pc) && ready() && cpu.ram &&
                cpu.ram_size >= 0x1800000 && !cpu.exception)
                audio::gunfire::observe({cpu.ram}, pc, cpu.lr, cpu.gpr[1], cpu.gpr[3],
                                        cpu.gpr[4], cpu.gpr[29]);
            if (prop_projectiles::boundary(pc) && ready()) {
                static_assert(props::MovementCheck == prop_projectiles::Tested);
                prop_projectiles::intercept(cpu);
                props::refineMovement(cpu);
            }
        }
        if (movie::boundary(pc) && ready())
            movie::correct(cpu);
        if (interrupts::handle(cpu) ||
            (!cpu.host_call && native60::boundary(pc) && ready() && native60::intercept(cpu)) ||
            (native::candidate(pc) && ready() && native::handle(cpu)))
            return true;
        if (!cpu.host_call &&
            ((scoring::boundary(pc) && scoring::intercept(cpu)) ||
             (progression::boundary(pc) && ready() && progression::intercept(cpu)) ||
             (behavior::boundary(pc) && behavior::intercept(cpu)) ||
             (probes::boundary(pc) && ready() && probes::intercept(cpu)) ||
             (cover::boundary(pc) && ready() && cover::intercept(cpu)) ||
             (companions::boundary(pc) && ready() && companions::intercept(cpu)) ||
             (navigation::boundary(pc) && navigation::intercept(cpu))))
            return true;
    }
    // The input hooks also run at direct dispatch boundaries.
    return !cpu.host_call && (pc == 0x800b0a70 || pc == 0x8012c4dc ||
                              pc == 0x80174930 || pc == 0x80175944) && play::intercept(cpu);
}
} // namespace enhanced
