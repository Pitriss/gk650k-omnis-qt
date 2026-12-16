#pragma once
#include "KeyboardReader.h"
#include <vector>

namespace renderer {
// Empty original bank selects classic white; otherwise preserve the saved
// bank outside the VU bars. All colors are volatile, not hardware writes.
std::vector<RgbSlot> makeIdleFrame(int brightnessPercent,
                                  const std::vector<RgbSlot> &original = {});
std::vector<RgbSlot> makeFrame(float left, float right, float sensitivity,
                              const std::vector<RgbSlot> &idleFrame);
}
