// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpatialMixer.hpp"

namespace enhanced::audio {
namespace {
// Construct and warm up on the UI thread before publishing to the DSP.
// Once enabled only the DSP touches the Audio Unit, even across toggles.
SpatialMixer mixer;
Block block;
std::atomic<bool> broken{false};
std::atomic<unsigned> generation{0}; // odd while enabled
constexpr unsigned Inactive = ~0u;
unsigned previous = Inactive, epoch = 0, frame = 0, blocks = 0;
bool tail = false;
std::mutex poseLock;
gunfire::Pending pending; // CPU thread only
std::mutex shotLock;
gunfire::History history;

Pose head;
double updated = 0;
}

bool failed() { return broken.load(); }
bool enabled() { return (generation.load() & 1) && !failed(); }
OutputQueue *enhancedOutput() {
    // The single output callback owns this policy. Opening a stream
    // starts in prebuffering mode, including after a device reconnect.
    static OutputQueue queue;
    return play::session ? &queue : nullptr;
}

PeakLimiter *outputLimiter() {
    // DSP thread only. This stage covers Enhanced stereo as well as headphones.
    static PeakLimiter limiter;
    static const Session *owner = nullptr;
    static unsigned restore = 0;
    auto *session = play::session;
    if (!session) {
        owner = nullptr;
        return nullptr;
    }
    const unsigned current = session->restoreEpoch;
    if (owner != session || restore != current) {
        limiter = {};
        owner = session;
        restore = current;
    }
    return &limiter;
}

void enable(bool on) {
    if (on == enabled() || failed())
        return;
    if (!generation && (!mixer.init() || !mixer.render() || !mixer.reset())) {
        broken = true;
        return;
    }
    ++generation;
}

void publish(Pose pose) {
    std::lock_guard lock(poseLock);
    head = pose;
    updated = Input::now();
}

void gunfire::observe(play::Memory m, unsigned pc, unsigned lr, unsigned sp, unsigned arg,
                      unsigned listener, unsigned event) {
    if (!play::session || !enabled() ||
        (pc == Azimuth && lr != FireBullet.azimuthReturn && lr != FireAllGuns.azimuthReturn))
        return;
    const unsigned player = m.player();
    if (!player || m.word(play::guest::Multiplayer) || m.word(play::guest::Coop))
        return;
    const Context ctx{player, play::session->restoreEpoch, generation, m.progress().level};
    const unsigned tick = m.word(play::guest::LogicalFrame);
    if (pc == Azimuth) {
        pending.capture(m, ctx, tick, sp, lr, arg, listener);
    } else if (pc == Scheduled) {
        const Shot shot = pending.finish(m, ctx, tick, sp, event, arg);
        if (shot.id) {
            std::lock_guard lock(shotLock);
            history.add(ctx, shot);
        }
    }
}

Block *begin(unsigned char *ram, unsigned size) {
    const unsigned id = generation;
    if (!play::session || !ram || size < 0x1800000) {
        previous = Inactive;
        return nullptr;
    }
    const bool headphones = (id & 1) && !broken;
    const auto output = headphones ? Output::Headphones : Output::Stereo;
    play::Memory m{ram};
    auto state = play::readState(m);
    const unsigned player = m.player(), restore = play::session->restoreEpoch;
    Sources sources{};
    gunfire::History snapshot;
    if (headphones) {
        std::unique_lock lock(shotLock, std::try_to_lock);
        if (lock && history.context == gunfire::Context{player, restore, id, m.progress().level})
            snapshot = history;
    }
    if (!state.mission || !player || m.word(play::guest::Multiplayer) || m.word(play::guest::Coop) ||
        m.leavingLevel() || m.letterboxed(player) || !collect(m, player, sources, &snapshot, output)) {
        previous = Inactive;
        return nullptr;
    }
    const bool reset = id != previous || epoch != restore || state.logical - frame > 4;
    Pose pose;
    if (headphones) {
        std::unique_lock lock(poseLock, std::try_to_lock);
        if (lock && head.active && Input::now() - updated < .25)
            pose = head;
    }
    // A final impulse can emerge in the next 5 ms pass. With no remaining
    // sources, route nothing and let silence() drain the last active filters
    // exactly once. Never carry their output across a discontinuity.
    if (reset)
        for (auto &bus : block.buses)
            bus.used = false;
    const bool drain = headphones && tail && !reset;
    tail = false;
    if (!block.prepare(sources, pose, output) && !drain) {
        previous = Inactive;
        return nullptr;
    }
    if (headphones && reset && !mixer.reset()) {
        broken = true;
        return nullptr;
    }
    frame = state.logical;
    epoch = restore;
    previous = id;
    if (headphones)
        ++blocks;
    return &block;
}

void Block::finish(int *left, int *right) {
    fade();
    if (output == Output::Stereo)
        return stereo(left, right);
    if (!mix(mixer, left, right))
        broken = true;
    else
        tail = std::any_of(buses.begin(), buses.end(), [](const auto &bus) { return bus.used; });
}

void report() {
    if (generation || broken)
        std::fprintf(stderr, "[spatial] blocks=%u routed=%u audible=%u elevated=%u above=%u below=%u "
                             "peak=%u failed=%d\n",
                     blocks, block.routed, block.audible, block.elevated, block.above, block.below,
                     block.peak, int(failed()));
}
}
