// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "MenuPointer.hpp"
#include "Rumble.hpp"
#include <cstdio>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <filesystem>
#include <utility>
#include <string_view>

namespace enhanced {
namespace motion {
enum Mode { Direct, Independent, Smooth, Native };
}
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
using DesktopBindings = std::array<int, Count>;
using GamepadMap = std::array<int, Buttons>;
constexpr int Unbound = -1;
constexpr int KeyCodes = 128;
constexpr int MouseButtons = 5;
constexpr int PadButtons = Buttons + 3; // Left bumper and both stick clicks.
// Keep physical macOS keys and mouse buttons distinct in the same map.
constexpr int mouseCode(int button) { return KeyCodes + button; }
constexpr bool isMouseCode(int code) {
    return code >= KeyCodes && code < KeyCodes + MouseButtons;
}
constexpr GamepadMap DefaultPad{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
// Before the shared tab, Z, aim and fire had both keyboard and mouse defaults.
constexpr DesktopBindings LegacyKeys{14, 8, 15, 49, 3, 36, 12, 17, 126, 125,
                                     123, 124, 13, 1, 0, 2, 34, 40, 38, 37};
constexpr GamepadMap LegacyMouse{-1, -1, -1, -1, 2, -1, 1, 0, -1, -1, -1, -1};
constexpr DesktopBindings migrateBindings(DesktopBindings keys, const GamepadMap &mouse) {
    for (int i = 0; i < Buttons; ++i) {
        // Keep a custom key over a stock mouse button. A custom mouse
        // button wins if both inputs were changed for one action.
        if (mouse[i] != Unbound &&
            (keys[i] == Unbound || keys[i] == LegacyKeys[i] || mouse[i] != LegacyMouse[i]))
            keys[i] = mouseCode(mouse[i]);
    }
    return keys;
}
constexpr auto DefaultBindings = migrateBindings(LegacyKeys, LegacyMouse);

template <class T> int conflict(const T &map, size_t action, int value) {
    if (value == Unbound || map[action] == value)
        return Unbound;
    const auto it = std::find(map.begin(), map.end(), value);
    return it == map.end() ? Unbound : static_cast<int>(it - map.begin());
}
template <class T> void bind(T &map, size_t action, int value, bool swap = true) {
    const int previous = conflict(map, action, value);
    if (previous != Unbound)
        map[previous] = swap ? map[action] : Unbound;
    map[action] = value;
}

struct Pad {
    std::array<double, PadButtons> buttons{};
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

inline void menuInput(menu::Pointer &pointer, Pad &pad) {
    if (!pointer.page.screen)
        return;
    const bool manual = std::hypot(pad.x, pad.y) > 0.2 ||
        std::any_of(pad.buttons.begin(), pad.buttons.end(), [](double v) { return v > 0.2; });
    switch (pointer.poll(manual)) {
    case menu::Command::Up: pad.buttons[Up] = 1; break;
    case menu::Command::Down: pad.buttons[Down] = 1; break;
    case menu::Command::Left: pad.buttons[Left] = 1; break;
    case menu::Command::Right: pad.buttons[Right] = 1; break;
    case menu::Command::Confirm: pad.buttons[A] = 1; break;
    case menu::Command::Back: pad.buttons[B] = 1; break;
    case menu::Command::Resume: pad.buttons[Start] = 1; break;
    case menu::Command::Idle: break;
    }
}

// AppKit can miss releases while another window owns input. Suppress only
// controls already held on return. New presses still work independently.
struct PadRelease {
    bool sample = false, options = false, move = false, look = false;
    std::array<bool, PadButtons> buttons{};

    void arm() { sample = true; }
    bool waiting() const {
        return sample || options || std::any_of(buttons.begin(), buttons.end(), [](bool b) { return b; });
    }
    void filter(Pad &pad, bool &back, double deadzone) {
        auto suppress = [this](bool &blocked, bool held) {
            blocked = held && (sample || blocked);
            return blocked;
        };
        if (suppress(options, back))
            back = false;
        for (int i = 0; i < PadButtons; ++i)
            if (suppress(buttons[i], pad.buttons[i] > 0.15))
                pad.buttons[i] = 0;
        if (suppress(move, std::hypot(pad.x, pad.y) > deadzone))
            pad.x = pad.y = 0;
        if (suppress(look, std::hypot(pad.cx, pad.cy) > deadzone))
            pad.cx = pad.cy = 0;
        sample = false;
    }
};

// Stock single-player controls until the first GR8E69 key map is available.
// Values are GameCube actions, before any desktop or controller rebinding.
struct PlayerButtons {
    int use = A, reload = A, cycle = X, crouch = B, jump = Y;
    int aim = LeftTrigger, fire = RightTrigger, grenade = Z, melee = Left;

    // A custom preset may alias an input. Never synthesize a second action.
    bool unique(int button) const {
        if (button < 0 || button >= Buttons || button == Start)
            return false;
        int count = 0;
        for (int action : {use, reload, cycle, crouch, jump, aim, fire, grenade, melee})
            count += action == button;
        return count == 1;
    }
};

// An edge must survive multiple SI polls in one guest update. Leave two
// updates released before another click. Never build up a queue of switches.
struct WeaponWheel {
    unsigned press = 0;
    bool pending = false, swiped = false;
    double total = 0, last = 0;
    bool scroll(double x, double y, bool precise, bool began, bool momentum, double time) {
        if (momentum || !std::isfinite(time) || !std::isfinite(x) || !std::isfinite(y) ||
            std::abs(y) <= std::abs(x))
            return false;
        if (precise) {
            // Trackpads send many small deltas and then inertial events.
            if (began || time - last > .18 || time < last) {
                swiped = false;
                total = 0;
            }
            last = time;
            total += y;
            if (swiped || std::abs(total) < 32)
                return false;
            swiped = true;
        }
        pending = true;
        return true;
    }
    bool sample(unsigned tick) {
        if (press && tick - press >= 4)
            press = 0;
        if (!press && std::exchange(pending, false))
            press = tick;
        return press && tick - press < 2;
    }
};

// The original game toggles crouch on a press. Send a second press on
// release only after observing that our press changed the player's stance.
struct HoldCrouch {
    unsigned start = 0, release = 0, stand = 0;
    bool held = false, owned = false;
    // Both devices drive one guest button. Keep the last source through
    // release so unplugging a pad or losing mouse capture can cancel a pulse.
    bool fromPad = false, fromDesktop = false;
    bool sample(bool desktop, double pressure, bool crouched, unsigned tick) {
        // A trigger remapped to crouch must return near neutral to release.
        const bool pad = pressure >= .5 || (held && fromPad && pressure > .15);
        const bool down = desktop || pad;
        if (down) {
            fromPad = pad;
            fromDesktop = desktop;
        }
        // The game can acknowledge a quick tap on the re-press poll.
        if (start && !owned && tick - start <= 5 && crouched)
            owned = true;
        if (down && !held) {
            start = crouched ? 0 : tick;
            release = stand = 0;
            // A quick re-press can cancel a pending stand.
            owned = owned && crouched;
        }
        if (owned && !crouched) {
            owned = false;
            start = 0;
        }
        if (held && !down)
            release = tick;
        held = down;
        if (down)
            return start != 0;
        if (owned && release && tick - release >= 2) {
            if (crouched)
                stand = tick;
            owned = false;
            start = release = 0;
        }
        return stand && tick - stand < 2;
    }
};

// All input sources meet here. Read once per emulated pad poll so X and Y,
// both analog pressures and the digital buttons come from a single sample.
struct Input {
    DesktopBindings bindings = DefaultBindings;
    GamepadMap mapping = DefaultPad;
    std::array<bool, MouseButtons> clicks{};
    std::array<bool, KeyCodes> held{};
    Pad physical{};
    bool invert = false, native = false;
    bool wheelEnabled = false, holdCrouch = false, padHoldCrouch = false;
    PlayerButtons actions{};
    bool crouched = false;
    WeaponWheel wheel;
    HoldCrouch stance;

    void observe(PlayerButtons next, bool onFoot, bool low) {
        if (!onFoot || next.cycle != actions.cycle || !next.unique(next.cycle))
            wheel = {};
        if (!onFoot || next.crouch != actions.crouch || !next.unique(next.crouch))
            stance = {};
        actions = next;
        crouched = low;
    }

    double zoom = 0.5;
    // AppKit records displacement and its latest delivery time. Only the
    // facing step consumes it. The Metal preview reads the same conversion
    // under the same session lock without changing input or game state.
    struct StickCurve {
        double sensitivity = 0, speed = 0;
        int deadX = 0, deadY = 0;
        bool invert = false;
        bool valid() const { return speed > 0; }
    };
    struct Facing {
        StickCurve curve;
        unsigned serial = 0, epoch = 0, frame = 0;
        float firstYaw = 0, firstPitch = 0;
        float yaw = 0, pitch = 0;
        bool scoped = false;
        double sample = 0, consumed = 0;
    } facing;
    double arrived = 0, padTime = 0;
    static double now() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void motion(double x, double y) {
        dx += x;
        dy += y;
        if (native && (x || y))
            arrived = now();
    }
    std::pair<double, double> pendingAim(bool scoped) const {
        const double gain = 0.002 * sensitivity * (scoped ? zoom : 1.0);
        auto scale = [gain](double delta) {
            const double angle = delta * gain;
            return std::isfinite(angle) ? std::clamp(angle, -3.0, 3.0) : 0.0;
        };
        return {-scale(dx), (invert ? -1 : 1) * scale(dy)};
    }
    std::pair<double, double> aim(bool scoped) {
        const auto result = pendingAim(scoped);
        dx = dy = arrived = 0;
        return result;
    }
    double lookGain = 1;
    int rumbleStrength = rumble::DefaultStrength;
    double sensitivity = 1, deadzone = 0.14, dx = 0, dy = 0, mx = 0, my = 0, last = 0;

    void disconnectPad() {
        physical = {};
        if (stance.fromPad && !stance.fromDesktop)
            stance = {};
        stance.fromPad = false;
    }
    void releaseMouse() {
        wheel = {};
        if (actions.crouch != Unbound && isMouseCode(bindings[actions.crouch])) {
            if (!stance.fromPad)
                stance = {};
            stance.fromDesktop = false;
        }
        clicks.fill(false);
        dx = dy = mx = my = last = arrived = 0;
        facing = {};
        padTime = 0;
    }
    void reset() {
        stance = {};
        held.fill(false);
        releaseMouse();
        physical = {};
    }

    bool pressed(int action) const {
        const int code = bindings[action];
        if (isMouseCode(code))
            return clicks[code - KeyCodes];
        return code >= 0 && code < KeyCodes && held[code];
    }

    Pad poll(double now, bool onFoot = false, unsigned tick = 0) {
        Pad out;
        auto key = [&](int i) { return double(pressed(i)); };
        for (int i = 0; i < Buttons; ++i) {
            const double pad = mapping[i] == Unbound ? 0 : physical.buttons[mapping[i]];
            out.buttons[i] = pressed(i) ? 1 : pad;
        }

        // Only synthesize game actions during single-player control.
        const auto change = actions.cycle, low = actions.crouch;
        if (!onFoot || !tick || out.buttons[Start]) {
            stance = {};
            wheel = {};
        } else {
            if (!wheelEnabled || !actions.unique(change) || out.buttons[change])
                wheel = {};
            else if (wheel.sample(tick))
                out.buttons[change] = 1;
            if ((!holdCrouch && !padHoldCrouch) || !actions.unique(low)) {
                stance = {};
            } else {
                const bool desktop = pressed(low);
                const double pressure = mapping[low] == Unbound ? 0 : physical.buttons[mapping[low]];
                // A manual toggle takes precedence over a pending stand.
                if ((!holdCrouch && desktop) || (!padHoldCrouch && pressure > .15))
                    stance = {};
                else if (stance.sample(desktop, padHoldCrouch ? pressure : 0, crouched, tick))
                    out.buttons[low] = 1;
                else
                    out.buttons[low] = padHoldCrouch ? 0 : pressure;
            }
        }

        // Integrate relative motion between polls. A short decay carries a
        // small movement across a 30 Hz game update, even with a 60 Hz pad.
        const double dt = last ? now - last : 1.0 / 60;
        if (native && onFoot) {
            mx = my = 0;
            last = now;
        } else if (dt >= 0.008) {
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
        auto move = stick(physical.x, physical.y, 0.75);
        auto look = stick(physical.cx, physical.cy, 0.53, lookGain);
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

    std::array<double, 2> stick(double x, double y, double radius, double gain = 1) const {
        const double length = std::hypot(x, y);
        if (!std::isfinite(length) || length <= deadzone)
            return std::array{0.0, 0.0};
        // Apply sensitivity after the radial dead zone. Keep full throw,
        // diagonal direction and the original linear response at 100%.
        double r = std::min(1.0, (length - deadzone) / (1 - deadzone));
        if (gain != 1 && r < 1)
            r = gain * r / (1 + (gain - 1) * r);
        const double scale = radius * r / length;
        return std::array{x * scale, y * scale};
    }

    // The right stick is a rate. Predict one 60 Hz step from the same
    // radial response as the pad poll, using the game's axis dead zones,
    // nonlinear stick response and Y polarity. Never run a second poll.
    std::pair<double, double> pendingStick(const StickCurve &curve) const {
        if (!curve.valid() || dx || dy || mx || my || pressed(LookUp) || pressed(LookDown) ||
            pressed(LookLeft) || pressed(LookRight))
            return {};
        const auto [x, y] = stick(physical.cx, physical.cy, .53, lookGain);
        const auto axis = [&](double v, int dead) {
            // PADClamp subtracts 15 before CGcDevice saturates at 34.
            const double raw = std::clamp((std::round(std::abs(v) * 127) - 15) / 34, 0., 1.);
            const double amount = std::max(0., (127 * raw - dead) / (127 - dead));
            const double gain = .5 * curve.sensitivity * curve.sensitivity + .8725;
            return std::copysign(std::pow(amount, 3 - 2 * curve.sensitivity) * gain * curve.speed, v);
        };
        return {-.04 * axis(x, curve.deadX), (curve.invert ? .016 : -.016) * axis(y, curve.deadY)};
    }
};

struct PauseOwner {
    bool owned = false;
    enum Action { None, Pause, Resume };
    Action update(bool wanted, bool running, bool paused) {
        if (owned && !wanted) {
            owned = false;
            return paused ? Resume : None;
        }
        if (!owned && wanted && running) {
            owned = true;
            return Pause;
        }
        return None;
    }
};

// A disposable replay drives the ordinary pad at fixed game updates. Keep
// both sticks and the trigger neutral before the window and after each pulse.
inline Pad replayPad(unsigned update, unsigned start) {
    Pad pad{};
    if (!start || update < start)
        return pad;
    const auto t = update - start;
    if (t >= 10 && t < 50)
        pad.y = 0.75;
    if (t >= 55 && t < 77)
        pad.cx = 0.45;
    if (t >= 85 && t < 110)
        pad.buttons[RightTrigger] = 1;
    return pad;
}

// Values 0..2 are existing saved preferences.
enum class Timing { Original, Enhanced, Performance, Native60 };
constexpr Timing savedTiming(int value, bool direct) {
    if (value == int(Timing::Native60) && direct)
        return Timing::Native60;
    return Timing(std::clamp(value, 0, int(Timing::Performance)));
}

struct Budget {
    float cpu, graphics;
};
constexpr Budget budget(Timing mode, bool soloView, bool accelerated) {
    if (!soloView || !accelerated || mode == Timing::Original)
        return {1, 1};
    return mode == Timing::Performance || mode == Timing::Native60 ? Budget{3.5f, 3} : Budget{1.5f, 1};
}

struct Session {
    std::mutex mutex;
    Input input;
    menu::Pointer menus;
    std::atomic<bool> shell{false}, startMenu{false};
    std::atomic<int> promptAction{Unbound};
    bool menuTest = false;
    bool headTracking = false; // AppKit thread only, requires explicit opt-in
    PlayerButtons playerButtons() {
        std::lock_guard lock(mutex);
        return input.actions;
    }
    std::atomic<unsigned> logical{0}, width{0};
    std::atomic<int> fpsTenths{0};
    std::atomic<bool> counter{false}, visible{false};
    std::atomic<unsigned> evidence{0}, gameInput{0};
    bool pausedView = false; // CPU thread, guest Start menu only
    bool testing = false, benchmark = false, replay = false;
    bool profiling = false;
    std::string_view fieldReplay;
    std::atomic<unsigned> testField{0};
    rumble::Signal motor;
    void setMotor(int port, double power) {
        if (motor.set(port, power) && testing && profiling)
            std::fprintf(stderr, "[pad-motor] field=%u on=%d\n", testField.load(), power > 0);
    }
    std::atomic<bool> native60Active{false};
    bool sustainedFire = false;
    unsigned actionStart = 0, campaignSeed = 0;
    bool campaignTrace = false;
    bool freshLook = true, lookProfile = false, lookTest = false, stickTest = false;
    std::atomic<unsigned> actionEvidence{0};
    std::atomic<int> scale{DefaultScale};
    std::atomic<int> anisotropy{0}; // Authored, then 2x, 4x, 8x and 16x
    bool showFPS = true;
    std::filesystem::path states;
    PauseOwner pause;
    bool autoPause = true, panel = false, prompts = true, featureTest = false;
    int aspect = 0, samples = 1;
    std::atomic<int> fov{100}, speed{0}, frameTenths{0}, cpuTenths{0}, activeSamples{1};
    std::atomic<unsigned> hitches{0}, features{0};
    std::atomic<bool> onFoot{false}, dynamicHUD{false}, wide{false}, single{false};
    std::atomic<int> requestedAspect{0}, activeAspect{0};
    bool persistentBodies = false;
    bool directRenderer = false; // Fixed before JIT startup. AppKit edits a separate preference.
    std::atomic<int> presentation{0}, displayHz{60};
    std::atomic<unsigned> motionEpoch{0};
    // A pause invalidates motion history but must not cancel a pending save.
    std::atomic<unsigned> restoreEpoch{0};
    std::atomic<Timing> timing{Timing::Enhanced};
    // Only one source of extra frames at a time. The Direct renderer is
    // fixed at launch. Changing the renderer preference requires a restart.
    void cycleTiming() {
        const auto old = timing.load();
        const auto next = Timing((int(old) + 1) % (directRenderer ? 4 : 3));
        if (next == Timing::Native60)
            presentation = motion::Direct;
        timing = next;
        if (old == Timing::Native60 || next == Timing::Native60)
            ++motionEpoch;
    }
    void toggleMotion() {
        if (timing == Timing::Native60)
            timing = Timing::Performance;
        presentation = presentation == motion::Native ? motion::Direct : motion::Native;
        ++motionEpoch;
    }
    std::atomic<bool> ready{false}, canSave{false}, filterMedia{false};
    std::atomic<bool> activity{false}, gateHint{false};
    // Zero means the game is drawing at the configured EFB width.
    std::atomic<unsigned> fittedWidth{0};
};

void configure(Session &session);
void install(Session &session);
void shutdown();
void setDisplay(const Session &session);
void pauseFor(Session &session, bool wanted);
const char *checkpointError(const Session &session, int slot, bool load);
bool checkpoint(Session &session, int slot, bool load);
void testTermination();
} // namespace enhanced
