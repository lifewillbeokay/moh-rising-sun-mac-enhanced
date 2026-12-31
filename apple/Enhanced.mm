// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>
#import <CoreMotion/CoreMotion.h>
#import <GameController/GameController.h>
#import <CoreGraphics/CoreGraphics.h>
#import <IOKit/hidsystem/IOLLEvent.h>
#include "Options.hpp"
#include "ControllerHaptics.hpp"
#include "Play.hpp"
#include "SpatialAudio.hpp"
#include "Motion.hpp"
#include "Saves.hpp"
#import <QuartzCore/QuartzCore.h>
#include <chrono>
#include <stdexcept>

using namespace enhanced;
namespace {
double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Keep the saved mode IDs and the four benchmark modes stable. Old user
// preferences carry forward whether they requested interpolated frames.
motion::Mode playerMotion(int mode) {
    return mode == motion::Smooth || mode == motion::Native ? motion::Native : motion::Direct;
}

NSString *displayHelp(int row) {
    switch (row) {
    case Options::Resolution: return @"Higher settings draw a sharper picture and take more graphics power.";
    case Options::FitWindow: return @"Pick a resolution for this window once. Resizing won’t change it.";
    case Options::FullScreen: return @"Fill the screen or go back to a window.";
    case Options::Aspect: return @"Choose the shape of the picture. Wider views show more on each side.";
    case Options::FieldOfView: return @"See more around you. Higher values make distant targets look smaller.";
    case Options::AntiAliasing: return @"Smooth jagged edges on objects. Higher settings can slow down busy scenes.";
    case Options::Anisotropy: return @"Keep roads, floors and walls sharp when you look along them at an angle.";
    case Options::MediaFilter: return @"Bicubic softens blocky pixels in movies and loading screens.";
    case Options::PersistentBodies: return @"Keep fallen enemies visible until the area unloads. Requires Direct and a restart.";
    case Options::DynamicHUD: return @"Hide the ammo counter and compass when you’re not using them.";
    case Options::InputHints: return @"Show reminders for the controls you’re using.";
    case Options::AutoPause: return @"Pause the game when you switch to another app.";
    case Options::ShowFPS: return @"Show how many frames the game and display produce each second.";
    case Options::PerformancePanel: return @"Show game speed, frame times and a count of long frames.";
    case Options::GameTiming: return @"Native 60 runs solo gameplay at up to 60 FPS with Direct. Performance targets 30 FPS.";
    case Options::SmoothMotion: return @"Adaptive adds frames between game updates. Selecting it exits Native 60.";
    case Options::Renderer: return @"Direct draws supported scenes in Metal. Try Reference if graphics look wrong. Restart to apply.";
    default: return @"";
    }
}

NSString *rowHelp(Page page, int row) {
    if (page != AudioPage)
        return displayHelp(row);
    switch (row) {
    case Options::SpatialAudio:
        return @"Use headphones to hear solo game effects around you, above and below. Music and movies stay in stereo.";
    case Options::HeadTracking:
        return @"Turn on Spatial Audio and allow motion access for compatible headphones to keep sounds in place as you turn.";
    default:
        return @"Face the screen and select this to set the direction straight ahead.";
    }
}

// Read motion only after opt-in, on the AppKit timer. Never send Core Motion
// objects into the audio callback. Reconnects acquire a fresh center.
struct Headphones {
    CMHeadphoneMotionManager *manager = nil;
    audio::Tracker tracker;
    double nextCheck = 0;
    enum State { Idle, Waiting, Active, Denied } state = Idle;

    void center() {
        tracker.reset();
        audio::publish({});
    }
    void stop() {
        [manager stopDeviceMotionUpdates];
        manager = nil;
        center();
        state = Idle;
        nextCheck = 0;
    }
    void poll(bool requested, double now) {
        if (!requested) {
            if (state != Idle)
                stop();
            return;
        }
        if (now < nextCheck)
            return;
        auto permission = CMHeadphoneMotionManager.authorizationStatus;
        if (permission == CMAuthorizationStatusDenied || permission == CMAuthorizationStatusRestricted ||
            ![NSBundle.mainBundle objectForInfoDictionaryKey:@"NSMotionUsageDescription"]) {
            stop();
            state = Denied;
            nextCheck = now + 1;
            return;
        }
        if (!manager)
            manager = [CMHeadphoneMotionManager new];
        if (!manager.deviceMotionAvailable) {
            if (manager.deviceMotionActive)
                [manager stopDeviceMotionUpdates];
            center();
            state = Waiting;
            nextCheck = now + .5;
            return;
        }
        if (!manager.deviceMotionActive) {
            center();
            [manager startDeviceMotionUpdates];
            state = Waiting;
            nextCheck = now + .25;
            return;
        }
        CMDeviceMotion *motion = manager.deviceMotion;
        if (motion) {
            auto q = motion.attitude.quaternion;
            tracker.update(simd_quaternion(float(q.x), float(q.y), float(q.z), float(q.w)),
                           motion.timestamp, NSProcessInfo.processInfo.systemUptime);
        } else
            tracker.reset();
        state = tracker.pose.active ? Active : Waiting;
        audio::publish(tracker.pose);
    }
};

NSArray *keyNames() {
    return @[
        @"A",
        @"B",
        @"X",
        @"Y",
        @"Z",
        @"Start",
        @"L",
        @"R",
        @"D-pad ↑",
        @"D-pad ↓",
        @"D-pad ←",
        @"D-pad →",
        @"Move forward",
        @"Move back",
        @"Strafe left",
        @"Strafe right",
        @"Look up",
        @"Look down",
        @"Look left",
        @"Look right"
    ];
}
NSString *actionName(int row, const PlayerButtons &actions) {
    NSString *name = keyNames()[row];
    NSString *action = nil;
    if (row == actions.use)
        action = row == actions.reload ? @"Use / reload" : @"Use";
    else if (row == actions.reload)
        action = @"Reload";
    else if (row == actions.cycle)
        action = @"Change weapon";
    else if (row == actions.grenade)
        action = @"Throw grenade";
    else if (row == actions.melee)
        action = @"Melee";
    else if (row == actions.crouch)
        action = row == B ? @"Crouch / back" : @"Crouch";
    else if (row == actions.jump)
        action = @"Jump";
    else if (row == actions.aim)
        action = @"Aim";
    else if (row == actions.fire)
        action = @"Fire";
    else if (row == Start)
        action = @"Pause";
    return action ? [NSString stringWithFormat:@"%@  ·  %@", action, name] : name;
}

bool sonyLabels(GCExtendedGamepad *gamepad) {
    return [gamepad isKindOfClass:GCDualSenseGamepad.class] ||
           [gamepad isKindOfClass:GCDualShockGamepad.class];
}

NSArray *padNames(bool sony) {
    if (sony)
        return @[ @"Cross", @"Circle", @"Square", @"Triangle", @"R1", @"Options", @"L2", @"R2",
                  @"D-pad ↑", @"D-pad ↓", @"D-pad ←", @"D-pad →", @"L1", @"L3", @"R3" ];
    return @[
        @"South", @"East", @"West", @"North", @"Right bumper", @"Menu", @"Left trigger",
        @"Right trigger", @"D-pad ↑", @"D-pad ↓", @"D-pad ←", @"D-pad →", @"Left bumper",
        @"Left stick click", @"Right stick click"
    ];
}
NSDictionary *keyOptions() {
    return @{
        @0 : @"A",
        @1 : @"S",
        @2 : @"D",
        @3 : @"F",
        @4 : @"H",
        @5 : @"G",
        @6 : @"Z",
        @7 : @"X",
        @8 : @"C",
        @9 : @"V",
        @11 : @"B",
        @12 : @"Q",
        @13 : @"W",
        @14 : @"E",
        @15 : @"R",
        @16 : @"Y",
        @17 : @"T",
        @18 : @"1",
        @19 : @"2",
        @20 : @"3",
        @21 : @"4",
        @22 : @"6",
        @23 : @"5",
        @25 : @"9",
        @26 : @"7",
        @28 : @"8",
        @29 : @"0",
        @31 : @"O",
        @32 : @"U",
        @34 : @"I",
        @35 : @"P",
        @36 : @"Return",
        @37 : @"L",
        @38 : @"J",
        @40 : @"K",
        @45 : @"N",
        @46 : @"M",
        @48 : @"Tab",
        @49 : @"Space",
        @51 : @"Delete",
        @24 : @"=",
        @27 : @"−",
        @30 : @"]",
        @33 : @"[",
        @39 : @"’",
        @41 : @";",
        @42 : @"\\",
        @43 : @",",
        @44 : @"/",
        @47 : @".",
        @50 : @"`",
        @56 : @"Left Shift",
        @60 : @"Right Shift",
        @58 : @"Left Option",
        @61 : @"Right Option",
        @59 : @"Left Control",
        @62 : @"Right Control",
        @123 : @"←",
        @124 : @"→",
        @125 : @"↓",
        @126 : @"↑"
    };
}
// Generic AppKit flags remain set while the opposite key is held. Use
// the device bits when available, including while listening for a binding.
bool modifierDown(int code, NSEventModifierFlags flags) {
    auto pressed = [flags](NSUInteger common, NSUInteger side, NSUInteger other) {
        return (flags & common) && (!(flags & (side | other)) || (flags & side));
    };
    switch (code) {
    case 56:
        return pressed(NSEventModifierFlagShift, NX_DEVICELSHIFTKEYMASK, NX_DEVICERSHIFTKEYMASK);
    case 60:
        return pressed(NSEventModifierFlagShift, NX_DEVICERSHIFTKEYMASK, NX_DEVICELSHIFTKEYMASK);
    case 58:
        return pressed(NSEventModifierFlagOption, NX_DEVICELALTKEYMASK, NX_DEVICERALTKEYMASK);
    case 61:
        return pressed(NSEventModifierFlagOption, NX_DEVICERALTKEYMASK, NX_DEVICELALTKEYMASK);
    case 59:
        return pressed(NSEventModifierFlagControl, NX_DEVICELCTLKEYMASK, NX_DEVICERCTLKEYMASK);
    case 62:
        return pressed(NSEventModifierFlagControl, NX_DEVICERCTLKEYMASK, NX_DEVICELCTLKEYMASK);
    default:
        return false;
    }
}

template <class T> NSArray *encode(const T &values) {
    NSMutableArray *result = [NSMutableArray array];
    for (int n : values)
        [result addObject:@(n)];
    return result;
}
template <class T, class Valid> void decode(T &dest, NSArray *values, Valid valid) {
    if (![values isKindOfClass:NSArray.class] || values.count != dest.size())
        return;
    T map;
    map.fill(Unbound);
    for (size_t i = 0; i < map.size(); ++i) {
        NSNumber *number = values[i];
        if (![number isKindOfClass:NSNumber.class])
            return;
        const int value = number.intValue;
        if ((value != Unbound && !valid(value)) || conflict(map, i, value) != Unbound)
            return;
        map[i] = value;
    }
    dest = map;
}

DesktopBindings readBindings(NSDictionary *prefs) {
    auto key = [](int v) { return keyOptions()[@(v)] != nil; };
    if (prefs[@"bindings"]) {
        auto result = DefaultBindings;
        decode(result, prefs[@"bindings"], [&](int v) { return isMouseCode(v) || key(v); });
        return result;
    }
    auto keys = LegacyKeys;
    auto mouse = LegacyMouse;
    decode(keys, prefs[@"keys"], key);
    decode(mouse, prefs[@"mouse"], [](int v) { return v >= 0 && v < MouseButtons; });
    return migrateBindings(keys, mouse);
}

NSString *inputName(int value) {
    if (isMouseCode(value))
        return @[ @"Left click", @"Right click", @"Middle click", @"Mouse 4", @"Mouse 5" ]
            [value - KeyCodes];
    return keyOptions()[@(value)] ?: @"Unbound";
}

NSString *promptName(const Input &input, int action, bool pad, bool sony) {
    if (action < 0 || action >= Buttons)
        return @"Unbound";
    if (!pad)
        return inputName(input.bindings[action]);
    const int button = input.mapping[action];
    if (button == Unbound)
        return @"Unbound";
    return padNames(sony)[button];
}

// Respect deliberate mouse bindings for menu controls, including on screens
// where pointer selection is unavailable. Never pass the stock Fire or Aim.
bool mappedMenuButton(const Input &input, int button) {
    for (int action : {A, B, Start, Up, Down, Left, Right})
        if (input.bindings[action] == mouseCode(button))
            return true;
    return false;
}

NSMenuItem *item(NSMenu *menu, NSString *name, id target, SEL selector, NSString *shortcut = @"",
                 int tag = 0) {
    auto *entry = [menu addItemWithTitle:name action:selector keyEquivalent:shortcut];
    entry.target = target;
    entry.tag = tag;
    return entry;
}
NSMenu *submenu(NSMenu *menu, NSString *title) {
    auto *child = [[NSMenu alloc] initWithTitle:title];
    item(menu, title, nil, nullptr).submenu = child;
    return child;
}
Pad readPad(GCExtendedGamepad *p) {
    Pad out;
    if (!p)
        return out;
    out.buttons = {p.buttonA.value,
                   p.buttonB.value,
                   p.buttonX.value,
                   p.buttonY.value,
                   p.rightShoulder.value,
                   p.buttonMenu.value,
                   p.leftTrigger.value,
                   p.rightTrigger.value,
                   p.dpad.up.value,
                   p.dpad.down.value,
                   p.dpad.left.value,
                   p.dpad.right.value,
                   p.leftShoulder.value,
                   p.leftThumbstickButton.value,
                   p.rightThumbstickButton.value};
    out.x = p.leftThumbstick.xAxis.value;
    out.y = p.leftThumbstick.yAxis.value;
    out.cx = p.rightThumbstick.xAxis.value;
    out.cy = p.rightThumbstick.yAxis.value;
    return out;
}
} // namespace

