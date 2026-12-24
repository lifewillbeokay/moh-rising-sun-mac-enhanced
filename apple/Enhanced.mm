// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>
#import <GameController/GameController.h>
#import <CoreGraphics/CoreGraphics.h>
#include "Enhanced.hpp"
#include <chrono>
#include <stdexcept>

using namespace enhanced;
namespace {
double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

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
NSArray *padNames() {
    return @[
        @"South", @"East", @"West", @"North", @"Right bumper", @"Menu", @"Left trigger",
        @"Right trigger", @"D-pad ↑", @"D-pad ↓", @"D-pad ←", @"D-pad →"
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
        @123 : @"←",
        @124 : @"→",
        @125 : @"↓",
        @126 : @"↑"
    };
}
template <class T> NSArray *encode(const T &values) {
    NSMutableArray *result = [NSMutableArray array];
    for (int n : values)
        [result addObject:@(n)];
    return result;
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
    out.buttons = {p.buttonA.value,     p.buttonB.value,       p.buttonX.value,
                   p.buttonY.value,     p.rightShoulder.value, p.buttonMenu.value,
                   p.leftTrigger.value, p.rightTrigger.value,  p.dpad.up.value,
                   p.dpad.down.value,   p.dpad.left.value,     p.dpad.right.value};
    out.x = p.leftThumbstick.xAxis.value;
    out.y = p.leftThumbstick.yAxis.value;
    out.cx = p.rightThumbstick.xAxis.value;
    out.cy = p.rightThumbstick.yAxis.value;
    return out;
}
} // namespace

@interface RisingControls : NSObject {
  @public
    Session *session;
    NSWindow *window;
    NSMenu *scales, *speeds, *deadzones;
    NSMenuItem *fps, *capture, *invert, *device;
    GCController *controller;
    NSPanel *panel;
    NSTimer *timer;
    id monitor;
    bool captured;
    double started;
    int requestedScale;
    int exercise;
}
- (void)start;
- (void)stop;
@end

@implementation RisingControls
- (void)save {
    if (session->testing)
        return;
    const auto &in = session->input;
    [NSUserDefaults.standardUserDefaults setObject:@{
        @"scale" : @(session->scale),
        @"fps" : @(session->showFPS),
        @"invert" : @(in.invert),
        @"sensitivity" : @(in.sensitivity),
        @"deadzone" : @(in.deadzone),
        @"keys" : encode(in.keys),
        @"pad" : encode(in.mapping)
    }
                                            forKey:@"EnhancedSettings"];
}

- (void)refresh {
    auto &in = session->input;
    for (NSMenuItem *entry in scales.itemArray)
        entry.state = entry.tag == session->scale;
    for (NSMenuItem *entry in speeds.itemArray)
        entry.state = entry.tag == std::lround(in.sensitivity * 100);
    for (NSMenuItem *entry in deadzones.itemArray)
        entry.state = entry.tag == std::lround(in.deadzone * 100);
    fps.state = session->showFPS;
    invert.state = in.invert;
    capture.title = captured ? @"Release Mouse" : @"Capture Mouse";
}

- (void)applyScale:(int)scale {
    session->scale = scale;
    setDisplay(scale, session->showFPS);
    [self refresh];
}
- (void)resolution:(NSMenuItem *)sender {
    [self applyScale:(int)sender.tag];
    [self save];
}
- (void)counter:(id)sender {
    session->showFPS = !session->showFPS;
    setDisplay(session->scale, session->showFPS);
    [self refresh];
    [self save];
}
- (void)tune:(NSMenuItem *)sender {
    {
        std::lock_guard lock(session->mutex);
        auto &in = session->input;
        if (sender == invert)
            in.invert = !in.invert;
        if (sender.menu == speeds)
            in.sensitivity = sender.tag / 100.0;
        if (sender.menu == deadzones)
            in.deadzone = sender.tag / 100.0;
    }
    [self refresh];
    [self save];
}

