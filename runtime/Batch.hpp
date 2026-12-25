// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace enhanced::batch {
// GR8E69's world draws use one position/normal matrix at row 0 and texture
// matrices at rows 30, 33, 36 and 60. Reserve rows 0..29 only in the native
// shader upload. The normal selector has just five bits.
constexpr unsigned Capacity = 10;
using Matrix = std::array<float, 12>;
inline bool enabled() {
    static const bool on = !std::getenv("RISING_SUN_NO_BATCH_OPT");
    return on;
}
constexpr int MaxVertices = 256;
constexpr bool world(unsigned stride, int count, unsigned matrixA, unsigned texgens) {
    return count >= 3 && count <= MaxVertices && (stride == 36 || stride == 44 || stride == 52) &&
           matrixA == 0x3c921780 && texgens <= 4;
}

constexpr bool textureMatrix(unsigned base, unsigned words) {
    return (base == 120 || base == 132 || base == 144 || base == 240) &&
           (words == 8 || words == 12);
}

// The Metal stream uses write-combined memory. Never read it back. Load
// into CPU scratch (including the loader's SIMD overrun) and write once.
alignas(16) inline std::array<uint8_t, MaxVertices * 52 + 16> scratch;
template <unsigned Stride>
inline void appendIndex(uint8_t *dst, const uint8_t *src, unsigned count, uint8_t row) {
    for (unsigned i = 0; i < count; ++i) {
        std::memcpy(dst, src, Stride);
        dst[Stride] = row;
        dst[Stride + 1] = dst[Stride + 2] = dst[Stride + 3] = 0;
        src += Stride;
        dst += Stride + 4;
    }
}

struct Palette {
    std::array<Matrix, Capacity> position;
    unsigned count = 0, vertices = 0;
    void reset() { count = vertices = 0; }
    bool canJoin() const { return count && count < Capacity; }
    void boundary() { vertices = 0; }
    void append(uint8_t *dst, unsigned loaded, unsigned stride, const float *matrix) {
        if (!loaded)
            return;
        assert(loaded <= MaxVertices && (stride == 36 || stride == 44 || stride == 52));
        if (!vertices) {
            assert(count < Capacity);
            std::memcpy(position[count].data(), matrix, sizeof(Matrix));
            ++count;
        }
        const uint8_t row = (count - 1) * 3;
        switch (stride) {
        case 36: appendIndex<36>(dst, scratch.data(), loaded, row); break;
        case 44: appendIndex<44>(dst, scratch.data(), loaded, row); break;
        case 52: appendIndex<52>(dst, scratch.data(), loaded, row); break;
        }
        vertices += loaded;
    }
};

// Owned by the GX decoder. A direct matrix write may close the preceding
// group, but only the next primitive consumes a slot. Any real flush clears
// the palette, including buffer rollover and skipped draws.
inline Palette pending{};
inline bool directWrite = false;
inline unsigned bound = 0;
inline unsigned paletteSize() { return bound; }
inline bool refreshFormat = false;
struct EndDraw {
    ~EndDraw() { pending.reset(); }
};

// Complete any pending work before saving EFB contents or replacing guest
// registers. A loaded state's vertex shader metadata can differ even when
// the first incoming primitive happens to reuse the previous native format.
template <class Flush> void stateBoundary(bool loading, Flush flush) {
    if (pending.count)
        flush();
    if (loading) {
        pending.reset();
        refreshFormat = true;
    }
}

// The indexed and shared shader paths perform identical dot products.
// Copy bit patterns without rebasing positions or doing any CPU transforms.
// Normals are shared because only direct position writes can join a batch.
// Force a new upload after restoration, even if the next draw has no XF writes.
template <class Manager> class Upload {
    Manager &manager;
    std::array<Matrix, Capacity> oldPosition, oldNormal;
    uint32_t oldComponents, oldStride, oldOffset;
public:
    explicit Upload(Manager &vs, uint32_t components) : manager(vs) {
        if (!pending.count)
            return;
        auto &c = manager.constants;
        // Keep serialized shader state in the original format. Offsets and
        // stride use words, and the appended attribute occupies one word.
        oldComponents = c.components;
        oldStride = c.vertex_stride;
        oldOffset = c.vertex_offset_posmtx;
        c.components = components;
        c.vertex_offset_posmtx = oldStride;
        c.vertex_stride = oldStride + 1;
        const auto bytes = pending.count * sizeof(Matrix);
        std::memcpy(oldPosition.data(), c.transformmatrices.data(), bytes);
        std::memcpy(oldNormal.data(), c.normalmatrices.data(), bytes);
        std::memcpy(c.transformmatrices.data(), pending.position.data(), bytes);
        for (unsigned i = 0; i < pending.count; ++i)
            std::memcpy(&c.normalmatrices[3 * i], &c.posnormalmatrix[3], sizeof(Matrix));
        manager.dirty = true;
        bound = pending.count;
    }
    Upload(const Upload &) = delete;
    ~Upload() {
        if (!bound)
            return;
        auto &c = manager.constants;
        c.components = oldComponents;
        c.vertex_stride = oldStride;
        c.vertex_offset_posmtx = oldOffset;
        const auto bytes = bound * sizeof(Matrix);
        std::memcpy(c.transformmatrices.data(), oldPosition.data(), bytes);
        std::memcpy(c.normalmatrices.data(), oldNormal.data(), bytes);
        manager.dirty = true;
        bound = 0;
    }
};
} // namespace enhanced::batch
