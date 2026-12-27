// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Play.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace enhanced::motion {
constexpr unsigned MaxExtra = 3;
inline bool directScreen(int mode) {
    return mode == Independent || mode == Smooth || mode == Native;
}
inline unsigned sceneHz(int mode, int hz) {
    return mode == Native && hz > 0 ? unsigned(hz) : mode == Smooth ? 60 : 0;
}
constexpr unsigned extraViews(int hz) {
    return hz >= 120 ? 3 : hz >= 90 ? 2 : 1;
}
constexpr float phase(unsigned index, unsigned extra) {
    return float(index + 1) / float(extra + 1);
}
// The producer observes whether its previous update is still in the GPU queue.
// Reduce optional work first. Reintroduce it gradually after sustained headroom.
struct ViewBudget {
    unsigned cap = MaxExtra, clear = 0, retries = 0;
    unsigned limit(int hz) const { return std::min(extraViews(hz), cap); }
    unsigned feedback(int hz, bool busy) {
        if (busy) {
            clear = 0;
            if (limit(hz) > 1) {
                cap = limit(hz) - 1;
                return 2;
            }
            retries = std::min(retries + 1, 4u);
            return 3u << retries;
        }
        if (++clear >= 60) {
            if (cap < MaxExtra)
                ++cap;
            retries = 0;
            clear = 0;
        }
        return 0;
    }
};
// A 59.94 Hz source on a 60 Hz screen consumes one extra refresh every
// ~500 updates. Observe the lead of actual real drawables, not a guessed
// panel frequency. An inactive or locked screen cannot request extra work.
struct alignas(16) Presented {
    unsigned tick = 0, epoch = 0;
    double lead = 0;
};
inline std::atomic<Presented> lastPair{};

// The producer also owns the VI layout. A cropped, stale or resized
// picture cannot provide a lower bound on the pixels needed by a new view.
struct Picture {
    unsigned tick{}, epoch{}, width{}, height{};
};
inline thread_local Picture picture;

struct RefreshDrift {
    unsigned seen = 0, low = 0, high = 0, corrected = 0, trimmed = 0;
    unsigned earlyHigh = 0, earlyTrim = 0;
    enum Action { Keep, Add, Trim };
    Action adjust(Presented sample, unsigned tick, unsigned epoch, bool room = true, bool shorten = false) {
        if (!sample.tick || tick - sample.tick > 5 || sample.epoch != epoch ||
            !(sample.lead > 0 && sample.lead < .250)) {
            low = high = earlyHigh = 0;
            return Keep;
        }
        if (!shorten)
            earlyHigh = 0;
        if (seen == sample.tick)
            return Keep;
        if (sample.tick - seen > 3)
            low = high = earlyHigh = 0;
        seen = sample.tick;
        // Stay between three and five refresh periods. A burst of short
        // updates after a load can leave several frames queued even once
        // game timing is stable. Drain one optional view, then allow the
        // in-flight slots and their presentation callbacks to retire.
        low = room && sample.lead < 3. / 60 ? low + 1 : 0;
        high = sample.lead > 5. / 60 ? high + 1 : 0;
        // Require four fresh observations with GPU headroom for an early
        // trim. Pressure must never inherit a partial vote for a shorter queue.
        earlyHigh = shorten && sample.lead > 4.25 / 60 ? earlyHigh + 1 : 0;
        if (trimmed && tick - trimmed < 12)
            return Keep;
        if (high >= 4 || earlyHigh >= 4) {
            if (high < 4)
                earlyTrim = tick;
            trimmed = tick;
            high = earlyHigh = 0;
            return Trim;
        }
        if (low < 4 || (corrected && tick - corrected < 180))
            return Keep;
        corrected = tick;
        low = 0;
        return Add;
    }
};
inline std::atomic<int> shownTenths{0};
inline bool copyingDisplay = false; // single-threaded GX decoder only
inline int requested() {
    auto *s = play::session;
    if (!s || !s->single || !s->logical)
        return Direct;
    const auto mode = s->presentation.load();
    static const bool reference = std::getenv("RISING_SUN_NO_NATIVE_RENDERER") != nullptr;
    return mode == Native && reference ? Smooth : mode;
}

// Track scene transforms, never pixels. A key can occur multiple times (instancing).
// Resolve a key to the closest unused previous pose. The fixed bucket count
// bounds work even for a screen full of identical meshes.
using Row = std::array<float, 4>;
using Pose = std::array<Row, 3>;
inline float distance(const Pose &a, const Pose &b) {
    float position = 0, basis = 0;
    for (int i = 0; i < 3; ++i) {
        float d = a[i][3] - b[i][3];
        position += d * d;
        for (int j = 0; j < 3; ++j) {
            float v = a[i][j] - b[i][j];
            basis += v * v;
        }
    }
    // Do not tween teleports, camera cuts, reflections or malformed transforms.
    float range = 2.f + 0.22f * std::abs(a[2][3]);
    return basis <= 0.16f && position <= range * range ? basis + position : INFINITY;
}

