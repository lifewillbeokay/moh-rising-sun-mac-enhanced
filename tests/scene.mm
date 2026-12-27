// SPDX-License-Identifier: GPL-3.0-or-later
#include "NativeSceneMetal.hpp"
#include <cassert>

using namespace enhanced;
using namespace enhanced::motion;

static void layoutTests() {
    const ScreenRect full{0, 0, 1920, 1344};
    auto fit = [&](int width, int height, float lens, float vi = 4.f / 3.f) {
        auto result = screenLayout(full, width, height, 3, vi, lens);
        assert(result && result->source == full && result->target == result->viewport);
        return *result;
    };
    // Window bars follow the lens, not the storage ratio. Place an odd
    // extra border pixel on the left or top as in the original presenter.
    assert((fit(1921, 1080, 0).target == ScreenRect{241, 0, 1681, 1080}));
    assert((fit(1920, 1080, 16.f / 10).target == ScreenRect{96, 0, 1824, 1080}));
    assert((fit(1440, 839, 16.f / 9).target == ScreenRect{0, 15, 1440, 825}));
    assert((fit(2100, 1080, 21.f / 9).target == ScreenRect{0, 90, 2100, 990}));
    auto narrow = fit(1280, 960, 0, 1.25f);
    assert((narrow.target == ScreenRect{40, 0, 1240, 960}));
    assert(std::abs(narrow.inputScale - .9375f) < 1e-6f);
    auto snap = fit(1920, 1344, 0, 1917.f / 1344);
    assert(snap.target == full);
    assert(fit(1920, 1344, 0, 1916.f / 1344).target.width() == 1916);
    auto trimmed = screenLayout(full, 1280, 720, 3, 1.4f, 16.f / 9, {1, 2, 3, 4});
    assert((trimmed && trimmed->source == ScreenRect{3, 6, 1911, 1332}));
    assert((trimmed->target == ScreenRect{0, 0, 1280, 720}));
    auto horizontal = screenLayout(full, 1600, 1200, 3, 1.6f, 0, {}, true);
    assert((horizontal && horizontal->viewport == ScreenRect{-160, 0, 1760, 1200}));
    assert((horizontal->source == ScreenRect{160, 0, 1760, 1344}));
    assert((horizontal->target == ScreenRect{0, 0, 1600, 1200}));
    auto vertical = screenLayout(full, 1600, 1200, 3, 1.f, 0, {}, true);
    assert((vertical && vertical->source == ScreenRect{0, 168, 1920, 1176}));
    auto smaller = screenLayout(full, 1280, 960, 3, 4.f / 3.f, 0, {80, 0, 80, 0});
    assert((smaller && smaller->target == ScreenRect{160, 0, 1120, 960}));
    assert(!screenLayout(full, 0, 720, 3, 1.f, 0));
    assert(!screenLayout(full, 1280, 720, 0, 1.f, 0));
    assert(!screenLayout(full, 1280, 720, 3, NAN, 0));
    assert(!screenLayout(full, 1280, 720, 3, 1.f, INFINITY));
    assert(!screenLayout(full, 1280, 720, 3, 1.f, 0, {-1, 0, 0, 0}));
    assert(!screenLayout(full, 1280, 720, 3, 1.f, 0, {320, 0, 320, 0}));
    assert(!screenLayout(full, 1280, 720, 3, 1.f, 0, {0, 0, 0, INT_MAX}));
    assert(!screenLayout({0, 0, 0, 0}, 1280, 720, 3, 1.f, 0));
}

static void deadlineTests() {
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    Clock::duration history{};
    auto due = Clock::time_point{} + 1s;
    assert(screenDeadline(due - 4ms, due, history, false, false) == due);
    assert(history == -4ms);
    assert(screenDeadline(due - 8ms, due, history, true, false) == due - 8ms);
    assert(history == -8ms);
    assert(screenDeadline(due - 18ms, due, history, false, true) == due - 8100us);
    assert(screenDeadline(due + 1ms, due, history, true, true) == due - 4050us);
    assert(screenDeadline(due + 1ms, due, history, false, false) == due);
    assert(history == 0ms);
}

