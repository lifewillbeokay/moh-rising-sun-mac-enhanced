// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "Play.hpp"
#include "WorldLayout.hpp"
#include <optional>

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

// CCollision::Test has returned from its virtual volume call. Both scene
// passes put the static object first and still own the original pool node.
constexpr unsigned Tested = 0x8013429c;
enum class Pass : unsigned { Slow = 0x8014ab00, Fast = 0x8014a5e8 };
struct Hit {
    unsigned pair, object, box, actor, surface;
    template <class Guest> void clear(Guest &cpu) const {
        cpu.gpr[3] = 1;
        play::Memory{cpu.ram}.putWord(pair + offsetof(Pair, result), 1);
    }
};
template <class Guest> std::optional<Hit> read(const Guest &cpu, Pass pass) {
    using layout::world::StaticObject;
    using play::Memory;
    if (cpu.pc != Tested || cpu.lr != Tested || cpu.gpr[3] != 2 || !play::logicalFrame(cpu))
        return {};
    Memory m{cpu.ram};
    const unsigned sp = cpu.gpr[1], pair = cpu.gpr[31];
    if (!Memory::contains(sp, sizeof(TestFrame)) || pair != sp + offsetof(TestFrame, pair) ||
        cpu.gpr[pass == Pass::Slow ? 27 : 21] != pair || m.word(sp + offsetof(TestFrame, savedLR)) != unsigned(pass) ||
        m.word(pair + offsetof(Pair, result)) != 2 || m.word(pair + offsetof(Pair, count)) != 1)
        return {};
    const auto object = m.word(pair + offsetof(Pair, base.first)), surface = m.word(pair + offsetof(Pair, contacts));
    if (!Memory::contains(object, sizeof(StaticObject)) || m.word(object) != 0x802e4920 || !singleContact(m, surface))
        return {};
    return Hit{pair, object, m.word(object + offsetof(StaticObject, worldVolume0)),
               m.word(pair + offsetof(Pair, base.second)), surface};
}
} // namespace enhanced::props::contact
