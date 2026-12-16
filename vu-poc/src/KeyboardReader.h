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
    std::array<std::uint8_t, 18> modeParameters{};
    std::string modeColor;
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

// Check and correct the Linux keymap before any firmware command.
bool prepareKeyboardInput(std::string &error);

// Device configuration is read-only; the volatile input correction is applied
// before READ_CAPABILITIES and READ_CONFIG.
KeyboardSnapshot readKeyboardSnapshot();

// Read-only: uses READ_CUSTOM_COLORS, no hardware settings are modified.
KeyboardColorBank readKeyboardColorBank(const KeyboardSnapshot &snapshot, int bank = -1);
