// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ReplayMetal.hpp"
#include "Core/System.h"
#include "Core/HW/Memmap.h"
#include "VideoCommon/GeometryShaderManager.h"
#include "VideoBackends/Metal/MTLPipeline.h"
#include "VideoCommon/ConstantManager.h"
#include "VideoCommon/NativeVertexFormat.h"
#include <bit>

namespace enhanced::motion {
struct Scene {
    struct alignas(256) Constants { VertexShaderConstants vs; };
    History history;
    std::vector<Constants> constants;
    std::vector<Draw> draws;
    std::vector<unsigned char> bytes;
    Surface color, depth, resolved, xfb;
    MRCOwned<MTLRenderPassDescriptor *> descriptor;
    enum Pass { None, Scene3D, Copy, Screen } pass = None;
    unsigned epoch = 0, vo = 0, po = 0;
    bool valid = false, ready = false, consumed = false, redirected = false;

    void reset() {
        history.reset();
        descriptor.Reset();
        pass = None;
        valid = ready = false;
        color = depth = resolved = xfb = {};
    }
    void begin(MTLRenderPassDescriptor *src, bool efb) {
        pass = None;
        if (requested() != Smooth) {
            if (color.image)
                reset();
            return;
        }
        if (display.cooldown) {
            if (valid || history.last || history.attempted)
                history.reset();
            valid = ready = false;
            return;
        }
        const auto generation = play::session->motionEpoch.load();
        if (epoch != generation) {
            reset();
            epoch = generation;
        }
        auto texture = src.colorAttachments[0].texture;
        if (!texture || src.colorAttachments[1].texture || src.colorAttachments[0].resolveTexture)
            return;
        if (!efb && (src.depthAttachment.texture || src.stencilAttachment.texture))
            return;
        if (efb) {
            if (color.source != texture || depth.source != src.depthAttachment.texture)
                reset();
            if (!color.match(texture) || !depth.match(src.depthAttachment.texture))
                return;
            pass = Scene3D;
        } else if (copyingDisplay && color.image) {
            pass = Copy;
        } else if (display.writing && display.writing->real.Get() == texture &&
                   display.writing->middle && ready) {
            pass = Screen;
        } else {
            return;
        }
        consumed = redirected = false;
        draws.clear();
        bytes.clear();
        constants.clear();
        descriptor = MRCTransfer((MTLRenderPassDescriptor *)[src copy]);
        auto desc = descriptor.Get();
        desc.visibilityResultBuffer = nil;
        if (pass == Scene3D) {
            desc.colorAttachments[0].texture = color.image;
            desc.depthAttachment.texture = depth.image;
            if (desc.stencilAttachment.texture)
                desc.stencilAttachment.texture = depth.image;
        } else if (pass == Screen) {
            desc.colorAttachments[0].texture = display.writing->middle;
        }
    }

    // Match by pipeline, material, primitive size, vertex format and lens.
    // Repeated props are disambiguated by distance to the previous transform.
    // The current color, lights, effects and orthographic UI are drawn intact.
    void tween(Draw &d, const VertexShaderConstants &v, unsigned slots) {
        if (v.projection[3][2] != -1.f || (v.components & VB_HAS_POSMTXIDX && !slots))
            return;
        // gGlobalViewMatrix is a row-vector EAGL matrix. Only use it for
        // world draws that were issued through that view. First-person arms
        // and the sky have their own relative origins.
        bool world = false;
        auto &camera = history.camera;
        if (auto *ram = Core::System::GetInstance().GetMemory().GetRAM()) {
            play::Memory memory{ram};
            constexpr uint32_t view = 0x803ff1f4;
            if (!camera.seen) {
                Pose basis;
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 4; ++j)
                        basis[i][j] = memory.number(view + 4 * (j * 4 + i));
                camera.observe(basis);
            }
            world = camera.seen && memory.number(view) == camera.current[0][0] &&
                    memory.number(view + 48) == camera.current[0][3];
        }
        uint64_t key = reinterpret_cast<uintptr_t>(d.pipeline) ^
            (reinterpret_cast<uintptr_t>(d.textureCount ? d.textures[0] : nil) * 257ull);
        key ^= (uint64_t(v.components) << 32) ^ std::bit_cast<uint32_t>(v.projection[0][0]);
        if (!slots)
            key ^= d.count * 0x9e3779b9u;
        VertexShaderConstants next = v;
        bool any = false;
        if (!slots) {
            any = history.interpolate(key, v.posnormalmatrix.data(), next.posnormalmatrix.data(),
                world && std::abs(v.posnormalmatrix[2][3]) > 0.1f);
        } else {
            for (unsigned i = 0; i < slots; ++i)
                any |= history.interpolate(key, v.transformmatrices.data() + 3 * i,
                                           next.transformmatrices.data() + 3 * i,
                                           world && std::abs(v.transformmatrices[3*i+2][3]) > .1f);
        }
        if (any) {
            d.vs = nil;
            d.vsOffset = sizeof(Constants) * constants.size();
            constants.push_back({next});
        }
    }

