#pragma once

#include "KeyboardReader.h"
#include "EvisionProtocol.h"

#include <hidapi.h>

#include <cstdint>
#include <string>
#include <vector>

// Direct RGB is volatile. END_DYNAMIC_COLORS restores the keyboard's saved mode.
// Caller runs keepAlive() from its event loop while a preview is active.
class TransientRgbPreview final {
public:
    TransientRgbPreview() = default;
    ~TransientRgbPreview();
    TransientRgbPreview(const TransientRgbPreview &) = delete;
    TransientRgbPreview &operator=(const TransientRgbPreview &) = delete;

    bool start(const std::string &path, const std::vector<RgbSlot> &colors,
               std::string &error);
    bool update(const std::vector<RgbSlot> &colors, std::string &error);
    bool keepAlive(std::string &error);
    bool stop(std::string &error);
    bool active() const { return active_; }
    // Sparse updates are enabled by default; for a comparison run disable
    // them with the application's --rgb-full switch.
    void setSparseUpdates(bool enabled) { sparseUpdates_ = enabled; }
    std::uint64_t rgbReportsSent() const { return rgbReportsSent_; }

private:
    bool query(const ev2::Report &report, std::string &error);
    void closeDevice();

    hid_device *device_ = nullptr;
    bool hidInitialized_ = false;
    bool active_ = false;
    unsigned char heartbeat_ = 0;
    bool sparseUpdates_ = true;
    bool lastFrameValid_ = false;
    std::array<unsigned char, ev2::kGk650RgbBytes> lastRgbFrame_{};
    std::uint64_t rgbReportsSent_ = 0;
};