static void backlog() {
    // A later slot can still be waiting for a drawable. The first one
    // must be reusable immediately after its final read is submitted.
    Slot slots[2];
    auto worker = dispatch_queue_create("test.scene.backlog", DISPATCH_QUEUE_SERIAL);
    auto gate = dispatch_semaphore_create(0);
    slots[0].busy = slots[1].busy = true;
    Slot *first = slots;
    dispatch_async(worker, ^{
        first[0].readSubmitted();
        dispatch_semaphore_wait(gate, DISPATCH_TIME_FOREVER);
        first[1].readSubmitted();
    });
    slots[0].waitForRead();
    assert(!slots[0].busy && slots[1].busy);
    dispatch_semaphore_signal(gate);
    slots[1].waitForRead();
    dispatch_sync(worker, ^{});
    dispatch_release(gate);
    dispatch_release(worker);
}

static void queueTests() {
    using Drift = RefreshDrift;
    for (bool shorten : {false, true}) {
        Drift drift;
        double lead = .109;
        unsigned trims = 0, adds = 0;
        // After a restore, drain the excess, then compensate for 59.94 Hz
        // drift on a 60 Hz screen. Re-reading a callback never counts twice.
        for (unsigned i = 1; i <= 5020; ++i) {
            const Presented sample{i, 1, lead};
            auto action = drift.adjust(sample, i + 2, 1, true, shorten);
            assert(drift.adjust(sample, i + 2, 1, true, shorten) == Drift::Keep);
            if (action == Drift::Trim) {
                assert(i == 4 + 12 * trims);
                lead -= 1. / 60;
                ++trims;
            } else if (action == Drift::Add) {
                lead += 1. / 60;
                ++adds;
            }
            if (i > 32)
                assert(lead > .049 && lead <= (shorten ? 4.25 : 5.) / 60);
            lead -= Cadence::period - 2. / 60;
        }
        assert(trims == (shorten ? 3u : 2u) && adds >= 9 && adds <= 10);
        assert(drift.earlyTrim == (shorten ? 30u : 0u));
        for (double bound : {3. / 60, (shorten ? 4.25 : 5.) / 60}) {
            Drift atBound;
            for (unsigned i = 1; i <= 8; ++i)
                assert(atBound.adjust({i, 1, bound}, i + 2, 1, true, shorten) == Drift::Keep);
        }
    }

    // A stale, missing or cross-load timestamp interrupts a potential trim.
    for (Presented bad : {Presented{9, 7, .075}, {15, 8, .075}, {15, 7, 0}, {15, 7, .250}}) {
        Drift d;
        for (unsigned i = 12; i <= 14; ++i)
            assert(!d.adjust({i, 7, .075}, i + 2, 7, true, true));
        assert(!d.adjust(bad, 17, 7, true, true));
        assert(!d.adjust({16, 7, .075}, 18, 7, true, true));
    }
    // Neither losing headroom nor restoring it can transfer a partial
    // vote to the normal five-refresh correction.
    Drift pressure;
    for (unsigned i = 1; i <= 3; ++i)
        assert(!pressure.adjust({i, 5, .075}, i + 2, 5, true, true));
    assert(!pressure.adjust({4, 5, .090}, 6, 5, false, false));
    for (unsigned i = 5; i <= 8; ++i)
        assert(pressure.adjust({i, 5, .075}, i + 2, 5, true, true) == (i == 8 ? Drift::Trim : Drift::Keep));
}

