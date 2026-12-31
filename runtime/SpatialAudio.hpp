// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AudioOutput.hpp"
#include "SpatialSources.hpp"

namespace enhanced::audio {
// AX always produces five milliseconds of dry stereo at 32 kHz. Leave
// surround, sends, ramps, stream decoding and the final mix in AX.
constexpr unsigned Frames = 160, Buses = layout::DriverChannels;
using Samples = std::array<float, Frames>;

struct Block {
    struct Bus {
        Direction direction;
        bool used = false;
        std::array<int, Frames> left{}, right{};
    };
    std::array<Bus, Buses> buses;
    std::array<unsigned, layout::AXVoices> channels;
    unsigned routed = 0, audible = 0, elevated = 0, above = 0, below = 0, peak = 0;
    bool prepare(const Sources &sources, Pose pose) {
        // One filter per driver channel. Preserve its history regardless of
        // AX list order, even when all the other voices start or stop.
        for (auto &bus : buses)
            bus.used = false;
        channels.fill(Buses);
        unsigned count = 0;
        for (unsigned i = 0; i < sources.size(); ++i) {
            const auto &s = sources[i];
            if (s.present && !s.duplicate && s.channel < Buses) {
                channels[i] = s.channel;
                buses[s.channel].direction = pose.apply(s.direction);
                ++count;
            }
        }
        peak = std::max(peak, count);
        return count != 0;
    }
    void route(unsigned address, int *&left, int *&right) {
        unsigned index = axIndex(address);
        if (index == layout::AXVoices || channels[index] == Buses)
            return;
        auto &bus = buses[channels[index]];
        if (bus.used)
            return;
        bus.used = true;
        bus.left.fill(0);
        bus.right.fill(0);
        left = bus.left.data();
        right = bus.right.data();
        ++routed;
    }
    template<class Mixer>
    bool mix(Mixer &mixer, int *left, int *right) {
        bool ok = true;
        for (unsigned i = 0; i < Buses; ++i) {
            auto &bus = buses[i];
            auto &input = mixer.inputs[i];
            if (!bus.used) {
                ok &= mixer.silence(i);
                continue;
            }
            ok &= mixer.point(i, bus.direction);
            bool signal = false;
            for (unsigned j = 0; j < Frames; ++j) {
                // Only single-channel sources qualify. Recover their signed
                // constant-power level after the game's attenuation and fades.
                float l = bus.left[j], r = bus.right[j];
                signal |= l != 0 || r != 0;
                input[j] = std::copysign(std::sqrt(l * l + r * r), l + r) / 32768.f;
            }
            if (signal) {
                ++audible;
                above += bus.direction.elevation > 5;
                below += bus.direction.elevation < -5;
                elevated += std::abs(bus.direction.elevation) > 5;
            }
        }
        if (ok && mixer.render()) {
            for (unsigned j = 0; j < Frames; ++j) {
                left[j] += int(std::lround(32768.f * mixer.left[j]));
                right[j] += int(std::lround(32768.f * mixer.right[j]));
            }
            return true;
        }
        // Commit only a complete block. On failure restore the unaltered
        // original contribution exactly once, including the stereo pan.
        for (auto &bus : buses)
            if (bus.used)
                for (unsigned j = 0; j < Frames; ++j) {
                    left[j] += bus.left[j];
                    right[j] += bus.right[j];
                }
        return false;
    }
    void finish(int *left, int *right);
};

Block *begin(unsigned char *ram, unsigned size);
PeakLimiter *outputLimiter();
void enable(bool on);
bool enabled();
bool failed();
void publish(Pose pose);
void report();
}
