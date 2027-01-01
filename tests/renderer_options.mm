// SPDX-License-Identifier: GPL-3.0-or-later
// Run as a standalone command with its own defaults domain and no game or window.
#include "../apple/Enhanced.mm"
#include "Eagl.hpp"
#include <cassert>

namespace enhanced {
int refreshCount = 0;
void setDisplay(const Session &) { ++refreshCount; }
void pauseFor(Session &, bool) { std::abort(); }
const char *checkpointError(const Session &, int, bool) { std::abort(); }
bool checkpoint(Session &, int, bool) { std::abort(); }
} // namespace enhanced

int main(int argc, char **argv) {
    @autoreleasepool {
        assert(argc == 2);
        int supported = 0;
        for (int code = 0; code < KeyCodes; ++code)
            supported += keyName(code) != nil;
        assert(supported == 61 && !keyName(-1) && !keyName(KeyCodes));
        assert(!keyName(10) && !keyName(57) && [keyName(42) isEqual:@"\\"]);
        assert([keyName(123) isEqual:@"←"] && [keyName(126) isEqual:@"↑"]);
        assert(!displayHelp(-1).length && !displayHelp(Options::DisplayRows).length);
        auto defaults = NSUserDefaults.standardUserDefaults;
        assert(!NSBundle.mainBundle.bundleIdentifier && ![defaults objectForKey:@"EnhancedSettings"]);
        // Launch with no settings in this isolated defaults domain.
        Session fresh;
        configure(fresh);
        assert(fresh.directRenderer && fresh.timing == Timing::Native60 &&
               fresh.presentation == motion::Direct);
        assert(![defaults objectForKey:@"EnhancedSettings"]);
        auto display = [RisingControls new];
        display->session = &fresh;
        display->options.select(Display);
        display->nextDirectRenderer = fresh.directRenderer;
        assert([[display row:Options::GameTiming][1] isEqual:@"Native 60"]);
        assert([[display row:Options::SmoothMotion][1] isEqual:@"Off"]);
        fresh.toggleMotion();
        assert(fresh.presentation == motion::Native && fresh.timing == Timing::Performance);

        // A previously saved setting, even a legacy one, takes precedence.
        for (bool direct : {false, true}) {
            for (auto timing : {Timing::Original, Timing::Enhanced, Timing::Performance, Timing::Native60}) {
                [defaults setObject:@{@"directRenderer" : @(direct), @"timing" : @(int(timing)),
                                      @"presentation" : @(int(motion::Native))} forKey:@"EnhancedSettings"];
                Session saved;
                configure(saved);
                assert(saved.input.rumbleStrength == 50);
                const bool native = timing == Timing::Native60 && direct;
                assert(saved.directRenderer == direct);
                assert(saved.timing == (timing == Timing::Native60 && !direct ? Timing::Performance : timing));
                assert(saved.presentation == (native ? motion::Direct : motion::Native));
            }
        }
        [defaults setObject:@{@"boost" : @NO} forKey:@"EnhancedSettings"];
        Session legacy;
        configure(legacy);
        assert(!legacy.directRenderer && legacy.timing == Timing::Original);
        [defaults removeObjectForKey:@"EnhancedSettings"];
        // Existing motion and mouse settings are independent of the Direct renderer.
        [defaults registerDefaults:@{@"EnhancedSettings" : @{@"native" : @YES, @"presentation" : @3}}];
        Session current;
        configure(current);
        assert(!current.directRenderer && current.timing == Timing::Enhanced &&
               current.input.native && current.presentation == 3);
        auto panel = [RisingControls new];
        panel->session = &current;
        // The label follows the physical control assigned to each action.
        // No attached controller is needed to exercise PlayStation names.
        enhanced::bind(current.input.mapping, A, X);
        enhanced::bind(current.input.bindings, A, mouseCode(4));
        assert(mappedMenuButton(current.input, 4) && !mappedMenuButton(current.input, 0));
        assert([promptName(current.input, A, true, true) isEqual:@"Square"]);
        assert([promptName(current.input, X, true, true) isEqual:@"Cross"]);
        assert([promptName(current.input, Start, true, true) isEqual:@"Options"]);
        assert([promptName(current.input, Unbound, true, true) isEqual:@"Unbound"]);
        assert([promptName(current.input, LeftTrigger, true, true) isEqual:@"L2"]);
        assert([[panel prompt] containsString:@"Mouse 5  Confirm"]);
        current.startMenu = true;
        panel->padActive = true;
        assert([[panel prompt] containsString:@"Menu  Resume"]);
        assert([[panel prompt] containsString:@"West  Confirm"]);
        current.startMenu = false;
        current.single = true;
        assert([[panel prompt] containsString:@"West  Use"]);
        current.promptAction = A;
        assert([[panel prompt] containsString:@"West  ACTION"]);
        panel->padActive = false;
        assert([[panel prompt] containsString:@"Mouse 5  ACTION"]);
        current.input.bindings[A] = Unbound;
        assert([[panel prompt] containsString:@"Unbound  ACTION"]);
        current.promptAction = RightTrigger;
        assert([[panel prompt] containsString:@"Left click  FIRE"]);
        current.input.actions.fire = Z;
        current.input.actions.use = X;
        current.input.actions.reload = Y;
        current.input.actions.cycle = Left;
        assert([[panel prompt] containsString:@"Middle click  FIRE"]);
        current.promptAction = A;
        assert([[panel prompt] containsString:@"R  ACTION"]);
        current.promptAction = Unbound;
        assert([[panel prompt] containsString:@"R  Use    Space  Reload"]);
        assert([[panel row:Left][0] containsString:@"Change weapon"]);
        current.input.actions = {};
        assert([[panel row:Left][0] containsString:@"Melee"]);
        assert([[panel row:X][0] containsString:@"Change weapon"]);
        assert([[panel row:A][0] containsString:@"Use / reload"]);
        assert([[panel row:Z][0] containsString:@"Throw grenade"]);
        current.single = false;
        current.input.mapping = DefaultPad;
        current.input.bindings = DefaultBindings;
        // Benchmark capture never changes the system mouse or cursor.
        current.benchmark = true;
        [panel togglePointer:nil];
        current.input.clicks[0] = true;
        current.startMenu = true;
        [panel updateMenuCapture:true];
        assert(!panel->captured && !current.input.clicks[0] && panel->recapture);
        current.startMenu = false;
        current.single = true;
        [panel updateMenuCapture:true];
        assert(panel->captured && !panel->recapture);
        current.startMenu = true;
        [panel updateMenuCapture:true];
        [panel clear:nil];
        current.startMenu = false;
        [panel updateMenuCapture:true];
        assert(!panel->captured && !panel->recapture);
        current.benchmark = current.single = false;
        assert(!current.input.wheelEnabled && !current.input.holdCrouch);
        panel->options.row = Options::CycleWheel;
        [panel choose];
        panel->options.row = Options::CrouchMode;
        [panel choose];
        Session custom;
        configure(custom);
        assert(custom.input.wheelEnabled && custom.input.holdCrouch);
        assert([[panel row:Options::CycleWheel][1] isEqual:@"On"]);
        assert([[panel row:Options::CrouchMode][1] isEqual:@"Hold"]);
        // Pass a synthetic notch directly to AppKit's production handler.
        // No event is posted, and the benchmark never changes cursor state.
        current.benchmark = current.single = current.onFoot = true;
        CGEventRef wheel = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, 1);
        NSEvent *scroll = [NSEvent eventWithCGEvent:wheel];
        CFRelease(wheel);
        assert(scroll && [panel event:scroll] && !current.input.wheel.pending);
        [panel togglePointer:nil];
        current.startMenu = true;
        assert([panel event:scroll] && !current.input.wheel.pending);
        current.startMenu = false;
        current.onFoot = false;
        assert([panel event:scroll] && !current.input.wheel.pending);
        current.onFoot = true;
        assert(![panel event:scroll] && current.input.wheel.pending);
        assert(current.input.poll(1, true, 10).buttons[X] == 1);
        [panel togglePointer:nil];
        assert(!current.input.poll(1, true, 11).buttons[X]);
        current.benchmark = current.single = current.onFoot = false;
        panel->options.row = Options::CycleWheel;
        [panel choose];
        Session disabled;
        configure(disabled);
        assert(!disabled.input.wheelEnabled && disabled.input.holdCrouch);
        assert(!disabled.input.padHoldCrouch);
        assert(disabled.input.rumbleStrength == 50);
        [panel navigate:121];
        assert(panel->options.row == A);
        [panel navigate:121];
        assert(panel->options.row == Forward);
        [panel navigate:121];
        assert(panel->options.row == Options::Sensitivity);
        panel->options.select(Controller);
        [panel navigate:116]; // Wrap to controller preferences.
        assert(panel->options.row == Options::StickDeadZone);
        panel->options.row = Options::RumbleStrength;
        assert([[panel row:Options::RumbleStrength][0] isEqual:@"Rumble strength"]);
        for (NSString *level in @[ @"50%", @"75%", @"100%" ]) {
            assert([[panel row:Options::RumbleStrength][1] isEqual:level]);
            [panel choose];
        }
        assert([[panel row:Options::RumbleStrength][1] isEqual:@"Off"]);
        panel->options.row = Options::PadCrouchMode;
        assert([[panel row:Options::PadCrouchMode][0] isEqual:@"Crouch behavior"]);
        assert([[panel row:Options::PadCrouchMode][1] isEqual:@"Toggle"]);
        panel->padActive = true;
        current.promptAction = B;
        assert([[panel prompt] containsString:@"East  CROUCH"] && ![[panel prompt] containsString:@"hold"]);
        [panel choose];
        assert([[panel row:Options::PadCrouchMode][1] isEqual:@"Hold"]);
        assert([[panel prompt] containsString:@"East  CROUCH (hold)"]);
        current.promptAction = Unbound;
        Session both;
        configure(both);
        assert(both.input.holdCrouch && both.input.padHoldCrouch);
        assert(both.input.rumbleStrength == 0);
        panel->options.row = Options::PadRestore;
        [panel choose];
        assert(panel->options.confirmation()->action == Confirmation::Reset);
        panel->options.move(-1);
        [panel choose];
        Session reset;
        configure(reset);
        assert(reset.input.holdCrouch && !reset.input.padHoldCrouch);
        assert(reset.input.rumbleStrength == 50);
        assert(!audio::enabled() && !current.headTracking);
        panel->options.select(AudioPage);
        for (int i = 0; i < Options::AudioRows; ++i)
            assert(rowHelp(AudioPage, i).length && [panel row:i].count == 2);
        panel->options.row = Options::HeadTracking;
        [panel choose];
        assert(!current.headTracking);
        panel->options.row = Options::SpatialAudio;
        [panel choose];
        assert(audio::enabled() && [[panel row:Options::SpatialAudio][1] isEqual:@"On"]);
        panel->options.row = Options::HeadTracking;
        [panel choose];
        assert(current.headTracking && !panel->headphones.manager); // no motion request during tests
        Session savedAudio;
        configure(savedAudio);
        assert(savedAudio.headTracking && audio::enabled());
        panel->options.row = Options::SpatialAudio;
        [panel choose];
        assert(!current.headTracking && !audio::enabled());
        Session stereo;
        configure(stereo);
        assert(!stereo.headTracking && !audio::enabled());
        panel->options.select(Display);
        for (NSString *name in @[ @"Render resolution", @"Anti-aliasing", @"Ammo and compass", @"Game timing" ]) {
            assert([[panel row:panel->options.row][0] isEqual:name]);
            [panel navigate:121];
        }
        assert(panel->options.row == Options::Resolution);
        assert(Options::fitWindow(1920, 1080, 2) == 3);
        assert(Options::fitWindow(1920, 900, 0) == 3);
        assert(Options::fitWindow(1280, 800, 1) == 2);
        assert(Options::fitWindow(2400, 1200, 3) == 4);
        assert(Options::fitWindow(640, 448, 2) == 1);
        assert(Options::fitWindow(8000, 6000, 0) == MaxScale);
        assert(Options::fitWindow(NAN, 900, 2) == DefaultScale);
        for (int i = 0; i < Options::DisplayRows; ++i)
            assert(displayHelp(i).length && [panel row:i].count == 2);
        assert([[panel row:Options::PersistentBodies][1] isEqual:@"Off"]);
        panel->options.row = Options::PersistentBodies;
        [panel choose];
        assert(!current.persistentBodies && !panel->nextDirectRenderer);
        assert([[panel row:Options::PersistentBodies][1] isEqual:@"On · Direct only"]);
        panel->options.row = Options::Anisotropy;
        assert([[panel row:Options::Anisotropy][1] isEqual:@"Original"]);
        for (int i = 1; i <= 5; ++i) {
            [panel choose];
            Session restored;
            configure(restored);
            assert(refreshCount == i && restored.anisotropy == i % 5 && current.anisotropy == i % 5);
        }
        assert([[panel row:Options::FitWindow][1] hasPrefix:@"Apply "]);
        // Saved motion mode 3 keeps its behavior under the new name.
        assert([[panel row:Options::SmoothMotion][1] isEqual:@"Adaptive"]);
        panel->options.row = Options::Renderer;
        assert([[panel row:Options::Renderer][1] isEqual:@"Reference"]);
        [panel choose];
        assert([[panel row:Options::Renderer][1] isEqual:@"Direct"]);
        assert([[panel row:Options::PersistentBodies][1] isEqual:@"On"]);
        assert(!current.directRenderer && current.presentation == 3 && current.motionEpoch == 0);
        panel->options.row = Options::SmoothMotion;
        [panel choose]; // A subsequent settings write must keep the pending choice.
        assert([[panel row:Options::SmoothMotion][1] isEqual:@"Off"]);
        Session next, smoke;
        configure(next);
        smoke.testing = true;
        configure(smoke);
        assert(!smoke.persistentBodies && next.persistentBodies);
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
        assert(!reverted.directRenderer && reverted.persistentBodies);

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
        assert(eagl::persistentBodies());
        assert(eagl::directPlay() == (std::string_view(argv[1]) == "direct"));
        play::session = nullptr;
    }
}