- (void)bindings:(id)sender {
    [self clear:nil];
    if (!panel) {
        panel =
            [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 500, 590)
                                       styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                         backing:NSBackingStoreBuffered
                                           defer:NO];
        panel.title = @"Input Bindings";
        panel.releasedWhenClosed = NO;
        panel.floatingPanel = YES;
    }
    NSView *view = [[NSView alloc] initWithFrame:panel.contentView.bounds];
    panel.contentView = view;
    auto label = ^(NSString *title, CGFloat x, CGFloat y, BOOL heading) {
        NSTextField *text = [NSTextField labelWithString:title];
        text.font = [NSFont systemFontOfSize:heading ? 13 : 12
                                      weight:heading ? NSFontWeightSemibold : NSFontWeightRegular];
        text.textColor = heading ? NSColor.labelColor : NSColor.secondaryLabelColor;
        [text sizeToFit];
        [text setFrameOrigin:NSMakePoint(x, y)];
        [view addSubview:text];
    };
    label(@"GameCube", 22, 551, YES);
    label(@"Keyboard", 166, 551, YES);
    label(@"Controller", 306, 551, YES);
    NSDictionary *keys = keyOptions();
    NSArray *sorted = [keys keysSortedByValueUsingSelector:@selector(localizedStandardCompare:)];
    const auto &in = session->input;
    for (int i = 0; i < Count; ++i) {
        const CGFloat y = 524 - i * 23;
        label(keyNames()[i], 22, y + 3, NO);
        for (int col = 0; col < 2; ++col) {
            if (col && i >= Buttons) {
                if (i == Forward || i == LookUp)
                    label(i == Forward ? @"Left stick" : @"Right stick", 306, y + 3, NO);
                if (i == StrafeLeft)
                    label(@"Mouse buttons", 306, y + 3, YES);
                if (i == StrafeRight)
                    label(@"Primary fires · right aims", 306, y + 3, NO);
                if (i == LookLeft)
                    label(@"Press Esc to release", 306, y + 3, NO);
                continue;
            }
            NSPopUpButton *popup = [[NSPopUpButton alloc]
                initWithFrame:NSMakeRect(col ? 302 : 162, y, col ? 177 : 120, 22)
                    pullsDown:NO];
            popup.controlSize = NSControlSizeSmall;
            if (!col) {
                for (NSNumber *n in sorted) {
                    [popup addItemWithTitle:keys[n]];
                    popup.lastItem.tag = n.integerValue;
                }
                [popup selectItemWithTag:in.keys[i]];
            } else {
                [popup addItemsWithTitles:padNames()];
                [popup selectItemAtIndex:in.mapping[i]];
            }
            popup.tag = i + col * Count;
            popup.target = self;
            popup.action = @selector(remap:);
            [view addSubview:popup];
        }
    }
    label(@"Choosing an assigned input swaps the two bindings.", 22, 40, NO);
    NSButton *reset = [NSButton buttonWithTitle:@"Restore Defaults"
                                         target:self
                                         action:@selector(defaults:)];
    [reset setFrameOrigin:NSMakePoint(16, 6)];
    [view addSubview:reset];
    if (!panel.visible)
        [panel center];
    [panel makeKeyAndOrderFront:nil];
}
- (void)remap:(NSPopUpButton *)sender {
    {
        std::lock_guard lock(session->mutex);
        if (sender.tag < Count)
            enhanced::bind(session->input.keys, sender.tag, (int)sender.selectedItem.tag);
        else
            enhanced::bind(session->input.mapping, sender.tag - Count,
                           (int)sender.indexOfSelectedItem);
    }
    [self save];
    [self bindings:nil];
}
- (void)defaults:(id)sender {
    {
        std::lock_guard lock(session->mutex);
        session->input = Input{};
    }
    [self save];
    [self refresh];
    [self bindings:nil];
}

