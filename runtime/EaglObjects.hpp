// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglImmediate.hpp"
#include <unordered_map>

namespace enhanced::eagl {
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
             const Matrix &pose) {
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
        current.samples.push_back({key, draw, slot, pose});
        g.last = index;
    }

    // Compare in the same camera space. Bound travel independently of depth
    // so two distant copies of a model can't exchange identities on a cut.
    static bool near(const motion::Camera &camera, const Matrix &from, const Matrix &to, bool actor) {
        auto expected = std::bit_cast<motion::Pose>(to);
        if (camera.seen && camera.known)
            expected = camera.predict(expected);
        float travel = 0, turn = 0;
        for (unsigned i = 0; i < 12; ++i) {
            const float d = expected[i / 4][i % 4] - from[i];
            (i % 4 == 3 ? travel : turn) += d * d;
        }
        // Articulated joints turn more per update than a vehicle chassis.
        return actor ? travel <= 4 && turn <= 1 : travel <= 64 && turn <= .16f;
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
            while (old != End && now != End) {
                const auto &a = prior.samples[old], &b = current.samples[now];
                if (a.key != b.key || a.slot != b.slot || !near(scene.camera, a.pose, b.pose, actor))
                    break;
                if (a.pose != b.pose)
                    moves.push_back({b.draw, b.slot, a.pose});
                old = a.next;
                now = b.next;
                ++count;
            }
            if (old != End || now != End) {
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