@class RisingControls;
@interface RisingLabel : NSTextField
@end
@implementation RisingLabel
- (NSView *)hitTest:(NSPoint)point {
    return nil;
}
@end

@interface RisingOverlay : NSView
@property(weak) RisingControls *owner;
@end

@interface RisingControls : NSObject <NSMenuItemValidation> {
  @public
    Session *session;
    NSWindow *window;
    NSMenuItem *settings, *displaySettings, *fps, *performancePanel, *capture;
    NSString *deviceName;
    rumble::ControllerMotor haptics;
    Headphones headphones;
    GCController *controller;
    RisingOverlay *overlay;
    Options options;
    Pad previous;
    bool optionsHeld, waitingForFocus;
    NSString *saveNotice;
    PadRelease releaseGate;
    NSTimer *timer;
    id monitor;
    bool captured, overlayChecked, enteredMission;
    double started, refreshed, promptUntil, gateHintUntil;
    NSTextField *stats, *hintBar;
    bool padActive, wasPlaying, hadFocus, recapture, wasPaused;
    menu::Screen lastScreen;
    int menuStep;
    double menuAt;
    int testStep;
    unsigned savedTick, rewindTick, writtenTick;
    int requestedScale;
    bool nextDirectRenderer, nextPersistentBodies;
    NSTextField *displayHint;
    int exercise;
}
- (void)start;
- (void)stop;
- (void)drawOptions;
- (void)scroll:(NSEvent *)event;
@end

@implementation RisingOverlay
- (BOOL)isFlipped {
    return YES;
}
- (void)scrollWheel:(NSEvent *)event {
    if (self.owner)
        [self.owner scroll:event];
    else
        [super scrollWheel:event];
}
- (NSView *)hitTest:(NSPoint)point {
    NSView *hit = [super hitTest:point];
    if ([hit isKindOfClass:NSTextField.class]) {
        const NSPoint local = [self convertPoint:point fromView:self.superview];
        for (NSView *view in self.subviews)
            if ([view isKindOfClass:NSButton.class] && NSPointInRect(local, view.frame))
                return view;
    }
    return hit;
}
- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    [self.owner drawOptions];
}
@end

@implementation RisingControls
- (void)save {
    if (session->testing)
        return;
    const auto &in = session->input;
    [NSUserDefaults.standardUserDefaults setObject:@{
        @"spatialAudio" : @(audio::enabled()),
        @"headTracking" : @(session->headTracking),
        @"scale" : @(session->scale.load()),
        @"anisotropy" : @(session->anisotropy.load()),
        @"autoPause" : @(session->autoPause),
        @"timing" : @(int(session->timing.load())),
        @"filterMedia" : @(session->filterMedia.load()),
        @"presentation" : @(session->presentation.load()),
        @"directRenderer" : @(nextDirectRenderer),
        @"persistentBodies" : @(nextPersistentBodies),
        @"lookGain" : @(in.lookGain),
        @"rumbleStrength" : @(in.rumbleStrength),
        @"panel" : @(session->panel),
        @"prompts" : @(session->prompts),
        @"aspect" : @(session->aspect),
        @"samples" : @(session->samples),
        @"fov" : @(session->fov.load()),
        @"dynamic" : @(session->dynamicHUD.load()),
        @"native" : @(in.native),
        @"zoom" : @(in.zoom),
        @"fps" : @(session->showFPS),
        @"invert" : @(in.invert),
        @"sensitivity" : @(in.sensitivity),
        @"weaponWheel" : @(in.wheelEnabled),
        @"holdCrouch" : @(in.holdCrouch),
        @"padHoldCrouch" : @(in.padHoldCrouch),
        @"deadzone" : @(in.deadzone),
        @"bindings" : encode(in.bindings),
        @"pad" : encode(in.mapping)
    }
                                            forKey:@"EnhancedSettings"];
}

- (BOOL)validateMenuItem:(NSMenuItem *)entry {
    return entry != capture || !overlay;
}

- (void)refresh {
    fps.state = session->showFPS;
    performancePanel.state = session->panel;
    capture.title = captured ? @"Release Mouse" : @"Capture Mouse";
    capture.enabled = !overlay;
    if (overlay)
        [self drawOptions];
}

- (int)fittedScale {
    NSView *view = window.contentView;
    if (!view)
        return session->scale.load();
    NSSize size = [view convertRectToBacking:view.bounds].size;
    return Options::fitWindow(size.width, size.height, session->aspect);
}
- (void)applyScale:(int)scale {
    session->scale = scale;
    setDisplay(*session);
    [self refresh];
}
- (void)counter:(id)sender {
    session->showFPS = !session->showFPS;
    setDisplay(*session);
    [self refresh];
    [self save];
}
- (void)togglePerformance:(id)sender {
    session->panel = !session->panel;
    [self refresh];
    [self save];
}

- (void)bindings:(id)sender {
    [self clear:nil];
    saveNotice = nil;
    if (overlay && sender == displaySettings) {
        options.select(Display);
        releaseGate.arm();
        [self refresh];
        return;
    }
    if (overlay) {
        [overlay removeFromSuperview];
        overlay = nil;
        releaseGate.arm();
    } else {
        options.select(sender == displaySettings ? Display : KeyboardMouse);
        overlay = [[RisingOverlay alloc] initWithFrame:window.contentView.bounds];
        overlay.owner = self;
        overlay.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        overlay.wantsLayer = YES;
        overlay.layer.backgroundColor = [NSColor colorWithWhite:0 alpha:0.54].CGColor;
        overlay.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        [window.contentView addSubview:overlay];
    }
    pauseFor(*session, overlay != nil);
    if (!overlay)
        promptUntil = seconds() + 4;
    [self refresh];
}

- (NSString *)slotInfo:(int)slot {
    auto path = session->states / saves::slotName(slot);
    if (!saves::regular(path))
        return @"Empty";
    NSDictionary *attributes = [NSFileManager.defaultManager attributesOfItemAtPath:@(path.c_str())
                                                                              error:nil];
    NSDate *date = attributes.fileModificationDate;
    const auto disc = saves::stateDisc(path);
    if (!date || disc == saves::StateDisc::Invalid)
        return @"Unavailable";
    NSString *time = [NSDateFormatter localizedStringFromDate:date
                                                    dateStyle:NSDateFormatterShortStyle
                                                    timeStyle:NSDateFormatterShortStyle];
    if (disc == saves::StateDisc::Legacy)
        return time;
    return [NSString stringWithFormat:@"Disc %d  ·  %@", int(disc), time];
}

- (NSString *)bindingName:(int)value {
    if (value == Unbound)
        return @"Unbound";
    return options.page == Controller ? padNames(sonyLabels(controller.extendedGamepad))[value]
                                      : inputName(value);
}

- (NSArray *)row:(int)row {
    const auto &in = session->input;
    if (options.page == AudioPage) {
        if (row == Options::SpatialAudio)
            return @[ @"Spatial Audio", audio::failed() ? @"Unavailable" : audio::enabled() ? @"On" : @"Off" ];
        if (row == Options::HeadTracking) {
            NSString *status = !audio::enabled() ? @"Needs Spatial Audio" : !session->headTracking ? @"Off" :
                headphones.state == Headphones::Denied ? @"Access denied" :
                headphones.state == Headphones::Active ? @"On" : @"On · Waiting";
            return @[ @"Head Tracking", status ];
        }
        return @[ @"Recenter", headphones.state == Headphones::Active ? @"Face forward" : @"Inactive" ];
    }
    if (options.page == Saves) {
        NSString *slot = row < 2 ? @"quick state" : [NSString stringWithFormat:@"slot %d", row / 2];
        NSString *shortcut = row == 0 ? @"   ·   F5" : row == 1 ? @"   ·   F8" : @"";
        return @[
            [NSString stringWithFormat:@"%@ %@%@", row % 2 ? @"Load" : @"Save", slot, shortcut],
            [self slotInfo:row / 2]
        ];
    }
    if (options.page == Display) {
        switch (row) {
        case Options::Resolution: {
            const int scale = session->scale;
            return @[ @"Render resolution",
                      [NSString stringWithFormat:@"%d×   ·   %d × %d", scale, scale * 640, scale * 528] ];
        }
        case Options::FitWindow:
            return @[ @"Fit resolution to window", [NSString stringWithFormat:@"Apply %d×", [self fittedScale]] ];
        case Options::FullScreen:
            return @[ @"Full screen", (window.styleMask & NSWindowStyleMaskFullScreen) ? @"On" : @"Off" ];
        case Options::Aspect:
            return @[ @"Game aspect", @[ @"Original 4∶3", @"16∶10", @"16∶9", @"21∶9" ][session->aspect] ];
        case Options::FieldOfView:
            return @[ @"World field of view", [NSString stringWithFormat:@"%d%%", session->fov.load()] ];
        case Options::AntiAliasing:
            return @[ @"Anti-aliasing", session->samples == 1 ? @"Off"
                          : [NSString stringWithFormat:@"%d× MSAA", session->samples] ];
        case Options::Anisotropy:
            return @[ @"Anisotropic filtering", @[ @"Original", @"2×", @"4×", @"8×", @"16×" ][session->anisotropy.load()] ];
        case Options::MediaFilter:
            return @[ @"Movies & loading art", session->filterMedia ? @"Bicubic" : @"Original" ];
        case Options::PersistentBodies:
            return @[ @"Persistent bodies", nextPersistentBodies ?
                      (nextDirectRenderer ? @"On" : @"On · Direct only") : @"Off" ];
        case Options::DynamicHUD:
            return @[ @"Ammo and compass", session->dynamicHUD ? @"Hide when idle" : @"Original" ];
        case Options::InputHints:
            return @[ @"Input hints", session->prompts ? @"On" : @"Off" ];
        case Options::AutoPause:
            return @[ @"Pause on focus loss", session->autoPause ? @"On" : @"Off" ];
        case Options::ShowFPS:
            return @[ @"Show FPS   ·   ⌘F", session->showFPS ? @"On" : @"Off" ];
        case Options::PerformancePanel:
            return @[ @"Performance panel   ·   F9", session->panel ? @"On" : @"Off" ];
        case Options::GameTiming:
            return @[ @"Game timing", @[ @"Original", @"Enhanced", @"Performance",
                                      @"Native 60" ][int(session->timing.load())] ];
        case Options::SmoothMotion:
            return @[ @"Smooth Motion", session->presentation == motion::Native ? @"Adaptive" : @"Off" ];
        case Options::Renderer:
            return @[ @"Renderer", nextDirectRenderer ? @"Direct" : @"Reference" ];
        }
    }
    if (row == options.rows() - 1)
        return @[ @"Restore defaults", @"This tab only" ];
    if (options.crouchRow(row)) {
        const bool hold = options.page == Controller ? in.padHoldCrouch : in.holdCrouch;
        return @[ @"Crouch behavior", hold ? @"Hold" : @"Toggle" ];
    }
    if (row == Options::LookSensitivity && options.page == Controller)
        return @[ @"Look sensitivity", [NSString stringWithFormat:@"%.0f%%", in.lookGain * 100] ];
    if (row == Options::RumbleStrength && options.page == Controller)
        return @[ @"Rumble strength", in.rumbleStrength ?
            [NSString stringWithFormat:@"%d%%", in.rumbleStrength] : @"Off" ];
    if (row == Options::StickDeadZone && options.page == Controller)
        return @[ @"Stick dead zone", [NSString stringWithFormat:@"%.0f%%", in.deadzone * 100] ];
    if (options.page == KeyboardMouse) {
        if (row == Options::Sensitivity)
            return @[
                @"Mouse sensitivity", [NSString stringWithFormat:@"%.0f%%", in.sensitivity * 100]
            ];
        if (row == Options::Aiming)
            return @[ @"Mouse aiming", in.native ? @"Direct" : @"C-stick" ];
        if (row == Options::Zoom)
            return @[
                @"Direct zoom sensitivity", [NSString stringWithFormat:@"%.0f%%", in.zoom * 100]
            ];
        if (row == Options::InvertY)
            return @[ @"Invert mouse Y", in.invert ? @"On" : @"Off" ];
        if (row == Options::CycleWheel)
            return @[ @"Wheel changes weapon", in.wheelEnabled ? @"On" : @"Off" ];
    }
    NSString *action = actionName(row, session->playerButtons());
    const int value = options.page == Controller ? in.mapping[row] : in.bindings[row];
    return @[ action, [self bindingName:value] ];
}

