// SPDX-License-Identifier: GPL-3.0-or-later
// Production input mixer in isolation. Run on any C++17 host.
#include "../runtime/Options.hpp"
#include "../runtime/Dispatch.hpp"
#include <cassert>
#include <set>
#include <vector>

using namespace enhanced;

void testDispatch() {
    using namespace enhanced::dispatch;
    // Synthetic 4 KiB lookup table with original code before and after each range.
    std::vector<int> table(0x280000 / 4);
    struct {
        const char *game_id = "GR8E69";
        unsigned num_rel_modules = 0;
        unsigned num_chunk_ranges = 0;
        std::vector<Range> chunk_ranges;
    } module;
    for (unsigned pc = 0x800356a0; pc < 0x802706a0; pc += 4096) {
        const auto offset = (pc - 0x80000000) / 4;
        std::fill_n(table.begin() + offset, 1024, module.num_chunk_ranges++);
        module.chunk_ranges.push_back({pc, pc + 4096});
    }
    assert(!enabled);
    const auto initial = table;
    module.game_id = "OTHER";
    assert(!route(module, table) && table == initial);
    module.game_id = "GR8E69";
    module.num_rel_modules = 1;
    assert(!route(module, table) && table == initial);
    module.num_rel_modules = 0;
    auto &last = module.chunk_ranges[table[(0x802496a0 - 0x80000000) / 4]];
    last.end -= 4;
    assert(!route(module, table) && table == initial);
    last.end += 4;
    assert(route(module, table));
    auto index = [&](unsigned pc) { return table.at((pc - 0x80000000) / 4); };
    for (auto [start, end] : Hot) {
        assert(index(start - 4) >= 0 && index(end) >= 0);
        assert(index(start) == -1 && index(end - 4) == -1);
    }
    assert(index(0x801a81cc) >= 0);
    assert(index(0x8025a250) >= 0);
}

void testOptions() {
    Options menu;
    Input in;
    menu.mode = Listening;
    assert(!menu.assign(in, DefaultKeys[B]));
    assert(menu.mode == Conflict && menu.occupied == B && in.keys == DefaultKeys);
    menu.cancel();
    assert(in.keys == DefaultKeys);
    assert(!menu.assign(in, DefaultKeys[B]));
    menu.move(1);
    assert(menu.assign(in, menu.pending));
    assert(in.keys[A] == DefaultKeys[B] && in.keys[B] == Unbound);
    assert(menu.assign(in, Unbound) && in.keys[B] == Unbound);
    menu.row = Forward;
    assert(menu.assign(in, Unbound));
    assert(!in.poll(1).y && !in.pressed(A));
    menu.move(-1);
    menu.scroll(5);
    assert(menu.first == menu.row - 4);
    menu.select(Mouse);
    assert(menu.assign(in, 4));
    in.clicks[4] = true;
    assert(in.poll(2).buttons[A]);
    menu.row = B;
    assert(!menu.assign(in, 4));
    assert(menu.assign(in, menu.pending));
    assert(in.mouse[A] == Unbound && in.mouse[B] == 4);
    menu.restore(in);
    assert(in.mouse == DefaultMouse && in.keys[Forward] == Unbound);
    menu.select(Controller);
    assert(menu.assign(in, PadButtons - 1));
    in.physical.buttons[PadButtons - 1] = 1;
    assert(in.poll(3).buttons[A]);
    assert(menu.assign(in, Unbound) && !in.poll(4).buttons[A]);
    menu.select(Display);
    assert(!menu.assign(in, 2));
    menu.move(-1);
    assert(menu.row == 2);
}

int main() {
    testDispatch();
    testOptions();
    Input in;
    assert(std::set<int>(in.keys.begin(), in.keys.end()).size() == Count);
    assert(std::set<int>(in.mapping.begin(), in.mapping.end()).size() == Buttons);
    for (auto code : in.keys)
        assert(code >= 0 && code < 128);
    assert(in.poll(1).value("Buttons", "A") == 0);
    in.held[13] = in.held[2] = in.held[49] = true;
    in.held[14] = in.held[126] = true;
    auto pad = in.poll(1.02);
    assert(pad.value("Buttons", "A") == 1 && pad.value("Buttons", "Y") == 1);
    assert(pad.value("D-Pad", "Up") == 1 && pad.value("D-Pad", "Down") == 0);
    assert(pad.value("Main Stick", "X") > 0.7 && pad.value("Main Stick", "Y") > 0.7);
    in.held[1] = true;
    assert(in.poll(1.04).y == 0);
    in.reset();
    enhanced::bind(in.keys, A, 8);
    assert(in.keys[B] == 14);
    in.held[8] = true;
    assert(in.poll(1.06).buttons[A] && !in.poll(1.07).buttons[B]);
    in.reset();
    in.clicks[0] = in.clicks[1] = in.clicks[2] = true;
    in.dx = 8;
    in.dy = -4;
    pad = in.poll(2);
    assert(pad.value("Triggers", "R") == 1 && pad.value("Triggers", "R-Analog") == 1);
    assert(pad.value("Triggers", "L") == 1 && pad.value("Triggers", "L-Analog") == 1);
    assert(pad.value("Buttons", "Z") == 1 && pad.value("Buttons", "B") == 0);
    assert(pad.value("C-Stick", "X") > pad.value("C-Stick", "Y") && pad.cy > 0);
    assert(in.poll(2.001).cx == pad.cx);
    assert(in.poll(2.201).cx == 0);
    in.invert = true;
    in.dy = -4;
    assert(in.poll(2.221).cy < 0);
    in.dx = 1e6;
    assert(in.poll(2.241).cx <= 1);
    in.releaseMouse();
    pad = in.poll(3);
    assert(!pad.buttons[LeftTrigger] && !pad.buttons[RightTrigger] && !pad.buttons[Z]);
    assert(pad.cx == 0 && pad.cy == 0);
    in.physical.x = 0.10;
    in.physical.cy = 0.10;
    assert(in.poll(4).x == 0 && in.poll(4.1).cy == 0);
    in.physical.x = -1;
    in.physical.cy = 1;
    in.physical.buttons[LeftTrigger] = 0.65;
    in.physical.buttons[A] = 1;
    enhanced::bind(in.mapping, B, A);
    pad = in.poll(4.2);
    assert(pad.buttons[B] && !pad.buttons[A]);
    assert(pad.x < 0 && pad.cy > 0);
    assert(pad.value("Triggers", "L-Analog") == 0.65 && pad.value("Triggers", "L") == 0);
    in.held[13] = true;
    in.clicks[0] = true;
    in.reset();
    pad = in.poll(4.3);
    assert(pad.buttons == Pad{}.buttons && pad.x == 0 && pad.y == 0 && pad.cy == 0);
    assert(in.mapping[B] == A && in.keys[B] == 14);
}
