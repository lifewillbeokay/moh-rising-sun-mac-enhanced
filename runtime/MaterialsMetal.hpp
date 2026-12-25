// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <CommonCrypto/CommonDigest.h>
#include <Metal/Metal.h>
#include "VideoBackends/Metal/MRCHelpers.h"
#include "VideoCommon/ConstantManager.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <span>
#include <string_view>

namespace enhanced::materials {
// The material model also determines the number of texture/sampler pairs.
// Function constants remove unused stages, coordinates and bindings.
enum Model : unsigned { Solid, Diffuse, Decal, Layered };
enum Option : unsigned {
    Fog = 1, Cutout = 2, Bright = 4, BrightAlpha = 8, TintFirst = 16, Fade = 32, Mask = 64
};
struct Program {
    Model model;
    unsigned options;
    size_t bytes;
    char digest[2 * CC_SHA256_DIGEST_LENGTH + 1];
};

// Only recognize exact pinned pixel programs. Unknown TEV operations, depth
// modes, alpha comparisons and shader generator revisions use the original.
// No game textures, per-scene IDs or user data enter this table.
inline constexpr Program programs[] = {
    {Solid, 0, 6865,
     "168b10976bac694c4ebb4426262765f867d0a988549d5b65e3ac659ce3240e02"},
    {Solid, Fog, 7367,
     "00d3c38c80b3be10302fd4f7ae9eb15467e1d853c203aa3c6487e919760f662b"},
    {Solid, Fog | Cutout | Bright, 7546,
     "2f9c73dabc60eac9bbce0713dce1949146eb9446e885de313ff8041d31773302"},
    {Diffuse, 0, 8341,
     "2c056f7de98bc92285202ce6ca7efb83ebebc7203e038af19fc7ad580e3e0aea"},
    {Diffuse, Bright, 8367,
     "fab841958254a6cd53c2f3f29becfd28a7e9bfc4c7caa3280a8cbed85b07771f"},
    {Diffuse, Cutout, 8494,
     "a6e0b2d7c9c05811a7ed56a4f4312e5b96fa68c9cf60d909dcfe09393186159e"},
    {Diffuse, Fog | Bright, 8869,
     "41de4ec911e59b086a580cb9bce41f1ffcff8e424ecfa870335ddbc61e9d23fe"},
    {Diffuse, Fog | Cutout, 8996,
     "11397158b36194063d114c3c341176de68d26bd06aa91bc6d1de00ae0ef6f26b"},
    {Diffuse, Cutout | Bright, 8520,
     "f4641aa245a08644d5037d96679e2cf2cab442e194eab96b754ab564de75d833"},
    {Diffuse, Cutout | TintFirst, 8494,
     "cee7a7df13a1274686c2689c9e9c6b4c2a4b6bdec73853a59cd89d5a64e321f4"},
    {Diffuse, Fog | Cutout | Bright, 9022,
     "3120f05648c96bc6163032a50278e2ff2889d32247b0805d0944c1c8428bfbbc"},
    {Diffuse, Cutout | Bright | Fade, 10466,
     "89fe8a1d14110549df965c7816e1c73bc89565bfdaee08bdaa28c73ec600086c"},
    {Diffuse, Fog | Cutout | Bright | Fade, 10968,
     "4cc72c657b15c891ffb60776c46891d3bc3880c7c5a90c9bc11bd5afacfbad8e"},
    {Diffuse, Fog | Bright | BrightAlpha | TintFirst, 8883,
     "d0ec667c71119fb6f683eba3f0528c5ad0f79d331fcb75cabd488a807047485b"},
    {Decal, Bright, 10703,
     "ccf4bd57d02bf6b738ee3365cc1bc99c2121a0396110436830d42d79c97b0a01"},
    {Decal, Fog | Bright, 11205,
     "6edacaecfef1c3c4e3a9bf947a905076cab1247ee149d45f289fc8bb55a4da1a"},
    {Decal, Fog | Cutout | Bright, 11358,
     "d668f997f2668fc6f19ee737823c0bc538c7a3b3564edb90b5a346af809f06be"},
    {Decal, Cutout | Bright | Fade, 12802,
     "939ff3d69af5f0cf949af3c4bae8fd2f0bbe3494a48c50288c293b78a1b24db3"},
    {Decal, Fog | Cutout | Bright | Fade, 13304,
     "bc8837f1a42f7abcd5a70c0074309b4ed3e622c173caa71767b4357cdcbf0803"},
    {Layered, Fog | Bright, 12588,
     "6e74de6fce72b0fdf35a0c9215831031cba7c4848986d8d9723756437c00476d"},
    {Layered, Fog | Cutout | Bright, 12741,
     "8c06b5ce0c6bba621201ff548e03a9689fe387391cc1434b4af708060b2816fe"},
    {Layered, Fog | Cutout | Bright | Mask, 12798,
     "5e3065f8a9f5fffd157d28eb83008f4421067d12edd654d697afa0119c93ff6f"},
};
constexpr auto Count = std::size(programs);
inline size_t identify(std::string_view msl, std::span<const Program> candidates = programs) {
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    bool hashed = false;
    for (size_t i = 0; i < candidates.size(); ++i) {
        const auto &p = candidates[i];
        if (p.bytes != msl.size())
            continue;
        if (!hashed) {
            CC_SHA256(msl.data(), CC_LONG(msl.size()), digest);
            hashed = true;
        }
        constexpr auto hex = "0123456789abcdef";
        size_t n = 0;
        while (n < sizeof(digest) && p.digest[2*n] == hex[digest[n] >> 4] &&
               p.digest[2*n+1] == hex[digest[n] & 15])
            ++n;
        if (n == sizeof(digest))
            return i;
    }
    return candidates.size();
}

static_assert(offsetof(PixelShaderConstants, alpha) == 8 * 16);
static_assert(offsetof(PixelShaderConstants, texdims) == 9 * 16);
static_assert(offsetof(PixelShaderConstants, fogcolor) == 27 * 16);
static_assert(offsetof(PixelShaderConstants, fogi) == 28 * 16);
static_assert(offsetof(PixelShaderConstants, fogf) == 29 * 16);
static_assert(offsetof(PixelShaderConstants, pack2) == 53 * 16);

inline constexpr auto source = R"metal(
#include <metal_stdlib>
using namespace metal;
constant uint layers [[function_constant(0)]];
constant uint flags [[function_constant(1)]];
constant bool textured = layers >= 1;
constant bool detail = layers >= 2;
constant bool layered = layers == 3;
constant bool fog = flags & 1;
constant bool cutout = flags & 2;
constant bool bright = flags & 4;
constant bool brightAlpha = flags & 8;
constant bool tintFirst = flags & 16;
constant bool fade = flags & 32;
constant bool mask = flags & 64;

struct Surface {
    float4 color [[user(locn0), centroid_perspective]];
    float4 secondary [[user(locn1), centroid_perspective, function_constant(fade)]];
    float3 uv0 [[user(locn2), centroid_perspective, function_constant(textured)]];
    float3 uv1 [[user(locn3), centroid_perspective, function_constant(detail)]];
    float3 uv2 [[user(locn4), centroid_perspective, function_constant(layered)]];
};
struct Output {
    float4 color [[color(0), index(0)]];
    float4 blend [[color(0), index(1)]];
};

inline ushort4 channels(float4 c) {
    return ushort4(int4(round(c * 255.f)) & 255);
}
inline ushort4 sampleAt(float3 p, constant int4 *u, uint unit,
                        texture2d_array<float> image, sampler s) {
    float2 uv = p.z == 0.f ? p.xy : p.xy / p.z;
    // Project and wrap through the original signed 24-bit coordinate format.
    int4 dim = u[9 + unit] * 128;
    int2 q = int2(uv * float2(dim.zw));
    float2 coord = float2((q << 8) >> 8) / float2(dim.xy);
    float lod = float(extract_bits(u[53 + unit].z, 8u, 16u)) / 256.f;
    return channels(image.sample(s, coord, 0, bias(lod)));
}

// 8-bit weights map to [0,256]. The largest rounded numerator is 65408.
// Preserve the order of modulation and rounding at each material layer.
template<class T> inline T factor(T t) { return t + (t >> 7); }
template<class T> inline T quantize(T n, bool twice) {
    return twice ? min(T((n + ushort(64)) >> 7), T(255)) : (n + ushort(128)) >> 8;
}
inline ushort3 over(ushort3 a, ushort3 b, ushort alpha, bool twice = false) {
    ushort w = factor(alpha);
    return quantize(a * (ushort(256) - w) + b * w, twice);
}

fragment Output surface(Surface in [[stage_in]], float4 pos [[position]],
                        constant int4 *u [[buffer(0)]],
                        texture2d_array<float> t0 [[texture(0), function_constant(textured)]],
                        texture2d_array<float> t1 [[texture(1), function_constant(detail)]],
                        texture2d_array<float> t2 [[texture(2), function_constant(layered)]],
                        sampler s0 [[sampler(0), function_constant(textured)]],
                        sampler s1 [[sampler(1), function_constant(detail)]],
                        sampler s2 [[sampler(2), function_constant(layered)]]) {
    ushort4 tint = channels(in.color);
    ushort4 c;
    if (!textured) {
        c = ushort4(clamp(int4(round(in.color * 255.f)) * int4(bright ? int3(2) : int3(1), 1),
                          int4(0), int4(255)));
    } else {
        ushort4 base = sampleAt(in.uv0, u, 0, t0, s0);
        if (layered) {
            ushort4 mid = sampleAt(in.uv1, u, 1, t1, s1);
            ushort4 top = sampleAt(in.uv2, u, 2, t2, s2);
            ushort3 under = quantize(base.rgb * factor(base.a), false);
            ushort3 paint = mask
                ? over(under, quantize(top.rgb * factor(top.a), false), mid.a)
                : over(over(under, mid.rgb, mid.a), top.rgb, top.a);
            c = ushort4(quantize(tint.rgb * factor(paint), bright), 255);
        } else {
            ushort4 n = tintFirst ? tint * factor(base) : base * factor(tint);
            c = ushort4(quantize(n.rgb, bright && !detail && !fade), quantize(n.a, brightAlpha));
            if (detail) {
                ushort4 decal = quantize(sampleAt(in.uv1, u, 1, t1, s1) * factor(tint), false);
                c.rgb = over(c.rgb, decal.rgb, decal.a, bright && !fade);
            }
            if (fade) {
                ushort weight = factor(channels(in.secondary).a);
                c.a = quantize(quantize(c.a * weight, false) * weight, false);
                c.rgb = min(c.rgb * ushort(2), ushort3(255));
            }
        }
    }
    if (cutout && int(c.a) <= u[8].x)
        discard_fragment();
    if (c.a == 1)
        c.a = 0;
    if (fog) {
        int z = clamp(int((1.f - pos.z) * 16777216.f), 0, 16777215);
        float2 scale = as_type<float2>(u[29].xy);
        float eye = (scale.x * 16777216.f) / float(u[28].y - (z >> u[28].w));
        int w = int(round(fast::clamp(eye - scale.y, 0.f, 1.f) * 256.f));
        c.rgb = ushort3((int3(c.rgb) * (256 - w) + u[27].rgb * w) >> 8);
    }
    return {float4(float3(c.rgb) / 255.f, float(c.a >> 2) / 63.f),
            float4(0.f, 0.f, 0.f, float(c.a) / 255.f)};
}
)metal";

