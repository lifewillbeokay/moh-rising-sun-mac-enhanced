// SPDX-License-Identifier: GPL-3.0-or-later
#import "../apple/ControllerHaptics.hpp"
#include <cassert>

using namespace enhanced::rumble;

// These fakes implement just the selectors the adapter sends. No GCController
// discovery, no real CHHapticEngine creation, no controller output.
@interface FakePlayer : NSObject
@property(nonatomic) BOOL playing;
@property(nonatomic) unsigned starts;
@property(nonatomic) BOOL fail;
@end
@implementation FakePlayer
- (BOOL)startAtTime:(double)time error:(NSError **)error {
    assert(time == CHHapticTimeImmediate);
    if (_fail)
        return NO;
    assert(!_playing);
    ++_starts;
    _playing = YES;
    return YES;
}
- (BOOL)stopAtTime:(double)time error:(NSError **)error {
    assert(time == CHHapticTimeImmediate);
    _playing = NO;
    return YES;
}
@end
@interface FakeEngine : NSObject
@property(nonatomic, copy) CHHapticEngineStoppedHandler stoppedHandler;
@property(nonatomic, copy) CHHapticEngineResetHandler resetHandler;
@property(nonatomic, copy) CHHapticCompletionHandler start;
@property(nonatomic, strong) FakePlayer *player;
@property(nonatomic) BOOL stopped;
@end
@implementation FakeEngine
- (void)startWithCompletionHandler:(CHHapticCompletionHandler)cb {
    self.start = cb;
}
- (void)stopWithCompletionHandler:(CHHapticCompletionHandler)cb {
    self.stopped = YES;
    if (cb)
        cb(nil);
}
- (id<CHHapticPatternPlayer>)createPlayerWithPattern:(CHHapticPattern *)pattern
                                               error:(NSError **)error {
    assert(pattern && pattern.duration == 1.0);
    return (id<CHHapticPatternPlayer>)self.player;
}
@end
@interface FakePad : NSObject
@property(nonatomic, getter=isSnapshot) BOOL snapshot;
@property(nonatomic, strong) FakeEngine *engine;
@end
@implementation FakePad
- (instancetype)init {
    if ((self = [super init])) {
        self.engine = [FakeEngine new];
        self.engine.player = [FakePlayer new];
    }
    return self;
}
- (GCDeviceHaptics *)haptics {
    return (GCDeviceHaptics *)self;
}
- (CHHapticEngine *)createEngineWithLocality:(GCHapticsLocality)locality {
    assert([locality isEqualToString:GCHapticsLocalityDefault]);
    return (CHHapticEngine *)self.engine;
}
@end

static void pump() {
    __block bool flushed = false;
    dispatch_async(dispatch_get_main_queue(), ^{
        flushed = true;
    });
    for (int i = 0; i < 100 && !flushed; ++i)
        [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.0005]];
    assert(flushed);
}

int main() {
    @autoreleasepool {
        ControllerMotor motor;
        Signal signal;
        State state{true, false, true, 0, 1, 50};
        auto tick = [&](FakePad *pad, unsigned ms) {
            ++state.update;
            motor.update(signal, state, ms, (GCController *)pad);
        };
        auto *a = [FakePad new], *b = [FakePad new];
        tick(a, 0);
        assert(!a.engine.start); // Test mode must never open a controller.
        state.testing = false;
        state.strength = 0;
        tick(a, 1);
        assert(!a.engine.start);
        state.strength = 50;
        a.snapshot = YES;
        tick(a, 2);
        assert(!a.engine.start);
        motor.disconnect(signal);
        a.snapshot = NO;
        tick(a, 3);
        assert(a.engine.start);
        motor.disconnect(signal);
        tick(b, 4);
        assert(a.engine.stopped);
        a.engine.start(nil);
        pump();
        assert(!motor.sink.ready());
        b.engine.start(nil);
        pump();
        assert(motor.sink.ready());
        tick(b, 5);
        signal.set(0, 1);
        tick(b, 6);
        assert(b.engine.player.playing);
        a.engine.resetHandler();
        pump();
        assert(motor.sink.ready());
        signal.set(0, 0);
        tick(b, 7);
        assert(!b.engine.player.playing);
        signal.set(0, 1);
        tick(b, 8);
        assert(b.engine.player.playing && b.engine.player.starts == 2);
        b.engine.resetHandler();
        pump();
        assert(!motor.sink.ready() && !b.engine.player.playing);

        // Engine interruption while ON. Retry with a fresh engine and
        // suppress the old command even if the controller remains connected.
        b.engine = [FakeEngine new];
        b.engine.player = [FakePlayer new];
        tick(b, 9);
        assert(!b.engine.start);
        tick(b, 5004);
        assert(b.engine.start);
        b.engine.start(nil);
        pump();
        tick(b, 5005);
        assert(!b.engine.player.playing);
        signal.set(0, 0);
        tick(b, 5006);
        b.engine.player.fail = YES;
        signal.set(0, 1);
        tick(b, 5007);
        assert(b.engine.stopped && !motor.sink.ready());

        motor.disconnect(signal);
        auto *c = [FakePad new];
        tick(c, 5008);
        c.engine.start(nil);
        pump();
        tick(c, 5009);
        assert(!c.engine.player.playing);
        signal.set(0, 0);
        signal.set(0, 1);
        tick(c, 5010);
        assert(c.engine.player.playing);
        motor.disconnect(signal);
        assert(c.engine.stopped && !c.engine.player.playing);
    }
}
