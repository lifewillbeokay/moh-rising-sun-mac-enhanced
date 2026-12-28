// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "DisplayMetal.hpp"
#include "Eagl.hpp"
#include "MetalTiming.hpp"
#include "VideoBackends/Metal/MTLStateTracker.h"
#include "VideoBackends/Metal/MTLTexture.h"
#include <imgui.h>

// Included once in the Metal backend. Only the producer touches these objects.
// With Smooth Motion off the producer also owns the drawable until the VI deadline.
namespace enhanced::motion {
static MRCOwned<CAMetalLayer *> surface;
static MRCOwned<id<CAMetalDrawable>> immediateDrawable;
static MRCOwned<id<MTLCommandBuffer>> immediateCommand;

static NativePresentation pacing;
static bool pacedDrawable{};

static void setSurface(CAMetalLayer *layer) {
    if (!layer || surface.Get() != layer ||
        (display.worker && display.format != layer.pixelFormat) ||
        (display.screen.pipeline && (display.screen.outputFormat != layer.pixelFormat ||
                                     display.screen.pipeline.Get().device != layer.device))) {
        pacing = {};
        pacedDrawable = false;
        immediateCommand.Reset();
        immediateDrawable.Reset();
        display.drain();
    }
    surface = MRCRetain(layer);
    if (!layer)
        return;
    // Compile on setup, before the first solo frame takes over.
    if ((eagl::directPlay() || eagl::displayTest()) && !display.screen.pipeline)
        display.screenFailed = !display.screen.prepare(layer.device, layer.pixelFormat);
}

static id<MTLTexture> nativeTexture(const AbstractTexture *image) {
    return image ? static_cast<const Metal::Texture *>(image)->GetMTLTexture() : nil;
}

std::optional<ScreenRect> screenSource(std::uint64_t serial) {
    if (!serial || !surface || display.writing || immediateDrawable ||
        !play::session || !play::session->single || !play::session->logical ||
        (!eagl::directPlay() && !eagl::displayTest()))
        return {};
    // Let the ordinary backbuffer drain an old worker once on a switch to Off.
    // Draining here would invalidate the very image selected by the VI.
    const int mode = requested();
    if (!directScreen(mode) && (mode != Direct || display.worker))
        return {};
    display.direct.pending(play::session->logical, play::session->motionEpoch);
    auto image = display.direct.image(serial);
    if (!image)
        return {};
    return ScreenRect{0, 0, int(image.width), int(image.height)};
}

static bool collectUI(ScreenOverlay &overlay, const ImDrawData *data, id<MTLTexture> dest) {
    static_assert(sizeof(ImDrawVert) == sizeof(ScreenOverlay::Vertex) &&
                  offsetof(ImDrawVert, pos) == 0 && offsetof(ImDrawVert, uv) == 8 &&
                  offsetof(ImDrawVert, col) == 16 && IM_COL32_R_SHIFT == 0 && IM_COL32_A_SHIFT == 24);
    if (!data || !data->CmdListsCount)
        return true;
    if (!data->Valid || data->DisplayPos.x || data->DisplayPos.y ||
        data->DisplaySize.x != dest.width || data->DisplaySize.y != dest.height ||
        data->FramebufferScale.x != 1 || data->FramebufferScale.y != 1 ||
        !overlay.allocate(dest.device, data->TotalVtxCount, data->TotalIdxCount))
        return false;
    for (const ImDrawList *list : data->CmdLists) {
        const unsigned base = overlay.vertexCount;
        if (!overlay.appendVertices(list->VtxBuffer.Data, list->VtxBuffer.Size))
            return false;
        const std::span<const ImDrawIdx> indices(list->IdxBuffer.Data, list->IdxBuffer.Size);
        for (const ImDrawCmd &draw : list->CmdBuffer) {
            const auto r = draw.ClipRect;
            if (draw.UserCallback || draw.GetTexID() == ImTextureID_Invalid ||
                draw.IdxOffset > indices.size() || draw.ElemCount > indices.size() - draw.IdxOffset ||
                draw.VtxOffset >= unsigned(list->VtxBuffer.Size) ||
                !(r.x >= 0 && r.y >= 0 && r.z > r.x && r.w > r.y &&
                  r.z <= dest.width && r.w <= dest.height))
                return false;
            auto image = nativeTexture(reinterpret_cast<const AbstractTexture *>(draw.GetTexID()));
            if (!overlay.append(image, {int(r.x), int(r.y), int(r.z), int(r.w)}, dest.width, dest.height,
                                base + draw.VtxOffset, indices.subspan(draw.IdxOffset, draw.ElemCount)))
                return false;
        }
    }
    return overlay.vertexCount == unsigned(data->TotalVtxCount) &&
           overlay.indexCount == unsigned(data->TotalIdxCount);
}

static bool compareScreen() {
    // The packaged layout test changes the aspect and sample count in
    // one process. Replay each combination once, including after restores.
    static const bool layoutTest = std::getenv("RISING_SUN_LAYOUT_TEST") && std::getenv("RISING_SUN_OFFSCREEN");
    if (layoutTest && play::session->testing && eagl::directPlay()) {
        static unsigned tested = 0;
        const unsigned mode = play::session->activeAspect;
        const unsigned samples = play::session->activeSamples;
        if (mode >= 4 || (samples != 1 && samples != 2 && samples != 4))
            return false;
        const unsigned bit = 1u << (4 * samples + mode);
        if (tested & bit)
            return false;
        tested |= bit;
        return true;
    }
    static const unsigned first = [] {
        const char *start = std::getenv("RISING_SUN_CAPTURE_UPDATE");
        return start && std::getenv("RISING_SUN_OFFSCREEN") ? unsigned(std::strtoul(start, nullptr, 10)) : 0u;
    }();
    const unsigned offset = play::session->logical - first;
    return first && play::session->testing && eagl::directPlay() &&
           offset <= 122 && (offset % 60 == 0 || offset % 60 == 2);
}

bool composeScreen(std::uint64_t serial, const ScreenLayout &layout,
                   const ImDrawData *ui, const std::function<void()> &reference) {
    @autoreleasepool {
        picture = {};
        const auto image = display.direct.image(serial);
        if (!surface || !image || immediateDrawable)
            return false;
        auto offered = display.direct.find(image);
        if (!offered)
            return false;
        const int mode = requested();
        const bool worker = directScreen(mode);
        MRCOwned<id<CAMetalDrawable>> drawable;
        if (!worker) {
            if (mode != Direct || display.worker || offered->count || display.screenFailed)
                return false;
            if (!display.screen.pipeline && !display.screen.prepare(surface.Get().device, surface.Get().pixelFormat)) {
                display.screenFailed = true;
                return false;
            }
            perf::Timer timer(perf::local.drawable);
            static const bool offscreen = std::getenv("RISING_SUN_OFFSCREEN") != nullptr;
            pacedDrawable = pacing.begin(!offscreen && NativePresentation::eligible(*play::session));
            drawable = MRCRetain([surface.Get() nextDrawable]);
        }
        auto dest = worker ? display.begin(surface, offered->count) : drawable.Get().texture;
        ScreenOverlay overlay;
        const auto &src = layout.source, &dst = layout.target;
        if (!dest || dest.width != unsigned(layout.width) || dest.height != unsigned(layout.height) ||
            !(worker ? display.canCompose(image, src, dst) : Screen::supports(image, dest, src, dst)) ||
            !collectUI(overlay, ui, dest))
            return false;
        auto cmd = [Metal::g_queue commandBuffer];
        if (!cmd)
            return false;
        const bool check = worker && compareScreen();
        // Test-only replay into this slot before the native draw. The
        // reference pass consumes the pairing, so retain the exact inputs.
        auto copy = *display.direct.find(image);
        if (check) {
            reference();
            Metal::g_state_tracker->EndRenderPass();
            static_cast<Metal::Framebuffer *>(g_gfx->GetCurrentFramebuffer())->UpdateBackbufferTexture(nullptr);
            g_gfx->EndUtilityDrawing();
        }
        // Finish any font uploads or pending screenshot work in queue order.
        // Native gameplay doesn't open a backend render encoder here.
        Metal::g_state_tracker->FlushEncoders();
        if (worker) {
            if (!display.compose(cmd, copy, src, dst, check, overlay))
                return false;
            if (mode == Native && !check && src == ScreenRect{0, 0, int(image.width), int(image.height)})
                picture = {copy.tick, copy.epoch, unsigned(dst.width()), unsigned(dst.height())};
            display.submitted(cmd);
        } else {
            // Encode directly into the drawable, without a slot, a second
            // full-screen copy or an independent presentation queue.
            if (!display.screen.encode(cmd, image, dest, src, dst, overlay))
                return false;
            display.views = {};
            immediateCommand = MRCRetain(cmd);
            immediateDrawable = std::move(drawable);
            if (play::session->profiling)
                std::fprintf(stderr, "[eagl-compose] update=%u source=%u views=0 ui=%u checked=0 width=%lu height=%lu serial=%llu\n",
                             play::session->logical.load(), copy.tick, overlay.indexCount,
                             (unsigned long)dest.width, (unsigned long)dest.height, (unsigned long long)serial);
        }
        display.direct.take(image);
        if (perf::enabled)
            [cmd addCompletedHandler:^(id<MTLCommandBuffer> done) {
                if (done.status == MTLCommandBufferStatusCompleted)
                    perf::completed(done.GPUEndTime - done.GPUStartTime);
            }];
        // Worker slots can overlap composition with the VI sleep. Immediate
        // mode commits the draw and its presentation together at the deadline.
        if (worker)
            [cmd commit];
        return true;
    }
}

void submitScreen(const ScreenLayout &layout, bool timed, bool compared, bool equal) {
    @autoreleasepool {
        if (!surface || (!immediateDrawable && !display.writing))
            return;
        if (play::session->testing) {
            const auto &r = layout.target;
            const auto *s = play::session;
            std::fprintf(stderr, "[eagl-layout] update=%u mode=%d samples=%d timed=%u compared=%u equal=%u "
                                 "x=%d y=%d w=%d h=%d width=%d height=%d views=%u\n",
                         s->logical.load(), s->activeAspect.load(), s->activeSamples.load(),
                         unsigned(timed), unsigned(compared), unsigned(equal),
                         r.x, r.y, r.width(), r.height(), layout.width, layout.height, display.views.count);
        }
        if (play::session->profiling)
            std::fprintf(stderr, "[eagl-submit] update=%u views=%u\n",
                         play::session->logical.load(), display.views.count);
        if (immediateDrawable) {
            auto cmd = std::move(immediateCommand);
            auto drawable = std::move(immediateDrawable);
            const bool paced = pacedDrawable && timed && NativePresentation::eligible(*play::session);
            if (play::session->profiling) {
                observe(drawable, play::session->logical, false, true);
                std::fprintf(stderr, "[native-offer] update=%u us=%lld paced=%d\n",
                             play::session->logical.load(), (long long)(CACurrentMediaTime() * 1e6), int(paced));
            }
            if (paced) {
                auto ticket = pacing.submit();
                [drawable.Get() addPresentedHandler:^(id<MTLDrawable> result) {
                    ticket->presented(result.presentedTime);
                }];
                [cmd.Get() presentDrawable:drawable afterMinimumDuration:NativePresentation::minimum];
            } else if (g_ActiveConfig.iUsePresentDrawable == TriState::On ||
                (g_ActiveConfig.iUsePresentDrawable == TriState::Auto && g_ActiveConfig.bVSyncActive))
                [cmd.Get() presentDrawable:drawable];
            else
                [cmd.Get() addScheduledHandler:[drawable = std::move(drawable)](id) { [drawable present]; }];
            [cmd.Get() commit];
        } else {
            display.submit(Metal::g_queue, surface);
        }
    }
}
} // namespace enhanced::motion

