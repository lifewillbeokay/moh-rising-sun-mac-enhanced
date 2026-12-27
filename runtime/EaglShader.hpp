// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace enhanced::eagl {
// The positions lie on the Metal subpixel grid. Zero fills unused
// lanes with the pixel center for 1x and 2x targets.
struct SampleOffsets {
    __fp16 x[4], y[4];
};
static_assert(sizeof(SampleOffsets) == 16);

// Fixed layout shared with the scene encoder. Stride is in words.
struct alignas(16) Uniforms {
    Matrix model, uv[3], normal;
    float fog[4];
    float projection[8], bias[4];
    unsigned stride, layers, mask, alpha;
    Skeleton actor;
    PointLights points;
    SampleOffsets offsets;
};
static_assert(offsetof(Uniforms, offsets) == 320 + sizeof(Skeleton) + sizeof(PointLights));
static_assert(sizeof(Uniforms) == 1024);

constexpr char shader[] = R"metal(
#include <metal_stdlib>
using namespace metal;
struct Params {
    float4 model[3], uv[9], normal[3], fog, projection, depth, bias;
    uint stride, layers, mask, alpha;
    float4 bones[30], ambient, colors[3], directions[3];
    float4 points[4];
    uint4 pointRGB;
    uint lightCount;
    packed_float3 inheritedNormal;
    half4 sampleX, sampleY;
};
struct Screen {
    float4 position [[position]];
    float2 uv;
};
vertex Screen screenTriangle(uint i [[vertex_id]]) {
    float2 uv = float2(i == 1 ? 2.f : 0.f, i == 2 ? 2.f : 0.f);
    return {float4(uv * float2(2, -2) + float2(-1, 1), 0, 1), uv};
}
constexpr sampler screenSampler(coord::normalized, address::clamp_to_edge, filter::linear);
fragment float4 expandView(Screen in [[stage_in]], texture2d<float> view [[texture(0)]]) {
    return view.sample(screenSampler, in.uv);
}
fragment float4 historyBlend(Screen in [[stage_in]], texture2d<float> prior [[texture(0)]],
                             constant uint4 &params [[buffer(0)]]) {
    // The history overlay is a textured game quad. Sample at the game's
    // pixel center and truncate to seven fractional bits in *guest* texels.
    float2 uv = (in.position.xy + (7.f / 12.f - 0.5f)) / float2(params.xy);
    float2 grid = float2(640, 448) * float(128u >> params.w);
    uv = trunc(uv * grid) / grid;
    float3 c = prior.sample(screenSampler, uv).rgb;
    return float4(round(c * 255.f), float(params.z)) / 255.f;
}
// The reference renderer promotes RGB565 feedback to RGB8 in true
// color mode. Preserve its truncation after filtering the resolved view.
fragment float4 historyCopyRGB8(Screen in [[stage_in]], texture2d<float> current [[texture(0)]]) {
    ushort3 c = ushort3(current.sample(screenSampler, in.uv).rgb * 255.f);
    return float4(float3(c) / 255.f, 1);
}
fragment float4 historyCopy(Screen in [[stage_in]], texture2d<float> current [[texture(0)]]) {
    // RGB565 copy. Downsample before truncating to the destination channels.
    ushort3 c = ushort3(round(current.sample(screenSampler, in.uv).rgb * 255.f));
    return float4(float3(c >> ushort3(3, 2, 3)) / float3(31, 63, 31), 1);
}

struct Vertex {
    float4 position [[position]];
    // On a partially covered MSAA pixel evaluate the material inside
    // the triangle, including the alpha used for cutout coverage.
    float4 color [[centroid_perspective]];
    float3 uv0 [[centroid_perspective]];
    float3 baseCenter [[center_perspective]];
    float2 corner [[center_perspective]];
    float3 uv1 [[centroid_perspective]];
    float3 uv2 [[centroid_perspective]];
    float opacity [[centroid_perspective]];
    float distance [[centroid_perspective]];
};

