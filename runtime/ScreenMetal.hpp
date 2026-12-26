// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Screen.hpp"
#include "VideoBackends/Metal/MRCHelpers.h"
#import <Metal/Metal.h>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

namespace enhanced::motion {
// The producer snapshots the UI once. Every view reads identical geometry
// and font textures. Metal retains the buffers until their last GPU use.
struct ScreenOverlay {
    struct Vertex { float x, y, u, v; uint32_t color; };
    static_assert(sizeof(Vertex) == 20);
    struct Draw {
        ScreenRect clip;
        MRCOwned<id<MTLTexture>> image;
        unsigned first, count;
    };
    MRCOwned<id<MTLBuffer>> vertices, indices;
    std::vector<Draw> commands;
    unsigned vertexCount = 0, indexCount = 0;

    bool allocate(id<MTLDevice> device, unsigned verts, unsigned elements) {
        if (vertices || indices || !verts || !elements || verts > (1u << 20) || elements > (1u << 22))
            return false;
        vertices = MRCTransfer([device newBufferWithLength:verts * sizeof(Vertex)
                                                   options:MTLResourceStorageModeShared]);
        indices = MRCTransfer([device newBufferWithLength:elements * sizeof(uint32_t)
                                                   options:MTLResourceStorageModeShared]);
        return vertices && indices;
    }
    bool appendVertices(const void *src, unsigned count) {
        if (!src || !vertices || count > vertices.Get().length / sizeof(Vertex) - vertexCount)
            return false;
        std::memcpy(static_cast<Vertex *>(vertices.Get().contents) + vertexCount, src, count * sizeof(Vertex));
        vertexCount += count;
        return true;
    }
    template<class Index>
    bool append(id<MTLTexture> image, ScreenRect clip, unsigned w, unsigned h,
                unsigned base, std::span<const Index> elements) {
        if (!indices || !image || image.device != indices.Get().device ||
            image.textureType != MTLTextureType2DArray || image.arrayLength != 1 ||
            image.pixelFormat != MTLPixelFormatRGBA8Unorm || !clip.fits(w, h) ||
            base >= vertexCount || elements.empty() || elements.size() % 3 ||
            elements.size() > indices.Get().length / sizeof(uint32_t) - indexCount)
            return false;
        auto out = static_cast<uint32_t *>(indices.Get().contents) + indexCount;
        for (auto index : elements) {
            if (index >= vertexCount - base)
                return false;
            *out++ = base + index;
        }
        commands.push_back({clip, MRCRetain(image), indexCount, unsigned(elements.size())});
        indexCount += elements.size();
        return true;
    }
    void encode(id<MTLRenderCommandEncoder> enc, id<MTLRenderPipelineState> pipeline,
                unsigned width, unsigned height) const {
        if (commands.empty())
            return;
        const float scale[] = {2.f / width, 2.f / height};
        [enc setViewport:MTLViewport{0, 0, double(width), double(height), 0, 1}];
        [enc setRenderPipelineState:pipeline];
        [enc setVertexBuffer:vertices offset:0 atIndex:0];
        [enc setVertexBytes:scale length:sizeof(scale) atIndex:1];
        for (const auto &draw : commands) {
            auto r = draw.clip;
            [enc setScissorRect:MTLScissorRect{NSUInteger(r.x), NSUInteger(r.y),
                                               NSUInteger(r.width()), NSUInteger(r.height())}];
            [enc setFragmentTexture:draw.image atIndex:0];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:draw.count
                indexType:MTLIndexTypeUInt32 indexBuffer:indices indexBufferOffset:draw.first * sizeof(uint32_t)];
        }
    }
};

// Scale the one-slice resolve directly into a display slot. No backend
// pipeline, decoded state, intermediate render texture or vertex stream.
struct Screen {
    MRCOwned<id<MTLRenderPipelineState>> pipeline, overlayPipeline;

    MTLPixelFormat outputFormat = MTLPixelFormatInvalid;

