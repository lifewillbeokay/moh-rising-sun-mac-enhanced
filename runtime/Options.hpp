// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"

namespace enhanced {
enum Page { KeyboardMouse, Controller, Display, AudioPage, Saves, Pages };
enum Mode { Browse, Listening, Conflict, ConfirmReset, ConfirmSave };

// UI state runs entirely on the AppKit thread. The game sees a new map
// only after a complete assignment under Session::mutex.
struct Options {
    enum { SpatialAudio, HeadTracking, Recenter, AudioRows };
    enum { Sensitivity = Count, InvertY, Aiming, Zoom, CycleWheel, CrouchMode, Restore };
    enum { StickDeadZone = Buttons, LookSensitivity, PadCrouchMode, RumbleStrength, PadRestore };
    enum {
        Resolution, FitWindow, FullScreen, Aspect, FieldOfView,
        AntiAliasing, Anisotropy, MediaFilter, PersistentBodies,
        DynamicHUD, InputHints, AutoPause, ShowFPS, PerformancePanel,
        GameTiming, SmoothMotion, Renderer, DisplayRows
    };
    // Size the visible 640 × 448 frame inside the selected aspect, using
    // physical pixels. Apply only on request, never in response to FPS.
    static int fitWindow(double width, double height, int aspect) {
        if (!(width > 0 && height > 0) || !std::isfinite(width) || !std::isfinite(height))
            return DefaultScale;
        auto r = play::ratios[std::clamp(aspect, 0, 3)];
        double h = std::min(height, width * r.h / r.w);
        double factor = std::max(h * r.w / r.h / 640., h / 448.);
        return int(std::clamp(std::ceil(factor - 1e-6), 1., double(MaxScale)));
    }
    Page page = KeyboardMouse;
    Mode mode = Browse;
    int row = 0, first = 0, choice = 0;
    int pending = Unbound, occupied = Unbound;

    int bindings() const {
        return page == KeyboardMouse ? int(Count) : page == Controller ? int(Buttons) : 0;
    }
    int rows() const {
        if (page == KeyboardMouse)
            return Restore + 1;
        if (page == Display)
            return DisplayRows;
        if (page == AudioPage)
            return AudioRows;
        if (page == Saves)
            return 12;
        return PadRestore + 1;
    }
    bool crouchRow(int index) const {
        return (page == KeyboardMouse && index == CrouchMode) ||
               (page == Controller && index == PadCrouchMode);
    }
    // Jump to a section without changing the setting under the cursor.
    // Arrow keys and scrolling still traverse the entire tab.
    int sections() const {
        return page == Display ? 4 : page == KeyboardMouse ? 3 : page == Controller ? 2 : 1;
    }
    int sectionStart(int index) const {
        if (page == Display)
            return std::array<int, 4>{Resolution, AntiAliasing, DynamicHUD, GameTiming}[index];
        if (page == KeyboardMouse)
            return std::array<int, 3>{A, Forward, Sensitivity}[index];
        return index ? int(StickDeadZone) : int(A);
    }
    int sectionFor(int item) const {
        int index = 0;
        while (index + 1 < sections() && item >= sectionStart(index + 1))
            ++index;
        return index;
    }
    int section() const { return sectionFor(row); }

