// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Play.hpp"
#include "RenderLayout.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace enhanced::skin {
namespace guest = layout::render;

inline bool enabled() {
    static const bool on = !std::getenv("RISING_SUN_NO_NATIVE_RENDERER") &&
                           !std::getenv("RISING_SUN_NO_NATIVE_SKINNING");
    return on;
}

// The two GR8E69 skin material blocks use a ten-entry matrix palette.
// Each 16-byte weight record packs three bone indices into the low bytes
// of its floats. The fractional bits are significant even after indexing.
constexpr unsigned Slots = 10;
using Row = std::array<float, 4>;
using Matrix = std::array<Row, 4>;
using Poses = std::array<Row, Slots * 3>;
struct Slot {
    Row weights;
    Matrix bones[3];
};
struct alignas(16) Packet {
    unsigned count, blended, tween;
    float fraction;
    Matrix transform;
    Slot slots[Slots];
    Poses previous;
};
static_assert(sizeof(Packet) == 2640 && sizeof(Packet) <= 4096);

inline bool matrix(play::Memory mem, uint32_t p, Matrix &result) {
    if (!mem.contains(p, sizeof(guest::Matrix4)))
        return false;
    for (auto &row : result) {
        for (auto &v : row) {
            v = mem.number(p);
            if (!(std::abs(v) < 1e6f))
                return false;
            p += sizeof(float);
        }
    }
    return true;
}

inline bool unpack(play::Memory mem, uint32_t records, unsigned count, uint32_t palette,
                   uint32_t model, Packet &p) {
    if (!mem.ram || !count || count > Slots ||
        !mem.contains(records, count * sizeof(guest::SkinWeights)) ||
        !mem.contains(palette, sizeof(guest::Matrix4)) || !matrix(mem, model, p.transform))
        return false;
    p.count = count;
    p.blended = p.tween = 0;
    p.fraction = 1;
    for (unsigned i = 0; i < count; ++i, records += sizeof(guest::SkinWeights)) {
        auto &slot = p.slots[i];
        // A packed index alone can be a subnormal. Reading its bits avoids
        // depending on the host thread's floating-point flush-to-zero mode.
        const bool multiple = (mem.word(records + offsetof(guest::SkinWeights, packed[1])) & 0x7fffffff) != 0;
        slot.weights = {1, 0, 0, multiple ? 1.f : 0.f};
        float sum = 0;
        for (unsigned j = 0; j < (multiple ? 3u : 1u); ++j) {
            const auto address = records + offsetof(guest::SkinWeights, packed) + j * sizeof(guest::Word);
            const auto index = mem.word(address) & 255;
            if (!matrix(mem, palette + index * sizeof(guest::Matrix4), slot.bones[j]))
                return false;
            if (multiple) {
                float w = mem.number(address);
                if (!(w >= 0 && w <= 1.001f))
                    return false;
                sum += slot.weights[j] = w;
            }
        }
        if (multiple) {
            if (std::abs(sum - 1) > 0.002f)
                return false;
            ++p.blended;
        }
    }
    return true;
}

// At function return the final upload is split between the FIFO ring and
// its partial 32-byte gather line. Take an immutable copy without flushing,
// advancing the read pointer or modifying guest graphics state.
inline bool tail(const unsigned char *ram, uint32_t base, uint32_t last, uint32_t write,
                 const unsigned char *gather, unsigned spill, void *out, unsigned bytes) {
    if (!ram || !gather || spill >= 32 || base > write || write > last ||
        last > 0x1800000 - 32 || ((base | last | write) & 31) || bytes < spill)
        return false;
    const auto end = last + 32;
    if (bytes - spill > end - base)
        return false;
    auto *p = static_cast<unsigned char *>(out);
    const auto suffix = std::min(bytes - spill, write - base);
    const auto prefix = bytes - spill - suffix;
    std::memcpy(p, ram + end - prefix, prefix);
    std::memcpy(p + prefix, ram + write - suffix, suffix);
    std::memcpy(p + prefix + suffix, gather, spill);
    return true;
}

constexpr unsigned RecordBytes = 5 + 48 + 5 + 36;
inline bool uploaded(const unsigned char *src, unsigned count, Poses &out) {
    if (!count || count > Slots)
        return false;
    for (unsigned i = 0; i < count; ++i, src += RecordBytes) {
        // XF position write of 12 words followed by the same three rows
        // without translation for the normal matrix.
        constexpr unsigned char pos[]{0x10, 0, 11, 0}, nrm[]{0x10, 0, 8, 4};
        if (std::memcmp(src, pos, 4) || src[4] != 12 * i ||
            std::memcmp(src + 53, nrm, 4) || src[57] != 9 * i)
            return false;
        for (unsigned j = 0; j < 3; ++j) {
            const auto *row = src + 5 + j * 16;
            if (std::memcmp(row, src + 58 + j * 12, 12))
                return false;
            for (unsigned k = 0; k < 4; ++k) {
                uint32_t word;
                std::memcpy(&word, row + 4 * k, 4);
                word = __builtin_bswap32(word);
                float &v = out[i * 3 + j][k];
                std::memcpy(&v, &word, 4);
                if (!std::isfinite(v))
                    return false;
            }
        }
    }
    return true;
}

struct Pending {
    Poses rows;
    Packet input;
    uint32_t records, tick;
};