inline float3 mul(constant float4 *rows, float4 v) {
    return float3(dot(rows[0], v), dot(rows[1], v), dot(rows[2], v));
}
vertex Vertex transform(device const uint *vertices [[buffer(0)]],
                        constant Params &p [[buffer(1)]], uint i [[vertex_id]]) {
    device const uint *v = vertices + i * p.stride;
    bool actor = (p.mask & 4) != 0;
    constant float4 *rows = actor ? p.bones + 3 * v[6] : p.model;
    float3 e = mul(rows, float4(as_type<float3>(uint3(v[0], v[1], v[2])), 1));
    Vertex o;
    o.position = float4(dot(p.projection.xy, e.xz), dot(p.projection.zw, e.yz),
                        -(p.depth.x * e.z + p.depth.y), -e.z);
    if (p.mask & 16)
        o.position = float4(p.projection.x * e.x + p.projection.y,
                            p.projection.z * e.y + p.projection.w,
                            -(p.depth.x * e.z + p.depth.y), 1);
    o.position.xy -= o.position.w * p.depth.zw;
    o.distance = -e.z;
    o.opacity = 1;
    if (p.mask & 2) {
        // Falloff materials use a white light at the camera, clamped
        // diffuse alpha, and two successive opacity multiplications.
        float3 n = as_type<float3>(uint3(v[3], v[4], v[5]));
        float3 normal = mul(p.normal, float4(n, 0));
        float d = dot(normal, normal) * dot(e, e);
        float amount = d > 0.f ? saturate(dot(normal, -e) * rsqrt(d)) : 0.f;
        o.opacity = round(amount * 255.f);
    }
    o.color = float4(as_type<uchar4>(v[6])) / 255.f;
    if (p.lightCount) {
        float3 raw = p.layers ? as_type<float3>(uint3(v[3], v[4], v[5])) : float3(p.inheritedNormal);
        float3 n = mul(p.normal, float4(raw, 0));
        n = dot(n, n) > 0 ? normalize(n) : float3(0);
        float3 lit = float3(as_type<uchar4>(v[6]).rgb);
        for (uint j = 0; j < p.lightCount; ++j) {
            float3 delta = p.points[j].xyz - e;
            float squared = dot(delta, delta);
            float diffuse = squared > 0 ? saturate(dot(n, delta) * rsqrt(squared)) : 0;
            float brightness = diffuse / (1.f + p.points[j].w * squared);
            lit += round(float3(as_type<uchar4>(p.pointRGB[j]).rgb) * brightness);
        }
        o.color.rgb = min(lit, 255.f) / 255.f;
    } else if (actor || (p.mask & (64 | 128))) {
        float3 n = (p.mask & 64) ? p.normal[0].xyz : as_type<float3>(uint3(v[3], v[4], v[5]));
        float3 normal = mul(rows, float4(n, 0));
        normal = dot(normal, normal) > 0 ? normalize(normal) : float3(0);
        float3 tint = p.ambient.xyz;
        for (uint j = 0; j < 3; ++j) {
            float3 direction = normalize(p.directions[j].xyz - e);
            tint += round(p.colors[j].xyz * max(0.f, dot(normal, direction)));
        }
        int3 light = clamp(int3(tint), int3(0), int3(255));
        int3 rgb = actor ? int3(255) : int3(as_type<uchar4>(v[6]).rgb);
        o.color = float4(float3((rgb * (light + (light >> 7))) >> 8) / 255.f,
                         actor ? 1.f : o.color.a);
    }
    float3 coords[3] = {};
    const bool environment = (p.mask & 256) != 0;
    for (uint j = 0; j < (environment ? 1u : p.layers); ++j) {
        float2 st = as_type<float2>(uint2(v[7 + 2*j], v[8 + 2*j]));
        coords[j] = mul(p.uv + j * 3, float4(st, 1, 1));
    }
    if (environment) {
        float3 n = as_type<float3>(uint3(v[3], v[4], v[5]));
        coords[1] = mul(p.uv + 3, float4(n, 1));
    }
    o.uv0 = coords[0];
    o.baseCenter = coords[0];
    o.corner = float2(i & 1, (i >> 1) & 1);
    o.uv1 = coords[1];
    o.uv2 = coords[2];
    return o;
}

