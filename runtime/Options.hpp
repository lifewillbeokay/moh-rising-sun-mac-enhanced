// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Enhanced.hpp"

namespace enhanced {
enum Page { Keyboard, Mouse, Controller, Display, Saves, Pages };
enum Mode { Browse, Listening, Conflict, ConfirmReset, ConfirmSave };

// UI state runs entirely on the AppKit thread. The game sees a new map
// only after a complete assignment under Session::mutex.
struct Options {
    Page page = Keyboard;
    Mode mode = Browse;
    int row = 0, first = 0, choice = 0;
    int pending = Unbound, occupied = Unbound;

    int bindings() const {
        return page == Keyboard ? int(Count) : page >= Display ? 0 : int(Buttons);
    }
    int rows() const {
        if (page == Display)
            return 11;
        if (page == Saves)
            return 12;
        return bindings() + (page == Mouse ? 4 : page == Controller ? 1 : 0) + 1;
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
    void cancel() {
        mode = Browse;
        occupied = pending = Unbound;
        choice = 0;
    }
    int binding(const Input &in) const {
        if (row >= bindings())
            return Unbound;
        return page == Keyboard ? in.keys[row] : page == Mouse ? in.mouse[row] : in.mapping[row];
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
        return page == Keyboard ? assignTo(in.keys)
               : page == Mouse  ? assignTo(in.mouse)
                                : assignTo(in.mapping);
    }
    void restore(Input &in) {
        switch (page) {
        case Keyboard:
            in.keys = DefaultKeys;
            break;
        case Mouse:
            in.mouse = DefaultMouse;
            in.sensitivity = Input{}.sensitivity;
            in.invert = in.native = false;
            in.zoom = Input{}.zoom;
            break;
        case Controller:
            in.mapping = DefaultPad;
            in.deadzone = Input{}.deadzone;
            break;
        default:
            break;
        }
        cancel();
    }
};
} // namespace enhanced