// Optional diagnostic counters track actual indexed draws. Weak keys do not
// prolong pipeline lifetime or count a reused pointer as a material hit.
struct Stats {
    std::mutex mutex;
    MRCOwned<NSMapTable *> active = MRCRetain([NSMapTable weakToStrongObjectsMapTable]);
    unsigned draws = 0, native = 0;
    uint64_t indices = 0, accelerated = 0;
};
inline bool tracing() {
    static const bool enabled = std::getenv("RISING_SUN_MATERIAL_STATS") != nullptr;
    return enabled;
}
inline bool enabled() {
    static const bool on = !std::getenv("RISING_SUN_NO_NATIVE_MATERIALS") &&
                           !std::getenv("RISING_SUN_NO_NATIVE_RENDERER") &&
                           !std::getenv("RISING_SUN_NO_NATIVE_OPT");
    return on;
}
inline Stats &stats() {
    static Stats instance;
    return instance;
}
inline void submitted(id<MTLRenderPipelineState> pipe, unsigned count) {
    if (!tracing())
        return;
    auto &s = stats();
    std::lock_guard lock(s.mutex);
    if (pipe && [s.active objectForKey:pipe]) {
        ++s.native;
        s.accelerated += count;
    }
    s.indices += count;
    if (++s.draws % 4096 == 0)
        std::fprintf(stderr, "[materials] draws=%u native=%u indices=%llu native_indices=%llu\n",
                     s.draws, s.native, s.indices, s.accelerated);
}