static void clockTests() {
    queueTests();
    assert(requested() == Direct);
    Session session;
    play::session = &session;
    session.presentation = Native;
    session.single = true;
    assert(requested() == Direct);
    session.logical = 9;
    assert(requested() == (std::getenv("RISING_SUN_NO_NATIVE_RENDERER") ? Smooth : Native));
    session.single = false;
    assert(requested() == Direct);
    play::session = nullptr;
    assert(extraViews(59) == 1 && extraViews(89) == 1 && extraViews(90) == 2);
    assert(extraViews(119) == 2 && extraViews(120) == 3 && extraViews(240) == 3);
    assert(!(DisplayViews{0, 30}.minimumDuration(0)));
    assert(!directScreen(Direct) && directScreen(Independent) && directScreen(Smooth) && directScreen(Native));
    assert(!sceneHz(Direct, 120) && !sceneHz(Independent, 120));
    assert(sceneHz(Smooth, 120) == 60 && sceneHz(Native, 120) == 120 && !sceneHz(Native, -1));
    // The NTSC source needs one additional distinct view about every
    // 500 updates. No clock or repeated observation can request one.
    RefreshDrift drift;
    assert(!drift.adjust({}, 1, 2));
    assert(!drift.adjust({1, 2, .043}, 3, 2));
    assert(!drift.adjust({1, 2, .043}, 4, 2));
    assert(!drift.adjust({2, 2, .043}, 5, 2));
    assert(!drift.adjust({3, 2, .043}, 6, 2));
    assert(!drift.adjust({4, 2, .055}, 7, 2));
    assert(!drift.adjust({5, 2, 0}, 8, 2));
    assert(!drift.adjust({6, 2, .043}, 9, 3));
    assert(!drift.adjust({7, 3, .043}, 14, 3));
    assert(!drift.adjust({18, 3, .043}, 15, 3));
    unsigned fills = 0;
    double lead = .051;
    for (unsigned i = 20; i < 5020; ++i) {
        if (drift.adjust({i, 3, lead}, i + 2, 3) == RefreshDrift::Add) {
            lead += 1. / 60;
            ++fills;
        }
        lead -= Cadence::period - 2. / 60;
        assert(lead > .049 && lead < .067);
    }
    assert(fills == 10);
    RefreshDrift pressure;
    lead = .108;
    unsigned cuts = 0;
    for (unsigned i = 1; i <= 40; ++i) {
        const auto action = pressure.adjust({i, 5, lead}, i + 4, 5, false);
        assert(action != RefreshDrift::Add);
        if (action == RefreshDrift::Trim) {
            assert(i == 4 || i == 16);
            lead -= 1. / 60;
            ++cuts;
        }
    }
    assert(cuts == 2 && lead < .080);
    assert(std::abs(DisplayViews{2, 60}.minimumDuration(2) * 60 - .99) < 1e-12);
    assert(!(DisplayViews{2, 60}.minimumDuration(1)));
    ViewBudget budget;
    assert(budget.limit(120) == 3);
    assert(budget.feedback(120, true) && budget.limit(120) == 2);
    assert(budget.feedback(120, true) && budget.limit(120) == 1);
    assert(budget.feedback(120, true) == 6);
    assert(budget.feedback(120, true) == 12);
    for (int i = 0; i < 60; ++i)
        assert(!budget.feedback(120, false));
    assert(budget.limit(120) == 2 && budget.limit(60) == 1);
    for (unsigned n = 1; n <= MaxExtra; ++n) {
        const int hz = 30 * int(n + 1);
        const DisplayViews complete{n, hz};
        assert(std::abs(complete.minimumDuration(n) * hz - 0.99) < 1e-12);
        assert(!complete.minimumDuration(0)); // worker arrived late
        assert(!complete.minimumDuration(n - 1));
        assert(!(DisplayViews{n}.minimumDuration(n))); // reference or smooth
        assert(!(DisplayViews{n, hz + 30}.minimumDuration(n))); // reduced GPU budget
        assert(!(DisplayViews{n, 75}.minimumDuration(n)));
        assert(!(DisplayViews{n, 144}.minimumDuration(n)));
        DisplayPacing pacing;
        const DisplayViews single{0, hz};
        assert(!pacing.interval(single, 0));
        assert(pacing.interval(complete, n) == complete.minimumDuration(n));
        assert(pacing.interval(single, 0) == complete.minimumDuration(n));
        assert(!pacing.interval(single, 0));
        assert(pacing.interval(complete, n));
        assert(pacing.interval(complete, 0)); // late worker
        assert(!pacing.interval(complete, 0));
        assert(pacing.interval(complete, n));
        assert(!pacing.interval({0, hz + 30}, 0)); // screen change
        assert(pacing.interval(complete, n));
        assert(!pacing.interval({}, 0)); // reference path
        Cadence cadence;
        const double dt = Cadence::spacing(n);
        double previous = 0;
        for (unsigned tick = 0; tick < 1000; ++tick) {
            auto real = cadence.next(1 + tick * Cadence::period, n);
            for (unsigned i = 0; i <= n; ++i) {
                const double time = real - (n - i) * dt;
                assert(!previous || std::abs(time - previous - dt) < 1e-10);
                previous = time;
                assert(std::abs(phase(i, n) - (i + 1) * dt / Cadence::period) < 1e-6);
            }
        }
        assert(cadence.next(90., 0) >= 90.); // discard obsolete deadlines after a stall
    }
}

