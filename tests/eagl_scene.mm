// SPDX-License-Identifier: GPL-3.0-or-later
// Inject completed GPU intervals into the real renderer without timing
// assertions, a runtime switch or any test API in shipped builds.
#include "../apple/EaglScene.mm"
#include <cassert>

namespace enhanced::eagl {
void samplingPolicy() {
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

void fittedViews(Mesh &mesh, Draw draw, Bytes ram, unsigned samples) {
    Session session{};
    auto *saved = std::exchange(play::session, &session);
    const auto oldPicture = motion::picture;
    session.presentation = motion::Native;
    auto queue = [MTLCreateSystemDefaultDevice() newCommandQueue];
    auto scene = prepareDisplay({1920, 1344, samples});
    assert(scene && attachQueue(*scene, (__bridge void *)queue));
    auto submit = [&](unsigned tick, float x, unsigned hz, bool verify, Blur blur = {}) {
        assert(begin(*scene, tick, hz, verify));
        motion::picture = {tick + 1, 0, 1440, 810};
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
    motion::picture = oldPicture;
    play::session = saved;
}
} // namespace enhanced::eagl
