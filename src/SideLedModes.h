#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Observed 12-step Fn+F12 cycle on GK650K Omnis (3299:4EA2), profile 0.
// Absolute READ_CONFIG offsets: 0x001B, 0x001C, 0x001D.
// Human-verified visual labels, in the observed Fn+F12 cycle order.
namespace side_led {
using Values = std::array<std::uint8_t, 3>;
constexpr std::size_t kOffset = 0x1B;
constexpr std::array<Values, 12> kModes = {{{4, 4, 0},
                                             {4, 5, 0},
                                             {4, 6, 0},
                                             {5, 0, 0},
                                             {1, 0, 0},
                                             {2, 0, 0},
                                             {3, 0, 0},
                                             {4, 0, 1},
                                             {4, 0, 0},
                                             {4, 1, 0},
                                             {4, 2, 0},
                                             {4, 3, 0}}};

// Verified by the owner against the physical side LEDs on GK650K Omnis.
// Stored as UTF-8, with stable ordering identical to kModes.
inline constexpr std::array<const char *, 12> kNames{{
    "Azurová",
    "Modrá",
    "Fialová",
    "Vypnuto",
    "Duha (zdola nahoru)",
    "Střídající se barvy",
    "Duhový dech (nízký jas)",
    "Statická duha",
    "Červená",
    "Žlutá/oranžová",
    "Žlutozelená",
    "Zelená"
}};

inline int indexOf(const Values &values)
{
    for (std::size_t i = 0; i < kModes.size(); ++i) {
        if (kModes[i] == values) return static_cast<int>(i);
    }
    return -1;
}

inline bool validIndex(int index)
{
    return index >= 0 && index < static_cast<int>(kModes.size());
}
} // namespace side_led