// One per Metal object cache. The backend can compile pipelines concurrently.
// Keep successful functions alive until cache teardown and cache failures too.
struct Library {
    std::once_flag initialize;
    MRCOwned<id<MTLLibrary>> library;
    std::array<std::once_flag, Count> ready{};
    std::array<MRCOwned<id<MTLFunction>>, Count> functions;

    id<MTLFunction> specialize(id<MTLDevice> device, size_t index) {
        if (index >= Count || !device)
            return nil;
        std::call_once(initialize, [&] {
            NSError *error = nil;
            library = MRCTransfer([device newLibraryWithSource:[NSString stringWithUTF8String:source]
                                                      options:nil error:&error]);
            if (!library && tracing())
                std::fprintf(stderr, "[materials] library failed %s\n", error.localizedDescription.UTF8String);
        });
        if (!library)
            return nil;
        std::call_once(ready[index], [&] {
            const auto &p = programs[index];
            auto constants = MRCTransfer([MTLFunctionConstantValues new]);
            [constants setConstantValue:&p.model type:MTLDataTypeUInt atIndex:0];
            [constants setConstantValue:&p.options type:MTLDataTypeUInt atIndex:1];
            NSError *error = nil;
            functions[index] = MRCTransfer([library newFunctionWithName:@"surface"
                                                        constantValues:constants error:&error]);
            if (!functions[index] && tracing())
                std::fprintf(stderr, "[materials] variant %zu failed %s\n", index,
                             error.localizedDescription.UTF8String);
        });
        return functions[index];
    }
    id<MTLFunction> compile(id<MTLDevice> device, std::string_view msl) {
        if (!enabled())
            return nil;
        return specialize(device, identify(msl));
    }
    void built(id<MTLFunction> function, id<MTLRenderPipelineState> pipe, NSError *error) {
        if (!tracing())
            return;
        std::fprintf(stderr, "[materials] pipeline=%d\n", bool(function && pipe && !error));
        if (function && pipe && !error) {
            auto &s = stats();
            std::lock_guard lock(s.mutex);
            [s.active setObject:@YES forKey:pipe];
        }
    }
};
} // namespace enhanced::materials
