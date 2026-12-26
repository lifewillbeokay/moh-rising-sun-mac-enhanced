// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "UILayout.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string_view>

namespace enhanced::menu {

// Only the US single-player front end and Start pages for which we know the
// navigation and text alignment. No profile, save or confirmation dialogs.
enum Screen { None, Mode, Main, Difficulty, Objectives, Notes, Preferences, Exit };
struct Layout {
    Screen screen;
    std::string_view package;
    std::array<unsigned, 5> buttons; // FEObject GUIDs, in display order
};
constexpr Layout layouts[] = {
    {Mode, "Single_Multiplayer_selection.fng", {0x1e5f, 0x57a4, 0x1ecd}},
    {Main, "MainMenu.fng", {0x46, 0x6999, 0x9, 0x50, 0xa304}},
    {Difficulty, "Difficulty.fng", {0x2416, 0x2413, 0x2410}},
    {Objectives, "ObjectivesOverlay.fng", {}},
    {Notes, "Notes.fng", {0x129b, 0x129f, 0x4563}},
    {Preferences, "Preferences.fng", {0x1290, 0x129f, 0x129b, 0x9a5c}},
    {Exit, "LoadRestart.fng", {0x1290, 0x129f, 0x129b}},
};

struct Row {
    float x = 0, y = 0;
    bool enabled = false;
};
struct Page {
    Screen screen = None;
    int selected = -1;
    std::array<Row, 5> rows{};
};

// Read on the CPU thread only. Require FEngine::Update and pad 1 to be active,
// an unambiguous package, and currentButton to be in that package's button map.
// The original FEButtonMap owns selection, layout and disabled-button skipping.
template <class Memory> Page read(Memory m, bool shell, bool paused) {
    using layout::ui::ButtonDataPrefix;
    using layout::ui::ButtonPrefix;
    using layout::ui::EnginePrefix;
    using layout::ui::PackagePrefix;
    if (!m.ram || shell == paused)
        return {};
    const auto engine = m.word(layout::ui::Shell + offsetof(layout::ui::ShellPrefix, engine));
    if (!m.contains(engine, sizeof(EnginePrefix)) ||
        !m.word(engine + offsetof(EnginePrefix, executing)) ||
        !m.word(engine + offsetof(EnginePrefix, resetRequested)) ||
        !(m.word(engine + offsetof(EnginePrefix, activeMask)) & 0x10000))
        return {};
    auto count = m.word(engine + offsetof(EnginePrefix, packageCount));
    auto package = m.word(engine + offsetof(EnginePrefix, firstPackage));
    if (count > 32)
        return {};
    Page page;
    for (; count; --count, package = m.word(package + offsetof(PackagePrefix, next))) {
        if (!m.contains(package, sizeof(PackagePrefix)))
            return {};
        if (!(m.word(package + offsetof(PackagePrefix, controlMask)) & 1))
            continue;
        const auto address = m.word(package + offsetof(PackagePrefix, name));
        if (!m.contains(address & ~3u, 44))
            return {};
        const char *name = reinterpret_cast<const char *>(m.ram + (address - 0x80000000u));
        const auto end = static_cast<const char *>(std::memchr(name, 0, 40));
        if (!end)
            return {};
        const std::string_view file(name, end - name);
        if (file == (paused ? "Pause.fng" : "Shell.fng"))
            continue; // shared background
        const auto layout = std::find_if(std::begin(layouts), std::end(layouts),
                                         [&](auto &item) { return item.package == file; });
        if (page.screen || layout == std::end(layouts) || paused != (layout->screen >= Objectives))
            return {};
        page.screen = layout->screen;
        auto current = m.word(package + offsetof(PackagePrefix, currentButton));
        auto map = m.word(package + offsetof(PackagePrefix, buttons));
        auto size = m.word(package + offsetof(PackagePrefix, buttonCount));
        if (page.screen == Objectives && !current && !size)
            continue;
        if (!current || !size || size > 16 || !m.contains(map, size * sizeof(std::uint32_t)))
            return {};
        for (unsigned i = 0; i < size; ++i) {
            auto button = m.word(map + i * sizeof(std::uint32_t));
            if (!m.contains(button, sizeof(ButtonPrefix)))
                return {};
            if (m.word(button + offsetof(ButtonPrefix, flags)) & 0x04000000)
                continue;
            auto id = m.word(button + offsetof(ButtonPrefix, guid));
            const auto &ids = layout->buttons;
            const auto it = std::find(ids.begin(), ids.end(), id);
            if (!id || it == ids.end())
                return {};
            const int row = int(it - ids.begin());
            auto data = m.word(button + offsetof(ButtonPrefix, data));
            if (!m.contains(data, sizeof(ButtonDataPrefix)) ||
                m.word(button + offsetof(ButtonPrefix, dataSize)) < sizeof(ButtonDataPrefix) ||
                page.rows[row].enabled)
                return {};
            float x = m.number(data + offsetof(ButtonDataPrefix, x));
            float y = m.number(data + offsetof(ButtonDataPrefix, y));
            if (!(std::abs(x) <= 320 && std::abs(y) <= 240))
                return {};
            page.rows[row] = {x, y, true};
            if (button == current)
                page.selected = row;
        }
        if (page.selected < 0)
            return {};
    }
    return package ? Page{} : page;
}

struct Point {
    double x, y;
};
// AppKit points, top left origin. The game centers Start's 640x480 canvas
// in the selected aspect, including in letterboxed and pillarboxed windows.
inline Point local(Point p, double w, double h, double aspect) {
    const double scale = std::min(w / aspect, h) / 480;
    if (!(scale > 0))
        return {-320, -240};
    return {(p.x - w / 2) / scale, (p.y - h / 2) / scale};
}

enum class Command { Idle, Up, Down, Left, Right, Confirm, Back, Resume };
struct Target {
    Screen tab = None;
    int row = -1;
    Command click = Command::Idle;
    bool pending() const { return tab || row >= 0 || click != Command::Idle; }
};
inline Target hit(const Page &page, Point p, bool click) {
    if (!page.screen)
        return {};
    if (page.screen >= Objectives) {
        if (p.y >= -186 && p.y <= -165 && std::abs(p.x) <= 148 && click)
            return {None, -1, Command::Resume};
        if (p.y >= -160 && p.y <= -138) {
            // The four fixed labels are left, center, center, right aligned.
            constexpr int edges[][2] = {{-272, -168}, {-111, -49}, {22, 138}, {228, 272}};
            for (int i = 0; i < 4; ++i)
                if (p.x >= edges[i][0] && p.x <= edges[i][1])
                    return {Screen(Objectives + i)};
        }
    }
    for (int i = 0; i < int(page.rows.size()); ++i) {
        auto row = page.rows[i];
        if (!row.enabled)
            continue;
        const double x = p.x - row.x, y = p.y - row.y;
        // Single/Multi and Main use centered labels. Start has left-aligned
        // labels. Keep the gutters neutral, especially around the Exit rows.
        constexpr int modeWidths[] = {142, 130, 70, 0, 0};
        const bool inside = page.screen >= Objectives ? x >= -3 && x <= 184 && y >= 0 && y <= 24
            : page.screen == Mode ? std::abs(x) <= modeWidths[i] && y >= -12 && y <= 20
            : std::abs(x) <= 110 && y >= -7 && y <= 16;
        if (inside)
            return {None, i, click ? Command::Confirm : Command::Idle};
    }
    return {};
}

// One bounded gesture. Convert hover/click to ordinary controller edges,
// observing guest selection between steps. Never select by writing guest RAM.
class Pointer {
    Target target{};
    Command pulse = Command::Idle;
    int hold = 0, neutral = 0, timeout = 0;

