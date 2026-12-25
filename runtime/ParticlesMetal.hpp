// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <CommonCrypto/CommonDigest.h>
#include <Metal/Metal.h>
#include "VideoBackends/Metal/MRCHelpers.h"
#include "VideoCommon/ConstantManager.h"
#include <cstddef>
#include <cstring>
#include <mutex>
#include <string_view>

namespace enhanced::particles {
// Recognize only the pinned backend's single-stage, dual-source particle program.
// A change to the generator, sampling mode or TEV state falls back automatically.
// The comparison is made once at pipeline creation, never per draw.
inline bool match(std::string_view msl) {
    if (msl.size() != 8381)
        return false;
    static constexpr unsigned char key[CC_SHA256_DIGEST_LENGTH] = {
        0x7c,0x1c,0xcb,0x7a,0xd8,0xf8,0x68,0x07,0x48,0xa9,0x26,0x8f,0xf4,0x7e,0xe0,0xd6,
        0x26,0x49,0xee,0xc6,0x61,0x4b,0x99,0x00,0xb2,0xda,0xa0,0x29,0xa9,0x0a,0x93,0x2c};
    unsigned char digest[sizeof(key)];
    CC_SHA256(msl.data(), static_cast<CC_LONG>(msl.size()), digest);
    return std::memcmp(digest, key, sizeof(key)) == 0;
}

static_assert(offsetof(PixelShaderConstants, texdims) == 9 * 16);
static_assert(offsetof(PixelShaderConstants, pack2) == 53 * 16);
inline constexpr auto source = R"metal(
#include <metal_stdlib>
using namespace metal;
struct In {
    float4 tint [[user(locn0), centroid_perspective]];
    float3 uv [[user(locn2), centroid_perspective]];
};
struct Out {
    float4 color [[color(0), index(0)]];
    float4 blend [[color(0), index(1)]];
};
fragment Out main0(In in [[stage_in]], constant int4* p [[buffer(0)]],
                   texture2d_array<float> image [[texture(0)]], sampler s [[sampler(0)]]) {
    // Project, truncate to signed 24-bit fixed coordinates, then sample with signed LOD bias.
    float2 uv = in.uv.z == 0.f ? in.uv.xy : in.uv.xy / in.uv.z;
    int2 fixedUV = int2(uv * float2(p[9].zw * 128));
    float2 coord = float2((fixedUV << 8) >> 8) / float2(p[9].xy * 128);
    float lod = float(extract_bits(p[53].z, 8u, 16u)) / 256.f;
    float4 tex = image.sample(s, coord, 0, bias(lod));
    ushort4 t = ushort4(round(tex * 255.f)) & ushort(255);
    ushort4 c = ushort4(round(in.tint * 255.f)) & ushort(255);
    // The largest numerator is 255 * 256 + 64. Preserve the TEV rounding
    // and distinct six-bit framebuffer and eight-bit blend alpha values.
    ushort4 v = min((c * (t + (t >> 7)) + ushort(64)) >> 7, ushort(255));
    v.a = v.a == 1 ? 0 : v.a;
    return {float4(float3(v.rgb) / 255.f, float(v.a >> 2) / 63.f),
            float4(0.f, 0.f, 0.f, float(v.a) / 255.f)};
}
)metal";

// One instance per device cache. Keep the original compiled shader and disk
// cache intact so a failed specialization never invalidates a working program.
struct Library {
    std::once_flag once;
    MRCOwned<id<MTLFunction>> function;

    id<MTLFunction> compile(id<MTLDevice> device) {
        std::call_once(once, [&] {
            auto lib = MRCTransfer([device newLibraryWithSource:[NSString stringWithUTF8String:source]
                                                        options:nil error:nullptr]);
            function = MRCTransfer([lib newFunctionWithName:@"main0"]);
        });
        return function;
    }
};

template <class Build>
id<MTLRenderPipelineState> pipeline(MTLRenderPipelineDescriptor *desc, id<MTLFunction> fast,
                                    MTLRenderPipelineReflection *&reflection, NSError *&error,
                                    Build build) {
    if (fast) {
        auto original = MRCRetain(desc.fragmentFunction);
        desc.fragmentFunction = fast;
        auto result = build();
        desc.fragmentFunction = original;
        if (result && !error)
            return result;
        [result release];
        reflection = nil;
        error = nil;
    }
    return build();
}
} // namespace enhanced::particles