- (void)displayHelpForArea:(NSTrackingArea *)area entered:(bool)entered {
    // Scrolling rebuilds the sheet. Ignore events from the previous rows.
    if (displayHint && area.userInfo[@"hint"] == displayHint)
        displayHint.stringValue = rowHelp(options.page, entered ? [area.userInfo[@"row"] intValue] : options.row);
}
- (void)mouseEntered:(NSEvent *)event {
    [self displayHelpForArea:event.trackingArea entered:true];
}
- (void)mouseExited:(NSEvent *)event {
    [self displayHelpForArea:event.trackingArea entered:false];
}
- (void)drawOptions {
    if (!overlay)
        return;
    for (NSView *child in overlay.subviews.copy)
        [child removeFromSuperview];
    const NSSize size = overlay.bounds.size;
    displayHint = nil;
    const bool display = options.page == Display;
    const bool sound = options.page == AudioPage;
    const bool grouped = sound || options.sections() > 1;
    const int chrome = display || sound ? 170 : 138; // reserve a line for help
    const int visible = grouped ? options.groupedRows(int(size.height) - chrome - 30) :
                                  std::clamp(int((size.height - 218) / 35), 1, 12);
    const CGFloat w = std::max(338., std::min(560., size.width - 36));
    const CGFloat h = grouped ? chrome + options.groupedHeight(options.first, options.first + visible) :
                                183 + visible * 35;
    NSView *sheet =
        [[RisingOverlay alloc] initWithFrame:NSMakeRect(std::round((size.width - w) / 2),
                                                        std::round((size.height - h) / 2), w, h)];
    sheet.wantsLayer = YES;
    sheet.layer.backgroundColor =
        [NSColor colorWithSRGBRed:0.078 green:0.105 blue:0.118 alpha:0.98].CGColor;
    sheet.layer.cornerRadius = 14;
    sheet.layer.borderWidth = 1;
    sheet.layer.borderColor = [NSColor colorWithWhite:1 alpha:0.19].CGColor;
    [overlay addSubview:sheet];

    NSColor *gold = [NSColor colorWithSRGBRed:0.99 green:0.79 blue:0.44 alpha:1];
    NSColor *white = NSColor.whiteColor;
    NSColor *muted = [NSColor colorWithWhite:0.76 alpha:1];
    auto label = ^(NSString *title, CGFloat x, CGFloat y, CGFloat width, CGFloat pt, NSColor *color,
                   NSTextAlignment align) {
        NSTextField *text = [NSTextField labelWithString:title];
        text.frame = NSMakeRect(x, y, width, pt + 6);
        text.font = [NSFont systemFontOfSize:pt weight:NSFontWeightMedium];
        text.textColor = color;
        text.alignment = align;
        text.lineBreakMode = NSLineBreakByTruncatingTail;
        [sheet addSubview:text];
    };
    auto button = ^(NSString *title, int tag, NSRect frame, bool active) {
        NSButton *b = [NSButton buttonWithTitle:@"" target:self action:@selector(activate:)];
        b.tag = tag;
        b.frame = frame;
        b.bordered = NO;
        b.wantsLayer = YES;
        b.layer.cornerRadius = 6;
        b.layer.backgroundColor = active ? [gold colorWithAlphaComponent:0.15].CGColor
                                         : [NSColor colorWithWhite:1 alpha:0.045].CGColor;
        if (active) {
            b.layer.borderWidth = 1;
            b.layer.borderColor = [gold colorWithAlphaComponent:0.8].CGColor;
        }
        b.attributedTitle = [[NSAttributedString alloc]
            initWithString:title
                attributes:@{
                    NSFontAttributeName : [NSFont systemFontOfSize:w < 440 ? 12 : 14
                                                            weight:NSFontWeightSemibold],
                    NSForegroundColorAttributeName : active ? gold : white
                }];
        [sheet addSubview:b];
        return b;
    };
    label(@"Settings", 22, 14, w - 132, 23, white, NSTextAlignmentLeft);
    button(@"Done", -1, NSMakeRect(w - 96, 13, 78, 31), false);
    NSArray *tabs = @[ w < 440 ? @"KB & Mouse" : w < 510 ? @"Keys & Mouse" : @"Keyboard & Mouse",
                       w < 400 ? @"Pad" : @"Controller", @"Display", @"Audio", @"Saves" ];
    const CGFloat tabSpace = w - 36;
    CGFloat tabX = 18;
    for (int i = 0; i < Pages; ++i) {
        constexpr CGFloat regular[] = {.32, .21, .17, .15, .15};
        constexpr CGFloat compact[] = {.31, .14, .21, .17, .17};
        const CGFloat width = tabSpace * (w < 400 ? compact[i] : regular[i]);
        button(tabs[i], -2 - i, NSMakeRect(tabX, 58, width - 3, 32), options.page == i);
        tabX += width;
    }

    const auto mode = options.mode;
    if (mode != Browse) {
        const bool overwrite = mode == ConfirmSave;
        const bool reset = mode == ConfirmReset;
        const bool listen = mode == Listening;
        NSString *heading = reset ? @"Restore this tab’s defaults?" : [self row:options.row][0];
        const CGFloat y = std::max(96., h / 2 - 33);
        NSString *prompt;
        if (options.capturingPad()) {
            if (!controller)
                prompt = @"Connect a controller";
            else if (waitingForFocus)
                prompt = @"Return to the game window";
            else if (releaseGate.waiting())
                prompt = @"Release held buttons";
            else
                prompt = @"Press a controller button";
            label(deviceName, 12, y - 30, w - 24, 13, muted, NSTextAlignmentCenter);
        } else if (listen)
            prompt = @"Press a key or click a mouse button";
        else if (overwrite)
            prompt = @"Replace the state saved in this slot?";
        else if (reset)
            prompt = @"Other tabs will keep their settings.";
        else
            prompt = [NSString stringWithFormat:@"%@ is assigned to %@.",
                                                [self bindingName:options.pending],
                                                actionName(options.occupied, session->playerButtons())];
        label(heading, 12, y, w - 24, 18, white, NSTextAlignmentCenter);
        label(prompt, 12, y + 31, w - 24, 15, gold, NSTextAlignmentCenter);
        if (!listen) {
            const bool empty = options.binding(session->input) == Unbound;
            NSArray *choices = overwrite ? @[ @"Replace", @"Cancel" ]
                               : reset   ? @[ @"Restore", @"Cancel" ]
                               : empty   ? @[ @"Move here", @"Cancel" ]
                                         : @[ @"Swap", @"Replace" ];
            for (int i = 0; i < 2; ++i)
                button(choices[i], 100 + i, NSMakeRect(w / 2 - 145 + 150 * i, y + 68, 140, 36),
                       options.choice == i);
            if (overwrite || reset || empty)
                return; // Cancel is already the second choice.
        }
        if (listen)
            button(@"Clear binding", -11, NSMakeRect(w / 2 - 145, h - 46, 140, 30), false);
        const CGFloat cancelX = listen ? w / 2 + 5 : w / 2 - 70;
        button(@"Cancel   ·   Esc", -10, NSMakeRect(cancelX, h - 46, 140, 30), false);
        return;
    }
    if (!grouped)
        options.scroll(visible);
    const bool combined = options.page == KeyboardMouse;
    if (options.page == Saves) {
        NSString *info = saveNotice ?: (session->canSave ? @"LOCAL STATES"
                                                       : @"SAVE DURING PLAY OR FROM START");
        label(info, 24, 106, w - 48, 12, muted, NSTextAlignmentLeft);
    } else if (display || sound) {
        displayHint = [NSTextField wrappingLabelWithString:rowHelp(options.page, options.row)];
        displayHint.frame = NSMakeRect(22, h - 69, w - 44, 34);
        displayHint.font = [NSFont systemFontOfSize:12];
        displayHint.textColor = white;
        displayHint.alignment = NSTextAlignmentCenter;
        [sheet addSubview:displayHint];
    }
    NSArray<NSString *> *headers = sound ? @[ @"Headphones" ] :
                                   display ? @[ @"Screen", @"Quality", @"Interface", @"Timing" ] :
                                   combined ? @[ @"Buttons", @"Move & look", @"Preferences" ] :
                                              @[ @"Buttons", @"Preferences" ];
    NSString *status = [NSString stringWithFormat:@"%d / %d", options.row + 1, options.rows()];
    if (options.page == Controller)
        status = w < 440 ? (controller.vendorName ?: @"No gamepad")
                         : (deviceName ?: @"No gamepad connected");
    label(status, 131, 20, w - 239, 12, muted, NSTextAlignmentRight);
    CGFloat y = grouped ? 93 : 130;
    for (int i = 0; i < visible && options.first + i < options.rows(); ++i) {
        const int row = options.first + i;
        if (grouped && (!i || row == options.sectionStart(options.sectionFor(row)))) {
            NSString *name = headers[options.sectionFor(row)];
            label(name, 24, y + 2, w - 48, 12, gold, NSTextAlignmentLeft);
            y += Options::HeaderHeight;
        }
        const bool selected = options.row == row;
        NSArray *pair = [self row:row];
        NSButton *b = button(@"", row, NSMakeRect(18, y, w - 36, grouped ? Options::RowHeight - 3 : 32), selected);
        if (display || sound) {
            b.accessibilityHelp = rowHelp(options.page, row);
            [b addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
                options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
                owner:self userInfo:@{ @"hint": displayHint, @"row": @(row) }]];
        }
        b.accessibilityLabel = [pair componentsJoinedByString:@", "];
        const CGFloat mid = w * (combined ? 0.60 : options.page == Controller ? 0.57 : 0.54);
        const CGFloat pt = w < 440 ? 12 : 14;
        const CGFloat top = y + (grouped ? 5 : 7);
        label(pair[0], 31, top, mid - 32, pt, white, NSTextAlignmentLeft);
        label(pair[1], mid, top, w - mid - 31, pt, selected ? gold : muted, NSTextAlignmentRight);
        y += grouped ? Options::RowHeight : 35;
    }
    NSArray *pad = padActive ? padNames(sonyLabels(controller.extendedGamepad)) : nil;
    NSString *footer = [NSString stringWithFormat:@"← →  Tabs     %@  Change", pad ? pad[A] : @"Return"];
    if (options.sections() > 1)
        footer = [footer stringByAppendingFormat:@"     %@  Section", pad ? pad[Y] : @"PgDn"];
    if (options.row < options.bindings() && w > 465)
        footer = [footer stringByAppendingFormat:@"     %@  Clear", pad ? pad[X] : @"Delete"];
    if (combined && options.row == Options::CycleWheel)
        footer = @"Scroll either way for the next weapon while on foot.";
    else if (options.crouchRow(options.row)) {
        const bool hold = combined ? session->input.holdCrouch : session->input.padHoldCrouch;
        footer = hold ? @"Hold to crouch. Release to stand."
                      : @"Press once to crouch and again to stand.";
    } else if (combined && options.row == Options::Zoom)
        footer = @"Zoom sensitivity applies to Direct mouse aiming.";
    else if (display && (nextDirectRenderer != session->directRenderer ||
                         nextPersistentBodies != session->persistentBodies))
        footer = @"Quit and reopen Enhanced to apply pending changes.";
    label(footer, 14, h - 34, w - 28, 12, muted, NSTextAlignmentCenter);
}
- (void)assign:(int)value {
    bool changed;
    {
        std::lock_guard lock(session->mutex);
        changed = options.assign(session->input, value);
    }
    if (changed)
        [self save];
    [self drawOptions];
}

