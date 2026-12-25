// SPDX-License-Identifier: GPL-3.0-or-later
#include "ReplayMetal.hpp"
#include <cassert>
#include <iostream>

using namespace enhanced;
using namespace enhanced::motion;

constexpr Pose identity{{{1,0,0,0}, {0,1,0,0}, {0,0,1,0}}};

void geometry() {
    History h;
    Pose left = identity, right = identity, out{};
    left[0][3] = -1;
    right[0][3] = 1;
    assert(!h.interpolate(10, left.data(), out.data()));
    assert(!h.interpolate(10, right.data(), out.data()));
    h.advance(12);
    // Same material, opposite order. A previous instance can only be used once.
    auto moving = identity;
    moving[0][3] = 0.75f;
    assert(h.interpolate(10, moving.data(), out.data()) && out[0][3] == .875f);
    assert(h.interpolate(10, identity.data(), out.data()) && out[0][3] == -.5f);
    assert(!h.interpolate(10, identity.data(), out.data()));
    assert(!h.interpolate(12, left.data(), out.data()));
    assert(!h.continuous(13)); // too few matches
    h.reset();

    // A static, non-axis-aligned camera must produce the exact identity.
    Camera stationary;
    Pose rotated = {{{.6f, -.8f, 0, 313}, {.8f, .6f, 0, 207}, {0, 0, 1, -3}}};
    stationary.observe(rotated);
    stationary.advance();
    stationary.observe(rotated);
    assert(stationary.known && stationary.delta == identity && stationary.predict(left) == left);

    h.camera.observe(identity);
    for (unsigned i = 0; i < 12; ++i)
        h.interpolate(i, left.data(), out.data());
    h.advance(20);
    h.camera.observe(right);
    for (unsigned i = 0; i < 12; ++i)
        assert(h.interpolate(i, identity.data(), out.data(), true));
    assert(h.continuous(21) && !h.continuous(22) && !h.continuous(19));
    // A newly visible tile is moved by the same camera transform even if
    // it had no counterpart in the first snapshot.
    assert(h.interpolate(500, right.data(), out.data(), true) && out[0][3] == .5f);
    assert(h.interpolate(501, identity.data(), out.data(), true) && out[0][3] == -.5f);
    assert(!h.interpolate(502, right.data(), out.data(), false));
    Pose invalid = identity;
    invalid[1][2] = NAN;
    assert(!Camera::rigid(invalid) && !h.interpolate(503, invalid.data(), out.data(), true));
    h.advance(21);
    Pose cut = identity;
    cut[2][3] = 80;
    h.camera.observe(cut);
    assert(h.camera.cut && !h.continuous(22));
    h.reset();
    assert(!h.camera.known && !h.last);
    assert(!h.interpolate(500, right.data(), out.data()));
    assert(!std::isfinite(distance(cut, identity)));

    Session session;
    play::session = &session;
    session.presentation = Smooth;
    session.logical = 12;
    assert(!requested());
    session.single = true;
    assert(requested() == Smooth);
    session.logical = 0;
    assert(!requested());
    play::session = nullptr;
    assert(!requested());
}

void pacing() {
    Cadence c;
    double first = c.next(10, true);
    assert(first > 10 + c.step && first < 10 + 2*c.step);
    for (int i = 1; i <= 120; ++i) {
        double second = c.next(10 + 2 * i * c.step + (i % 2 ? .001 : -.001), true);
        assert(std::abs(second - first - 2 * i * c.step) < .00001);
    }
    assert(c.next(50, false) >= 50 && c.previous < 50 + c.step);
    assert(c.next(55, true) >= 55 + c.step);
    Rate meter;
    meter.presented(0);
    for (int i = 0; i < 65; ++i)
        meter.presented(100 + i * c.step);
    assert(shownTenths >= 599 && shownTenths <= 600);
}

static constexpr MTLPixelFormat format = MTLPixelFormatRGBA8Unorm;
static constexpr size_t size = 64;
Texture shared(id<MTLDevice> device) {
    auto d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                              width:size height:size mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModeShared;
    return MRCTransfer([device newTextureWithDescriptor:d]);
}

void check(id<MTLCommandBuffer> cmd) {
    [cmd commit];
    [cmd waitUntilCompleted];
    assert(cmd.status == MTLCommandBufferStatusCompleted);
}

