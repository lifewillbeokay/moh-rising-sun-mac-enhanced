// SPDX-License-Identifier: GPL-3.0-or-later
// Run as a standalone command with its own defaults domain and no game or window.
#include "../apple/Enhanced.mm"
#include "Eagl.hpp"
#include <cassert>

namespace enhanced {
void setDisplay(const Session &) { std::abort(); }
void pauseFor(Session &, bool) { std::abort(); }
const char *checkpointError(const Session &, int, bool) { std::abort(); }
bool checkpoint(Session &, int, bool) { std::abort(); }
} // namespace enhanced

int main(int argc, char **argv) {
    @autoreleasepool {
        assert(argc == 2);
        auto defaults = NSUserDefaults.standardUserDefaults;
        assert(!NSBundle.mainBundle.bundleIdentifier && ![defaults objectForKey:@"EnhancedSettings"]);
        // Neither legacy native mouse aiming nor Native Smooth Motion opts into Direct.
        [defaults registerDefaults:@{@"EnhancedSettings" : @{@"native" : @YES, @"presentation" : @3}}];
        Session current;
        configure(current);
        assert(!current.directRenderer && current.input.native && current.presentation == 3);
        auto panel = [RisingControls new];
        panel->session = &current;
        panel->options.select(Display);
        panel->options.row = Options::Renderer;
        assert([[panel row:Options::Renderer][1] isEqual:@"Reference"]);
        [panel choose];
        assert([[panel row:Options::Renderer][1] isEqual:@"Direct · Experimental"]);
        assert(!current.directRenderer && current.presentation == 3 && current.motionEpoch == 0);
        panel->options.row = Options::SmoothMotion;
        [panel choose]; // A subsequent settings write must keep the pending choice.
        Session next, smoke;
        configure(next);
        smoke.testing = true;
        configure(smoke);
        assert(!smoke.directRenderer && next.directRenderer && next.input.native && next.presentation == 0);
        panel->options.row = Options::Renderer;
        [panel choose];
        Session reverted;
        configure(reverted);
        [defaults removeObjectForKey:@"EnhancedSettings"];
        assert(!reverted.directRenderer);

        // The JIT chooses once per process, after the launch settings are installed.
        play::session = &next;
        assert(eagl::directPlay() == (std::string_view(argv[1]) == "direct"));
        play::session = nullptr;
    }
}
