// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace enhanced::perf {
// The render path and compiler workers may run concurrently. Record completed
// work only. Never flush a queue or wait for a GPU timestamp for diagnostics.
inline bool enabled = false; // immutable after runtime startup
struct Activity {
    uint64_t waits = 0, drawable = 0, compile = 0, gpu = 0, builds = 0;
};
inline thread_local Activity local;
inline std::atomic<uint64_t> completedGPU{0}, shaderBuilds{0};

struct Timer {
    using Clock = std::chrono::steady_clock;
    uint64_t &counter;
    Clock::time_point start;
    explicit Timer(uint64_t &us)
        : counter(us), start(enabled ? Clock::now() : Clock::time_point{}) {}
    ~Timer() {
        if (enabled) {
            counter +=
                std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
            if (&counter == &local.compile)
                shaderBuilds.fetch_add(1, std::memory_order_relaxed);
        }
    }
};

inline void completed(double seconds) {
    if (seconds > 0 && seconds < 60)
        completedGPU.fetch_add(uint64_t(seconds * 1e6), std::memory_order_relaxed);
}

inline Activity activity() {
    Activity a = local;
    local = {};
    a.gpu = completedGPU.exchange(0, std::memory_order_relaxed);
    a.builds = shaderBuilds.exchange(0, std::memory_order_relaxed);
    return a;
}
} // namespace enhanced::perf