constexpr MTLPixelFormat format = MTLPixelFormatRGBA8Unorm;
constexpr unsigned side = 64;
static Texture destination(id<MTLDevice> device) {
    auto d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                              width:side height:side mipmapped:NO];
    d.storageMode = MTLStorageModeShared;
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    return MRCTransfer([device newTextureWithDescriptor:d]);
}
static void displayCopies(id<MTLDevice> device) {
    DisplayCopies copies;
    auto a = target(device, format, side, side, 1, MTLTextureType2DArray);
    auto b = target(device, format, side, side, 1, MTLTextureType2DArray);
    auto single = destination(device);
    auto pair = [&](unsigned i) -> id<MTLTexture> { return i < 2 ? single.Get() : nil; };
    copies.offer(a, 10, 2, pair);
    copies.offer(b, 11, 2, pair);
    assert(copies.pending(12, 2));
    auto old = copies.take(a);
    assert(old.count == 2 && old.tick == 10 && old.source.Get() == a.Get());
    assert(old.images[0].Get().textureType == a.Get().textureType);
    assert(old.images[0].Get().parentTexture == single.Get());
    assert(!copies.take(a).count && copies.pending(12, 2));
    assert(!copies.pending(12, 3) && !copies.take(b).count);
    copies.offer(b, 13, 3, pair);
    assert(!copies.pending(16, 3));
    copies.offer(b, 17, 3, pair);
    copies.offer(b, 18, 3, [](unsigned) -> id<MTLTexture> { return nil; });
    assert(!copies.pending(18, 3));
    auto only = copies.take(b);
    assert(only.source && !only.count && only.tick == 18);
    copies.offer(b, 19, 3, [](unsigned) -> id<MTLTexture> { return nil; });
    assert(!copies.pending(19, 4) && !copies.take(b).source);
    auto invalid = target(device, format, side/2, side);
    copies.offer(a, 22, 3, [&](unsigned) { return invalid.Get(); });
    assert(!copies.pending(22, 3));
}

static void overlayTests(id<MTLDevice> device) {
    auto solid = [&](uint32_t color) {
        auto base = destination(device);
        std::array<uint32_t, side * side> pixels;
        pixels.fill(color);
        [base replaceRegion:MTLRegionMake2D(0,0,side,side) mipmapLevel:0
                  withBytes:pixels.data() bytesPerRow:4*side];
        return MRCTransfer([base newTextureViewWithPixelFormat:format
            textureType:MTLTextureType2DArray levels:NSMakeRange(0,1) slices:NSMakeRange(0,1)]);
    };
    auto white = solid(0xffffffff), blue = solid(0xffff0000), dest = destination(device);
    ScreenOverlay ui;
    assert(!ui.allocate(device, 0, 6) && !ui.allocate(device, 8, 1u << 23));
    assert(ui.allocate(device, 8, 12));
    assert(!ui.allocate(device, 3, 3));
    ScreenOverlay::Vertex quad[] = {{0,0,0,0,0}, {side,0,0,0,0}, {side,side,0,0,0}, {0,side,0,0,0}};
    for (auto &v : quad)
        v.color = 0x800000ff;
    assert(!ui.appendVertices(nullptr, 4) && ui.appendVertices(quad, 4));
    const uint16_t list[] = {0,1,2,2,3,0};
    const uint32_t next[] = {0,1,2,2,3,0};
    const auto indices = std::span<const uint16_t>(list);
    ScreenRect left{2,3,32,60}, right{32,5,61,56};
    assert(!ui.append(nil, left, side, side, 0, indices));
    assert(!ui.append(dest, left, side, side, 0, indices));
    assert(!ui.append(white, {0,0,65,1}, side, side, 0, indices));
    assert(!ui.append(white, left, side, side, 0, indices.first(5)));
    assert(!ui.append(white, left, side, side, 0, indices.first(0)));
    assert(!ui.append(white, left, side, side, 1, indices));
    assert(!ui.indexCount && ui.commands.empty());
    assert(ui.append(white, left, side, side, 0, indices));
    for (auto &v : quad)
        v.color = 0xff00ff00;
    assert(ui.appendVertices(quad, 4) && !ui.appendVertices(quad, 1));
    assert(ui.append(white, right, side, side, 4, std::span<const uint32_t>(next)));
    assert(!ui.append(white, left, side, side, 0, indices));
    assert(ui.indexCount == 12 && ui.commands.size() == 2);
    white.Reset();

    Screen screen;
    assert(screen.prepare(device, format));
    auto queue = MRCTransfer([device newCommandQueue]);
    auto cmd = [queue commandBuffer];
    assert(screen.encode(cmd, blue, dest, {0,0,side,side}, {8,8,56,56}, ui));
    [cmd commit];
    [cmd waitUntilCompleted];
    assert(cmd.status == MTLCommandBufferStatusCompleted);
    std::array<uint32_t, side * side> pixels;
    [dest getBytes:pixels.data() bytesPerRow:side*4 fromRegion:MTLRegionMake2D(0,0,side,side) mipmapLevel:0];
    for (int y = 0; y < int(side); ++y)
        for (int x = 0; x < int(side); ++x) {
            // Scissors are relative to the whole output, including the bars.
            bool inside = x >= 8 && x < 56 && y >= 8 && y < 56;
            uint32_t expected = inside ? 0xffff0000 : 0xff000000;
            if (x >= 2 && x < 32 && y >= 3 && y < 60)
                expected = inside ? 0xff7f0080 : 0xff000080;
            if (x >= 32 && x < 61 && y >= 5 && y < 56)
                expected = 0xff00ff00;
            assert(pixels[y*side+x] == expected);
        }
}

