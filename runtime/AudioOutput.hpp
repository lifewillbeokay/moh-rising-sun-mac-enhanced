// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace enhanced::audio {
// One DMA granule advances 128 samples, or 4 ms at the game's 32 kHz.
// Keep the original startup reserve after a gap. Only approach the
// shorter target once the producer can supply consecutive callbacks.
struct OutputQueue {
    static constexpr std::size_t Capacity = 22; // 88 ms, including catch-up bursts
    double stable = 0;

    static bool supported(double inputHz, double outputHz, std::size_t frames, std::size_t capacity) {
        // GC derives ~32028 Hz from the video clock (108 MHz / 3372).
        return std::abs(inputHz - 32000) < 32 && outputHz == 48000 && frames > 0 && frames <= 576 &&
               capacity == 20;
    }
    double target(std::size_t queued, bool starting, std::size_t frames) {
        if (starting || queued <= 5)
            stable = 0;
        else
            stable = std::min(1.5, stable + frames / 48000.);
        return 16 - 7 * std::max(0., stable - .5);
    }
    static double rate(double error) {
        // Avoid a noticeable pitch rise while drawing down the reserve.
        // Keep the full slowdown range available near starvation.
        return std::clamp(1. + .02 * error, .98, 1.01);
    }
};

OutputQueue *enhancedOutput();

// Legacy save states can already contain full-scale DMA samples. Soften
// overshoots after resampling, leaving room for the quantizer's +/-1 error.
inline void protectOutput(float &left, float &right) {
    constexpr float knee = 32000, margin = 765;
    const float peak = std::max(std::abs(left), std::abs(right));
    if (peak > knee) {
        const float excess = peak - knee;
        const float scale = (knee + excess / (1 + excess / margin)) / peak;
        left *= scale;
        right *= scale;
    }
}

// The AX output is still wide here, including effects returns. Keep some
// headroom for the 32 to 48 kHz interpolator after 16-bit conversion.
struct PeakLimiter {
    static constexpr unsigned Lookahead = 32; // 1 ms at 32 kHz
    static constexpr int Ceiling = 27500;
    struct Pair { int left, right; };
    struct Tap { Pair sample{}; double gain = 1, limit = 1; };
    std::array<Tap, Lookahead> delay{};
    unsigned cursor = 0, hold = 0;
    double gain = 1, sum = Lookahead;

    Pair process(int left, int right) {
        const double peak = std::max(std::abs(double(left)), std::abs(double(right)));
        auto &tap = delay[cursor];
        tap.limit = peak > Ceiling ? Ceiling / peak : 1;
        double allowed = 1;
        for (const auto &t : delay)
            allowed = std::min(allowed, t.limit);
        if (allowed < gain) {
            gain = allowed;
            hold = 320; // hold 10 ms across neighboring peaks
        } else if (hold) {
            --hold;
        } else {
            gain = std::min(allowed, gain + (1 - gain) / 2560); // 80 ms release
        }
        // The same moving average controls both ears. Every gain in the
        // window must respect the delayed peak, even across AX passes.
        const double scale = sum / Lookahead;
        const auto sample = tap.sample;
        sum += gain - tap.gain;
        tap.sample = {left, right};
        tap.gain = gain;
        cursor = (cursor + 1) % Lookahead;
        return {int(std::lround(sample.left * scale)), int(std::lround(sample.right * scale))};
    }
};
}