// Nonnegative normalized channels. At the first half-step, adding .5f
// to the float just below .5f rounds up to 1. Use the predecessor of
// .5f so that value truncates to zero while the exact tie still rounds
// up. At the larger half-steps the float spacing is already wider.
constant float RoundBias = 0x1.fffffep-2f;
inline ushort4 channel8(float4 value) {
    // Round the product to float before adding the bias. Contracting
    // these operations in only one fragment program can change a texel
    // by a level at the half-step after bilinear filtering.
#pragma clang fp contract(off)
    float4 scaled = value * 255.f;
    return ushort4(scaled + RoundBias);
}
inline ushort4 fetch(texture2d<float> t, sampler s, float3 coord, float lod,
                     float3 center = 0.f, bool base = false) {
    float2 uv = coord.z == 0.f ? coord.xy : coord.xy / coord.z;
    float2 scale = 128.f * float2(t.get_width(), t.get_height());
    int2 q = int2(uv * scale);
    float2 st = float2((q << 8) >> 8) / scale;
    if (base && t.get_num_mip_levels() > 1) {
        // Keep the covered texel at MSAA edges. Derivatives of centroids
        // can change with the coverage of adjacent fragments, even when
        // replaying a frozen draw. Measure the footprint at pixel centers.
        float2 uvCenter = center.z == 0.f ? center.xy : center.xy / center.z;
        float2 grid = trunc(uvCenter * scale) / scale;
        float factor = exp2(lod);
        return channel8(t.sample(s, st, gradient2d(dfdx(grid) * factor, dfdy(grid) * factor)));
    }
    return channel8(t.sample(s, st, bias(lod)));
}
inline bool accepts(uint value, uint test) {
    uint ref = test & 255;
    switch (test >> 8) {
    case 0: return false;
    case 1: return value < ref;
    case 2: return value == ref;
    case 3: return value <= ref;
    case 4: return value > ref;
    case 5: return value != ref;
    case 6: return value >= ref;
    default: return true;
    }
}
// Integer interpolation keeps both endpoints exact. The combined
// numerator stays below 65536 even with the rounding term.
template<class T> inline T weight(T v) { return v + (v >> 7); }
template<class T> inline T scale8(T n, bool twice = false) {
    return twice ? min(T((n + ushort(64)) >> 7), T(255)) : (n + ushort(128)) >> 8;
}
inline ushort3 over(ushort3 a, ushort3 b, ushort alpha, bool twice = false) {
    ushort w = weight(alpha);
    return scale8(a * (ushort(256) - w) + b * w, twice);
}

inline float4 solidColor(Vertex in, constant Params &p) {
    ushort4 c = channel8(in.color);
    if (!accepts(c.a, p.alpha))
        discard_fragment();
    if (!(p.mask & 32))
        c.rgb = min(ushort3(255), c.rgb * ushort(2));
    return float4(c) / 255.f;
}

fragment float4 solid(Vertex in [[stage_in]], constant Params &p [[buffer(0)]]) {
    return solidColor(in, p);
}

// Two coincident 2x sample patterns retain independent depth and color
// for the game frame (bits 0-1) and midpoint (bits 2-3). Only draws with
// identical particle positions and tint can write both pairs together.
struct Masked {
    float4 color [[color(0)]];
    uint coverage [[sample_mask]];
};
fragment Masked pairedSolid(Vertex in [[stage_in]], constant Params &p [[buffer(0)]]) {
    return Masked{solidColor(in, p), p.mask >> 16};
}

// Single-texture particles, only when depth is read-only and both RGB
// blend equations make zero source alpha a no-op. The general material
// converts alpha 1 to zero before blending. Keep its exact UV quantization
// and integer channel math, even on the transparent edges of smoke.
struct ParticleOut {
    float4 position [[position]];
    float2 uv [[centroid_perspective]];
    float2 centerUV [[center_perspective]];
    float2 corner [[center_perspective]];
    uint tint [[flat]];
};
vertex ParticleOut particleTransform(device const uint *vertices [[buffer(0)]],
                                     constant Params &p [[buffer(1)]], uint i [[vertex_id]]) {
    device const uint *v = vertices + i * p.stride;
    ParticleOut o;
    o.tint = v[6];
    o.uv = as_type<float2>(uint2(v[7], v[8]));
    o.centerUV = o.uv;
    o.corner = float2(i & 1, (i >> 1) & 1);
    // The CPU verified a uniform quad tint and read-only depth. Clip
    // the whole quad before rasterization when its alpha is zero.
    if (!(o.tint >> 24)) {
        o.position = float4(0.f, 0.f, -1.f, 1.f);
        return o;
    }
    float3 e = mul(p.model, float4(as_type<float3>(uint3(v[0], v[1], v[2])), 1));
    o.position = float4(dot(p.projection.xy, e.xz), dot(p.projection.zw, e.yz),
                        -(p.depth.x * e.z + p.depth.y), -e.z);
    o.position.xy -= o.position.w * p.depth.zw;
    return o;
}

