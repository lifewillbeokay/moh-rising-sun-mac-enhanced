// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Batch.hpp"
#include "Play.hpp"
#include "VideoFrames.hpp"
#include "VideoCommon/BPMemory.h"
#include "VideoCommon/CPMemory.h"
#include "VideoCommon/NativeVertexFormat.h"
#include "VideoCommon/OpcodeDecoding.h"
#include "VideoCommon/VideoConfig.h"
#include "VideoCommon/XFMemory.h"
#include <cstdio>

namespace enhanced::batch {
inline bool eligible(const PortableVertexDeclaration &decl, unsigned components,
                     OpcodeDecoder::Primitive primitive, int count) {
    const auto *s = play::session;
    return s && s->single && s->logical && !s->pausedView && enabled() &&
           primitive < OpcodeDecoder::Primitive::GX_DRAW_LINES &&
           world(decl.stride, count, g_main_cp_state.matrix_index_a.Hex, xfmem.numTexGen.numTexGens) &&
           xfmem.MatrixIndexA.Hex == g_main_cp_state.matrix_index_a.Hex &&
           xfmem.numTexGen.numTexGens == bpmem.genMode.numtexgens &&
           xfmem.numChan.numColorChans == bpmem.genMode.numcolchans &&
           xfmem.projection.type == ProjectionType::Perspective &&
           !decl.posmtx.enable && decl.position.components == 3 &&
           !(components & (VB_HAS_POSMTXIDX | VB_HAS_TEXMTXIDXALL)) &&
           bpmem.genMode.cull_mode != CullMode::All && !bpmem.genMode.zfreeze &&
           g_backend_info.api_type == APIType::Metal && !g_ActiveConfig.bCPUCull &&
           !g_ActiveConfig.bGraphicMods && !g_ActiveConfig.bWireFrame &&
           !g_ActiveConfig.bPerfQueriesEnable && !g_ActiveConfig.bBBoxEnable &&
           !g_ActiveConfig.bDumpEFBTarget && !OpcodeDecoder::g_record_fifo_data;
}

// Opt-in A/B diagnostics count actual GX draw submissions. A palette with
// only one matrix is still a single draw and contributes no saved calls.
inline void submitted() {
    // A real GX draw ends the copy-only epilogue, even on the same tick.
    eagl::videoFrames().referenceDraw();
    static const bool trace = std::getenv("RISING_SUN_BATCH_STATS") != nullptr;
    if (!trace || !play::session)
        return;
    const auto update = play::session->logical.load();
    static unsigned first = 0, draws = 0, fused = 0;
    if (!update || update < first)
        first = draws = fused = 0;
    if (!update)
        return;
    if (!first)
        first = update;
    if (update - first >= 120) {
        std::fprintf(stderr, "[batch] %u..%u draws=%u fused=%u\n", first, update, draws, fused);
        first = update;
        draws = fused = 0;
    }
    ++draws;
    if (bound)
        fused += bound - 1;
}
} // namespace enhanced::batch
