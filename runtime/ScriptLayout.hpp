// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 rev 0 script VM, see docs/ScriptLayout.md. No guest address
// is a host pointer. The host never instantiates these views over RAM.
namespace enhanced::layout::script {
using Word = std::uint32_t;
struct ClassPrefix {
    Word levels, next;
    std::byte nameArea[64]; // storage checked before the next known field
};
struct Object {
    Word scriptClass, threads, trigger;
    std::byte weakLink[20];
    Word subject, identity, dispatchGate, next;
};
struct Thread {
    Word frame, stack, context, instruction, stateTable, level, messages;
    std::uint16_t state, flags;
};
struct Level {
    Word code, unknown, states;
    std::byte metadata[16];
};
struct Message {
    Word code, match;
    std::uint16_t id;
    std::uint8_t kind, flags;
};
struct Registration {
    std::uint16_t object, next, previous, state;
    Word message;
    std::uint8_t thread, flags;
    std::byte tail[2];
};
struct Link {
    Word handler, registration, next;
    std::uint16_t depth, state;
};
struct QueueEntry {
    Word sender, target, receiver, thread, trigger, context, identity, message;
    std::uint16_t state;
    std::byte tail[2];
};

static_assert(sizeof(ClassPrefix) == 72 && offsetof(ClassPrefix, nameArea) == 8);
static_assert(std::is_standard_layout_v<Object> && sizeof(Object) == 48);
static_assert(offsetof(Object, scriptClass) == 0 && offsetof(Object, threads) == 4);
static_assert(offsetof(Object, trigger) == 8 && offsetof(Object, subject) == 32);
static_assert(offsetof(Object, identity) == 36 && offsetof(Object, next) == 44);
static_assert(sizeof(Thread) == 32 && offsetof(Thread, context) == 8 && offsetof(Thread, level) == 20);
static_assert(offsetof(Thread, messages) == 24 && offsetof(Thread, state) == 28);
static_assert(sizeof(Level) == 28 && sizeof(Message) == 12 && offsetof(Message, id) == 8);
static_assert(sizeof(Registration) == 16 && offsetof(Registration, state) == 6);
static_assert(offsetof(Registration, message) == 8 && offsetof(Registration, thread) == 12);
static_assert(sizeof(Link) == 16 && offsetof(Link, handler) == 0 && offsetof(Link, next) == 8);
static_assert(offsetof(Link, state) == 14);
static_assert(sizeof(QueueEntry) == 36 && offsetof(QueueEntry, state) == 32);
static_assert(offsetof(QueueEntry, trigger) == 16 && offsetof(QueueEntry, identity) == 24);

// BSGO_Tank drives the scene node through an observer at +0xe4.
struct TankSubject {
    Word table;
    std::byte beforeTarget[0xe4 - 4];
    std::byte observer[0x14];
    Word sceneNode;
};
static_assert(std::is_standard_layout_v<TankSubject> && sizeof(TankSubject) == 0xfc);
static_assert(offsetof(TankSubject, table) == 0 && offsetof(TankSubject, observer) == 0xe4);
static_assert(offsetof(TankSubject, sceneNode) == 0xf8);

// CStaticObject prefix shared by vehicles, scripted doors and static props.
// Matrix rows have a fourth lane. FlexProp uses packed triples instead.
struct Row {
    float x, y, z, w;
};
struct StaticObject {
    Word table;
    std::byte beforeNext[0x48 - 4];
    Word nextStatic;
    std::byte beforeTransform[4];
    Row transform[4];
    std::byte beforeState[0x12c - 0x90];
    Word pathState;
    Word localVolume3, localVolume0, worldVolume3, worldVolume0;
    Word script;
    std::byte beforePath[0x1a0 - 0x144];
    Row pathPosition;
    std::byte beforeRotation[0x1ec - 0x1b0];
    float rotationTime;
    std::byte beforeCollision[0x20c - 0x1f0];
    std::int32_t collisionId;
    std::byte beforeFlags[8];
    Word flags;
    std::byte beforeSpeed[0x230 - 0x21c];
    float previousSpeed;
};
constexpr Word Transform = offsetof(StaticObject, transform);
constexpr Word DoorExtent = offsetof(StaticObject, flags) + sizeof(Word);
static_assert(std::is_standard_layout_v<StaticObject> && sizeof(StaticObject) == 0x234);
static_assert(offsetof(StaticObject, table) == 0 && offsetof(StaticObject, nextStatic) == 0x48);
static_assert(offsetof(StaticObject, worldVolume0) == 0x13c && offsetof(StaticObject, collisionId) == 0x20c);
static_assert(Transform == 0x50 && sizeof(Row) == 16 && DoorExtent == 0x21c);
static_assert(offsetof(StaticObject, pathState) == 0x12c && offsetof(StaticObject, script) == 0x140);
static_assert(offsetof(StaticObject, pathPosition) == 0x1a0 && offsetof(StaticObject, rotationTime) == 0x1ec);
static_assert(offsetof(StaticObject, flags) == 0x218 && offsetof(StaticObject, previousSpeed) == 0x230);

constexpr Word Threads = offsetof(Object, threads);
constexpr Word Trigger = offsetof(Object, trigger);
constexpr Word Identity = offsetof(Object, identity);
constexpr Word Subject = offsetof(Object, subject);
constexpr Word State = offsetof(Thread, state);
constexpr Word Handler = offsetof(Registration, message);
constexpr Word MessageId = offsetof(Message, id);
// The game reads the low half of aligned big-endian words at these sites.
constexpr Word RegistrationStateWord = offsetof(Registration, previous);
constexpr Word LinkStateWord = offsetof(Link, depth);
static_assert(RegistrationStateWord == 4 && LinkStateWord == 12);
} // namespace enhanced::layout::script
