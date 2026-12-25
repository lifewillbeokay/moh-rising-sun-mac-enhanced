// SPDX-License-Identifier: GPL-3.0-or-later
#include "Batch.hpp"
#include <algorithm>
#include <cassert>
#include <vector>

using namespace enhanced::batch;
using Row = std::array<float, 4>;
struct MockShader {
    struct {
        uint32_t components, vertex_stride, vertex_offset_posmtx;
        std::array<Row, 64> transformmatrices;
        std::array<Row, 32> normalmatrices;
        std::array<Row, 6> posnormalmatrix;
    } constants;
    bool dirty = false;
};

void check(unsigned stride) {
    assert(!pending.count && !paletteSize() && !pending.canJoin());
    MockShader vs{};
    auto &c = vs.constants;
    for (unsigned i = 0; i < 6; ++i)
        c.posnormalmatrix[i].fill(i + 0.5f);
    c.components = 0xa400;
    c.vertex_stride = stride / 4;
    c.vertex_offset_posmtx = 17;
    const auto original = c;
    {
        Upload empty(vs, 0xa402);
        assert(!paletteSize() && !vs.dirty);
    }
    // Arbitrary payload bits, including NaNs, signed zero and denormals.
    std::array<uint32_t, 12> words{0x80000000, 0x7fc00100, 1, 0x7f800000};
    std::array<Matrix, Capacity> expected{};
    for (unsigned i = 0; i < scratch.size(); ++i)
        scratch[i] = uint8_t(i * 103 + 87);

    {
        EndDraw end;
        for (unsigned i = 0; i < Capacity; ++i) {
            words[3] += 3;
            std::memcpy(expected[i].data(), words.data(), sizeof(Matrix));
            for (unsigned count : {0U, 1U, 3U, 14U, unsigned(MaxVertices)}) {
                std::vector<uint8_t> dst((stride + 4) * count + 2, 0xa5);
                pending.append(dst.data() + 1, count, stride, expected[i].data());
                assert(dst.front() == 0xa5 && dst.back() == 0xa5);
                assert(pending.count == i + unsigned(count != 0));
                for (unsigned k = 0; k < count; ++k) {
                    const auto *v = dst.data() + 1 + k * (stride + 4);
                    assert(!std::memcmp(v, scratch.data() + k * stride, stride));
                    assert(v[stride] == i * 3);
                    assert(!(v[stride + 1] | v[stride + 2] | v[stride + 3]));
                }
            }
            assert(pending.canJoin() == (i + 1 < Capacity));
            pending.boundary();
            pending.boundary();
            assert(pending.vertices == 0 && pending.count == i + 1);
        }

        {
            Upload upload(vs, 0xa402);
            assert(c.components == 0xa402 && c.vertex_stride == stride / 4 + 1);
            assert(c.vertex_offset_posmtx == stride / 4);
            assert(vs.dirty && paletteSize() == Capacity);
            vs.dirty = false;
            for (unsigned i = 0; i < Capacity; ++i) {
                assert(!std::memcmp(&c.transformmatrices[i * 3], &expected[i], sizeof(Matrix)));
                assert(!std::memcmp(&c.normalmatrices[i * 3], &c.posnormalmatrix[3], sizeof(Matrix)));
            }
            for (unsigned i = 3 * Capacity; i < 64; ++i)
                assert(c.transformmatrices[i] == original.transformmatrices[i]);
            for (unsigned i = 3 * Capacity; i < 32; ++i)
                assert(c.normalmatrices[i] == original.normalmatrices[i]);
        }
        assert(vs.dirty && !paletteSize());
        assert(!std::memcmp(&c, &original, sizeof(c)));
    }
    assert(!pending.count && !pending.vertices);
}

void checkState() {
    for (bool loading : {false, true}) {
        refreshFormat = false;
        Matrix matrix{};
        std::array<uint8_t, 3 * 40> dst{};
        pending.append(dst.data(), 3, 36, matrix.data());
        int flushed = 0;
        auto flush = [&] {
            EndDraw end;
            ++flushed;
            assert(!refreshFormat && pending.count == 1 && pending.vertices == 3);
        };
        stateBoundary(loading, flush);
        stateBoundary(loading, flush);
        assert(flushed == 1 && !pending.count && !pending.vertices);
        assert(refreshFormat == loading && !paletteSize());
    }
}

int main(int argc, char **) {
    checkState();
    assert(enabled() == (argc == 1));
    for (unsigned stride : {36U, 44U, 52U}) {
        assert(world(stride, 3, 0x3c921780, 4));
        assert(!world(stride, 3, 0x3c921781, 4));
        assert(!world(stride, 3, 0x3c921780, 5));
        assert(!world(stride, 3, 0, 2));
        assert(!world(stride, -1, 0x3c921780, 2));
        assert(!world(stride, 2, 0x3c921780, 2));
        assert(world(stride, MaxVertices, 0x3c921780, 2));
        assert(!world(stride, MaxVertices + 1, 0x3c921780, 2));
        check(stride);
    }
    for (unsigned base : {120U, 132U, 144U, 240U}) {
        assert(textureMatrix(base, 12) && textureMatrix(base, 8));
        assert(!textureMatrix(base - 1, 12) && !textureMatrix(base, 16));
    }
    assert(!textureMatrix(0, 12) && !textureMatrix(1024, 12));
    assert(!world(24, 3, 0x3c921780, 1));
}
