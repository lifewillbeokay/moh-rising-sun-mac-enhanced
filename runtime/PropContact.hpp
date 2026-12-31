// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Play.hpp"

namespace enhanced::props::contact {
using layout::player::MatrixRow;
struct Pair {
    layout::ai::Collision base;
    unsigned flags;
    float separationOffset;
    unsigned result, contacts, count;
};
// The slow and fast scene passes both construct a pair on their stack.
// CCollision::Test allocates another 0x38 bytes before calling the volume.
struct TestFrame {
    std::byte frame[0x38], linkage[4];
    unsigned savedLR;
    std::byte locals[0x10];
    Pair pair;
};
static_assert(offsetof(TestFrame, savedLR) == 60 && offsetof(TestFrame, pair) == 80);

struct Surface {
    MatrixRow normal, point;
    float separation;
    unsigned feature, subVolume, next;
};
static_assert(offsetof(Pair, contacts) == offsetof(layout::ai::CollisionContacts, contacts) && sizeof(Pair) == 36);
static_assert(offsetof(Surface, point) == offsetof(layout::ai::Contact, position) && sizeof(Surface) == 48);
static_assert(offsetof(Surface, separation) == 32 && offsetof(Surface, next) == 44);

// GR8E69's fixed 300-record contact pool. Never write a foreign pointer,
// linked list, or world triangle, even if a restored pair looks valid.
inline bool singleContact(play::Memory m, unsigned hit) {
    constexpr unsigned pool = 0x8032d2c0, count = 300, end = pool + count * sizeof(Surface);
    static_assert(end == 0x80330b00);
    return m.ram && m.word(end) == pool && m.word(end + 8) == count && hit >= pool && hit < end &&
           (hit - pool) % sizeof(Surface) == 0 && !m.word(hit + offsetof(Surface, next)) &&
           !m.word(hit + offsetof(Surface, feature));
}
} // namespace enhanced::props::contact
