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
unsigned previous = 0, epoch = 0, frame = 0, blocks = 0;
std::mutex poseLock;
Pose head;
double updated = 0;
}

bool failed() { return broken.load(); }
bool enabled() { return (generation.load() & 1) && !failed(); }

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

Block *begin(unsigned char *ram, unsigned size) {
    const unsigned id = generation;
    if (!(id & 1) || broken || !play::session || !ram || size < 0x1800000)
        return nullptr;
    play::Memory m{ram};
    auto state = play::readState(m);
    const unsigned player = m.player(), restore = play::session->restoreEpoch;
    Sources sources{};
    if (!state.mission || !player || m.word(play::guest::Multiplayer) || m.word(play::guest::Coop) ||
        m.leavingLevel() || m.letterboxed(player) || !collect(m, player, sources)) {
        previous = 0;
        return nullptr;
    }
    const bool reset = id != previous || epoch != restore || state.logical - frame > 4;
    Pose pose;
    {
        std::unique_lock lock(poseLock, std::try_to_lock);
        if (lock && head.active && Input::now() - updated < .25)
            pose = head;
    }
    if (!block.prepare(sources, pose)) {
        previous = 0;
        return nullptr;
    }
    if (reset && !mixer.reset()) {
        broken = true;
        return nullptr;
    }
    frame = state.logical;
    epoch = restore;
    previous = id;
    ++blocks;
    return &block;
}

void Block::finish(int *left, int *right) {
    if (!mix(mixer, left, right))
        broken = true;
}

void report() {
    if (generation || broken)
        std::fprintf(stderr, "[spatial] blocks=%u routed=%u audible=%u elevated=%u above=%u below=%u "
                             "peak=%u failed=%d\n",
                     blocks, block.routed, block.audible, block.elevated, block.above, block.below,
                     block.peak, int(failed()));
}
}