// A model's transform includes the camera. Predict the old view of a stationary
// model before looking up an animated pose. This keeps adjacent world tiles
// together even when they get culled or move between draw batches.
struct Camera {
    Pose current{}, previous{}, delta{};
    bool seen = false, known = false, cut = false;

    static bool rigid(const Pose &v) {
        for (auto &r : v) {
            if (!(std::abs(r[3]) < 100000 &&
                  std::abs(r[0]*r[0] + r[1]*r[1] + r[2]*r[2] - 1) < 0.001f))
                return false;
        }
        const auto &a = v[0], &b = v[1], &c = v[2];
        return a[0]*(b[1]*c[2]-b[2]*c[1]) + a[1]*(b[2]*c[0]-b[0]*c[2]) +
               a[2]*(b[0]*c[1]-b[1]*c[0]) > 0.999f;
    }
    void observe(const Pose &v) {
        if (seen || !rigid(v))
            return;
        current = v;
        seen = true;
        if (!known)
            return;
        if (previous == current) {
            delta = {};
            for (int i = 0; i < 3; ++i)
                delta[i][i] = 1;
            return;
        }
        float travel = 0, rotation = 0;
        for (int i = 0; i < 3; ++i) {
            const auto &p = previous[i];
            auto &row = delta[i];
            row[3] = p[3];
            for (int j = 0; j < 3; ++j) {
                row[j] = p[0]*v[j][0] + p[1]*v[j][1] + p[2]*v[j][2];
                row[3] -= row[j]*v[j][3];
                float d = row[j] - (i == j);
                rotation += d*d;
            }
            travel += row[3]*row[3];
        }
        cut = rotation > .16f || travel > 64;
    }
    void advance() {
        previous = current;
        known = seen;
        seen = cut = false;
    }
    Pose predict(const Pose &a) const {
        Pose prior;
        for (int i = 0; i < 3; ++i) {
            const auto &r = delta[i];
            for (int j = 0; j < 4; ++j)
                prior[i][j] = r[0]*a[0][j] + r[1]*a[1][j] + r[2]*a[2][j];
            prior[i][3] += r[3];
        }
        return prior;
    }
};

struct History {
    Camera camera;
    struct Entry {
        uint64_t key;
        Pose pose;
        int next;
        bool used;
    };
    struct Table {
        std::array<int, 4096> heads{};
        std::vector<Entry> entries;
        void clear() { heads.fill(0); entries.clear(); }
    };
    Table tables[2];
    int current = 0;
    unsigned last = 0, accepted = 0, attempted = 0, changed = 0;
    void reset() {
        for (auto &t : tables)
            t.clear();
        camera = {};
        last = accepted = attempted = changed = 0;
    }
    void advance(unsigned tick) {
        camera.advance();
        current ^= 1;
        tables[current].clear();
        last = tick;
        accepted = attempted = changed = 0;
    }
    bool interpolate(uint64_t key, const Row *rows, Row *dst, bool world = false, float alpha = .5f) {
        auto &out = tables[current];
        auto &in = tables[1 - current];
        if (out.entries.size() >= 8192)
            return false;
        const unsigned bucket = (key * 11400714819323198485ull) >> 52;
        const Pose pose{rows[0], rows[1], rows[2]};
        out.entries.push_back({key, pose, out.heads[bucket], false});
        out.heads[bucket] = int(out.entries.size());
        ++attempted;
        if (camera.cut || !std::isfinite(distance(pose, pose)))
            return false;
        const bool predict = world && camera.known && camera.seen;
        const auto expected = predict ? camera.predict(pose) : pose;
        Entry *best = nullptr;
        float score = INFINITY;
        int remaining = 32;
        for (int i = in.heads[bucket]; i && remaining--; ) {
            auto &candidate = in.entries[i - 1];
            i = candidate.next;
            if (candidate.used || candidate.key != key)
                continue;
            const float cost = distance(expected, candidate.pose);
            if (cost < score) {
                best = &candidate;
                score = cost;
                if (!cost)
                    break;
            }
        }
        if (!best && !predict)
            return false;
        if (best) {
            best->used = true;
            ++accepted;
        }
        // Adjacent tiles often reuse a material and the same number of
        // vertices. Do not pull an unmatched tile toward its neighbour.
        const auto &prior = predict && (!best || score > 1.f) ? expected : best->pose;
        if (pose == prior)
            return false;
        ++changed;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 4; ++j)
                dst[i][j] = pose[i][j] * alpha + prior[i][j] * (1.f - alpha);
        return true;
    }
    bool continuous(unsigned tick) const {
        return !camera.cut && last && tick == last + 1 && accepted >= 8 && accepted * 3 >= attempted;
    }
};

// The display worker presents an actual scene at every game update. At most
// three additional views precede it. Restart the cadence after a stall.
struct Cadence {
    static constexpr double step = 1001. / 60000;
    double previous = 0;
    static constexpr double period = step * 2;
    static constexpr double spacing(unsigned extra) { return period / (extra + 1); }
    double next(double now, unsigned extra) {
        double target = previous + 2 * step;
        double earliest = now + extra * spacing(extra);
        if (target < earliest - step * .4 || target > earliest + step)
            target = earliest + step * .35;
        previous = target;
        return target;
    }
};
} // namespace enhanced::motion
