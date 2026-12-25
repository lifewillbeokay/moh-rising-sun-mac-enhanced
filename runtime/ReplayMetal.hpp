// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "DisplayMetal.hpp"
#include "SkinMetal.hpp"
#include <cstring>

namespace enhanced::motion {
// Record only draws in the current render pass. The original encoder has
// already bound the resources. Metal retains them until this same command
// buffer completes. Nothing here survives a pass except pose history and
// our private textures. Never issue a query, copy to RAM or write a bbox.
struct Draw {
    id<MTLRenderPipelineState> pipeline;
    id<MTLDepthStencilState> depth;
    MTLDepthClipMode clip;
    MTLCullMode cull;
    MTLViewport viewport;
    MTLScissorRect scissor;
    id<MTLTexture> textures[8];
    id<MTLSamplerState> samplers[8];
    float mins[8], maxs[8];
    unsigned textureCount, samplerCount;
    id<MTLBuffer> vertices, indices, ps, vs;
    unsigned vsOffset, psOffset;
    unsigned vertexMask, fragmentMask;
    unsigned bytes, length;
    unsigned skin = 0;
    bool gx;
    MTLPrimitiveType prim;
    unsigned vertex, first, count;

    void replay(id<MTLRenderCommandEncoder> enc, id<MTLBuffer> uniforms,
                const unsigned char *storage, const Draw *prior = nullptr,
                float fraction = .5f) const {
        // Bind everything on the first draw of each encoder. Adjacent world
        // meshes often share all fixed state, samplers and vertex storage.
        if (!prior || pipeline != prior->pipeline)
            [enc setRenderPipelineState:pipeline];
        if (!prior || depth != prior->depth)
            [enc setDepthStencilState:depth];
        if (!prior || clip != prior->clip)
            [enc setDepthClipMode:clip];
        if (!prior || cull != prior->cull)
            [enc setCullMode:cull];
        if (!prior || std::memcmp(&viewport, &prior->viewport, sizeof(viewport)))
            [enc setViewport:viewport];
        if (!prior || std::memcmp(&scissor, &prior->scissor, sizeof(scissor)))
            [enc setScissorRect:scissor];
        if (textureCount && (!prior || textureCount > prior->textureCount ||
                             std::memcmp(textures, prior->textures, textureCount * sizeof(textures[0]))))
            [enc setFragmentTextures:textures withRange:NSMakeRange(0, textureCount)];
        if (samplerCount && (!prior || samplerCount > prior->samplerCount ||
                             std::memcmp(samplers, prior->samplers, samplerCount * sizeof(samplers[0])) ||
                             std::memcmp(mins, prior->mins, samplerCount * sizeof(float)) ||
                             std::memcmp(maxs, prior->maxs, samplerCount * sizeof(float))))
            [enc setFragmentSamplerStates:samplers lodMinClamps:mins lodMaxClamps:maxs
                                withRange:NSMakeRange(0, samplerCount)];
        if ((vertexMask & 1) && (!prior || !(prior->vertexMask & 1) || prior->vertices != vertices))
            [enc setVertexBuffer:vertices offset:0 atIndex:0];
        if (gx) {
            if (vertexMask & 8)
                enhanced::skin::replay(enc, storage + skin, fraction);
            if (vertexMask & 4)
                [enc setVertexBytes:storage + bytes length:length atIndex:2];
            auto buffer = vs ? vs : uniforms;
            if (vertexMask & 2)
                [enc setVertexBuffer:buffer offset:vsOffset atIndex:1];
            if (fragmentMask & 2)
                [enc setFragmentBuffer:buffer offset:vsOffset atIndex:1];
            if (fragmentMask & 1)
                [enc setFragmentBuffer:ps offset:psOffset atIndex:0];
        } else {
            if (vertexMask & 2)
                [enc setVertexBytes:storage + bytes length:length atIndex:1];
            if (fragmentMask & 1)
                [enc setFragmentBytes:storage + bytes length:length atIndex:0];
        }
        if (indices)
            [enc drawIndexedPrimitives:prim indexCount:count indexType:MTLIndexTypeUInt16
                           indexBuffer:indices indexBufferOffset:first * sizeof(uint16_t)
                         instanceCount:1 baseVertex:vertex baseInstance:0];
        else
            [enc drawPrimitives:prim vertexStart:vertex vertexCount:count];
    }
};

struct Surface {
    Texture image, source;
    bool match(id<MTLTexture> src) {
        if (!src || src.arrayLength != 1 || src.mipmapLevelCount != 1)
            return false;
        auto t = image.Get();
        if (!t || t.width != src.width || t.height != src.height ||
            t.textureType != src.textureType || t.pixelFormat != src.pixelFormat ||
            t.sampleCount != src.sampleCount)
            image = target(src.device, src.pixelFormat, src.width, src.height, src.sampleCount,
                           src.textureType);
        if (source.Get() != src)
            source = MRCRetain(src);
        return image.Get() != nil;
    }
};

// Seed private targets once at the display-copy boundary. Preserve the
// completed frame for subsequent load actions without drawing it twice.
inline bool seedHistory(id<MTLCommandBuffer> cmd, const Surface &color, const Surface &depth) {
    if (!color.image || !color.source || !depth.image || !depth.source)
        return false;
    auto blit = [cmd blitCommandEncoder];
    if (!blit)
        return false;
    [blit copyFromTexture:color.source toTexture:color.image];
    [blit copyFromTexture:depth.source toTexture:depth.image];
    [blit endEncoding];
    return true;
}

} // namespace enhanced::motion