- (void)usePad:(GCController *)pad {
    controller = pad;
    device.title = pad ? [@"Port 1  ·  " stringByAppendingString:(pad.vendorName ?: @"Gamepad")]
                       : @"Port 1  ·  No gamepad connected";
    std::lock_guard lock(session->mutex);
    session->input.physical = {};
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
    [self releasePointer];
    std::lock_guard lock(session->mutex);
    session->input.reset();
}
- (NSEvent *)event:(NSEvent *)event {
    if (event.window != window || (!session->benchmark && (!window.keyWindow || !NSApp.active)))
        return event;
    const auto kind = event.type;
    if (kind == NSEventTypeKeyDown || kind == NSEventTypeKeyUp) {
        const auto code = event.keyCode;
        const bool down = kind == NSEventTypeKeyDown;
        if (code == 53 && down && captured) {
            [self releasePointer];
            return nil;
        }
        if (down && (event.modifierFlags & NSEventModifierFlagCommand))
            return event;
        std::lock_guard lock(session->mutex);
        auto &in = session->input;
        if (std::find(in.keys.begin(), in.keys.end(), code) == in.keys.end())
            return event;
        if (!event.isARepeat)
            in.held[code] = down;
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
    case NSEventTypeLeftMouseDown:
    case NSEventTypeLeftMouseUp:
        in.primary = kind == NSEventTypeLeftMouseDown;
        break;
    case NSEventTypeRightMouseDown:
    case NSEventTypeRightMouseUp:
        in.secondary = kind == NSEventTypeRightMouseDown;
        break;
    case NSEventTypeOtherMouseDown:
    case NSEventTypeOtherMouseUp:
        in.middle = kind == NSEventTypeOtherMouseDown;
        break;
    case NSEventTypeMouseMoved:
    case NSEventTypeLeftMouseDragged:
    case NSEventTypeRightMouseDragged:
    case NSEventTypeOtherMouseDragged:
        in.dx += event.deltaX;
        in.dy += event.deltaY;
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
    if (kind == NSEventTypeMouseMoved) {
        CGEventRef data = event.CGEvent;
        CGEventSetIntegerValueField(data, kCGMouseEventDeltaX, 7);
        event = [NSEvent eventWithCGEvent:data];
    }
    // A synthetic mouse-down sent to NSApplication can start a nested
    // window tracking loop. Use the same local event handler directly.
    [self event:event];
}
- (void)exercise:(double)elapsed {
    // Exercise both menu actions while still in the front end.
    if (exercise == 0 && elapsed >= 13) {
        exercise++;
        [scales performActionForItemAtIndex:session->scale == 1 ? 1 : 0];
        [fps.menu performActionForItemAtIndex:[fps.menu indexOfItem:fps]];
    } else if (exercise == 1 && elapsed >= 20) {
        exercise++;
        [scales performActionForItemAtIndex:requestedScale - 1];
        [fps.menu performActionForItemAtIndex:[fps.menu indexOfItem:fps]];
    }
    const unsigned frame = session->logical;
    auto *p = controller.extendedGamepad;
    const int second = (int)elapsed;
    const bool confirm = !frame && elapsed >= 4 && elapsed - second < 0.22;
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
        if (!session->input.primary)
            [self mouse:NSEventTypeLeftMouseDown];
    } else if (session->input.primary)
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
- (void)tick:(NSTimer *)sender {
    const double now = seconds();
    if (session->benchmark)
        [self exercise:now - started];
    const bool focus = window.keyWindow && NSApp.active;
    const bool visible = (window.occlusionState & NSWindowOcclusionStateVisible) != 0;
    if (session->visible.load() != visible) {
        session->visible = visible;
        if (session->testing)
            std::fprintf(stderr, "[window] visible=%d\n", visible);
    }
    if (session->benchmark || focus) {
        auto state = readPad(controller.extendedGamepad);
        std::lock_guard lock(session->mutex);
        session->input.physical = state;
    }
}
- (void)start {
    requestedScale = session->scale;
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
    // Replace the runtime's always-hide tracking area with explicit capture.
    for (NSTrackingArea *a in [window.contentView.trackingAreas copy])
        if (a.owner == window.delegate)
            [window.contentView removeTrackingArea:a];
    window.acceptsMouseMovedEvents = YES;
    NSMenu *display = submenu(NSApp.mainMenu, @"Display");
    scales = submenu(display, @"Render Resolution");
    for (int i = 1; i <= MaxScale; ++i) {
        NSString *name = [NSString
            stringWithFormat:@"%d×   ·   %d × %d%@", i, 640 * i, 528 * i,
                             i == 1 ? @"   Native" : (i == DefaultScale ? @"   Recommended" : @"")];
        item(scales, name, self, @selector(resolution:), @"", i);
    }
    [display addItem:NSMenuItem.separatorItem];
    fps = item(display, @"Show FPS", self, @selector(counter:), @"f");
    auto *full = item(display, @"Toggle Full Screen", window, @selector(toggleFullScreen:), @"f");
    full.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;

    NSMenu *controls = submenu(NSApp.mainMenu, @"Controls");
    device = item(controls, @"Port 1", nil, nullptr);
    item(controls, @"Input Bindings…", self, @selector(bindings:), @",");
    [controls addItem:NSMenuItem.separatorItem];
    capture = item(controls, @"Capture Mouse", self, @selector(togglePointer:), @"l");
    item(controls, @"Click to capture · Esc to release", nil, nullptr);
    invert = item(controls, @"Invert Mouse Y", self, @selector(tune:));
    speeds = submenu(controls, @"Mouse Sensitivity");
    for (int n : {50, 75, 100, 125, 150, 200})
        item(speeds, [NSString stringWithFormat:@"%d%%", n], self, @selector(tune:), @"", n);
    deadzones = submenu(controls, @"Stick Dead Zone");
    for (int n : {5, 10, 14, 20, 25})
        item(deadzones, [NSString stringWithFormat:@"%d%%", n], self, @selector(tune:), @"", n);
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
                                             NSEventMaskMouseMoved | NSEventMaskLeftMouseDown |
                                             NSEventMaskLeftMouseUp | NSEventMaskLeftMouseDragged |
                                             NSEventMaskRightMouseDown | NSEventMaskRightMouseUp |
                                             NSEventMaskRightMouseDragged |
                                             NSEventMaskOtherMouseDown | NSEventMaskOtherMouseUp |
                                             NSEventMaskOtherMouseDragged
                                     handler:^NSEvent *(NSEvent *event) {
                                         return [weak event:event];
                                     }];
    started = seconds();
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
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [NSEvent removeMonitor:monitor];
    [self clear:nil];
    [panel close];
}
@end

