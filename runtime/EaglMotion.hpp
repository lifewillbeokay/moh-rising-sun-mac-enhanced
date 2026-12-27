// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglEffects.hpp"
#include "Motion.hpp"
#include <cstdlib>

namespace enhanced::eagl {
// Work from completed GPU time, never CPU submission time. Keep the
// requested raster on light scenes. Under pressure, try 3x before
// fitting to the actual screen. Do not oscillate on a single long draw.
struct Supersampling {
    enum Step { Selected, Three, Window } step = Selected;
    unsigned late{}, clear{}, backoff{};

    void completed(unsigned us, unsigned views, Step used, unsigned width, unsigned full) {
        // Up to two in-flight submissions can still use the previous step.
        if (!us || !width || !full || used != step || views > 1)
            return;
        const unsigned pair = views ? us : us * 2;
        late = pair > 26500 ? late + 1 : 0;
        if (late >= 2 && step != Window) {
            step = step == Selected && full > 1920 ? Three : Window;
            late = clear = 0;
            return;
        }
        if (step == Selected)
            return;
        if (step == Window && views && us > 32000)
            backoff = 3;
        // Estimate the next larger raster conservatively. Demand half
        // a second of spare time before restoring more supersampling.
        const unsigned next = step == Window && full > 1920 ? 1920 : full;
        const bool spare = uint64_t(pair) * next * next < uint64_t(23500) * width * width;
        clear = spare ? clear + 1 : 0;
        if (clear >= 15) {
            *this = {};
            if (next != full)
                step = Three;
        }
    }

    Surface fit(Surface full, motion::Picture screen, unsigned tick, unsigned epoch) const {
        // The VI labels an image at scan-out, up to one update ahead
        // of the draw list. Reject stale layouts after pauses or restores.
        const auto age = int64_t(tick) - screen.tick;
        if (step == Selected || age < -1 || age > 2 || screen.epoch != epoch ||
            !screen.width || !screen.height || screen.width >= full.width || screen.height >= full.height ||
            full.width * 7 != full.height * 10)
            return full;
        // Preserve 640:448, the sample count and at least one raster
        // pixel per visible pixel in both dimensions. Never go below 2x.
        const auto unit = std::max({step == Three ? 96u : 64u,
                                    (screen.width + 19) / 20, (screen.height + 13) / 14});
        if (unit * 20 >= full.width)
            return full;
        return {unit * 20, unit * 14, full.samples, full.trueColor};
    }
};

// A real 60 Hz update has no optional view to drop. The immediate display
// path has no worker layout either. Adjust only the private scene raster,
// keeping the requested dimensions for scan-out and framebuffer feedback.
struct Native60Raster {
    struct Sample {
        unsigned generation{}, width{};
    };
    unsigned tick{}, epoch{}, generation{}, width{}, late{}, clear{};

    void start(unsigned update, unsigned motionEpoch, unsigned selected) {
        if (update && (!tick || update != tick + 1 || motionEpoch != epoch)) {
            // Discard measurements still in flight before a restore or a
            // timing change, even if the new scene uses the same width.
            ++generation;
            width = selected;
            late = clear = 0;
        }
        tick = update;
        epoch = motionEpoch;
    }

    Surface fit(Surface full) const {
        if (!tick || width < 1280 || width >= full.width || full.width * 7 != full.height * 10)
            return full;
        return {width, width * 7 / 10, full.samples, full.trueColor};
    }

    void completed(unsigned us, Sample used, unsigned selected) {
        if (!tick || used.generation != generation || !us || used.width != width || selected <= 1280)
            return;
        // Leave time for final composition inside 16.68 ms. Ignore a
        // single spike. Under sustained heavy load skip the 3x trial.
        late = us > 13000 ? late + 1 : 0;
        if (late >= 2 && width > 1280) {
            width = width > 1920 && us < 22000 ? 1920 : 1280;
            late = clear = 0;
            return;
        }
        if (width >= selected)
            return;
        // Require half a second of spare time at the *next* pixel count.
        const auto next = std::min(selected, width + 640);
        const bool spare = uint64_t(us) * next * next < uint64_t(11500) * width * width;
        clear = spare ? clear + 1 : 0;
        if (clear >= 30) {
            width = next;
            late = clear = 0;
        }
    }
};

// The game owns the final pose. Keep only the changes needed to re-render
// the same native draw list at earlier points in this frame interval.
struct ViewHistory {
    struct Move {
        unsigned draw, slot;
        Matrix previous;
    };
    static constexpr unsigned Model = skin::Slots, Texture = Model + 1;
    struct Scroll {
        uint64_t key;
        uintptr_t image;
        unsigned tick;
        float u, v, du, dv;
    };
    std::vector<Scroll> scrolls;
    motion::History history;
    ObjectHistory objects;
    EffectHistory effects;
    std::vector<Move> moves;
    unsigned tick = 0, limit = 0, fogQuads = 0;
    unsigned costUs = 0, pairUs = 0, pairCooldown = 0;
    bool pairOverrun = false, panel60 = false;
    bool shortQueue = [] {
        const char *value = std::getenv("RISING_SUN_SHORT_QUEUE");
        return value && value[0] == '1' && !value[1];
    }();
    std::array<unsigned, 4> singles{};
    motion::RefreshDrift drift;
    Supersampling sampling;

