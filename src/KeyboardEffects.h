#pragma once

#include <array>
#include <cstdint>

namespace keyboard_effects {

constexpr unsigned kSpeed = 1u << 0;
constexpr unsigned kDirection = 1u << 1;
constexpr unsigned kColor = 1u << 2;
constexpr unsigned kRandomColor = 1u << 3;
constexpr unsigned kSurmountPreset = 1u << 4;

struct Mode {
    std::uint8_t value;
    const char *name;
    unsigned flags;
};

// Only persistent hardware modes from the EVision V2 protocol, no direct RGB 0xFF.
inline constexpr std::array<Mode, 19> kModes{{
    {0x01, "Color Wave (short)", kSpeed | kDirection | kColor | kRandomColor},
    {0x02, "Color Wave (long)", kSpeed | kDirection | kColor | kRandomColor},
    {0x03, "Color Wheel", kSpeed | kDirection | kColor | kRandomColor},
    {0x04, "Spectrum Cycle", kSpeed},
    {0x05, "Breathing", kSpeed | kColor | kRandomColor},
    {0x06, "Static", kSpeed | kColor | kRandomColor},
    {0x07, "Reactive", kSpeed | kColor | kRandomColor},
    {0x08, "Reactive Ripple", kSpeed | kColor | kRandomColor},
    {0x09, "Reactive Line", kSpeed | kColor | kRandomColor},
    {0x0A, "Starlight (fast)", kSpeed},
    {0x0B, "Blooming", kSpeed},
    {0x0C, "Rainbow Wave (vertical)", kSpeed | kDirection},
    {0x0D, "Hurricane", kSpeed | kColor | kRandomColor},
    {0x0E, "Accumulate", kSpeed | kColor | kRandomColor},
    {0x0F, "Starlight (slow)", kSpeed | kColor | kRandomColor},
    {0x10, "Visor", kSpeed | kColor | kRandomColor},
    {0x11, "Surmount", kSpeed | kSurmountPreset},
    {0x12, "Rainbow Wave (circle)", kSpeed | kDirection},
    {0x14, "Custom (RGB bank)", 0}
}};

// Verified on physical GK650K Omnis 3299:4EA2 by reading mode byte
// 0x0001 after each successive Fn hotkey press from Custom mode.
// These are hotkey cycle orders, NOT numeric EVision V2 mode ordering.
struct FnCycle {
    const char *key;
    std::array<std::uint8_t, 3> modes;
};

inline constexpr std::array<FnCycle, 6> kFnCycles{{
    {"Ins",  {0x04, 0x05, 0x06}},
    {"Home", {0x08, 0x07, 0x09}},
    {"PgUp", {0x0D, 0x0E, 0x0F}},
    {"Del",  {0x01, 0x02, 0x03}},
    {"End",  {0x0B, 0x0A, 0x0C}},
    {"PgDn", {0x10, 0x11, 0x12}},
}};

struct FnAssignment {
    const char *key = nullptr;
    int step = 0;
};

constexpr FnAssignment fnAssignment(std::uint8_t mode)
{
    for (const auto &cycle : kFnCycles) {
        for (std::size_t i = 0; i < cycle.modes.size(); ++i) {
            if (cycle.modes[i] == mode)
                return {cycle.key, static_cast<int>(i + 1)};
        }
    }
    return {};
}

constexpr const Mode *find(std::uint8_t mode)
{
    for (const auto &item : kModes) {
        if (item.value == mode) return &item;
    }
    return nullptr;
}

// A selector entry combines the physical mode byte and an optional reverse
// direction bit. The HID protocol still receives the two separate values.
// There are 19 standard entries and five reversed entries (24 total).
constexpr int selectorData(std::uint8_t mode, bool reversed = false)
{
    return static_cast<int>(mode) | (reversed ? 0x100 : 0);
}

constexpr std::uint8_t modeFromSelector(int data)
{
    return static_cast<std::uint8_t>(data & 0xff);
}

constexpr int directionFromSelector(int data)
{
    return (data & 0x100) ? 1 : 0;
}

constexpr int selectorFromSnapshot(std::uint8_t mode, int direction)
{
    const auto *spec = find(mode);
    const bool reversed = spec && (spec->flags & kDirection) && direction == 1;
    return selectorData(mode, reversed);
}

constexpr bool validSpeed(int value) { return value >= 0 && value <= 5; }
constexpr bool validDirection(int value) { return value == 0 || value == 1; }
constexpr bool validPreset(int value) { return value >= 0 && value <= 3; }
// Hardware-verified GK650K Omnis polarity: 0 selects the firmware's
// original multicolor pattern, 0xff selects the fixed configured RGB color.
// Preserve the historical randomColor API for compatibility.
constexpr bool decodeRandomColorFlag(std::uint8_t rawFlag)
{
    return rawFlag == 0;
}

constexpr std::uint8_t encodeRandomColorFlag(bool randomColors)
{
    return randomColors ? 0x00 : 0xff;
}

constexpr bool validBrightness(int value) { return value >= 0 && value <= 10; }

} // namespace keyboard_effects
