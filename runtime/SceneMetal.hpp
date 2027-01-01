// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "NativeSceneMetal.hpp"
#include "RenderLayout.hpp"
#include "Core/System.h"
#include "Core/HW/Memmap.h"
#include "VideoCommon/GeometryShaderManager.h"
#include "VideoBackends/Metal/MTLPipeline.h"
#include "VideoCommon/ConstantManager.h"
#include "VideoCommon/NativeVertexFormat.h"
#include <bit>
#include <utility>

namespace enhanced::motion {
struct Scene {
    struct alignas(256) Constants { VertexShaderConstants vs; };
    History history;
    std::vector<Constants> constants;
    std::vector<Draw> draws;
    std::vector<unsigned char> bytes;
    struct Targets {
        Surface color, depth, resolved, xfb;
    };
    std::array<Targets, MaxExtra> targets;
    std::vector<NativePass::Transform> moves;
    unsigned samples = 1;
    bool native = false;
    MRCOwned<MTLRenderPassDescriptor *> descriptor;
    DisplayCopies::Copy direct;
    enum Pass { None, Scene3D, Copy, Screen, DirectScreen } pass = None;
    unsigned epoch = 0, vo = 0, po = 0;
    enum class Input { None, Resolve, Image } input = Input::None;
    enum class Seed { Missing, Waiting, Ready } seed = Seed::Missing;

