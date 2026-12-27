// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "AILayout.hpp"
#include "PlayerLayout.hpp"
#include "ScriptLayout.hpp"
#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 rev 0. Use these byte offsets and strides with play::Memory only.
// Prefixes stop at the last checked byte. See docs/WorldLayout.md.
namespace enhanced::layout::world {
using Address = std::uint32_t;
using ai::XYZ;
using script::Row;
using script::StaticObject;

struct ScenePrefix {
    player::ScenePrefix base;
    Address world;
    std::byte gap1c[8];
    Address firstStatic;
};
constexpr Address WorldSlot = player::Scene + offsetof(ScenePrefix, world);
constexpr Address FirstStaticSlot = player::Scene + offsetof(ScenePrefix, firstStatic);
static_assert(std::is_standard_layout_v<ScenePrefix> && sizeof(ScenePrefix) == 0x28);
static_assert(WorldSlot == 0x803e6da8 && FirstStaticSlot == 0x803e6db4);

// The live box has four 16-byte rows. The packed box in a CDB leaf
// uses 12-byte triples instead. Both have three half lengths.
struct Box {
    Address table;
    float half[3];
    Row axes[3], center;
};
constexpr Address PropExtent = offsetof(StaticObject, collisionId) + sizeof(StaticObject::collisionId);
static_assert(PropExtent == 0x210);
static_assert(std::is_standard_layout_v<Box> && sizeof(Box) == 80);
static_assert(offsetof(Box, table) == 0 && offsetof(Box, half) == 4 && offsetof(Box, axes) == 16);
static_assert(offsetof(Box, center.x) == 64 && offsetof(Box, center.y) == 68 && offsetof(Box, center.z) == 72);
static_assert(offsetof(Row, x) == 0 && offsetof(Row, y) == 4 && offsetof(Row, z) == 8);

struct VolumeLink {
    Address previous, next, object;
};
struct WorldPrefix {
    std::byte beforeVolume[0xd0];
    Address volumeTable;
    std::int32_t count;
    std::byte listStorage[12];
    VolumeLink head;
};
struct SubVolumePrefix {
    Address table, database;
    std::byte gap08[8];
    Row low;
    XYZ high;
};
static_assert(std::is_standard_layout_v<VolumeLink> && sizeof(VolumeLink) == 12);
static_assert(offsetof(VolumeLink, next) == 4 && offsetof(VolumeLink, object) == 8);
static_assert(std::is_standard_layout_v<WorldPrefix> && sizeof(WorldPrefix) == 0xf0);
static_assert(offsetof(WorldPrefix, count) == 0xd4 && offsetof(WorldPrefix, head) == 0xe4);
static_assert(std::is_standard_layout_v<SubVolumePrefix> && sizeof(SubVolumePrefix) == 44);
static_assert(offsetof(SubVolumePrefix, database) == 4 && offsetof(SubVolumePrefix, low) == 16);
static_assert(offsetof(SubVolumePrefix, high) == 32);

struct DatabasePrefix {
    std::uint32_t tag;
    std::byte gap04[28 - 4];
    std::int32_t branchCount, surfaceCount;
    std::byte gap24[8];
    Address leafRoot, branchRoot, surfaces;
};
struct Surface {
    std::uint16_t flags;
    std::byte rest[10];
};
struct Triangle {
    Address vertices[3];
    std::int16_t flags;
    std::uint16_t surface;
};
// Read both halfwords together in guest order.
constexpr Address FirstDatabase = 0x802c1bc0, SecondDatabase = 0x802c1bc4;
constexpr std::uint32_t NegativeFlags = 1u << 31, ShootThrough = 1u << 16, PassThrough = 2u << 16;
static_assert(std::is_standard_layout_v<DatabasePrefix> && sizeof(DatabasePrefix) == 56);
static_assert(offsetof(DatabasePrefix, tag) == 0 && offsetof(DatabasePrefix, branchCount) == 28);
static_assert(offsetof(DatabasePrefix, surfaceCount) == 32 && offsetof(DatabasePrefix, surfaces) == 52);
static_assert(offsetof(DatabasePrefix, leafRoot) == 44 && offsetof(DatabasePrefix, branchRoot) == 48);
static_assert(std::is_standard_layout_v<Surface> && sizeof(Surface) == 12 && offsetof(Surface, flags) == 0);
static_assert(std::is_standard_layout_v<Triangle> && sizeof(Triangle) == 16);
static_assert(offsetof(Triangle, vertices) == 0 && offsetof(Triangle, flags) == 12);
static_assert(offsetof(Triangle, surface) == 14);

// A leaf is followed by groupCount guest addresses. A group is followed
// by abs(mark) triangle addresses. The visitor may have negated the mark.
struct Branch {
    std::int32_t type;
    Address front, back;
    XYZ normal;
    float distance;
};
struct LeafPrefix {
    std::int32_t type;
    XYZ half, rows[4];
    std::int32_t groupCount;
};
struct GroupPrefix {
    XYZ normal;
    float distance;
    std::int32_t mark;
};
static_assert(std::is_standard_layout_v<Branch> && sizeof(Branch) == 28);
static_assert(offsetof(Branch, type) == 0 && offsetof(Branch, front) == 4 && offsetof(Branch, back) == 8);
static_assert(offsetof(Branch, normal) == 12 && offsetof(Branch, distance) == 24);
static_assert(std::is_standard_layout_v<LeafPrefix> && sizeof(LeafPrefix) == 68);
static_assert(offsetof(LeafPrefix, type) == 0 && offsetof(LeafPrefix, groupCount) == 64);
static_assert(std::is_standard_layout_v<GroupPrefix> && sizeof(GroupPrefix) == 20);
static_assert(offsetof(GroupPrefix, normal) == 0 && offsetof(GroupPrefix, distance) == 12);
static_assert(offsetof(GroupPrefix, mark) == 16);
} // namespace enhanced::layout::world
