// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 rev 0. These describe byte positions for big-endian accessors.
// No host object is mapped over guest storage. See docs/EventLayout.md.
namespace enhanced::layout::event {
struct Allocator {
    std::int32_t payloadWords, strideWords, count, allocated, totalWords;
    std::uint32_t base, freeHead;
};
static_assert(std::is_standard_layout_v<Allocator> && sizeof(Allocator) == 28);
static_assert(offsetof(Allocator, payloadWords) == 0 && offsetof(Allocator, strideWords) == 4);
static_assert(offsetof(Allocator, count) == 8 && offsetof(Allocator, allocated) == 12);
static_assert(offsetof(Allocator, totalWords) == 16 && offsetof(Allocator, base) == 20);
static_assert(offsetof(Allocator, freeHead) == 24);

// Only Enhanced hearing snapshots use the final threat word for identity.
// While allocated the free-list link holds the Enhanced tag. The original
// allocator rewrites that word when the last reference is released.
struct SoundBlock {
    std::byte threat[offsetof(ai::Threat, tail)];
    std::uint32_t sourceIdentity;
    std::int32_t references;
    std::uint32_t freeLinkOrTag;
};
constexpr unsigned Blocks = 128, Stride = sizeof(SoundBlock);
constexpr unsigned PayloadWords = offsetof(SoundBlock, freeLinkOrTag) / sizeof(std::uint32_t);
constexpr unsigned StrideWords = Stride / sizeof(std::uint32_t);
// ComputeNeededSize advances to the next 16-byte boundary even for aligned pools.
constexpr unsigned TotalWords = (Blocks * Stride + 16) / sizeof(std::uint32_t);
static_assert(std::is_standard_layout_v<SoundBlock> && Stride == 40);
static_assert(offsetof(SoundBlock, threat) == 0 && offsetof(SoundBlock, sourceIdentity) == 28);
static_assert(offsetof(SoundBlock, references) == sizeof(ai::Threat));
static_assert(offsetof(SoundBlock, freeLinkOrTag) == 36);
static_assert(PayloadWords == 9 && StrideWords == 10 && TotalWords == 1284);

// Every event block has the same reference count after its payload.
constexpr unsigned References = offsetof(SoundBlock, references);
struct Handler {
    std::uint32_t code;
    std::uint16_t number;
    std::uint8_t bucket, flags;
};
// The timer and the queued script event each own their context separately.
struct Timer {
    std::int32_t deadline;
    std::uint16_t number;
    std::byte gap[2];
    std::uint32_t receiver;
    std::uint32_t context;
    std::int32_t ownsMemory;
    std::uint32_t next;
};
struct TimerBucket {
    std::uint32_t head, tail;
};
struct TimerStorage {
    TimerBucket buckets[120];
    Timer timers[256];
};
// BSObjectTriggerEvent saves the projectile impact caller's nonvolatile registers
// and link register before looking up the handler on each script thread.
struct TriggerStack {
    std::byte beforeOwner[0x1c];
    std::uint32_t owner, victim, saved27, hit, projectile;
    std::byte beforeReturn[12];
    std::uint32_t savedLR;
};
struct Queued {
    std::byte beforeNumber[16];
    std::uint16_t number;
    std::byte gap[2];
    std::uint32_t context;
    std::byte beforeOwnership[8];
    std::int32_t ownsMemory;
    std::byte tail[4];
};
// BSRegisterTimerEvent saves LR in the caller's linkage area above its frame.
struct RegistrationStack {
    std::byte beforeReturn[44];
    std::uint32_t savedLR;
};
static_assert(References == 32 && sizeof(Handler) == 8 && offsetof(Handler, number) == 4);
static_assert(std::is_standard_layout_v<Timer> && sizeof(Timer) == 24);
static_assert(offsetof(Timer, number) == 4 && offsetof(Timer, receiver) == 8);
static_assert(sizeof(TimerBucket) == 8 && offsetof(TimerBucket, tail) == 4);
static_assert(sizeof(TimerStorage) == 7104 && offsetof(TimerStorage, timers) == 960);
static_assert(sizeof(TriggerStack) == 64 && offsetof(TriggerStack, owner) == 28);
static_assert(offsetof(TriggerStack, victim) == 32 && offsetof(TriggerStack, hit) == 40);
static_assert(offsetof(TriggerStack, projectile) == 44 && offsetof(TriggerStack, savedLR) == 60);
static_assert(offsetof(Timer, context) == 12 && offsetof(Timer, ownsMemory) == 16);
static_assert(std::is_standard_layout_v<Queued> && sizeof(Queued) == 40);
static_assert(offsetof(Queued, number) == 16 && offsetof(Queued, context) == 20);
static_assert(offsetof(Queued, ownsMemory) == 32);
static_assert(std::is_standard_layout_v<RegistrationStack> && sizeof(RegistrationStack) == 48);
static_assert(offsetof(RegistrationStack, savedLR) == 44);
} // namespace enhanced::layout::event
