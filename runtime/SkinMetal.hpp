// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Skinning.hpp"
#include "VideoBackends/Metal/MRCHelpers.h"
#include "VideoCommon/ConstantManager.h"
#include <CommonCrypto/CommonDigest.h>
#include <Metal/Metal.h>
#include <mutex>
#include <string_view>
#include <vector>

namespace enhanced::skin {
static_assert(offsetof(VertexShaderConstants, projection) == 8 * 16);
static_assert(offsetof(VertexShaderConstants, materials) == 12 * 16);
static_assert(offsetof(VertexShaderConstants, lights) == 16 * 16);
static_assert(offsetof(VertexShaderConstants, texmatrices) == 56 * 16);
static_assert(offsetof(VertexShaderConstants, transformmatrices) == 80 * 16);
static_assert(offsetof(VertexShaderConstants, normalmatrices) == 144 * 16);
static_assert(offsetof(VertexShaderConstants, posttransformmatrices) == 176 * 16);
static_assert(offsetof(VertexShaderConstants, pixelcentercorrection) == 240 * 16);

// Both full program digests include attribute layout, per-pixel conventions,
// lighting, UV transforms and clip outputs. Any other variant stays original.
inline unsigned lights(std::string_view msl) {
    static constexpr unsigned char two[] = {
        0x01,0xe6,0xb3,0x2d,0xa1,0xef,0xe5,0x10,0x55,0x2d,0xe7,0x15,0xf1,0x97,0x3b,0xea,
        0x5d,0x17,0x5f,0x4b,0x53,0x76,0x4f,0xb8,0x65,0x79,0xf0,0xa9,0x33,0x29,0xc2,0x21};
    static constexpr unsigned char three[] = {
        0x25,0x4c,0x32,0x58,0x4b,0x1f,0xc8,0xe7,0xfb,0x6e,0x22,0xd1,0x7b,0x34,0x9f,0x30,
        0xaf,0xfd,0xa3,0x91,0x6a,0xab,0xc6,0xb1,0xce,0x7a,0xb2,0xa1,0xfa,0xdb,0x2e,0x8c};
    if (msl.size() != 9632 && msl.size() != 9976)
        return 0;
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(msl.data(), static_cast<CC_LONG>(msl.size()), digest);
    if (!std::memcmp(digest, two, sizeof(two)))
        return 2;
    return !std::memcmp(digest, three, sizeof(three)) ? 3 : 0;
}

inline constexpr auto source = R"metal(
#include <metal_stdlib>
using namespace metal;
struct Slot {
    float4 weights;
    float4 bones[3][4];
};
struct Packet {
    uint count, blended, tween;
    float fraction;
    float4 transform[4];
    Slot slots[10];
    float4 previous[30];
};
struct In {
    float4 position [[attribute(0)]];
    uint4 index [[attribute(1)]];
    float3 normal [[attribute(2)]];
    float2 uv [[attribute(8)]];
};
struct Out {
    float4 tint [[user(locn0)]];
    float4 other [[user(locn1)]];
    float3 tex [[user(locn2)]];
    float4 position [[position]];
    float distances [[clip_distance]] [2];
    float c0 [[user(clip0)]];
    float c1 [[user(clip1)]];
};

// Skin in bone space before applying the model transform. Each vertex
// selects one of ten influence sets by the first row of its XF matrix.
inline float3x4 skinRows(constant Packet &p, uint index) {
    constant Slot &s = p.slots[index / 3];
    float4 blended[4];
    for (uint i = 0; i < 4; ++i) {
        blended[i] = s.bones[0][i] * s.weights.x;
        if (s.weights.w != 0) {
            blended[i] = fma(s.bones[1][i], float4(s.weights.y), blended[i]);
            blended[i] = fma(s.bones[2][i], float4(s.weights.z), blended[i]);
        }
    }
    float3x4 result;
    for (uint r = 0; r < 3; ++r) {
        float4 row = blended[0] * p.transform[0][r];
        for (uint i = 1; i < 4; ++i)
            row = fma(blended[i], float4(p.transform[i][r]), row);
        result[r] = row;
    }
    return result;
}

inline Out run(In in, constant float4 *v, constant Packet &p, uint lights) {
    uint index = in.index.x;
    float3x4 rows;
    float3x3 n;
    bool native = index % 3 == 0 && index / 3 < p.count && p.count <= 10;
    if (native) {
        rows = skinRows(p, index);
        // Require an exact pose on the game frame. On an intermediate view
        // allow a small rounding difference before interpolation. Unexpected
        // data uses the original position AND normal rows for this slot.
        for (uint i = 0; i < 3; ++i) {
            float4 original = v[80 + index + i];
            native = native && (p.tween && p.fraction < 1
                ? all(abs(rows[i] - original) <= 1.e-5f * (1 + abs(original)))
                : all(rows[i] == original));
        }
    }
    if (native) {
        if (p.tween && p.fraction < 1)
            for (uint i = 0; i < 3; ++i)
                rows[i] = mix(p.previous[index+i], rows[i], p.fraction);
        n = float3x3(rows[0].xyz, rows[1].xyz, rows[2].xyz);
    } else {
        uint j = 80 + min(index, 61u), k = 144 + min(index & 31u, 29u);
        rows = float3x4(v[j], v[j+1], v[j+2]);
        n = float3x3(v[k].xyz, v[k+1].xyz, v[k+2].xyz);
    }
    float4 world = float4(in.position * rows, 1);
    float3 normal = fast::normalize(in.normal * n);
    int4 accum = as_type<int4>(v[12]);
    accum.w = 255;
    for (uint i = 0; i < lights; ++i) {
        float3 d = fast::normalize(v[19+5*i].xyz - world.xyz);
        if (length(d) == 0)
            d = normal;
        accum.xyz += int3(round(float3(as_type<int4>(v[16+5*i]).xyz) *
                                fast::max(0.f, dot(d, normal))));
    }
    accum = clamp(accum, int4(0), int4(255));
    Out out;
    out.tint = float4((as_type<int4>(v[14]) * (accum + (accum >> 7))) >> 8) / 255.f;
    out.other = 0;
    float4 c = float4(select(in.uv, float2(1), isnan(in.uv)), 1, 1);
    float3 t = float3(dot(c, v[56]), dot(c, v[57]), 1);
    out.tex = float3(dot(v[237].xyz, t) + v[237].w, dot(v[238].xyz, t) + v[238].w,
                     dot(v[239].xyz, t) + v[239].w);
    if (out.tex.z == 0)
        out.tex.xy = fast::clamp(out.tex.xy * .5f, float2(-1), float2(1));
    float4 pos = float4(dot(v[8], world), dot(v[9], world), dot(v[10], world), dot(v[11], world));
    float z = pos.z * .9999998807907104f;
    out.c0 = out.distances[0] = z + pos.w;
    out.c1 = out.distances[1] = -z;
    pos.z = pos.w * v[240].w - pos.z * v[240].z;
    pos.xy = pos.xy * sign(v[240].xy * float2(1, -1)) - v[240].xy * pos.w;
    out.position = pos;
    return out;
}
vertex Out skin2(In in [[stage_in]], constant float4 *v [[buffer(1)]], constant Packet &p [[buffer(3)]]) {
    return run(in, v, p, 2);
}
vertex Out skin3(In in [[stage_in]], constant float4 *v [[buffer(1)]], constant Packet &p [[buffer(3)]]) {
    return run(in, v, p, 3);
}
)metal";

