#pragma once

#include "KeyboardReader.h"
#include "SideLedModes.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

// GK650K 3299:4EA2 / EVision V2, active profile 0 only.
// NKRO offset 0x0014 is verified on hardware; polling offset 0x0016 is
// derived from OEM software, with live readback but no measured rate yet.
// Pure validation: no HID access, guarding the one-byte configuration writes.
namespace rollover_config {
constexpr std::size_t kConfigLength = 0xC0; // profile flag + 3 x 64-byte blocks minus final byte
constexpr std::size_t kFlagOffset = 0x14;
constexpr std::size_t kPollingOffset = 0x16;
using Image = std::array<std::uint8_t, kConfigLength>;

inline bool matchesSnapshot(const Image &data, const KeyboardSnapshot &snapshot)
{
    return snapshot.ok && snapshot.profile == 0 && snapshot.mapSize == 126 &&
           snapshot.rolloverMode >= 0 && snapshot.rolloverMode <= 1 &&
           snapshot.pollingRate >= 0 && snapshot.pollingRate <= 3 &&
           data[0] == 0 && data[kFlagOffset] == snapshot.rolloverMode &&
           data[kPollingOffset] == snapshot.pollingRate &&
           data[side_led::kOffset] == snapshot.sideLedBytes[0] &&
           data[side_led::kOffset + 1] == snapshot.sideLedBytes[1] &&
           data[side_led::kOffset + 2] == snapshot.sideLedBytes[2] &&
           data[1] == snapshot.mode && data[2] == snapshot.brightness &&
           data[0x1A] == snapshot.customBank &&
           std::equal(snapshot.modeParameters.begin(), snapshot.modeParameters.end(),
                      data.begin() + 1);
}

inline bool onlyFlagChanged(const Image &before, const Image &after,
                            std::uint8_t target)
{
    if (target > 1 || after[kFlagOffset] != target) return false;
    for (std::size_t i = 0; i < kConfigLength; ++i) {
        if (i != kFlagOffset && before[i] != after[i]) return false;
    }
    return true;
}
inline bool onlyPollingChanged(const Image &before, const Image &after,
                               std::uint8_t target)
{
    if (target > 3 || after[kPollingOffset] != target) return false;
    for (std::size_t i = 0; i < kConfigLength; ++i) {
        if (i != kPollingOffset && before[i] != after[i]) return false;
    }
    return true;
}
inline bool onlySideLedChanged(const Image &before, const Image &after,
                               const side_led::Values &target)
{
    if (side_led::indexOf(target) < 0) return false;
    for (std::size_t i = 0; i < kConfigLength; ++i) {
        if (i >= side_led::kOffset && i < side_led::kOffset + target.size()) {
            if (after[i] != target[i - side_led::kOffset]) return false;
        } else if (before[i] != after[i]) {
            return false;
        }
    }
    return true;
}
} // namespace rollover_config
