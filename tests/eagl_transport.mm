// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic video registration, FIFO boundaries, save and scene lifetime tests.
#include "EaglLive.hpp"
#include "VideoFrames.hpp"
#include <cassert>

using namespace enhanced::eagl;
namespace transport_tests {
void deferredSave() {
    auto c = std::make_unique<Cache>();
    c->sync(120, 1);
    assert(!c->deferSave(1) && !c->releaseSaves());
    c->recording = 100;
    auto &s = c->stream;
    s.active = s.direct = s.checkRestore = true;
    c->fifo.boundary(true, 0);
    assert(!c->deferSave(32));
    assert(c->deferSave(0) && c->deferSave(1) && c->deferSave(1));
    assert(s.window == 21 && !s.done(20) && s.done(21) && !c->releaseSaves());
    s.historyLive = true;
    assert(!s.done(21));
    c->sync(121, 1);
    assert(c->deferSave(5) && s.window == 21);
    s.historyLive = false;
    assert(s.done(21) && !c->releaseSaves());
    c->fifo.schedule(DrawDone, 0, 0);
    c->fifo.boundary(false, 1);
    s = {};
    assert(!c->releaseSaves() && c->fifo.skip() && !c->releaseSaves());
    c->fifo.advance([](unsigned pc, unsigned) { assert(pc == DrawDone); });
    assert(c->releaseSaves() == 35 && !c->releaseSaves());
    // No save from a previous timeline may overwrite a restored slot.
    s.active = s.direct = true;
    assert(c->deferSave(1));
    c->sync(122, 2);
    assert(!c->pendingSaves && !c->releaseSaves());
    s.active = s.direct = true;
    assert(c->deferSave(2));
    c->sync(10, 2);
    assert(!c->pendingSaves && !c->releaseSaves());
}

void videoSelection() {
    using F = FifoWindow;
    struct Entry {
        std::unique_ptr<int> texture = std::make_unique<int>();
        unsigned addr = 100, native_width = F::Width, native_height = F::Height, memory_stride = F::Stride;
        bool is_xfb_copy = true, is_xfb_container = false, invalidated = false, pending_efb_copy = false;
        bool may_have_overlapping_textures = false, reference_changed = false, locked = false;
        unsigned hash = 81, guest = 81;
        bool IsLocked() const { return locked; }
        unsigned CalculateHash() const { return guest; }
    };
    VideoFrames<Entry> vi;
    unsigned source = 0;
    auto fetch = [&](unsigned tick, unsigned epoch = 7) {
        return vi.find(100, F::Width, F::Height, F::Stride, tick, epoch, source);
    };
    auto older = std::make_shared<Entry>(), other = std::make_shared<Entry>();
    other->addr += F::Size;
    vi.offer(older, 8, 7, 21);
    vi.offer(other, 9, 7, 22);
    assert(older.use_count() == 1 && fetch(8) == older && fetch(9) == older && source == 8);
    assert(!vi.presentation(older));
    older->locked = other->locked = true;
    assert(vi.presentation(older) == 21 && !vi.presentation(other));
    older->locked = other->locked = false;
    assert(fetch(10) == older && !fetch(11) && !fetch(7) && !fetch(9, 8));
    assert(!vi.find(100, 320, F::Height, F::Stride, 9, 7, source));
    assert(!vi.find(100, F::Width, 224, F::Stride, 9, 7, source));
    assert(!vi.find(100, F::Width, F::Height, F::Stride * 2, 9, 7, source));
    auto latest = std::make_shared<Entry>();
    vi.offer(latest, 10, 7, 23);
    assert(fetch(10) == latest && source == 10);
    for (auto flag : {&Entry::locked, &Entry::is_xfb_copy, &Entry::is_xfb_container,
                      &Entry::invalidated, &Entry::pending_efb_copy, &Entry::may_have_overlapping_textures,
                      &Entry::reference_changed}) {
        latest.get()->*flag ^= true;
        assert(!fetch(10)); // never resurrect the older frame
        latest.get()->*flag ^= true;
    }
    ++latest->guest;
    assert(!fetch(10));
    --latest->guest;
    assert(fetch(10));
    latest->locked = true;
    assert(vi.presentation(latest) == 23);
    latest->invalidated = true;
    assert(!vi.presentation(latest));
    latest->invalidated = false;
    latest->texture = std::make_unique<int>();
    assert(!vi.presentation(latest));
    latest->locked = false;
    assert(!fetch(10));
    vi.offer(latest, 10, 7, 24);
    assert(fetch(10));
    assert(!vi.find(100, 1, 1, 1, 10, 7, source));
    latest->locked = true;
    assert(!vi.presentation(latest)); // reference lookup cannot inherit the prior selection
    latest->locked = false;
    assert(fetch(10));
    std::weak_ptr<Entry> weak = latest;
    latest.reset();
    assert(weak.expired() && !fetch(10));
    vi.offer(older, 11, 8, 25);
    vi = {};
    assert(!fetch(11, 8));

    // The final native publication may arrive after BeginFrame released
    // Direct. The VI can still have a read lock when the guest reuses it.
    unsigned weight = 0;
    auto flip = [&](unsigned tick = 15, unsigned epoch = 8, bool empty = true) {
        return vi.fadeFrame(tick, epoch, empty, weight);
    };
    vi.offer(older, 14, 8, 26);
    assert(!flip());
    vi.beginFade(15, 8);
    latest = std::make_shared<Entry>();
    latest->locked = true;
    vi.offer(latest, 15, 8, 27);
    assert(flip() == latest && weight == 43);
    weak = latest;
    latest->invalidated = true;
    latest.reset();
    assert(!weak.expired());
    assert(flip() == weak.lock() && weight == 21);
    assert(weak.expired() && !flip()); // third flip uses cleared EFB
    vi.offer(older, 15, 8, 28);
    for (int i = 0; i < 3; ++i) {
        vi.beginFade(15, 8);
        assert(flip() == older);
        assert(!flip(i == 0 ? 16 : 15, i == 1 ? 9 : 8, i != 2));
        assert(!flip() && older.use_count() == 1); // tick, restore or incompatible copy
    }
    vi.beginFade(15, 8);
    assert(flip() == older);
    vi.referenceDraw();
    assert(!flip() && older.use_count() == 1); // first movie draw wins immediately
    vi.beginFade(17, 8);
    assert(!flip(17)); // stale resolve
    vi.beginFade(15, 8);
    older->texture = std::make_unique<int>();
    assert(!flip()); // backing replaced
    vi.offer(older, 15, 8, 29);
    vi.beginFade(15, 8);
    assert(flip() == older);
    vi = {};
    assert(!flip() && older.use_count() == 1);
}

void scanoutRanges() {
    using F = FifoWindow;
    constexpr unsigned addr = 0x168c500;
    struct Entry {
        unsigned addr, size_in_bytes = F::Size, memory_stride = F::Stride;
        bool is_xfb_copy = true, pending_efb_copy = false;
        bool OverlapsMemoryRange(unsigned start, unsigned bytes) const {
            return addr < start + bytes && addr + size_in_bytes > start;
        }
    };
    Entry older{addr}, neighbor{addr - F::Size}, writer{addr};
    neighbor.is_xfb_copy = false;
    std::vector<std::pair<unsigned, Entry *>> possible;
    auto exclusive = [&] {
        return F::exclusive(addr, std::pair{possible.begin(), possible.end()});
    };
    assert(exclusive());
    possible = {{neighbor.addr, &neighbor}, {addr, &older}, {addr, &writer}};
    assert(exclusive());
    ++neighbor.addr;
    assert(!exclusive()); // a single overlapping byte needs the full cache
    --neighbor.addr;
    ++writer.addr;
    assert(!exclusive());
    --writer.addr;
    writer.pending_efb_copy = true;
    assert(!exclusive());
    writer.pending_efb_copy = false;
    writer.is_xfb_copy = false;
    assert(!exclusive());
    writer.is_xfb_copy = true;
    writer.memory_stride /= 2;
    assert(!exclusive());
    writer.memory_stride = F::Stride;
    writer.size_in_bytes /= 2;
    assert(!exclusive());
}

static void fifoRuns() {
    // Match the CP loop one burst at a time. Check the pointer and
    // remaining distance observed by every signal, not just the totals.
    struct Registers {
        std::atomic<unsigned> CPReadPointer, CPReadWriteDistance, CPEnd;
        std::atomic<unsigned> bFF_BPEnable, CPBreakpoint;
    };
    struct Result {
        std::vector<std::array<uint64_t, 4>> signals;
        unsigned read, distance, entering, leaving, native = 0;
        int ticks;
        uint64_t consumed;
        bool operator==(const Result &) const = default;
    };
    bool combined = false;
    auto run = [&](bool bulk, bool retiring, unsigned start, unsigned stop, int ticks) {
        constexpr unsigned base = 0x8000;
        Registers cp{base + start * 32, 11 * 32, base + 15 * 32, stop < 16, base + stop * 32};
        FifoWindow f;
        f.consumed = uint64_t(UINT32_MAX) - 4;
        f.boundary(true, retiring ? 0 : 1);
        f.schedule(DrawDone, 0, 3);
        f.schedule(DrawSync, 1, 6);
        f.schedule(CopyDisplay, 2, 6);
        if (retiring)
            f.boundary(false, 8);
        Result result{};
        while (ticks >= 0 && cp.CPReadWriteDistance &&
               !(cp.bFF_BPEnable && cp.CPReadPointer == cp.CPBreakpoint)) {
            const unsigned n = bulk ? f.skipBursts(cp, ticks) : unsigned(f.skip());
            if (n) {
                if (!bulk)
                    ticks -= 6;
                combined |= n > 1;
                result.native += n;
                f.advance([&](unsigned pc, unsigned arg) {
                    assert(arg == result.signals.size());
                    result.signals.push_back({pc, f.consumed, cp.CPReadPointer.load(),
                                              cp.CPReadWriteDistance.load()});
                });
            } else {
                ticks -= 13; // stand-in for a reference command
            }
            cp.CPReadPointer = cp.CPReadPointer == cp.CPEnd ? base : cp.CPReadPointer + 32;
            cp.CPReadWriteDistance -= 32;
        }
        result.read = cp.CPReadPointer;
        result.distance = cp.CPReadWriteDistance;
        result.entering = f.entering;
        result.leaving = f.leaving;
        result.ticks = ticks;
        result.consumed = f.consumed;
        return result;
    };
    for (bool retiring : {false, true})
        for (unsigned start : {0u, 9u, 13u, 15u})
            for (unsigned stop = 0; stop <= 16; ++stop)
                for (int ticks : {0, 5, 6, 12, 13, 18, 19, 25, 31, 44, 49, 67, 1000})
                    assert(run(true, retiring, start, stop, ticks) == run(false, retiring, start, stop, ticks));
    assert(combined);
    const auto full = run(true, false, 13, 16, 1000);
    assert(full.native == 10 && full.signals.size() == 3);
    assert(full.signals[0][1] == UINT32_MAX && full.signals[1][1] == uint64_t(UINT32_MAX) + 3);
    assert(full.signals[1][2] == full.signals[2][2] && full.signals[1][3] == 5 * 32);
}

void fifoWindow() {
    fifoRuns();
    std::array<uint8_t, 4096> ram{};
    enhanced::play::Memory mem{ram.data()};
    const unsigned context = Base + 1536, p = context + 56;
    FifoWindow fifo;
    assert(!fifo.compatible(mem, 0) && !fifo.compatible(mem, context));
    mem.put(p + 28, 640.f);
    mem.put(p + 32, 448.f);
    mem.putWord(p + 128, Base + 0x168c500);
    assert(fifo.compatible(mem, context));
    mem.put(p + 28, 320.f);
    assert(!fifo.compatible(mem, context));
    mem.put(p + 28, 640.f);
    mem.putWord(p + 128, Base + 0x17ffffc);
    assert(!fifo.compatible(mem, context));
    assert(!fifo.skip());
    fifo.boundary(true, 2);
    assert(!fifo.skip() && !fifo.skip() && fifo.skip());
    fifo.boundary(true, 3);
    assert(fifo.skip());
    fifo.boundary(false, 3);
    assert(fifo.skip() && fifo.skip() && fifo.skip() && !fifo.skip());
    fifo.boundary(true, 0);
    assert(fifo.skip());
    fifo.boundary(false, 0);
    assert(!fifo.skip());
    // Queue behind two bursts of reference work. No guest event can
    // reach the CPU while the GP breakpoint prevents queue consumption.
    fifo.boundary(true, 2);
    fifo.schedule(DrawDone, 0, 2);
    fifo.schedule(DrawSync, 0x8000, 3);
    fifo.schedule(CopyDisplay, Base, 3);
    std::vector<unsigned> signals;
    auto step = [&] {
        if (fifo.skip())
            fifo.advance([&](unsigned pc, unsigned arg) {
                signals.push_back(pc);
                if (pc == DrawSync) assert(arg == 0x8000);
                if (pc == CopyDisplay) assert(arg == Base);
            });
    };
    step();
    step();
    assert(signals.empty());
    step();
    assert(signals == std::vector<unsigned>{DrawDone});
    fifo.boundary(false, 1);
    step();
    step();
    assert((signals == std::vector<unsigned>{DrawDone, DrawSync, CopyDisplay}));
    assert(fifo.events.empty());
    auto c = std::make_unique<Cache>();
    c->fifo.boundary(true, 2);
    c->fifo.schedule(CopyDisplay, Base, 2);
    c->sync(2, 1);
    assert(c->fifo.events.empty() && !c->fifo.active && !c->fifo.skip());
}

void liveDimensions() {
    enhanced::Session s{};
    for (int scale = 1; scale <= 4; ++scale) {
        s.scale = scale;
        for (int aspect = 0; aspect < 4; ++aspect) {
            s.activeAspect = aspect;
            for (unsigned samples : {1u, 2u, 4u}) {
                const auto size = liveSurface(s, samples, true);
                assert(size.width == 640u * scale && size.height == 448u * scale);
                assert(size.samples == samples && size.trueColor);
            }
        }
    }
}

void testLivePreparation() {
    const Surface small{32, 32, 1}, wide{64, 32, 2};
    std::promise<std::shared_ptr<Scene>> initial;
    Preparation prep{small, initial.get_future()};
    std::shared_ptr<Scene> ready;
    // Neither a pending build nor its eventual stale result can take
    // over a changed target. A failure is distinct from work in flight.
    assert(!prep.start(wide) && prep.target == small);
    assert(!prep.poll(wide, ready) && !ready && prep.target == small);
    initial.set_value(nullptr);
    assert(!prep.poll(wide, ready) && !ready && prep.target == wide);
    assert(prep.job.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    assert(prep.poll(wide, ready) && ready && !prep.job.valid());
    std::promise<std::shared_ptr<Scene>> failed;
    prep.job = failed.get_future();
    failed.set_value(nullptr);
    assert(prep.poll(wide, ready) && !ready && !prep.job.valid());
    // Priming creates one blank target and does not commit to a frame.
    auto &primed = livePreparation();
    assert(primed.start(small) && !primed.start(wide));
    assert(primed.job.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    assert(!primed.start(small) && primed.poll(small, ready) && ready && !primed.job.valid());
}

void liveSequence() {
    assert(directPlay() && captureScene() && sceneReplay() && !isolatedStream());
    auto &owner = localCache();
    owner = std::make_unique<Cache>();
    auto &c = *owner;
    LiveFrame f{200, 2, Base + 64, 1, 3, {1920, 1344, 2}, true, 2};
    c.sync(f.tick, f.epoch);
    c.target = f.target;
    assert(nextFrame(c, f) == Decision::Check);
    f.eligible = false;
    assert(nextFrame(c, f) == Decision::Reference);
    f.eligible = true;
    auto outro = f;
    outro.levelWon = true;
    assert(nextFrame(c, outro) == Decision::Reference);
    auto restart = f;
    restart.leaving = true;
    assert(!restart.levelWon && nextFrame(c, restart) == Decision::Reference);
    armLive(c, f, false);
    auto &r = c.stream;
    r.begun = r.submitted = 1;
    r.draws = r.triangles = 20;
    assert(nextFrame(c, f) == Decision::Continue && !r.direct);
    r.begun = r.submitted = 2;
    assert(nextFrame(c, f) == Decision::TakeOver);
    assert(nextFrame(c, outro) == Decision::Release);
    constexpr unsigned dest = Base + 0x2000;
    static_assert(transport(CopyTexture));
    r.pendingHistory = dest;
    r.copies = 1;
    assert(nextFrame(c, f) == Decision::Release); // no GX request
    r.copyHistory(dest + 32, 0);
    r.copyHistory(dest, 1);
    assert(r.failures == 2 && !r.historyRequests && r.pendingHistory == dest);
    r.failures = 0;
    r.copyHistory(dest, 0);
    assert(!r.pendingHistory && r.historyRequests == 1 && r.historyAddress == dest - Base);
    assert(nextFrame(c, f) == Decision::TakeOver);
    r.copyHistory(dest, 0);
    assert(r.failures == 1 && nextFrame(c, f) == Decision::Release); // duplicate
    r.failures = 0;
    r.copies = 0;
    assert(nextFrame(c, f) == Decision::Release); // no corresponding Metal copy
    r.copies = 1;
    enhanced::Session qualification{};
    enhanced::play::session = &qualification;
    framebufferAccess(0xc8000000, false);
    assert(r.failures == 1 && nextFrame(c, f) == Decision::Release);
    r.failures = 0;
    enhanced::play::session = nullptr;
    c.actorMisses = 1;
    assert(nextFrame(c, f) == Decision::Release);
    c.actorMisses = 0;
    armLive(c, f, true);
    assert(r.direct && !r.submitted && c.live.checked == 2 && !r.done(999999));
    // Start may be sampled by VI while a native frame is in flight.
    // Its last draws belong to that frame, never to the next menu frame.
    enhanced::Session session{};
    session.single = true;
    session.logical = f.tick;
    assert(captureGameplay(session));
    c.phase = Cache::Phase::Drawing;
    session.single = false;
    session.logical = 0;
    session.pausedView = true;
    c.sync(0, f.epoch + 1);
    assert(captureGameplay(session) && c.last == f.tick);
    c.live.stage = Cache::Live::Checking;
    assert(captureGameplay(session));
    c.live.stage = Cache::Live::Retiring;
    assert(!captureGameplay(session));
    c.live.stage = Cache::Live::Playing;
    c.phase = Cache::Phase::Waiting;
    assert(!captureGameplay(session));
    r.begun = r.submitted = r.registered = r.outputs = 600;
    Completions gpu{600, 602};
    assert(!liveErrors(c, gpu));
    enhanced::play::session = &session;
    framebufferAccess(0xc8400000, true);
    assert(liveErrors(c, gpu) && nextFrame(c, f) == Decision::Release);
    enhanced::play::session = nullptr;
    r.failures = 0;
    --gpu.published;
    assert(liveErrors(c, gpu));
    ++gpu.published;
    --gpu.completed;
    assert(liveErrors(c, gpu));
    assert(nextFrame(c, f) == Decision::Continue);
    // Same tick, context, and mission. Only the completion bit changes.
    outro = f;
    outro.levelWon = true;
    assert(nextFrame(c, outro) == Decision::Release && !keepBodies(c, outro, true));
    assert(nextFrame(c, restart) == Decision::Release && !keepBodies(c, restart, true));
    for (unsigned i = 0; i < 9; ++i) {
        auto changed = f;
        switch (i) {
        case 0: changed.eligible = false; break;
        case 1: ++changed.epoch; break;
        case 2: changed.target.samples = 4; break;
        case 3: changed.target.width = 1792; break;
        case 4: --changed.tick; break;
        case 5: ++changed.context; break;
        case 6: ++changed.level; break;
        case 7: ++changed.aspect; break; // same dimensions, new lens
        case 8: changed.target.trueColor = true; break;
        }
        assert(nextFrame(c, changed) == Decision::Release);
    }
    r.immediateMisses = 1;
    assert(nextFrame(c, f) == Decision::Release);
    r.immediateMisses = 0;
    --r.registered;
    assert(nextFrame(c, f) == Decision::Release);
    ++r.registered;
    assert(!keepBodies(c, f, false));
    auto menu = f;
    menu.eligible = false;
    menu.mission = menu.level = 0;
    assert(keepBodies(c, menu, true) && !keepBodies(c, menu, false));
    menu.target.samples = 4;
    assert(!keepBodies(c, menu, true));
    r.historyLive = true;
    assert(c.deferSave(3) && nextFrame(c, f) == Decision::Continue);
    assert(keepBodies(c, f, false));
    auto another = f;
    ++another.level;
    assert(!keepBodies(c, another, false));
    r.historyLive = false;
    assert(nextFrame(c, f) == Decision::Release);
    c.fifo.boundary(true, 0);
    c.sync(0, f.epoch + 1);
    assert(c.fifo.active && r.direct && c.epoch == f.epoch && c.last == f.tick);
    c.fifo.boundary(false, 1);
    c.live.stage = Cache::Live::Retiring;
    assert(!c.releaseSaves() && nextFrame(c, f) == Decision::Reference);
    assert(c.fifo.skip() && nextFrame(c, f) == Decision::Retire);
    c.live = {};
    r = {};
    c.phase = Cache::Phase::Idle;
    assert(nextFrame(c, f) == Decision::Reference);
    // The first reference draw after closing Settings invalidates old
    // motion data. The pending slot must still reach the host.
    c.sync(f.tick + 1, f.epoch + 1);
    assert(c.pendingSaves == (1u << 3));
    assert(c.releaseSaves() == (1u << 3) && nextFrame(c, f) == Decision::Check);
    assert(!c.releaseSaves());
    owner.reset();
}
} // namespace transport_tests
