#include "VuRenderer.h"
#include "EvisionProtocol.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace renderer {
namespace {
// Double-height bars: each logical segment paints one key in each of two rows.
// Upper bar: numbers + QWERTY, 10 equal segments.
constexpr std::array<std::array<int, 2>, 10> kUpperBar = {{
    {{22, 43}}, {{23, 44}}, {{24, 45}}, {{25, 46}}, {{26, 47}},
    {{27, 48}}, {{28, 49}}, {{29, 50}}, {{30, 51}}, {{31, 52}},
}};

// Lower bar: ASDFGHJKL; + ZXCVBNM,./, 10 equal paired segments.
// All indices checked against data/default-keymap.json.
constexpr std::array<std::array<int, 2>, 10> kLowerBar = {{
    {{64, 86}}, {{65, 87}}, {{66, 88}}, {{67, 89}}, {{68, 90}},
    {{69, 91}}, {{70, 92}}, {{71, 93}}, {{72, 94}}, {{73, 95}},
}};

// The adjustable white level is RGB-based, not a hardware brightness write.
RgbSlot idleWhite(int idleBrightnessPercent)
{
    // Rounds 50% to 128, matching the existing v0.5.5 appearance.
    const auto value = static_cast<std::uint8_t>(std::lround(
        255.0 * static_cast<double>(idleBrightnessPercent) / 100.0));
    return {value, value, value};
}
constexpr RgbSlot kGreen  {  0, 255,   0};
constexpr RgbSlot kOrange {255, 110,   0};
constexpr RgbSlot kRed    {255,   0,   0};

RgbSlot levelColor(std::size_t index, std::size_t count)
{
    if (count <= 1) {
        return kRed;
    }
    const double t = static_cast<double>(index) / static_cast<double>(count - 1);
    if (t < 0.65) {
        return kGreen;
    }
    if (t < 0.85) {
        return kOrange;
    }
    return kRed;
}

// Blend from the configured idle white to the saturated VU color.
// The 1/16-step quantization limits unnecessary full-bank HID writes while
// providing 160 visible level steps across 10 segments.
RgbSlot partialColor(const RgbSlot &active, const RgbSlot &idle, float fraction)
{
    constexpr float kSteps = 16.0f;
    const float portion = std::clamp(std::round(fraction * kSteps) / kSteps, 0.0f, 1.0f);
    const auto mix = [portion](std::uint8_t start, std::uint8_t end) {
        return static_cast<std::uint8_t>(std::lround(
            static_cast<float>(start) +
            (static_cast<float>(end) - static_cast<float>(start)) * portion));
    };
    return {mix(idle.r, active.r),
            mix(idle.g, active.g),
            mix(idle.b, active.b)};
}

float normalizeLevel(float amplitude, float sensitivity)
{
    // Map the useful audio range (-36 dB .. -6 dB) to 0..1.
    // Sensitivity is a linear input gain applied before dB conversion.
    const double adjusted = std::max(1.0e-6, static_cast<double>(amplitude) * sensitivity);
    const double db = 20.0 * std::log10(adjusted);
    return static_cast<float>(std::clamp((db + 36.0) / 30.0, 0.0, 1.0));
}

template<std::size_t N>
void paintBar(std::vector<RgbSlot> &frame,
              const std::array<std::array<int, 2>, N> &slots,
              float amplitude, float sensitivity, const std::vector<RgbSlot> &idleFrame)
{
    const float normalized = normalizeLevel(std::clamp(amplitude, 0.0f, 1.0f), sensitivity);
    const float units = normalized * static_cast<float>(N);
    const std::size_t full = std::min<std::size_t>(
        N, static_cast<std::size_t>(std::floor(units)));

    for (std::size_t i = 0; i < full; ++i) {
        const RgbSlot color = levelColor(i, N);
        for (int slot : slots[i]) {
            frame[static_cast<std::size_t>(slot)] = color;
        }
    }

    // The next paired segment fades from the configured white brightness.
    // All other slots retain their precomputed idle-frame colors.
    if (full < N) {
        const float fraction = units - static_cast<float>(full);
        for (int slot : slots[full]) {
            const auto index = static_cast<std::size_t>(slot);
            frame[index] = partialColor(levelColor(full, N), idleFrame[index], fraction);
        }
    }
}

} // namespace

std::vector<RgbSlot> makeIdleFrame(int brightnessPercent,
                                  const std::vector<RgbSlot> &original)
{
    constexpr auto slotCount = ev2::kGk650RgbBytes / 3;
    if (brightnessPercent < 0 || brightnessPercent > 100 ||
        (!original.empty() && original.size() != slotCount))
        throw std::invalid_argument("Invalid idle frame parameters");
    const RgbSlot white = idleWhite(brightnessPercent);
    std::vector<RgbSlot> frame(slotCount, white);
    if (!original.empty()) {
        const auto dim = [brightnessPercent](std::uint8_t channel) {
            return static_cast<std::uint8_t>((static_cast<unsigned>(channel) * brightnessPercent + 50) / 100);
        };
        for (std::size_t i = 0; i < slotCount; ++i)
            frame[i] = {dim(original[i].r), dim(original[i].g), dim(original[i].b)};
        // Only the 40 physical VU keys are white at rest. Preserve the hue
        // and originally dark slots everywhere else.
        for (const auto &bar : {kUpperBar, kLowerBar})
            for (const auto &pair : bar)
                for (int slot : pair) frame[static_cast<std::size_t>(slot)] = white;
    }
    return frame;
}

std::vector<RgbSlot> makeFrame(float left, float right, float sensitivity,
                              const std::vector<RgbSlot> &idleFrame)
{
    if (idleFrame.size() != ev2::kGk650RgbBytes / 3)
        throw std::invalid_argument("Invalid idle frame size");
    auto frame = idleFrame;
    paintBar(frame, kUpperBar, left, sensitivity, idleFrame);
    paintBar(frame, kLowerBar, right, sensitivity, idleFrame);
    return frame;
}
} // namespace renderer
