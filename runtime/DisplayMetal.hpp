// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Motion.hpp"
#include "VideoBackends/Metal/MRCHelpers.h"
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <atomic>
#include <cstdio>

namespace enhanced::motion {
using Texture = MRCOwned<id<MTLTexture>>;

// The drawables belong to the display worker. A producer slot becomes writable
// only AFTER the worker commits its read on the same ordered Metal queue.
// Neither the worker nor a Metal callback dereferences a Session or guest RAM.
struct Slot {
    Texture real;
    std::array<Texture, MaxExtra> samples;
    std::atomic<bool> busy{false};

    // Only the single producer can claim this slot again. Completion here
    // means the worker has committed the last read on our ordered queue.
    void waitForRead() const { busy.wait(true, std::memory_order_acquire); }
    void readSubmitted() {
        busy.store(false, std::memory_order_release);
        busy.notify_one();
    }
};
struct Rate {
    std::atomic<double> last{0};
    std::atomic<int> count{0};
    void presented(double now) {
        if (now <= 0)
            return;
        double start = last.load();
        ++count;
        if (now - start >= 0.5 && last.compare_exchange_strong(start, now)) {
            const int n = count.exchange(0);
            if (start && now - start < 1.5)
                shownTenths = int(std::round(n * 10 / (now - start)));
            else
                shownTenths = 0;
        }
    }
};
inline Rate rate;

inline void observe(id<CAMetalDrawable> drawable, unsigned update, bool middle, bool trace) {
    [drawable addPresentedHandler:^(id<MTLDrawable> result) {
        rate.presented(result.presentedTime);
        if (trace)
            std::fprintf(stderr, "[shown] update=%u middle=%d us=%lld\n", update, middle,
                         (long long)(result.presentedTime * 1e6));
    }];
}

inline Texture target(id<MTLDevice> device, MTLPixelFormat format, NSUInteger width, NSUInteger height,
                      NSUInteger samples = 1, MTLTextureType type = MTLTextureType2D) {
    auto d = MRCTransfer([MTLTextureDescriptor new]);
    d.Get().textureType = type;
    d.Get().pixelFormat = format;
    d.Get().width = width;
    d.Get().height = height;
    d.Get().sampleCount = samples;
    d.Get().storageMode = MTLStorageModePrivate;
    d.Get().usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    return MRCTransfer([device newTextureWithDescriptor:d]);
}

struct Display {
    MRCOwned<id<MTLRenderPipelineState>> pipeline;
    dispatch_queue_t worker = nullptr;
    Slot slots[3];
    Slot *writing = nullptr;
    unsigned cursor = 0;
    Cadence cadence;
    ViewBudget budget;
    bool failed = false;
    unsigned views = 0;
    unsigned cooldown = 0;
    std::atomic<unsigned> waiting{0};

    void submitted(id<MTLCommandBuffer> frame) {
        // If the previous producer is still on the GPU one update later,
        // give the real game frame priority before a queue builds up.
        auto queued = waiting.fetch_add(1);
        [frame addCompletedHandler:^(id<MTLCommandBuffer>) { --waiting; }];
        // Wait for a short run of clear frames after queue pressure. Retrying
        // every other frame can alternate expensive warmups and discarded pairs.
        unsigned pause = queued ? 6 : 0;
        if (requested() == Native)
            pause = budget.feedback(play::session->displayHz, queued != 0);
        else
            budget = {};
        if (pause)
            cooldown = pause;
        else if (cooldown)
            --cooldown;
    }
    MTLPixelFormat format = MTLPixelFormatInvalid;

    void drain() {
        if (worker) {
            dispatch_sync(worker, ^{});
            dispatch_release(worker);
            worker = nullptr;
        }
        for (auto &slot : slots) {
            slot.real.Reset();
            slot.samples = {};
            slot.busy = false;
        }
        cooldown = 0;
        cadence = {};
        budget = {};
        views = 0;
        writing = nullptr;
        pipeline.Reset();
        shownTenths = 0;
    }

