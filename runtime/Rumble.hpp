// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

namespace enhanced::rumble {
constexpr int DefaultStrength = 50;

// The SI thread repeats the same level every poll. Only transitions matter.
// The low bit is the current motor level. The counter also distinguishes
// OFF -> ON between two UI ticks from an uninterrupted ON.
class Signal {
    std::atomic<uint64_t> sequence{0};

public:
    bool set(int port, double power) {
        if (port != 0)
            return false;
        auto prev = snapshot();
        while ((prev & 1) != (power > 0)) {
            if (sequence.compare_exchange_weak(prev, prev + 1, std::memory_order_relaxed))
                return true;
        }
        return false;
    }
    uint64_t snapshot() const { return sequence.load(std::memory_order_relaxed); }
};

struct State {
    bool focused, paused, testing;
    unsigned restore, update;
    int strength;

    bool allowed() const { return focused && !paused && !testing && strength > 0; }
};

// Main thread only. Drain old levels on device changes and during pauses.
// Playback always needs a new game command after a stop or engine failure.
class Bridge {
    uint64_t last = 0, lastProgress = 0, lastStart = 0, firstStart = 0;
    unsigned restore = 0, update = 0;
    int applied = 0;
    bool enabled = false;

    template<class Sink> void stop(Sink &sink) {
        if (applied)
            sink.stop();
        applied = 0;
    }

public:
    template<class Sink> void clear(const Signal &signal, Sink &sink) {
        stop(sink);
        last = signal.snapshot();
        enabled = false;
    }
    template<class Sink> void tick(const Signal &signal, State state, uint64_t ms, Sink &sink) {
        if (update != state.update || restore != state.restore) {
            update = state.update;
            lastProgress = ms;
        }
        const bool allow = state.allowed() && sink.ready() && ms - lastProgress < 250;
        if (!allow || restore != state.restore || !enabled) {
            clear(signal, sink);
            restore = state.restore;
            enabled = allow;
            return;
        }
        const auto current = signal.snapshot();
        if (current != last) {
            stop(sink);
            last = current;
            firstStart = ms;
        } else if (!applied) {
            return;
        }
        if (!(current & 1) || ms - firstStart >= 20000) {
            stop(sink);
            return;
        }
        // Renew the one-second event early for a sustained motor command.
        // If AppKit stalls, the event still ends on its own.
        const int gain = std::min(state.strength, 100);
        if (applied == gain && ms - lastStart < 800)
            return;
        stop(sink);
        if (sink.start(gain / 100.f)) {
            applied = gain;
            lastStart = ms;
        }
    }
};
}