- (void)choose {
    if (options.mode == Listening)
        return;
    if (options.mode == Conflict) {
        if (options.choice && options.binding(session->input) == Unbound)
            options.cancel();
        else {
            [self assign:options.pending];
            return;
        }
    } else if (options.mode == ConfirmReset) {
        if (!options.choice) {
            std::lock_guard lock(session->mutex);
            options.restore(session->input);
        } else
            options.cancel();
        [self save];
        [self refresh];
        return;
    } else if (options.page == Saves) {
        const int slot = options.row / 2;
        const bool load = options.row % 2;
        if (options.mode != ConfirmSave || !options.choice) {
            if (const auto *reason = checkpointError(*session, slot, load)) {
                saveNotice = @(reason);
                options.cancel();
                [self drawOptions];
                return;
            }
        }
        if (!load && options.mode != ConfirmSave &&
            saves::regular(session->states / saves::slotName(slot))) {
            options.mode = ConfirmSave;
            options.choice = 1;
        } else {
            const bool proceed = options.mode != ConfirmSave || !options.choice;
            options.cancel();
            if (proceed && checkpoint(*session, slot, load)) {
                [self bindings:nil];
                return;
            }
            if (proceed)
                NSBeep();
        }
    } else if (options.page == AudioPage) {
        if (options.row == Options::SpatialAudio) {
            audio::enable(!audio::enabled());
            if (!audio::enabled())
                session->headTracking = false;
        } else if (options.row == Options::HeadTracking && audio::enabled())
            session->headTracking = !session->headTracking;
        else if (options.row == Options::Recenter)
            headphones.center();
        [self save];
    } else if (options.page == Display) {
        switch (options.row) {
        case Options::Resolution:
            [self applyScale:session->scale % MaxScale + 1];
            break;
        case Options::FitWindow:
            [self applyScale:[self fittedScale]];
            break;
        case Options::FullScreen:
            [window toggleFullScreen:nil];
            break;
        case Options::Aspect:
            session->aspect = (session->aspect + 1) % 4;
            session->requestedAspect = session->aspect;
            break;
        case Options::FieldOfView:
            session->fov = session->fov >= 130 ? 90 : session->fov + 5;
            break;
        case Options::AntiAliasing:
            session->samples = session->samples == 4 ? 1 : session->samples * 2;
            setDisplay(*session);
            break;
        case Options::Anisotropy:
            session->anisotropy = (session->anisotropy + 1) % 5;
            setDisplay(*session);
            break;
        case Options::MediaFilter:
            session->filterMedia = !session->filterMedia;
            break;
        case Options::PersistentBodies:
            nextPersistentBodies = !nextPersistentBodies;
            break;
        case Options::DynamicHUD:
            session->dynamicHUD = !session->dynamicHUD;
            session->activity = true;
            break;
        case Options::InputHints:
            session->prompts = !session->prompts;
            promptUntil = seconds() + 5;
            break;
        case Options::AutoPause:
            session->autoPause = !session->autoPause;
            break;
        case Options::ShowFPS:
            [self counter:nil];
            return;
        case Options::PerformancePanel:
            [self togglePerformance:nil];
            return;
        case Options::GameTiming:
            session->cycleTiming();
            break;
        case Options::SmoothMotion:
            session->toggleMotion();
            break;
        case Options::Renderer:
            nextDirectRenderer = !nextDirectRenderer;
            break;
        }
        [self save];
    } else if (options.row < options.bindings()) {
        options.mode = Listening;
    } else if (options.row == options.rows() - 1) {
        options.mode = ConfirmReset;
        options.choice = 1;
    } else {
        {
            std::lock_guard lock(session->mutex);
            options.adjust(session->input);
        }
        [self save];
    }
    [self drawOptions];
}

- (void)activate:(NSButton *)button {
    const int tag = (int)button.tag;
    saveNotice = nil;
    if (tag == -1) {
        [self bindings:nil];
        return;
    }
    if (tag == -11 && options.mode == Listening) {
        [self assign:Unbound];
        return;
    }
    if (tag < 0) {
        if (tag == -10)
            options.cancel();
        else
            options.select(static_cast<Page>(-tag - 2));
        [self drawOptions];
        return;
    }
    if (tag >= 100)
        options.choice = tag - 100;
    else
        options.row = tag;
    [self choose];
}

- (void)scroll:(NSEvent *)event {
    if (options.mode != Browse || !event.scrollingDeltaY)
        return;
    if (event.hasPreciseScrollingDeltas && std::abs(event.scrollingDeltaY) < 2)
        return;
    options.row =
        std::clamp(options.row + (event.scrollingDeltaY > 0 ? -1 : 1), 0, options.rows() - 1);
    [self drawOptions];
}

- (void)navigate:(int)code {
    saveNotice = nil;
    if (code == 53) {
        if (options.mode == Browse) {
            [self bindings:nil];
            return;
        }
        options.cancel();
    } else if (options.mode == Listening) {
        if (options.page == KeyboardMouse && keyOptions()[@(code)])
            [self assign:code];
        return;
    } else if (code == 36 || code == 49) {
        [self choose];
        return;
    } else if (code == 51 && options.mode == Browse && options.row < options.bindings()) {
        [self assign:Unbound];
        return;
    } else if ((code == 116 || code == 121) && options.mode == Browse && options.sections() > 1) {
        const int change = code == 116 ? -1 : 1; // Page Up / Page Down
        options.jump((options.section() + options.sections() + change) % options.sections());
    } else if (code == 125 || code == 126) {
        options.move(code == 125 ? 1 : -1);
    } else if (code == 123 || code == 124 || code == 48) {
        const int change = code == 123 ? -1 : 1;
        if (options.mode != Browse)
            options.move(change);
        else
            options.select(static_cast<Page>((options.page + Pages + change) % Pages));
    } else
        return;
    [self drawOptions];
}

- (void)pad:(const Pad &)raw back:(bool)back {
    auto state = raw;
    const bool waiting = releaseGate.waiting();
    releaseGate.filter(state, back, session->input.deadzone);
    if (overlay && options.capturingPad() &&
        (waitingForFocus || waiting != releaseGate.waiting())) {
        waitingForFocus = false;
        [self drawOptions];
    }
    if (back || std::abs(state.x) > 0.2 || std::abs(state.y) > 0.2 || std::abs(state.cx) > 0.2 ||
        std::abs(state.cy) > 0.2 ||
        std::any_of(state.buttons.begin(), state.buttons.end(), [](double v) { return v > 0.2; })) {
        if (!padActive)
            promptUntil = seconds() + 4;
        padActive = true;
    }
    const bool toggle = back && !optionsHeld;
    optionsHeld = back;
    const Pad old = previous;
    previous = state;
    auto rising = [&](int i) { return state.buttons[i] >= 0.5 && old.buttons[i] < 0.5; };
    if (toggle) {
        [self bindings:nil];
        return;
    }
    if (overlay) {
        if (options.capturingPad()) {
            for (int i = 0; i < PadButtons; ++i) {
                if (rising(i)) {
                    [self assign:i];
                    break;
                }
            }
        } else if (rising(B)) {
            [self navigate:53];
        } else if (options.mode != Listening) {
            if (rising(A))
                [self navigate:36];
            else if (rising(Up))
                [self navigate:126];
            else if (rising(Down))
                [self navigate:125];
            else if (rising(Left) || rising(Buttons))
                [self navigate:123];
            else if (rising(Right) || rising(Z))
                [self navigate:124];
            else if (rising(Y))
                [self navigate:121];
            else if (rising(X))
                [self navigate:51];
        }
        return;
    }
    std::lock_guard lock(session->mutex);
    if (!session->stickTest) {
        session->input.physical = state;
        session->input.padTime = controller ? Input::now() : 0;
    }
}
- (void)usePad:(GCController *)pad {
    haptics.disconnect(session->motor);
    controller.extendedGamepad.valueChangedHandler = nil;
    controller = pad;
    padActive = false;
    // Send changes on arrival. The timer remains a fallback for snapshots,
    // reconnects, and drivers that do not deliver a release callback.
    __weak RisingControls *weak = self;
    pad.handlerQueue = dispatch_get_main_queue();
    pad.extendedGamepad.valueChangedHandler = ^(GCExtendedGamepad *source, GCControllerElement *) {
        RisingControls *owner = weak;
        if (!owner || source != owner->controller.extendedGamepad)
            return;
        if (owner->session->benchmark || (owner->window.keyWindow && NSApp.active))
            [owner pad:readPad(source) back:source.buttonOptions.pressed];
    };
    deviceName = pad ? [@"Port 1  ·  " stringByAppendingString:(pad.vendorName ?: @"Gamepad")]
                       : @"Port 1  ·  No gamepad connected";
    previous = {};
    optionsHeld = false;
    releaseGate.arm();
    if (overlay)
        [self drawOptions];
    std::lock_guard lock(session->mutex);
    session->input.disconnectPad();
}
- (void)devices:(NSNotification *)note {
    if (session->benchmark)
        return;
    NSArray *all = GCController.controllers;
    if (controller && [all containsObject:controller])
        return;
    for (GCController *pad in all) {
        if (pad.extendedGamepad) {
            [self usePad:pad];
            return;
        }
    }
    [self usePad:nil];
}