    // Section headers take space but never receive focus. Repeat the first
    // visible section name when the list scrolls partway through a group.
    static constexpr int RowHeight = 31, HeaderHeight = 22;
    int groupedHeight(int begin, int end) const {
        return (end - begin) * RowHeight + (sectionFor(end - 1) - sectionFor(begin) + 1) * HeaderHeight;
    }
    int groupedRows(int room) {
        room = std::max(room, RowHeight + HeaderHeight);
        first = std::min(first, row);
        while (groupedHeight(first, row + 1) > room)
            ++first;
        int end = row + 1;
        while (end < rows() && groupedHeight(first, end + 1) <= room)
            ++end;
        if (end == rows())
            while (first && groupedHeight(first - 1, end) <= room)
                --first;
        return end - first;
    }
    void jump(int index) {
        if (mode == Browse && index >= 0 && index < sections())
            row = first = sectionStart(index);
    }
    void select(Page next) {
        *this = Options{};
        page = next;
    }
    void move(int direction) {
        if (mode == Browse)
            row = (row + direction + rows()) % rows();
        else if (mode == Conflict || mode == ConfirmReset || mode == ConfirmSave)
            choice = 1 - choice;
    }
    void scroll(int visible) {
        first = std::clamp(first, std::max(0, row - visible + 1), row);
        first = std::min(first, std::max(0, rows() - visible));
    }
    bool capturingPad() const { return page == Controller && mode == Listening; }
    void loseFocus() {
        // A pending capture has no side effects. Dismiss destructive prompts.
        if (!capturingPad())
            cancel();
    }
    void cancel() {
        mode = Browse;
        occupied = pending = Unbound;
        choice = 0;
    }
    int binding(const Input &in) const {
        if (row >= bindings())
            return Unbound;
        return page == Controller ? in.mapping[row] : in.bindings[row];
    }
    bool assign(Input &in, int value) {
        if (row >= bindings())
            return false;
        auto assignTo = [&](auto &map) {
            const int other = conflict(map, row, value);
            if (other != Unbound && mode != Conflict) {
                pending = value;
                occupied = other;
                mode = Conflict;
                choice = 0;
                return false;
            }
            enhanced::bind(map, row, value, choice == 0);
            cancel();
            return true;
        };
        return page == Controller ? assignTo(in.mapping) : assignTo(in.bindings);
    }
    // A saved preference can lie between the current presets. Advance
    // to the next larger value and wrap after the last one.
    void adjust(Input &in) const {
        constexpr std::array gains{0.5, 0.75, 1.0, 1.25, 1.5, 2.0};
        constexpr std::array zones{0.05, 0.10, 0.14, 0.20, 0.25};
        const auto advance = [](double &value, const auto &values) {
            const auto next = std::upper_bound(values.begin(), values.end(), value);
            value = next == values.end() ? values.front() : *next;
        };
        if (crouchRow(row)) {
            auto &hold = page == Controller ? in.padHoldCrouch : in.holdCrouch;
            hold = !hold;
            in.stance = {};
        } else if (page == Controller) {
            if (row == StickDeadZone)
                advance(in.deadzone, zones);
            else if (row == LookSensitivity)
                advance(in.lookGain, gains);
            else if (row == RumbleStrength)
                in.rumbleStrength = (in.rumbleStrength + 25) % 125;
        } else if (page == KeyboardMouse) {
            if (row == Sensitivity)
                advance(in.sensitivity, gains);
            else if (row == InvertY)
                in.invert = !in.invert;
            else if (row == CycleWheel) {
                in.wheelEnabled = !in.wheelEnabled;
                in.wheel = {};
            } else if (row == Aiming || row == Zoom) {
                if (row == Aiming)
                    in.native = !in.native;
                else
                    in.zoom = in.zoom >= 1 ? 0.25 : in.zoom + 0.25;
                in.releaseMouse();
            }
        }
    }
    void restore(Input &in) {
        switch (page) {
        case KeyboardMouse:
            in.bindings = DefaultBindings;
            in.sensitivity = Input{}.sensitivity;
            in.invert = in.native = in.wheelEnabled = in.holdCrouch = false;
            in.wheel = {};
            in.stance = {};
            in.zoom = Input{}.zoom;
            break;
        case Controller:
            in.mapping = DefaultPad;
            in.padHoldCrouch = false;
            in.stance = {};
            in.deadzone = Input{}.deadzone;
            in.lookGain = Input{}.lookGain;
            in.rumbleStrength = rumble::DefaultStrength;
            break;
        default:
            break;
        }
        cancel();
    }
};
} // namespace enhanced
