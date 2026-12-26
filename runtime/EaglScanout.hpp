// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Eagl.hpp"
#include "Screen.hpp"
#include "Xfb.hpp"
#include "VideoFrames.hpp"
#include "Core/HW/Memmap.h"
#include "Core/System.h"
#include "VideoCommon/OpcodeDecoding.h"
#include "VideoCommon/TextureCacheBase.h"
#include "VideoCommon/VideoConfig.h"

namespace enhanced::eagl {
// Only opt in after the active video configuration has caught up with the
// app's aspect selection. A resize, mode change or post-process can leave
// the previous drawable or lens active for one field.
inline std::optional<motion::ScreenLayout> outputLayout(motion::ScreenRect source,
                                                        int w, int h, float vi) {
    const auto &config = g_ActiveConfig;
    const auto *session = play::session;
    if (!session || config.bWidescreenHack || config.stereo_mode != StereoMode::Off ||
        config.output_resampling_mode != OutputResamplingMode::Default ||
        !config.sPostProcessingShader.empty() || config.color_correction.bCorrectColorSpace ||
        config.color_correction.bCorrectGamma)
        return {};
    const unsigned mode = session->activeAspect;
    if (mode >= std::size(play::ratios))
        return {};
    const auto ratio = play::ratios[mode];
    const float lens = mode ? float(ratio.w) / ratio.h : 0.f;
    if (mode ? config.aspect_mode != AspectMode::CustomStretch || config.GetCustomAspectRatio() != lens
             : config.aspect_mode != AspectMode::ForceStandard)
        return {};
    motion::ScreenCrop crop{};
    if (config.bCropCustom)
        crop = {config.iCropCustomLeft, config.iCropCustomTop, config.iCropCustomRight, config.iCropCustomBottom};
    return motion::screenLayout(source, w, h, config.iEFBScale, vi, lens, crop, config.bCropToAspectRatio);
}

// Installed by the pinned backend at initialization. Take the current
// cache by reference on each call, never retain it across a restart.
inline bool (*registerFrame)(TextureCacheBase &, Cache &, unsigned) = nullptr;

inline bool canScanOut() {
    return registerFrame && g_backend_info.api_type == APIType::Metal &&
           g_backend_info.bSupportsCopyToVram && !g_ActiveConfig.bDisableCopyToVRAM &&
           g_ActiveConfig.bSkipXFBCopyToRam && g_ActiveConfig.bSkipEFBCopyToRam &&
           g_ActiveConfig.bCopyEFBScaled && !g_ActiveConfig.bEFBAccessEnable && !g_ActiveConfig.bGraphicMods &&
           !g_ActiveConfig.bDumpXFBTarget && !g_ActiveConfig.bDumpEFBTarget &&
           !OpcodeDecoder::g_record_fifo_data && g_ActiveConfig.stereo_mode == StereoMode::Off;
}

inline auto &videoFrames() {
    static thread_local VideoFrames<TCacheEntry> frames;
    return frames;
}

inline RcTcacheEntry fetchFrame(unsigned address, unsigned width, unsigned height, unsigned stride,
                               MathUtil::Rectangle<int> *rect) {
    videoFrames().selected = 0;
    const auto *session = play::session;
    if (!session || !session->single || (!directPlay() && !displayTest()))
        return {};
    const auto tick = session->logical.load();
    unsigned source = 0;
    auto entry = videoFrames().find(address, width, height, stride, tick, session->motionEpoch, source);
    if (entry)
        *rect = {0, 0, int(entry->GetWidth()), int(entry->GetHeight())};
    if (session->profiling)
        std::fprintf(stderr, "[eagl-vi] update=%u source=%u native=%u id=%llu width=%u height=%u stride=%u serial=%llu\n",
                     tick, source, unsigned(bool(entry)), entry ? (unsigned long long)entry->id : 0ull,
                     width, height, stride, (unsigned long long)videoFrames().selected);
    return entry;
}

// Keep memory visibility, cache invalidation and VI locks without asking
// the GX framebuffer manager for a source, size, filter or copy shader.
template<class Initialize, class Range, class Invalidate, class Entries>
bool scanOut(Cache &owner, unsigned address, Initialize initialize, Range range,
             Invalidate invalidate, Entries &entries) {
    using F = FifoWindow;
    if (!owner.scene || !owner.stream.direct || owner.stream.outputs >= owner.stream.submitted ||
        !F::exclusive(address, range))
        return false;
    auto *ram = Core::System::GetInstance().GetMemory().GetPointerForRange(address, F::Size);
    if (!ram)
        return false;
    // The reference can sample, scale from, dump or save this image.
    // Only Metal owns the render target. Do not put a texture without a
    // framebuffer into the reference render-target pool on replacement.
    const TextureConfig config(owner.target.width, owner.target.height, 1, 1, 1,
                               AbstractTextureFormat::RGBA8, 0, AbstractTextureType::Texture_2DArray);
    bool reused = false;
    std::uint64_t serial = 0;
    auto entry = nativeFrame(owner.scene, config, reused, serial);
    if (!entry)
        return false;
    initialize(*entry);
    entry->SetGeneralParameters(address, 0, TextureFormat::XFB, true);
    entry->SetDimensions(F::Width, F::Height, 1);
    entry->SetXfbCopy(F::Stride);
    entry->may_have_overlapping_textures = false;
    xfb::fill(ram, F::Stride, F::Stride, F::Height);
    for (auto it = range.first; it != range.second;) {
        if (it->first != address) {
            ++it;
            continue;
        }
        // Never mutate a locked texture. Invalidation removes its lookup
        // while the presenter finishes reading the existing allocation.
        for (auto *ref : it->second->references)
            ref->reference_changed = true;
        it = invalidate(it);
    }
    const auto hash = entry->CalculateHash();
    entry->SetHashes(hash, hash);
    if (auto *session = play::session; session && session->single && (directPlay() || displayTest())) {
        videoFrames().offer(entry, session->logical, session->motionEpoch, serial);
        if (session->profiling)
            std::fprintf(stderr, "[eagl-frame] update=%u id=%llu recycled=%u serial=%llu target=%u fb=%u\n",
                         session->logical.load(), (unsigned long long)entry->id, unsigned(reused),
                         (unsigned long long)serial, unsigned(entry->texture->GetConfig().IsRenderTarget()),
                         unsigned(bool(entry->framebuffer)));
    }
    entries.emplace(address, std::move(entry));
    return true;
}
} // namespace enhanced::eagl