- (void)releasePointer {
    if (!captured)
        return;
    captured = false;
    if (!session->benchmark) {
        CGAssociateMouseAndMouseCursorPosition(true);
        [NSCursor unhide];
    }
    {
        std::lock_guard lock(session->mutex);
        session->input.releaseMouse();
    }
    [self refresh];
}
- (void)togglePointer:(id)sender {
    if (overlay)
        return;
    if (captured) {
        [self releasePointer];
        return;
    }
    if (!session->benchmark) {
        if (!window.keyWindow || !NSApp.active)
            return;
        if (CGAssociateMouseAndMouseCursorPosition(false) != kCGErrorSuccess) {
            NSBeep();
            return;
        }
        [NSCursor hide];
    }
    captured = true;
    [self refresh];
}
- (void)clear:(NSNotification *)note {
    haptics.gate.clear(session->motor, haptics.sink);
    recapture = false;
    [self releasePointer];
    if (note)
        releaseGate.arm();
    if (overlay && note) {
        options.loseFocus();
        waitingForFocus = options.capturingPad();
        [self drawOptions];
    }
    std::lock_guard lock(session->mutex);
    session->input.reset();
    session->menus.cancel();
}
- (NSEvent *)event:(NSEvent *)event {
    if (event.window != window || (!session->benchmark && (!window.keyWindow || !NSApp.active)))
        return event;
    if (session->replay && !session->featureTest)
        return event;
    const auto kind = event.type;
    const bool menuOpen = session->shell || session->startMenu;
    if (kind == NSEventTypeKeyDown || kind == NSEventTypeLeftMouseDown ||
        kind == NSEventTypeRightMouseDown || kind == NSEventTypeOtherMouseDown ||
        ((captured || menuOpen) && kind == NSEventTypeMouseMoved)) {
        if (padActive || !session->single || (kind == NSEventTypeLeftMouseDown && !captured))
            promptUntil = seconds() + 4;
        padActive = false;
    }
    if (kind == NSEventTypeKeyDown || kind == NSEventTypeKeyUp || kind == NSEventTypeFlagsChanged) {
        const int code = event.keyCode;
        const bool modifier = kind == NSEventTypeFlagsChanged;
        const bool down = kind == NSEventTypeKeyDown;
        if (down && (event.modifierFlags & NSEventModifierFlagCommand))
            return event;
        if (!overlay && down && (code == 96 || code == 100 || code == 101)) {
            if (!event.isARepeat) {
                if (code == 101) {
                    [self togglePerformance:nil];
                } else if (!checkpoint(*session, 0, code == 100))
                    NSBeep();
                else if (code == 100)
                    releaseGate.arm();
            }
            return nil;
        }
        if (down && (code == 122 || code == 53)) {
            if (!event.isARepeat) {
                if (code == 53 && captured)
                    [self releasePointer];
                else if (code == 53 && overlay)
                    [self navigate:code];
                else
                    [self bindings:nil];
            }
            return nil;
        }
        if (overlay) {
            if (modifier && options.mode == Listening && options.page == KeyboardMouse &&
                modifierDown(code, event.modifierFlags))
                [self assign:code];
            if (down &&
                (!event.isARepeat || (code >= 123 && code <= 126 && options.mode == Browse)))
                [self navigate:code];
            return nil;
        }
        std::lock_guard lock(session->mutex);
        auto &in = session->input;
        if (down)
            session->menus.cancel();
        if (code >= KeyCodes ||
            std::find(in.bindings.begin(), in.bindings.end(), code) == in.bindings.end())
            return event;
        if (modifier) {
            in.held[code] = modifierDown(code, event.modifierFlags);
        } else if (!event.isARepeat)
            in.held[code] = down;
        return nil;
    }
    if (overlay) {
        if (options.mode == Listening && options.page == KeyboardMouse &&
            (kind == NSEventTypeLeftMouseDown || kind == NSEventTypeRightMouseDown ||
             kind == NSEventTypeOtherMouseDown) &&
            event.buttonNumber >= 0 && event.buttonNumber < MouseButtons) {
            NSView *view = [overlay hitTest:[window.contentView convertPoint:event.locationInWindow
                                                                    fromView:nil]];
            if ([view isKindOfClass:NSButton.class] || !view)
                return event;
            [self assign:mouseCode((int)event.buttonNumber)];
            return nil;
        }
        return event;
    }
    if (menuOpen) {
        const bool down = kind == NSEventTypeLeftMouseDown || kind == NSEventTypeRightMouseDown ||
                          kind == NSEventTypeOtherMouseDown;
        const bool up = kind == NSEventTypeLeftMouseUp || kind == NSEventTypeRightMouseUp ||
                        kind == NSEventTypeOtherMouseUp;
        if (!down && !up && kind != NSEventTypeMouseMoved)
            return event;
        NSView *view = window.contentView;
        const NSPoint p = [view convertPoint:event.locationInWindow fromView:nil];
        if (!up && !NSPointInRect(p, view.bounds))
            return event;
        const auto size = view.bounds.size;
        const auto ratio = play::ratios[session->activeAspect.load()];
        auto local = menu::local({p.x, view.isFlipped ? p.y : size.height - p.y},
                                 size.width, size.height, double(ratio.w) / ratio.h);
        std::lock_guard lock(session->mutex);
        if ((up || down) && event.buttonNumber >= 0 && event.buttonNumber < MouseButtons &&
            mappedMenuButton(session->input, (int)event.buttonNumber)) {
            session->menus.cancel();
            session->input.clicks[event.buttonNumber] = down;
        } else if (!up && kind != NSEventTypeOtherMouseDown) {
            session->menus.point(local, down, kind == NSEventTypeRightMouseDown);
        }
        return nil;
    }
    if (!captured) {
        if (kind != NSEventTypeLeftMouseDown ||
            !NSPointInRect(event.locationInWindow, window.contentView.bounds))
            return event;
        [self togglePointer:nil];
        return nil; // The click used to capture must never fire.
    }
    std::lock_guard lock(session->mutex);
    auto &in = session->input;
    switch (kind) {
    case NSEventTypeScrollWheel:
        if (!in.wheelEnabled || !session->onFoot || !in.actions.unique(in.actions.cycle) ||
            (event.modifierFlags & NSEventModifierFlagCommand))
            return event;
        if (in.wheel.scroll(event.scrollingDeltaX, event.scrollingDeltaY, event.hasPreciseScrollingDeltas,
                            event.phase & NSEventPhaseBegan, event.momentumPhase != NSEventPhaseNone,
                            event.timestamp))
            padActive = false;
        break;
    case NSEventTypeLeftMouseDown:
    case NSEventTypeLeftMouseUp:
    case NSEventTypeRightMouseDown:
    case NSEventTypeRightMouseUp:
    case NSEventTypeOtherMouseDown:
    case NSEventTypeOtherMouseUp:
        if (event.buttonNumber < 0 || event.buttonNumber >= MouseButtons)
            return event;
        in.clicks[event.buttonNumber] = kind == NSEventTypeLeftMouseDown ||
                                        kind == NSEventTypeRightMouseDown ||
                                        kind == NSEventTypeOtherMouseDown;
        break;
    case NSEventTypeMouseMoved:
    case NSEventTypeLeftMouseDragged:
    case NSEventTypeRightMouseDragged:
    case NSEventTypeOtherMouseDragged:
        in.motion(event.deltaX, event.deltaY);
        break;
    default:
        return event;
    }
    return nil;
}