namespace enhanced::eagl {
void *outputQueue() {
    return Metal::g_queue.Get();
}

static std::uint64_t offerFrame(Scene &scene, id<MTLTexture> image) {
    if (auto *session = play::session; session && (displayTest() || directPlay()))
        return motion::display.direct.offer(image, session->logical, session->motionEpoch,
            [&](unsigned i) { return (id<MTLTexture>)intermediate(scene, i); });
    return 0;
}

// Only the compatibility wrapper participates in the reference cache.
// Its last reader returns the underlying array directly to its scene.
// A scaled or replaced backing stays with the reference pool.
using VideoTexture = id<MTLTexture>;
struct VideoEntry final : TCacheEntry {
    std::weak_ptr<Scene> owner;
    const AbstractTexture *original;
    VideoEntry(const std::shared_ptr<Scene> &scene, VideoTexture image, const TextureConfig &config)
        : TCacheEntry(std::make_unique<Metal::Texture>(MRCRetain(image), config), nullptr),
          owner(scene), original(texture.get()) {}
    ~VideoEntry() {
        if (texture.get() != original)
            return;
        if (auto scene = owner.lock())
            recycleOutput(*scene, static_cast<const Metal::Texture *>(original)->GetMTLTexture());
        texture.reset(); // nothing to return to the reference texture pool
    }
};

RcTcacheEntry nativeFrame(const std::shared_ptr<Scene> &scene, const TextureConfig &config,
                           bool &reused, std::uint64_t &serial) {
    // Commit prior reads before reusing a released array on this queue.
    Metal::g_state_tracker->FlushEncoders();
    auto image = (id<MTLTexture>)rotateOutput(*scene, reused);
    if (!image)
        return {};
    auto entry = std::make_shared<VideoEntry>(scene, image, config);
    serial = offerFrame(*scene, image);
    return entry;
}

bool publishXFB(Scene &scene, TCacheEntry &entry) {
    Metal::g_state_tracker->FlushEncoders();
    auto *spare = static_cast<Metal::Texture *>(entry.texture.get());
    auto image = (id<MTLTexture>)exchangeOutput(scene, spare->GetMTLTexture());
    if (!image)
        return false;
    auto texture = std::make_unique<Metal::Texture>(MRCRetain(image), spare->GetConfig());
    // Replace both wrappers so the pass descriptor points to the new attachment.
    entry.framebuffer = g_gfx->CreateFramebuffer(texture.get(), nullptr);
    entry.texture = std::move(texture);
    offerFrame(scene, image);
    return true;
}
} // namespace enhanced::eagl
