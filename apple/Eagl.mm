// SPDX-License-Identifier: GPL-3.0-or-later
#import <Metal/Metal.h>
#include "Eagl.hpp"

namespace enhanced::eagl {
namespace {
// The caller owns the render pass, transform and material. A resident mesh
// owns immutable vertex storage and retains no pointers into guest memory.
struct ResidentMesh {
    id<MTLBuffer> vertices;
    std::array<uint8_t, MaxVertices / 3> lengths;
    unsigned count;

    ResidentMesh(id<MTLDevice> device, const Mesh &mesh)
        : vertices([device newBufferWithBytes:mesh.data()
                                       length:mesh.vertices * mesh.src.format.stride()
                                      options:MTLResourceStorageModeShared]),
          count(mesh.runs) {
        for (unsigned i = 0; i < count; ++i)
            lengths[i] = mesh.strips[i].count;
    }

    void encode(id<MTLRenderCommandEncoder> encoder, unsigned instances = 1) const {
        [encoder setVertexBuffer:vertices offset:0 atIndex:0];
        unsigned first = 0;
        for (unsigned i = 0; i < count; ++i) {
            [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:first
                        vertexCount:lengths[i] instanceCount:instances];
            first += lengths[i];
        }
    }
};
} // namespace

// Verification only. Draw the actual mesh in its own coordinate system
// before EAGL sets up GX. Three orthographic views handle vertical surfaces.
// Read a small coverage mask without touching the game's framebuffer.
unsigned checkMetal(const Mesh &mesh) {
    @autoreleasepool {
        if (!mesh.storage)
            return 0;
        auto device = MTLCreateSystemDefaultDevice();
        ResidentMesh resident(device, mesh);
        if (!resident.vertices)
            return 0;
        NSString *source = @R"(
            #include <metal_stdlib>
            using namespace metal;
            struct Params { float4 low, scale; uint stride; };
            vertex float4 project(device const float *v [[buffer(0)]],
                                  constant Params &p [[buffer(1)]],
                                  uint i [[vertex_id]], uint view [[instance_id]]) {
                uint offset = i * p.stride;
                float3 q = (float3(v[offset], v[offset+1], v[offset+2]) - p.low.xyz)
                           * p.scale.xyz - 1.0f;
                return float4(view == 0 ? q.xy : view == 1 ? q.yz : q.zx, 0.5f, 1.0f);
            }
            fragment float4 mask() { return float4(1); }
        )";
        auto library = [device newLibraryWithSource:source options:nil error:nullptr];
        if (!library)
            return 0;
        auto pipeline = [MTLRenderPipelineDescriptor new];
        pipeline.vertexFunction = [library newFunctionWithName:@"project"];
        pipeline.fragmentFunction = [library newFunctionWithName:@"mask"];
        pipeline.colorAttachments[0].pixelFormat = MTLPixelFormatR8Unorm;
        auto state = [device newRenderPipelineStateWithDescriptor:pipeline error:nullptr];
        constexpr unsigned side = 64;
        auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                      width:side height:side mipmapped:NO];
        desc.usage = MTLTextureUsageRenderTarget;
        desc.storageMode = MTLStorageModeShared;
        auto image = [device newTextureWithDescriptor:desc];
        auto queue = [device newCommandQueue];
        if (!state || !image || !queue)
            return 0;

        struct alignas(16) Params {
            float low[4], scale[4];
            unsigned stride;
        } p{};
        p.stride = mesh.src.format.stride() / sizeof(float);
        for (unsigned axis = 0; axis < 3; ++axis) {
            float lo = 1e6f, hi = -1e6f;
            for (unsigned i = 0; i < mesh.vertices; ++i) {
                float v;
                std::memcpy(&v, mesh.data() + (p.stride * i + axis) * sizeof(v), sizeof(v));
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
            p.low[axis] = lo;
            p.scale[axis] = hi > lo ? 2.f / (hi - lo) : 0.f;
        }
        auto target = [MTLRenderPassDescriptor renderPassDescriptor];
        target.colorAttachments[0].texture = image;
        target.colorAttachments[0].loadAction = MTLLoadActionClear;
        target.colorAttachments[0].storeAction = MTLStoreActionStore;
        auto command = [queue commandBuffer];
        auto encoder = [command renderCommandEncoderWithDescriptor:target];
        [encoder setRenderPipelineState:state];
        [encoder setVertexBytes:&p length:sizeof(p) atIndex:1];
        resident.encode(encoder, 3);
        [encoder endEncoding];
        [command commit];
        [command waitUntilCompleted];
        if (command.status != MTLCommandBufferStatusCompleted)
            return 0;
        std::array<uint8_t, side * side> pixels{};
        [image getBytes:pixels.data() bytesPerRow:side fromRegion:MTLRegionMake2D(0, 0, side, side)
            mipmapLevel:0];
        return std::count(pixels.begin(), pixels.end(), 255);
    }
}
} // namespace enhanced::eagl
