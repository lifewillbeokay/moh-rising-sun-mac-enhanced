// SPDX-License-Identifier: GPL-3.0-or-later
#include "MaterialsMetal.hpp"
#include <algorithm>
#include <cassert>
#include <string>
#include <vector>

using namespace enhanced::materials;

namespace {
constexpr unsigned Extent = 256;
using Color = std::array<int, 4>;
using Pixels = std::vector<uint32_t>;

Color texel(unsigned layer, unsigned x) {
    return {int((37*x + 19*layer) % 256), int((251*x + 43*layer) % 256),
            int((x + 17*layer) % 256), int((x * (1 + 50*layer) + 7*layer) % 256)};
}
uint32_t pack(Color c) {
    return unsigned(c[0]) | unsigned(c[1]) << 8 | unsigned(c[2]) << 16 | unsigned(c[3]) << 24;
}

// Scalar, signed fixed-point model of a single TEV interpolation. Preserve
// the original multiply, scale and rounding order independently of the MSL.
int mix(int a, int b, int c, bool twice = false) {
    const int n = 256*a + (b - a) * (c + c/128);
    return std::clamp(((twice ? 2 : 1) * n + 128) / 256, 0, 255);
}
uint32_t expected(const Program &p, unsigned x, int tint, bool blend) {
    const auto base = texel(0, x), decal = texel(1, 255-x), top = texel(2, x);
    const auto flags = p.options;
    Color out{};
    for (int i = 0; i < 4; ++i) {
        const int shade = i == 1 ? 255-tint : tint;
        const bool twice = flags & (i == 3 ? BrightAlpha : Bright);
        if (p.model == Solid) {
            out[i] = std::min(255, twice ? 2*shade : shade);
        } else if (p.model == Layered) {
            const int a = mix(0, base[i], base[3]);
            const int b = mix(0, top[i], top[3]);
            const int color = flags & Mask ? mix(a, b, decal[3]) :
                mix(mix(a, decal[i], decal[3]), top[i], top[3]);
            out[i] = i == 3 ? 255 : mix(0, shade, color, twice);
        } else {
            const bool scale = p.model == Diffuse && !(flags & Fade) && twice;
            out[i] = flags & TintFirst ? mix(0, shade, base[i], scale)
                                       : mix(0, base[i], shade, scale);
            if (p.model == Decal && i < 3)
                out[i] = mix(out[i], mix(0, decal[i], shade), mix(0, decal[3], tint),
                             twice && !(flags & Fade));
            if (flags & Fade)
                out[i] = i == 3 ? mix(0, mix(0, out[i], x), x) :
                                  std::min(255, out[i]*2);
        }
    }
    if ((flags & Cutout) && out[3] <= 70)
        return 0xffffffffu;
    if (out[3] == 1)
        out[3] = 0;
    for (int i = 0; i < 3; ++i) {
        if (flags & Fog)
            out[i] = (160*out[i] + 96*Color{34,143,210,0}[i]) / 256;
        if (blend)
            out[i] = out[3];
    }
    out[3] = (out[3]/4 * 255 + 31) / 63;
    return pack(out);
}

struct Grid {
    id<MTLDevice> device;
    MRCOwned<id<MTLCommandQueue>> queue;
    MRCOwned<id<MTLFunction>> vertex;
    MRCOwned<id<MTLBuffer>> uniform;
    MRCOwned<id<MTLSamplerState>> sampler;
    MRCOwned<id<MTLTexture>> target;
    std::array<MRCOwned<id<MTLTexture>>, 3> images;
    explicit Grid(id<MTLDevice> d) : device(d), queue(MRCTransfer([d newCommandQueue])) {
        // Each row has its own tint. Include projected UV, zero denominator,
        // negative UV with repeat addressing, and a reversed second layer.
        auto lib = MRCTransfer([d newLibraryWithSource:[NSString stringWithUTF8String:R"metal(
            #include <metal_stdlib>
            using namespace metal;
            struct Vertex {
                float4 position [[position]];
                float4 color [[user(locn0)]];
                float4 secondary [[user(locn1)]];
                float3 a [[user(locn2)]];
                float3 b [[user(locn3)]];
                float3 c [[user(locn4)]];
            };
            vertex Vertex grid(uint i [[vertex_id]]) {
                float2 q = float2((i << 1) & 2, i & 2);
                float t = (q.y * 256 - .5f) / 255.f;
                float w = (q.x * 256 - .5f) / 255.f;
                return {float4(q * float2(2, -2) + float2(-1, 1), .5, 1),
                        float4(t,1.f-t,t,t), float4(1.f-t,0,1,w), float3(q.x*2,1,2),
                        float3(1.f-q.x,.5,0), float3(q.x-1.f,.5,1)};
            }
        )metal"] options:nil error:nullptr]);
        vertex = MRCTransfer([lib newFunctionWithName:@"grid"]);
        assert(vertex && queue);
        auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                            width:Extent height:1 mipmapped:NO];
        desc.textureType = MTLTextureType2DArray;
        desc.storageMode = MTLStorageModeShared;
        desc.usage = MTLTextureUsageShaderRead;
        PixelShaderConstants block{};
        for (unsigned i = 0; i < images.size(); ++i) {
            images[i] = MRCTransfer([d newTextureWithDescriptor:desc]);
            std::array<uint32_t, Extent> row{};
            for (unsigned x = 0; x < Extent; ++x)
                row[x] = pack(texel(i, x));
            [images[i] replaceRegion:MTLRegionMake2D(0,0,Extent,1) mipmapLevel:0 slice:0
                       withBytes:row.data() bytesPerRow:Extent*4 bytesPerImage:Extent*4];
            block.texdims[i] = {Extent, 1, Extent, 1};
        }
        block.alpha[0] = 70;
        block.fogcolor = {34, 143, 210, 0};
        block.fogi = {0, 16777216, 0, 1};
        block.fogf = {.375f, .125f, 0, 0};
        uniform = MRCTransfer([d newBufferWithBytes:&block length:sizeof(block)
                                              options:MTLResourceStorageModeShared]);
        desc.textureType = MTLTextureType2D;
        desc.usage = MTLTextureUsageRenderTarget;
        desc.height = Extent;
        target = MRCTransfer([d newTextureWithDescriptor:desc]);
        auto sd = MRCTransfer([MTLSamplerDescriptor new]);
        sd.Get().sAddressMode = MTLSamplerAddressModeRepeat;
        sampler = MRCTransfer([d newSamplerStateWithDescriptor:sd]);
    }

    Pixels render(id<MTLFunction> fragment, bool blend, Model model) {
        auto desc = MRCTransfer([MTLRenderPipelineDescriptor new]);
        desc.Get().vertexFunction = vertex;
        desc.Get().fragmentFunction = fragment;
        auto color = desc.Get().colorAttachments[0];
        color.pixelFormat = target.Get().pixelFormat;
        color.blendingEnabled = blend;
        color.sourceRGBBlendFactor = MTLBlendFactorZero;
        color.destinationRGBBlendFactor = MTLBlendFactorSource1Alpha;
        NSError *err = nil;
        MTLRenderPipelineReflection *reflection = nil;
        auto pipeline = MRCTransfer([device newRenderPipelineStateWithDescriptor:desc
                                  options:MTLPipelineOptionBindingInfo reflection:&reflection error:&err]);
        if (err)
            std::fprintf(stderr, "%s\n", err.localizedDescription.UTF8String);
        assert(pipeline);
        // Native scene capture uses pipeline reflection to copy exactly
        // these bindings into the packet replayed on the Metal worker.
        unsigned textures = 0, samplers = 0;
        for (id<MTLBinding> arg in reflection.fragmentBindings) {
            if (arg.type == MTLBindingTypeTexture)
                textures |= 1u << arg.index;
            if (arg.type == MTLBindingTypeSampler)
                samplers |= 1u << arg.index;
        }
        assert(textures == (1u << model) - 1 && samplers == textures);
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = target;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(1,1,1,1);
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        auto cmd = [queue commandBuffer];
        auto encoder = [cmd renderCommandEncoderWithDescriptor:pass];
        [encoder setRenderPipelineState:pipeline];
        [encoder setFragmentBuffer:uniform offset:0 atIndex:0];
        for (unsigned i = 0; i < model; ++i) {
            [encoder setFragmentTexture:images[i] atIndex:i];
            [encoder setFragmentSamplerState:sampler atIndex:i];
        }
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        assert(cmd.status == MTLCommandBufferStatusCompleted);
        Pixels output(Extent*Extent);
        [target getBytes:output.data() bytesPerRow:Extent*4 fromRegion:MTLRegionMake2D(0,0,Extent,Extent)
             mipmapLevel:0];
        return output;
    }
};
} // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::string_view(argv[1]) == "off") {
        assert(!enabled());
        return 0;
    }
    assert(enabled());
    // Same lengths occur in the real inventory. Validate exact selection
    // without shipping generated shader source or game content.
    constexpr Program candidates[] = {
        {Solid, 0, 3, "0000000000000000000000000000000000000000000000000000000000000000"},
        {Diffuse, 0, 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}
    };
    assert(identify("abc", candidates) == 1);
    assert(identify("abd", candidates) == std::size(candidates));
    assert(identify("abcd", candidates) == std::size(candidates));
    @autoreleasepool {
        auto device = MRCTransfer(MTLCreateSystemDefaultDevice());
        if (!device)
            return 77;
        Grid grid(device);
        Library library;
        assert(!library.compile(device, "") && !library.specialize(device, Count));
        assert(!library.specialize(nil, 0));
        for (size_t i = 0; i < Count; ++i) {
            const auto &p = programs[i];
            assert(std::string_view(p.digest).size() == CC_SHA256_DIGEST_LENGTH * 2);
            assert(!library.compile(device, std::string(p.bytes, 'x')));
            auto fn = library.specialize(device, i);
            assert(fn && library.specialize(device, i) == fn);
            for (bool blend : {false, true}) {
                auto pixels = grid.render(fn, blend, p.model);
                if (p.options & Cutout && p.model != Layered) {
                    const auto discarded = std::count(pixels.begin(), pixels.end(), 0xffffffffu);
                    assert(discarded > 0 && discarded < Extent*Extent);
                }
                for (unsigned y = 0; y < Extent; ++y)
                    for (unsigned x = 0; x < Extent; ++x)
                        assert(pixels[y*Extent+x] == expected(p, x, y, blend));
            }
        }
    }
    return 0;
}