// Disposable benchmark only. These events stay inside this window. No
// hardware input, accessibility permissions or system cursor changes.
- (void)key:(int)code down:(bool)down {
    NSEvent *event = [NSEvent keyEventWithType:down ? NSEventTypeKeyDown : NSEventTypeKeyUp
                                      location:NSZeroPoint
                                 modifierFlags:0
                                     timestamp:seconds()
                                  windowNumber:window.windowNumber
                                       context:nil
                                    characters:@""
                   charactersIgnoringModifiers:@""
                                     isARepeat:NO
                                       keyCode:code];
    [NSApp sendEvent:event];
}
- (void)mouse:(NSEventType)kind {
    NSEvent *event = [NSEvent mouseEventWithType:kind
                                        location:NSMakePoint(50, 50)
                                   modifierFlags:0
                                       timestamp:seconds()
                                    windowNumber:window.windowNumber
                                         context:nil
                                     eventNumber:1
                                      clickCount:1
                                        pressure:1];
    if (kind == NSEventTypeMouseMoved || kind == NSEventTypeRightMouseDown ||
        kind == NSEventTypeRightMouseUp) {
        CGEventRef data = event.CGEvent;
        if (kind == NSEventTypeMouseMoved)
            CGEventSetIntegerValueField(data, kCGMouseEventDeltaX, 7);
        else
            // AppKit's synthetic right-click events also default to button 0.
            CGEventSetIntegerValueField(data, kCGMouseEventButtonNumber, 1);
        event = [NSEvent eventWithCGEvent:data];
    }
    // A synthetic mouse-down sent to NSApplication can start a nested
    // window tracking loop. Use the same local event handler directly.
    [self event:event];
}
- (void)checkOverlay {
    // Exercise the same AppKit view and handlers in a disposable session.
    // Complete all checks before any scripted front-end input.
    auto perform = [](NSMenuItem *entry) {
        [entry.menu performActionForItemAtIndex:[entry.menu indexOfItem:entry]];
    };
    bool ok = window && !window.releasedWhenClosed &&
              settings.menu == [NSApp.mainMenu itemAtIndex:0].submenu &&
              [settings.keyEquivalent isEqualToString:@","] &&
              [displaySettings.menu.title isEqualToString:@"View"] &&
              fps.menu == displaySettings.menu && performancePanel.menu == fps.menu &&
              capture.menu == fps.menu && [capture.keyEquivalent isEqualToString:@"l"] &&
              ![NSApp.mainMenu itemWithTitle:@"Controls"] && ![NSApp.mainMenu itemWithTitle:@"Display"];
    perform(capture);
    ok &= captured && [capture.title isEqualToString:@"Release Mouse"];
    perform(capture);
    ok &= !captured;
    const bool originalPanel = session->panel;
    perform(performancePanel);
    ok &= session->panel != originalPanel && performancePanel.state == session->panel;
    [self key:101 down:true];
    ok &= session->panel == originalPanel && performancePanel.state == session->panel;
    auto hasHeader = ^bool(NSString *name) {
        for (NSView *view in overlay.subviews.firstObject.subviews)
            if ([view isKindOfClass:NSTextField.class] && [((NSTextField *)view).stringValue isEqual:name])
                return true;
        return false;
    };
    perform(settings);
    ok &= overlay && options.page == KeyboardMouse && hasHeader(@"Buttons") && ![self validateMenuItem:capture];
    perform(displaySettings);
    ok &= overlay && options.page == Display && hasHeader(@"Screen");
    // Exercise a real row's tracking area without moving the mouse.
    NSView *fit = [overlay viewWithTag:Options::FitWindow];
    NSTrackingArea *hover = nil;
    for (NSTrackingArea *area in fit.trackingAreas)
        if (area.owner == self)
            hover = area;
    [self displayHelpForArea:hover entered:true];
    ok &= hover && [displayHint.stringValue isEqual:displayHelp(Options::FitWindow)];
    [self displayHelpForArea:hover entered:false];
    ok &= options.row == 0 && [displayHint.stringValue isEqual:displayHelp(options.row)];
    perform(settings);
    ok &= !overlay;
    perform(displaySettings);
    [self displayHelpForArea:hover entered:true];
    ok &= overlay && options.page == Display && options.row == 0 &&
          [displayHint.stringValue isEqual:displayHelp(options.row)];
    [self key:124 down:true];
    ok &= options.page == AudioPage && hasHeader(@"Headphones") &&
          [displayHint.stringValue isEqual:rowHelp(AudioPage, Options::SpatialAudio)];
    [self key:124 down:true];
    ok &= options.page == Saves;
    perform(settings);
    ok &= !overlay;
    std::fprintf(stderr, "[enhanced] menus=%d\n", ok);

    [self key:122 down:true];
    ok &= overlay && overlay.window == window && overlay.subviews.count && !captured;
    auto captureSheet = ^(NSString *file) {
        NSView *sheet = overlay.subviews.firstObject;
        NSBitmapImageRep *image = [sheet bitmapImageRepForCachingDisplayInRect:sheet.bounds];
        [sheet cacheDisplayInRect:sheet.bounds toBitmapImageRep:image];
        if (const char *root = std::getenv("RISING_SUN_TEST_DIR")) {
            NSString *path = [@(root) stringByAppendingPathComponent:file];
            [[image representationUsingType:NSBitmapImageFileTypePNG
                                 properties:@{}] writeToFile:path atomically:YES];
        }
    };
    if (ok) {
        captureSheet(@"settings.png");
        ok &= options.page == KeyboardMouse;
        ok &= readBindings(@{@"keys" : encode(LegacyKeys), @"mouse" : encode(LegacyMouse)}) ==
              DefaultBindings;
        [self key:36 down:true];
        [self key:DefaultBindings[B] down:true];
        ok &= options.mode == Conflict && options.occupied == B;
        [self key:53 down:true];
        [self key:36 down:true];
        [self mouse:NSEventTypeLeftMouseDown];
        ok &= options.mode == Conflict && options.occupied == RightTrigger;
        [self key:53 down:true];

        // The same Fire row must accept either device, including after a clear.
        for (int i = 0; i < RightTrigger; ++i)
            [self key:125 down:true];
        NSButton *fire = (NSButton *)[overlay viewWithTag:RightTrigger];
        ok &= [fire isKindOfClass:NSButton.class];
        [fire performClick:nil];
        [self key:17 down:true]; // T
        ok &= options.mode == Browse && options.binding(session->input) == 17;
        ok &= readBindings(@{@"bindings" : encode(session->input.bindings)}) ==
              session->input.bindings;
        [self key:51 down:true];
        ok &= options.binding(session->input) == Unbound;
        [self key:36 down:true];
        [self mouse:NSEventTypeLeftMouseDown];
        ok &= options.mode == Browse && session->input.bindings == DefaultBindings;

        [self key:121 down:true];
        ok &= options.row == Forward && hasHeader(@"Move & look");
        [self key:121 down:true];
        ok &= options.row == Options::Sensitivity && hasHeader(@"Preferences") && session->input.sensitivity == 1;
        [self choose];
        ok &= session->input.sensitivity == 1.25;
        options.row = Options::InvertY;
        [self choose];
        ok &= session->input.invert;
        options.row = Options::CycleWheel;
        [self choose];
        options.row = Options::CrouchMode;
        [self choose];
        ok &= session->input.wheelEnabled && session->input.holdCrouch;
        ok &= [[self row:X][0] containsString:@"Change weapon"] &&
              [[self row:A][0] containsString:@"Use / reload"] &&
              [[self row:Z][0] containsString:@"Throw grenade"] &&
              [[self row:Left][0] containsString:@"Melee"];
        options.row = Options::Restore;
        [self choose];
        options.choice = 0;
        [self choose];
        ok &= !session->input.wheelEnabled && !session->input.holdCrouch;
        ok &= !session->input.invert && session->input.sensitivity == 1.0;
        // The menu test closed Settings above, arming held-button
        // suppression. Supply the idle poll before pressing Right.
        [self pad:Pad{} back:false];
        Pad state;
        state.buttons[Right] = 1;
        [self pad:state back:false];
        captureSheet(@"controller.png");
        ok &= options.page == Controller && hasHeader(@"Buttons") && session->input.physical.buttons[Right] == 0;
        [self pad:Pad{} back:false];
        [self choose];
        for (NSString *name in @[NSWindowDidResignKeyNotification,
                                  NSApplicationDidResignActiveNotification])
            [self clear:[NSNotification notificationWithName:name object:window]];
        Pad west;
        west.buttons[X] = 1;
        [self pad:west back:false];
        ok &= options.capturingPad() && session->input.mapping == DefaultPad;
        [self pad:Pad{} back:false];
        [self pad:west back:false];
        ok &= options.mode == Conflict && options.pending == X;
        [self pad:Pad{} back:false];
        [self choose];
        ok &= session->input.mapping[A] == X && session->input.mapping[X] == A;
        ok &= [promptName(session->input, A, true, true) isEqual:@"Square"] &&
              [promptName(session->input, A, true, false) isEqual:@"West"] &&
              [promptName(session->input, A, false, false) isEqual:@"E"] &&
              [promptName(session->input, RightTrigger, false, false) isEqual:@"Left click"];
        [self pad:west back:false]; // West clears when browsing, binds when listening.
        ok &= session->input.mapping[A] == Unbound;
        [self pad:Pad{} back:false];
        Pad north;
        north.buttons[Y] = 1;
        [self pad:north back:false];
        [self pad:Pad{} back:false];
        ok &= options.row == Options::StickDeadZone && hasHeader(@"Preferences");
        [self choose];
        ok &= session->input.deadzone == 0.20 && deviceName.length > 0;
        options.row = Options::LookSensitivity;
        [self choose];
        ok &= session->input.lookGain == 1.25;
        options.row = Options::PadCrouchMode;
        [self choose];
        ok &= session->input.padHoldCrouch && !session->input.holdCrouch;
        options.row = Options::RumbleStrength;
        [self choose];
        ok &= session->input.rumbleStrength == 75;
        options.row = Options::PadRestore;
        [self choose];
        options.choice = 0;
        [self choose];
        ok &= !session->input.padHoldCrouch && session->input.mapping == DefaultPad &&
              session->input.lookGain == 1 && session->input.rumbleStrength == 50 &&
              session->input.deadzone == Input{}.deadzone;
        options.select(Display);
        const int original = session->presentation;
        options.row = Options::GameTiming;
        [self choose];
        ok &= session->timing == Timing::Performance;
        [self choose];
        if (session->directRenderer) {
            ok &= session->timing == Timing::Native60 && session->presentation == motion::Direct;
            [self choose];
        }
        ok &= session->timing == Timing::Original;
        [self choose];
        ok &= session->timing == Timing::Enhanced;
        options.row = Options::MediaFilter;
        const bool before = session->filterMedia;
        [self choose];
        ok &= session->filterMedia != before;
        [self choose];
        ok &= session->filterMedia == before;
        options.row = Options::SmoothMotion;
        const auto start = playerMotion(original);
        session->presentation = start;
        [self choose];
        ok &= session->presentation == (start == motion::Native ? motion::Direct : motion::Native);
        [self choose];
        ok &= session->presentation == start;
        session->presentation = original; // Preserve benchmark-only overrides.
        options.move(1);
        const auto epoch = session->motionEpoch.load();
        const bool active = session->directRenderer;
        [self choose];
        ok &= options.row == Options::Renderer && nextDirectRenderer != active &&
              session->directRenderer == active && session->presentation == original &&
              session->motionEpoch == epoch;
        [self choose];
        ok &= nextDirectRenderer == active;
        [self pad:state back:true];
        [self pad:Pad {} back:false];
        ok &= !overlay && !captured && session->input.bindings == DefaultBindings;
    }
    std::fprintf(stderr, "[enhanced] overlay=%d\n", ok);
}
- (void)exercise:(double)elapsed {
    if (!overlayChecked && elapsed >= 2) {
        overlayChecked = true;
        [self checkOverlay];
    }
    // Exercise the overlay's resolution setter and View's FPS action before play.
    if (exercise == 0 && elapsed >= 13) {
        exercise++;
        [self applyScale:session->scale == 1 ? 2 : 1];
        [fps.menu performActionForItemAtIndex:[fps.menu indexOfItem:fps]];
    } else if (exercise == 1 && elapsed >= 20) {
        exercise++;
        [self applyScale:requestedScale];
        [fps.menu performActionForItemAtIndex:[fps.menu indexOfItem:fps]];
    }
    const unsigned frame = session->logical;
    auto *p = controller.extendedGamepad;
    const int second = (int)elapsed;
    enteredMission |= frame != 0;
    const bool confirm = !enteredMission && (!menuStep || menuStep == 5) && elapsed >= 4 &&
                         elapsed < 100 && elapsed - second < 0.22;
    const bool keyboard = confirm && second % 2 == 0;
    if (session->input.held[14] != keyboard)
        [self key:14 down:keyboard];
    [p.buttonA setValue:confirm && !keyboard];
    const bool walk = frame >= 270 && frame < 355;
    if (session->input.held[13] != walk)
        [self key:13 down:walk];
    if (frame >= 400 && frame < 430) {
        if (!captured)
            [self mouse:NSEventTypeLeftMouseDown];
        if (!session->input.clicks[0])
            [self mouse:NSEventTypeLeftMouseDown];
    } else if (session->input.clicks[0])
        [self mouse:NSEventTypeLeftMouseUp];
    if (frame >= 450 && (frame - 450) % 480 < 150) {
        if (!captured)
            [self mouse:NSEventTypeLeftMouseDown];
        [self mouse:NSEventTypeMouseMoved];
    } else if (captured && frame > 450)
        [self key:53 down:true];
    [p.leftThumbstick setValueForXAxis:frame >= 370 && frame < 389 ? -0.75 : 0 yAxis:0];
    [p.rightThumbstick setValueForXAxis:frame >= 690 && (frame - 690) % 480 < 150 ? -0.8 : 0
                                  yAxis:0];
    [p.leftTrigger setValue:frame >= 610 && frame < 650 ? 0.65 : 0];
}
- (NSTextField *)makeLabel {
    auto *label = [[RisingLabel alloc] initWithFrame:NSZeroRect];
    label.editable = NO;
    label.selectable = NO;
    label.bordered = NO;
    label.backgroundColor = [NSColor colorWithWhite:0.035 alpha:0.82];
    label.drawsBackground = YES;
    label.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightMedium];
    label.textColor = NSColor.whiteColor;
    label.alignment = NSTextAlignmentCenter;
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    label.wantsLayer = YES;
    label.layer.cornerRadius = 6;
    label.layer.masksToBounds = YES;
    label.hidden = YES;
    [window.contentView addSubview:label];
    return label;
}
- (NSString *)prompt {
    const bool sony = sonyLabels(controller.extendedGamepad);
    auto key = [&](int action) { return promptName(session->input, action, padActive, sony); };
    const PlayerButtons buttons = session->playerButtons();
    const auto &input = session->input;
    const bool hold = buttons.unique(buttons.crouch) &&
                      (padActive ? input.padHoldCrouch && input.mapping[buttons.crouch] != Unbound
                                 : input.holdCrouch && input.bindings[buttons.crouch] != Unbound);
    const int action = session->promptAction;
    if (action != Unbound) {
        NSString *name = action == A ? @"ACTION" : action == B ? @"CROUCH" : action == Y ? @"JUMP"
            : action == LeftTrigger ? @"AIM" : @"FIRE";
        if (action == B && hold)
            name = @"CROUCH (hold)";
        const int mapped = action == A ? buttons.use : action == B ? buttons.crouch
            : action == Y ? buttons.jump : action == LeftTrigger ? buttons.aim : buttons.fire;
        return [NSString stringWithFormat:@"  %@  %@  ", key(mapped), name];
    }
    if (session->startMenu)
        return [NSString stringWithFormat:@"  %@  Resume     %@  %@  Change tab     %@  Confirm     %@  Back  ",
                                          key(Start), key(Left), key(Right), key(A), key(B)];
    if (session->single) {
        NSString *use = buttons.use == buttons.reload ? @"Use / reload" :
                        [NSString stringWithFormat:@"Use    %@  Reload", key(buttons.reload)];
        return [NSString
            stringWithFormat:@"  %@  %@    %@  Change weapon    %@  %@    %@  Jump    %@  Aim    %@  Fire  ",
                             key(buttons.use), use, key(buttons.cycle), key(buttons.crouch),
                             hold ? @"Crouch (hold)" : @"Crouch", key(buttons.jump),
                             key(buttons.aim), key(buttons.fire)];
    }
    return [NSString stringWithFormat:@"  %@  Start     %@  Confirm     %@  Back     F1  Settings  ",
                                      key(Start), key(A), key(B)];
}
- (void)refreshLabels:(double)now {
    if (now - refreshed < 0.2)
        return;
    refreshed = now;
    const auto size = window.contentView.bounds.size;
    if (session->shell || session->startMenu) {
        std::lock_guard lock(session->mutex);
        if (lastScreen != session->menus.page.screen) {
            lastScreen = session->menus.page.screen;
            promptUntil = now + 5;
        }
    }
    if (session->single && !session->onFoot)
        promptUntil = now;
    if (wasPlaying != session->onFoot) {
        wasPlaying = session->onFoot;
        promptUntil = now + 5;
    }
    stats.hidden = overlay || !session->panel;
    if (!stats.hidden) {
        const auto fitted = session->fittedWidth.load();
        stats.stringValue =
            [NSString stringWithFormat:@"  %.1f game FPS   ·   %d%% speed   ·   %upx%@   ·   %d× AA  \n  "
                                       @"Frame %.1f ms   ·   CPU %.1f ms   ·   ≥50 ms  %u  ",
                                       session->fpsTenths.load() / 10., session->speed.load(),
                                       fitted ? fitted : session->width.load(), fitted ? @"*" : @"",
                                       session->activeSamples.load(),
                                       session->frameTenths.load() / 10.,
                                       session->cpuTenths.load() / 10., session->hitches.load()];
        stats.frame = NSMakeRect(14, window.contentView.isFlipped ? 14 : size.height - 56,
                                 std::min(400., size.width - 28), 42);
    }
    if (session->gateHint.exchange(false))
        gateHintUntil = now + 3;
    if (!session->single || !session->onFoot || !session->prompts)
        gateHintUntil = 0;
    const bool gateHint = now < gateHintUntil;
    hintBar.hidden = overlay || !session->prompts || (!gateHint && session->promptAction == Unbound &&
                     (now > promptUntil || (session->single && !session->onFoot)));
    if (!hintBar.hidden) {
        hintBar.stringValue = gateHint ? @"  Clear the town square from the rooftop.  " : [self prompt];
        const auto width = std::min(size.width - 32, hintBar.intrinsicContentSize.width + 12);
        hintBar.frame = NSMakeRect(std::round((size.width - width) / 2),
                                   window.contentView.isFlipped ? size.height - 40 : 18, width, 22);
    }
}
// Replay only on the disposable smoke card. Use the real hotkeys and Settings
// actions, and require logical time to rewind before testing the next state.
- (void)exerciseFeatures:(double)t {
    const auto n = session->logical.load();
    if ((!n && testStep < 12) || t < 14)
        return;
    switch (testStep) {
    case 0: {
        // Simulate loss of focus with the trigger and Back still held. Both
        // must be released before re-entering play or opening settings.
        Pad held;
        held.buttons[RightTrigger] = 1;
        [self clear:[NSNotification notificationWithName:NSWindowDidResignKeyNotification
                                                  object:window]];
        [self pad:held back:true];
        bool safe = !overlay && !session->input.physical.buttons[RightTrigger];
        [self pad:Pad {} back:false];
        [self pad:held back:false];
        safe &= session->input.physical.buttons[RightTrigger] == 1;
        [self pad:Pad {} back:false];
        const auto rightShift = NSEventModifierFlagShift | NX_DEVICERSHIFTKEYMASK;
        safe &= modifierDown(60, rightShift) && !modifierDown(56, rightShift) &&
                !modifierDown(58, rightShift);
        std::fprintf(stderr, "[options] focus_guard=%d\n", safe);

        // Drive the change callback and check its effect in this same
        // AppKit turn, before the polling timer can copy a snapshot.
        auto *pad = controller.extendedGamepad;
        [pad.buttonY setValue:1];
        pad.valueChangedHandler(pad, pad.buttonY);
        std::fprintf(stderr, "[options] callback=%d\n", session->input.physical.buttons[Y] > 0.5);
        [pad.buttonY setValue:0];
        pad.valueChangedHandler(pad, pad.buttonY);
        [self key:101 down:true];
        [self togglePointer:nil];
        [self mouse:NSEventTypeMouseMoved];
        ++testStep;
        break;
    }
    case 1:
        if (t < 15)
            return;
        std::fprintf(stderr, "[options] panel=%d prompts=%d\n",
                     !stats.hidden && stats.stringValue.length > 0,
                     !hintBar.hidden && ([hintBar.stringValue containsString:@"E  Use"] ||
                                         [hintBar.stringValue containsString:@"E  ACTION"]));
        [self mouse:NSEventTypeRightMouseDown];
        ++testStep;
        break;
    case 2:
        if (t < 16)
            return;
        [self mouse:NSEventTypeMouseMoved];
        ++testStep;
        break;
    case 3:
        if (t < 17)
            return;
        [self mouse:NSEventTypeRightMouseUp];
        [self key:96 down:true];
        savedTick = n;
        ++testStep;
        break;
    case 4:
        if (!saves::regular(session->states / saves::slotName(0)))
            return;
        if (!writtenTick)
            writtenTick = n;
        if (n < writtenTick + 42)
            return;
        [self key:100 down:true];
        ++testStep;
        break;
    case 5:
        if (!rewindTick) {
            if (n < savedTick || n > writtenTick + 8)
                return;
            std::fprintf(stderr, "[options] quick_rewind=1\n");
            rewindTick = n;
            writtenTick = 0;
        }
        // Let the renderer re-enter gameplay after restoring. Opening
        // Settings immediately would only test the two warmup frames.
        if (n < rewindTick + 12)
            return;
        [self key:122 down:true];
        [self key:123 down:true];
        savedTick = session->logical;
        ++testStep;
        break;
    case 6:
        if (t < 20)
            return;
        std::fprintf(stderr, "[options] paused=%d\n",
                     session->pause.owned && n == savedTick && options.page == Saves);
        [self key:125 down:true];
        [self key:125 down:true];
        [self key:36 down:true];
        ++testStep;
        break;
    case 7:
        if (!saves::regular(session->states / saves::slotName(1)))
            return;
        if (!writtenTick)
            writtenTick = n;
        if (n < writtenTick + 40)
            return;
        [self key:122 down:true];
        [self key:123 down:true];
        for (int i = 0; i < 3; ++i)
            [self key:125 down:true];
        [self key:36 down:true];
        ++testStep;
        break;
    case 8:
        if (n < savedTick || n > writtenTick + 8)
            return;
        std::fprintf(stderr, "[options] slot_rewind=1 resumed=%d\n",
                     !session->pause.owned && !overlay);
        ++testStep;
        break;
    case 9:
        if (t < 23)
            return;
        session->requestedAspect = 1;
        ++testStep;
        break;
    case 10:
        if (t < 26.5)
            return;
        session->requestedAspect = 3;
        ++testStep;
        break;
    case 11:
        if (t < 29.5)
            return;
        // Leave room for Metal to build its new sample-count pipelines.
        session->requestedAspect = 2;
        session->samples = 4;
        setDisplay(*session);
        ++testStep;
        break;
    case 12:
        if (t < 32)
            return;
        [controller.extendedGamepad.buttonMenu setValue:1];
        ++testStep;
        break;
    case 13:
        if (t < 32.4)
            return;
        [controller.extendedGamepad.buttonMenu setValue:0];
        ++testStep;
        break;
    case 14:
        if (t < 34.5 || n || !session->canSave)
            return;
        [self key:122 down:true];
        [self key:123 down:true];
        options.row = 4; // Empty slot 2, while Start is still up.
        [self choose];
        if (!overlay)
            ++testStep;
        break;
    case 15:
        if (t < 35.5 || !saves::regular(session->states / saves::slotName(2)))
            return;
        [self key:DefaultBindings[Start] down:true];
        ++testStep;
        break;
    case 16:
        if (t < 36)
            return;
        [self key:DefaultBindings[Start] down:false];
        ++testStep;
        break;
    case 17:
        if (!n || t < 36.5)
            return;
        [self key:122 down:true];
        [self key:123 down:true];
        options.row = 5;
        [self choose];
        if (!overlay)
            ++testStep;
        break;
    case 18:
        if (n || !session->canSave || t < 37)
            return;
        [controller.extendedGamepad.buttonMenu setValue:1];
        ++testStep;
        break;
    case 19:
        if (t < 37.5)
            return;
        [controller.extendedGamepad.buttonMenu setValue:0];
        ++testStep;
        break;
    case 20:
        if (!n)
            return;
        std::fprintf(stderr, "[options] start_restore=1\n");
        ++testStep;
        break;
    }
}
// The disposable fresh boot test yields its normal confirm loop while the
// pointer selects single player. The Start replay visits Notes and returns
// to Objectives before continuing its existing pause/save sequence.
- (void)exerciseMenu:(double)now {
    const bool pause = session->featureTest;
    if (menuStep == 5 || (pause && (testStep != 14 || overlay)))
        return;
    menu::Page page;
    {
        std::lock_guard lock(session->mutex);
        page = session->menus.page;
    }
    auto send = [&](NSEventType kind, double x, double y) {
        const auto size = window.contentView.bounds.size;
        const auto ratio = play::ratios[session->activeAspect.load()];
        const double scale = std::min(size.width * ratio.h / ratio.w, size.height) / 480;
        NSPoint point = NSMakePoint(size.width / 2 + x * scale, size.height / 2 - y * scale);
        [self event:[NSEvent mouseEventWithType:kind location:point modifierFlags:0 timestamp:now
                      windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1]];
    };
    if (!menuStep && page.screen == (pause ? menu::Objectives : menu::Mode)) {
        menuStep = 1;
        menuAt = now;
    } else if (menuStep == 1 && now - menuAt > 0.35) {
        send(NSEventTypeMouseMoved, pause ? -80 : 0, pause ? -149 : -26);
        menuStep = 2;
    } else if (menuStep == 2 && (pause ? page.screen == menu::Notes
                                        : page.screen == menu::Mode && page.selected == 1)) {
        send(NSEventTypeLeftMouseDown, pause ? -220 : 0, pause ? -149 : -76);
        send(NSEventTypeLeftMouseUp, pause ? -220 : 0, pause ? -149 : -76);
        menuStep = 3;
    } else if (!pause && menuStep == 3 && page.screen == menu::Mode && page.selected == 0) {
        menuStep = 4;
    } else if (pause ? menuStep == 3 && page.screen == menu::Objectives
                     : menuStep == 4 && page.screen != menu::Mode) {
        std::fprintf(stderr, "[pointer] verified=%s\n", pause ? "pause" : "front");
        menuStep = 5;
    }
}

