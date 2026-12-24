// SPDX-License-Identifier: GPL-3.0-or-later
// Production input mixer in isolation. Run on any C++17 host.
#include "../runtime/Options.hpp"
#include "../runtime/Dispatch.hpp"
#include "../runtime/Play.hpp"
#include "../runtime/Saves.hpp"
#include <fstream>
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
    assert(menu.row == menu.rows() - 1);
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
    menu.mode = ConfirmSave;
    menu.choice = 1;
    menu.move(-1);
    assert(menu.choice == 0);
    menu.select(Mouse);
    in.native = true;
    in.zoom = 0.25;
    menu.restore(in);
    assert(!in.native && in.zoom == 0.5);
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
    cpu.lr = 0x800c8be4;
    cpu.fpr[1] = 0.6;
    cpu.fpr[2] = 0.45;
    assert(!intercept(cpu) && near(std::tan(cpu.fpr[1]), std::tan(0.6) * widthFactor(3)));
    assert(near(cpu.fpr[2], 0.45));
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

int main() {
    testSaves();
    testPauseAndOptions();
    testPlay();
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
