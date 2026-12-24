// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace enhanced::xfb {
// Guest XFB memory gets a repeating YUV marker when the actual copy stays
// in VRAM. Preserve its exact bytes for texture hashing and guest reads.
// Fixed-size copies let ARM64 use vector stores on unaligned rows.
inline void fill(std::uint8_t *dst, std::size_t stride, std::size_t width, std::size_t rows) {
    static constexpr auto pattern = [] {
        std::array<std::uint8_t, 64> bytes{};
        for (std::size_t i = 0; i < bytes.size(); ++i)
            bytes[i] = (i & 1) ? 254 : 1;
        return bytes;
    }();
    for (std::size_t y = 0; y < rows; ++y) {
        auto *row = dst + y * stride;
        std::size_t x = 0;
        for (; width - x >= pattern.size(); x += pattern.size())
            std::memcpy(row + x, pattern.data(), pattern.size());
        if (x != width)
            std::memcpy(row + x, pattern.data(), width - x);
    }
}
} // namespace enhanced::xfb
