// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace enhanced::layout::trigger {
// GR8E69 rev 0. The flags select a legacy pointer or an inline FlexProp
// whose first word points to the format. Only FlexProp receives &properties.
struct Record {
    std::uint32_t flags, scriptObject, properties;
};
struct Vector {
    float x, y, z;
};
struct LegacyPrefix {
    std::byte fields[16];
    Vector position;
};
struct FlexPrefix {
    std::uint32_t name, description, recordSize;
    Vector basis[3], position;
};
constexpr unsigned Flex = 1u << 30; // PowerPC bitfields cannot use the host ABI.
constexpr unsigned Flags = offsetof(Record, flags);
constexpr unsigned Script = offsetof(Record, scriptObject);
constexpr unsigned Properties = offsetof(Record, properties);
constexpr unsigned LegacyPosition = offsetof(LegacyPrefix, position);
constexpr unsigned FlexPosition = offsetof(FlexPrefix, position);
constexpr unsigned Basis = offsetof(FlexPrefix, basis);
static_assert(std::is_standard_layout_v<Record> && sizeof(Record) == 12);
static_assert(Flags == 0 && Script == 4 && Properties == 8);
static_assert(sizeof(Vector) == 12 && offsetof(Vector, y) == 4 && offsetof(Vector, z) == 8);
static_assert(LegacyPosition == 0x10 && sizeof(LegacyPrefix) == 0x1c);
static_assert(Basis == 0xc && FlexPosition == 0x30 && sizeof(FlexPrefix) == 0x3c);
} // namespace enhanced::layout::trigger