// Use the center on the shared diagonal of additive billboards and
// affine sprites if every sample lies inside the quad. One sample can
// miss a narrow quad even when its center lies inside.
// On that outer edge use the covered centroid. Project sample offsets
// onto local corners, independent of mirrored or wrapped texture UVs.
inline float2 quadUV(constant Params &p, float2 corner, float2 center, float2 centroidUV,
                     bool boundInterior = false) {
    if (!(p.mask & 512))
        return centroidUV;
    float2 dx = dfdx(corner), dy = dfdy(corner);
    // Every MSAA offset is within half a pixel per axis. For the interior
    // of large additive billboards this bound proves all samples stay in
    // the quad. Keep the exact footprint test near edges and for the
    // general material used to check the optimized particle pass.
    if (boundInterior && all((abs(dx) + abs(dy)) * .5f < min(corner, 1.f - corner) - .0001f))
        return center;
    float4 u = corner.x + dx.x * float4(p.sampleX) + dy.x * float4(p.sampleY);
    float4 v = corner.y + dx.y * float4(p.sampleX) + dy.y * float4(p.sampleY);
    bool inside = all(min(u, v) >= 0.f) && all(max(u, v) <= 1.f);
    return inside ? center : centroidUV;
}

[[early_fragment_tests]]
fragment float4 particleRGB(ParticleOut in [[stage_in]], constant Params &p [[buffer(0)]],
                            texture2d<float> image [[texture(0)]], sampler s [[sampler(0)]]) {
    // The encoder verified bounded coordinates for all four corners.
    // Preserve the 7-bit sub-texel grid, including negative fractions.
    float2 scale = 128.f * float2(image.get_width(), image.get_height());
    float2 uv = quadUV(p, in.corner, in.centerUV, in.uv, true);
    float2 st = trunc(uv * scale) / scale;
    ushort4 t = channel8(image.sample(s, st, bias(p.bias.x)));
    if (!t.a)
        discard_fragment();
    ushort4 tint = ushort4(as_type<uchar4>(in.tint));
    ushort4 c = scale8(tint * weight(t), true);
    if (c.a <= 1)
        discard_fragment();
    return float4(c) / 255.f;
}

inline ushort3 mixFog(ushort3 color, ushort3 fog, float amount) {
    // The weights sum to 256, so no channel exceeds 255 * 256.
    ushort w = ushort(saturate(amount) * 256.f + RoundBias);
    return (color * (ushort(256) - w) + fog * w) >> 8;
}

inline float4 finishColor(Vertex in, constant Params &p, ushort4 c) {
    if (c.a == 1)
        c.a = 0;
    if (p.fog.w > 0.f || p.fog.y > p.fog.x) {
        uint color = as_type<uint>(p.fog.z);
        ushort3 fog = ushort3((color >> 24), (color >> 16) & 255, (color >> 8) & 255);
        float amount;
        if (p.fog.w > 0.f) {
            int z = clamp(int((1.f - in.position.z) * 16777216.f), 0, 16777215);
            amount = p.fog.x / float(int(p.fog.w) - (z >> 2)) - p.fog.y;
        } else {
            amount = (in.distance - p.fog.x) / (p.fog.y - p.fog.x);
        }
        c.rgb = mixFog(c.rgb, fog, amount);
    }
    return float4(c) / 255.f;
}

