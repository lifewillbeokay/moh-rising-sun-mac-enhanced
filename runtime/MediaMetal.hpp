// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Presentation.hpp"
#include "VideoBackends/Metal/MRCHelpers.h"
#import <Metal/Metal.h>

namespace enhanced::presentation {
// The optional filter runs before the original YUV conversion and before
// subtitles, loading progress or icons. Use a separate tracked destination
// per plane, never replacing the original entry in the game's texture cache.
struct MediaFilter {
    MRCOwned<id<MTLComputePipelineState>> pipeline;
    std::array<MRCOwned<id<MTLTexture>>, 3> planes;
    bool attempted = false;
    void compile(id<MTLDevice> device) {
        attempted = true;
        static constexpr auto source = R"metal(
#include <metal_stdlib>
using namespace metal;
float4 weights(float t) {
    float t2 = t*t, t3 = t2*t;
    return float4(-t + 2*t2 - t3, 2 - 5*t2 + 3*t3, t + 4*t2 - 3*t3, -t2 + t3) * 0.5f;
}
// The game supplies linear video bytes through 8x4 tiled textures.
// Translate each logical tap independently, including across tile edges.
uint2 movieTexel(uint2 p, uint width) {
    uint index = p.y * width + p.x;
    uint tile = index / 32;
    return uint2((tile % (width / 8)) * 8 + index % 8,
                 (p.y / 4) * 4 + (index / 8) % 4);
}
kernel void resample(texture2d_array<float, access::read> src [[texture(0)]],
                     texture2d_array<float, access::write> dst [[texture(1)]],
                     constant uint& movie [[buffer(0)]],
                     uint2 pos [[thread_position_in_grid]]) {
    int2 size(src.get_width(), src.get_height());
    float2 uv = (float2(pos) + 0.5f) * float2(size) /
                float2(dst.get_width(), dst.get_height()) - 0.5f;
    int2 base = int2(floor(uv)) - 1;
    float4 wx = weights(fract(uv.x)), wy = weights(fract(uv.y));
    float4 result = 0;
    for (int y = 0; y < 4; ++y) {
        float4 row = 0;
        for (int x = 0; x < 4; ++x) {
            int2 point = clamp(base + int2(x,y), int2(0), size - 1);
            uint2 tap = movie ? movieTexel(uint2(point), src.get_width()) : uint2(point);
            row += wx[x] * src.read(tap, 0);
        }
        result += wy[y] * row;
    }
    dst.write(saturate(result), pos, 0);
}
)metal";
        NSError *error = nil;
        auto lib = MRCTransfer([device newLibraryWithSource:[NSString stringWithUTF8String:source]
                                                  options:nil error:&error]);
        auto fn = MRCTransfer([lib newFunctionWithName:@"resample"]);
        if (fn)
            pipeline = MRCTransfer([device newComputePipelineStateWithFunction:fn error:&error]);
        if (!pipeline)
            NSLog(@"Enhanced media filter unavailable. %@", error);
    }

    id<MTLTexture> prepare(id<MTLTexture> src, unsigned unit, int scale) {
        const auto factor = multiplier(binding, unit, scale);
        if (factor <= 1 || src.textureType != MTLTextureType2DArray || src.arrayLength != 1 ||
            src.pixelFormat != MTLPixelFormatRGBA8Unorm || src.mipmapLevelCount != 1)
            return nil;
        if (binding == Media::Movie && (src.width % 8 || src.height % 4))
            return nil;
        if (!attempted)
            compile(src.device);
        if (!pipeline)
            return nil;
        auto &dst = planes[unit];
        const auto w = src.width * factor, h = src.height * factor;
        if (!dst || dst.Get().width != w || dst.Get().height != h) {
            auto desc = MRCTransfer([MTLTextureDescriptor new]);
            desc.Get().textureType = MTLTextureType2DArray;
            desc.Get().pixelFormat = src.pixelFormat;
            desc.Get().width = w;
            desc.Get().height = h;
            desc.Get().storageMode = MTLStorageModePrivate;
            desc.Get().usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
            dst = MRCTransfer([src.device newTextureWithDescriptor:desc]);
            if (play::session->testing && dst)
                std::fprintf(stderr, "[media] unit=%u %lux%lu -> %lux%lu\n",
                             unit, src.width, src.height, w, h);
        }
        return dst;
    }

    void encode(id<MTLComputeCommandEncoder> enc, id<MTLTexture> src, id<MTLTexture> dst) {
        [enc setComputePipelineState:pipeline];
        const uint32_t movie = binding == Media::Movie;
        [enc setBytes:&movie length:sizeof(movie) atIndex:0];
        [enc setTexture:src atIndex:0];
        [enc setTexture:dst atIndex:1];
        [enc dispatchThreads:MTLSizeMake(dst.width, dst.height, 1)
            threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    }
};
inline MediaFilter filter;
} // namespace enhanced::presentation
