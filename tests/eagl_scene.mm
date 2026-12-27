// SPDX-License-Identifier: GPL-3.0-or-later
// Inject completed GPU intervals into the real renderer without timing
// assertions, a runtime switch or any test API in shipped builds.
#include "../apple/EaglScene.mm"
#include <cassert>

namespace enhanced::eagl {
static void native60Policy() {
    Native60Raster raster;
    constexpr Surface full{2560, 1792, 2, true};
    constexpr Surface medium{1920, 1344, 2, true};
    constexpr Surface floor{1280, 896, 2, true};
    auto measure = [&](unsigned us, unsigned frames = 1) {
        while (frames--)
            raster.completed(us, {raster.generation, raster.width}, full.width);
    };
    raster.start(1, 3, full.width);
    const Native60Raster::Sample old{raster.generation, full.width};
    measure(50000);
    measure(13000);
    measure(17000);
    assert(raster.fit(full) == full);
    raster.start(2, 3, full.width);
    measure(17000);
    assert(raster.fit(full) == medium);
    raster.completed(30000, old, full.width); // stale 4x measurement
    measure(17000);
    assert(raster.fit(full) == medium);
    measure(17000);
    assert(raster.fit(full) == floor);
    constexpr Surface other{2560, 1440, 2, true};
    assert(raster.fit(other) == other);
    measure(50000, 3);
    measure(5000, 29);
    measure(6000); // not enough time at the next pixel count
    measure(5000, 29);
    measure(0);
    assert(raster.fit(full) == floor);
    measure(5000);
    assert(raster.fit(full) == medium);
    measure(6000, 30);
    assert(raster.fit(full) == full);
    measure(22000, 2);
    assert(raster.fit(full) == floor);
    raster.start(3, 4, full.width);
    raster.completed(30000, old, full.width); // restore invalidates even the same width
    measure(22000);
    assert(raster.fit(full) == full);
    measure(22000);
    raster.start(9, 4, full.width);
    assert(raster.fit(full) == full);
    measure(22000, 2);
    raster.start(0, 0, full.width);
    assert(raster.fit(full) == full);
    for (Surface fixed : {Surface{640, 448, 1}, floor}) {
        raster.start(1, 0, fixed.width);
        for (unsigned i = 0; i < 4; ++i)
            raster.completed(50000, {raster.generation, fixed.width}, fixed.width);
        assert(raster.width == fixed.width && raster.fit(fixed) == fixed);
    }
}

void samplingPolicy() {
    native60Policy();
    Supersampling policy;
    using S = Supersampling;
    constexpr Surface full{2560, 1792, 2, true};
    constexpr enhanced::motion::Picture screen{101, 4, 1440, 810};
    auto fit = [&] { return policy.fit(full, screen, 100, 4); };
    policy.completed(50000, 1, S::Selected, 2560, 2560);
    assert(fit() == full);
    policy.completed(8000, 1, S::Selected, 2560, 2560);
    policy.completed(15000, 0, S::Selected, 2560, 2560);
    assert(fit() == full);
    policy.completed(28000, 1, S::Selected, 2560, 2560);
    assert((fit() == Surface{1920, 1344, 2, true}));
    policy.completed(35000, 1, S::Selected, 2560, 2560); // stale completion
    policy.completed(28000, 1, S::Three, 1920, 2560);
    assert(policy.step == S::Three);
    policy.completed(29000, 1, S::Three, 1920, 2560);
    assert((fit() == Surface{1440, 1008, 2, true}));
    assert(policy.fit(full, screen, 104, 4) == full);
    assert(policy.fit(full, screen, 99, 4) == full);
    assert(policy.fit(full, screen, 100, 5) == full);
    assert(policy.fit(full, {}, 100, 4) == full);
    assert(policy.fit(full, {100, 4, 2560, 1440}, 100, 4) == full);
    assert(policy.fit(full, {100, 4, 2000, 1455}, 100, 4).height == 1456);
    assert(policy.fit(full, {100, 4, 1441, 810}, 100, 4).width == 1460);
    assert(policy.fit(full, {100, 4, 600, 338}, 100, 4).width == 1280);
    policy.completed(34000, 1, S::Window, 1440, 2560);
    assert(policy.backoff == 3);
    for (unsigned i = 0; i < 14; ++i)
        policy.completed(9000, 1, S::Window, 1440, 2560);
    assert(policy.step == S::Window);
    policy.completed(9000, 1, S::Window, 1440, 2560);
    assert(policy.step == S::Three && !policy.backoff);
    for (unsigned i = 0; i < 15; ++i)
        policy.completed(11000, 1, S::Three, 1920, 2560);
    assert(fit() == full);
    ViewHistory history;
    history.sampling.step = S::Window;
    history.start(80, 60);
    assert(history.sampling.step == S::Selected);
}

void queuePolicy(Mesh &mesh, Draw draw, Bytes ram) {
    Session session{};
    auto *saved = std::exchange(play::session, &session);
    session.motionEpoch = 5;
    session.presentation = motion::Native;
    Skeleton actor{};
    actor.rows[0] = actor.rows[1] = immediate::Identity;
    // Only the opt-in 60 Hz Adaptive path can drain at 75 ms. Compare
    // a measured shared pass to the estimate for two independent views.
    auto queued = [&](const char *option, unsigned cost, bool shared, unsigned pairUs,
                      unsigned hz = 60, bool verify = false, bool backoff = false) {
        if (option)
            setenv("RISING_SUN_SHORT_QUEUE", option, 1);
        ViewHistory dense;
        unsetenv("RISING_SUN_SHORT_QUEUE");
        auto pair = [&](unsigned tick) {
            dense.start(tick, hz);
            actor.rows[0][3] += .1f;
            for (unsigned j = 0; j < 4; ++j)
                dense.record(j, mesh, draw, &actor, ram);
            return dense.finish(true, verify, shared);
        };
        dense.timing(cost, 0);
        assert(!pair(220));
        dense.sampling.backoff = backoff;
        for (unsigned i = 221; i <= 224; ++i) {
            if (shared && pairUs)
                dense.timing(pairUs, 1, true);
            motion::lastPair.store({i - 3, 5, .075});
            const unsigned count = pair(i);
            if (dense.drift.earlyTrim) {
                assert(i == 224 && !count);
                return true;
            }
            assert(count);
        }
        return false;
    };
    for (auto option : {"0", "10", "true", ""})
        assert(!queued(option, 7000, false, 0));
    assert(!queued(nullptr, 7000, false, 0));
    assert(queued("1", 11999, false, 0));
    assert(!queued("1", 12000, false, 0));
    assert(queued("1", 16500, true, 23999));
    assert(!queued("1", 16500, true, 24000));
    assert(!queued("1", 7000, true, 0));
    assert(!queued("1", 7000, false, 0, 120));
    assert(!queued("1", 7000, false, 0, 60, true));
    assert(!queued("1", 7000, false, 0, 60, false, true));
    session.presentation = motion::Smooth;
    assert(!queued("1", 7000, false, 0));
    motion::lastPair.store({});
    play::session = saved;
}

void fittedViews(Mesh &mesh, Draw draw, Bytes ram, unsigned samples) {
    Session session{};
    auto *saved = std::exchange(play::session, &session);
    const auto oldPicture = motion::picture;
    session.presentation = motion::Native;
    auto queue = [MTLCreateSystemDefaultDevice() newCommandQueue];
    auto scene = prepareDisplay({1920, 1344, samples});
    assert(scene && attachQueue(*scene, (__bridge void *)queue));
    bool pressure = false;
    auto submit = [&](unsigned tick, float x, unsigned hz, bool verify, Blur blur = {}) {
        assert(begin(*scene, tick, hz, verify));
        motion::picture = hz ? motion::Picture{tick + 1, 0, 1440, 810} : motion::Picture{};
        if (pressure) {
            auto &raster = scene->nativeRaster;
            for (unsigned i = 0; i < 2; ++i)
                raster.completed(17000, {raster.generation, 1920}, 1920);
        }
        auto &poses = scene->motion;
        poses.timing(17000, 0);
        for (unsigned i = 0; i < 2; ++i)
            poses.sampling.completed(17000, 0, Supersampling::Selected, 1920, 1920);
        draw.model[3] = x;
        for (unsigned i = 0; i < 8; ++i) {
            if (i == 4)
                assert(clearDepth(*scene));
            assert(encode(*scene, mesh, draw, ram));
        }
        assert(setBlur(*scene, blur));
        SceneStats stats{};
        assert(finish(*scene, stats, {}) && !drain(*scene).failed);
        return stats;
    };
    assert(!submit(1, -.75f, 60, false).views);
    assert(submit(2, .75f, 60, false).views == 1);
    assert(session.fittedWidth == 1440 && scene->fitted.resolve.height == 1008);
    assert(scene->fitted.depth.sampleCount == samples);
    // Both poses must fill the selected VI surface, each with its own
    // geometry. The last pass must not overwrite its midpoint.
    std::vector<uint32_t> pixels(1920 * 1344);
    const unsigned center = 672 * 1920 + 960, right = center + 720;
    assert(copyResolved(*scene, pixels, 1) && pixels[center] && !pixels[right]);
    assert(copyResolved(*scene, pixels) && pixels[right] && !pixels[center]);
    submit(3, .5f, 60, false, {4, 112, true});
    assert(!session.fittedWidth);
    submit(4, .25f, 60, true);
    assert(!session.fittedWidth);
    submit(5, .125f, 120, false);
    assert(!session.fittedWidth);
    session.presentation = motion::Direct;
    submit(6, 0, 60, false);
    assert(!session.fittedWidth);
    // Direct native updates have no worker picture or intermediate views.
    // Private raster changes must preserve the final full-size image.
    pressure = true;
    submit(7, 0, 0, false);
    assert(!session.fittedWidth);
    session.native60Active = true;
    assert(!submit(8, .75f, 0, false).views);
    assert(session.fittedWidth == 1280 && scene->fitted.resolve.height == 896);
    assert(scene->fitted.depth.sampleCount == samples);
    assert(copyResolved(*scene, pixels) && pixels[right] && !pixels[center]);
    pressure = false;
    submit(9, 0, 0, false, {4, 112, true});
    assert(!session.fittedWidth);
    submit(10, 0, 0, false);
    assert(session.fittedWidth == 1280);
    pressure = true;
    submit(11, 0, 0, true);
    assert(!session.fittedWidth);
    submit(12, 0, 60, false);
    assert(!session.fittedWidth);
    session.presentation = motion::Native;
    submit(13, 0, 0, false);
    assert(!session.fittedWidth);
    motion::picture = oldPicture;
    play::session = saved;
}
} // namespace enhanced::eagl
