// SPDX-License-Identifier: GPL-3.0-or-later
// No game data, audio device or Apple frameworks required.
#include "AudioOutput.hpp"
#include <cassert>
#include <climits>
#include <random>

namespace {
using namespace enhanced::audio;
constexpr unsigned Frames = 160;

void buffering() {
    constexpr double gc = 108000000. / 3372;
    assert(OutputQueue::supported(gc, 48000, 512, 20));
    assert(OutputQueue::supported(32000, 48000, 256, 20));
    assert(!OutputQueue::supported(48000, 48000, 512, 20));
    assert(!OutputQueue::supported(gc, 44100, 512, 20));
    assert(!OutputQueue::supported(gc, 48000, 1024, 20));
    assert(!OutputQueue::supported(gc, 48000, 512, 30));
    OutputQueue policy;
    assert(policy.target(16, true, 512) == 16);
    for (unsigned i = 0; i < 46; ++i)
        assert(policy.target(12, false, 512) == 16);
    for (unsigned i = 0; i < 100; ++i)
        policy.target(12, false, 512);
    assert(policy.target(9, false, 512) == 9);
    assert(policy.target(5, false, 512) == 16);
    assert(policy.target(14, false, 512) == 16);
    // Account for playback time, independent of callback count.
    OutputQueue smaller;
    policy = {};
    for (unsigned i = 0; i < 200; ++i) {
        smaller.target(10, false, 256);
        double half = smaller.target(10, false, 256);
        assert(std::abs(policy.target(10, false, 512) - half) < 1.e-9);
    }
    assert(policy.target(2, true, 512) == 16);
}

// Model 128-sample producer hops against 48 kHz output. Deliver one
// batch a video frame late, followed by the pending batch. A smaller
// reserve must survive this without a skipped or repeated hop.
void jitter(unsigned frames) {
    constexpr double hop = 128. / (108000000. / 3372);
    const double interval = frames / 48000.;
    OutputQueue policy;
    double consumed = 0, rate = 1;
    bool backedOff = false;
    for (unsigned i = 0; i * interval < 22; ++i) {
        const double now = i * interval;
        const double delivered = now >= 10 && now < 10 + 1. / 60 ? 10 : now;
        const int queued = 16 + int(delivered / hop) - int(consumed / hop);
        assert(queued >= 2 && queued <= int(OutputQueue::Capacity));
        double target = policy.target(queued, i == 0, frames);
        assert(target >= 9 && target <= 16);
        if (now > 9 && now < 10)
            assert(queued <= 11);
        if (now > 10 && now < 11 && target == 16)
            backedOff = true;
        const double desired = OutputQueue::rate((queued - target) / target);
        rate += .1 * (desired - rate);
        assert(rate >= .98 && rate <= 1.01);
        consumed += interval * rate;
    }
    assert(backedOff && policy.target(9, false, frames) == 9);
}

void levels() {
    PeakLimiter limiter;
    constexpr int ceiling = PeakLimiter::Ceiling;
    constexpr unsigned lag = PeakLimiter::Lookahead;
    for (int i = -48000; i <= 48000; ++i) {
        float l = i, r = -i * .5f;
        protectOutput(l, r);
        assert(std::abs(l) < 32766 && l == -2 * r);
        if (std::abs(i) <= 32000)
            assert(l == i);
    }
    for (unsigned i = 0; i < Frames * 2; ++i) {
        int sample = int(i) - 100;
        auto out = limiter.process(sample, 2 * sample);
        const int expected = i < lag ? 0 : sample - int(lag);
        assert(out.left == expected && out.right == 2 * expected);
    }
    int last = 0;
    for (unsigned i = 1; i < 32000; ++i) {
        int a = i == Frames - 1 ? 100000 : 2000;
        auto out = limiter.process(a, -a / 2);
        if (i > lag) {
            assert(std::abs(out.left + 2 * out.right) <= 1);
            if (i == Frames - 1 + lag)
                assert(out.left == ceiling);
            else if (i > lag + 1 && i != Frames + lag)
                assert(std::abs(out.left - last) <= 47); // smooth attack and release
        }
        last = out.left;
    }
    assert(last == 2000);
    // A sustained peak followed by a slightly quieter one during release
    // must never escape the sliding window. Exercise both polarities.
    for (int i = 0; i < 4800; ++i) {
        auto out = limiter.process(100000 - i, i % 2 ? -50000 : 50000);
        assert(std::abs(out.left) <= ceiling && std::abs(out.right) <= ceiling);
    }
    std::mt19937 random(17);
    std::uniform_int_distribution<int> wide(INT_MIN, INT_MAX);
    for (int i = 0; i < 100000; ++i) {
        auto out = limiter.process(i % 2 ? INT_MIN : wide(random), wide(random));
        assert(std::abs(out.left) <= ceiling && std::abs(out.right) <= ceiling);
    }
}

// A sustained tone above full scale should keep its shape and stereo
// image. This compares to a level-matched reference after the attack.
void tone() {
    PeakLimiter limiter;
    for (int i = 0; i < 32000; ++i) {
        auto wave = [](int n) { return std::sin(6.283185307179586 * (n % 32) / 32); };
        int original = std::lround(80000 * wave(i));
        auto out = limiter.process(original, -original / 4);
        if (i >= 64) {
            assert(std::abs(out.left - PeakLimiter::Ceiling * wave(i)) < 1);
            assert(std::abs(out.left + 4 * out.right) <= 4);
        }
    }
}
}

int main() {
    buffering();
    assert(OutputQueue::rate(-2) == .98 && OutputQueue::rate(1) == 1.01);
    jitter(256);
    jitter(512);
    levels();
    tone();
}
