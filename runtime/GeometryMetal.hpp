// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include "VideoBackends/Metal/MRCHelpers.h"
#import <Metal/Metal.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>

namespace enhanced::geometry {
inline bool enabled() {
    static const bool on = !std::getenv("RISING_SUN_NO_NATIVE_RENDERER") &&
                           !std::getenv("RISING_SUN_NO_NATIVE_GEOMETRY");
    return on;
}
inline bool stage(unsigned stride) {
    auto *s = play::session;
    return s && enabled() && s->single && s->logical && !s->pausedView &&
           stride >= 12 && stride <= 188 && (stride & 3) == 0;
}

using Bytes = std::span<const uint8_t>;
struct Slice {
    id<MTLBuffer> buffer = nil;
    unsigned base = 0; // In vertices or uint16 indices, never bytes.
    unsigned uploaded = 0;
};
struct Counters {
    uint64_t hits = 0, inserts = 0, saved = 0, streamed = 0, evicted = 0;
};

// A cheap fingerprint selects a bucket only. Always verify the entire
// decoded stream before reuse, including palette selectors and strip restarts.
inline uint64_t fingerprint(Bytes bytes, unsigned stride) {
    auto word = [&](size_t offset) {
        uint32_t v;
        std::memcpy(&v, bytes.data() + offset, sizeof(v));
        return v;
    };
    const auto n = bytes.size() - sizeof(uint32_t);
    uint64_t a = (uint64_t(word(0)) << 32) | word(n / 2);
    uint64_t b = (uint64_t(word(n)) << 32) | word(n / 3);
    a ^= (b * 0x9e3779b97f4a7c15ULL) ^ (uint64_t(stride) << 32) ^ n;
    a = (a ^ (a >> 30)) * 0xbf58476d1ce4e5b9ULL;
    return a ^ (a >> 29);
}

// Each Metal page is append-only. Replacing a full page never edits the
// old object. The normal retained-reference command buffer keeps every
// previously encoded range alive through the draw and its scene replay.
template <unsigned Pages, unsigned PageBytes, unsigned Sets>
class Pool {
    struct Page {
        MRCOwned<id<MTLBuffer>> buffer;
        uint8_t *data = nullptr;
        unsigned used = 0;
        uint64_t serial = 0;
    };
    struct Entry {
        uint64_t key = 0, serial = 0;
        unsigned tick = 0, offset = 0, size = 0, stride = 0;
    };
    std::array<Page, Pages> pages{};
    std::array<std::array<Entry, 4>, Sets> table{};
    uint64_t serial = 0;

public:
    Counters counts;
    void clear() {
        for (auto &page : pages)
            page = {};
        for (auto &set : table)
            set = {};
        serial = 0;
        counts = {};
    }

