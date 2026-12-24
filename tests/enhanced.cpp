// SPDX-License-Identifier: GPL-3.0-or-later
// Production input mixer in isolation. Run on any C++17 host.
#include "../runtime/Enhanced.hpp"
#include <cassert>
#include <set>

using namespace enhanced;
int main() {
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
    in.primary = in.secondary = in.middle = true;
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
    in.primary = true;
    in.reset();
    pad = in.poll(4.3);
    assert(pad.buttons == Pad{}.buttons && pad.x == 0 && pad.y == 0 && pad.cy == 0);
    assert(in.mapping[B] == A && in.keys[B] == 14);
}
