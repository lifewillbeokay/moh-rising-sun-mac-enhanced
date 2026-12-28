// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Progression.hpp"
#include <array>
#include <cstdio>
#include <string_view>

namespace enhanced::native60::flow {
// Test-only controller routes. A VI field takes the same amount of game
// time at either update rate, including held directions after a restore.
inline bool enabled(std::string_view mode) {
    return mode == "flow-walk" || mode == "flow-sampan" || mode == "flow-rescue" ||
           mode == "flow-bridge" || mode == "flow-carrier" || mode == "flow-death";
}
inline unsigned limit(std::string_view mode) {
    if (mode == "flow-death") return 3600;
    if (mode == "flow-sampan") return 1000;
    if (mode == "flow-bridge") return 1900;
    if (mode == "flow-rescue") return 480;
    return 900;
}
inline Pad controls(std::string_view mode, unsigned field) {
    Pad p{};
    if (mode == "flow-walk" && field >= 20 && field < 660)
        p.y = .75;
    if (mode == "flow-bridge" && field >= 1598 && field < 1784) {
        p.x = field < 1700 ? .95 : 1;
        p.y = field < 1700 ? -.30 : 0;
    }
    if (mode == "flow-carrier" && field >= 20 && field < 660) {
        // Walk the passage and turn across the first enemy spawn trigger.
        if (field < 178) {
            p.x = .77;
            p.y = -.64;
        } else if (field < 286) {
            p.x = -.64;
            p.y = -.77;
        } else {
            p.x = -.77;
            p.y = .64;
        }
    }
    if (mode == "flow-rescue") {
        // Approach the first POW on foot. The objective is a proximity
        // trigger. No Use input, weapon, or script calls are needed.
        if ((field >= 20 && field < 88) || (field >= 192 && field < 254))
            p.y = 1;
        if (field >= 356 && field < 460)
            p.y = -1; // Back out of the line of fire after the rescue.
        if (field >= 108 && field < 128) {
            p.cx = .42;
            p.cy = -.20;
        }
    }
    return p;
}

namespace tr = layout::trigger;
namespace vm = layout::script;
using play::Memory;
constexpr unsigned Missing = ~0u;
inline unsigned object(Memory m, unsigned index) {
    if (!m.ram) return 0;
    const auto count = m.word(progression::TriggerCount);
    if (count > 4096 || index >= count) return 0;
    const unsigned item = progression::Triggers + index * sizeof(tr::Record);
    if (!(m.word(item + tr::Flags) & tr::Flex)) return 0;
    const auto obj = m.word(item + tr::Script);
    return m.contains(obj, sizeof(vm::Object)) && m.word(obj + vm::Trigger) == item &&
           m.contains(m.word(obj + vm::Threads), sizeof(vm::Thread)) ? obj : 0;
}
inline unsigned rescued(Memory m, unsigned level) {
    if (level != 5) return Missing;
    const auto obj = object(m, 471);
    if (!obj || !progression::properties(m, {m.word(obj + vm::Trigger), "SB_ObjectiveCounter_POW"}))
        return Missing;
    const auto vars = progression::globals(m, obj);
    return m.contains(vars, 4) ? m.word(vars) : Missing;
}

// Numeric root script states only. No host pointers, RAM or script names
// leave the process. Keep this scan out of all timed performance tracks.
inline void record(const Session &s, Memory m) {
    if (!s.profiling || !m.ram || (!enabled(s.fieldReplay) && s.fieldReplay != "sweep"))
        return;
    const auto field = s.testField.load(), p = m.player();
    const auto progress = m.progress();
    const auto count = m.word(progression::TriggerCount);
    std::fprintf(stderr, "[native-flow] field=%u map=%u level=%u single=%d death=%d exit=%d "
                         "letterbox=%d rescued=%u count=%u\n",
                 field, progress.mission, progress.level, int(s.single.load()), int(m.dying(p)),
                 int(m.leavingLevel()), int(p && m.letterboxed(p)), rescued(m, progress.level), count);
    if (!s.single || count > 4096 || m.leavingLevel() || progress.won)
        return;
    static std::array<unsigned, 4096> previous;
    if (field == 1) previous.fill(Missing);
    for (unsigned i = 0; i < count; ++i) {
        const auto obj = object(m, i);
        const unsigned value = obj ? progression::state(m, obj) : Missing;
        if (previous[i] != value) {
            std::fprintf(stderr, "[native-event] field=%u trigger=%u before=%u after=%u\n",
                         field, i, previous[i], value);
            previous[i] = value;
        }
    }
}
} // namespace enhanced::native60::flow
