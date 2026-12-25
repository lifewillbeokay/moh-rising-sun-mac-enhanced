// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Dispatch.hpp"
#include <cstddef>
#include <cstring>
#include <type_traits>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace enhanced::dispatch {
// The translated CPU stores two parallel arrays, the fallback stores pairs.
// Copy raw bits including signaling NaNs, subnormals and negative zero.
template <bool ToPPC, typename Guest, typename Pair>
void syncPairs(Guest &guest, Pair (&pairs)[32]) {
    static_assert(std::is_trivially_copyable_v<Pair> && std::is_standard_layout_v<Pair>);
    static_assert(sizeof(Pair) == 16 && offsetof(Pair, ps0) == 0 && offsetof(Pair, ps1) == 8);
    static_assert(sizeof(guest.fpr) == 256 && sizeof(guest.ps1) == 256);
#if defined(__aarch64__)
    if (active && optimize) {
        for (int i = 0; i < 32; i += 2) {
            if constexpr (ToPPC) {
                uint64x2_t a, b;
                std::memcpy(&a, &guest.fpr[i], sizeof(a));
                std::memcpy(&b, &guest.ps1[i], sizeof(b));
                const uint64x2x2_t packed{{vzip1q_u64(a, b), vzip2q_u64(a, b)}};
                std::memcpy(&pairs[i], &packed, sizeof(packed));
            } else {
                uint64x2x2_t packed;
                std::memcpy(&packed, &pairs[i], sizeof(packed));
                const auto a = vuzp1q_u64(packed.val[0], packed.val[1]);
                const auto b = vuzp2q_u64(packed.val[0], packed.val[1]);
                std::memcpy(&guest.fpr[i], &a, sizeof(a));
                std::memcpy(&guest.ps1[i], &b, sizeof(b));
            }
        }
        return;
    }
#endif
    for (int i = 0; i < 32; ++i) {
        if constexpr (ToPPC) {
            std::memcpy(&pairs[i].ps0, &guest.fpr[i], 8);
            std::memcpy(&pairs[i].ps1, &guest.ps1[i], 8);
        } else {
            std::memcpy(&guest.fpr[i], &pairs[i].ps0, 8);
            std::memcpy(&guest.ps1[i], &pairs[i].ps1, 8);
        }
    }
}
} // namespace enhanced::dispatch
