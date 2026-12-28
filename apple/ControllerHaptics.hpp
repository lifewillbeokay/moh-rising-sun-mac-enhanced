// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Rumble.hpp"
#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>

// The controller and its engine belong to the main thread. Framework
// callbacks can arrive after a disconnect or after a newer engine starts.
@interface RSMotor : NSObject
@property(nonatomic, strong) CHHapticEngine *engine;
@property(nonatomic, strong) id<CHHapticPatternPlayer> player;
@property(nonatomic) BOOL started;
- (void)detach;
- (void)attach:(GCController *)pad;
- (BOOL)start:(float)gain;
- (void)stop;
@end

@implementation RSMotor
- (void)stop {
    [_player stopAtTime:CHHapticTimeImmediate error:nil];
    _player = nil;
}
- (void)detach {
    [self stop];
    _started = NO;
    [_engine stopWithCompletionHandler:nil];
    _engine = nil;
}
- (void)attach:(GCController *)pad {
    [self detach];
    if (!pad || pad.snapshot || !pad.haptics)
        return;
    CHHapticEngine *engine = [pad.haptics createEngineWithLocality:GCHapticsLocalityDefault];
    if (!engine)
        return;
    _engine = engine;
    __weak RSMotor *owner = self;
    __weak CHHapticEngine *weakEngine = engine;
    void (^invalidate)(void) = ^{
        dispatch_async(dispatch_get_main_queue(), ^{
            RSMotor *strong = owner;
            if (strong.engine && strong.engine == weakEngine)
                [strong detach];
        });
    };
    engine.resetHandler = invalidate;
    engine.stoppedHandler = ^(CHHapticEngineStoppedReason) {
        invalidate();
    };
    [engine startWithCompletionHandler:^(NSError *error) {
        dispatch_async(dispatch_get_main_queue(), ^{
            RSMotor *strong = owner;
            if (!strong.engine || strong.engine != weakEngine)
                return;
            if (error)
                [strong detach];
            else
                strong.started = YES;
        });
    }];
}
- (BOOL)start:(float)gain {
    [self stop];
    if (!_started)
        return NO;
    NSError *error = nil;
    CHHapticEventParameter *intensity =
        [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity
                                                      value:gain];
    CHHapticEvent *event =
        [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                      parameters:@[ intensity ]
                                    relativeTime:0
                                        duration:1.0];
    CHHapticPattern *pattern =
        [[CHHapticPattern alloc] initWithEvents:@[ event ] parameters:@[] error:&error];
    if (pattern && !error)
        _player = [_engine createPlayerWithPattern:pattern error:&error];
    if (!_player || error || ![_player startAtTime:CHHapticTimeImmediate error:&error]) {
        [self detach];
        return NO;
    }
    return YES;
}
@end

namespace enhanced::rumble {
struct AppleSink {
    RSMotor *motor = [RSMotor new];
    bool ready() const { return motor.started; }
    void stop() { [motor stop]; }
    bool start(float gain) { return [motor start:gain]; }
    ~AppleSink() { [motor detach]; }
};

struct ControllerMotor {
    Bridge gate;
    AppleSink sink;
    uint64_t nextAttempt = 0;

    void disconnect(const Signal &signal) {
        gate.clear(signal, sink);
        [sink.motor detach];
        nextAttempt = 0;
    }
    void update(const Signal &signal, State state, uint64_t ms, GCController *pad) {
        // Delay engine creation until play. Never open a device in a test.
        // A failed or interrupted engine may recover on a later game tick.
        if (pad && state.allowed() && !sink.motor.engine && ms >= nextAttempt) {
            nextAttempt = ms + 5000;
            [sink.motor attach:pad];
        }
        gate.tick(signal, state, ms, sink);
    }
};
} // namespace enhanced::rumble
