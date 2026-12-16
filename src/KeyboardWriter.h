#pragma once

#include "KeyboardReader.h"

#include <cstdint>
#include <string>
#include <vector>

struct KeyboardWriteResult {
    bool ok = false;
    std::string message;
    std::string backupPath; // Populated when a persistent configuration write was attempted
};

// Persistent hardware operations. Caller must explicitly confirm changes and
// back up the previous colors before invoking writeKeyboardCustomBank().
// Uses the same interprocess lock as gk650k-omnis-dim.
KeyboardWriteResult setKeyboardBrightness(const KeyboardSnapshot &expected,
                                          int brightness);
// A single-byte 6KRO/NKRO write for profile 0 only. Saves and verifies a full
// 192-byte config backup while holding the interprocess configuration lock.
// The write is persistent; on failure, attempts an automatic flag rollback.
KeyboardWriteResult setKeyboardRollover(const KeyboardSnapshot &expected, int mode);
// Polling rate for profile 0, backed up and verified as a single-byte write.
// Raw values 0/1/2/3 correspond to 1000/500/250/125 Hz in OEM software.
KeyboardWriteResult setKeyboardPollingRate(const KeyboardSnapshot &expected, int rate);
// Side RGB: one of 12 observed Fn+F12 states. Writes 0x001B..0x001D only,
// saves the full 192-byte configuration and checks all offsets on readback.
KeyboardWriteResult setKeyboardSideLedMode(const KeyboardSnapshot &expected, int index);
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
