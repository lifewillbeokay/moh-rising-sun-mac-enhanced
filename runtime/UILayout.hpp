// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 rev 0. These types specify offsets and checked extents only.
// All guest access stays big-endian through Memory. See docs/UILayout.md.
namespace enhanced::layout::ui {
static_assert(sizeof(float) == 4);
constexpr std::uint32_t Shell = 0x802f4420;
struct ShellPrefix {
    std::byte beforeEngine[0x40];
    std::uint32_t engine;
};
struct EnginePrefix {
    std::byte beforeExecution[4];
    std::int32_t executing, resetRequested;
    std::byte beforeMask[0xec - 0xc];
    std::uint16_t activeMask, renderContextCount;
    std::int32_t packageCount;
    std::uint32_t firstPackage;
    std::byte listTail[8];
};
struct PackagePrefix {
    std::uint32_t next;
    std::byte beforeName[8];
    std::uint32_t name;
    std::byte beforeMask[0x28 - 0x10];
    std::int32_t controlMask;
    std::byte beforeButton[0x8c - 0x2c];
    std::uint32_t currentButton, buttons, buttonCount;
};
struct ButtonPrefix {
    std::byte beforeGuid[0xc];
    std::uint32_t guid;
    std::byte beforeFlags[0x1c - 0x10];
    std::uint32_t flags;
    std::byte beforeData[0x2c - 0x20];
    std::uint32_t data, dataSize;
};
struct ButtonDataPrefix {
    std::byte beforePosition[0x1c];
    float x, y;
};
static_assert(std::is_standard_layout_v<ShellPrefix> && sizeof(ShellPrefix) == 0x44);
static_assert(Shell + offsetof(ShellPrefix, engine) == 0x802f4460);
static_assert(std::is_standard_layout_v<EnginePrefix> && sizeof(EnginePrefix) == 0x100);
static_assert(offsetof(EnginePrefix, executing) == 4 && offsetof(EnginePrefix, resetRequested) == 8);
static_assert(offsetof(EnginePrefix, activeMask) == 0xec);
static_assert(offsetof(EnginePrefix, packageCount) == 0xf0);
static_assert(offsetof(EnginePrefix, firstPackage) == 0xf4);
static_assert(std::is_standard_layout_v<PackagePrefix> && sizeof(PackagePrefix) == 0x98);
static_assert(offsetof(PackagePrefix, next) == 0 && offsetof(PackagePrefix, name) == 0xc);
static_assert(offsetof(PackagePrefix, controlMask) == 0x28);
static_assert(offsetof(PackagePrefix, currentButton) == 0x8c);
static_assert(offsetof(PackagePrefix, buttons) == 0x90 && offsetof(PackagePrefix, buttonCount) == 0x94);
static_assert(std::is_standard_layout_v<ButtonPrefix> && sizeof(ButtonPrefix) == 0x34);
static_assert(offsetof(ButtonPrefix, guid) == 0xc && offsetof(ButtonPrefix, flags) == 0x1c);
static_assert(offsetof(ButtonPrefix, data) == 0x2c && offsetof(ButtonPrefix, dataSize) == 0x30);
static_assert(std::is_standard_layout_v<ButtonDataPrefix> && sizeof(ButtonDataPrefix) == 0x24);
static_assert(offsetof(ButtonDataPrefix, x) == 0x1c && offsetof(ButtonDataPrefix, y) == 0x20);

constexpr std::uint32_t HandlerPointer = 0x80326390, ScaleY = 0x802c1b94,
                        OffsetY = 0x802c1b9c, HeightScale = 0x80452580;
struct Message {
    std::uint8_t placement;
    std::byte padding;
    std::uint16_t screenX, screenY;
    std::uint8_t property;
    std::byte beforeSize[12 - 7];
    std::uint16_t textSize;
    std::byte beforeTop[4];
    std::uint16_t top;
    std::byte beforeAvailable[4];
    std::uint8_t available;
    std::byte beforeText[5];
    std::uint8_t text[48];
    std::byte tail[2];
};
struct Handler {
    Message groups[5][4];
    std::byte beforeHeight[0x6c4 - 0x640];
    float lineHeight;
};
constexpr unsigned Slots = std::extent_v<decltype(Handler::groups), 1>;
constexpr unsigned Upper = offsetof(Handler, groups[4]), Subtitles = offsetof(Handler, groups[1]);
// The pending top occupies the low half of an aligned word.
constexpr unsigned TopWord = offsetof(Message, top) & ~3u;
static_assert(std::is_standard_layout_v<Message> && sizeof(Message) == 80);
static_assert(offsetof(Message, placement) == 0 && offsetof(Message, screenX) == 2);
static_assert(offsetof(Message, screenY) == 4 && offsetof(Message, property) == 6);
static_assert(offsetof(Message, textSize) == 12 && offsetof(Message, top) == 18);
static_assert(offsetof(Message, available) == 24 && offsetof(Message, text) == 30);
static_assert(std::is_standard_layout_v<Handler> && sizeof(Handler) == 0x6c8);
static_assert(sizeof(Handler::groups) == 0x640 && offsetof(Handler, lineHeight) == 0x6c4);
static_assert(Slots == 4 && Upper == 0x500 && Subtitles == 0x140);

struct LowMemoryPrefix {
    std::byte beforeClock[0xf8];
    std::uint32_t busClock;
};
struct AVPlayer {
    std::uint32_t audio;
    std::byte beforeFrame[0x44 - 4];
    std::uint32_t frame;
    float time;
    std::int32_t offset, audioPosition, audioSynced, drift;
    std::uint32_t timer, streamerPlayer, decoder;
    std::byte tail[0x78 - 0x68];
};
// Split elapsed at the same word boundary as the guest reads and writes.
// Stop at speed to preserve the existing overlap check.
struct TimerPrefix {
    std::byte start[8];
    std::uint32_t elapsedHigh, elapsedLow, speed;
};
static_assert(std::is_standard_layout_v<LowMemoryPrefix> && sizeof(LowMemoryPrefix) == 0xfc);
static_assert(offsetof(LowMemoryPrefix, busClock) == 0xf8);
static_assert(std::is_standard_layout_v<AVPlayer> && sizeof(AVPlayer) == 0x78);
static_assert(offsetof(AVPlayer, audio) == 0 && offsetof(AVPlayer, frame) == 0x44);
static_assert(offsetof(AVPlayer, time) == 0x48 && offsetof(AVPlayer, offset) == 0x4c);
static_assert(offsetof(AVPlayer, audioPosition) == 0x50);
static_assert(offsetof(AVPlayer, audioSynced) == 0x54 && offsetof(AVPlayer, drift) == 0x58);
static_assert(offsetof(AVPlayer, timer) == 0x5c && offsetof(AVPlayer, streamerPlayer) == 0x60);
static_assert(offsetof(AVPlayer, decoder) == 0x64);
static_assert(std::is_standard_layout_v<TimerPrefix> && sizeof(TimerPrefix) == 0x14);
static_assert(offsetof(TimerPrefix, elapsedHigh) == 8 && offsetof(TimerPrefix, elapsedLow) == 12);
static_assert(offsetof(TimerPrefix, speed) == 16);
} // namespace enhanced::layout::ui
