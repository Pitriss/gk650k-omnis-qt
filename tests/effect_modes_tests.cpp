#include "KeyboardEffects.h"

#include <cassert>
#include <set>

int main()
{
    std::set<int> unique;
    for (const auto &item : keyboard_effects::kModes) {
        assert(unique.insert(item.value).second);
        assert(keyboard_effects::find(item.value) != nullptr);
        assert(item.value != 0xff);
        assert(item.name && *item.name);
        if (item.value == 0x14) assert(item.flags == 0);
    }
    assert(unique.size() == 19);
    assert(keyboard_effects::find(0x13) == nullptr);
    assert(keyboard_effects::find(0xff) == nullptr);
    assert(keyboard_effects::find(0x11)->flags == keyboard_effects::kSurmountPreset);
    assert(keyboard_effects::find(0x12)->flags == keyboard_effects::kDirection);
    assert(keyboard_effects::validBrightness(0));
    assert(keyboard_effects::validBrightness(4));
    assert(keyboard_effects::validBrightness(5));
    assert(keyboard_effects::validBrightness(10));
    assert(!keyboard_effects::validBrightness(11));
    assert(keyboard_effects::validSpeed(5));
    assert(!keyboard_effects::validSpeed(6));
    assert(!keyboard_effects::validPreset(4));
    // GK650K actual hardware behavior: zero = random, nonzero = fixed.
    assert(keyboard_effects::decodeRandomColorFlag(0x00));
    assert(!keyboard_effects::decodeRandomColorFlag(0x01));
    assert(!keyboard_effects::decodeRandomColorFlag(0xff));
    assert(keyboard_effects::encodeRandomColorFlag(true) == 0x00);
    assert(keyboard_effects::encodeRandomColorFlag(false) == 0xff);
    assert(keyboard_effects::decodeRandomColorFlag(
        keyboard_effects::encodeRandomColorFlag(true)));
    assert(!keyboard_effects::decodeRandomColorFlag(
        keyboard_effects::encodeRandomColorFlag(false)));
    return 0;
}