    void prepare(id<MTLDevice> device, MTLPixelFormat pixelFormat) {
        // A fullscreen triangle covers the drawable exactly, including black
        // bars and the original UI. No additional resampling or color matrix.
        static constexpr auto source = R"metal(
#include <metal_stdlib>
using namespace metal;
vertex float4 displayVertex(uint i [[vertex_id]]) {
    return float4(i == 1 ? 3.f : -1.f, i == 2 ? 3.f : -1.f, 0, 1);
}
fragment float4 displayPixel(float4 p [[position]], texture2d<float, access::read> image [[texture(0)]]) {
    return image.read(uint2(p.xy));
}
)metal";
        NSError *error = nil;
        auto lib = MRCTransfer([device newLibraryWithSource:[NSString stringWithUTF8String:source]
                                                    options:nil error:&error]);
        auto vs = MRCTransfer([lib newFunctionWithName:@"displayVertex"]);
        auto fs = MRCTransfer([lib newFunctionWithName:@"displayPixel"]);
        if (vs && fs) {
            auto desc = MRCTransfer([MTLRenderPipelineDescriptor new]);
            desc.Get().vertexFunction = vs;
            desc.Get().fragmentFunction = fs;
            desc.Get().colorAttachments[0].pixelFormat = pixelFormat;
            pipeline = MRCTransfer([device newRenderPipelineStateWithDescriptor:desc error:&error]);
        }
        if (!pipeline) {
            failed = true;
            NSLog(@"Independent display unavailable. %@", error);
            return;
        }
        format = pixelFormat;
        worker = dispatch_queue_create("enhanced.display",
            dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
    }

    id<MTLTexture> begin(CAMetalLayer *layer) {
        const int mode = requested();
        if (!mode || !layer || failed) {
            if (worker)
                drain();
            return nil;
        }
        if (worker && format != layer.pixelFormat)
            drain();
        if (!worker)
            prepare(layer.device, layer.pixelFormat);
        if (!worker)
            return nil;
        auto &slot = slots[cursor++ % 3];
        if (slot.busy) {
            cooldown = 4;
            // Draining newer frames as well can block the game for three
            // drawable intervals when Metal is already behind.
            if (mode == Native)
                slot.waitForRead();
            else
                dispatch_sync(worker, ^{});
        }
        const CGSize size = layer.drawableSize;
        if (!size.width || !size.height)
            return nil;
        if (!slot.real || slot.real.Get().width != size.width || slot.real.Get().height != size.height) {
            slot.real = target(layer.device, format, size.width, size.height);
            slot.samples = {};
        }
        if (!slot.real)
            return nil;
        const unsigned count = mode == Native ? budget.limit(play::session->displayHz)
                                               : unsigned(mode == Smooth);
        for (unsigned i = 0; i < MaxExtra; ++i) {
            if (i >= count)
                slot.samples[i].Reset();
            else if (!slot.samples[i])
                slot.samples[i] = target(layer.device, format, size.width, size.height);
        }
        views = 0;
        writing = &slot;
        return slot.real;
    }

    void encode(id<MTLCommandBuffer> cmd, id<MTLTexture> src, id<MTLTexture> dest) {
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = dest;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        auto enc = [cmd renderCommandEncoderWithDescriptor:pass];
        [enc setRenderPipelineState:pipeline];
        [enc setFragmentTexture:src atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }

    void render(id<MTLCommandQueue> queue, CAMetalLayer *layer, id<MTLTexture> src,
                double targetTime, unsigned tick, bool midpoint, bool trace) {
        @autoreleasepool {
            id<CAMetalDrawable> drawable = [layer nextDrawable];
            id<MTLTexture> dest = drawable.texture;
            if (!dest || dest.width != src.width || dest.height != src.height ||
                dest.pixelFormat != src.pixelFormat)
                return;
            auto cmd = [queue commandBuffer];
            encode(cmd, src, dest);
            observe(drawable, tick, midpoint, trace);
            [cmd presentDrawable:drawable atTime:targetTime];
            [cmd commit];
        }
    }

    void submit(id<MTLCommandQueue> queue, CAMetalLayer *layer) {
        auto slot = writing;
        writing = nullptr;
        const unsigned count = views;
        const unsigned tick = play::session->logical;
        const bool trace = play::session->profiling;
        const double now = CACurrentMediaTime();
        slot->busy = true;
        dispatch_async(worker, ^{
            // Late workers discard the optional view before delaying a real one.
            const double start = CACurrentMediaTime();
            const unsigned extra = start - now < Cadence::step ? count : 0;
            const double when = cadence.next(start, extra);
            for (unsigned i = 0; i < extra; ++i) {
                const double deadline = when - (extra - i) * Cadence::spacing(extra);
                if (deadline + Cadence::spacing(extra) > CACurrentMediaTime())
                    render(queue, layer, slot->samples[i], deadline, tick, true, trace);
            }
            render(queue, layer, slot->real, when, tick, false, trace);
            slot->readSubmitted();
        });
    }
};
inline Display display;
} // namespace enhanced::motion
