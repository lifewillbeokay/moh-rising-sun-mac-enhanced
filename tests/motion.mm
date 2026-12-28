// SPDX-License-Identifier: GPL-3.0-or-later
#include "ReplayMetal.hpp"
#include "ParticlesMetal.hpp"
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

void nativePacing() {
    Session s;
    s.visible = true;
    assert(!NativePresentation::eligible(s));
    s.native60Active = true;
    assert(NativePresentation::eligible(s));
    s.displayHz = 120;
    assert(!NativePresentation::eligible(s));
    s.displayHz = 60;
    s.visible = false;
    assert(!NativePresentation::eligible(s));

    NativePresentation queue;
    assert(queue.minimum > .016 && queue.minimum < 1. / 60);
    assert(queue.begin(true));
    for (int i = 0; i < 120; ++i) {
        auto ticket = queue.submit();
        ticket->presented(10 + i / 60.);
        assert(queue.begin(true));
    }
    auto immediate = std::chrono::milliseconds(0);
    auto late = queue.submit();
    assert(queue.begin(true, immediate));
    auto second = queue.submit();
    // No callback from either slot. Fail open for one second of updates.
    assert(!queue.begin(true, immediate));
    for (int i = 0; i < 60; ++i)
        assert(!queue.begin(true));
    assert(queue.begin(true));
    auto lost = queue.submit();
    assert(queue.begin(true, immediate));
    auto fresh = queue.submit();
    late->presented(15);
    second->presented(16);
    // Late callbacks cannot change the new queue's pending count.
    assert(fresh->pending == 2);
    fresh->presented(17);
    assert(queue.begin(true, immediate));
    assert(!queue.begin(false) && queue.begin(true));
    queue.submit()->presented(0);
    assert(!queue.begin(true));
    queue = {};
    lost->presented(20);
    assert(queue.begin(true));
    auto old = queue.submit();
    assert(!queue.begin(false) && queue.begin(true));
    old->presented(21);
    assert(queue.begin(true));
}