    void reset() {
        history.reset();
        moves.clear();
        draws.clear();
        bytes.clear();
        constants.clear();
        descriptor.Reset();
        pass = None;
        seed = Seed::Missing;
        targets = {};
    }
    void begin(MTLRenderPassDescriptor *src, bool efb) {
        pass = None;
        direct = {};
        auto &[color, depth, resolved, xfb] = targets.front();
        const int mode = requested();
        if (mode < Smooth) {
            if (color.image)
                reset();
            return;
        }
        const auto generation = play::session->motionEpoch.load();
        auto texture = src.colorAttachments[0].texture;
        const bool screen = directScreen(mode) && display.writing && !efb &&
            display.writing->real.Get() == texture;
        const bool offered = screen && display.direct.pending(play::session->logical, generation);
        if (!offered && display.cooldown) {
            if (seed != Seed::Missing || history.last || history.attempted)
                history.reset();
            seed = Seed::Missing;
            return;
        }
        const unsigned count = mode == Native ? display.budget.limit(play::session->displayHz) : 1;
        if (epoch != generation || native != (mode == Native) || samples != count) {
            reset();
            epoch = generation;
            samples = count;
            native = mode == Native;
        }
        if (!texture || src.colorAttachments[1].texture || src.colorAttachments[0].resolveTexture)
            return;
        if (!efb && (src.depthAttachment.texture || src.stencilAttachment.texture))
            return;
        if (efb) {
            if (color.source != texture || depth.source != src.depthAttachment.texture)
                reset();
            for (unsigned i = 0; i < samples; ++i) {
                auto &t = targets[i];
                if (!t.color.match(texture) || !t.depth.match(src.depthAttachment.texture)) {
                    reset();
                    return;
                }
            }
            pass = Scene3D;
        } else if (copyingDisplay && color.image) {
            pass = Copy;
        } else if (offered && display.writing->samples[0]) {
            pass = DirectScreen;
        } else if (display.writing && display.writing->real.Get() == texture &&
                   display.writing->samples[0] && seed == Seed::Ready && play::session->logical - history.last <= 1) {
            for (unsigned i = 1; i < samples; ++i)
                if (!display.writing->samples[i])
                    return;
            pass = Screen;
        } else {
            return;
        }
        input = Input::None;
        draws.clear();
        bytes.clear();
        constants.clear();
        moves.clear();
        descriptor = MRCTransfer((MTLRenderPassDescriptor *)[src copy]);
        descriptor.Get().visibilityResultBuffer = nil;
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
            const auto view = [&](unsigned row, unsigned column) {
                return memory.number(layout::render::GlobalView + layout::render::viewCell(row, column));
            };
            if (!camera.seen) {
                Pose basis;
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 4; ++j)
                        basis[i][j] = view(i, j);
                camera.observe(basis);
            }
            world = camera.seen && view(0, 0) == camera.current[0][0] && view(0, 3) == camera.current[0][3];
        }
        uint64_t key = reinterpret_cast<uintptr_t>(d.pipeline) ^
            (reinterpret_cast<uintptr_t>(d.textureCount ? d.textures[0] : nil) * 257ull);
        key ^= (uint64_t(v.components) << 32) ^ std::bit_cast<uint32_t>(v.projection[0][0]);
        if (!slots)
            key ^= d.count * 0x9e3779b9u;
        VertexShaderConstants next = v;
        bool any = false;
        for (unsigned i = 0; i < std::max(1u, slots); ++i) {
            const auto *src = slots ? v.transformmatrices.data() + 3*i : v.posnormalmatrix.data();
            auto *dst = slots ? next.transformmatrices.data() + 3*i : next.posnormalmatrix.data();
            if (!history.interpolate(key, src, dst, world && std::abs(src[2][3]) > .1f,
                                     native ? 0.f : .5f))
                continue;
            any = true;
            if (native) {
                const auto offset = sizeof(Constants) * constants.size() +
                                    (reinterpret_cast<uintptr_t>(dst) - reinterpret_cast<uintptr_t>(&next));
                moves.push_back({offset, {dst[0], dst[1], dst[2]}, {src[0], src[1], src[2]}});
            }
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
            seed = Seed::Missing;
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
                auto &[color, depth, resolved, xfb] = targets.front();
                const bool source = tex == color.source && tex.sampleCount;
                const bool resolve = source && tex.sampleCount > 1;
                auto &dest = resolve ? resolved : xfb;
                auto attachment = descriptor.Get().colorAttachments[0];
                if ((!source && tex != resolved.source) || !dest.match(attachment.texture)) {
                    pass = None;
                    if (seed == Seed::Ready)
                        seed = Seed::Waiting;
                    return;
                }
                attachment.texture = dest.image;
                tex = source ? color.image.Get() : resolved.image.Get();
                input = resolve ? Input::Resolve : Input::Image;
            } else if (i == 0 && pass == DirectScreen) {
                if (!direct.source)
                    direct = display.direct.take(tex);
                // Another pending VI image can have views when this one has none.
                if (direct.count && tex == direct.source.Get()) {
                    tex = direct.images[0];
                    input = Input::Image;
                }
            } else if (i == 0 && pass == Screen && tex == targets.front().xfb.source) {
                tex = targets.front().xfb.image;
                input = Input::Image;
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
            if (d.vertexMask & 8)
                d.skin = enhanced::skin::record(bytes);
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
            if (pass == Scene3D && indexed && !((d.vertexMask & 8) && skin::interpolated()))
                tween(d, v, slots);
        } else if (state.utility_uniform_size && (d.vertexMask & 2 || d.fragmentMask & 1)) {
            d.bytes = bytes.size();
            d.length = state.utility_uniform_size;
            auto *start = state.utility_uniform.get();
            bytes.insert(bytes.end(), start, start + d.length);
        }
    }

    // All paths bind the same per-view resources. Only native multi-view
    // replay owns an asynchronous packet. Synchronous passes reuse these vectors.
    bool publish(id<MTLCommandBuffer> cmd, Pass kind, MRCOwned<MTLRenderPassDescriptor *> desc) {
        NativePass packet;
        const bool fromDirect = kind == DirectScreen;
        const bool queued = native && !fromDirect;
        packet.count = fromDirect ? direct.count : samples;
        if (queued && kind == Scene3D && play::session->profiling)
            packet.update = play::session->logical;
        const auto &first = targets.front();
        packet.views[0].pass = std::move(desc);
        for (unsigned i = 0; i < packet.count; ++i) {
            auto &t = targets[i];
            auto &view = packet.views[i];
            if (i)
                view.pass = MRCTransfer((MTLRenderPassDescriptor *)[packet.views[0].pass.Get() copy]);
            auto target = view.pass.Get();
            if (kind == Scene3D) {
                target.colorAttachments[0].texture = t.color.image;
                target.depthAttachment.texture = t.depth.image;
                if (target.stencilAttachment.texture)
                    target.stencilAttachment.texture = t.depth.image;
            } else if (kind == Copy) {
                const bool resolve = input == Input::Resolve;
                auto &dest = resolve ? t.resolved : t.xfb;
                if (i && !dest.match(resolve ? first.resolved.source.Get() : first.xfb.source.Get()))
                    return false;
                target.colorAttachments[0].texture = dest.image;
                view.input = !resolve && first.color.source.Get().sampleCount > 1 ? t.resolved.image : t.color.image;
            } else {
                if (!display.writing->samples[i])
                    return false;
                target.colorAttachments[0].texture = display.writing->samples[i];
                view.input = fromDirect ? direct.images[i] : t.xfb.image;
            }
            if (kind != Scene3D && !view.input)
                return false;
        }
        packet.transforms.swap(moves);
        if (!fromDirect && !packet.allocate(cmd.device, constants.data(), sizeof(Constants) * constants.size()))
            return false;
        packet.draws.swap(draws);
        packet.bytes.swap(bytes);
        if (queued) {
            sceneQueue.pending.push_back(std::move(packet));
        } else {
            packet.encode(cmd, false);
            packet.draws.swap(draws);
            packet.bytes.swap(bytes);
        }
        return true;
    }

    void finish(id<MTLCommandBuffer> cmd) {
        if (!pass)
            return;
        const auto kind = std::exchange(pass, None);
        auto desc = std::move(descriptor);
        if (kind == DirectScreen) {
            // DirectScreen is the reference fallback for nonstandard output.
            seed = Seed::Missing;
            if (input != Input::Image || !direct.count || direct.count > samples ||
                !publish(cmd, kind, std::move(desc)))
                return;
            display.views = {direct.count, play::session->displayHz.load()};
            if (play::session->profiling)
                std::fprintf(stderr, "[eagl-screen] update=%u source=%u views=%u\n",
                             play::session->logical.load(), direct.tick, direct.count);
            return;
        }
        if (kind != Scene3D && input == Input::None)
            return;
        // A warmup cannot produce a visible pair. Keep collecting poses,
        // but defer GPU work until we can seed both attachments in one blit.
        if (kind == Copy && input == Input::Image) {
            const unsigned tick = play::session->logical;
            const bool ready = seed != Seed::Missing && history.continuous(tick);
            if (play::session->profiling)
                std::fprintf(stderr, "[motion] update=%u accepted=%u poses=%u changed=%u pair=%d\n",
                             tick, history.accepted, history.attempted, history.changed, ready);
            history.advance(tick);
            if (seed == Seed::Missing) {
                sceneQueue.barrier(cmd);
                for (unsigned i = 0; i < samples; ++i)
                    if (!seedHistory(cmd, targets[i].color, targets[i].depth))
                        return;
            }
            seed = ready ? Seed::Ready : Seed::Waiting;
            if (!ready)
                return;
        }
        if (seed == Seed::Missing)
            return;
        if (kind == Screen) {
            display.views = {seed == Seed::Ready ? samples : 0};
            seed = Seed::Waiting;
        }
        if (!publish(cmd, kind, std::move(desc))) {
            seed = Seed::Missing;
            if (native)
                display.views = {};
        }
    }
};
inline Scene scene;
} // namespace enhanced::motion
