// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Eagl.hpp"
#include "BatchGX.hpp"
#include "Core/HW/Memmap.h"
#include "Core/System.h"
#include "VideoCommon/VertexLoaderBase.h"
#include "VideoCommon/VertexLoaderManager.h"

namespace enhanced::eagl {
// Execute the original loader only in comparison mode. Restore its state
// before either committing the native mesh or falling back to the FIFO.
inline bool verify(VertexLoaderBase &loader, const Mesh &m) {
    using namespace VertexLoaderManager;
    alignas(16) std::array<uint8_t, 255 * 52 + 16> output;
    const auto positions = position_cache;
    const auto normal = normal_cache;
    const auto loaded = loader.m_numLoadedVertices;
    auto *indices = m.storage.get();
    auto *vertices = m.data();
    bool equal = true;
    for (unsigned i = 0; i < m.runs; ++i) {
        const auto &strip = m.strips[i];
        const auto size = strip.count * m.src.format.stride();
        if (loader.RunVertices(indices + 3, output.data(), strip.count) != int(strip.count) ||
            std::memcmp(output.data(), vertices, size) ||
            std::memcmp(&position_cache, &strip.positions, sizeof(positions)) ||
            std::memcmp(&normal_cache, &strip.normal, sizeof(normal))) {
            equal = false;
            break;
        }
        vertices += size;
        indices += 3 + strip.count * m.src.indexBytes();
    }
    position_cache = positions;
    normal_cache = normal;
    loader.m_numLoadedVertices = loaded;
    return equal;
}

// The palette can take its transform from the native draw as soon as the
// order and all 12 position words agree. Track the remaining state separately.
inline const float *transform(Cache &cache) {
    const auto *d = cache.current;
    if (!d || std::memcmp(d->model.data(), &xfmem.posMatrices[0], sizeof(Matrix)))
        return nullptr;
    auto &stats = cache.stats;
    ++stats.transforms;
    if (!std::memcmp(d->projection.data(), &xfmem.projection.rawProjection[0], sizeof(Projection)))
        ++stats.projected;
    bool textures = true;
    for (unsigned i = 0; i < d->count; ++i) {
        const auto &t = bpmem.tex.GetUnit(i);
        const auto &layer = d->layers[i];
        const auto &image = layer.image;
        const bool generated = d->method == WorldEnvironment && i == 1;
        const auto matrix = generated ? 9u : i;
        if (image.address != (t.texImage3.image_base << 5) ||
            image.width != t.texImage0.width + 1 || image.height != t.texImage0.height + 1 ||
            image.format != unsigned(t.texImage0.format.Value()) ||
            (image.colors && image.paletteFormat != unsigned(t.texTlut.tlut_format.Value())) ||
            std::memcmp(layer.uv.data(), &xfmem.posMatrices[120 + 12 * matrix],
                        generated ? 8 * sizeof(float) : sizeof(Matrix)))
            textures = false;
    }
    if (textures)
        ++stats.textured;
    if (textures && (bpmem.zmode.hex & 31) == (1 | d->depth << 1 | unsigned(d->writeDepth) << 4) &&
        unsigned(bpmem.genMode.cull_mode.Value()) == d->cull)
        ++stats.material;
    return d->model.data();
}

inline const Mesh *lookup(uint32_t address, const uint8_t *data, uint32_t size, const float *&pose) {
    const auto *s = play::session;
    auto &cache = localCache();
    if (!cache || !s || !s->logical || !s->single || s->pausedView ||
        g_backend_info.api_type != APIType::Metal ||
        g_ActiveConfig.vertex_loader_type != VertexLoaderType::Native ||
        xfmem.projection.type != ProjectionType::Perspective ||
        bpmem.genMode.cull_mode == CullMode::All || bpmem.genMode.zfreeze ||
        g_ActiveConfig.bCPUCull || g_ActiveConfig.bGraphicMods || g_ActiveConfig.bWireFrame ||
        g_ActiveConfig.bPerfQueriesEnable || g_ActiveConfig.bBBoxEnable ||
        g_ActiveConfig.bDumpEFBTarget || OpcodeDecoder::g_record_fifo_data)
        return nullptr;
    auto &memory = Core::System::GetInstance().GetMemory();
    const Bytes ram{memory.GetRAM(), memory.GetRamSizeReal()};
    if (address >= Base)
        address -= Base;
    if (address >= ram.size() || ram.data() + address != data)
        return nullptr;
    cache->sync(s->logical, s->motionEpoch);
    const auto *mesh = cache->claim(address, size, ram);
    const auto &cp = g_main_cp_state;
    if (cache->phase == Cache::Phase::Drawing && !cache->stream.active &&
        mode() == Mode::Verify && Cache::texturedList(cp.vtx_desc.low.Hex, cp.vtx_desc.high.Hex))
        cache->audit.observe(address, size);
    if (!mesh)
        return nullptr;
    const auto &src = mesh->src;
    const auto &vat = cp.vtx_attr[0];
    const unsigned fields = src.format.fields;
    unsigned low = 0x5400, high = fields == 4 ? 2u : fields == 5 ? 0xau : 0x2au;
    for (unsigned i = 0; i < fields; ++i) {
        if (!(src.wide & (1u << i)))
            continue;
        if (i < 3)
            low |= 1u << (9 + 2 * i);
        else
            high |= 1u << (2 * (i - 3));
    }
    if (cp.vtx_desc.low.Hex != low || cp.vtx_desc.high.Hex != high ||
        vat.g0.Hex != (src.format.signedPosition ? 0x54f76487u : 0x54f76485u) ||
        (fields > 4 && vat.g1.Hex != 0xc8254ea7) || vat.g2.Hex != 0x04824120)
        return nullptr;
    auto *loader = VertexLoaderManager::RefreshLoader<false>(0);
    if (unsigned(loader->m_vertex_size) != src.indexBytes() ||
        unsigned(loader->m_native_vtx_decl.stride) != src.format.stride())
        return nullptr;
    constexpr std::array arrays{CPArray::Position, CPArray::Normal, CPArray::Color0,
                                CPArray::TexCoord0, CPArray::TexCoord1, CPArray::TexCoord2};
    for (unsigned i = 0; i < fields; ++i) {
        const auto a = arrays[i];
        if (cp.array_bases[a] != src.bases[i] || cp.array_strides[a] != strides[i] ||
            VertexLoaderManager::cached_arraybases[a] != ram.data() + src.bases[i])
            return nullptr;
    }
    auto &stats = cache->stats;
    if (mode() == Mode::Verify) {
        if (!verify(*loader, *mesh)) {
            ++stats.mismatches;
            return nullptr;
        }
        ++stats.verified;
        if (!stats.coverage && mesh->probePixels) {
            stats.coverage = mesh->probePixels;
            std::fprintf(stderr, "[eagl-confirmed] update=%u vertices=%u strips=%u pixels=%u\n",
                         cache->last, mesh->vertices, mesh->runs, stats.coverage);
        }
    }
    pose = transform(*cache);
    stats.mixed += src.wide != 0;
    ++stats.submitted;
    stats.strips += mesh->runs;
    return mesh;
}
} // namespace enhanced::eagl