static void screenTests(id<MTLDevice> device) {
    Session session;
    play::session = &session;
    session.presentation = Native;
    session.logical = 21;
    session.single = true;
    session.displayHz = 120;
    auto queue = MRCTransfer([device newCommandQueue]);
    Display output;
    auto &slot = output.slots[0];
    slot.real = destination(device);
    for (auto &t : slot.samples)
        t = destination(device);
    output.writing = &slot;
    std::array<Texture, MaxExtra+1> images;
    for (unsigned i = 0; i < images.size(); ++i) {
        auto base = destination(device);
        std::array<uint32_t, side * side> pixels;
        for (unsigned y = 0; y < side; ++y)
            for (unsigned x = 0; x < side; ++x)
                pixels[y*side+x] = 0xff000000 | (i << 16) | (y*4 << 8) | x*4;
        [base replaceRegion:MTLRegionMake2D(0,0,side,side) mipmapLevel:0
                  withBytes:pixels.data() bytesPerRow:4*side];
        images[i] = MRCTransfer([base newTextureViewWithPixelFormat:format
            textureType:MTLTextureType2DArray levels:NSMakeRange(0,1) slices:NSMakeRange(0,1)]);
    }
    auto real = images[0].Get();
    ScreenRect src{8, 16, 24, 36}, dst{5, 8, 37, 48};
    assert(!output.canCompose(real, src, dst));
    auto noViews = [](unsigned) -> id<MTLTexture> { return nil; };
    assert(!output.direct.image(0));
    const auto old = output.direct.offer(real, 19, 0, noViews);
    const auto first = output.direct.offer(real, 20, 0, [&](unsigned i) { return images[i+1].Get(); });
    assert(first && old && !output.direct.image(old) && output.direct.image(first) == real);
    assert(!output.canCompose(real, {-1,0,1,1}, dst));
    assert(!output.canCompose(real, src, {3,0,3,1}));
    assert(!output.canCompose(real, src, {3,0,65,1}));
    assert(!Screen::supports(slot.real, slot.samples[0], src, dst));
    auto missing = std::move(slot.samples.back());
    assert(!output.canCompose(real, src, dst));
    slot.samples.back() = std::move(missing);
    if (requested() != Native) {
        assert(requested() == Smooth); // Native disabled. Three views cannot fit the 60 FPS slot.
        assert(!output.canCompose(real, src, dst));
        play::session = nullptr;
        return;
    }
    assert(output.canCompose(real, src, dst));
    auto cmd = [queue commandBuffer];
    assert(output.compose(cmd, output.direct.take(real), src, dst, false));
    [cmd commit];
    [cmd waitUntilCompleted];
    assert(cmd.status == MTLCommandBufferStatusCompleted && output.composed);
    assert(output.views.count == 3 && output.views.directHz == 120);
    auto verify = [&](id<MTLTexture> image, unsigned i) {
        std::array<uint32_t, side * side> pixels;
        [image getBytes:pixels.data() bytesPerRow:side*4 fromRegion:MTLRegionMake2D(0,0,side,side) mipmapLevel:0];
        for (int y = 0; y < int(side); ++y)
            for (int x = 0; x < int(side); ++x) {
                // At 2x the first target pixel samples a quarter texel before
                // the cropped pixel center. Test all four edges and the bars.
                uint32_t expected = 0xff000000;
                if (x >= dst.x && x < dst.right && y >= dst.y && y < dst.bottom)
                    expected |= (i << 16) | ((src.y*4 + (y-dst.y)*2 - 1) << 8) |
                                (src.x*4 + (x-dst.x)*2 - 1);
                assert(pixels[y*side+x] == expected);
            }
    };
    for (unsigned i = 0; i < images.size(); ++i)
        verify(i ? slot.samples[i-1].Get() : slot.real.Get(), i);
    output.composed = false;
    assert(!output.direct.image(first)); // consumed
    const auto second = output.direct.offer(real, 21, 0, noViews);
    assert(output.direct.image(second) == real && !output.direct.image(first));
    assert(output.canCompose(real, src, dst));
    cmd = [queue commandBuffer];
    assert(output.compose(cmd, output.direct.take(real), src, dst, false));
    [cmd commit];
    [cmd waitUntilCompleted];
    assert(cmd.status == MTLCommandBufferStatusCompleted && output.composed && !output.views.count);

    // Independent and Smooth use zero and one extra slot respectively,
    // even on a 120 Hz panel. Reject leftovers from a different mode.
    for (auto mode : {Independent, Smooth}) {
        session.presentation = mode;
        output.composed = false;
        const unsigned count = mode == Smooth;
        slot.real = destination(device);
        slot.samples = {};
        for (unsigned i = 0; i < count; ++i)
            slot.samples[i] = destination(device);
        output.direct.offer(real, 21, 0, [&](unsigned i) { return i <= count ? images[i+1].Get() : nil; });
        assert(!output.canCompose(real, src, dst));
        const auto serial = output.direct.offer(real, 21, 0, [&](unsigned i) {
            return i < count ? images[i+1].Get() : nil;
        });
        assert(output.canCompose(real, src, dst));
        cmd = [queue commandBuffer];
        assert(output.compose(cmd, output.direct.take(real), src, dst, false));
        [cmd commit];
        [cmd waitUntilCompleted];
        assert(cmd.status == MTLCommandBufferStatusCompleted && output.views.count == count);
        assert(!output.direct.image(serial));
        verify(slot.real, 0);
        if (count)
            verify(slot.samples[0], 1);
    }
    // Off uses the same crop and shader directly on a single destination,
    // without a worker, a writable slot or any extra images.
    session.presentation = Direct;
    output.writing = nullptr;
    const auto single = output.direct.offer(real, 21, 0, noViews);
    auto immediate = destination(device);
    assert(!Screen::supports(real, nil, src, dst));
    assert(Screen::supports(output.direct.image(single), immediate, src, dst));
    cmd = [queue commandBuffer];
    assert(output.screen.encode(cmd, output.direct.take(real).source, immediate, src, dst, {}));
    [cmd commit];
    [cmd waitUntilCompleted];
    assert(cmd.status == MTLCommandBufferStatusCompleted && !output.worker && !output.direct.image(single));
    verify(immediate, 0);
    output.drain();
    assert(!output.composed && !output.screen.pipeline && !output.writing);
    const auto resized = output.direct.offer(real, 22, 0, noViews);
    assert(resized > second && !output.direct.image(first) && output.direct.image(resized) == real);
    output.direct.pending(22, 1);
    assert(!output.direct.image(resized)); // rewind
    play::session = nullptr;
}