void pacing() {
    nativePacing();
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
    // A warmup preserves the real attachment and seeds a private copy.
    Surface depth;
    auto warm = [queue commandBuffer];
    assert(!seedHistory(warm, s, depth));
    auto z = target(device, MTLPixelFormatDepth32Float, size, size);
    assert(s.match(src) && depth.match(z) && seedHistory(warm, s, depth));
    auto blit = [warm blitCommandEncoder];
    [blit copyFromTexture:s.image toTexture:dst];
    [blit endEncoding];
    check(warm);
    [dst getBytes:output.data() bytesPerRow:size*4 fromRegion:span mipmapLevel:0];
    assert(input == output);
    output.fill(0);
    if ([device supportsTextureSampleCount:2]) {
        Surface msaa, msaaDepth;
        auto multi = [queue commandBuffer];
        assert(msaa.match(target(device, format, size, size, 2, MTLTextureType2DMultisample)));
        assert(msaaDepth.match(target(device, MTLPixelFormatDepth32Float, size, size, 2,
                                      MTLTextureType2DMultisample)));
        assert(seedHistory(multi, msaa, msaaDepth));
        check(multi);
    }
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
    assert(!local.waiting && local.cooldown == 6);
    for (unsigned remaining = 5; remaining; --remaining) {
        auto recovery = [queue commandBuffer];
        local.submitted(recovery);
        check(recovery);
        assert(local.cooldown == remaining);
    }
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

void particlePixels(id<MTLDevice> device, id<MTLCommandQueue> queue) {
    using namespace enhanced::particles;
    assert(!match("") && !match(std::string(8381, 'x')));
    Library library;
    auto fragment = library.compile(device);
    assert(fragment && fragment == library.compile(device));

    // Each row encodes one vertex tint and each column one texture value.
    auto vertexLibrary = MRCTransfer([device newLibraryWithSource:[NSString stringWithUTF8String:R"metal(
        #include <metal_stdlib>
        using namespace metal;
        struct V {
            float4 position [[position]];
            float4 tint [[user(locn0)]];
            float3 uv [[user(locn2)]];
        };
        vertex V grid(uint i [[vertex_id]]) {
            float2 q = float2((i << 1) & 2, i & 2);
            return {float4(q * float2(2, -2) + float2(-1, 1), 0, 1),
                    float4((q.y * 256 - .5f) / 255.f), float3(q.x, .5f, 1)};
        }
    )metal"] options:nil error:nullptr]);
    auto desc = MRCTransfer([MTLRenderPipelineDescriptor new]);
    auto vertex = MRCTransfer([vertexLibrary newFunctionWithName:@"grid"]);
    desc.Get().vertexFunction = vertex;
    auto attachment = desc.Get().colorAttachments[0];
    attachment.pixelFormat = format;
    auto texture = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                     width:256 height:1 mipmapped:NO];
    texture.storageMode = MTLStorageModeShared;
    texture.usage = MTLTextureUsageShaderRead;
    texture.textureType = MTLTextureType2DArray;
    auto input = MRCTransfer([device newTextureWithDescriptor:texture]);
    std::array<uint32_t, 256> ramp{};
    for (unsigned i = 0; i < 256; ++i)
        ramp[i] = 0x01010101u * i;
    [input replaceRegion:MTLRegionMake2D(0,0,256,1) mipmapLevel:0 slice:0 withBytes:ramp.data()
             bytesPerRow:1024 bytesPerImage:1024];
    texture.height = 256;
    texture.textureType = MTLTextureType2D;
    texture.usage = MTLTextureUsageRenderTarget;
    auto dst = MRCTransfer([device newTextureWithDescriptor:texture]);
    auto sampling = MRCTransfer([MTLSamplerDescriptor new]);
    auto sampler = MRCTransfer([device newSamplerStateWithDescriptor:sampling]);
    PixelShaderConstants constants{};
    constants.texdims[0] = {256, 1, 256, 1};
    auto buffer = MRCTransfer([device newBufferWithBytes:&constants length:sizeof(constants)
                                                options:MTLResourceStorageModeShared]);

    for (bool blend : {false, true}) {
        attachment.blendingEnabled = blend;
        attachment.sourceRGBBlendFactor = MTLBlendFactorZero;
        attachment.destinationRGBBlendFactor = MTLBlendFactorSource1Alpha;
        MTLRenderPipelineReflection *reflection = nil;
        NSError *error = nil;
        int tries = 0;
        auto state = MRCTransfer(pipeline(desc, fragment, reflection, error, [&] {
            ++tries;
            return [device newRenderPipelineStateWithDescriptor:desc error:&error];
        }));
        assert(state && !error && tries == 1 && !desc.Get().fragmentFunction);
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = dst;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(1,1,1,1);
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        auto cmd = [queue commandBuffer];
        auto enc = [cmd renderCommandEncoderWithDescriptor:pass];
        [enc setRenderPipelineState:state];
        [enc setFragmentTexture:input atIndex:0];
        [enc setFragmentSamplerState:sampler atIndex:0];
        [enc setFragmentBuffer:buffer offset:0 atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
        check(cmd);
        std::array<uint32_t, 256*256> pixels{};
        [dst getBytes:pixels.data() bytesPerRow:1024 fromRegion:MTLRegionMake2D(0,0,256,256)
           mipmapLevel:0];
        for (unsigned y = 0; y < 256; ++y) {
            for (unsigned x = 0; x < 256; ++x) {
                unsigned rgb = std::min(255u, (2*y*(x + (x >> 7)) + 128) >> 8);
                unsigned alpha = rgb == 1 ? 0 : rgb;
                unsigned actual = pixels[y * 256 + x];
                assert((actual & 0xffffff) == (blend ? alpha : rgb) * 0x010101u);
                assert((actual >> 24) == ((alpha >> 2) * 255 + 31) / 63);
            }
        }
    }
    // Simulate a rejected optional function. The retry must receive a clean
    // descriptor, reflection and error pointer.
    desc.Get().fragmentFunction = fragment;
    Library alternate;
    auto optional = alternate.compile(device);
    for (bool enabled : {false, true}) {
        MTLRenderPipelineReflection *reflection = nil;
        NSError *error = nil;
        unsigned calls = 0;
        auto state = MRCTransfer(pipeline(desc, enabled ? optional : nil, reflection, error, [&] {
            ++calls;
            if (enabled && calls == 1) {
                error = [NSError errorWithDomain:@"test" code:1 userInfo:nil];
                return (id<MTLRenderPipelineState>)nil;
            }
            assert(!error && !reflection && desc.Get().fragmentFunction == fragment);
            return [device newRenderPipelineStateWithDescriptor:desc error:&error];
        }));
        assert(state && !error && calls == (enabled ? 2u : 1u));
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
        particlePixels(device, queue);
    }
}
