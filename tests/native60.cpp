// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Native60.hpp"
#include "../runtime/Native60Replay.hpp"
#include <cassert>
#include <vector>

using namespace enhanced;
using namespace enhanced::native60;

struct Guest {
    unsigned char *ram;
    unsigned ram_size = 0x01800000;
    unsigned pc = VSync, lr = DriveReturn, gpr[32]{};
    int downcount = 20;
    double fpr[32]{};
    bool host_call = false, exception = false;
};

int main() {
    std::vector<unsigned char> ram(0x01800000);
    play::Memory m{ram.data()};
    Session s;
    constexpr auto player = 0x80400000u;
    s.logical = 1;
    s.single = true;
    s.timing = Timing::Performance;
    assert(!eligible(s, m, player, true));
    s.native60 = true;
    assert(eligible(s, m, player, true) && !eligible(s, m, player, false));
    assert(!eligible(s, m, 0, true) && !eligible(s, {nullptr}, player, true));
    s.single = false;
    assert(!eligible(s, m, player, true));
    s.single = true;
    s.presentation = motion::Native;
    assert(!eligible(s, m, player, true));
    s.presentation = motion::Direct;
    for (auto timing : {Timing::Original, Timing::Enhanced}) {
        s.timing = timing;
        assert(!eligible(s, m, player, true));
    }
    s.timing = Timing::Performance;
    using namespace layout::player;
    for (auto address : {player + offsetof(PlayerPrefix, hud.letterboxState),
                         player + offsetof(PlayerPrefix, deathTimer),
                         GameFlow + offsetof(FlowPrefix, levelEnding)}) {
        m.put(address, 1);
        assert(!eligible(s, m, player, true));
        m.putWord(address, 0);
    }
    constexpr auto profile = 0x80500000u;
    m.putWord(GameSettings + offsetof(SettingsPrefix, profile), profile);
    m.putWord(profile + offsetof(ProfilePrefix, save.mission), SavePrefix::LevelWon);
    assert(!eligible(s, m, player, true));

    Guest g{ram.data()};
    assert(boundary(VSync) && boundary(WaitForRetrace) && !boundary(DriveReturn));
    m.putWord(DrawsDone, 1);
    assert(!intercept(g) && !m.word(Retraces));
    play::session = &s;
    dispatch::active = true;
    assert(!intercept(g) && !m.word(Retraces));
    s.native60Active = true;
    g.exception = true;
    assert(!intercept(g) && !m.word(Retraces));
    g.exception = false;
    g.host_call = true;
    assert(!intercept(g) && !m.word(Retraces));
    g.host_call = false;
    m.putWord(DrawsDone, 0);
    assert(!intercept(g) && !m.word(Retraces));
    m.putWord(DrawsDone, 1);
    assert(!intercept(g) && m.word(Retraces) == 1 && g.pc == VSync);
    m.putWord(Retraces, 3);
    assert(!intercept(g) && m.word(Retraces) == 3);

    g.pc = WaitForRetrace;
    assert(!intercept(g));
    g.gpr[31] = 1;
    g.gpr[30] = 1;
    assert(!intercept(g));
    g.gpr[30] = 0;
    g.lr += 4;
    assert(!intercept(g));
    g.lr = DriveReturn;
    dispatch::active = false;
    assert(!intercept(g));
    dispatch::active = true;
    assert(intercept(g) && g.pc == DriveReturn && g.downcount == 19);
    play::session = nullptr;
    dispatch::active = false;

    for (unsigned step : {1u, 2u}) {
        unsigned fire = 0, jump = 0, move = 0, burst = 0;
        for (unsigned i = 0; i < 450; i += step) {
            fire += step * controls("fire", i).buttons[RightTrigger];
            jump += step * controls("jump", i).buttons[Y];
            move += step * (controls("move", i).y != 0);
            burst += step * controls("burst", i).buttons[RightTrigger];
        }
        assert(fire == 360 && jump == 10 && move == 60 && burst == 180);
    }
}
