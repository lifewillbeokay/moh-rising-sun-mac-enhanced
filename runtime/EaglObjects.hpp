// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglImmediate.hpp"
#include <unordered_map>

namespace enhanced::eagl {
// Cached with the immutable skin upload. A palette may repeat across
// strips, but each strip uses its own subset of vertices for that slot.
struct SkinBounds {
    using Point = std::array<float, 3>;
    struct Box {
        Point low{}, high{};
        unsigned count = 0;
    };
    std::array<Box, skin::Slots> slots{};
    uint64_t signature = 0;

    explicit SkinBounds(const Mesh &mesh) {
        if (!mesh.storage || !mesh.src.format.skinned || mesh.slots > slots.size())
            return;
        uint64_t hash = 0xcbf29ce484222325ull;
        for (unsigned i = 0; i < mesh.vertices; ++i) {
            const auto *p = mesh.data() + i * mesh.src.format.stride();
            uint32_t slot;
            Point point;
            std::memcpy(&slot, p + 24, sizeof(slot));
            std::memcpy(point.data(), p, sizeof(point));
            if (slot >= mesh.slots)
                return;
            auto &box = slots[slot];
            if (!box.count++)
                box.low = box.high = point;
            hash = (hash ^ slot) * 0x100000001b3ull;
            for (unsigned j = 0; j < 3; ++j) {
                if (!std::isfinite(point[j]))
                    return;
                box.low[j] = std::min(box.low[j], point[j]);
                box.high[j] = std::max(box.high[j], point[j]);
                hash = (hash ^ std::bit_cast<unsigned>(point[j])) * 0x100000001b3ull;
            }
        }
        signature = hash;
    }
};

// One instance may produce many draws, each with a different local bone
// palette. Match its ordered strips as a unit even when draw order changes
// between instances. Never let one missing limb borrow a nearby soldier.
struct ObjectHistory {
    static constexpr unsigned End = ~0u;
    struct Sample {
        uint64_t key;
        unsigned draw, slot;
        Matrix pose;
        unsigned next = End;
        bool fastTurn = false;
        // Only read on current samples. The draw packet keeps the mesh
        // alive until finish(), even when evicted from the CPU cache.
        const SkinBounds::Box *box = nullptr;
    };
    struct Group {
        unsigned first = End, last = End;
        bool valid = true;
    };
    struct Frame {
        std::unordered_map<uint64_t, Group> groups;
        std::vector<Sample> samples;
        void clear() {
            groups.clear();
            samples.clear();
        }
    } prior, current;
    unsigned actors = 0, rigid = 0, held = 0;

    void start(bool reset) {
        if (reset)
            prior.clear();
        current.clear();
        actors = rigid = held = 0;
    }
    void add(unsigned owner, bool actor, uint64_t key, unsigned draw, unsigned slot,
             const Matrix &pose, const SkinBounds::Box *box = nullptr) {
        auto &g = current.groups[(uint64_t(owner) << 1) | actor];
        if (current.samples.size() >= 8192) {
            g.valid = false;
            return;
        }
        const unsigned index = current.samples.size();
        if (g.last == End)
            g.first = index;
        else
            current.samples[g.last].next = index;
        current.samples.push_back({key, draw, slot, pose, End, false, box});
        g.last = index;
    }

    // Compare in the same camera space. Bound travel independently of depth
    // so two distant copies of a model can't exchange identities on a cut.
    static bool near(const motion::Camera &camera, const Matrix &from, const Matrix &to, bool actor,
                     bool *fastTurn = nullptr) {
        auto expected = std::bit_cast<motion::Pose>(to);
        if (camera.seen && camera.known)
            expected = camera.predict(expected);
        float travel = 0, turn = 0;
        for (unsigned i = 0; i < 12; ++i) {
            const float d = expected[i / 4][i % 4] - from[i];
            (i % 4 == 3 ? travel : turn) += d * d;
        }
        if (fastTurn && travel <= 4 && turn > 1 && turn <= 1.75f && camera.known && camera.seen) {
            *fastTurn = true;
            return true;
        }
        // Articulated joints turn more per update than a vehicle chassis.
        return actor ? travel <= 4 && turn <= 1 : travel <= 64 && turn <= .16f;
    }

    // Skin matrices can already include scale. The determinant of a
    // linear blend is cubic. Bound its four Bernstein coefficients to
    // exclude a flip or collapse anywhere between the actual poses.
    static bool oriented(const Matrix &a, const Matrix &b) {
        auto det = [](const Matrix &x, const Matrix &y, const Matrix &z) {
            return x[0] * (y[5]*z[10] - y[6]*z[9]) + x[1] * (y[6]*z[8] - y[4]*z[10]) +
                   x[2] * (y[4]*z[9] - y[5]*z[8]);
        };
        auto safe = [](float d) { return d >= .125f && d <= 1.125f; };
        return safe(det(a, a, a)) && safe(det(b, b, b)) &&
               safe((det(a, a, b) + det(a, b, a) + det(b, a, a)) / 3) &&
               safe((det(b, b, a) + det(b, a, b) + det(a, b, b)) / 3);
    }