  public:
    Page page{};
    void cancel() {
        target = {};
        pulse = Command::Idle;
        hold = neutral = timeout = 0;
    }
    void point(Point p, bool click, bool back = false) {
        if (!page.screen || (!click && target.click != Command::Idle))
            return;
        target = back ? Target{None, -1, Command::Back} : hit(page, p, click);
        timeout = 45;
    }
    void field(Page next) {
        const bool changed = next.screen != page.screen || next.selected != page.selected;
        // Only a horizontal D-pad move may cross between known Start pages.
        if (!next.screen || (next.screen != page.screen && !(target.tab && next.screen >= Objectives)) ||
            (target.row >= 0 && !next.rows[target.row].enabled) || (timeout && !--timeout))
            cancel();
        page = next;
        if (changed || (hold && !--hold)) {
            pulse = Command::Idle;
            hold = 0;
            neutral = 4;
        } else if (neutral)
            --neutral;
    }
    Command poll(bool manualInput) {
        if (manualInput)
            cancel();
        if (neutral || hold || !target.pending())
            return pulse;
        if (target.tab && page.screen != target.tab)
            pulse = page.screen < target.tab ? Command::Right : Command::Left;
        else if (target.row >= 0 && page.selected != target.row)
            pulse = page.selected < target.row ? Command::Down : Command::Up;
        else {
            pulse = target.click;
            target = {};
        }
        hold = pulse == Command::Idle ? 0 : 3;
        return pulse;
    }
};
} // namespace enhanced::menu
