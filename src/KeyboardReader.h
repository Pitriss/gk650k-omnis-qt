#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct KeyboardSnapshot {
    bool ok = false;
    std::string message;
    std::string devicePath;
    int mapSize = -1;
    int macroCapacity = -1;
    int profile = -1;
    int mode = -1;
    int brightness = -1;
    int speed = -1;
    int direction = -1;
    bool randomColor = false;
    int customBank = -1;
    int effectPreset = -1; // EVision V2 profile offset 0x11, used by Surmount
    int rolloverMode = -1; // Profile 0, absolute config 0x0014: 1=6KRO, 0=NKRO
    int pollingRate = -1;  // Profile 0, config 0x0016: OEM 0/1/2/3=1000/500/250/125Hz
    std::array<std::uint8_t, 3> sideLedBytes{{0xFF, 0xFF, 0xFF}};
    int sideLedMode = -1; // Observed Fn+F12 cycle, 0..11 (shown as 1..12)
    std::array<std::uint8_t, 18> modeParameters{};
    std::string modeColor;

    // The raw mode block is also compared before subsequent writes.
    void setVerifiedBrightness(std::uint8_t value)
    {
        brightness = value;
        modeParameters[1] = value;
    }
};

struct RgbSlot {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

struct KeyboardColorBank {
    bool ok = false;
    std::string message;
    int bank = -1;
    std::vector<RgbSlot> rgbSlots;
};

// Read-only: uses READ_CAPABILITIES and READ_CONFIG.
KeyboardSnapshot readKeyboardSnapshot();

// Read-only: uses READ_CUSTOM_COLORS, no hardware settings are modified.
KeyboardColorBank readKeyboardColorBank(const KeyboardSnapshot &snapshot, int bank = -1);
