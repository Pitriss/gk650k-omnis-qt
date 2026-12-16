#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace evision_input {
// The EVision firmware sends private key-position notifications as Consumer
// usages. Linux's generic HID driver otherwise converts them to KEY_UNKNOWN.
// Keep the correction in the application, before any EVision transaction.
// The Linux input keymap is volatile and belongs to the attached device.
using ReadMapping = std::function<bool(std::uint32_t, std::uint32_t &, std::string &)>;
using WriteMapping = std::function<bool(std::uint32_t, std::uint32_t, std::string &)>;

// Separate the actual mapping algorithm from the kernel transport for tests.
bool correctMappings(const ReadMapping &read, const WriteMapping &write,
                     std::string &error);

// Resolve only the Consumer Control node associated with this vendor hidraw
// interface, validate its identity, and apply the correction via evdev ioctl.
bool prepare(const std::string &hidrawPath, std::string &error);
}
