// SPDX-License-Identifier: GPL-3.0-or-later
#include "NativeSceneMetal.hpp"
#include <cassert>

using namespace enhanced;
using namespace enhanced::motion;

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

static void clockTests() {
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
        clockTests();
        backlog();
        auto device = MRCTransfer(MTLCreateSystemDefaultDevice());
        if (!device)
            return 77;
        drawViews(device);
    }
}
