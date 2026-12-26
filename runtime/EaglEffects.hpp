// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglObjects.hpp"

namespace enhanced::eagl {
// Immediate quads carry their motion in the vertex stream. Keep a bounded
// copy of positions only. The current update owns topology, color and UVs.
struct EffectHistory {
    static constexpr unsigned Stride = 36, BytesPerQuad = 4 * Stride;
    using Point = std::array<float, 3>;
    using Quad = std::array<Point, 4>;
    struct Sample {
        uint64_t key;
        Quad corners;
        unsigned batch, next, match = 0, uses = 0;
    };
    struct Batch {
        unsigned packet, first, count;
        Matrix model;
        bool tracer, moving = false;
    };
    struct Frame {
        std::array<unsigned, 4096> heads{};
        std::vector<Sample> samples;
        std::vector<Batch> batches;
        void clear() {
            heads.fill(0);
            batches.clear();
            samples.clear();
        }
    } current, prior;
    unsigned particles = 0, tracers = 0, seenTracers = 0;

    void start(bool reset) {
        std::swap(current, prior);
        if (reset)
            prior.clear();
        current.clear();
        particles = tracers = seenTracers = 0;
    }
    void record(unsigned packet, const Mesh &mesh, const Draw &d) {
        const bool tracer = d.method == immediate::Textured;
        if (!d.motionOwner || d.orthographic || d.count != 1 ||
            (tracer ? mesh.runs != 1 : d.method != ParticleVertex || mesh.seeds.size() != mesh.runs) ||
            !mesh.storage || mesh.src.format.stride() != Stride || mesh.vertices != 4 * mesh.runs ||
            current.samples.size() + mesh.runs > 8192 ||
            !motion::Camera::rigid(std::bit_cast<motion::Pose>(d.model)))
            return;
        seenTracers += tracer;
        const auto batch = unsigned(current.batches.size());
        current.batches.push_back({packet, unsigned(current.samples.size()), mesh.runs, d.model, tracer});
        uint64_t key = d.motionOwner;
        auto mix = [&](unsigned n) { key = (key ^ n) * 0x100000001b3ull; };
        mix(d.method);
        mix(d.birth);
        mix(d.layers[0].image.address);
        mix(d.blend);
        mix(d.depth);
        for (float f : d.projection)
            mix(std::bit_cast<unsigned>(f));
        const auto material = key;
        for (unsigned i = 0; i < mesh.runs; ++i) {
            key = material;
            if (!tracer)
                mix(mesh.seeds[i]);
            Quad quad;
            for (unsigned j = 0; j < 4; ++j) {
                const auto *vertex = mesh.data() + i * BytesPerQuad + j * Stride;
                std::memcpy(quad[j].data(), vertex, 12);
                uint32_t uv[2];
                std::memcpy(uv, vertex + 28, 8);
                mix(uv[0]);
                mix(uv[1]);
            }
            auto &head = current.heads[bucket(key)];
            current.samples.push_back({key, quad, batch, head});
            head = current.samples.size();
        }
    }

    static unsigned bucket(uint64_t key) { return (key * 11400714819323198485ull) >> 52; }
    static Point diff(const Point &a, const Point &b) {
        return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    }
    static float dot(const Point &a, const Point &b) {
        return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
    }
    static bool compatible(const Quad &a, const Quad &b, bool tracer) {
        // Reject zero area, crossed or rapidly growing strips. Tracers all
        // use the same renderer, so require near-collinear forward travel.
        const auto step = diff(b[0], a[0]);
        float width = 0;
        for (unsigned edge : {1u, 2u}) {
            const auto x = diff(a[edge], a[0]), y = diff(b[edge], b[0]);
            const float u = dot(x,x), v = dot(y,y), along = dot(x,y);
            const bool ray = tracer && edge == 2;
            if (!(u > 0 && v > u * .25f && v < u * 4 && along > 0 &&
                  along * along >= (ray ? .998f : .5f) * u * v))
                return false;
            if (ray) {
                const float progress = dot(x,step), travel = dot(step,step);
                return progress > 0 && travel <= std::min(4096.f, 6.25f * u) &&
                       travel - progress * progress / u <= std::max(width, .0025f);
            }
            width = u;
        }
        return dot(step,step) <= 4.f;
    }
    bool finish(const motion::Camera &camera) {
        if (camera.cut || prior.samples.empty())
            return false;
        // Count candidates in both directions before consuming anything.
        // Two bullets on the same ray can otherwise become a single streak.
        for (auto &q : current.samples) {
            const auto &batch = current.batches[q.batch];
            unsigned count = 0, other = prior.heads[bucket(q.key)], budget = 32;
            while (other && budget--) {
                auto &p = prior.samples[other - 1];
                if (p.key == q.key && compatible(p.corners, q.corners, batch.tracer) &&
                    ObjectHistory::near(camera, prior.batches[p.batch].model, batch.model, false)) {
                    ++p.uses;
                    q.match = other;
                    ++count;
                }
                other = p.next;
            }
            if (other || count != 1)
                q.match = 0;
        }
        for (auto &q : current.samples) {
            if (!q.match)
                continue;
            const auto &p = prior.samples[q.match - 1];
            auto &batch = current.batches[q.batch];
            const auto &old = prior.batches[p.batch].model;
            if (p.uses != 1 || (old == batch.model && p.corners == q.corners)) {
                q.match = 0;
                continue;
            }
            batch.moving = true;
            ++(batch.tracer ? tracers : particles);
        }
        return particles || tracers;
    }
    static Point rebase(const Matrix &a, const Matrix &b, const Point &v) {
        Point d, out{};
        for (unsigned i = 0; i < 3; ++i) {
            const unsigned r = i * 4;
            d[i] = a[r]*v[0] + a[r+1]*v[1] + a[r+2]*v[2] + (a[r+3] - b[r+3]);
            for (unsigned j = 0; j < 3; ++j)
                out[j] += b[r+j]*d[i];
        }
        return out;
    }

    void blend(const Batch &batch, uint8_t *dst, float phase) const {
        for (unsigned i = 0; i < batch.count; ++i) {
            const auto &q = current.samples[batch.first + i];
            if (!q.match)
                continue;
            // Express old corners in the new emitter's local space. Newborn
            // quads sharing this packet keep their exact game positions.
            const auto &p = prior.samples[q.match - 1];
            const auto &old = prior.batches[p.batch].model;
            for (unsigned j = 0; j < 4; ++j) {
                const auto from = old == batch.model ? p.corners[j] :
                                  rebase(old, batch.model, p.corners[j]);
                auto *vertex = dst + i * BytesPerQuad + j * Stride;
                Point v;
                std::memcpy(v.data(), vertex, 12);
                for (unsigned k = 0; k < 3; ++k)
                    v[k] = from[k] * (1.f - phase) + v[k] * phase;
                std::memcpy(vertex, v.data(), 12);
            }
        }
    }
};
} // namespace enhanced::eagl