struct Library {
    std::once_flag once;
    MRCOwned<id<MTLFunction>> two, three;

    id<MTLFunction> compile(id<MTLDevice> device, unsigned n) {
        std::call_once(once, [&] {
            NSError *error = nil;
            auto lib = MRCTransfer([device newLibraryWithSource:[NSString stringWithUTF8String:source]
                                                        options:nil error:&error]);
            if (!lib)
                std::fprintf(stderr, "[skin] compile failed: %s\n", error.localizedDescription.UTF8String);
            two = MRCTransfer([lib newFunctionWithName:@"skin2"]);
            three = MRCTransfer([lib newFunctionWithName:@"skin3"]);
        });
        return n == 2 ? two : three;
    }
    id<MTLFunction> match(id<MTLDevice> device, std::string_view msl) {
        unsigned n = enabled() ? lights(msl) : 0;
        return n ? compile(device, n) : nil;
    }
};

template <class Build>
id<MTLRenderPipelineState> pipeline(MTLRenderPipelineDescriptor *desc, id<MTLFunction> function,
                                    MTLRenderPipelineReflection *&reflection, NSError *&error,
                                    Build build) {
    if (function) {
        auto original = MRCRetain(desc.vertexFunction);
        desc.vertexFunction = function;
        auto result = build();
        desc.vertexFunction = original;
        if (result && !error)
            return result;
        [result release];
        reflection = nil;
        error = nil;
    }
    return build();
}

inline constexpr Packet empty{};
inline thread_local const Packet *current = &empty;
// Leave XF untouched when the vertex stage has its own previous pose.
inline bool interpolated() {
    return current->tween != 0;
}

inline void bind(id<MTLRenderCommandEncoder> enc, const VertexShaderConstants &v, unsigned indices) {
    auto *s = play::session;
    auto &q = queue;
    if (s)
        q.sync(s->logical, s->motionEpoch);
    current = s && s->single && !s->pausedView ? q.find(v) : nullptr;
    if (current) {
        ++q.hits;
        q.blends += current->blended;
        q.poses += current->tween;
        q.indices += indices;
    } else {
        current = &empty;
        ++q.misses;
    }
    static const bool trace = std::getenv("RISING_SUN_SKIN_STATS");
    if (s && (trace || s->profiling) &&
        ((q.hits + q.misses) % 512 == 1 || (q.hits == 1 && current != &empty)))
        std::fprintf(stderr, "[skin] uploads=%u rejected=%u draws=%u fallback=%u weighted=%u tween=%u indices=%u\n",
                     q.uploads, q.rejected, q.hits, q.misses, q.blends, q.poses, q.indices);
    [enc setVertexBytes:current length:sizeof(Packet) atIndex:3];
}

// The encoder copies bytes immediately. Scene replay also needs its own
// immutable copy once the game thread resumes writing the capture queue.
inline unsigned record(std::vector<unsigned char> &storage) {
    const unsigned offset = storage.size();
    auto *bytes = reinterpret_cast<const unsigned char *>(current);
    storage.insert(storage.end(), bytes, bytes + sizeof(Packet));
    return offset;
}
inline void replay(id<MTLRenderCommandEncoder> enc, const unsigned char *storage, float fraction) {
    Packet packet;
    std::memcpy(&packet, storage, sizeof(packet));
    packet.fraction = fraction >= 0 && fraction < 1 ? fraction : 1;
    [enc setVertexBytes:&packet length:sizeof(Packet) atIndex:3];
}
} // namespace enhanced::skin
