#include "KeyboardEffects.h"

#include <array>
#include <cassert>
#include <cstdint>
#include <set>
#include <string>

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
    // Six Fn key cycles, all 18 modes covered once in observed order.
    // Keep this hardcoded reference independent of kFnCycles.
    const std::array<const char *, 6> keys = {
        "Ins", "Home", "PgUp", "Del", "End", "PgDn"};
    const std::array<std::array<std::uint8_t, 3>, 6> observed = {{
        {{0x04, 0x05, 0x06}},
        {{0x08, 0x07, 0x09}},
        {{0x0D, 0x0E, 0x0F}},
        {{0x01, 0x02, 0x03}},
        {{0x0B, 0x0A, 0x0C}},
        {{0x10, 0x11, 0x12}},
    }};
    std::set<int> covered;
    for (std::size_t group = 0; group < observed.size(); ++group) {
        const auto &cycle = keyboard_effects::kFnCycles[group];
        assert(std::string(cycle.key) == keys[group]);
        assert(cycle.modes == observed[group]);
        for (std::size_t step = 0; step < cycle.modes.size(); ++step) {
            const auto mode = cycle.modes[step];
            assert(covered.insert(mode).second);
            assert(keyboard_effects::find(mode) != nullptr);
            const auto shortcut = keyboard_effects::fnAssignment(mode);
            assert(shortcut.key && std::string(shortcut.key) == keys[group]);
            assert(shortcut.step == static_cast<int>(step + 1));
        }
    }
    assert(covered.size() == 18);
    assert(keyboard_effects::fnAssignment(0x14).key == nullptr);
    assert(keyboard_effects::fnAssignment(0x13).key == nullptr);
    assert(keyboard_effects::find(0x13) == nullptr);
    assert(keyboard_effects::find(0xff) == nullptr);
    assert(keyboard_effects::find(0x06)->flags ==
        (keyboard_effects::kSpeed | keyboard_effects::kColor | keyboard_effects::kRandomColor));
    assert(keyboard_effects::find(0x0A)->flags == keyboard_effects::kSpeed);
    assert(keyboard_effects::find(0x11)->flags ==
        (keyboard_effects::kSpeed | keyboard_effects::kSurmountPreset));
    assert(keyboard_effects::find(0x12)->flags ==
        (keyboard_effects::kSpeed | keyboard_effects::kDirection));
    const std::set<int> reversibleModes = {0x01, 0x02, 0x03, 0x0c, 0x12};
    std::set<int> choices;
    for (const auto &mode : keyboard_effects::kModes) {
        const int normal = keyboard_effects::selectorData(mode.value);
        assert(choices.insert(normal).second);
        assert(keyboard_effects::modeFromSelector(normal) == mode.value);
        assert(keyboard_effects::directionFromSelector(normal) == 0);
        assert(keyboard_effects::selectorFromSnapshot(mode.value, 0) == normal);
        if (reversibleModes.count(mode.value)) {
            assert(mode.flags & keyboard_effects::kDirection);
            const int reverse = keyboard_effects::selectorData(mode.value, true);
            assert(choices.insert(reverse).second);
            assert(keyboard_effects::modeFromSelector(reverse) == mode.value);
            assert(keyboard_effects::directionFromSelector(reverse) == 1);
            assert(keyboard_effects::selectorFromSnapshot(mode.value, 1) == reverse);
        } else {
            assert(!(mode.flags & keyboard_effects::kDirection));
            // Stale direction on an unrelated mode must not choose a reverse entry.
            assert(keyboard_effects::selectorFromSnapshot(mode.value, 1) == normal);
        }
    }
    assert(choices.size() == 24);
    assert(keyboard_effects::validBrightness(0));
    assert(keyboard_effects::validBrightness(4));
    assert(keyboard_effects::validBrightness(5));
    assert(keyboard_effects::validBrightness(10));
    assert(!keyboard_effects::validBrightness(11));
    assert(keyboard_effects::validSpeed(5));
    assert(!keyboard_effects::validSpeed(6));
    assert(!keyboard_effects::validPreset(4));
    // GK650K actual hardware behavior: zero = original firmware colors,
    // nonzero = fixed RGB. Historical API name is deliberately unchanged.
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