    void start(unsigned update, unsigned hz) {
        moves.clear();
        fogQuads = 0;
        const bool reset = !hz || !update || !history.last || update != history.last + 1;
        objects.start(reset);
        effects.start(reset);
        if (reset) {
            history.reset();
            scrolls.clear();
            pairUs = 0;
            pairCooldown = 0;
            singles = {};
            drift = {};
            sampling = {};
            pairOverrun = false;
        }
        tick = update;
        panel60 = hz == 60;
        limit = hz && update ? motion::extraViews(hz) : 0;
    }

    // A static camera can still see continuously scrolling materials.
    // Require the same draw, image and lens for three consecutive updates.
    // Step changes, wraps, atlas jumps and rotation keep the current UVs.
    void scroll(unsigned index, uint64_t key, uintptr_t image, const Layer &layer) {
        if (!image || index >= 8192 || layer.sampler.u != 1 || layer.sampler.v != 1)
            return;
        auto basis = layer.uv;
        const float u = std::exchange(basis[3], 0.f), v = std::exchange(basis[7], 0.f);
        if (basis != immediate::Identity || !std::isfinite(u) || !std::isfinite(v))
            return;
        if (index >= scrolls.size())
            scrolls.resize(index + 1);
        auto &last = scrolls[index];
        const bool match = last.key == key && last.image == image && last.tick + 1 == tick;
        const float du = match ? u - last.u : 0, dv = match ? v - last.v : 0;
        const float step = std::max(std::abs(du), std::abs(dv));
        if (step > 0 && step <= 1.f / 32 && std::abs(du - last.du) <= step * .001f &&
            std::abs(dv - last.dv) <= step * .001f) {
            basis[3] = last.u;
            basis[7] = last.v;
            moves.push_back({index, Texture, basis});
        }
        last = {key, image, tick, u, v, du, dv};
    }

    void record(unsigned index, const Mesh &mesh, const Draw &d, const Skeleton *actor, Bytes ram,
                uintptr_t image = 0, const SkinBounds *bounds = nullptr) {
        // Transient quads have separate vertex history. Never move HUD
        // elements, update the game camera or run simulation twice.
        if (!limit || d.orthographic || d.method == ParticleVertex ||
            d.method == immediate::Gouraud || d.method == immediate::Textured ||
            d.method == immediate::Font || !mesh.src.size || mesh.slots > skin::Slots)
            return;
        // Unrecognised callers still draw at the actual pose. Never
        // pair an anonymous limb by proximity to a different character.
        if (actor && !d.motionOwner && actorMethod(d.method))
            return;
        auto &camera = history.camera;
        constexpr unsigned view = guest::GlobalView - Base;
        if (!camera.seen && ram.size() >= view + sizeof(guest::Matrix4)) {
            motion::Pose basis;
            for (unsigned i = 0; i < 3; ++i)
                for (unsigned j = 0; j < 4; ++j) {
                    uint32_t word;
                    std::memcpy(&word, ram.data() + view + guest::viewCell(i, j), sizeof(word));
                    basis[i][j] = std::bit_cast<float>(__builtin_bswap32(word));
                }
            camera.observe(basis);
        }

        // Use the authored strip, attributes, material and lens as identity.
        // A backing Metal buffer can be reallocated between two instances.
        uint64_t key = mesh.src.address;
        auto mix = [&](unsigned value) { key = (key ^ value) * 0x100000001b3ull; };
        mix(mesh.src.size);
        mix(mesh.src.bases[0]);
        mix(mesh.vertices);
        mix(d.method);
        mix(d.block);
        for (unsigned i = 0; i < d.count; ++i)
            mix(d.layers[i].image.address);
        for (float value : d.projection)
            mix(std::bit_cast<unsigned>(value));

        if (!actor || !mesh.src.format.skinned || !bounds || !bounds->signature)
            bounds = nullptr;
        if (bounds)
            key ^= bounds->signature;

        auto track = [&](unsigned slot, const Matrix &matrix) {
            if (d.motionOwner) {
                objects.add(d.motionOwner, actor != nullptr || d.attachment, key, index, slot, matrix,
                            bounds && bounds->slots[slot].count ? &bounds->slots[slot] : nullptr);
                return;
            }
            auto pose = std::bit_cast<motion::Pose>(matrix);
            motion::Pose prior;
            if (history.interpolate(key ^ slot, pose.data(), prior.data(), false, 0.f))
                moves.push_back({index, slot, std::bit_cast<Matrix>(prior)});
        };
        if (actor) {
            for (unsigned slot = 0; slot < mesh.slots; ++slot)
                track(slot, actor->rows[slot]);
        } else {
            track(Model, d.model);
            if (d.block == 3 && d.count == 1 && (d.method == 0x801b7e68 || d.method == 0x801c22cc))
                scroll(index, key, image, d.layers[0]);
        }
    }

