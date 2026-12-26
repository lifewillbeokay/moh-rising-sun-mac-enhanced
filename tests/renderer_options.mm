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
        // Existing motion and mouse settings are independent of the Direct renderer.
        [defaults registerDefaults:@{@"EnhancedSettings" : @{@"native" : @YES, @"presentation" : @3}}];
        Session current;
        configure(current);
        assert(!current.directRenderer && current.input.native && current.presentation == 3);
        auto panel = [RisingControls new];
        panel->session = &current;
        panel->options.select(Display);
        // Saved motion mode 3 keeps its behavior under the new name.
        assert([[panel row:Options::SmoothMotion][1] isEqual:@"Adaptive"]);
        panel->options.row = Options::Renderer;
        assert([[panel row:Options::Renderer][1] isEqual:@"Reference"]);
        [panel choose];
        assert([[panel row:Options::Renderer][1] isEqual:@"Direct · Experimental"]);
        assert(!current.directRenderer && current.presentation == 3 && current.motionEpoch == 0);
        panel->options.row = Options::SmoothMotion;
        [panel choose]; // A subsequent settings write must keep the pending choice.
        assert([[panel row:Options::SmoothMotion][1] isEqual:@"Off"]);
        Session next, smoke;
        configure(next);
        smoke.testing = true;
        configure(smoke);
        assert(!smoke.directRenderer && next.directRenderer && next.input.native && next.presentation == 0);
        assert(current.motionEpoch == 1);
        [panel choose];
        Session enabled;
        configure(enabled);
        assert([[panel row:Options::SmoothMotion][1] isEqual:@"Adaptive"]);
        assert(current.motionEpoch == 2 && current.presentation == 3 && enabled.presentation == 3);
        assert(enabled.directRenderer && !current.directRenderer);
        panel->options.row = Options::Renderer;
        [panel choose];
        Session reverted;
        configure(reverted);
        [defaults removeObjectForKey:@"EnhancedSettings"];
        assert(!reverted.directRenderer);

        // Preserve interpolation for the former fixed 60 FPS option, but
        // keep it off for Independent. Only benchmark runs retain modes 1 and 2.
        for (int saved : {-1, 0, 1, 2, 3, 4}) {
            [defaults setObject:@{@"presentation" : @(saved)} forKey:@"EnhancedSettings"];
            Session migrated;
            configure(migrated);
            const bool adaptive = saved == 2 || saved == 3;
            assert(migrated.presentation == (adaptive ? 3 : 0));
            assert(!migrated.directRenderer);
        }
        [defaults removeObjectForKey:@"EnhancedSettings"];
        for (const char *value : {"1", "2"}) {
            setenv("RISING_SUN_PRESENTATION", value, 1);
            configure(smoke);
            assert(smoke.presentation == std::atoi(value));
        }
        unsetenv("RISING_SUN_PRESENTATION");

        // The JIT chooses once per process, after the launch settings are installed.
        play::session = &next;
        assert(eagl::directPlay() == (std::string_view(argv[1]) == "direct"));
        play::session = nullptr;
    }
}
