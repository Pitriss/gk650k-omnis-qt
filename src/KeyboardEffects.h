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
    {0x06, "Static", kColor | kRandomColor},
    {0x07, "Reactive", kSpeed | kColor | kRandomColor},
    {0x08, "Reactive Ripple", kSpeed | kColor | kRandomColor},
    {0x09, "Reactive Line", kSpeed | kColor | kRandomColor},
    {0x0A, "Starlight (fast)", kSpeed | kColor | kRandomColor},
    {0x0B, "Blooming", kSpeed},
    {0x0C, "Rainbow Wave (vertical)", kSpeed | kDirection},
    {0x0D, "Hurricane", kSpeed | kColor | kRandomColor},
    {0x0E, "Accumulate", kSpeed | kColor | kRandomColor},
    {0x0F, "Starlight (slow)", kSpeed | kColor | kRandomColor},
    {0x10, "Visor", kSpeed | kColor | kRandomColor},
    {0x11, "Surmount", kSurmountPreset},
    {0x12, "Rainbow Wave (circle)", kDirection},
    {0x14, "Custom (RGB bank)", 0}
}};

constexpr const Mode *find(std::uint8_t mode)
{
    for (const auto &item : kModes) {
        if (item.value == mode) return &item;
    }
    return nullptr;
}

constexpr bool validSpeed(int value) { return value >= 0 && value <= 5; }
constexpr bool validDirection(int value) { return value == 0 || value == 1; }
constexpr bool validPreset(int value) { return value >= 0 && value <= 3; }
// Hardware-verified GK650K Omnis polarity: 0 selects random colors,
// nonzero selects the configured fixed color. Unlike generic EVision V2.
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