- (void)updateMenuCapture:(bool)focus {
    const bool paused = session->startMenu;
    if (paused != wasPaused) {
        wasPaused = paused;
        promptUntil = seconds() + 4;
    }
    if ((paused || session->shell) && captured) {
        recapture = paused;
        [self releasePointer];
    } else if (recapture && !paused && (session->single || session->shell)) {
        recapture = false;
        if (!captured && !overlay && session->single && !session->shell && focus)
            [self togglePointer:nil];
    }
}

- (void)tick:(NSTimer *)sender {
    const double now = seconds();
    const auto last = headphones.state;
    headphones.poll(!session->testing && session->headTracking && audio::enabled(), now);
    if (last != headphones.state && overlay && options.page == AudioPage)
        [self drawOptions];
    if (session->menuTest)
        [self exerciseMenu:now];
    if (session->featureTest)
        [self exerciseFeatures:now - started];
    if (session->benchmark && !session->replay)
        [self exercise:now - started];
    const bool focus = window.keyWindow && NSApp.active;
    [self updateMenuCapture:focus];
    if (focus)
        hadFocus = true;
    const bool shouldPause =
        overlay || (hadFocus && !focus && session->autoPause && !session->testing);
    if (shouldPause != session->pause.owned)
        pauseFor(*session, shouldPause);
    [self refreshLabels:now];
    // Read AppKit display properties on the main thread, including after a window move.
    if (session->presentation == motion::Native || session->timing == Timing::Native60) {
        const int hz = int(window.screen.maximumFramesPerSecond);
        session->displayHz = hz > 0 ? hz : 60;
    }
    const bool visible = (window.occlusionState & NSWindowOcclusionStateVisible) != 0;
    if (session->visible.load() != visible) {
        session->visible = visible;
        if (session->testing)
            std::fprintf(stderr, "[window] visible=%d\n", visible);
    }
    if (controller) {
        const rumble::State state{focus && visible, shouldPause || session->pause.owned ||
            session->startMenu || session->shell, session->testing, session->restoreEpoch.load(),
            session->logical.load(), session->input.rumbleStrength};
        haptics.update(session->motor, state, uint64_t(now * 1000), controller);
    }
    if (session->benchmark || focus) {
        auto *pad = controller.extendedGamepad;
        [self pad:readPad(pad) back:pad.buttonOptions.pressed];
    }
}
- (void)start {
    requestedScale = session->scale;
    nextDirectRenderer = session->directRenderer;
    nextPersistentBodies = session->persistentBodies;
    // The app may still be activating. The Metal window exists before
    // NSApp.mainWindow and keyWindow are populated on a cold launch.
    for (NSWindow *candidate in NSApp.windows) {
        if (candidate.canBecomeMainWindow && ![candidate isKindOfClass:NSPanel.class]) {
            window = candidate;
            break;
        }
    }
    if (!window)
        throw std::runtime_error("The Enhanced game window is unavailable.");
    // PlatformMacOS keeps a strong window reference under ARC and
    // closes it on teardown. AppKit must not release it a second time.
    window.releasedWhenClosed = NO;
    // Replace the runtime's always-hide tracking area with explicit capture.
    for (NSTrackingArea *a in [window.contentView.trackingAreas copy])
        if (a.owner == window.delegate)
            [window.contentView removeTrackingArea:a];
    window.acceptsMouseMovedEvents = YES;
    NSMenu *app = [NSApp.mainMenu itemAtIndex:0].submenu;
    settings = [app insertItemWithTitle:@"Settings…" action:@selector(bindings:)
                          keyEquivalent:@"," atIndex:0];
    settings.target = self;
    [app insertItem:NSMenuItem.separatorItem atIndex:1];

    NSMenu *view = submenu(NSApp.mainMenu, @"View");
    displaySettings = item(view, @"Display Settings…", self, @selector(bindings:));
    [view addItem:NSMenuItem.separatorItem];
    fps = item(view, @"Show FPS", self, @selector(counter:), @"f");
    performancePanel = item(view, @"Show Performance Panel", self, @selector(togglePerformance:),
                            [NSString stringWithFormat:@"%C", (unichar)NSF9FunctionKey]);
    performancePanel.keyEquivalentModifierMask = 0;
    [view addItem:NSMenuItem.separatorItem];
    capture = item(view, @"Capture Mouse", self, @selector(togglePointer:), @"l");
    auto *full = item(view, @"Toggle Full Screen", window, @selector(toggleFullScreen:), @"f");
    full.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;
    [self refresh];
    auto *center = NSNotificationCenter.defaultCenter;
    [center addObserver:self
               selector:@selector(clear:)
                   name:NSWindowDidResignKeyNotification
                 object:window];
    if (session->testing) {
        std::fprintf(stderr, "[window] focus=%d\n", window.keyWindow);
        for (NSString *name in
             @[ NSWindowDidBecomeKeyNotification, NSWindowDidResignKeyNotification ])
            [center addObserver:self selector:@selector(noteFocus:) name:name object:window];
    }
    [center addObserver:self
               selector:@selector(clear:)
                   name:NSApplicationDidResignActiveNotification
                 object:NSApp];
    [center addObserver:self
               selector:@selector(clear:)
                   name:NSMenuDidBeginTrackingNotification
                 object:nil];
    for (NSString *name in
         @[ GCControllerDidConnectNotification, GCControllerDidDisconnectNotification ])
        [center addObserver:self selector:@selector(devices:) name:name object:nil];
    if (session->benchmark)
        [self usePad:GCController.controllerWithExtendedGamepad];
    else
        [self devices:nil];

    __weak RisingControls *weak = self;
    monitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp |
                                             NSEventMaskFlagsChanged | NSEventMaskMouseMoved |
                                             NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp |
                                             NSEventMaskLeftMouseDragged |
                                             NSEventMaskRightMouseDown | NSEventMaskRightMouseUp |
                                             NSEventMaskRightMouseDragged |
                                             NSEventMaskOtherMouseDown | NSEventMaskOtherMouseUp |
                                             NSEventMaskOtherMouseDragged | NSEventMaskScrollWheel
                                     handler:^NSEvent *(NSEvent *event) {
                                         return [weak event:event];
                                     }];
    stats = [self makeLabel];
    stats.maximumNumberOfLines = 2;
    hintBar = [self makeLabel];
    started = seconds();
    promptUntil = started + 7;
    timer = [NSTimer timerWithTimeInterval:1.0 / 120
                                    target:self
                                  selector:@selector(tick:)
                                  userInfo:nil
                                   repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    std::fprintf(stderr, "[enhanced] window=%d gamepad=%d snapshot=%d\n", window != nil,
                 controller != nil, controller.snapshot);
}
- (void)noteFocus:(NSNotification *)note {
    std::fprintf(stderr, "[window] focus=%d\n", window.keyWindow);
}
- (void)stop {
    [timer invalidate];
    headphones.stop();
    haptics.disconnect(session->motor);
    controller.extendedGamepad.valueChangedHandler = nil;
    [stats removeFromSuperview];
    [hintBar removeFromSuperview];
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [NSEvent removeMonitor:monitor];
    [self clear:nil];
    [overlay removeFromSuperview];
    overlay = nil;
}
@end