    Slice lookup(id<MTLDevice> device, Bytes bytes, unsigned stride, unsigned tick) {
        if (!device || !tick || !stride || bytes.size() < 4 || bytes.size() > PageBytes ||
            bytes.size() % stride)
            return {};

        const auto key = fingerprint(bytes, stride);
        auto &set = table[key % Sets];
        auto *victim = &set.front();
        for (auto &e : set) {
            auto &page = pages[e.serial % Pages];
            if (e.serial && e.serial != page.serial)
                e = {};
            if (e.tick < victim->tick)
                victim = &e;
            if (!e.tick || e.key != key || e.size != bytes.size() || e.stride != stride)
                continue;
            if (e.serial) {
                if (std::memcmp(page.data + e.offset, bytes.data(), bytes.size()))
                    continue;
                e.tick = tick;
                ++counts.hits;
                counts.saved += e.size;
                return {page.buffer, e.offset / stride, 0};
            }

            // Require sightings in separate updates before spending resident
            // storage. A one-off particle or changing mesh stays transient.
            if (e.tick == tick)
                return {};
            auto *dst = &pages[serial % Pages];
            const unsigned align = stride == 2 ? 4 : stride;
            unsigned offset = (dst->used + align - 1) / align * align;
            if (!serial || offset + bytes.size() > PageBytes) {
                auto buf = MRCTransfer([device newBufferWithLength:PageBytes
                                                           options:MTLResourceStorageModeShared]);
                auto *data = static_cast<uint8_t *>([buf contents]);
                if (!data)
                    return {};
                dst = &pages[++serial % Pages];
                counts.evicted += dst->serial != 0;
                dst->buffer = std::move(buf);
                dst->data = data;
                dst->serial = serial;
                offset = 0;
            }
            std::memcpy(dst->data + offset, bytes.data(), bytes.size());
            dst->used = offset + e.size;
            e.serial = serial;
            e.offset = offset;
            e.tick = tick;
            ++counts.inserts;
            return {dst->buffer, offset / stride, e.size};
        }
        *victim = {key, 0, tick, 0, static_cast<unsigned>(bytes.size()), stride};
        return {};
    }
};

// Use the ordinary streaming allocator for each missing stream. Index
// patterns can stay resident even when all of the positions change.
template <class Tracker>
Slice stream(Tracker &tracker, typename Tracker::UploadBuffer kind, Bytes source, unsigned stride) {
    if (source.empty())
        return {};
    const auto [data, pos] = tracker.Preallocate(kind, source.size() + stride - 1);
    const unsigned pad = (stride - pos % stride) % stride;
    const unsigned size = pad + source.size();
    std::memcpy(static_cast<uint8_t *>(data) + pad, source.data(), source.size());
    auto map = tracker.CommitPreallocation(kind, size, Tracker::AlignMask::None);
    return {map.gpu_buffer, unsigned((map.gpu_offset + pad) / stride), size};
}

struct Mesh {
    Slice vertices, indices;
};

// Owned by the render producer. Neither a save nor a load serializes
// Metal references. Limit residency to 16 MiB of vertices and 2 MiB of
// indices, independent of game duration and the number of level changes.
struct Cache {
    Pool<32, 512 * 1024, 4096> vertices;
    Pool<8, 256 * 1024, 1024> indices;
    id<MTLDevice> owner = nil;
    unsigned epoch = 0, last = 0, reported = 0;
    uint64_t draws = 0;
    bool trace = false;

    void report() {
        if (!trace || !draws)
            return;
        auto &v = vertices.counts, &i = indices.counts;
        std::fprintf(stderr, "[geometry] update=%u draws=%llu vertexHits=%llu indexHits=%llu "
                     "inserted=%llu avoidedBytes=%llu streamedBytes=%llu evictedPages=%llu\n",
                     last, draws, v.hits, i.hits, v.inserts + i.inserts, v.saved + i.saved,
                     v.streamed + i.streamed, v.evicted + i.evicted);
    }
    void reset() {
        report();
        vertices.clear();
        indices.clear();
        owner = nil;
        draws = last = reported = epoch = 0;
    }

    template <class Tracker>
    Mesh submit(Tracker &tracker, id<MTLDevice> device, Session &session, Bytes v, unsigned stride,
                std::span<const uint16_t> elements, bool strip) {
        const auto tick = session.logical.load(), generation = session.motionEpoch.load();
        if (owner != device || epoch != generation || tick < last) {
            reset();
            owner = device;
            epoch = generation;
            trace = session.profiling || std::getenv("RISING_SUN_GEOMETRY_STATS");
        }
        if (!reported)
            reported = tick;
        if (trace && tick - reported >= 120) {
            report();
            reported = tick;
        }
        last = tick;
        ++draws;
        const Bytes i{reinterpret_cast<const uint8_t *>(elements.data()), elements.size_bytes()};
        const auto count = v.size() / stride;
        Mesh mesh;
        if (count && count <= 65535 && elements.size() >= 3 && v.size() % stride == 0 &&
            std::all_of(elements.begin(), elements.end(), [&](auto n) {
                return n < count || (strip && n == 0xffff);
            })) {
            mesh.vertices = vertices.lookup(device, v, stride, tick);
            mesh.indices = indices.lookup(device, i, 2, tick);
        }
        if (!mesh.vertices.buffer)
            mesh.vertices = stream(tracker, Tracker::UploadBuffer::Vertex, v, stride);
        if (!mesh.indices.buffer)
            mesh.indices = stream(tracker, Tracker::UploadBuffer::Index, i, 2);
        vertices.counts.streamed += mesh.vertices.uploaded;
        indices.counts.streamed += mesh.indices.uploaded;
        tracker.SetVerticesAndIndices(mesh.vertices.buffer, mesh.indices.buffer);
        return mesh;
    }
};
inline Cache cache;
} // namespace enhanced::geometry
