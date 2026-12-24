// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>
#import <GameController/GameController.h>
#import <CoreGraphics/CoreGraphics.h>
#include "Options.hpp"
#import <QuartzCore/QuartzCore.h>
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
@interface RisingOverlay : NSView
@property(weak) RisingControls *owner;
@end

@interface RisingControls : NSObject {
  @public
    Session *session;
    NSWindow *window;
    NSMenu *scales, *speeds, *deadzones;
    NSMenuItem *fps, *capture, *invert, *device;
    GCController *controller;
    RisingOverlay *overlay;
    Options options;
    Pad previous;
    bool optionsHeld, waitForRelease;
    NSTimer *timer;
    id monitor;
    bool captured, overlayChecked, enteredMission;
    double started;
    int requestedScale;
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
        @"scale" : @(session->scale),
        @"fps" : @(session->showFPS),
        @"invert" : @(in.invert),
        @"sensitivity" : @(in.sensitivity),
        @"deadzone" : @(in.deadzone),
        @"keys" : encode(in.keys),
        @"mouse" : encode(in.mouse),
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
    capture.enabled = !overlay;
    if (overlay)
        [self drawOptions];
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
    if (overlay) {
        [overlay removeFromSuperview];
        overlay = nil;
        waitForRelease = true;
    } else {
        options.select(Keyboard);
        overlay = [[RisingOverlay alloc] initWithFrame:window.contentView.bounds];
        overlay.owner = self;
        overlay.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        overlay.wantsLayer = YES;
        overlay.layer.backgroundColor = [NSColor colorWithWhite:0 alpha:0.54].CGColor;
        overlay.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        [window.contentView addSubview:overlay];
    }
    [self refresh];
}

- (NSString *)bindingName:(int)value {
    if (value == Unbound)
        return @"Unbound";
    switch (options.page) {
    case Keyboard:
        return keyOptions()[@(value)];
    case Controller:
        return padNames()[value];
    default:
        return @[ @"Left click", @"Right click", @"Middle click", @"Mouse 4", @"Mouse 5" ][value];
    }
}

- (NSArray *)row:(int)row {
    const auto &in = session->input;
    if (options.page == Display)
        return @[
            @[
                @"Render resolution",
                [NSString stringWithFormat:@"%d×   ·   %d × %d", session->scale,
                                           session->scale * 640, session->scale * 528]
            ],
            @[ @"Show FPS", session->showFPS ? @"On" : @"Off" ],
            @[ @"Full screen", (window.styleMask & NSWindowStyleMaskFullScreen) ? @"On" : @"Off" ]
        ][row];
    if (row == options.rows() - 1)
        return @[ @"Restore defaults", @"This tab only" ];
    if (row == Buttons && options.page == Controller)
        return @[ @"Stick dead zone", [NSString stringWithFormat:@"%.0f%%", in.deadzone * 100] ];
    if (options.page == Mouse) {
        if (row == Buttons)
            return @[
                @"Mouse sensitivity", [NSString stringWithFormat:@"%.0f%%", in.sensitivity * 100]
            ];
        if (row == Buttons + 1)
            return @[ @"Invert mouse Y", in.invert ? @"On" : @"Off" ];
    }
    auto selection = options;
    selection.row = row;
    NSArray *actions = @[
        @"A   ·   Use / confirm", @"B   ·   Crouch / back", @"X", @"Y   ·   Jump", @"Z", @"Start",
        @"L   ·   Aim", @"R   ·   Fire"
    ];
    return @[ row < Up ? actions[row] : keyNames()[row], [self bindingName:selection.binding(in)] ];
}

