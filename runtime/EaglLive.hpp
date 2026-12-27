// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Eagl.hpp"
#include <chrono>
#include <future>

namespace enhanced::eagl {
// Match the game's raster grid before the VI applies the display aspect.
// The wider lens and HUD placement already account for the chosen aspect.
// Using the window ratio here changes sample locations, mip levels and blur.
inline Surface liveSurface(const Session &s, unsigned samples, bool trueColor) {
    const int scale = s.scale.load();
    return {FifoWindow::Width * scale, FifoWindow::Height * scale, samples, trueColor};
}

// Only the blank surface and pipelines can cross this boundary. The
// worker never owns guest memory, a live pose, or the display queue.
// Poll at BeginFrame, keeping reference rendering while Metal compiles.
struct Preparation {
    Surface target{};
    std::future<std::shared_ptr<Scene>> job;
    // Prime before the first eligible gameplay frame. Never overwrite a
    // running future (its destructor would block the emulation thread).
    bool start(Surface requested) {
        if (job.valid())
            return false;
        try {
            job = std::async(std::launch::async, prepareDisplay, requested);
            target = requested;
            return true;
        } catch (const std::exception &) {
            return false;
        }
    }
    bool poll(Surface requested, std::shared_ptr<Scene> &out) {
        try {
            if (job.valid()) {
                if (job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    return false;
                auto scene = job.get();
                if (target == requested) {
                    out = std::move(scene);
                    return true;
                }
            }
            if (start(requested))
                return false;
        } catch (const std::exception &) {
            // An exception from the worker counts as a failed preparation.
        }
        out.reset();
        return true;
    }
};

inline Preparation &livePreparation() {
    static thread_local Preparation preparation;
    return preparation;
}

struct LiveFrame {
    unsigned tick, epoch, context, mission, level;
    Surface target;
    bool eligible;
    int aspect; // A framing change invalidates history even when the size stays the same.
    bool levelWon = false;
    bool leaving = false;

    // Restart and the epilogue can both flip while still in a mission.
    bool ending() const { return levelWon || leaving; }
    bool gameplay() const { return eligible && !ending(); }
};

enum class Decision { Reference, Check, TakeOver, Continue, Release, Retire };

// Called only at RenderContext::BeginFrame. Never hand half a command to
// the reference decoder. A change of video state is handled independently
// by the state loader, which replaces the FIFO and the entire cache.
inline Decision nextFrame(const Cache &c, const LiveFrame &f) {
    using L = Cache::Live;
    const auto &run = c.stream;
    if (c.live.stage == L::Retiring)
        return c.fifo.leaving || !c.fifo.events.empty() ? Decision::Reference : Decision::Retire;
    if (c.live.stage == L::Off)
        return f.gameplay() && !c.live.cooldown && !c.pendingSaves && c.phase == Cache::Phase::Idle ?
               Decision::Check : Decision::Reference;
    if (!f.gameplay() || c.epoch != f.epoch || f.tick < c.last || c.target != f.target || c.live.aspect != f.aspect ||
        c.live.context != f.context || c.live.mission != f.mission || c.live.level != f.level ||
        c.phase != Cache::Phase::Waiting || run.begun != run.submitted || !run.submitted ||
        run.pendingHistory || run.historyRequests != run.copies ||
        run.failures || run.skipped || run.immediateMisses || c.actorMisses ||
        c.particleMisses || c.meshMisses || run.differences)
        return Decision::Release;
    if (c.live.stage == L::Checking)
        return run.submitted >= 2 && run.draws && run.triangles ? Decision::TakeOver : Decision::Continue;
    if ((c.pendingSaves && !run.historyLive) || run.outputs != run.registered)
        return Decision::Release;
    return Decision::Continue;
}

// Start and an in-game save both release Direct while the same area
// remains loaded. A different target can require incompatible pipelines.
inline bool keepBodies(const Cache &c, const LiveFrame &f, bool paused) {
    if (c.live.stage != Cache::Live::Playing || c.target != f.target || f.tick < c.last)
        return false;
    return !f.ending() && (paused || (c.pendingSaves && f.eligible && f.mission == c.live.mission &&
                                    f.level == c.live.level));
}

// GPU completion totals include the qualification frames. None of
// those textures should have been published to the video interface.
inline unsigned liveErrors(const Cache &c, const Completions &gpu) {
    const auto &r = c.stream;
    return r.failures + r.skipped + r.immediateMisses + c.meshMisses + c.actorMisses +
           c.particleMisses + gpu.failed + r.differences + (r.begun != r.submitted) +
           (r.submitted + c.live.checked != gpu.completed) +
           (r.direct && (r.submitted != r.registered || r.registered != gpu.published));
}

inline void armLive(Cache &c, const LiveFrame &f, bool direct) {
    c.live = {direct ? Cache::Live::Playing : Cache::Live::Checking,
              f.context, f.mission, f.level};
    c.live.aspect = f.aspect;
    c.live.checked = direct ? c.stream.submitted : 0;
    c.phase = Cache::Phase::Waiting;
    c.recording = c.last = f.tick;
    c.actorMisses = c.particleMisses = c.meshMisses = c.staticDraws = 0;
    c.stream = {};
    c.stream.window = ~0u;
    c.stream.active = true;
    c.stream.direct = direct;
    c.stream.submissionsAtStart = c.stats.submitted;
}
} // namespace enhanced::eagl
