// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <memory>

struct TCacheEntry;

namespace enhanced::eagl {
// VI can request the previous buffer or repeat the same field. Never
// let VI lookups extend an allocation's life or guess at an address.
template<class Entry> struct VideoFrames {
    struct Frame {
        std::weak_ptr<Entry> owner;
        const void *image = nullptr;
        unsigned address = 0, tick = 0, epoch = 0;
        std::uint64_t serial = 0;
    };
    std::array<Frame, 3> frames{};
    unsigned next = 0;
    std::uint64_t selected = 0;

    // The epilogue flips three times without drawing. The last Direct
    // copy may still be in the FIFO at release, so select it only on
    // the first reference copy. Pin its immutable resolve across reuse
    // of the guest address, then let the cleared EFB supply black.
    struct Fade {
        unsigned tick = 0, epoch = 0, remaining = 0;
        std::shared_ptr<Entry> source;
    } fade;
    void referenceDraw() {
        if (fade.remaining)
            fade = {};
    }
    void beginFade(unsigned tick, unsigned epoch) { fade = {tick, epoch, 2, {}}; }

    std::shared_ptr<Entry> fadeFrame(unsigned tick, unsigned epoch, bool copyOnly, unsigned &weight) {
        if (!fade.remaining)
            return {};
        if (!copyOnly || tick != fade.tick || epoch != fade.epoch) {
            fade = {};
            return {};
        }
        if (!fade.source) {
            const auto &last = frames[(next - 1) % frames.size()];
            auto entry = last.owner.lock();
            if (!entry || last.epoch != epoch || tick - last.tick > 1 || entry->invalidated ||
                !entry->texture || entry->texture.get() != last.image) {
                fade = {};
                return {};
            }
            fade.source = std::move(entry);
        }
        // GX copy filter weights are in sixty-fourths.
        weight = (64 * fade.remaining + 1) / 3;
        auto source = fade.source;
        if (!--fade.remaining)
            fade = {};
        return source;
    }

    void offer(const std::shared_ptr<Entry> &entry, unsigned tick, unsigned epoch, std::uint64_t serial) {
        for (auto &frame : frames)
            if (frame.address == entry->addr)
                frame = {};
        frames[next++ % frames.size()] = {entry, entry->texture.get(), entry->addr, tick, epoch, serial};
    }

    // Fetch releases the previous content lock before lookup. Present
    // must hold the newly selected lock, even for a repeated VI field.
    std::uint64_t presentation(const std::shared_ptr<Entry> &current) const {
        if (selected && current && current->IsLocked()) {
            for (const auto &frame : frames)
                if (frame.serial == selected && frame.owner.lock() == current &&
                    frame.image == current->texture.get() && !current->invalidated)
                    return selected;
        }
        return 0;
    }

    // Partial requests, guest writes and aliases belong to the reference
    // lookup. It can stitch images and invalidate changed memory as usual.
    std::shared_ptr<Entry> find(unsigned address, unsigned width, unsigned height, unsigned stride,
                                unsigned tick, unsigned epoch, unsigned &source) {
        selected = 0;
        for (const auto &frame : frames) {
            if (frame.address != address || frame.epoch != epoch || tick - frame.tick > 2)
                continue;
            auto entry = frame.owner.lock();
            if (!entry || !entry->texture || entry->texture.get() != frame.image ||
                entry->addr != address || entry->native_width != width || entry->native_height != height ||
                entry->memory_stride != stride || !entry->is_xfb_copy || entry->is_xfb_container ||
                entry->invalidated || entry->pending_efb_copy || entry->may_have_overlapping_textures ||
                entry->reference_changed || entry->IsLocked() || entry->hash != entry->CalculateHash())
                return {};
            selected = frame.serial;
            source = frame.tick;
            return entry;
        }
        return {};
    }
};

inline auto &videoFrames() {
    static thread_local VideoFrames<TCacheEntry> frames;
    return frames;
}
} // namespace enhanced::eagl