    template <class Current, class State>
    void record(const Current &cur, const State &state, const VertexShaderConstants &v,
                unsigned vertex, unsigned first, unsigned count, bool indexed, unsigned slots) {
        if (!pass)
            return;
        auto *pipe = state.render_pipeline;
        const bool gx = pipe->Usage() != AbstractPipelineUsage::Utility;
        if ((!gx && pipe->UsesVertexBuffer(2)) || pipe->UsesFragmentBuffer(2) ||
            pipe->GetTextures() > 255 || pipe->GetSamplers() > 255 || slots > 10 ||
            draws.size() >= 8192 || (!gx && state.utility_uniform_size > 4096)) {
            if (play::session->profiling)
                std::fprintf(stderr, "[reject] pass=%u v=%u f=%u tex=%u samp=%u\n", unsigned(pass),
                             pipe->GetVertexBuffers(), pipe->GetFragmentBuffers(), pipe->GetTextures(), pipe->GetSamplers());
            valid = ready = false;
            pass = None;
            return;
        }
        auto &d = draws.emplace_back();
        d.pipeline = cur.pipeline;
        d.depth = Metal::g_object_cache->GetDepthStencil(cur.depth_stencil);
        d.cull = cur.cull_mode;
        d.clip = cur.depth_clip_mode;
        auto &vp = cur.viewport;
        d.viewport = {vp.x, vp.y, vp.width, vp.height, vp.near_depth, vp.far_depth};
        auto &r = cur.scissor_rect;
        d.scissor = {NSUInteger(r.left), NSUInteger(r.top), NSUInteger(r.right - r.left),
                     NSUInteger(r.bottom - r.top)};
        d.textureCount = std::bit_width(pipe->GetTextures());
        d.samplerCount = std::bit_width(pipe->GetSamplers());
        for (unsigned i = 0; i < d.samplerCount; ++i) {
            if (!(pipe->GetSamplers() & (1u << i)))
                continue;
            d.samplers[i] = state.samplers[i];
            d.mins[i] = state.sampler_min_lod[i];
            d.maxs[i] = state.sampler_max_lod[i];
        }
        for (unsigned i = 0; i < d.textureCount; ++i) {
            if (!(pipe->GetTextures() & (1u << i)))
                continue;
            auto tex = state.textures[i];
            if (i == 0 && pass == Copy) {
                // Follow the actual EFB -> optional MSAA resolve -> display
                // copy chain. Half-size feedback effects keep the real texture.
                bool resolve = tex == color.source && tex.sampleCount > 1;
                bool direct = tex == color.source && tex.sampleCount == 1;
                if (!resolve && !direct && tex != resolved.source) {
                    pass = None;
                    ready = false;
                    return;
                }
                auto &dest = resolve ? resolved : xfb;
                if (!dest.match(descriptor.Get().colorAttachments[0].texture)) {
                    pass = None;
                    ready = false;
                    return;
                }
                descriptor.Get().colorAttachments[0].texture = dest.image;
                redirected = true;
                tex = (resolve || direct) ? color.image.Get() : resolved.image.Get();
                consumed = !resolve;
            } else if (i == 0 && pass == Screen && tex == xfb.source) {
                tex = xfb.image;
                consumed = true;
            }
            d.textures[i] = tex;
        }
        d.vertexMask = pipe->GetVertexBuffers();
        d.fragmentMask = pipe->GetFragmentBuffers();
        d.vertices = state.vertices;
        d.indices = indexed ? state.indices : nil;
        d.prim = pipe->Prim();
        d.count = count;
        d.first = first;
        d.vertex = vertex;
        d.gx = gx;
        if (gx) {
            if (d.vertexMask & 4) {
                auto &g = Core::System::GetInstance().GetGeometryShaderManager().constants;
                d.bytes = bytes.size();
                d.length = sizeof(g);
                auto *start = reinterpret_cast<const unsigned char *>(&g);
                bytes.insert(bytes.end(), start, start + d.length);
            }
            d.vs = cur.vertex_buffers[1];
            d.ps = cur.fragment_buffers[0];
            d.vsOffset = vo;
            d.psOffset = po;
            if (pass == Scene3D && indexed)
                tween(d, v, slots);
        } else if (state.utility_uniform_size && (d.vertexMask & 2 || d.fragmentMask & 1)) {
            d.bytes = bytes.size();
            d.length = state.utility_uniform_size;
            auto *start = state.utility_uniform.get();
            bytes.insert(bytes.end(), start, start + d.length);
        }
    }

    void finish(id<MTLCommandBuffer> cmd) {
        if (!pass)
            return;
        const auto kind = pass;
        pass = None;
        auto desc = std::move(descriptor);
        if (kind == Copy && !redirected)
            return;
        if (kind == Screen && !consumed)
            return;
        // A warmup cannot produce a visible pair. Keep collecting poses,
        // but defer GPU work until we can seed both attachments in one blit.
        if (!valid && !(kind == Copy && consumed))
            return;
        const unsigned tick = play::session->logical;
        if (kind == Copy && consumed) {
            ready = valid && history.continuous(tick);
            if (play::session->profiling)
                std::fprintf(stderr, "[motion] update=%u accepted=%u poses=%u changed=%u pair=%d\n",
                             tick, history.accepted, history.attempted, history.changed, ready);
            history.advance(tick);
            valid = valid || seedHistory(cmd, color, depth);
            // A rejected pair has no screen pass to consume a display copy.
            if (!ready)
                return;
        }
        if (kind == Screen) {
            display.pair = ready;
            ready = false;
        }
        MRCOwned<id<MTLBuffer>> uniforms;
        if (!constants.empty()) {
            uniforms = MRCTransfer([cmd.device newBufferWithBytes:constants.data()
                length:constants.size() * sizeof(Constants) options:MTLResourceStorageModeShared]);
            if (!uniforms) {
                valid = ready = false;
                return;
            }
        }
        auto enc = [cmd renderCommandEncoderWithDescriptor:desc];
        [enc setLabel:@"Enhanced intermediate scene"];
        const Draw *prior = nullptr;
        for (const auto &draw : draws) {
            draw.replay(enc, uniforms, bytes.data(), prior);
            prior = &draw;
        }
        [enc endEncoding];
    }
};
inline Scene scene;
} // namespace enhanced::motion
