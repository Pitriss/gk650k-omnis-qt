#pragma once

#include "KeyboardReader.h"

#include <cstdint>
#include <string>
#include <vector>

struct KeyboardWriteResult {
    bool ok = false;
    std::string message;
};

// Persistent hardware operations. Caller must explicitly confirm changes and
// back up the previous colors before invoking writeKeyboardCustomBank().
// Uses the same interprocess lock as gk650k-omnis-dim.
KeyboardWriteResult setKeyboardBrightness(const KeyboardSnapshot &expected,
                                          int brightness);
KeyboardWriteResult selectKeyboardCustomBank(const KeyboardSnapshot &expected,
                                             int bank);
KeyboardWriteResult writeKeyboardCustomBank(
    const KeyboardSnapshot &expected, int bank,
    const std::vector<RgbSlot> &expectedBefore,
    const std::vector<RgbSlot> &newColors);

// Writes only active-profile mode parameters; preserves all RGB banks and
// the selected Custom bank. The operation is persistent (not a timed preview).
struct KeyboardEffectSettings {
    int mode = 0x14;
    int brightness = 3;
    int speed = 3;
    int direction = 0;
    bool randomColors = false;
    std::uint8_t red = 255;
    std::uint8_t green = 255;
    std::uint8_t blue = 255;
    int surmountPreset = 0;
};

KeyboardWriteResult setKeyboardEffect(const KeyboardSnapshot &expected,
                                      const KeyboardEffectSettings &settings);
