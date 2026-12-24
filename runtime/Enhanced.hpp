// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string_view>

namespace enhanced {
constexpr int MaxScale = 4;
constexpr int DefaultScale = 3;

enum Action {
    A,
    B,
    X,
    Y,
    Z,
    Start,
    LeftTrigger,
    RightTrigger,
    Up,
    Down,
    Left,
    Right,
    Buttons,
    Forward = Buttons,
    Back,
    StrafeLeft,
    StrafeRight,
    LookUp,
    LookDown,
    LookLeft,
    LookRight,
    Count
};
using Keys = std::array<int, Count>;
using GamepadMap = std::array<int, Buttons>;
// Physical macOS key codes. E C R Space F Return Q T, arrows, WASD, IJKL.
constexpr Keys DefaultKeys{14,  8,   15, 49, 3, 36, 12, 17, 126, 125,
                           123, 124, 13, 1,  0, 2,  34, 40, 38,  37};
constexpr GamepadMap DefaultPad{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
template <class T> void bind(T &map, size_t action, int value) {
    auto previous = std::find(map.begin(), map.end(), value);
    if (previous != map.end())
        *previous = map[action];
    map[action] = value;
}

struct Pad {
    std::array<double, Buttons> buttons{};
    double x = 0, y = 0, cx = 0, cy = 0;

    double value(std::string_view group, std::string_view name) const {
        if (group == "Main Stick")
            return name == "X" ? x : y;
        if (group == "C-Stick")
            return name == "X" ? cx : cy;
        if (group == "Triggers") {
            if (name == "L-Analog")
                return buttons[LeftTrigger];
            if (name == "R-Analog")
                return buttons[RightTrigger];
            if (name == "L")
                return buttons[LeftTrigger] >= 0.85;
            if (name == "R")
                return buttons[RightTrigger] >= 0.85;
        }
        if (group == "Buttons") {
            if (name == "A")
                return buttons[A];
            if (name == "B")
                return buttons[B];
            if (name == "X")
                return buttons[X];
            if (name == "Y")
                return buttons[Y];
            if (name == "Z")
                return buttons[Z];
            if (name == "Start")
                return buttons[Start];
        }
        if (group == "D-Pad") {
            if (name == "Up")
                return buttons[Up];
            if (name == "Down")
                return buttons[Down];
            if (name == "Left")
                return buttons[Left];
            if (name == "Right")
                return buttons[Right];
        }
        // Suppress the runtime's legacy keyboard bindings on every channel.
        return 0;
    }
};

// All input sources meet here. Read once per emulated pad poll so X and Y,
// both analog pressures and the digital buttons come from a single sample.
struct Input {
    Keys keys = DefaultKeys;
    GamepadMap mapping = DefaultPad;
    std::array<bool, 128> held{};
    Pad physical{};
    bool primary = false, secondary = false, middle = false, invert = false;
    double sensitivity = 1, deadzone = 0.14, dx = 0, dy = 0, mx = 0, my = 0, last = 0;

    void releaseMouse() {
        primary = secondary = middle = false;
        dx = dy = mx = my = last = 0;
    }
    void reset() {
        held.fill(false);
        releaseMouse();
        physical = {};
    }

    Pad poll(double now) {
        Pad out;
        auto key = [&](int i) { return double(held[keys[i]]); };
        for (int i = 0; i < Buttons; ++i)
            out.buttons[i] = std::max(key(i), physical.buttons[mapping[i]]);
        if (primary)
            out.buttons[RightTrigger] = 1;
        if (secondary)
            out.buttons[LeftTrigger] = 1;
        if (middle)
            out.buttons[Z] = 1;

        // Integrate relative motion between polls. A short decay carries a
        // small movement across a 30 Hz game update, even with a 60 Hz pad.
        const double dt = last ? now - last : 1.0 / 60;
        if (dt >= 0.008) {
            const double decay = std::exp(-dt / 0.023);
            auto velocity = [&](double &delta, double old) {
                const double speed = delta * sensitivity / (std::min(dt, 0.05) * 900);
                delta = 0;
                const double v = std::clamp(old * decay + speed * (1 - decay), -1.0, 1.0);
                return std::abs(v) < 0.018 ? 0.0 : v;
            };
            mx = velocity(dx, mx);
            my = velocity(dy, my);
            last = now;
        }
        auto stick = [&](double x, double y, double radius) {
            const double length = std::hypot(x, y);
            if (length <= deadzone)
                return std::array{0.0, 0.0};
            const double scale =
                radius * std::min(1.0, (length - deadzone) / (1 - deadzone)) / length;
            return std::array{x * scale, y * scale};
        };
        auto move = stick(physical.x, physical.y, 0.75);
        auto look = stick(physical.cx, physical.cy, 0.53);
        auto axis = [](double keys, double pad, double mouse = 0.0) {
            if (keys)
                return keys * 0.79;
            // Clear the original PAD clamp's dead zone before applying motion.
            if (mouse)
                return std::copysign(0.20 + 0.34 * std::abs(mouse), mouse);
            return pad;
        };
        out.x = axis(key(StrafeRight) - key(StrafeLeft), move[0]);
        out.y = axis(key(Forward) - key(Back), move[1]);
        out.cx = axis(key(LookRight) - key(LookLeft), look[0], mx);
        out.cy = axis(key(LookUp) - key(LookDown), look[1], invert ? my : -my);
        return out;
    }
};

struct Session {
    std::mutex mutex;
    Input input;
    std::atomic<unsigned> logical{0}, width{0};
    std::atomic<int> fpsTenths{0};
    std::atomic<bool> counter{false}, visible{false};
    std::atomic<unsigned> evidence{0}, gameInput{0};
    bool testing = false, benchmark = false;
    int scale = DefaultScale;
    bool showFPS = true;
};

void configure(Session &session);
void install(Session &session);
void shutdown();
void setDisplay(int scale, bool showFPS);
} // namespace enhanced
