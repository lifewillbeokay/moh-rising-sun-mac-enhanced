// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 rev 0. Layouts describe byte positions only. Read through the
// big-endian memory helpers, never by casting game memory to these types.
namespace enhanced::layout::input {
struct Event {
    std::byte metadata[8];
    std::int32_t value;
};
struct Device {
    std::int8_t port;
    std::byte inputAndActuators[95];
    Event events[181];
    std::byte trailingState[16];
};
// Read through the word containing the count, not the rest of the manager.
struct ManagerPrefix {
    Device devices[4];
    std::uint8_t count;
    std::byte padding[3];
};
constexpr unsigned DeviceCount = std::extent_v<decltype(ManagerPrefix::devices)>;
constexpr unsigned EventCount = std::extent_v<decltype(Device::events)>;
constexpr unsigned Port = offsetof(Device, port);
constexpr unsigned Events = offsetof(Device, events);
constexpr unsigned Value = offsetof(Event, value);
constexpr unsigned Count = offsetof(ManagerPrefix, count);
static_assert(std::is_standard_layout_v<ManagerPrefix> && offsetof(ManagerPrefix, devices) == 0);
static_assert(Count == 0x23b0 && sizeof(ManagerPrefix) == 0x23b4);
static_assert(Port == 0 && Events == 0x60 && sizeof(Device) == 0x8ec);
static_assert(offsetof(Device, trailingState) == 0x8dc);
static_assert(Value == 8 && sizeof(Event) == 12);
} // namespace enhanced::layout::input