inline float4 materialColor(Vertex in, constant Params &p, texture2d<float> t0, texture2d<float> t1,
                            texture2d<float> t2, sampler s0, sampler s1, sampler s2) {
    ushort4 tint = channel8(in.color);
    bool particle = (p.mask & 8) != 0;
    float3 uv = in.uv0;
    if (p.mask & 512)
        uv.xy = quadUV(p, in.corner, in.baseCenter.xy, uv.xy);
    ushort4 base = fetch(t0, s0, uv, p.bias.x, in.baseCenter, !particle);
    ushort4 n = particle ? tint * weight(base) : base * weight(tint);
    bool fade = (p.mask & 2) != 0;
    ushort4 c = ushort4(scale8(n.rgb, p.layers == 1 && !fade && !(p.mask & (4 | 32))), scale8(n.a, particle));
    if (p.layers > 1) {
        ushort4 mid = fetch(t1, s1, in.uv1, p.bias.y);
        if (p.mask & 256) {
            // Saturate the environment addition before applying vertex
            // lighting and overbright. Keep alpha from the base layer.
            c.rgb = scale8(min(base.rgb + mid.rgb, ushort3(255)) * weight(tint.rgb), true);
        } else if (p.layers == 2) {
            ushort4 decal = scale8(mid * weight(tint));
            c.rgb = over(c.rgb, decal.rgb, decal.a, !fade);
        } else {
            ushort4 top = fetch(t2, s2, in.uv2, p.bias.z);
            ushort3 under = scale8(base.rgb * weight(base.a));
            ushort3 paint = (p.mask & 1)
                ? over(under, scale8(top.rgb * weight(top.a)), mid.a)
                : over(over(under, mid.rgb, mid.a), top.rgb, top.a);
            c = ushort4(scale8(tint.rgb * weight(paint), true), 255);
        }
    }
    if (fade) {
        ushort w = weight(ushort(round(in.opacity)));
        c.a = scale8(scale8(c.a * w) * w);
        c.rgb = min(c.rgb * ushort(2), ushort3(255));
    }
    if (!accepts(c.a, p.alpha))
        discard_fragment();
    return finishColor(in, p, c);
}

// For rain and smoke without a cutout, compile out the discard itself.
// A runtime always-pass comparison still changes how the M1 samples
// coverage at the diagonal of thin, translucent fogged billboards.
fragment float4 fogParticle(Vertex in [[stage_in]], constant Params &p [[buffer(0)]],
                            texture2d<float> image [[texture(0)]], sampler s [[sampler(0)]]) {
    // The encoder guarantees one particle layer without camera fade.
    // Keep the general UV, tint and fog math, including alpha writes.
    ushort4 tint = channel8(in.color);
    ushort4 base = fetch(image, s, in.uv0, p.bias.x);
    return finishColor(in, p, scale8(tint * weight(base), true));
}

// Identity texture coordinates, bounded UVs, no depth writes. Keep
// centroid sampling and coverage even on fully transparent quads.
// Clipping them in the vertex shader changed additive MSAA edges.
fragment float4 flatFog(Vertex in [[stage_in]], constant Params &p [[buffer(0)]],
                        texture2d<float> image [[texture(0)]], sampler s [[sampler(0)]]) {
    float2 scale = 128.f * float2(image.get_width(), image.get_height());
    float2 st = trunc(in.uv0.xy * scale) / scale;
    ushort4 t = channel8(image.sample(s, st, bias(p.bias.x)));
    ushort4 c = scale8(channel8(in.color) * weight(t), true);
    if (c.a <= 1)
        return float4(0.f);
    return finishColor(in, p, c);
}

fragment float4 shade(Vertex in [[stage_in]], constant Params &p [[buffer(0)]],
                      texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]],
                      texture2d<float> t2 [[texture(2)]], sampler s0 [[sampler(0)]],
                      sampler s1 [[sampler(1)]], sampler s2 [[sampler(2)]]) {
    return materialColor(in, p, t0, t1, t2, s0, s1, s2);
}
fragment Masked pairedShade(Vertex in [[stage_in]], constant Params &p [[buffer(0)]],
                             texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]],
                             texture2d<float> t2 [[texture(2)]], sampler s0 [[sampler(0)]],
                             sampler s1 [[sampler(1)]], sampler s2 [[sampler(2)]]) {
    return Masked{materialColor(in, p, t0, t1, t2, s0, s1, s2), p.mask >> 16};
}

struct ResolvedPair {
    float4 real [[color(0)]];
    float4 middle [[color(1)]];
};
// Native RGBA8 MSAA rounds an odd sum upward. Averaging normalized
// floats directly can round a channel down by one on the silhouette.
inline float4 average2(float4 a, float4 b) {
    float4 sum = round(a * 255.f) + round(b * 255.f);
    return floor((sum + 1.f) * .5f) / 255.f;
}
fragment ResolvedPair resolvePair(Screen in [[stage_in]], texture2d_ms<float, access::read> image [[texture(0)]]) {
    uint2 p = uint2(in.position.xy);
    return ResolvedPair{average2(image.read(p, 0), image.read(p, 1)),
                        average2(image.read(p, 2), image.read(p, 3))};
}
)metal";
} // namespace enhanced::eagl
