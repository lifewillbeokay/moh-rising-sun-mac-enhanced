// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Motion.hpp"
#include "ScreenMetal.hpp"
#include "VideoBackends/Metal/MRCHelpers.h"
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <atomic>
#include <cstdio>
#include <chrono>
#include <memory>
#include <mutex>
#include <condition_variable>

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

inline void observe(id<CAMetalDrawable> drawable, unsigned update, bool middle, bool trace,
                    double submitted = 0, unsigned epoch = 0) {
    [drawable addPresentedHandler:^(id<MTLDrawable> result) {
        rate.presented(result.presentedTime);
        if (submitted)
            lastPair.store({update, epoch, result.presentedTime - submitted}, std::memory_order_relaxed);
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

// The VI can present an earlier display copy. Associate extra views
// with the exact source texture, and expire them before its producer's
// three-slot ring can recycle them, including across restores.
struct DisplayCopies {
    struct Copy {
        Texture source;
        std::array<Texture, MaxExtra> images;
        unsigned tick = 0, epoch = 0, count = 0;
        std::uint64_t serial = 0;
    };
    std::array<Copy, 3> copies{};
    std::uint64_t next = 0;

    // A texture can be recycled for a later field. Only the publication
    // selected by the VI may supply the real image and its extra views.
    id<MTLTexture> image(std::uint64_t serial) const {
        if (serial) {
            const auto &copy = copies[(serial - 1) % copies.size()];
            if (copy.serial == serial)
                return copy.source.Get();
        }
        return nil;
    }

    template<class Fetch> std::uint64_t offer(id<MTLTexture> source, unsigned tick, unsigned epoch, Fetch fetch) {
        for (auto &copy : copies)
            if (copy.source.Get() == source)
                copy = {};
        auto &copy = copies[next++ % copies.size()];
        copy = {};
        for (unsigned i = 0; i < MaxExtra; ++i) {
            id<MTLTexture> image = fetch(i);
            if (!image)
                break;
            if (image.width != source.width || image.height != source.height ||
                image.pixelFormat != source.pixelFormat || image.device != source.device ||
                image.sampleCount != 1 || image.arrayLength != 1)
                return 0;
            if (source.textureType == image.textureType)
                copy.images[i] = MRCRetain(image);
            else
                copy.images[i] = MRCTransfer([image newTextureViewWithPixelFormat:image.pixelFormat
                    textureType:source.textureType levels:NSMakeRange(0,1) slices:NSMakeRange(0,1)]);
            if (!copy.images[i])
                return 0;
            ++copy.count;
        }
        // A camera cut or budget reduction may produce only the real frame.
        copy.source = MRCRetain(source);
        copy.epoch = epoch;
        copy.tick = tick;
        copy.serial = next;
        return copy.serial;
    }
    bool pending(unsigned tick, unsigned epoch) {
        bool found = false;
        for (auto &copy : copies) {
            if (copy.source && (tick - copy.tick > 2 || copy.epoch != epoch))
                copy = {};
            found |= copy.source && copy.count;
        }
        return found;
    }
    Copy *find(id<MTLTexture> source) {
        for (auto &copy : copies)
            if (source && copy.source.Get() == source)
                return &copy;
        return nullptr;
    }
    Copy take(id<MTLTexture> source) {
        auto *copy = find(source);
        return copy ? std::exchange(*copy, Copy{}) : Copy{};
    }
};

// Keep up to two real drawables in flight. This gives Metal one refresh
// of slack when a frame runs long. The callback retains only its queue,
// so late signals after a reset cannot affect another queue or session.
struct NativePresentation {
    struct Queue {
        std::mutex mutex;
        std::condition_variable cv;
        unsigned pending{};
        bool lost{};
        void presented(double time) {
            std::lock_guard lock(mutex);
            lost |= !(time > 0);
            --pending;
            cv.notify_one();
        }
    };
    std::shared_ptr<Queue> queue;
    unsigned cooldown{};
    static constexpr double minimum = .99 / 60;

    static bool eligible(const Session &s) {
        return s.native60Active && s.visible && s.displayHz == 60;
    }
    bool begin(bool enabled, std::chrono::milliseconds limit = std::chrono::milliseconds(26)) {
        if (!enabled) {
            *this = {};
            return false;
        }
        if (cooldown) {
            --cooldown;
            return false;
        }
        // Allow a short catch-up during startup. A locked or disconnected
        // screen may send zero or no timestamp. Never wait indefinitely.
        if (auto q = queue) {
            std::unique_lock lock(q->mutex);
            if (!q->cv.wait_for(lock, limit, [&] { return q->pending < 2 || q->lost; }) || q->lost) {
                queue.reset();
                cooldown = 60;
                return false;
            }
        }
        return true;
    }
    auto submit() {
        if (!queue)
            queue = std::make_shared<Queue>();
        std::lock_guard lock(queue->mutex);
        ++queue->pending;
        return queue;
    }
};

// Only a complete set of direct views at the screen's refresh rate can
// use the preceding displayed frame as its clock. Keep absolute deadlines
// for partial sets, other refresh rates and the reference renderer.
struct DisplayViews {
    unsigned count = 0;
    int directHz = 0;
    double minimumDuration(unsigned available) const {
        const bool drift = count == 2 && directHz == 60;
        if (!count || count > MaxExtra || count != available || (!drift && directHz != int(count + 1) * 30))
            return 0;
        // Leave 1% margin for fractional refresh and timestamp rounding.
        return 0.99 / directHz;
    }
};

// On a transition to fewer views the next absolute deadline can precede
// the last queued real drawable. Keep the previous relative spacing through
// that one handoff, so the compositor cannot replace the pending frame.
struct DisplayPacing {
    int previous = 0;
    double interval(DisplayViews batch, unsigned available) {
        const auto minimum = batch.minimumDuration(available);
        const int prior = std::exchange(previous, minimum ? batch.directHz : 0);
        if (!minimum && prior && prior == batch.directHz && !available)
            return 0.99 / prior;
        return minimum;
    }
};

struct Display {
    Screen screen;
    bool composed = false, screenFailed = false;
    DisplayCopies direct;
    MRCOwned<id<MTLRenderPipelineState>> pipeline;
    dispatch_queue_t worker = nullptr;
    Slot slots[3];
    Slot *writing = nullptr;
    unsigned cursor = 0;
    Cadence cadence;
    DisplayPacing pacing;
    ViewBudget budget;
    bool failed = false;
    DisplayViews views;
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
        direct.copies = {}; // do not reissue old VI serials on resize
        screen = {};
        composed = screenFailed = false;
        cadence = {};
        pacing = {};
        budget = {};
        views = {};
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

    id<MTLTexture> begin(CAMetalLayer *layer, unsigned incoming = 0) {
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
        const unsigned count = mode == Native ? std::max(incoming, budget.limit(play::session->displayHz))
                                               : unsigned(mode == Smooth);
        for (unsigned i = 0; i < MaxExtra; ++i) {
            if (i >= count)
                slot.samples[i].Reset();
            else if (!slot.samples[i])
                slot.samples[i] = target(layer.device, format, size.width, size.height);
        }
        views = {};
        composed = false;
        writing = &slot;
        return slot.real;
    }

    // Preserve the same VI source selection during a restore or a late frame.
    // Only take ownership if the whole set fits the current display slot.
    bool canCompose(id<MTLTexture> source, ScreenRect src, ScreenRect dst) {
        if (!writing || screenFailed || composed || !directScreen(requested()))
            return false;
        direct.pending(play::session->logical, play::session->motionEpoch);
        auto *copy = direct.find(source);
        if (!copy || (requested() == Independent && copy->count) ||
            (requested() == Smooth && copy->count > 1) ||
            !Screen::supports(source, writing->real, src, dst))
            return false;
        for (unsigned i = 0; i < copy->count; ++i)
            if (!Screen::supports(copy->images[i], writing->samples[i], src, dst))
                return false;
        if (!screen.pipeline)
            screenFailed = !screen.prepare(source.device, writing->real.Get().pixelFormat);
        return !screenFailed;
    }

    bool compose(id<MTLCommandBuffer> cmd, const DisplayCopies::Copy &copy,
                 ScreenRect src, ScreenRect dst, bool check, const ScreenOverlay &overlay = {}) {
        const unsigned tick = play::session->logical;
        const auto count = copy.count;
        // The test pass must have used this exact set of extra images.
        const bool compare = check && views.count == count;
        views = {};
        for (unsigned i = 0; i <= count; ++i) {
            auto image = i ? copy.images[i-1].Get() : copy.source.Get();
            auto dest = i ? writing->samples[i-1].Get() : writing->real.Get();
            auto before = compare ? ScreenCheck::read(cmd, dest) : ScreenCheck::Buffer{};
            if (!screen.encode(cmd, image, dest, src, dst, overlay)) {
                if (!i)
                    return false;
                // A valid real frame is always preferable to a partial set.
                composed = true;
                return true;
            }
            if (compare)
                ScreenCheck::compare(cmd, dest, std::move(before), tick, i);
        }
        composed = true;
        views = {count, play::session->displayHz.load()};
        if (play::session->profiling) {
            std::fprintf(stderr, "[eagl-compose] update=%u source=%u views=%u ui=%u checked=%u width=%lu height=%lu serial=%llu\n",
                         tick, copy.tick, count, overlay.indexCount, unsigned(check),
                         (unsigned long)writing->real.Get().width,
                         (unsigned long)writing->real.Get().height, (unsigned long long)copy.serial);
            if (count && !check)
                std::fprintf(stderr, "[eagl-screen] update=%u source=%u views=%u\n",
                             tick, copy.tick, count);
        }
        return true;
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
                double targetTime, double minimum, unsigned tick, bool midpoint, bool trace,
                double submitted = 0, unsigned epoch = 0) {
        @autoreleasepool {
            id<CAMetalDrawable> drawable = [layer nextDrawable];
            id<MTLTexture> dest = drawable.texture;
            if (!dest || dest.width != src.width || dest.height != src.height ||
                dest.pixelFormat != src.pixelFormat)
                return;
            auto cmd = [queue commandBuffer];
            encode(cmd, src, dest);
            observe(drawable, tick, midpoint, trace, submitted, epoch);
            if (minimum)
                [cmd presentDrawable:drawable afterMinimumDuration:minimum];
            else
                [cmd presentDrawable:drawable atTime:targetTime];
            [cmd commit];
        }
    }

    void submit(id<MTLCommandQueue> queue, CAMetalLayer *layer) {
        auto slot = writing;
        writing = nullptr;
        const auto batch = views;
        const unsigned epoch = play::session->motionEpoch;
        const unsigned tick = play::session->logical;
        const bool trace = play::session->profiling;
        const double now = CACurrentMediaTime();
        slot->busy = true;
        dispatch_async(worker, ^{
            // Late workers discard the optional view before delaying a real one.
            const double start = CACurrentMediaTime();
            const unsigned extra = start - now < Cadence::step ? batch.count : 0;
            double minimum = pacing.interval(batch, extra);
            const double when = cadence.next(start, extra);
            if (trace && batch.directHz)
                std::fprintf(stderr, "[eagl-dispatch] update=%u enqueue=%llu start=%llu\n",
                             tick, (unsigned long long)(now * 1e6), (unsigned long long)(start * 1e6));
            for (unsigned i = 0; i < extra; ++i) {
                const double deadline = when - (extra - i) * Cadence::spacing(extra);
                if (deadline + Cadence::spacing(extra) > CACurrentMediaTime()) {
                    render(queue, layer, slot->samples[i], deadline, minimum, tick, true, trace);
                } else {
                    minimum = 0;
                    pacing = {};
                }
            }
            render(queue, layer, slot->real, when, minimum, tick, false, trace,
                   minimum && extra == 1 && batch.directHz == 60 ? now : 0, epoch);
            slot->readSubmitted();
        });
    }
};
inline Display display;
} // namespace enhanced::motion