void independent(id<MTLDevice> device, id<MTLCommandQueue> queue) {
    auto src = shared(device), dst = shared(device);
    Surface s;
    assert(!s.match(nil) && s.match(src));
    auto previous = s.image.Get();
    assert(s.match(src) && previous == s.image.Get());
    auto larger = target(device, format, size*2, size);
    assert(s.match(larger) && previous != s.image.Get() && s.image.Get().width == size*2);
    std::array<uint32_t, size*size> input{}, output{};
    for (unsigned i = 0; i < input.size(); ++i)
        input[i] = (i * 0x1f398fu) ^ 0xc016ef55;
    const auto span = MTLRegionMake2D(0,0,size,size);
    [src replaceRegion:span mipmapLevel:0 withBytes:input.data() bytesPerRow:size*4];
    Display local;
    local.prepare(device, format);
    assert(local.worker && local.pipeline);
    // Execute the actual display shader on its serial worker, including
    // all four edge pixels. The worker never needs a game session.
    // Hold the first producer until the second is queued. The renderer must
    // back off before issuing another extra pass, then recover automatically.
    auto first = [queue commandBuffer], second = [queue commandBuffer];
    local.submitted(first);
    assert(local.waiting == 1 && !local.cooldown);
    local.submitted(second);
    assert(local.waiting == 2 && local.cooldown);
    check(first);
    check(second);
    assert(!local.waiting);
    auto *renderer = &local;
    dispatch_async(local.worker, ^{
        @autoreleasepool {
            auto cmd = [queue commandBuffer];
            renderer->encode(cmd, src, dst);
            renderer->submitted(cmd);
            assert(!renderer->cooldown);
            check(cmd);
        }
    });
    local.drain();
    assert(!local.waiting && !local.worker && !local.writing);
    [dst getBytes:output.data() bytesPerRow:size*4 fromRegion:span mipmapLevel:0];
    assert(input == output);
}

void midpoint(id<MTLDevice> device, id<MTLCommandQueue> queue) {
    // A small triangle moves across a transparent gap. Interpolation must
    // generate solid pixels in the gap, not blend two endpoint images.
    NSString *source = @"#include <metal_stdlib>\nusing namespace metal;\n"
        @"vertex float4 motionVS(uint i [[vertex_id]], constant float4* m [[buffer(1)]]) {"
        @" float2 v[3] = {float2(-.2,-.2),float2(.2,-.2),float2(0,.2)};"
        @" return float4(v[i]+float2(m[0].w,m[1].w),0,1); }"
        @"fragment float4 motionFS(){return float4(1,0,0,1);}";
    auto lib = MRCTransfer([device newLibraryWithSource:source options:nil error:nullptr]);
    auto desc = MRCTransfer([MTLRenderPipelineDescriptor new]);
    auto vs = MRCTransfer([lib newFunctionWithName:@"motionVS"]);
    auto fs = MRCTransfer([lib newFunctionWithName:@"motionFS"]);
    desc.Get().vertexFunction = vs;
    desc.Get().fragmentFunction = fs;
    desc.Get().colorAttachments[0].pixelFormat = format;
    auto pipe = MRCTransfer([device newRenderPipelineStateWithDescriptor:desc error:nullptr]);
    assert(pipe);
    Pose old = identity, now = identity, center{};
    old[0][3] = -.5;
    now[0][3] = .5;
    History h;
    h.interpolate(9, old.data(), center.data());
    h.advance(1);
    assert(h.interpolate(9, now.data(), center.data()));
    auto color = shared(device);
    auto indices = std::array<uint16_t,3>{0,1,2};
    auto index = MRCTransfer([device newBufferWithBytes:indices.data() length:sizeof(indices)
                                              options:MTLResourceStorageModeShared]);
    for (auto pose : {old, center, now}) {
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = color;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        auto cmd = [queue commandBuffer];
        auto enc = [cmd renderCommandEncoderWithDescriptor:pass];
        auto uniforms = MRCTransfer([device newBufferWithBytes:pose.data() length:sizeof(pose)
                                options:MTLResourceStorageModeShared]);
        Draw draw{};
        draw.pipeline = pipe;
        draw.viewport = {0, 0, size, size, 0, 1};
        draw.scissor = {0, 0, size, size};
        draw.vertexMask = 2;
        draw.gx = true;
        draw.prim = MTLPrimitiveTypeTriangle;
        draw.indices = index;
        draw.count = 3;
        Draw clipped = draw;
        clipped.scissor = {0, 0, 1, 1};
        clipped.replay(enc, uniforms, nullptr);
        // Same pipeline and buffers. A stale scissor would hide the triangle.
        draw.replay(enc, uniforms, nullptr, &clipped);
        draw.replay(enc, uniforms, nullptr, &draw);
        [enc endEncoding];
        check(cmd);
        for (unsigned x : {16,32,48}) {
            uint32_t pixel = 0;
            [color getBytes:&pixel bytesPerRow:4 fromRegion:MTLRegionMake2D(x,32,1,1) mipmapLevel:0];
            assert((pixel & 255) == (x == 32 + 32 * pose[0][3] ? 255 : 0));
        }
    }
}

int main() {
    @autoreleasepool {
        geometry();
        pacing();
        auto device = MRCTransfer(MTLCreateSystemDefaultDevice());
        if (!device)
            return 77;
        auto queue = MRCTransfer([device newCommandQueue]);
        independent(device, queue);
        midpoint(device, queue);
    }
}
