// SPDX-License-Identifier: GPL-3.0-or-later
// Production input mixer in isolation. Run on any C++17 host.
#include "../runtime/Options.hpp"
#include "../runtime/Dispatch.hpp"
#include "../runtime/Play.hpp"
#include "../runtime/MovieClock.hpp"
#include "../runtime/Presentation.hpp"
#include "../runtime/Saves.hpp"
#include "../runtime/DiscRequest.hpp"
#include "../runtime/Performance.hpp"
#include "../runtime/CodeRanges.hpp"
#include "../runtime/Campaign.hpp"
#include "../runtime/Xfb.hpp"
#include "../runtime/Gather.hpp"
#include "../runtime/Interrupts.hpp"
#include <array>
#include <fstream>
#include <cassert>
#include <set>
#include <vector>

using namespace enhanced;

void testDispatch() {
    using namespace enhanced::dispatch;
    // Synthetic 4 KiB lookup table with original code before and after each range.
    std::vector<int> table(0x2a0000 / 4);
    struct {
        const char *game_id = "GR8E69";
        unsigned num_rel_modules = 0;
        unsigned num_chunk_ranges = 0;
        std::vector<Range> chunk_ranges;
    } module;
    for (unsigned pc = 0x800356a0; pc < 0x802946a0; pc += 4096) {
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
    auto &last = module.chunk_ranges[table[(0x802726a0 - 0x80000000) / 4]];
    last.end -= 4;
    assert(!route(module, table) && table == initial);
    last.end += 4;
    assert(route(module, table));
    auto index = [&](unsigned pc) { return table.at((pc - 0x80000000) / 4); };
    unsigned previous = 0;
    for (auto [start, end] : Hot) {
        assert(start > previous && end > start && (end - start) % 4096 == 0);
        previous = end;
        assert(index(start - 4) >= 0 && index(end) >= 0);
        assert(index(start) == -1 && index(end - 4) == -1);
    }
    for (unsigned pc = 0x800356a0; pc < 0x802946a0; pc += 4)
        assert(routed(pc) == (index(pc) == -1));
    // Material animation, mesh submission, scene sweeps, skeleton joints,
    // transition blending, soldier AI, path bounds, physics and tracers.
    for (unsigned pc : {0x8006cb60, 0x801c87c0, 0x8014a818, 0x80082760, 0x8008edcc,
                        0x800be2a4, 0x800e8914, 0x800ded40, 0x8014e30c})
        assert(index(pc) == -1);
    for (unsigned pc : {0x8007a6a0, 0x801376a0, 0x801486a0, 0x802706a0, 0x800a36a0, 0x801246a0,
                        0x802786a0, 0x802886a0})
        assert(index(pc) == -1);
    for (unsigned pc : {0x800b0a70, 0x8012c4dc, 0x80174930, 0x80175944})
        assert(index(pc) >= 0);
    assert(index(0x80217d48) >= 0); // yield must return from the static dispatcher
    assert(index(0x801a81cc) >= 0);
    assert(index(0x8025a250) >= 0);
    // Mirror the emitted unsigned subtraction, shift and bounds check.
    const auto bypass = [](unsigned pc) {
        const auto i = (pc - FirstChunk) >> 12;
        return active && i < NeedsYieldCheck.size() && NeedsYieldCheck[i] == 0;
    };
    assert(!bypass(FirstChunk));
    active = true;
    for (unsigned pc = 0x800356a0; pc < 0x802946a0; pc += 4)
        assert(bypass(pc) == (index(pc) == -1));
    for (auto [start, end] : Hot) {
        assert(((start - FirstChunk) | (end - FirstChunk)) % 4096 == 0);
        assert(!bypass(start - 1) && bypass(start) && bypass(end - 1) && !bypass(end));
    }
    for (unsigned pc : {0u, 0x80000000u, 0x90000000u, 0xffffffffu, 0x801a81ccu, 0x80217d48u,
                        0x800b0a70u, 0x8012c4dcu, 0x80174930u, 0x80175944u})
        assert(!bypass(pc));
    active = false;
}

void testBlockLinks() {
    using namespace enhanced::dispatch;
    struct Edge {
        unsigned exitAddress, tag;
    };
    struct Block {
        unsigned effectiveAddress;
        std::vector<Edge> linkData;
    };
    // Keep the original order and metadata of supported exits. The emitter
    // has already written a dispatcher branch for everything else.
    Block mixed{0x8014e30c, {{0x800b0a70, 1}, {0x8014e30c, 2}, {0x801a81cc, 3},
                             {0x8007aa38, 4}, {0x80217d48, 5}, {0x8012c4dc, 6},
                             {0x0007aa38, 7}, {0x8025a250, 8}, {0x80174930, 9}}};
    assert(!active && !prepareLinks(mixed) && mixed.linkData.size() == 9);
    active = true;
    Block outside{0x801a81cc, {{0x8007aa38, 1}}};
    assert(!prepareLinks(outside) && outside.linkData.size() == 1);
    assert(prepareLinks(mixed) && mixed.linkData.size() == 2);
    assert(mixed.linkData[0].tag == 2 && mixed.linkData[1].tag == 4);
    // The block is still eligible as an incoming target with no local exits.
    Block leaf{0x8007aa38, {{0x80175944, 1}}};
    assert(prepareLinks(leaf) && leaf.linkData.empty());
    active = false;
}

void testInputPresets() {
    Input in;
    Options menu;
    menu.row = Options::Sensitivity;
    in.sensitivity = 0.63;
    for (double expected : {0.75, 1.0, 1.25, 1.5, 2.0, 0.5}) {
        menu.adjust(in);
        assert(in.sensitivity == expected);
    }
    menu.row = Options::InvertY;
    menu.adjust(in);
    assert(in.invert);
    menu.select(Controller);
    menu.row = Options::StickDeadZone;
    in.deadzone = 0.13;
    for (double expected : {0.14, 0.2, 0.25, 0.05, 0.1}) {
        menu.adjust(in);
        assert(in.deadzone == expected);
    }
    menu.row = Options::LookSensitivity;
    in.lookGain = 1.85;
    menu.adjust(in);
    assert(in.lookGain == 2.0);
    menu.adjust(in);
    assert(in.lookGain == 0.5 && in.sensitivity == 0.5 && in.invert);
    menu.restore(in);
    assert(in.lookGain == 1 && in.deadzone == 0.14 && in.invert);
    menu.select(KeyboardMouse);
    menu.restore(in);
    assert(!in.invert && in.sensitivity == 1);
}

void testOptions() {
    Options menu;
    Input in;
    menu.mode = Listening{};
    assert(!menu.assign(in, DefaultBindings[B]));
    assert(menu.collision() && menu.collision()->occupied == B && in.bindings == DefaultBindings);
    menu.cancel();
    assert(in.bindings == DefaultBindings);
    assert(menu.browsing() && !menu.choice() && !menu.collision());
    assert(!menu.assign(in, DefaultBindings[X]));
    assert(!menu.assign(in, DefaultBindings[B]));
    assert(menu.collision()->occupied == B && in.bindings == DefaultBindings);
    menu.move(1);
    assert(menu.assign(in, menu.collision()->pending));
    assert(in.bindings[A] == DefaultBindings[B] && in.bindings[B] == Unbound);
    assert(menu.assign(in, Unbound) && in.bindings[B] == Unbound);
    menu.row = Forward;
    assert(menu.assign(in, Unbound));
    assert(!in.poll(1).y && !in.pressed(A));
    menu.move(-1);
    menu.scroll(5);
    assert(menu.first == menu.row - 4);
    menu.row = A;
    assert(menu.assign(in, mouseCode(4)));
    in.clicks[4] = true;
    assert(in.poll(2).buttons[A]);
    menu.row = B;
    assert(!menu.assign(in, mouseCode(4)));
    assert(menu.assign(in, menu.collision()->pending));
    assert(in.bindings[A] == Unbound && in.bindings[B] == mouseCode(4));
    menu.restore(in);
    assert(in.bindings == DefaultBindings);
    menu.select(Controller);
    assert(menu.assign(in, PadButtons - 1));
    in.physical.buttons[PadButtons - 1] = 1;
    assert(in.poll(3).buttons[A]);
    assert(menu.assign(in, Unbound) && !in.poll(4).buttons[A]);
    menu.select(AudioPage);
    assert(menu.rows() == Options::AudioRows && !menu.bindings() && !menu.assign(in, 1));
    menu.move(-1);
    assert(menu.row == Options::Recenter);
    menu.select(Display);
    assert(menu.rows() == Options::DisplayRows && !menu.assign(in, 2));
    menu.move(-1);
    menu.scroll(12);
    assert(menu.row == Options::Renderer && menu.first == Options::DisplayRows - 12);
    menu.move(-1);
    assert(menu.row == Options::SmoothMotion);
    menu.move(1);
    menu.move(1);
    menu.scroll(12);
    assert(menu.row == 0 && menu.first == 0);
    // Headers repeat if the first visible row is mid-section. No header
    // can leave the selected item below the viewport.
    assert(menu.sectionFor(Options::PersistentBodies) == 1);
    for (auto page : {KeyboardMouse, Controller, Display}) {
        menu.select(page);
        for (int room = 53; room < 700; ++room) {
            for (int step : {-1, 1}) {
                for (int i = 0; i < menu.rows(); ++i) {
                    menu.move(step);
                    int count = menu.groupedRows(room);
                    int end = menu.first + count;
                    assert(menu.first <= menu.row && menu.row < end && end <= menu.rows());
                    assert(menu.groupedHeight(menu.first, end) <= room);
                    assert(end == menu.rows() || menu.groupedHeight(menu.first, end + 1) > room);
                }
            }
        }
    }
}

void testActiveButtons() {
    std::vector<uint8_t> ram(0x300000);
    play::Memory m{ram.data()};
    auto key = [&](unsigned id, unsigned code) {
        m.putWord(0x802c2f2c + (id - 5) * 4, (id << 16) | code);
    };
    assert(m.playerButtons().cycle == Unbound);
    key(10, 0x800);
    key(11, 0x200);
    key(12, 0x100);
    key(13, 1);
    key(14, 0x100);
    key(15, 0);
    key(18, 0x400);
    key(19, 1);
    key(22, 16);
    auto active = m.playerButtons();
    assert(active.jump == Y && active.crouch == B && active.cycle == X);
    assert(active.use == A && active.reload == A && active.grenade == Z && active.melee == Left);
    assert(active.aim == LeftTrigger && active.fire == RightTrigger);
    assert(active.unique(X) && !active.unique(A));
    key(18, 0x100);
    key(11, 0x400);
    key(12, 1);
    key(14, 1);
    key(19, 0x200);
    active = m.playerButtons();
    assert(active.cycle == A && active.crouch == X && active.melee == B);
    key(18, 0xffff);
    assert(m.playerButtons().cycle == Unbound);
    key(18, 0x300);
    assert(m.playerButtons().cycle == Unbound);
    key(18, 0x1000);
    assert(m.playerButtons().cycle == Unbound);
}

void testWeaponWheel() {
    Input in;
    auto scroll = [&](double delta = 1) {
        assert(in.wheel.scroll(0, delta, false, false, false, 1));
    };
    auto down = [&](unsigned tick, int button = X) {
        return in.poll(1, true, tick).buttons[button] > .15;
    };
    scroll();
    assert(!down(8)); // Off for existing and new players.
    Options options;
    options.row = Options::CycleWheel;
    options.adjust(in);
    scroll();
    scroll();
    assert(down(9) && down(9) && down(10)); // One edge across repeated polls.
    scroll(-1);
    assert(!down(11) && !down(12) && down(13) && down(14) && !down(15));
    assert(!down(16) && !down(17));
    auto &wheel = in.wheel;
    assert(!wheel.scroll(0, 50, true, false, true, 2)); // Inertia.
    assert(!wheel.scroll(30, 10, true, false, false, 2));
    assert(!wheel.scroll(0, 21, true, true, false, 2));
    assert(wheel.scroll(0, 12, true, false, false, 2.01));
    assert(!wheel.scroll(0, 55, true, false, false, 2.02));
    assert(down(18) && !down(20) && !down(22));
    assert(wheel.scroll(0, -38, true, true, false, 2.03));
    in.releaseMouse();
    assert(!down(23));
    scroll();
    assert(!in.poll(1, false, 24).buttons[X] && !down(25)); // Left gameplay.
    scroll();
    in.physical.buttons[X] = .7;
    assert(in.poll(1, true, 26).buttons[X] == .7);
    in.physical = {};
    assert(!down(27));
    auto custom = PlayerButtons{};
    std::swap(custom.cycle, custom.melee);
    scroll();
    in.observe(custom, true, false);
    assert(!down(30, Left)); // Old request is discarded on preset change.
    scroll();
    assert(!down(31) && down(31, Left));
    in.reset();
    assert(!down(32, Left));
    custom.cycle = A; // An ambiguous preset must never send Use.
    in.observe(custom, true, false);
    scroll();
    assert(!down(33, A));
    options.restore(in);
    assert(!in.wheelEnabled && !in.wheel.pending);
}

void testHoldCrouch() {
    Input in;
    Options options;
    options.row = Options::CrouchMode;
    options.adjust(in);
    auto press = [&](unsigned tick, bool down, bool crouched) {
        in.held[in.bindings[B]] = down;
        in.observe({}, true, crouched);
        return in.poll(1, true, tick).buttons[B] > .15;
    };
    // An existing crouch belongs to the game or controller.
    assert(!press(1, true, true) && !press(2, false, true) && !press(5, false, true));
    assert(press(6, true, false) && press(7, true, true) && press(13, true, true));
    assert(!press(14, false, true) && !press(15, false, true));
    assert(press(16, false, true) && press(17, false, false) && !press(18, false, false));
    assert(press(20, true, false) && !press(21, false, false));
    assert(!press(24, false, false) && !press(30, false, true)); // Blocked crouch.
    assert(press(31, true, false) && press(32, true, true));
    in.reset();
    assert(!press(36, false, true));
    in.physical.buttons[B] = 1;
    assert(press(37, false, true));
    in.physical = {};
    assert(!press(38, false, true) && !press(41, false, true));
    in.bindings[B] = mouseCode(4);
    in.clicks[4] = true;
    assert(in.poll(1, true, 45).buttons[B] == 0); // Already crouched.
    in.releaseMouse();
    in.observe({}, true, false);
    in.clicks[4] = true;
    assert(in.poll(1, true, 46).buttons[B]);
    in.releaseMouse();
    in.observe({}, true, true);
    assert(!in.poll(1, true, 50).buttons[B]);
    options.restore(in);
    assert(!in.holdCrouch && press(51, true, true));
}

void testControllerHoldCrouch() {
    Input in;
    Options menu;
    menu.select(Controller);
    menu.row = Options::PadCrouchMode;
    assert(!in.padHoldCrouch && !in.holdCrouch);
    menu.adjust(in);
    assert(in.padHoldCrouch && !in.holdCrouch);

    // Both the in-game action and its physical binding have moved.
    PlayerButtons preset;
    std::swap(preset.jump, preset.crouch);
    enhanced::bind(in.mapping, Y, RightTrigger);
    auto poll = [&](unsigned tick, double pressure, bool crouched, bool onFoot = true) {
        in.physical.buttons[RightTrigger] = pressure;
        in.observe(preset, onFoot, crouched);
        return in.poll(1, onFoot, tick).buttons[Y];
    };
    assert(poll(1, .62, false, false) == .62); // Menus use raw input.
    assert(!poll(2, .4, false) && poll(3, .6, false) == 1);
    assert(poll(4, .28, true) && poll(5, .45, true)); // Trigger noise.
    assert(!poll(6, .04, true) && !poll(6, 0, true) && !poll(7, 0, true));
    assert(poll(8, 0, true) && poll(8, 0, true) && !poll(10, 0, false));
    assert(!poll(11, 1, true) && !poll(12, 0, true) && !poll(14, 0, true));

    // A manual keyboard toggle cancels a pending controller stand.
    assert(poll(15, 1, false) && !poll(16, 0, true));
    in.held[in.bindings[Y]] = true;
    assert(poll(17, 0, true));
    in.held[in.bindings[Y]] = false;
    assert(!poll(18, 0, true));
    menu.select(KeyboardMouse);
    menu.row = Options::CrouchMode;
    menu.adjust(in);
    in.bindings[Y] = mouseCode(4);
    in.clicks[4] = true;
    assert(poll(20, 0, false) && poll(21, 1, true));
    in.releaseMouse();
    assert(poll(22, 1, true) && !poll(23, 0, true) && poll(25, 0, true));
    assert(poll(28, 1, false) && !poll(29, 0, true));
    in.disconnectPad();
    assert(!poll(31, 0, true));
    assert(poll(32, 1, false) && !poll(33, 0, false));
    assert(!poll(34, 1, true) && !poll(35, 0, true) && poll(37, 0, true));

    // A shared action or Start keeps the ordinary button path, including pressure.
    assert(poll(40, 1, false) && !poll(41, 0, true));
    preset.melee = Y;
    assert(poll(42, .84, true) == .84 && !poll(43, 0, true));
    preset.melee = Left;
    in.physical.buttons[Start] = 1;
    assert(poll(44, .84, true) == .84);
    in.reset();
    assert(!poll(46, 0, true));
    menu.restore(in);
    assert(!in.holdCrouch && in.padHoldCrouch);
    menu.select(Controller);
    menu.restore(in);
    assert(!in.padHoldCrouch && in.mapping == DefaultPad);
}

void testCombinedBindings() {
    Options menu;
    Input in;
    assert(Pages == 5 && menu.page == KeyboardMouse && menu.rows() == Count + 7);
    assert(in.bindings[Z] == mouseCode(2) && in.bindings[LeftTrigger] == mouseCode(1));
    assert(in.bindings[RightTrigger] == mouseCode(0));
    // No second binding remains active for Z, aim or fire.
    in.held[3] = in.held[12] = in.held[17] = true;
    auto pad = in.poll(1);
    assert(!pad.buttons[Z] && !pad.buttons[LeftTrigger] && !pad.buttons[RightTrigger]);
    in.reset();
    menu.row = RightTrigger;
    assert(menu.assign(in, 17));
    in.clicks[0] = true;
    assert(!in.poll(2).buttons[RightTrigger]);
    in.held[17] = true;
    assert(in.poll(3).buttons[RightTrigger]);
    assert(menu.assign(in, mouseCode(0)));
    in.clicks[0] = false;
    assert(!in.poll(4).buttons[RightTrigger]);

    // Swap a key and a mouse button without aliasing key code 0 (A).
    menu.row = StrafeLeft;
    assert(menu.binding(in) == 0);
    assert(!menu.assign(in, mouseCode(0)) && menu.collision()->occupied == RightTrigger);
    menu.cancel();
    assert(in.bindings == DefaultBindings);
    assert(!menu.assign(in, mouseCode(0)));
    assert(menu.assign(in, menu.collision()->pending));
    assert(in.bindings[RightTrigger] == 0 && menu.binding(in) == mouseCode(0));
    in.held[0] = true;
    assert(in.poll(5).buttons[RightTrigger] && !in.poll(5).x);
    in.held[0] = false;
    in.clicks[0] = true;
    assert(!in.poll(6).buttons[RightTrigger] && in.poll(6).x < 0);
    assert(menu.assign(in, Unbound) && !in.poll(7).x);
    assert(!menu.assign(in, 0) && menu.collision()->occupied == RightTrigger);
    assert(menu.assign(in, menu.collision()->pending));
    assert(in.bindings[RightTrigger] == Unbound && menu.binding(in) == 0);

    // All actions can accept either device. Settings rows are never bindings.
    for (int i = 0; i < Count; ++i) {
        menu.row = i;
        assert(menu.assign(in, mouseCode(4)) && menu.binding(in) == mouseCode(4));
        assert(menu.assign(in, 17) && menu.binding(in) == 17);
        assert(menu.assign(in, Unbound) && menu.binding(in) == Unbound);
    }
    for (int i = Count; i < menu.rows(); ++i) {
        menu.row = i;
        assert(menu.binding(in) == Unbound && !menu.assign(in, 0));
    }
    menu.scroll(6);
    assert(menu.row == Options::Restore && menu.first == menu.rows() - 6);
    in.mapping[A] = Unbound;
    in.deadzone = 0.3;
    in.invert = true;
    in.sensitivity = 2.0;
    menu.restore(in);
    assert(in.bindings == DefaultBindings && !in.invert && in.sensitivity == Input{}.sensitivity);
    assert(in.mapping[A] == Unbound && in.deadzone == 0.3);
}

void testLegacyBindings() {
    auto keys = LegacyKeys;
    auto mouse = LegacyMouse;
    auto old = migrateBindings(keys, mouse);
    assert(old == DefaultBindings);
    keys[RightTrigger] = 5;  // custom G beats stock left click
    mouse[LeftTrigger] = Unbound;
    mouse[A] = 3;
    keys[B] = Unbound;
    old = migrateBindings(keys, mouse);
    assert(old[RightTrigger] == 5 && old[LeftTrigger] == LegacyKeys[LeftTrigger]);
    assert(old[A] == mouseCode(3) && old[B] == Unbound);
    mouse[RightTrigger] = 4; // custom mouse wins a tie
    keys[Z] = Unbound;
    old = migrateBindings(keys, mouse);
    assert(old[RightTrigger] == mouseCode(4) && old[Z] == mouseCode(2));
    assert(old[LookRight] == LegacyKeys[LookRight]);
}

void testPadRelease() {
    PadRelease gate;
    Pad held{};
    held.buttons[RightTrigger] = 0.85;
    held.x = .6;
    held.cy = -.5;
    gate.arm();
    auto sample = [&](const Pad &raw, bool &options) {
        auto filtered = raw;
        gate.filter(filtered, options, .14);
        return filtered;
    };
    bool back = true;
    auto first = sample(held, back);
    assert(!first.buttons[RightTrigger] && !first.x && !first.cy && !back);
    held.buttons[A] = 1;
    held.cy = 0;
    back = true;
    auto second = sample(held, back);
    assert(second.buttons[A] && !second.buttons[RightTrigger] && !back);
    held.cy = .5;
    held.buttons[RightTrigger] = 0;
    back = false;
    auto third = sample(held, back);
    assert(!third.x && third.cy == .5 && !third.buttons[RightTrigger] && !back);
    held.buttons[RightTrigger] = .85;
    held.x = 0;
    back = true;
    assert(sample(held, back).buttons[RightTrigger] == .85 && back);
    held.x = -.7;
    assert(sample(held, back).x == -.7);
}

void testDiscRequests() {
    using namespace enhanced::disc;
    using enhanced::saves::DiscPair;
    const std::string first = "Disc 1.nkit.iso", second = "Disc 2.ciso";
    const DiscPair pair{{first, second}};
    assert(pair.available() && pair.number(first) == 1 && pair.number(second) == 2);
    assert(!pair.number("other.iso") && pair.startingWith(0).empty());
    assert(pair.startingWith(1) == std::vector<std::string>({first, second}));
    assert(pair.startingWith(2) == std::vector<std::string>({second, first}));
    const DiscPair single{{first, ""}}, duplicate{{first, first}};
    assert(!single.available() && !duplicate.available() && single.startingWith(1).empty());

    std::vector<unsigned char> ram(0x1800000);
    play::Memory mem{ram.data()};
    constexpr auto id = 0x81700000;
    mem.putWord(SwapBlock + offsetof(CommandBlock, id), id);
    mem.putWord(id, 0x47523845);
    for (const unsigned mounted : {1u, 2u}) {
        mem.putWord(id + 4, mounted == 1 ? 0x36390100 : 0x36390000);
        mem.putWord(SwapBlock + offsetof(CommandBlock, command), 3);
        mem.putWord(SwapBlock + offsetof(CommandBlock, state), 7);
        assert(requested(mem, mounted, true, true, false));
        assert(!requested(mem, 3 - mounted, true, true, false));
        assert(!requested(mem, 0, true, true, false));
        assert(!requested(mem, mounted, true, true, true));
        assert(!requested(mem, mounted, true, false, false));
        assert(!requested(mem, mounted, false, true, false));
        mem.putWord(SwapBlock + offsetof(CommandBlock, state), 6);
        assert(requested(mem, mounted, true, true, false));
        for (auto status : {0, 1, 10, 11}) { // Done, busy, canceled, read retry.
            mem.putWord(SwapBlock + offsetof(CommandBlock, state), status);
            assert(!requested(mem, mounted, true, true, false));
        }
    }
    mem.putWord(SwapBlock + offsetof(CommandBlock, state), 7);
    mem.putWord(SwapBlock + offsetof(CommandBlock, command), 1);
    assert(!requested(mem, 2, true, true, false));
    mem.putWord(SwapBlock + offsetof(CommandBlock, command), 3);
    mem.putWord(id + 4, 0x36390001);
    assert(!requested(mem, 2, true, true, false));
    mem.putWord(id + 4, 0x36390000);
    mem.putWord(id, 0x47523850);
    assert(!requested(mem, 2, true, true, false));
    mem.putWord(SwapBlock + offsetof(CommandBlock, id), 0x817ffffc);
    assert(!requested(mem, 2, true, true, false));
}

void testSaves() {
    namespace fs = std::filesystem;
    using namespace enhanced::saves;
    assert(localCardPath("current", "/other/Card A/save.gci") == "current/save.gci");
    assert(localCardPath("current", "").empty());
    assert(localCardPath("current", "..").empty());
    std::set<std::string> names;
    for (int i = 0; i <= Slots; ++i)
        assert(names.insert(slotName(i)).second);
    assert(slotName(-1).empty() && slotName(Slots + 1).empty());
    std::string pattern = (fs::temp_directory_path() / "enhanced-XXXXXX").string();
    assert(::mkdtemp(pattern.data()));
    const fs::path dir(pattern);
    const auto path = dir / "69-GR8E-TEST.gci";
    auto save = [&](unsigned char fill, unsigned count, bool complete) {
        std::vector<unsigned char> data(64 + count, fill);
        std::memcpy(data.data(), "GR8E69", 6);
        data[56] = 0;
        data[57] = 1;
        return writeCard(path, [&](FILE *out) {
            return std::fwrite(data.data(), data.size(), 1, out) == 1 && complete;
        });
    };
    auto value = [](const fs::path &p) {
        return std::ifstream(p, std::ios::binary).seekg(64).get();
    };
    assert(save(11, 8192, true) && validCard(path));
    assert(!save(22, 8192, false) && !save(33, 8180, true));
    assert(value(path) == 11 && !fs::exists(path.string() + ".bak"));
    assert(save(44, 8192, true) && value(path) == 44);
    assert(value(path.string() + ".bak") == 11 && recover(dir) == 0);
    fs::resize_file(path, 7);
    assert(recover(dir) == 1 && value(path) == 11 && validCard(path));
    assert(fs::file_size(path.string() + ".damaged") == 7);
    // A previous recovery must not block a later one or lose either damaged copy.
    fs::resize_file(path, 19);
    assert(recover(dir) == 1 && value(path) == 11 && validCard(path));
    assert(fs::file_size(path.string() + ".damaged") == 7);
    assert(fs::file_size(path.string() + ".damaged.1") == 19);
    assert(recover(dir) == 0);
    fs::remove(path);
    assert(recover(dir) == 0 && !fs::exists(path));
    fs::create_symlink(path.string() + ".bak", path);
    assert(!save(55, 8192, true) && recover(dir) == 0 && value(path) == 11);
    auto quick = dir / slotName(0), temp = dir / "state.tmp";
    std::ofstream(quick) << "old";
    assert(!publish(temp, quick, false) && fs::file_size(quick) == 3);
    std::ofstream(temp) << "next";
    assert(publish(temp, quick, false) && fs::file_size(quick) == 4 &&
           fs::file_size(quick.string() + ".bak") == 3);
    assert(stateDisc(quick) == StateDisc::Invalid);
    auto state = [&](unsigned disc) {
        std::array<char, 1024> data{};
        std::memcpy(data.data(), "GR8E69", 6);
        if (disc)
            std::memcpy(data.data() + DiscOffset, discTag(disc).data(), 4);
        std::ofstream(quick, std::ios::binary).write(data.data(), data.size());
        return stateDisc(quick);
    };
    assert(state(0) == StateDisc::Legacy && !loadError(stateDisc(quick), 2));
    assert(state(1) == StateDisc::First && !loadError(stateDisc(quick), 1));
    assert(loadError(stateDisc(quick), 2) && loadError(stateDisc(quick), 0));
    assert(state(2) == StateDisc::Second && !loadError(stateDisc(quick), 2));
    assert(loadError(stateDisc(quick), 1));
    assert(state(3) == StateDisc::Invalid && loadError(stateDisc(quick), 1));

    // AppKit preflight allows either direction only with both images
    // configured. A missing target cannot invalidate a same-disc load.
    const DiscPair pair{{(dir / "one.iso").string(), (dir / "two.ciso").string()}};
    std::ofstream(pair.images[0]) << "first";
    std::ofstream(pair.images[1]) << "second";
    assert(!loadError(state(2), 1, pair));
    assert(!loadError(state(1), 2, pair));
    assert(loadError(state(2), 0, pair));
    assert(loadError(state(3), 2, pair));
    fs::remove(pair.images[1]);
    assert(loadError(state(2), 1, pair));
    assert(!loadError(state(2), 2, pair));
    assert(!loadError(state(0), 1, pair));
    assert(!loadError(state(0), 2, pair));
    fs::remove_all(dir);
}

void testPauseAndOptions() {
    PauseOwner owner;
    assert(owner.update(true, false, true) == PauseOwner::None);
    assert(owner.update(false, false, true) == PauseOwner::None);
    assert(owner.update(true, true, false) == PauseOwner::Pause);
    assert(owner.update(true, false, true) == PauseOwner::None);
    assert(owner.update(false, false, true) == PauseOwner::Resume);
    assert(owner.update(false, true, false) == PauseOwner::None);
    Options menu;
    Input in;
    menu.select(Saves);
    assert(menu.rows() == 2 * (saves::Slots + 1) && !menu.assign(in, 1));
    menu.mode = Confirmation{Confirmation::Overwrite};
    assert(menu.confirmation()->secondary);
    menu.move(-1);
    assert(!menu.confirmation()->secondary);
    menu.select(KeyboardMouse);
    in.native = true;
    in.zoom = 0.25;
    menu.restore(in);
    assert(!in.native && in.zoom == 0.5);
}

void testPauseShade() {
    using namespace enhanced::play;
    Session desktop;
    assert(desktop.timing == Timing::Enhanced && !desktop.filterMedia && !desktop.canSave);
    std::array<unsigned char, 4 * 24> vertices{};
    for (int i = 0; i < 4; ++i) {
        const float xy[2] = {i % 2 ? 640.f : 0.f, i > 1 ? 448.f : 0.f};
        const uint32_t rgba = 0x6effffff;
        std::memcpy(vertices.data() + 24 * i, xy, sizeof(xy));
        std::memcpy(vertices.data() + 24 * i + 12, &rgba, sizeof(rgba));
    }
    const auto original = vertices;
    assert(!widenPauseShade(desktop, vertices.data(), 12));
    desktop.wide = true;
    assert(!widenPauseShade(desktop, vertices.data(), 12));
    desktop.pausedView = true;
    assert(!widenPauseShade(desktop, vertices.data(), 21));
    assert(!widenPauseShade(desktop, vertices.data(), 8));
    assert(vertices == original);
    vertices[72] = 1; // mismatch on the final corner cannot affect earlier vertices
    assert(!widenPauseShade(desktop, vertices.data(), 12));
    vertices[72] = 0;
    assert(vertices == original);
    for (int ratio = 1; ratio <= 3; ++ratio) {
        desktop.activeAspect = ratio;
        vertices = original;
        assert(widenPauseShade(desktop, vertices.data(), 12));
        for (int i = 0; i < 4; ++i) {
            float x;
            std::memcpy(&x, vertices.data() + i * 24, sizeof(x));
            const auto projected = (x - 320.f) / (320.f * widthFactor(ratio));
            assert(std::abs(projected - (i % 2 ? 1.f : -1.f)) < 1e-6);
            assert(!std::memcmp(vertices.data() + 24 * i + 4, original.data() + 24 * i + 4, 20));
        }
    }
}

void testMovieClock() {
    using namespace enhanced::movie;
    for (auto pc : {FirstSample, Decode}) {
        assert(boundary(pc) && !dispatch::routed(pc));
        assert(dispatch::NeedsYieldCheck.at((pc - dispatch::FirstChunk) >> 12));
    }
    Session desktop;
    std::vector<unsigned char> ram(0x1800000);
    play::Memory m{ram.data()};
    struct Guest {
        unsigned char *ram;
        uint32_t ram_size = 0x1800000, exception = 0, pc = FirstSample, lr = FirstSample;
        uint32_t gpr[32]{};
        bool host_call = false;
    } cpu{ram.data()};
    constexpr uint32_t player = 0x80900000, timer = player + 0x200;
    cpu.gpr[31] = cpu.gpr[3] = player;
    cpu.gpr[30] = timer;
    m.putWord(0x800000f8, 162000000);
    m.putWord(player, player + 0x400);
    m.putWord(player + 0x5c, timer);
    m.putWord(player + 0x60, player);
    m.putWord(player + 0x64, player + 0x600);
    m.putWord(timer + 16, 0x1000);
    auto elapsed = [&](uint64_t ticks) {
        m.putWord(timer + 8, ticks >> 32);
        m.putWord(timer + 12, uint32_t(ticks));
    };

    // A backward step of 29 ticks produced a -1,824,459,688 ms offset
    // during a live mission transition. Only the initial sample may wrap.
    elapsed(-29);
    assert(!correct(cpu));
    play::session = &desktop;
    assert(!correct(cpu)); // unverified dispatch
    play::session = nullptr;
    dispatch::active = true;
    assert(!correct(cpu)); // Classic
    play::session = &desktop;
    cpu.exception = 1;
    assert(!correct(cpu));
    cpu.exception = 0;
    cpu.host_call = true;
    assert(!correct(cpu));
    cpu.host_call = false;
    cpu.gpr[30] += 4;
    assert(!correct(cpu));
    cpu.gpr[30] = timer;
    m.putWord(player + 0x5c, 0x817ffffc);
    assert(!correct(cpu));
    // The high and low tick words just fit alongside the speed word.
    constexpr uint32_t limit = 0x81800000 - 0x14;
    cpu.gpr[30] = limit;
    m.putWord(player + 0x5c, limit);
    m.putWord(limit + 4, 0x76543210);
    m.putWord(limit + 8, 0xffffffff);
    m.putWord(limit + 12, 0xfffffff0);
    m.putWord(limit + 16, 0x1000);
    assert(correct(cpu));
    assert(!m.word(limit + 8) && !m.word(limit + 12));
    assert(m.word(limit + 4) == 0x76543210 && m.word(limit + 16) == 0x1000);
    cpu.gpr[30] = timer;
    m.putWord(player + 0x5c, timer);
    assert(m.word(timer + 12) == uint32_t(-29));
    for (int ticks : {-29, -1, -40500}) {
        elapsed(ticks);
        assert(correct(cpu));
        assert(!m.word(timer + 8) && !m.word(timer + 12) && !correct(cpu));
    }
    for (int ticks : {0, 29, 40500, -40501}) {
        elapsed(ticks);
        assert(!correct(cpu) && m.word(timer + 12) == uint32_t(ticks));
    }

    // Resume partway through drift correction. Retain the decoded frame,
    // original sample and played position for the game's next sync call.
    cpu.pc = Decode;
    cpu.lr = ShellReturn;
    elapsed(11808 * 40500);
    m.putWord(player + 0x44, 401);
    m.put(player + 0x48, 262255.25f);
    m.putWord(player + 0x4c, uint32_t(-8738883));
    m.putWord(player + 0x50, 11794);
    m.putWord(player + 0x54, 1);
    m.putWord(player + 0x58, 80);
    auto reject = [&](uint32_t addr, uint32_t invalid) {
        const auto old = m.word(addr);
        m.putWord(addr, invalid);
        assert(!correct(cpu));
        m.putWord(addr, old);
    };
    reject(0x800000f8, 0);
    reject(player + 0x60, 0);
    reject(player + 0x5c, player + 0x40);
    reject(timer + 16, 0); // paused
    reject(player + 0x54, 0); // no synced audio
    reject(player + 0x50, 1); // stale audio
    reject(player + 0x4c, uint32_t(-25)); // ordinary drift
    reject(player + 0x48, 0x7fc00000); // NaN
    m.put(player + 0x48, 402.f);
    assert(!correct(cpu));
    m.put(player + 0x48, 262255.25f);
    cpu.lr += 4;
    assert(!correct(cpu));
    cpu.lr = ShellReturn;
    auto expected = ram;
    play::Memory after{expected.data()};
    after.putWord(player + 0x4c, 14);
    after.putWord(player + 0x58, 0);
    assert(correct(cpu) && !correct(cpu) && ram == expected);
    assert(cpu.pc == Decode && cpu.lr == ShellReturn && cpu.gpr[3] == player);

    // Another restore, beyond 32-bit tick range with audio slightly ahead.
    elapsed(120000ull * 40500);
    m.putWord(player + 0x4c, uint32_t(-10000));
    m.putWord(player + 0x50, 120012);
    assert(correct(cpu) && m.word(player + 0x4c) == uint32_t(-12) && !correct(cpu));
    play::session = nullptr;
    dispatch::active = false;
}

void testPlayerFields() {
    // Build big-endian bytes independently of the runtime's word accessors and layouts.
    std::vector<unsigned char> ram(0x1800000);
    play::Memory m{ram.data()};
    auto put = [&](uint32_t address, uint32_t value) {
        for (unsigned i = 0; i < 4; ++i)
            ram.at(address - 0x80000000u + i) = value >> (24 - 8 * i);
    };
    constexpr uint32_t end = 0x81800000, profile = end - 0x31764, player = end - 0x1e00;
    put(0x802f80c8, profile);
    // The update loop can end without a win. Ignore the shell field
    // and the padding after the single-byte startingMP flag.
    put(0x802f9ce4, 1);
    put(0x802f9cec, 0x00ffffff);
    assert(!m.leavingLevel());
    for (const auto address : {0x802f9ce8, 0x802f9cec, 0x802f9cf0}) {
        put(address, address == 0x802f9cec ? 0x01000000 : 1);
        assert(m.leavingLevel() && !m.progress().won);
        put(address, 0);
    }
    put(0x802f9ce4, 0);
    put(profile + 0x31664, 0x0708abcd);
    assert(!m.leavingLevel());
    put(profile + 0x31744, 0x12345678);
    put(profile + 0x31760, 0x89abcdef);
    const auto stats = m.progress();
    assert(stats.mission == 7 && stats.level == 8 && stats.shots == 0x1234 &&
           stats.timer == 0x89abcdef && stats.won);
    // All checkpoint bits and quit set without the level-won bit.
    put(profile + 0x31664, 0x0708fdff);
    assert(!m.progress().won);
    put(profile + 0x31664, 0x07080200);
    assert(m.progress().won);
    put(0x802f80c8, profile + 4);
    assert(!m.progress().mission && !m.progress().timer && !m.progress().won);

    put(0x802c1b3c, 1);
    put(0x803e6d98, player + 4);
    assert(!m.player());
    put(0x803e6d98, player);
    assert(m.player() == player);
    assert(!m.dying(0) && !m.dying(m.player()));
    put(player + 0xdc0, 0x43340000); // StartDeathSequence sets 180.0f
    assert(m.dying(m.player()));
    put(player + 0xdc0, 0);
    assert(!m.dying(m.player()));
    put(player + 0xd4c, 0x80000000);
    put(player + 0x1d20, 0x3f800000);
    assert(m.onFoot(player));
    put(player + 0x1d24, 1);
    assert(!m.onFoot(player));
    put(player + 0x1d20, 0xbf800000);
    assert(m.onFoot(player));
    put(player + 0x1c28, 2);
    assert(m.letterboxed(player) && !m.onFoot(player));

    constexpr uint32_t gun = end - 0x354;
    put(player + 0xe98, gun);
    put(gun + 0x350, 0x40000000);
    put(player + 0xd44, 0);
    assert(!m.mountedShot(player));
    put(player + 0xd44, 0x8000);
    assert(m.mountedShot(player));
    put(gun + 0x350, 0x80000000);
    assert(!m.mountedShot(player));
    put(player + 0xe98, gun + 4);
    assert(!m.mountedShot(player) && !m.mountedShot(0));

    constexpr uint32_t object = 0x80700000, weapon = end - 0x310;
    put(player + 0xe70, object);
    put(object + 0x2ec, weapon);
    put(weapon + 0x30c, 0x0042abcd);
    assert(m.ammo(player) == 0xabcd);
    put(object + 0x2ec, weapon + 4);
    assert(m.ammo(player) == -1);
    put(player + 0xe70, end - 0x2f0 + 4);
    assert(m.ammo(player) == -1);
}

void testPlay() {
    using namespace enhanced::play;
    Session desktop;
    desktop.featureTest = true;
    desktop.logical = 1000;
    desktop.onFoot = true;
    desktop.wide = true;
    desktop.activeAspect = 2;
    desktop.fov = 110;
    desktop.dynamicHUD = true;
    auto &in = desktop.input;
    in.native = true;
    in.dx = 7;
    in.dy = 5;
    assert(in.poll(1, true).cx == 0 && in.poll(1.02, true).cy == 0);
    assert(in.dx == 7 && in.dy == 5);
    std::vector<unsigned char> ram(0x1800000);
    struct Guest {
        unsigned char *ram;
        uint32_t ram_size = 0x1800000, exception = 0, pc = 0x800b0a70, lr = pc;
        uint32_t gpr[32]{};
        double fpr[32]{};
    } cpu{ram.data()};
    Memory mem{cpu.ram};
    auto setWord = [&](unsigned addr, unsigned n) {
        n = __builtin_bswap32(n);
        std::memcpy(ram.data() + (addr - 0x80000000u), &n, 4);
    };
    constexpr unsigned player = 0x80400000u, display = player + 0x4000;
    assert(!readState({nullptr}).mission);
    setWord(0x802f80c8, 0x817ffffc);
    assert(!mem.progress().level);
    setWord(0x802f80c8, player);
    setWord(player + 0x31664, 0x010bffff);
    setWord(player + 0x31744, 0x00050003);
    setWord(player + 0x31760, 786);
    setWord(player + 0x31fb8, 0x00020001);
    const auto progress = mem.progress();
    assert(progress.mission == 1 && progress.level == 11 && progress.shots == 5 &&
           progress.timer == 786);
    setWord(0x802c5208, 2);
    setWord(0x802c526c, 1000);
    setWord(0x803e7554, player);
    assert(readState(mem).mission && !readState(mem).paused);
    setWord(0x802f8050, 1);
    assert(!readState(mem).mission && readState(mem).paused);
    assert(saveEligible(readState(mem), true, false));
    assert(!saveEligible(readState(mem), false, false));
    assert(!saveEligible(readState(mem), true, true));
    assert(!saveEligible({}, true, false));
    for (auto address : {0x802c51f0u, 0x802f9ce4u}) {
        setWord(address, 1);
        assert(!readState(mem).mission && !readState(mem).paused);
        setWord(address, 0);
    }
    setWord(0x802f8050, 0);
    setWord(0x802f8058, 1);
    assert(!readState(mem).mission && !readState(mem).paused);
    setWord(0x802f8058, 0);
    setWord(0x803e6d98, player);
    setWord(0x802c1b3c, 1);
    setWord(player + 0xd4c, 0x80000000);
    cpu.gpr[31] = player;
    assert(!session && !intercept(cpu) && in.dx == 7);
    session = &desktop;
    auto near = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    assert(!intercept(cpu) && near(mem.number(player + 0x274), -0.014));
    assert(near(mem.number(player + 0x278), 0.010));
    assert(!intercept(cpu) && near(mem.number(player + 0x274), -0.014));
    setWord(player + 0xd44, 0x08000000u);
    in.dx = -7;
    in.dy = 5;
    in.invert = true;
    assert(!intercept(cpu) && near(mem.number(player + 0x274), -0.007));
    assert(near(mem.number(player + 0x278), 0.005));
    for (const auto &[offset, value] : std::array<std::pair<unsigned, unsigned>, 4>{
             {{0x1c28, 1}, {0xd44, 0x8000}, {0xd4c, 0xa0000000}, {0xdc0, 0x3f800000}}}) {
        const auto saved = mem.word(player + offset);
        setWord(player + offset, value);
        assert(!mem.onFoot(player));
        setWord(player + offset, saved);
    }
    in.dx = 30;
    assert(in.poll(2, false).cx > 0);
    in.reset();
    assert(in.aim(false).first == 0);
    cpu.pc = 0x8012c4dc;
    cpu.lr = 0x8016ae8c;
    cpu.gpr[3] = player + 0x1150;
    for (int i = 0; i < 4; ++i) {
        desktop.activeAspect = i;
        cpu.fpr[1] = 0.6;
        cpu.fpr[2] = 0.45;
        assert(!intercept(cpu));
        assert(near(std::tan(cpu.fpr[1]), std::tan(0.6) * widthFactor(i) * 1.1));
        assert(near(std::tan(cpu.fpr[2]), std::tan(0.45) * 1.1));
        assert(near(orthoFactor(-0.0001f) * widthFactor(i), 1));
        assert(near(orthoFactor(-1) * widthFactor(i), 1) && orthoFactor(1) == 1);
    }
    desktop.logical = 0;
    cpu.fpr[1] = 0.6;
    cpu.fpr[2] = 0.45;
    assert(!intercept(cpu) && cpu.fpr[1] == 0.6);
    desktop.pausedView = true;
    assert(!intercept(cpu));
    assert(near(std::tan(cpu.fpr[1]), std::tan(0.6) * widthFactor(3) * 1.1));
    cpu.pc = cpu.lr = 0x800b0a70;
    in.dx = 7;
    assert(!intercept(cpu) && in.dx == 7);
    cpu.pc = 0x8012c4dc;
    cpu.lr = 0x800c8be4;
    cpu.fpr[1] = 0.6;
    cpu.fpr[2] = 0.45;
    assert(!intercept(cpu) && near(std::tan(cpu.fpr[1]), std::tan(0.6) * widthFactor(3)));
    assert(near(cpu.fpr[2], 0.45));
    desktop.pausedView = false;
    desktop.logical = 1000;
    setWord(0x802c1b3c, 2);
    const auto fov = cpu.fpr[1];
    assert(!intercept(cpu) && cpu.fpr[1] == fov);
    setWord(0x802c1b3c, 1);
    cpu.lr = 0x8016adc8;
    assert(!intercept(cpu) && cpu.fpr[1] == fov);
    setWord(display + 0x840, player);
    cpu.gpr[3] = display;
    cpu.pc = 0x80174930;
    cpu.lr = 0x80172f28;
    assert(!intercept(cpu));
    desktop.logical = 1120;
    assert(intercept(cpu) && cpu.pc == cpu.lr);
    cpu.pc = 0x80175944;
    cpu.lr = 0x80172f30;
    assert(intercept(cpu));
    cpu.pc = 0x80175944;
    mem.put(display + 0x7b0, 2.f);
    assert(!intercept(cpu));
    mem.put(display + 0x7b0, 0.f);
    cpu.pc = 0x80176358;
    desktop.logical = 1400;
    assert(!intercept(cpu));
    assert(desktop.features == 127);
    Hud timer;
    assert(!timer.hidden(100, false, 12) && timer.hidden(220, false, 12));
    assert(!timer.hidden(221, false, 11) && !timer.hidden(400, true, 11));
    assert(!timer.hidden(650, false, 3) && !timer.hidden(910, false, 3));
    assert(!timer.hidden(5, false, 10));
    session = nullptr;
}

void testXfbFill() {
    // Compare the entire destination, including padding and guard bytes,
    // with the scalar YUV pattern. Every row restarts on the first byte.
    auto check = [](unsigned offset, unsigned stride, unsigned width, unsigned rows) {
        std::vector<std::uint8_t> reference(offset + rows * stride + width + 32, 0xa5);
        auto result = reference;
        for (unsigned y = 0; y < rows; ++y)
            for (unsigned x = 0; x < width; ++x)
                reference[offset + y * stride + x] = (x & 1) ? 254 : 1;
        xfb::fill(result.data() + offset, stride, width, rows);
        assert(result == reference);
    };
    for (unsigned width = 0; width <= 257; ++width) {
        check(0, width, width, 0);
        check(1, width + 3, width, 4);
        check(7, width / 2, width, 3);
        check(15, width, width, 2);
    }
    check(0, 1280, 1280, 480);
}

void testPerformance() {
    namespace fs = std::filesystem;
    using namespace enhanced::perf;
    assert(!perf::enabled);
    assert(replayPad(105, 0).y == 0 && replayPad(95, 100).y == 0);
    assert(replayPad(110, 100).y > 0 && replayPad(150, 100).y == 0);
    assert(replayPad(155, 100).cx > 0 && replayPad(177, 100).cx == 0);
    assert(replayPad(185, 100).buttons[RightTrigger] && !replayPad(210, 100).buttons[RightTrigger]);
    completed(0.001);
    completed(-1);
    assert(activity().gpu == 1000 && !activity().gpu);
    History history;
    Frame f;
    f.wall = 33367;
    f.cpu = 21000;
    f.guest = 33367;
    for (unsigned i = 1; i <= 120; ++i) {
        f.update = i;
        assert(!history.add(f));
    }
    assert(history.count == 90 && history.ago(89).update == 31);
    f.wall = 40000;
    for (unsigned i = 121; i <= 130; ++i) {
        f.update = i;
        assert(history.add(f) == (i == 129));
    }
    assert(!history.add(f));
    f.update = 100;
    f.wall = 50000;
    f.guest = 50000;
    assert(!history.add(f) && history.count == 1);
    assert(std::string_view(signal(f)) == "guest-retrace");
    f.cpu = 35500;
    f.guest = 33367;
    assert(std::string_view(signal(f)) == "cpu");
    f.metal.drawable = 8200;
    assert(std::string_view(signal(f)) == "drawable");
    f.metal.waits = 11000;
    assert(std::string_view(signal(f)) == "metal-wait");
    f.metal.compile = 9000;
    assert(std::string_view(signal(f)) == "shader");
    f.update = 0;
    assert(!history.add(f) && !history.count);
    f.update = 77;
    f.wall = 100000;
    assert(history.add(f));
    f.level = 2;
    f.wall = 33000;
    f.underruns = 1;
    assert(history.add(f) && history.count == 1);
    std::string pattern = (fs::temp_directory_path() / "perf-XXXXXX").string();
    assert(::mkdtemp(pattern.data()));
    fs::path dir(pattern);
    for (int i = 0; i < 10; ++i) {
        Writer writer(dir);
        writer.submit(history);
    }
    assert(std::distance(fs::directory_iterator(dir), fs::directory_iterator{}) == 8);
    std::ifstream stream(dir / "slow-0.csv");
    std::string line;
    assert(std::getline(stream, line) && line.find("guest_us") != std::string::npos);
    assert(std::getline(stream, line) && line.find("77,0,2,33000,") == 0 &&
           line.find("shader") != std::string::npos);
    fs::remove_all(dir);
}

void testGather() {
    constexpr std::uint32_t port = 0xcc008000;
    std::array<std::uint8_t, 64> bytes{};
    struct {
        std::uint8_t *gather_pipe_base_ptr;
        std::uint8_t *gather_pipe_ptr;
        bool m_enable_dcache = false;
    } state{bytes.data(), bytes.data()};
    auto tryWidth = [&](auto value) {
        for (unsigned offset = 0; offset <= 36; ++offset) {
            bytes.fill(0xa5);
            auto expected = bytes;
            state.gather_pipe_ptr = bytes.data() + offset;
            const auto fit = offset + sizeof(value) < 32;
            const bool stored = gather::append(true, port, value, state, false,
                                               [](auto address) { return address == port; });
            assert(stored == fit);
            if (fit)
                for (std::size_t i = 0; i < sizeof(value); ++i)
                    expected[offset + sizeof(value) - 1 - i] = (value >> (8 * i)) & 255;
            assert(bytes == expected);
            assert(state.gather_pipe_ptr == bytes.data() + offset + (fit ? sizeof(value) : 0));
        }
    };
    tryWidth(std::uint8_t{0x81});
    tryWidth(std::uint16_t{0x8234});
    tryWidth(std::uint32_t{0x9abcdef0});

    // A mapping or watchpoint can change between consecutive stores.
    state.gather_pipe_ptr = bytes.data();
    const auto before = bytes;
    bool allowed = false;
    auto write = [&](unsigned address = port, bool active = true, bool recording = false) {
        return gather::append(active, address, 0xfedcba98u, state, recording,
                              [&](auto) { return allowed; });
    };
    assert(!write());
    allowed = true;
    assert(!write(port, false) && !write(port, true, true));
    assert(!write(0x0c008000) && !write(port + 4) && !write(0x80000000));
    state.m_enable_dcache = true;
    assert(!write());
    state.m_enable_dcache = false;
    state.gather_pipe_base_ptr = nullptr;
    assert(!write());
    state.gather_pipe_base_ptr = bytes.data();
    assert(before == bytes && state.gather_pipe_ptr == bytes.data());
    assert(write());
    allowed = false;
    assert(!write() && state.gather_pipe_ptr == bytes.data() + 4);
}

void testInterrupts() {
    struct Guest {
        std::uint32_t pc, lr, msr, cr, xer, gpr[32]{};
        std::int64_t downcount = 0;
        bool host_call = false;
    };
    constexpr unsigned disable = 0x80257798, enable = 0x802577ac, restore = 0x802577c0;
    Guest cpu{disable, 0x80123457, 0x8000, 0, 0};
    assert(!dispatch::active && !interrupts::handle(cpu));
    dispatch::active = true;
    cpu.host_call = true;
    assert(!interrupts::handle(cpu));
    cpu.host_call = false;
    cpu.lr = 0x80257840;
    assert(!interrupts::handle(cpu));
    cpu.pc = disable + 4;
    cpu.lr = 0x80123457;
    assert(!interrupts::handle(cpu) && !cpu.downcount && cpu.msr == 0x8000);

    for (auto pc : {disable, enable, restore})
        for (auto msr : {0x2030u, 0xa030u})
            for (auto arg : {0u, 1u, 2u, 0x80000000u, 0xffffffffu})
                for (auto xer : {0u, 0x80000000u}) {
                    cpu = Guest{pc, 0x80123457, msr, 0x5abcde12, xer};
                    cpu.gpr[3] = arg;
                    cpu.gpr[5] = 0x12345678;
                    assert(interrupts::handle(cpu));
                    assert(cpu.pc == 0x80123454 && cpu.lr == 0x80123457);
                    assert(cpu.gpr[3] == (msr == 0xa030) && cpu.xer == xer);
                    if (pc == restore) {
                        assert(cpu.gpr[4] == msr && cpu.gpr[5] == cpu.msr);
                        assert(cpu.msr == (arg ? 0xa030 : 0x2030));
                        const auto cmp = !arg ? 2u : (arg & 0x80000000) ? 8u : 4u;
                        assert(cpu.cr == (((cmp + (xer != 0)) << 28) | 0xabcde12));
                        assert(cpu.downcount == (arg ? -8 : -7));
                    } else {
                        assert(cpu.msr == (pc == disable ? 0x2030 : 0xa030));
                        assert(cpu.gpr[4] == cpu.msr && cpu.gpr[5] == 0x12345678);
                        assert(cpu.cr == 0x5abcde12 && cpu.downcount == -5);
                    }
                }
    dispatch::active = false;
}

void testCacheLines() {
    using enhanced::cache::dataLine;
    using enhanced::dispatch::Range;
    // Synthetic chunks cover adjacent code, a hole, and partial cache lines.
    constexpr Range chunks[] = {{0x8000101c, 0x8000201c}, {0x8000201c, 0x80002024},
                                {0x80002080, 0x800020a0}, {0x80500000, 0x80500100}};
    constexpr Range code[] = {{0x8000101c, 0x80002024}, chunks[2], chunks[3]};
    struct {
        const Range *code_ranges;
        unsigned num_code_ranges, num_rel_modules;
    } module{code, 3, 0};

    assert(!dispatch::active && !dataLine(module, 0x81000000, 32));
    dispatch::active = true;
    for (unsigned line = 0x80000000; line < 0x81800000; line += 32) {
        bool overlaps = false;
        for (const auto &chunk : chunks)
            overlaps |= line < chunk.end && line + 32 > chunk.start;
        assert(dataLine(module, line, 32) == !overlaps);
    }
    for (unsigned address : {0x1000u, 0x81000001u, 0x81800000u, 0xc1000000u, 0xffffffe0u})
        assert(!dataLine(module, address, 32));
    for (unsigned length : {0u, 4u, 31u, 33u, 64u, 0xffffffffu})
        assert(!dataLine(module, 0x81000000, length));
    module.num_rel_modules = 1;
    assert(!dataLine(module, 0x81000000, 32));
    module = {nullptr, 0, 0};
    assert(!dataLine(module, 0x81000000, 32));
    dispatch::active = false;
}

void testBudget() {
    for (auto mode : {Timing::Original, Timing::Enhanced, Timing::Performance}) {
        for (bool view : {true, false}) {
            for (bool accelerated : {true, false}) {
                auto b = budget(mode, view, accelerated);
                if (!view || !accelerated || mode == Timing::Original)
                    assert(b.cpu == 1 && b.graphics == 1);
                else if (mode == Timing::Enhanced)
                    assert(b.cpu == 1.5 && b.graphics == 1);
                else
                    assert(b.cpu == 3.5 && b.graphics == 3);
            }
        }
    }
}

void testMotor() {
    struct Sink {
        bool available = true;
        int gain = 0, starts = 0;
        bool ready() const { return available; }
        bool start(float value) {
            assert(!gain && value > 0 && value <= 1);
            gain = int(std::round(value * 100));
            ++starts;
            return true;
        }
        void stop() {
            assert(gain);
            gain = 0;
        }
    };
    // Every suppression path must consume stale ON commands until the game
    // actually cycles the motor, even when both edges land in a single tick.
    for (int mode = 0; mode < 7; ++mode) {
        Sink sink;
        Session game;
        rumble::Bridge gate;
        rumble::State state{true, false, false, 0, 1, 50};
        auto tick = [&](unsigned ms) { gate.tick(game.motor, state, ms, sink); };
        tick(0);
        game.setMotor(1, 1);
        tick(1);
        assert(!sink.gain);
        game.setMotor(0, 1);
        tick(2);
        assert(sink.gain == 50);
        switch (mode) {
        case 0: state.paused = true; break;
        case 1: state.focused = false; break;
        case 2: state.testing = true; break;
        case 3: state.strength = 0; break;
        case 4: sink.available = false; break;
        case 5: ++state.restore; break;
        case 6: gate.clear(game.motor, sink); break;
        }
        tick(3);
        assert(!sink.gain);
        state = {true, false, false, state.restore, 2, 25};
        sink.available = true;
        tick(4);
        game.setMotor(0, 1);
        tick(5);
        assert(!sink.gain);
        game.setMotor(0, 0);
        game.setMotor(0, 1);
        tick(6);
        assert(sink.gain == 25);
        state.strength = 150;
        tick(7);
        assert(sink.gain == 100);
        tick(254); // No game progress for 250 ms.
        assert(!sink.gain);
        ++state.update;
        tick(255);
        assert(!sink.gain);
    }

    Sink sink;
    rumble::Signal signal;
    rumble::Bridge bridge;
    rumble::State state{true, false, false, 0, 1, 75};
    auto step = [&](unsigned ms, bool on) {
        ++state.update;
        signal.set(0, on);
        bridge.tick(signal, state, ms, sink);
    };
    // Two seven-field shots, with polling at every field.
    for (unsigned field = 0; field < 240; ++field) {
        const bool on = (field >= 62 && field < 69) || (field >= 175 && field < 182);
        step(field * 1001 / 60, on);
        assert(sink.gain == (on ? 75 : 0));
    }
    assert(sink.starts == 2);
    for (unsigned ms = 4000; ms < 24000; ms += 16) {
        step(ms, true);
        assert(sink.gain == 75);
    }
    assert(sink.starts == 2 + 25); // Renew every 800 ms.
    step(24000, true);
    step(24016, true);
    assert(!sink.gain);
}

void testControllerCapture() {
    Options options;
    options.select(Controller);
    assert(options.rows() == Buttons + 5);
    Input in;
    options.mode = Listening{};
    options.loseFocus();
    options.loseFocus();
    assert(options.capturingPad());
    PadRelease gate;
    gate.arm();
    bool back = false;
    Pad west;
    west.buttons[X] = 1;
    gate.filter(west, back, in.deadzone);
    assert(!west.buttons[X] && gate.waiting());
    gate.filter(west, back, in.deadzone);
    assert(!gate.waiting());
    west.buttons[X] = 1;
    gate.filter(west, back, in.deadzone);
    assert(west.buttons[X] && !options.assign(in, X) && options.collision());
    options.loseFocus();
    assert(options.browsing() && in.mapping == DefaultPad);
    options.mode = Listening{};
    assert(!options.assign(in, X) && options.assign(in, options.collision()->pending));
    in.physical = west;
    assert(in.poll(1).buttons[A] && !in.poll(2).buttons[X]);
    options.row = Options::RumbleStrength;
    for (int level : {75, 100, 0, 25}) {
        options.adjust(in);
        assert(in.rumbleStrength == level);
    }
    in.lookGain = 2;
    in.sensitivity = 0.75;
    options.restore(in);
    assert(in.mapping == DefaultPad && in.lookGain == 1 && in.sensitivity == 0.75);
    assert(in.rumbleStrength == 50);
    options.select(KeyboardMouse);
    options.mode = Listening{};
    options.loseFocus();
    assert(options.browsing());
}

void testLookGain() {
    for (double dz : {0.05, 0.10, 0.14, 0.20, 0.25}) {
        for (double gain : {0.5, 0.75, 1., 1.25, 1.5, 2.}) {
            for (double angle : {0., 0.25, 0.75, 1.5, 2.2, 3.9, 5.1}) {
                Input in;
                in.deadzone = dz;
                in.lookGain = gain;
                double last = 0;
                for (int i = 0; i <= 1250; ++i) {
                    auto &pad = in.physical;
                    pad.cx = pad.x = i * 0.001 * std::cos(angle);
                    pad.cy = pad.y = i * 0.001 * std::sin(angle);
                    const auto r = in.poll(i + 1, true);
                    const auto length = std::hypot(r.cx, r.cy);
                    const auto t = std::hypot(pad.x, pad.y);
                    const auto n = std::clamp((t - dz) / (1 - dz), 0., 1.);
                    assert(length >= last - 1e-12 && length <= 0.53000001);
                    assert(std::abs(r.cx * pad.cy - r.cy * pad.cx) < 1e-12);
                    assert(std::abs(length - 0.53 * gain * n / (1 + (gain - 1) * n)) < 1e-12);
                    assert(std::abs(std::hypot(r.x, r.y) - 0.75 * n) < 1e-12);
                    last = length;
                }
                in.held[DefaultBindings[LookRight]] = true;
                assert(in.poll(2000).cx == 0.79);
                in.reset();
                in.dx = 6;
                auto mouse = in.poll(2010);
                in.reset();
                in.dx = 6;
                in.lookGain = 1;
                assert(mouse.cx == in.poll(2010).cx);
            }
        }
    }
}

void testCompass() {
    using namespace enhanced::presentation;
    struct Vertex { float x, y, z; uint32_t color; float u, v; };
    static_assert(sizeof(Vertex) == 24);
    std::array<Vertex, 24> fan{};
    constexpr float edge[8][2] = {{.5f, 0}, {1, 0}, {1, .5f}, {1, 1},
                                  {.5f, 1}, {0, 1}, {0, .5f}, {0, 0}};
    for (unsigned i = 0; i < 8; ++i) {
        fan[3 * i] = {72, 384, 0, 0x33ffaaff, .5f, .5f};
        for (unsigned j = 0; j < 2; ++j) {
            auto [u, v] = edge[(i + j) % 8];
            fan[3 * i + j + 1] = {8 + 128 * u, 320 + 128 * v, 0, 0xffffffff, u, v};
        }
    }
    Session s;
    s.single = s.wide = true;
    s.logical = 1;
    auto check = [&](auto vertices, unsigned count, bool move) {
        auto before = vertices;
        auto *data = reinterpret_cast<unsigned char *>(vertices.data());
        assert(anchorHud(s, data, count) == move);
        for (unsigned i = 0; i < vertices.size(); ++i) {
            // The left edge of the wider camera is negative in 640-unit HUD space.
            if (move && i < count) {
                float left = 320 * (1 - play::widthFactor(s.activeAspect));
                assert(std::abs(vertices[i].x - left - before[i].x) < .001f);
                vertices[i].x = before[i].x;
            }
        }
        assert(!std::memcmp(vertices.data(), before.data(), sizeof(vertices)));
    };
    auto rotated = fan, meter = fan, hits = fan;
    for (auto &p : rotated) {
        const float x = p.x;
        p.x = 72 - (p.y - 384);
        p.y = 384 + (x - 72);
    }
    meter[1].x = 104;
    meter[1].u = .75f;
    for (int i = 0; i < 4; ++i) {
        hits[3 * i + 1] = fan[6 * i + 2];
        hits[3 * i + 2] = fan[(6 * i + 8) % 24];
    }
    for (int ratio : {1, 2, 3}) {
        s.activeAspect = ratio;
        check(fan, 24, true);
        check(rotated, 24, true);
        check(meter, 24, true);
        check(hits, 3, true);
        check(hits, 12, true);
    }
    auto shifted = fan;
    assert(anchorHud(s, reinterpret_cast<unsigned char *>(shifted.data()), 24));
    check(shifted, 24, false);
    s.logical = 0;
    check(fan, 24, false);
    s.logical = 1;
    check(fan, 3, false);
    check(fan, 21, false);
    auto other = fan;
    other.back().v = .3f;
    check(other, 24, false);
    other = fan;
    other.back().x = 200;
    check(other, 24, false);
    hits[11].u = .5f;
    check(hits, 12, false);
    s.pausedView = true;
    check(fan, 24, false);
    s.pausedView = false;
    s.single = false;
    check(fan, 24, false);
    s.single = true;
    s.wide = false;
    check(fan, 24, false);
    s.wide = true;
    s.activeAspect = 0;
    check(fan, 24, false);
}

void testAmmoHud() {
    using namespace enhanced::presentation;
    using Draw = std::vector<HudVertex>;
    auto icon = [](float x) -> Draw {
        return {{x, 380, 0, 0x80808080, 0, 0}, {x, 428, 0, 0x80808080, 0, 1},
                {x + 48, 380, 0, 0x80808080, 1, 0}, {x + 48, 428, 0, 0x80808080, 1, 1}};
    };
    auto text = [](float x, unsigned n, bool padded, bool name = false) {
        Draw draw(padded ? 8 : 0);
        const float y = name ? 353.5f : 396.5f, h = name ? 16 : 24, w = name ? 11 : 18;
        for (unsigned i = 0; i < n; ++i, x += w) {
            draw.insert(draw.end(), {{x, y, 0, 0x7fffffff, .1f, .2f},
                                     {x + w, y, 0, 0x7fffffff, .3f, .2f},
                                     {x + w, y + h, 0, 0x7fffffff, .3f, .4f},
                                     {x, y + h, 0, 0x7fffffff, .1f, .4f}});
        }
        return draw;
    };
    Session s;
    s.single = s.wide = true;
    s.logical = 1;
    auto check = [&](Draw draw, bool move) {
        const Draw before = draw;
        auto *data = reinterpret_cast<unsigned char *>(draw.data());
        assert(anchorHud(s, data, draw.size()) == move);
        const float right = 320 + 320 * play::widthFactor(s.activeAspect);
        for (unsigned i = 0; i < draw.size(); ++i) {
            if (move && before[i].x != 0) {
                assert(std::abs((right - draw[i].x) - (640 - before[i].x)) < .001f);
                draw[i].x = before[i].x;
            }
        }
        assert(!std::memcmp(data, before.data(), draw.size() * sizeof(HudVertex)));
    };
    const auto reserve = text(554.5f, 3, true);
    for (int ratio : {1, 2, 3}) {
        s.activeAspect = ratio;
        check(icon(360), true);
        check(icon(506), true);
        check(text(470.5f, 2, false), true);
        check(reserve, true);
        check(text(407.5f, 1, true), true);
        check(text(408.5f, 2, true), true);
        check(text(497.5f, 8, false, true), true);
    }
    auto broken = reserve;
    broken.back().v = .9f;
    check(broken, false);
    broken = reserve;
    broken.front().x = 1;
    check(broken, false);
    broken = icon(506);
    broken.back().color ^= 1;
    check(broken, false);
    broken.pop_back();
    check(broken, false);
    check(icon(304), false);
    check(text(320.5f, 3, true), false);
    check(text(408.5f, 8, false, true), false);
    s.pausedView = true;
    check(reserve, false);
    s.pausedView = false;
    s.logical = 0;
    check(icon(506), false);
    s.logical = 1;
    s.single = false;
    check(icon(360), false);
    s.single = true;
    s.wide = false;
    check(reserve, false);
    s.wide = true;
    s.activeAspect = 0;
    check(reserve, false);
}

void testFullScreenFlash() {
    using namespace enhanced::presentation;
    struct Vertex { float x, y, z; uint32_t color; };
    static_assert(sizeof(Vertex) == 16);
    for (uint32_t rgba : {0xffffffffu, 0xcb66cbcbu, 0x21112121u}) {
        Vertex vertices[] = {{0, 0, 1, rgba}, {640, 0, 1, rgba},
                             {0, 448, 1, rgba}, {640, 448, 1, rgba}};
        auto *quad = reinterpret_cast<unsigned char *>(vertices);
        Session session;
        assert(!widenFlash(session, quad));
        session.wide = true;
        assert(!widenFlash(session, quad));
        session.single = true;
        vertices[3].color ^= 1;
        assert(!widenFlash(session, quad) && vertices[0].x == 0);
        vertices[3].color = rgba;
        vertices[2].y = 447;
        assert(!widenFlash(session, quad) && vertices[1].x == 640);
        vertices[2].y = 448;
        vertices[1].z = 0;
        assert(!widenFlash(session, quad));
        vertices[1].z = 1;
        for (int ratio : {1, 2, 3}) {
            session.activeAspect = ratio;
            assert(widenFlash(session, quad));
            for (int i = 0; i < 4; ++i) {
                const auto &v = vertices[i];
                float x = (v.x - 320) / play::widthFactor(ratio);
                assert(std::abs(x - (i % 2 ? 320 : -320)) < .001f);
                assert(v.y == (i < 2 ? 0 : 448) && v.z == 1 && v.color == rgba);
                vertices[i].x = i % 2 ? 640 : 0;
            }
        }
    }
}

void testMenuPointer() {
    using menu::Command;
    std::vector<unsigned char> bytes(0x1800000);
    play::Memory mem{bytes.data()};
    constexpr unsigned engine = 0x80001000, pkg = 0x80002000, names = 0x80003000;
    constexpr unsigned map = 0x80004000, first = 0x80005000, second = first + 0x100;
    auto read = [&] { return menu::read(mem, true, false); };
    assert(!read().screen);
    mem.putWord(0x802f4460, engine);
    mem.putWord(engine + 4, 1);
    mem.putWord(engine + 8, 1);
    mem.putWord(engine + 0xec, 0x10000);
    mem.putWord(engine + 0xf0, 1);
    mem.putWord(engine + 0xf4, pkg);
    std::strcpy(reinterpret_cast<char *>(bytes.data() + 0x3001), "Single_Multiplayer_selection.fng");
    mem.putWord(pkg + 0xc, names + 1);
    mem.putWord(pkg + 0x28, 255);
    mem.putWord(pkg + 0x8c, first);
    mem.putWord(pkg + 0x90, map);
    mem.putWord(pkg + 0x94, 3);
    const unsigned ids[] = {0x1e5f, 0x57a4, 0x1ecd};
    for (unsigned i = 0; i < 3; ++i) {
        auto b = first + i * 0x100;
        mem.putWord(map + (2 - i) * 4, b); // map order differs from display order
        mem.putWord(b + 0xc, ids[i]);
        mem.putWord(b + 0x1c, 0x50000000);
        mem.putWord(b + 0x2c, b + 0x80);
        mem.putWord(b + 0x30, 0x44);
        mem.put(b + 0xa0, -80.f + 52.f * i);
    }
    auto page = read();
    assert(page.screen == menu::Mode && page.selected == 0 && page.rows[1].y == -28);
    assert(!menu::read(mem, false, true).screen && !menu::read(mem, false, false).screen);
    // Use exact guest extents, independently of the runtime declarations.
    constexpr unsigned position = 0x81800000 - 0x24;
    mem.putWord(second + 0x2c, position);
    mem.putWord(second + 0x30, 0x24);
    mem.put(position + 0x1c, 24.5f);
    mem.put(position + 0x20, -28.f);
    mem.putWord(engine + 0xec, 0x00010000 | 2);
    assert(read().rows[1].x == 24.5f && read().rows[1].y == -28);
    mem.putWord(second + 0x30, 0x23);
    assert(!read().screen);
    mem.putWord(second + 0x30, 0x44);
    mem.putWord(second + 0x2c, position + 4);
    assert(!read().screen);
    mem.putWord(second + 0x2c, second + 0x80);
    mem.putWord(engine + 0xec, 0x20001);
    assert(!read().screen);
    mem.putWord(engine + 0xec, 0x10000);
    mem.putWord(second + 0x1c, 0x54000000);
    assert(!menu::hit(read(), {0, -28}, true).pending());
    mem.putWord(second + 0x1c, 0x50000000);
    mem.putWord(second + 0x2c, 0x817ffffc);
    assert(!read().screen);
    mem.putWord(second + 0x2c, second + 0x80);
    mem.putWord(engine + 0xf0, 2);
    mem.putWord(pkg, pkg + 0x100);
    mem.putWord(pkg + 0x128, 1);
    mem.putWord(pkg + 0x10c, names + 0x40);
    std::strcpy(reinterpret_cast<char *>(bytes.data() + 0x3040), "ConfirmRestart.fng");
    assert(!read().screen); // popup blocks the underlying menu
    std::strcpy(reinterpret_cast<char *>(bytes.data() + 0x3040), "Shell.fng");
    assert(read().screen == menu::Mode);
    mem.putWord(pkg + 0x100, pkg);
    assert(!read().screen); // corrupt cyclic list

    menu::Pointer pointer;
    auto settle = [&] { for (int i = 0; i < 5; ++i) pointer.field(page); };
    settle();
    pointer.point({0, -28}, false);
    Pad pad;
    menuInput(pointer, pad);
    assert(pad.value("D-Pad", "Down") == 1 && !pad.buttons[A]);
    page.selected = 1;
    settle();
    assert(pointer.poll(false) == Command::Idle);
    pointer.point({0, -80}, true);
    assert(pointer.poll(false) == Command::Up);
    for (int i = 0; i < 10; ++i) {
        pointer.field(page);
        assert(pointer.poll(false) != Command::Confirm); // highlight hasn't moved
    }
    page.selected = 0;
    pointer.field(page);
    assert(pointer.poll(false) == Command::Idle); // release navigation before confirmation
    settle();
    assert(pointer.poll(false) == Command::Confirm);
    pointer.field({});
    assert(pointer.poll(false) == Command::Idle);
    settle();
    pointer.point({0, -28}, true);
    pad = {};
    pad.buttons[B] = 1;
    menuInput(pointer, pad);
    assert(pad.buttons[B] && !pad.buttons[Down] && pointer.poll(false) == Command::Idle);
    pointer.point({0, -28}, true);
    page.rows[1].enabled = false;
    settle();
    assert(pointer.poll(false) == Command::Idle);
    pointer.point({0, -80}, true);
    for (int i = 0; i < 50; ++i)
        pointer.field(page);
    assert(pointer.poll(false) == Command::Idle);

    page = {menu::Objectives};
    settle();
    auto notes = menu::local({780, 205}, 1920, 1080, 16.0 / 9);
    assert(menu::hit(page, notes, false).tab == menu::Notes);
    assert(!menu::hit(page, menu::local({60, 205}, 1920, 1080, 16.0 / 9), true).pending());
    auto resume = menu::local({640, 368}, 1280, 1264, 16.0 / 9);
    assert(menu::hit(page, resume, true).click == Command::Resume);
    pointer.point(notes, true);
    assert(pointer.poll(false) == Command::Right);
    page = {menu::Notes, 0};
    settle();
    assert(pointer.poll(false) == Command::Idle);
    pointer.point({}, true, true);
    assert(pointer.poll(false) == Command::Back);
    pointer.cancel();
    pointer.point(resume, true);
    pad = {};
    menuInput(pointer, pad);
    assert(pad.buttons[Start] && !pad.buttons[A]);
    pointer.field({});
    assert(pointer.poll(false) == Command::Idle);
}

void testPanels() {
    using namespace enhanced::presentation;
    std::vector<unsigned char> bytes(0x1800000);
    play::Memory mem{bytes.data()};
    const unsigned base = 0x80010000;
    assert(!popup(mem).bottom);
    // Prompt lookup only requires the message array. Place the final
    // message at the end of MEM1, beyond the panel reader's valid range.
    constexpr unsigned messages = 0x81800000 - 0x640, finalSlot = 0x81800000 - 80;
    mem.putWord(0x80326390, messages);
    mem.putWord(finalSlot + 4, 0x123401ff);
    mem.putWord(finalSlot + 24, 0x00abcdef);
    std::memcpy(bytes.data() + 0x1800000 - 80 + 30, "Press JUMP", 11);
    assert(promptAction(mem) == Y && !popup(mem).bottom);
    mem.putWord(0x80326390, messages + 4);
    assert(promptAction(mem) == Unbound);
    mem.putWord(0x80326390, base);
    auto *hint = reinterpret_cast<char *>(bytes.data() + 0x10500 + 30);
    std::strcpy(hint, "Press ACTION to mount");
    assert(promptAction(mem) == Unbound);
    mem.putWord(base + 0x504, 0x100);
    assert(promptAction(mem) == A);
    mem.putWord(base + 0x518, 0x1000000);
    assert(promptAction(mem) == Unbound);
    mem.putWord(base + 0x518, 0);
    std::strcpy(hint, "Press ACTIONABLE");
    assert(promptAction(mem) == Unbound);
    std::strcpy(hint, "Press JUMP to climb");
    assert(promptAction(mem) == Y);
    std::strcpy(hint, "Use AIM to zoom");
    assert(promptAction(mem) == LeftTrigger);
    std::strcpy(hint, "Press FIRE");
    assert(promptAction(mem) == RightTrigger);
    std::strcpy(hint, "Press CROUCH");
    assert(promptAction(mem) == B);
    std::strcpy(hint, "Hold ACTION");
    assert(promptAction(mem) == A);
    std::memset(hint + 11, ' ', 37);
    assert(promptAction(mem) == Unbound); // missing terminator
    mem.put(base + 0x6c4, 17.85f);
    mem.put(0x802c1b94, 0.85f);
    mem.put(0x802c1b9c, 33.f);
    mem.put(0x80452580, 1);
    for (int i = 0; i < 4; ++i) {
        const auto slot = base + 0x500 + 80 * i;
        mem.putWord(slot + 4, ((3 + 22 * i) << 16) | 0x100);
        mem.putWord(slot + 12, 22 << 16);
        const auto p = popup(mem);
        if (!i)
            assert(p.original == 56 && p.top == 30 && p.bottom == 57);
        if (i == 2)
            assert(p.original == 86 && p.bottom == 95);
    }
    auto p = popup(mem);
    assert(p.original == 101 && p.bottom == 113);
    std::array<unsigned char, 4 * 24> strip{};
    for (int i = 0; i < 4; ++i) {
        const float xy[] = {i < 2 ? 0.f : 640.f, i % 2 ? p.original : 0};
        const uint32_t color = 0xc0808080;
        std::memcpy(strip.data() + i * 24, xy, sizeof(xy));
        std::memcpy(strip.data() + i * 24 + 12, &color, 4);
    }
    const auto original = strip;
    strip[3 * 24 + 12] = 0;
    auto bad = strip;
    assert(!expandPanel(p, strip.data(), 12) && strip == bad);
    strip = original;
    assert(!expandPanel({448, 460}, strip.data(), 12));
    assert(!expandPanel(p, strip.data(), 21) && strip == original);
    assert(expandPanel(p, strip.data(), 12));
    auto wanted = original;
    assert(p.top == 30);
    for (int i = 0; i < 4; ++i) {
        float y = i % 2 ? p.bottom : p.top;
        std::memcpy(wanted.data() + i * 24 + 4, &y, 4);
    }
    assert(strip == wanted);
    mem.putWord(base + 0x500 + 3 * 80 + 24, 0x01000000);
    assert(popup(mem).original == 86);
    mem.put(0x802c1b94, NAN);
    assert(!popup(mem).bottom);
}

void testSubtitles() {
    using namespace enhanced::presentation;
    std::vector<unsigned char> bytes(0x1800000);
    play::Memory mem{bytes.data()};
    constexpr unsigned base = 0x80010000, first = base + 0x140;
    assert(!subtitle(mem).bottom);
    mem.putWord(0x80326390, base);
    for (unsigned i = 0; i < 4; ++i)
        mem.putWord(first + 80 * i + 24, 0x01000000);
    assert(!subtitle(mem).bottom);
    for (unsigned i = 0; i < 4; ++i) {
        const auto slot = first + 80 * i;
        mem.putWord(slot + 24, 0);
        mem.putWord(slot, 0x0100005d);
        mem.putWord(slot + 4, ((401 - 22 * i) << 16) | 0x100);
        mem.putWord(slot + 12, 22 << 16);
        const auto s = subtitle(mem);
        assert(s.top == 393 - 22 * i && s.bottom == 425);
    }
    // Read actual positions, including holes left by expired lines and a
    // pending scroll. Neither the upper banner nor an empty slot is a line.
    mem.putWord(first + 24, 0x01000000);
    mem.putWord(first + 160 + 24, 0x01000000);
    assert(subtitle(mem).top == 327 && subtitle(mem).bottom == 403);
    mem.putWord(first + 240 + 24, 0x01000000);
    mem.putWord(first + 80 + 4, (379 << 16) | 0x400);
    mem.putWord(first + 80 + 16, 357);
    const auto box = subtitle(mem);
    assert(box.top == 349 && box.bottom == 381);
    mem.putWord(first + 80 + 16, 334);
    assert(!subtitle(mem).bottom);
    mem.putWord(first + 80 + 4, (401 << 16) | 0x100);
    mem.putWord(first + 80 + 12, 24 << 16);
    assert(!subtitle(mem).bottom);

    std::array<HudVertex, 4> vertices{};
    for (int i = 0; i < 4; ++i)
        vertices[i] = {i < 2 ? 0.f : 640.f, i % 2 ? 448.f : 307.f, 0,
                       0xc0808080, float(i / 2), float(i % 2)};
    auto *data = reinterpret_cast<unsigned char *>(vertices.data());
    const auto valid = vertices;
    assert(!fitSubtitle({}, data, 12));
    assert(!fitSubtitle(box, data, 21));
    vertices[3].color = 0xffffffff;
    assert(!fitSubtitle(box, data, 12) && vertices.front().y == 307);
    vertices = valid;
    vertices[2].y = 0;
    assert(!fitSubtitle(box, data, 12) && vertices.front().y == 307);
    vertices = valid;
    assert(fitSubtitle(box, data, 12));
    auto expected = valid;
    for (int i = 0; i < 4; ++i)
        expected[i].y = i % 2 ? 381 : 349;
    assert(!std::memcmp(&vertices, &expected, sizeof(vertices)));
}

void testMedia() {
    using namespace enhanced::presentation;
    struct Stage { uint32_t hex; } stages[] = {{1}, {2}, {3}, {4}, {5}, {6}};
    struct Manager {
        int changes = 0;
        void SetTevIndirectChanged() { ++changes; }
    } manager;
    for (bool enable : {false, true}) {
        {
            MovieCoordinates coords(stages, manager, enable);
            for (unsigned i = 0; i < 6; ++i)
                assert(stages[i].hex == (enable && i < 5 ? 0 : i + 1));
        }
        for (unsigned i = 0; i < 6; ++i)
            assert(stages[i].hex == i + 1);
        assert(manager.changes == (enable ? 2 : 0));
    }
    Planes planes;
    planes.source = {{{160,112}, {160,112}, {320,224}, {160,4}, {160,4}, {320,4}, {320,4}}};
    assert(planes.classify(127) == Media::Movie);
    assert(planes.classify(7) == Media::None);
    for (unsigned i = 0; i < planes.source.size(); ++i) {
        auto different = planes;
        ++different.source[i].h;
        assert(different.classify(127) == Media::None);
        assert(multiplier(Media::Movie, i, 3) == (i < 3 ? 6u : 1u));
    }
    planes.source[0] = {640, 448};
    assert(planes.classify(1) == Media::Loading && planes.classify(3) == Media::None);
    assert(multiplier(Media::Loading, 0, 3) == 3 && multiplier(Media::Loading, 1, 3) == 1);
    assert(multiplier(Media::None, 0, 4) == 1 && multiplier(Media::Movie, 0, 5) == 1);
    planes.source[0] = {554, 408};
    assert(planes.classify(1) == Media::None);
}

static void testCampaign() {
    // Repeated pad reads never advance the burst. Setting the seed to
    // zero recovers the exact original script, including neutral cases.
    for (unsigned n : {100, 101, 102, 301, 1000}) {
        const auto fire = campaign::controls(n, 101, 0, true);
        assert(fire.buttons[RightTrigger] == (n >= 101));
        assert(!fire.x && !fire.y && !fire.cx && !fire.cy && !fire.buttons[LeftTrigger]);
    }
    assert(!campaign::controls(101, 0, 0, true).buttons[RightTrigger]);
    assert(campaign::controls(100, 101, 10).buttons == Pad{}.buttons);
    assert(campaign::controls(101, 101, 10).buttons[RightTrigger]);
    assert(!campaign::controls(121, 101, 10).buttons[RightTrigger]);
    assert(campaign::controls(160, 101, 0).cx == replayPad(160, 101).cx);
    const auto initial = campaign::controls(151, 101, 10);
    bool changed = false;
    for (unsigned seed = 1; seed < 50; ++seed)
        changed |= campaign::controls(151, 101, seed).cx != initial.cx;
    assert(changed && initial.cx == campaign::controls(151, 101, 10).cx);

    std::vector<unsigned char> ram(0x1800000);
    play::Memory m{ram.data()};
    constexpr unsigned a = 0x80500000, b = a + 0x2000;
    m.putWord(0x802c344c, a);
    m.putWord(a, b);
    m.putWord(a + 0x598, 0x01040000);
    m.putWord(b + 0x598, 0x02040000);
    m.put(a + 0x730, 10.f);
    m.put(b + 0x730, 2.f);
    m.putWord(a + 0x378, a + 0xd10);
    m.putWord(b + 0x1ec, 1);
    auto read = [&] { campaign::Snapshot s; s.read(m); return s; };
    auto base = read();
    assert(base.valid && base.living == 2 && base.friendly == 1 && base.moving == 1 && base.cover == 1);
    m.put(a + 0x34, 1.25f);
    assert(read().positions != base.positions && read().decisions == base.decisions);
    m.put(b + 0x730, 0.f);
    assert(read().decisions != base.decisions && read().living == 1 && !read().moving);
    m.putWord(b, a);
    assert(!read().valid);
    m.putWord(b, 0);
    m.put(a + 0x30, NAN);
    assert(!read().valid);
}

int main() {
    testCampaign();
    testMenuPointer();
    testBudget();
    testMotor();
    testControllerCapture();
    testLookGain();
    testFullScreenFlash();
    testCompass();
    testAmmoHud();
    testPanels();
    testSubtitles();
    testMedia();
    testGather();
    testInterrupts();
    testCacheLines();
    testPerformance();
    testXfbFill();
    testDiscRequests();
    testSaves();
    testPadRelease();
    testPauseAndOptions();
    testPauseShade();
    testMovieClock();
    testPlayerFields();
    testPlay();
    testDispatch();
    testBlockLinks();
    testOptions();
    testActiveButtons();
    testWeaponWheel();
    testHoldCrouch();
    testControllerHoldCrouch();
    testInputPresets();
    testCombinedBindings();
    testLegacyBindings();
    Input in;
    assert(std::set<int>(in.bindings.begin(), in.bindings.end()).size() == Count);
    assert(std::set<int>(in.mapping.begin(), in.mapping.end()).size() == Buttons);
    for (auto code : in.bindings)
        assert((code >= 0 && code < KeyCodes) || isMouseCode(code));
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
    enhanced::bind(in.bindings, A, 8);
    assert(in.bindings[B] == 14);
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
    assert(in.mapping[B] == A && in.bindings[B] == 14);
}