    // Use completed GPU intervals only. Leave room for the screen pass and
    // audio. Account for independent views and shared passes separately.
    void timing(unsigned us, unsigned views, bool shared = false) {
        // A 30 ms target reserves headroom inside the game's 33.37 ms
        // update. Use it for one late pair. Back off after two consecutive
        // overruns or immediately if a pair takes a whole game update.
        if (shared || views)
            singles = {};
        if (shared) {
            pairUs = views == 1 ? us : 0;
            if (us >= 33333 || (pairOverrun && us > 30000))
                pairCooldown = 6;
            pairOverrun = us > 30000;
            return;
        }
        pairOverrun = false;
        pairUs = 0;
        unsigned perView = us / (views + 1);
        costUs = std::max(perView, (costUs * 7 + perView) / 8);
        // A brief spike can otherwise hold back the next few dozen
        // updates. Once four full single views have completed, the
        // slowest of those gives a fresh upper bound. Never infer this
        // from a shared pair, which only shades some effects once.
        if (!views) {
            std::rotate(singles.begin(), singles.begin() + 1, singles.end());
            singles.back() = us;
            if (singles.front())
                costUs = std::min(costUs, *std::max_element(singles.begin(), singles.end()));
        }
    }
    // A few hundred overlapping smoke quads can exhaust the two-view
    // budget. Once even a complete pair fits the single-view allowance,
    // retry independent motion instead of holding a stale smoke estimate.
    bool denseFog() const { return panel60 && fogQuads >= 256; }
    unsigned independentUs() const {
        return denseFog() && pairUs && !pairCooldown ? std::min(costUs, pairUs) : costUs;
    }
    bool shareFog() const { return denseFog() && independentUs() > 15000; }
    unsigned finish(bool complete, bool verify = false, bool shareable = false, bool fitted = false) {
        const bool waiting = pairCooldown != 0;
        if (waiting)
            --pairCooldown;
        if (complete && limit)
            objects.finish(history, moves);
        const bool moving = complete && limit && effects.finish(history.camera);
        const bool paired = complete && limit && (moving || !moves.empty()) && history.continuous(tick);
        if (!complete || !limit || history.camera.cut)
            scrolls.clear();
        if (complete && limit)
            history.advance(tick);
        else
            history.reset();
        if (!paired || (!verify && !costUs))
            return 0;
        if (fitted && sampling.backoff) {
            --sampling.backoff;
            return 0;
        }
        // Spread this update across three fresh images when two would
        // leave a refresh empty. Keep the ordinary cadence for heavy
        // scenes, deterministic comparisons and other panel rates.
        const bool room = fitted ? false : shareable ? pairUs && pairUs + costUs <= 27500 && costUs <= 20000
                                    : costUs <= 8500;
        if (!verify && !waiting && panel60 && play::session && play::session->presentation == motion::Native) {
            const auto latest = motion::lastPair.load(std::memory_order_relaxed);
            // Leave at least 9 ms of the game update free. A shared
            // pass needs its own completed measurement for the pair.
            const bool shorten = shortQueue && !sampling.backoff &&
                (shareable ? pairUs && pairUs < 24000 : independentUs() < 12000);
            switch (drift.adjust(latest, tick, play::session->motionEpoch, room, shorten)) {
            case motion::RefreshDrift::Trim: return 0;
            case motion::RefreshDrift::Add: return 2;
            case motion::RefreshDrift::Keep: break;
            }
        }
        // A shared pass shades the large billboards once. Probe it when
        // a single view leaves at least a third of the GPU budget free.
        if (fitted)
            return 1;
        if (shareable && !verify && limit == 1)
            return !waiting && costUs <= 20000;
        unsigned count = limit;
        while (!verify && count && independentUs() > 30000 / (count + 1))
            --count;
        return count;
    }
    static Matrix at(const Matrix &from, const Matrix &to, float phase) {
        Matrix result;
        for (unsigned j = 0; j < result.size(); ++j)
            result[j] = from[j] * (1.f - phase) + to[j] * phase;
        return result;
    }
};
} // namespace enhanced::eagl
