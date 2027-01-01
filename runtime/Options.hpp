// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include <variant>

namespace enhanced {
enum Page { KeyboardMouse, Controller, Display, AudioPage, Saves, Pages };
struct Browse {};
struct Listening {};
struct Conflict { int pending, occupied; bool secondary = false; };
struct Confirmation {
    enum Action { Reset, Overwrite } action;
    bool secondary = true; // Default to Cancel for destructive actions.
};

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
    std::variant<Browse, Listening, Conflict, Confirmation> mode;
    int row = 0, first = 0;

    bool browsing() const { return std::holds_alternative<Browse>(mode); }
    bool listening() const { return std::holds_alternative<Listening>(mode); }
    const Conflict *collision() const { return std::get_if<Conflict>(&mode); }
    const Confirmation *confirmation() const { return std::get_if<Confirmation>(&mode); }
    bool *choice() {
        if (auto *c = std::get_if<Conflict>(&mode))
            return &c->secondary;
        if (auto *c = std::get_if<Confirmation>(&mode))
            return &c->secondary;
        return nullptr;
    }

    struct Layout {
        int rows, bindings, sections;
        int starts[4];
    };
    const Layout &layout() const {
        static constexpr Layout tabs[]{
            {Restore + 1, Count, 3, {A, Forward, Sensitivity}},
            {PadRestore + 1, Buttons, 2, {A, StickDeadZone}},
            {DisplayRows, 0, 4, {Resolution, AntiAliasing, DynamicHUD, GameTiming}},
            {AudioRows, 0, 1, {0}},
            {12, 0, 1, {0}}
        };
        static_assert(std::size(tabs) == Pages);
        return tabs[page];
    }
    int bindings() const { return layout().bindings; }
    int rows() const { return layout().rows; }
    bool crouchRow(int index) const {
        return (page == KeyboardMouse && index == CrouchMode) ||
               (page == Controller && index == PadCrouchMode);
    }
    // Jump to a section without changing the setting under the cursor.
    // Arrow keys and scrolling still traverse the entire tab.
    int sections() const { return layout().sections; }
    int sectionStart(int index) const { return layout().starts[index]; }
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
        if (browsing() && index >= 0 && index < sections())
            row = first = sectionStart(index);
    }
    void select(Page next) {
        *this = Options{};
        page = next;
    }
    void move(int direction) {
        if (browsing())
            row = (row + direction + rows()) % rows();
        else if (auto *second = choice())
            *second = !*second;
    }
    void scroll(int visible) {
        first = std::clamp(first, std::max(0, row - visible + 1), row);
        first = std::min(first, std::max(0, rows() - visible));
    }
    bool capturingPad() const { return page == Controller && listening(); }
    void loseFocus() {
        // A pending capture has no side effects. Dismiss destructive prompts.
        if (!capturingPad())
            cancel();
    }
    void cancel() { mode = Browse{}; }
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
            const auto *prior = collision();
            if (other != Unbound && (!prior || prior->pending != value || prior->occupied != other)) {
                mode = Conflict{value, other};
                return false;
            }
            enhanced::bind(map, row, value, !prior || !prior->secondary);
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