namespace enhanced {
static RisingControls *controls;
void configure(Session &session) {
    if (session.testing) {
        if (const char *s = std::getenv("RISING_SUN_SCALE"))
            session.scale = std::clamp(std::atoi(s), 1, MaxScale);
        return;
    }
    NSDictionary *prefs =
        [NSUserDefaults.standardUserDefaults dictionaryForKey:@"EnhancedSettings"];
    if (!prefs)
        return;
    auto &in = session.input;
    if (prefs[@"scale"])
        session.scale = std::clamp([prefs[@"scale"] intValue], 1, MaxScale);
    if (prefs[@"fps"])
        session.showFPS = [prefs[@"fps"] boolValue];
    in.invert = [prefs[@"invert"] boolValue];
    if (prefs[@"sensitivity"])
        in.sensitivity = std::clamp([prefs[@"sensitivity"] doubleValue], 0.5, 2.0);
    if (prefs[@"deadzone"])
        in.deadzone = std::clamp([prefs[@"deadzone"] doubleValue], 0.05, 0.25);
    NSArray *keys = prefs[@"keys"], *map = prefs[@"pad"];
    if (keys.count == Count && [NSSet setWithArray:keys].count == Count)
        for (int i = 0; i < Count; ++i)
            if (keyOptions()[keys[i]])
                enhanced::bind(in.keys, i, [keys[i] intValue]);
    if (map.count == Buttons && [NSSet setWithArray:map].count == Buttons)
        for (int i = 0; i < Buttons; ++i)
            if ([map[i] unsignedIntValue] < Buttons)
                enhanced::bind(in.mapping, i, [map[i] intValue]);
}
void install(Session &session) {
    controls = [RisingControls new];
    controls->session = &session;
    [controls start];
}
void shutdown() {
    [controls stop];
    controls = nil;
}
} // namespace enhanced
