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
    s.cycleTiming();
    assert(s.timing == Timing::Original);
    for (int i = 0; i < 3; ++i)
        assert(int(savedTiming(i, true)) == i && int(savedTiming(i, false)) == i);
    assert(savedTiming(3, false) == Timing::Performance && savedTiming(3, true) == Timing::Native60);
    assert(savedTiming(4, true) == Timing::Performance);
    s.directRenderer = true;
    s.timing = Timing::Performance;
    s.presentation = motion::Native;
    s.cycleTiming();
    assert(s.timing == Timing::Native60 && s.presentation == motion::Direct && s.motionEpoch == 1);
    assert(budget(s.timing, true, true).cpu == budget(Timing::Performance, true, true).cpu);
    assert(budget(s.timing, false, true).cpu == 1);
    s.toggleMotion();
    assert(s.timing == Timing::Performance && s.presentation == motion::Native && s.motionEpoch == 2);
    s.cycleTiming();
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
    s.timing = Timing::Native60;
    using namespace layout::player;
    for (auto address : {player + offsetof(PlayerPrefix, hud.letterboxState),
                         player + offsetof(PlayerPrefix, deathTimer),
                         GameFlow + offsetof(FlowPrefix, levelEnding)}) {
        m.put(address, 1);
        assert(!eligible(s, m, player, true));
        m.putWord(address, 0);
    }
    DeathHandoff death;
    const auto timer = player + offsetof(PlayerPrefix, deathTimer);
    m.put(timer, 1);
    assert(death.hold(m, player, 1) && !eligible(s, m, player, true));
    assert(death.hold(m, player, 1));
    m.put(timer, 0);
    assert(eligible(s, m, player, true) && death.hold(m, player, 1));
    assert(death.hold(m, player, 1));
    assert(!death.hold(m, player, 1));
    m.put(timer, 1);
    death.hold(m, player, 1);
    m.put(timer, 0);
    assert(!death.hold(m, player, 2));
    m.put(timer, 1);
    death.hold(m, player, 2);
    assert(!death.hold(m, player + 0x8000, 2));
    assert(!death.hold({nullptr}, player, 2));
    m.put(timer, 0);
    constexpr auto profile = 0x80500000u;
    m.putWord(GameSettings + offsetof(SettingsPrefix, profile), profile);
    m.putWord(profile + offsetof(ProfilePrefix, save.mission), SavePrefix::LevelWon);
    assert(!eligible(s, m, player, true));

    play::Hud hud;
    assert(!hud.hidden(1, true, 5) && hud.hidden(121, false, 5));
    assert(!hud.hidden(500, false, 5, true));
    assert(!hud.hidden(739, false, 5, true) && hud.hidden(740, false, 5, true));
    assert(!hud.hidden(800, false, 5) && hud.hidden(920, false, 5));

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

    assert(!controls("sweep", 0).buttons[RightTrigger]);
    assert(controls("sweep", 1).cx > 0 && controls("sweep", 37).cx > 0);
    assert(controls("sweep", 38).cx < 0 && controls("sweep", 114).cx > 0);
    sweepStick = scan(684, 1, 0, 0);
    assert(controls("sweep", 684).cx > 0 && controls("sweep", 684).cy < 0);
    sweepStick = scan(750, 1, 0, -.6);
    assert(controls("sweep", 750).cx < 0 && controls("sweep", 750).cy > 0);
    assert(controls("sweep", 2099).buttons[RightTrigger] && !controls("sweep", 2100).buttons[RightTrigger]);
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