- (void)drawOptions {
    if (!overlay)
        return;
    for (NSView *child in overlay.subviews.copy)
        [child removeFromSuperview];
    const NSSize size = overlay.bounds.size;
    const int visible = std::clamp(int((size.height - 218) / 35), 1, 12);
    const CGFloat w = std::max(338., std::min(560., size.width - 36));
    const CGFloat h = 183 + visible * 35;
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
    NSArray *tabs = @[ @"Keyboard", @"Mouse", @"Controller", @"Display" ];
    const CGFloat width = (w - 36) / int(Pages);
    for (int i = 0; i < Pages; ++i)
        button(tabs[i], -2 - i, NSMakeRect(18 + width * i, 58, width - 3, 32), options.page == i);

    const auto mode = options.mode;
    if (mode != Browse) {
        const bool reset = mode == ConfirmReset;
        const bool listen = mode == Listening;
        NSString *heading = reset ? @"Restore this tab’s defaults?" : [self row:options.row][0];
        NSString *prompt;
        if (listen)
            prompt = @[ @"Press a key", @"Click a mouse button",
                        @"Press a controller button" ][options.page];
        else if (reset)
            prompt = @"Other tabs will keep their settings.";
        else
            prompt = [NSString stringWithFormat:@"%@ is assigned to %@.",
                                                [self bindingName:options.pending],
                                                keyNames()[options.occupied]];
        const CGFloat y = std::max(96., h / 2 - 33);
        label(heading, 12, y, w - 24, 18, white, NSTextAlignmentCenter);
        label(prompt, 12, y + 31, w - 24, 15, gold, NSTextAlignmentCenter);
        if (!listen) {
            const bool empty = options.binding(session->input) == Unbound;
            NSArray *choices = reset   ? @[ @"Restore", @"Cancel" ]
                               : empty ? @[ @"Move here", @"Cancel" ]
                                       : @[ @"Swap", @"Replace" ];
            for (int i = 0; i < 2; ++i)
                button(choices[i], 100 + i, NSMakeRect(w / 2 - 145 + 150 * i, y + 68, 140, 36),
                       options.choice == i);
        }
        button(@"Cancel   ·   Esc", -6, NSMakeRect(w / 2 - 70, h - 46, 140, 30), false);
        return;
    }
    options.scroll(visible);
    NSString *hint = @[
        @"GAMECUBE   /   KEY", @"GAMECUBE   /   BUTTON",
        device.title ?: @"GAMECUBE   /   CONTROLLER", @"VIDEO   /   METAL"
    ][options.page];
    label(hint, 24, 106, w - 135, 12, muted, NSTextAlignmentLeft);
    label([NSString stringWithFormat:@"%d / %d", options.row + 1, options.rows()], w - 106, 106, 82,
          12, muted, NSTextAlignmentRight);
    for (int i = 0; i < visible && options.first + i < options.rows(); ++i) {
        const int row = options.first + i;
        const CGFloat y = 130 + 35 * i;
        const bool selected = options.row == row;
        NSArray *pair = [self row:row];
        NSButton *b = button(@"", row, NSMakeRect(18, y, w - 36, 32), selected);
        b.accessibilityLabel = [pair componentsJoinedByString:@", "];
        const CGFloat mid = w * 0.54;
        label(pair[0], 31, y + 7, mid - 32, 14, white, NSTextAlignmentLeft);
        label(pair[1], mid, y + 7, w - mid - 31, 14, selected ? gold : muted, NSTextAlignmentRight);
    }
    label(w > 465 ? @"↑ ↓  Select     ← →  Tabs     Return  Change     Delete  Clear"
                  : @"↑ ↓  Select    ← →  Tabs    Return  Change",
          14, h - 34, w - 28, 12, muted, NSTextAlignmentCenter);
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
    } else if (options.page == Display) {
        if (options.row == 0) {
            [self applyScale:session->scale % MaxScale + 1];
            [self save];
        } else if (options.row == 1)
            [self counter:nil];
        else
            [window toggleFullScreen:nil];
    } else if (options.row < options.bindings()) {
        options.mode = Listening;
    } else if (options.row == options.rows() - 1) {
        options.mode = ConfirmReset;
        options.choice = 1;
    } else if (options.row == Buttons + 1) {
        [self tune:invert];
    } else {
        NSMenu *menu = options.page == Controller ? deadzones : speeds;
        for (NSMenuItem *entry in menu.itemArray) {
            if (entry.state == NSControlStateValueOn) {
                [self tune:[menu itemAtIndex:([menu indexOfItem:entry] + 1) % menu.numberOfItems]];
                break;
            }
        }
    }
    [self drawOptions];
}