static auto pass(id<MTLTexture> image) {
    auto result = MRCTransfer([MTLRenderPassDescriptor new]);
    auto dst = result.Get().colorAttachments[0];
    dst.texture = image;
    dst.loadAction = MTLLoadActionClear;
    dst.clearColor = MTLClearColorMake(0, 0, 0, 0);
    dst.storeAction = MTLStoreActionStore;
    return result;
}

static void drawViews(id<MTLDevice> device) {
    auto queue = MRCTransfer([device newCommandQueue]);
    NSString *source = @"#include <metal_stdlib>\nusing namespace metal;\n"
        @"vertex float4 vs(uint i [[vertex_id]], constant float4 *x [[buffer(1)]]) {"
        @" float2 p[3]={float2(-.17,-.17),float2(.17,-.17),float2(0,.17)};"
        @" return float4(p[i]+float2(x[0].w,0),0,1); }"
        @"fragment float4 fs(){return float4(1,0,0,1);}";
    auto library = MRCTransfer([device newLibraryWithSource:source options:nil error:nullptr]);
    auto vs = MRCTransfer([library newFunctionWithName:@"vs"]);
    auto fs = MRCTransfer([library newFunctionWithName:@"fs"]);
    auto desc = MRCTransfer([MTLRenderPipelineDescriptor new]);
    desc.Get().vertexFunction = vs;
    desc.Get().fragmentFunction = fs;
    desc.Get().colorAttachments[0].pixelFormat = format;
    auto pipe = MRCTransfer([device newRenderPipelineStateWithDescriptor:desc error:nullptr]);
    assert(pipe);
    auto depthDesc = MRCTransfer([MTLDepthStencilDescriptor new]);
    auto depth = MRCTransfer([device newDepthStencilStateWithDescriptor:depthDesc]);
    assert(depth);
    SceneQueue scene;
    Display copy;
    copy.prepare(device, format);
    for (int path = 0; path < 3; ++path) {
        std::array<Texture, MaxExtra> a, b;
        NativePass world, screen;
        Pose start{}, end{};
        start[0][3] = -.75;
        end[0][3] = .75;
        assert(!world.allocate(device, &start, sizeof(start)));
        world.count = screen.count = MaxExtra;
        for (unsigned i = 0; i < MaxExtra; ++i) {
            a[i] = destination(device);
            b[i] = destination(device);
            world.views[i].pass = pass(a[i]);
            screen.views[i].pass = pass(b[i]);
            screen.views[i].input = a[i];
        }
        world.transforms.push_back({1, start, end});
        assert(!world.allocate(device, &start, sizeof(start))); // bad uniform offset
        world.transforms[0].offset = 0;
        assert(world.allocate(device, &start, sizeof(start)));
        assert(screen.allocate(device, nullptr, 0));
        Draw mesh{};
        mesh.pipeline = pipe;
        mesh.depth = depth;
        mesh.prim = MTLPrimitiveTypeTriangle;
        mesh.count = 3;
        mesh.viewport = {0, 0, side, side, 0, 1};
        mesh.scissor = {0, 0, side, side};
        mesh.vertexMask = 2;
        mesh.gx = true;
        world.draws.push_back(mesh);
        mesh.pipeline = copy.pipeline;
        mesh.vertexMask = 0;
        mesh.textureCount = 1;
        mesh.textures[0] = a[0];
        screen.draws.push_back(mesh);
        scene.pending.push_back(std::move(world));
        scene.pending.push_back(std::move(screen));
        auto cmd = [queue commandBuffer];
        if (path == 1) {
            scene.beforeWrite(cmd, pass(b[1]));
            assert(scene.pending.size() == 2);
            scene.beforeWrite(cmd, pass(a[0]));
            assert(scene.pending.empty()); // must finish before a sampled input changes
        }
        if (path == 2)
            scene.inFlight = 2; // saturated worker, encode inline
        scene.commit(cmd);
        if (path == 2)
            scene.inFlight = 0;
        assert(scene.pending.empty() && scene.worker);
        // A later command on the producer queue must see all submitted views.
        auto fence = [queue commandBuffer];
        [fence commit];
        [fence waitUntilCompleted];
        scene.waitForCommit();
        assert(cmd.status == MTLCommandBufferStatusCompleted && !scene.inFlight);
        for (unsigned i = 0; i < MaxExtra; ++i) {
            std::array<uint32_t, side * side> pixels;
            [b[i] getBytes:pixels.data() bytesPerRow:4*side
                fromRegion:MTLRegionMake2D(0,0,side,side) mipmapLevel:0];
            // Three independent poses, separate render targets and display copies.
            for (unsigned j = 0; j < MaxExtra; ++j)
                assert(pixels[32*side + 20 + j*12] == (i == j ? 0xff0000ffu : 0u));
        }
    }
    scene.drain();
    copy.drain();
    assert(!scene.worker && !scene.inFlight);
}

int main() {
    @autoreleasepool {
        layoutTests();
        deadlineTests();
        clockTests();
        backlog();
        auto device = MRCTransfer(MTLCreateSystemDefaultDevice());
        if (!device)
            return 77;
        displayCopies(device);
        overlayTests(device);
        screenTests(device);
        drawViews(device);
    }
}