namespace enhanced {
static RisingControls *controls;
void configure(Session &session) {
    session.freshLook = !std::getenv("RISING_SUN_NO_FRESH_LOOK");
    const char *probe = session.testing && session.profiling ? std::getenv("RISING_SUN_LOOK_TEST") : nullptr;
    session.stickTest = probe && std::string_view(probe) == "pad";
    session.lookTest = probe && !session.stickTest;
    session.lookProfile = probe || std::getenv("RISING_SUN_LOOK_PROFILE");
    if (session.stickTest)
        session.input.padTime = Input::now();
    if (session.lookTest)
        session.input.native = true;
    if (session.testing) {
        if (std::getenv("RISING_SUN_SPATIAL_TEST"))
            audio::enable(true);
        if (session.replay && std::getenv("RISING_SUN_16_9")) {
            session.requestedAspect = session.aspect = 2;
            session.panel = true;
        }
        if (std::getenv("RISING_SUN_ORIGINAL_BUDGET"))
            session.timing = Timing::Original;
        else if (std::getenv("RISING_SUN_PERFORMANCE"))
            session.timing = Timing::Performance;
        if (const char *mode = std::getenv("RISING_SUN_PRESENTATION"))
            session.presentation = std::clamp(std::atoi(mode), 0, 3);
        session.filterMedia = std::getenv("RISING_SUN_FILTER_MEDIA") != nullptr;
        if (session.replay && std::getenv("RISING_SUN_WIDE")) {
            session.aspect = 2;
            session.requestedAspect = 2;
            session.fov = 110;
            session.samples = 2;
        }
        if (session.profiling) {
            session.requestedAspect = session.aspect = 2;
            session.samples = 2;
            session.fov = 100;
        }
        if (session.featureTest) {
            if (const auto *renderer = std::getenv("RISING_SUN_EAGL"))
                session.directRenderer = std::string_view(renderer) == "direct";
            session.samples = 2;
            session.aspect = 2;
            session.requestedAspect = 2;
            session.dynamicHUD = true;
            session.fov = 110;
            session.input.native = true;
        }
        if (const char *s = std::getenv("RISING_SUN_FILTER_TEST"))
            session.anisotropy = std::clamp(std::atoi(s), 0, 4);
        if (const char *s = std::getenv("RISING_SUN_SCALE"))
            session.scale = std::clamp(std::atoi(s), 1, MaxScale);
        return;
    }
    NSDictionary *prefs =
        [NSUserDefaults.standardUserDefaults dictionaryForKey:@"EnhancedSettings"];
    audio::enable([prefs[@"spatialAudio"] boolValue]);
    session.headTracking = audio::enabled() && [prefs[@"headTracking"] boolValue];
    // Apply the new defaults only on a fresh Enhanced launch. A legacy
    // dictionary may contain controls without any video keys.
    if (!prefs) {
        session.directRenderer = true;
        session.timing = Timing::Native60;
        session.presentation = motion::Direct;
        return;
    }
    auto &in = session.input;
    session.directRenderer = [prefs[@"directRenderer"] isEqual:@YES];
    if (prefs[@"timing"])
        session.timing = savedTiming([prefs[@"timing"] intValue], session.directRenderer);
    else if (prefs[@"boost"] && ![prefs[@"boost"] boolValue])
        session.timing = Timing::Original;
    session.presentation = session.timing == Timing::Native60 ?
        motion::Direct : playerMotion([prefs[@"presentation"] intValue]);
    session.persistentBodies = [prefs[@"persistentBodies"] isEqual:@YES];
    session.filterMedia = [prefs[@"filterMedia"] boolValue];
    if (prefs[@"lookGain"])
        in.lookGain = std::clamp([prefs[@"lookGain"] doubleValue], 0.5, 2.0);
    if ([prefs[@"rumbleStrength"] isKindOfClass:NSNumber.class]) {
        const int value = [prefs[@"rumbleStrength"] intValue];
        if (value >= 0 && value <= 100 && value % 25 == 0)
            in.rumbleStrength = value;
    }
    if (prefs[@"autoPause"])
        session.autoPause = [prefs[@"autoPause"] boolValue];
    if (prefs[@"prompts"])
        session.prompts = [prefs[@"prompts"] boolValue];
    session.panel = [prefs[@"panel"] boolValue];
    session.dynamicHUD = [prefs[@"dynamic"] boolValue];
    session.aspect = std::clamp([prefs[@"aspect"] intValue], 0, 3);
    session.requestedAspect = session.aspect;
    const int af = [prefs[@"anisotropy"] intValue];
    session.anisotropy = af >= 0 && af <= 4 ? af : 0;
    session.samples = [prefs[@"samples"] intValue];
    if (session.samples != 2 && session.samples != 4)
        session.samples = 1;
    if (prefs[@"fov"])
        session.fov = std::clamp([prefs[@"fov"] intValue], 90, 130);
    in.native = [prefs[@"native"] boolValue];
    if (prefs[@"zoom"])
        in.zoom = std::clamp([prefs[@"zoom"] doubleValue], 0.25, 1.0);
    if (prefs[@"scale"])
        session.scale = std::clamp([prefs[@"scale"] intValue], 1, MaxScale);
    if (prefs[@"fps"])
        session.showFPS = [prefs[@"fps"] boolValue];
    in.invert = [prefs[@"invert"] boolValue];
    in.wheelEnabled = [prefs[@"weaponWheel"] isEqual:@YES];
    in.holdCrouch = [prefs[@"holdCrouch"] isEqual:@YES];
    in.padHoldCrouch = [prefs[@"padHoldCrouch"] isEqual:@YES];
    if (prefs[@"sensitivity"])
        in.sensitivity = std::clamp([prefs[@"sensitivity"] doubleValue], 0.5, 2.0);
    if (prefs[@"deadzone"])
        in.deadzone = std::clamp([prefs[@"deadzone"] doubleValue], 0.05, 0.25);
    in.bindings = readBindings(prefs);
    decode(in.mapping, prefs[@"pad"], [](int v) { return v >= 0 && v < PadButtons; });
}
void install(Session &session) {
    controls = [RisingControls new];
    controls->session = &session;
    [controls start];
}
void testTermination() {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (controls)
            [NSApp terminate:nil];
    });
}
void shutdown() {
    audio::report();
    [controls stop];
    controls = nil;
}
} // namespace enhanced
