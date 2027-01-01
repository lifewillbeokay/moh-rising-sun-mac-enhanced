// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Progression.hpp"
#include <array>
#include <cstdio>
#include <string_view>

namespace enhanced::native60::flow {
// Test-only controller routes. A VI field takes the same amount of game
// time at either update rate, including held directions after a restore.
struct Move {
    unsigned first, end;
    double x, y, cx = 0, cy = 0;
};
struct Route {
    std::string_view name;
    unsigned limit = 900;
    Move moves[4]{};
};
inline constexpr Route routes[]{
    {"flow-walk", 900, {{20, 660, 0, .75}}},
    {"flow-sampan", 1000},
    {"flow-death", 3600},
    {"flow-bridge", 1900, {{1598, 1700, .95, -.30}, {1700, 1784, 1, 0}}},
    // Walk the passage and turn across the first enemy spawn trigger.
    {"flow-carrier", 900, {{20, 178, .77, -.64}, {178, 286, -.64, -.77}, {286, 660, -.77, .64}}},
    // Approach the POW proximity trigger, then back out of the line of fire.
    {"flow-rescue", 480, {{20, 88, 0, 1}, {108, 128, 0, 0, .42, -.20}, {192, 254, 0, 1}, {356, 460, 0, -1}}},
};
inline Route const &route(std::string_view mode) {
    static constexpr Route idle{};
    for (auto &r : routes)
        if (r.name == mode) return r;
    return idle;
}
inline bool enabled(std::string_view mode) { return !route(mode).name.empty(); }
inline unsigned limit(std::string_view mode) { return route(mode).limit; }
inline Pad controls(std::string_view mode, unsigned field) {
    for (auto &move : route(mode).moves)
        if (field >= move.first && field < move.end)
            return Pad{{}, move.x, move.y, move.cx, move.cy};
    return {};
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