- (void)activate:(NSButton *)button {
    const int tag = (int)button.tag;
    if (tag == -1) {
        [self bindings:nil];
        return;
    }
    if (tag < 0) {
        if (tag == -6)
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
    if (code == 53) {
        if (options.mode == Browse) {
            [self bindings:nil];
            return;
        }
        options.cancel();
    } else if (options.mode == Listening) {
        if (options.page == Keyboard && keyOptions()[@(code)])
            [self assign:code];
        return;
    } else if (code == 36 || code == 49) {
        [self choose];
        return;
    } else if (code == 51 && options.mode == Browse && options.row < options.bindings()) {
        [self assign:Unbound];
        return;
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

- (void)pad:(const Pad &)state back:(bool)back {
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
        if (options.mode == Listening && options.page == Controller) {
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
            else if (rising(X))
                [self navigate:51];
        }
        return;
    }
    if (waitForRelease) {
        if (back || std::any_of(state.buttons.begin(), state.buttons.end(),
                                [](double v) { return v > 0.15; }))
            return;
        waitForRelease = false;
    }
    std::lock_guard lock(session->mutex);
    session->input.physical = state;
}
- (void)usePad:(GCController *)pad {
    controller = pad;
    device.title = pad ? [@"Port 1  ·  " stringByAppendingString:(pad.vendorName ?: @"Gamepad")]
                       : @"Port 1  ·  No gamepad connected";
    previous = {};
    optionsHeld = false;
    if (overlay)
        [self drawOptions];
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
    [self releasePointer];
    if (overlay && note) {
        options.cancel();
        [self drawOptions];
    }
    std::lock_guard lock(session->mutex);
    session->input.reset();
}
- (NSEvent *)event:(NSEvent *)event {
    if (event.window != window || (!session->benchmark && (!window.keyWindow || !NSApp.active)))
        return event;
    if (session->replay)
        return event;
    const auto kind = event.type;
    if (kind == NSEventTypeKeyDown || kind == NSEventTypeKeyUp || kind == NSEventTypeFlagsChanged) {
        const int code = event.keyCode;
        const bool modifier = kind == NSEventTypeFlagsChanged;
        const bool down = kind == NSEventTypeKeyDown;
        if (down && (event.modifierFlags & NSEventModifierFlagCommand))
            return event;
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
            if (modifier && options.mode == Listening && options.page == Keyboard &&
                keyOptions()[@(code)] &&
                event.modifierFlags & (NSEventModifierFlagShift | NSEventModifierFlagOption |
                                       NSEventModifierFlagControl))
                [self assign:code];
            if (down &&
                (!event.isARepeat || (code >= 123 && code <= 126 && options.mode == Browse)))
                [self navigate:code];
            return nil;
        }
        std::lock_guard lock(session->mutex);
        auto &in = session->input;
        if (std::find(in.keys.begin(), in.keys.end(), code) == in.keys.end())
            return event;
        if (modifier) {
            const auto mask = code == 56 || code == 60   ? NSEventModifierFlagShift
                              : code == 58 || code == 61 ? NSEventModifierFlagOption
                                                         : NSEventModifierFlagControl;
            in.held[code] = (event.modifierFlags & mask) && !in.held[code];
        } else if (!event.isARepeat)
            in.held[code] = down;
        return nil;
    }
    if (overlay) {
        if (options.mode == Listening && options.page == Mouse &&
            (kind == NSEventTypeLeftMouseDown || kind == NSEventTypeRightMouseDown ||
             kind == NSEventTypeOtherMouseDown) &&
            event.buttonNumber < MouseButtons) {
            NSView *view = [overlay hitTest:[window.contentView convertPoint:event.locationInWindow
                                                                    fromView:nil]];
            if ([view isKindOfClass:NSButton.class] || !view)
                return event;
            [self assign:(int)event.buttonNumber];
            return nil;
        }
        return event;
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
    case NSEventTypeRightMouseDown:
    case NSEventTypeRightMouseUp:
    case NSEventTypeOtherMouseDown:
    case NSEventTypeOtherMouseUp:
        if (event.buttonNumber >= MouseButtons)
            return event;
        in.clicks[event.buttonNumber] = kind == NSEventTypeLeftMouseDown ||
                                        kind == NSEventTypeRightMouseDown ||
                                        kind == NSEventTypeOtherMouseDown;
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
- (void)checkOverlay {
    // Exercise the same AppKit view and handlers in a disposable session.
    // Complete all checks before any scripted front-end input.
    [self key:122 down:true];
    bool ok = overlay && overlay.window == window && overlay.subviews.count && !captured;
    if (ok) {
        NSView *sheet = overlay.subviews.firstObject;
        NSBitmapImageRep *image = [sheet bitmapImageRepForCachingDisplayInRect:sheet.bounds];
        [sheet cacheDisplayInRect:sheet.bounds toBitmapImageRep:image];
        if (const char *root = std::getenv("RISING_SUN_TEST_DIR")) {
            NSString *path = [@(root) stringByAppendingPathComponent:@"settings.png"];
            [[image representationUsingType:NSBitmapImageFileTypePNG
                                 properties:@{}] writeToFile:path atomically:YES];
        }
        [self key:36 down:true];
        [self key:DefaultKeys[B] down:true];
        ok &= options.mode == Conflict && options.occupied == B;
        [self key:53 down:true];
        Pad state;
        state.buttons[Right] = 1;
        [self pad:state back:false];
        ok &= options.page == Mouse && session->input.physical.buttons[Right] == 0;
        [self key:36 down:true];
        [self mouse:NSEventTypeLeftMouseDown];
        ok &= options.mode == Conflict && options.occupied == RightTrigger;
        [self key:53 down:true];
        [self pad:state back:true];
        [self pad:Pad {} back:false];
        ok &= !overlay && !captured && session->input.keys == DefaultKeys &&
              session->input.mouse == DefaultMouse;
    }
    std::fprintf(stderr, "[enhanced] overlay=%d\n", ok);
}
- (void)exercise:(double)elapsed {
    if (!overlayChecked && elapsed >= 2) {
        overlayChecked = true;
        [self checkOverlay];
    }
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
    enteredMission |= frame != 0;
    const bool confirm =
        !enteredMission && elapsed >= 4 && elapsed < 100 && elapsed - second < 0.22;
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
- (void)tick:(NSTimer *)sender {
    const double now = seconds();
    if (session->benchmark && !session->replay)
        [self exercise:now - started];
    const bool focus = window.keyWindow && NSApp.active;
    const bool visible = (window.occlusionState & NSWindowOcclusionStateVisible) != 0;
    if (session->visible.load() != visible) {
        session->visible = visible;
        if (session->testing)
            std::fprintf(stderr, "[window] visible=%d\n", visible);
    }
    if (session->benchmark || focus) {
        auto *pad = controller.extendedGamepad;
        [self pad:readPad(pad) back:pad.buttonOptions.pressed];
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
    item(controls, @"Game Settings…", self, @selector(bindings:), @",");
    item(controls, @"F1 or controller Back opens settings", nil, nullptr);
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
                                             NSEventMaskFlagsChanged | NSEventMaskMouseMoved |
                                             NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp |
                                             NSEventMaskLeftMouseDragged |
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
    [overlay removeFromSuperview];
    overlay = nil;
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
    decode(in.keys, prefs[@"keys"], [](int v) { return keyOptions()[@(v)] != nil; });
    decode(in.mouse, prefs[@"mouse"], [](int v) { return v >= 0 && v < MouseButtons; });
    decode(in.mapping, prefs[@"pad"], [](int v) { return v >= 0 && v < PadButtons; });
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