    bool prepare(id<MTLDevice> device, MTLPixelFormat format) {
        pipeline.Reset();
        overlayPipeline.Reset();
        outputFormat = format;
        constexpr auto source = R"metal(
#include <metal_stdlib>
using namespace metal;
struct ScreenVertex { float4 position [[position]]; float2 uv; };
vertex ScreenVertex screenVertex(uint i [[vertex_id]], constant float4 &crop [[buffer(0)]]) {
    float2 p = float2(i == 1 ? 2 : 0, i == 2 ? 2 : 0);
    return {float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1), crop.xy + p * crop.zw};
}
fragment float4 screenPixel(ScreenVertex in [[stage_in]], texture2d_array<float> image [[texture(0)]]) {
    constexpr sampler linear(coord::normalized, address::clamp_to_edge, filter::linear);
    return image.sample(linear, in.uv, 0);
}
struct UIVertex { packed_float2 position, uv; uchar4 color; };
struct UIFragment { float4 position [[position]]; float2 uv; float4 color; };
vertex UIFragment uiVertex(uint i [[vertex_id]], device const UIVertex *vertices [[buffer(0)]],
                           constant float2 &scale [[buffer(1)]]) {
    UIVertex v = vertices[i];
    return {float4(v.position.x * scale.x - 1, 1 - v.position.y * scale.y, 0, 1),
            v.uv, float4(v.color) / 255.f};
}
fragment float4 uiPixel(UIFragment in [[stage_in]], texture2d_array<float> image [[texture(0)]]) {
    constexpr sampler nearest(coord::normalized, address::clamp_to_edge, filter::nearest);
    return image.sample(nearest, in.uv, 0) * in.color;
}
)metal";
        NSError *error = nil;
        auto library = MRCTransfer([device newLibraryWithSource:[NSString stringWithUTF8String:source]
                                                         options:nil error:&error]);
        auto vs = MRCTransfer([library newFunctionWithName:@"screenVertex"]);
        auto fs = MRCTransfer([library newFunctionWithName:@"screenPixel"]);
        if (vs && fs) {
            auto desc = MRCTransfer([MTLRenderPipelineDescriptor new]);
            desc.Get().vertexFunction = vs;
            desc.Get().fragmentFunction = fs;
            desc.Get().colorAttachments[0].pixelFormat = format;
            pipeline = MRCTransfer([device newRenderPipelineStateWithDescriptor:desc error:&error]);
        }
        auto uiVS = MRCTransfer([library newFunctionWithName:@"uiVertex"]);
        auto uiFS = MRCTransfer([library newFunctionWithName:@"uiPixel"]);
        if (pipeline && uiVS && uiFS) {
            auto desc = MRCTransfer([MTLRenderPipelineDescriptor new]);
            desc.Get().vertexFunction = uiVS;
            desc.Get().fragmentFunction = uiFS;
            auto color = desc.Get().colorAttachments[0];
            color.pixelFormat = format;
            color.blendingEnabled = YES;
            color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            color.sourceAlphaBlendFactor = MTLBlendFactorZero;
            color.destinationAlphaBlendFactor = MTLBlendFactorOne;
            overlayPipeline = MRCTransfer([device newRenderPipelineStateWithDescriptor:desc error:&error]);
        }
        if (!overlayPipeline)
            pipeline.Reset();
        if (!pipeline)
            NSLog(@"Native screen composition unavailable. %@", error);
        return pipeline != nil;
    }

    static bool supports(id<MTLTexture> image, id<MTLTexture> dest, ScreenRect src, ScreenRect dst) {
        return image && dest && image.device == dest.device &&
               image.textureType == MTLTextureType2DArray && image.arrayLength == 1 &&
               image.pixelFormat == MTLPixelFormatRGBA8Unorm &&
               dest.textureType == MTLTextureType2D &&
               (dest.pixelFormat == MTLPixelFormatBGRA8Unorm || dest.pixelFormat == MTLPixelFormatRGBA8Unorm) &&
               src.fits(image.width, image.height) && dst.fits(dest.width, dest.height);
    }

    bool encode(id<MTLCommandBuffer> cmd, id<MTLTexture> image, id<MTLTexture> dest,
                ScreenRect src, ScreenRect dst, const ScreenOverlay &overlay) const {
        const float dx = 1.f / image.width, dy = 1.f / image.height;
        const float crop[] = {src.x * dx, src.y * dy, src.width() * dx, src.height() * dy};
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        auto color = pass.colorAttachments[0];
        color.texture = dest;
        color.loadAction = MTLLoadActionClear;
        color.clearColor = MTLClearColorMake(0, 0, 0, 1);
        color.storeAction = MTLStoreActionStore;
        auto enc = [cmd renderCommandEncoderWithDescriptor:pass];
        if (!enc)
            return false;
        [enc setLabel:@"Enhanced screen"];
        [enc setViewport:MTLViewport{double(dst.x), double(dst.y), double(dst.width()), double(dst.height()), 0, 1}];
        [enc setScissorRect:MTLScissorRect{NSUInteger(dst.x), NSUInteger(dst.y), NSUInteger(dst.width()), NSUInteger(dst.height())}];
        [enc setRenderPipelineState:pipeline];
        [enc setVertexBytes:crop length:sizeof(crop) atIndex:0];
        [enc setFragmentTexture:image atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        overlay.encode(enc, overlayPipeline, dest.width, dest.height);
        [enc endEncoding];
        return true;
    }
};

// Offscreen checks only. Read both complete images on the same ordered
// queue, including the UI, alpha and every pixel of the bars.
struct ScreenCheck {
    using Buffer = MRCOwned<id<MTLBuffer>>;
    static Buffer read(id<MTLCommandBuffer> cmd, id<MTLTexture> image) {
        const NSUInteger pitch = (4 * image.width + 255) & ~NSUInteger(255);
        auto data = MRCTransfer([cmd.device newBufferWithLength:pitch * image.height
                                                      options:MTLResourceStorageModeShared]);
        if (!data)
            return {};
        auto enc = [cmd blitCommandEncoder];
        if (!enc)
            return {};
        [enc copyFromTexture:image sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                  sourceSize:MTLSizeMake(image.width,image.height,1) toBuffer:data destinationOffset:0
       destinationBytesPerRow:pitch destinationBytesPerImage:pitch * image.height];
        [enc endEncoding];
        return data;
    }
    static void compare(id<MTLCommandBuffer> cmd, id<MTLTexture> image, Buffer before,
                        unsigned update, unsigned view) {
        auto after = read(cmd, image);
        if (!before || !after)
            return;
        const unsigned w = image.width, h = image.height;
        [cmd addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if (done.status != MTLCommandBufferStatusCompleted)
                return;
            const auto *a = static_cast<const uint32_t *>(before.Get().contents);
            const auto *b = static_cast<const uint32_t *>(after.Get().contents);
            unsigned changed = 0;
            for (unsigned y = 0; y < h; ++y) {
                const auto offset = y * ((w + 63) & ~63u);
                if (std::memcmp(a + offset, b + offset, w * 4))
                    for (unsigned x = 0; x < w; ++x)
                        changed += a[offset + x] != b[offset + x];
            }
            std::fprintf(stderr, "[eagl-pixels] update=%u view=%u width=%u height=%u changed=%u\n",
                         update, view, w, h, changed);
        }];
    }
};
} // namespace enhanced::motion