struct History {
    struct Entry {
        uint32_t tick, key, count;
        Poses rows;
    };
    // A mesh may be instanced. Reject a camera cut, a missing part or a
    // discontinuity for the whole palette, never just one joint.
    Entry entries[256]{};
    unsigned head = 0;
    void advance(Pending &p, unsigned tick) {
        auto &packet = p.input;
        packet.tween = 0;
        float best = 1e10f;
        Entry *match = nullptr;
        for (auto &old : entries) {
            if (old.key != p.records || old.count != packet.count || old.tick + 1 != tick)
                continue;
            float score = 0;
            for (unsigned i = 0; i < packet.count * 3; ++i) {
                const auto &a = p.rows[i], &b = old.rows[i];
                const float distance = std::abs(a[3] - b[3]);
                const float extent = 2 + .2f * std::abs(p.rows[(i / 3) * 3 + 2][3]);
                float rotation = 0;
                for (unsigned j = 0; j < 3; ++j)
                    rotation += (a[j] - b[j]) * (a[j] - b[j]);
                if (distance > extent || rotation > .16f) {
                    score = 1e10f;
                    break;
                }
                score += distance + rotation;
            }
            if (score < best) {
                best = score;
                match = &old;
            }
        }
        if (match) {
            packet.tween = best > 0;
            packet.previous = match->rows;
            match->count = 0; // do not give the same prior pose to another actor
        }
        entries[head++ % std::size(entries)] = {tick, p.records, packet.count, p.rows};
    }
};

struct Queue {
    Pending entries[64]{};
    unsigned head = 0, count = 0, tick = 0, epoch = 0;
    unsigned uploads = 0, rejected = 0, hits = 0, misses = 0, blends = 0, indices = 0, poses = 0;
    History history;
    void sync(unsigned step, unsigned generation) {
        if (generation != epoch || step < tick || !step || step - tick > 1) {
            count = head = 0;
            for (auto &e : history.entries)
                e.count = 0;
        }
        tick = step;
        epoch = generation;
    }
    void push() {
        auto &item = entries[head];
        item.tick = tick;
        history.advance(item, tick);
        head = (head + 1) % std::size(entries);
        if (count < std::size(entries))
            ++count;
        ++uploads;
    }
    template<class C> const Packet *find(const C &v) const {
        for (unsigned i = 0; i < count; ++i) {
            const auto &p = entries[(head + std::size(entries) - 1 - i) % std::size(entries)];
            if (tick - p.tick > 1 || !p.input.count || p.input.count > Slots ||
                std::memcmp(p.rows.data(), v.transformmatrices.data(), p.input.count * 3 * sizeof(Row)))
                continue;
            bool valid = true;
            for (unsigned j = 0; j < p.input.count * 3; ++j)
                if (std::memcmp(&p.rows[j], &v.normalmatrices[j], 3 * sizeof(float))) {
                    valid = false;
                    break;
                }
            if (valid)
                return &p.input;
        }
        return nullptr;
    }
};

// The single-threaded CPU/GX path shares this bounded queue. A split worker
// sees its own empty queue and safely uses the original uploaded matrices.
inline thread_local Queue queue{};

template<class System> void capture(System *system) {
    auto *s = play::session;
    if (!s || !s->single || !s->logical || s->pausedView)
        return;
    auto &cpu = system->GetPPCState();
    auto &memory = system->GetMemory();
    play::Memory m{memory.GetRAM()};
    if (!m.ram || memory.GetRamSizeReal() < 0x1800000 || cpu.m_enable_dcache ||
        cpu.Exceptions || !m.contains(cpu.gpr[27], sizeof(guest::PCode::parameters)))
        return;
    const auto params = m.word(cpu.gpr[27] + offsetof(guest::PCode, parameters));
    if (!m.contains(params, 4 * sizeof(guest::Parameter)))
        return;
    const auto n = m.word(params + guest::parameterCountOffset(2));
    const auto records = m.word(params + guest::parameterValueOffset(2));
    const auto palette = m.word(params + guest::parameterValueOffset(1));
    const auto model = m.word(params + guest::parameterValueOffset(3));
    // r3 has advanced by the number of records, r4 is the write port and
    // the palette and transform pointers in r5/r6 survive both EAGL calls.
    constexpr unsigned stride = sizeof(guest::SkinWeights);
    if (!n || n > Slots || cpu.gpr[3] != records + n * stride ||
        cpu.gpr[4] != 0xcc008000 || cpu.gpr[5] != palette || cpu.gpr[6] != model)
        return;
    auto &q = queue;
    q.sync(s->logical, s->motionEpoch);
    auto &item = q.entries[q.head];
    // Reusing the oldest entry must invalidate it even if capture fails.
    if (q.count == std::size(q.entries))
        --q.count;
    item.records = records;
    auto &fifo = system->GetProcessorInterface();
    unsigned char data[RecordBytes * Slots];
    const auto spill = uintptr_t(cpu.gather_pipe_ptr) - uintptr_t(cpu.gather_pipe_base_ptr);
    if (spill >= 32 ||
        !tail(m.ram, fifo.m_fifo_cpu_base, fifo.m_fifo_cpu_end, fifo.m_fifo_cpu_write_pointer,
              cpu.gather_pipe_base_ptr, unsigned(spill), data, RecordBytes * n) ||
        !uploaded(data, n, item.rows) || !unpack(m, records, n, palette, model, item.input)) {
        ++q.rejected;
        return;
    }
    q.push();
}
} // namespace enhanced::skin
