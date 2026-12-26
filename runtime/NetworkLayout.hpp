// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 rev 0 path network registry. These describe offsets for big-endian
// play::Memory reads, independent of the host STL. See docs/AILayout.md.
namespace enhanced::layout::network {
using Address = std::uint32_t;

struct MapPrefix {
    std::byte gap00[4];
    Address header;
    std::uint32_t count;
};
constexpr Address Registry = 0x8031cfac;
constexpr Address HeaderSlot = Registry + offsetof(MapPrefix, header);
constexpr Address CountSlot = Registry + offsetof(MapPrefix, count);
static_assert(std::is_standard_layout_v<MapPrefix> && sizeof(MapPrefix) == 12);
static_assert(HeaderSlot == 0x8031cfb0 && CountSlot == 0x8031cfb4);

// The header's parent points to the root. Only ordinary nodes carry a
// key and network value. The list sentinel pointer is eight bytes into it.
struct TreeLinks {
    std::byte colorStorage[4];
    Address parent, left, right;
};
struct MapNode {
    TreeLinks tree;
    std::uint8_t key;
    std::byte gap11[3];
    std::uint8_t id;
    std::byte gap15[7];
    Address listHead;
};
static_assert(std::is_standard_layout_v<TreeLinks> && sizeof(TreeLinks) == 16);
static_assert(offsetof(TreeLinks, parent) == 4 && offsetof(TreeLinks, left) == 8);
static_assert(offsetof(TreeLinks, right) == 12);
static_assert(std::is_standard_layout_v<MapNode> && sizeof(MapNode) == 32);
static_assert(offsetof(MapNode, tree) == 0 && offsetof(MapNode, key) == 16);
static_assert(offsetof(MapNode, id) == 20 && offsetof(MapNode, listHead) == 28);

// PathFindingNetworkLink follows the two list pointers. GetLinkGoingTo
// returns toTrigger first (entrance) and fromTrigger second (exit).
struct ListLinks {
    Address next, previous;
};
struct LinkNode {
    ListLinks list;
    std::uint8_t network;
    std::byte gap09[3];
    Address fromTrigger;
    std::uint8_t pointIndex;
    std::byte gap11[3];
    Address toTrigger;
    std::int32_t linkIndex;
};
static_assert(std::is_standard_layout_v<ListLinks> && sizeof(ListLinks) == 8);
static_assert(offsetof(ListLinks, next) == 0 && offsetof(ListLinks, previous) == 4);
static_assert(std::is_standard_layout_v<LinkNode> && sizeof(LinkNode) == 28);
static_assert(offsetof(LinkNode, list) == 0 && offsetof(LinkNode, network) == 8);
static_assert(offsetof(LinkNode, fromTrigger) == 12 && offsetof(LinkNode, pointIndex) == 16);
static_assert(offsetof(LinkNode, toTrigger) == 20 && offsetof(LinkNode, linkIndex) == 24);
} // namespace enhanced::layout::network
