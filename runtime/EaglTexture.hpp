// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglDraw.hpp"
#include <span>

namespace enhanced::eagl::texture {
using Data = std::span<const uint8_t>;
struct Level {
    unsigned width, height, paddedWidth, paddedHeight, tileWidth, tileHeight, tileBytes;
    unsigned bytes() const { return paddedWidth / tileWidth * (paddedHeight / tileHeight) * tileBytes; }
};

// Dimensions and pitch after padding to the authored tile size. A mip
// smaller than one tile still consumes the whole tile.
inline Level level(const Image &img, unsigned index) {
    unsigned w = std::max(1u, img.width >> index), h = std::max(1u, img.height >> index);
    const auto f = img.format;
    const bool nibble = f == 0 || f == 8 || f == 14;
    const unsigned x = nibble || f == 1 || f == 2 || f == 9 ? 8 : 4;
    const unsigned y = nibble ? 8 : 4;
    return {w, h, (w + x - 1) & ~(x - 1), (h + y - 1) & ~(y - 1), x, y, f == 6 ? 64u : 32u};
}

struct Input {
    Data tiles, palette;
    explicit operator bool() const { return !tiles.empty(); }
};
inline Input source(const Image &img, Data ram) {
    if (!img.valid())
        return {};
    size_t length = 0;
    for (unsigned i = 0; i < img.levels; ++i)
        length += level(img, i).bytes();
    const auto colors = 2 * img.colors;
    if (uint64_t(img.address) + length > ram.size() || uint64_t(img.palette) + colors > ram.size())
        return {};
    return {ram.subspan(img.address, length), ram.subspan(img.palette, colors)};
}

constexpr uint32_t rgba(unsigned r, unsigned g, unsigned b, unsigned a = 255) {
    return r | (g << 8) | (b << 16) | (a << 24);
}
constexpr unsigned expand5(unsigned v) { return (v << 3) | (v >> 2); }
constexpr uint32_t color(unsigned n, unsigned fmt) {
    if (fmt == 0) {
        const auto i = n & 255;
        return rgba(i, i, i, n >> 8);
    }
    if (fmt == 1) {
        const auto g = (n >> 5) & 63;
        return rgba(expand5(n >> 11), (g << 2) | (g >> 4), expand5(n & 31));
    }
    if (n & 0x8000)
        return rgba(expand5((n >> 10) & 31), expand5((n >> 5) & 31), expand5(n & 31));
    const auto a = n >> 12;
    return rgba(((n >> 8) & 15) * 17, ((n >> 4) & 15) * 17, (n & 15) * 17,
                (a << 5) | (a << 2) | (a >> 1));
}

inline unsigned word(const uint8_t *p) { return p[0] * 256u + p[1]; }
inline void cmpr(const uint8_t *block, uint32_t *dst, unsigned pitch) {
    const auto a = word(block), b = word(block + 2);
    uint32_t table[]{color(a, 1), color(b, 1), 0, 0};
    // CMPR uses 5:3 interpolation. In the transparent mode the fourth
    // entry retains the RGB of the midpoint for bilinear filtering.
    for (unsigned s = 0; s < 24; s += 8) {
        auto x = (table[0] >> s) & 255, y = (table[1] >> s) & 255;
        table[2] |= (a > b ? (5 * x + 3 * y) / 8 : (x + y) / 2) << s;
        table[3] |= (a > b ? (3 * x + 5 * y) / 8 : (x + y) / 2) << s;
    }
    table[2] |= 0xff000000;
    if (a > b)
        table[3] |= 0xff000000;
    for (unsigned y = 0; y < 4; ++y)
        for (unsigned x = 0; x < 4; ++x)
            dst[y * pitch + x] = table[(block[4 + y] >> (6 - 2 * x)) & 3];
}

// Expand one EAGL mip to linear RGBA8. Palette ranges are checked against
// the TAR's own entry count, including for non-power-of-two images.
inline bool decode(const Image &img, unsigned index, Input input, std::span<uint32_t> pixels) {
    if (!img.valid() || index >= img.levels || input.palette.size() != img.colors * 2)
        return false;
    const auto l = level(img, index);
    unsigned offset = 0;
    for (unsigned i = 0; i < index; ++i)
        offset += level(img, i).bytes();
    if (offset + l.bytes() > input.tiles.size() || pixels.size() < l.paddedWidth * l.paddedHeight)
        return false;
    auto *tile = input.tiles.data() + offset;
    for (unsigned y = 0; y < l.paddedHeight; y += l.tileHeight) {
        for (unsigned x = 0; x < l.paddedWidth; x += l.tileWidth, tile += l.tileBytes) {
            auto *dst = pixels.data() + l.paddedWidth * y + x;
            if (img.format == 14) {
                for (unsigned j = 0; j < 4; ++j)
                    cmpr(tile + j * 8, dst + (j >> 1) * 4 * l.paddedWidth + (j & 1) * 4,
                         l.paddedWidth);
                continue;
            }
            for (unsigned j = 0; j < l.tileHeight * l.tileWidth; ++j) {
                const unsigned byte = tile[j / 2];
                const unsigned nibble = (j & 1) ? byte & 15 : byte >> 4;
                auto &out = dst[(j / l.tileWidth) * l.paddedWidth + j % l.tileWidth];
                switch (img.format) {
                case 0: out = nibble * 0x11111111u; break;
                case 1: out = tile[j] * 0x01010101u; break;
                case 2: {
                    const auto v = (tile[j] & 15) * 17;
                    out = rgba(v, v, v, (tile[j] >> 4) * 17);
                    break;
                }
                case 3:
                case 4:
                case 5: out = color(word(tile + 2 * j), img.format - 3); break;
                case 6:
                    out = rgba(tile[2 * j + 1], tile[32 + 2 * j], tile[33 + 2 * j], tile[2 * j]);
                    break;
                case 8:
                case 9:
                case 10: {
                    auto k = img.format == 8 ? nibble :
                             img.format == 9 ? tile[j] : word(tile + 2 * j) & 0x3fff;
                    if (k >= img.colors)
                        return false;
                    out = color(word(input.palette.data() + 2 * k), img.paletteFormat);
                    break;
                }
                default: return false;
                }
            }
        }
    }
    return true;
}
} // namespace enhanced::eagl::texture
