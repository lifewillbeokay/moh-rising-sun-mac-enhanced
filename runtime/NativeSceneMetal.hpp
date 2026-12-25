// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ReplayMetal.hpp"
#include <memory>

namespace enhanced::motion {
// A packet contains one ordered pass, a pose stream and private destinations.
// All input resources are either bound on the original retained-reference
// command buffer or owned here. No CPU pointers into the game or upload rings.
struct NativePass {
    struct View {
        MRCOwned<MTLRenderPassDescriptor *> pass;
        MRCOwned<id<MTLBuffer>> uniforms;
        Texture input;
    };
    struct Transform {
        size_t offset;
        Pose from, to;
    };
    std::array<View, MaxExtra> views;
    unsigned count = 0;
    unsigned update = 0; // nonzero only for profiled 3D passes
    std::vector<Draw> draws;
    std::vector<unsigned char> bytes;
    std::vector<Transform> transforms;

    // Reserve all destination buffers before accepting a frame. An allocation
    // failure leaves the original scanout and the simulation unaffected.
    bool allocate(id<MTLDevice> device, const void *base, size_t length) {
        if (!count || count > MaxExtra || (length && !base))
            return false;
        for (auto &move : transforms)
            if (move.offset > length || length - move.offset < sizeof(Pose))
                return false;
        for (unsigned i = 0; i < count; ++i) {
            if (!views[i].pass)
                return false;
            if (length) {
                views[i].uniforms = MRCTransfer([device newBufferWithBytes:base length:length
                    options:MTLResourceStorageModeShared]);
                if (!views[i].uniforms)
                    return false;
            }
        }
        return true;
    }

    void encode(id<MTLCommandBuffer> cmd, bool async) const {
        for (unsigned i = 0; i < count; ++i) {
            const auto &view = views[i];
            const float fraction = phase(i, count);
            auto *out = static_cast<unsigned char *>(view.uniforms.Get().contents);
            for (const auto &move : transforms) {
                Pose p;
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 4; ++c)
                        p[r][c] = move.from[r][c] * (1 - fraction) + move.to[r][c] * fraction;
                std::memcpy(out + move.offset, &p, sizeof(p));
            }
            auto enc = [cmd renderCommandEncoderWithDescriptor:view.pass];
            [enc setLabel:@"Enhanced native scene"];
            const Draw *prior = nullptr;
            for (auto &draw : draws) {
                // A display-copy pass may also draw borders or an overlay.
                // Only substitute the texture that came from our own pass.
                if (view.input && draw.textureCount && draw.textures[0] == views[0].input.Get()) {
                    Draw copy = draw;
                    copy.textures[0] = view.input;
                    copy.replay(enc, view.uniforms, bytes.data(), nullptr, fraction);
                    prior = nullptr;
                } else {
                    draw.replay(enc, view.uniforms, bytes.data(), prior, fraction);
                    prior = &draw;
                }
            }
            [enc endEncoding];
        }
        if (update && !draws.empty())
            std::fprintf(stderr, "[native-scene] update=%u samples=%u draws=%zu poses=%zu worker=%d\n",
                         update, count, draws.size(), transforms.size(), async);
    }
};

// Enqueue on the original Metal queue before handing ownership to the scene
// worker. Metal preserves submission order even when a subsequent buffer is
// committed sooner. The original completion handler protects streamed inputs
// until *all* views are finished. This worker never acquires a drawable.
struct SceneQueue {
    using Batch = std::vector<NativePass>;
    Batch pending;
    dispatch_queue_t worker = nullptr;
    std::atomic<unsigned> inFlight{0};

    void barrier(id<MTLCommandBuffer> cmd) {
        for (auto &p : pending)
            p.encode(cmd, false);
        pending.clear();
    }

    // Resolve dependencies on game textures before a later pass can
    // overwrite them. Texture views can alias a different mip or slice.
    static id<MTLTexture> root(id<MTLTexture> image) {
        while (auto parent = image.parentTexture)
            image = parent;
        return image;
    }
    void beforeWrite(id<MTLCommandBuffer> cmd, MTLRenderPassDescriptor *dest) {
        if (pending.empty())
            return;
        const auto color = root(dest.colorAttachments[0].texture);
        const auto depth = root(dest.depthAttachment.texture);
        const auto resolve = root(dest.colorAttachments[0].resolveTexture);
        if (dest.colorAttachments[1].texture || dest.stencilAttachment.texture) {
            barrier(cmd);
            return;
        }
        for (auto &p : pending)
            for (auto &d : p.draws)
                for (unsigned i = 0; i < d.textureCount; ++i) {
                    auto t = root(d.textures[i]);
                    if (t && (t == color || t == depth || t == resolve)) {
                        barrier(cmd);
                        return;
                    }
                }
    }

    void commit(id<MTLCommandBuffer> cmd) {
        if (pending.empty()) {
            [cmd commit];
            return;
        }
        if (!worker)
            worker = dispatch_queue_create("enhanced.scene",
                dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
        if (!worker || inFlight >= 2) {
            barrier(cmd);
            [cmd commit];
            return;
        }
        auto packet = std::make_shared<Batch>();
        packet->swap(pending);
        ++inFlight;
        [cmd enqueue];
        dispatch_async(worker, ^{
            @autoreleasepool {
                for (auto &pass : *packet)
                    pass.encode(cmd, true);
                [cmd commit];
                --inFlight;
            }
        });
    }

    void waitForCommit() {
        if (worker && inFlight)
            dispatch_sync(worker, ^{});
    }
    void drain() {
        if (worker) {
            dispatch_sync(worker, ^{});
            dispatch_release(worker);
            worker = nullptr;
        }
    }
};
inline SceneQueue sceneQueue;
} // namespace enhanced::motion