    // Revisit only complete actor pairs with an isolated fast turn.
    // Estimate body travel from the other occupied skin regions, then
    // bound the affected vertices in the same camera space. A linear
    // transform's largest displacement over a box occurs at a corner.
    bool bounded(const motion::Camera &camera, unsigned first, unsigned second) const {
        using Point = SkinBounds::Point;
        auto step = [&](const Sample &a, const Sample &b, const Point &point) {
            auto to = camera.predict(std::bit_cast<motion::Pose>(b.pose));
            Point result;
            for (unsigned j = 0; j < 3; ++j) {
                result[j] = to[j][3] - a.pose[4*j+3];
                for (unsigned k = 0; k < 3; ++k)
                    result[j] += (to[j][k] - a.pose[4*j+k]) * point[k];
            }
            return result;
        };
        Point mean{};
        unsigned normal = 0, fast = 0;
        for (unsigned i = first, j = second; j != End; i = prior.samples[i].next, j = current.samples[j].next) {
            const auto &a = prior.samples[i], &b = current.samples[j];
            if (!oriented(a.pose, b.pose))
                return false;
            if (!b.box)
                continue;
            const auto &box = *b.box;
            if (b.fastTurn) {
                fast += box.count;
                continue;
            }
            Point center;
            for (unsigned k = 0; k < 3; ++k)
                center[k] = (box.low[k] + box.high[k]) * .5f;
            auto delta = step(a, b, center);
            normal += box.count;
            for (unsigned k = 0; k < 3; ++k)
                mean[k] += delta[k] * box.count;
        }
        // A palette entry can cover a single vertex or an entire limb.
        // Require at least 31 unaffected vertices for each fast one.
        if (!fast || fast * 32 > normal + fast)
            return false;
        float travel = 0;
        for (auto &x : mean) {
            x /= normal;
            travel += x*x;
        }
        if (!(travel <= .25f))
            return false;
        // Allow less swing at rest. All distances are in model units,
        // independent of screen size or camera distance.
        const float limit = std::min(.32f * .32f, .15f * .15f + 2 * travel);
        for (unsigned i = first, j = second; j != End; i = prior.samples[i].next, j = current.samples[j].next) {
            const auto &a = prior.samples[i], &b = current.samples[j];
            if (!b.fastTurn)
                continue;
            for (unsigned corner = 0; corner < 8; ++corner) {
                Point point;
                for (unsigned k = 0; k < 3; ++k)
                    point[k] = ((corner >> k) & 1 ? b.box->high : b.box->low)[k];
                auto delta = step(a, b, point);
                float absolute = 0, relative = 0;
                for (unsigned k = 0; k < 3; ++k) {
                    absolute += delta[k]*delta[k];
                    const float d = delta[k] - mean[k];
                    relative += d*d;
                }
                if (!(absolute <= .25f && relative <= limit))
                    return false;
            }
        }
        return true;
    }

    template<class Moves>
    void finish(motion::History &scene, Moves &moves) {
        scene.attempted += current.samples.size();
        for (const auto &[key, group] : current.groups) {
            const bool actor = key & 1;
            const auto found = prior.groups.find(key);
            if (!group.valid || found == prior.groups.end() || !found->second.valid || scene.camera.cut) {
                ++held;
                continue;
            }
            const auto start = moves.size();
            unsigned old = found->second.first, now = group.first, count = 0;
            bool retry = false;
            while (old != End && now != End) {
                const auto &a = prior.samples[old];
                auto &b = current.samples[now];
                if (a.key != b.key || a.slot != b.slot ||
                    !near(scene.camera, a.pose, b.pose, actor, actor && b.box ? &b.fastTurn : nullptr))
                    break;
                retry |= b.fastTurn;
                if (a.pose != b.pose)
                    moves.push_back({b.draw, b.slot, a.pose});
                old = a.next;
                now = b.next;
                ++count;
            }
            if (old != End || now != End ||
                (retry && !bounded(scene.camera, found->second.first, group.first))) {
                moves.resize(start);
                ++held;
                continue;
            }
            scene.accepted += count;
            if (moves.size() != start)
                ++(actor ? actors : rigid);
        }
        std::swap(current, prior);
    }
};
} // namespace enhanced::eagl
