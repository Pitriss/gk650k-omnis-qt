#include "TransientRgbPreview.h"
#include "EvisionInputFix.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>

namespace {
constexpr std::uint16_t kHeartbeatOffset = 18; // OpenRGB's blank-space slot
}

TransientRgbPreview::~TransientRgbPreview()
{
    if (active_) {
        std::string ignored;
        (void)stop(ignored); // best effort if the GUI is closed during preview
    }
    closeDevice();
}

void TransientRgbPreview::closeDevice()
{
    lastFrameValid_ = false;
    if (device_) {
        hid_close(device_);
        device_ = nullptr;
    }
    if (hidInitialized_) {
        hid_exit();
        hidInitialized_ = false;
    }
}

bool TransientRgbPreview::query(const ev2::Report &request, std::string &error)
{
    if (!device_) {
        error = "RGB: HID zařízení není otevřené.";
        return false;
    }
    if (hid_write(device_, request.data(), request.size()) !=
        static_cast<int>(request.size())) {
        error = "RGB: odeslání HID reportu selhalo.";
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(1800);
    std::array<unsigned char, ev2::kReportSize> response{};
    while (std::chrono::steady_clock::now() < deadline) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now());
        const int timeout = std::max(1, static_cast<int>(remaining.count()));
        const int count = hid_read_timeout(device_, response.data(),
                                           response.size(), timeout);
        if (count < 0) {
            error = "RGB: chyba při čtení HID odpovědi.";
            return false;
        }
        if (count == 0) continue;
        // Ignore unrelated reports; no keypress data is collected or logged.
        if (count < 8 || response[0] != request[0] ||
            response[1] != request[1] || response[2] != request[2] ||
            response[3] != request[3] || response[5] != request[5] ||
            response[6] != request[6]) continue;
        return ev2::parseConfigureReply(request, response.data(),
                                        static_cast<std::size_t>(count), error);
    }
    error = "RGB: zařízení nepotvrdilo dočasný RGB příkaz (timeout).";
    return false;
}

bool TransientRgbPreview::start(const std::string &path,
                                const std::vector<RgbSlot> &colors,
                                std::string &error)
{
    if (device_ || active_) {
        error = "RGB: náhled už běží.";
        return false;
    }
    if (path.empty() || colors.size() != ev2::kGk650RgbBytes / 3) {
        error = "RGB: GK650 potřebuje celý rámec 126 RGB pozic.";
        return false;
    }
    if (!evision_input::prepare(path, error)) return false;
    if (hid_init() != 0) {
        error = "RGB: inicializace HIDAPI selhala.";
        return false;
    }
    hidInitialized_ = true;
    device_ = hid_open_path(path.c_str());
    if (!device_) {
        error = "RGB: nelze otevřít HID zařízení.";
        closeDevice();
        return false;
    }
    // Even a partially transmitted frame must be terminated with 0x13.
    active_ = true;
    if (!update(colors, error)) {
        const std::string originalError = error;
        std::string ignored;
        (void)stop(ignored);
        closeDevice();
        error = originalError;
        return false;
    }
    return true;
}

bool TransientRgbPreview::update(const std::vector<RgbSlot> &colors,
                                 std::string &error)
{
    if (!active_ || !device_ || colors.size() != ev2::kGk650RgbBytes / 3) {
        error = "RGB: neplatný nebo neaktivní kompletní RGB rámec.";
        return false;
    }
    std::array<unsigned char, ev2::kGk650RgbBytes> frame{};
    for (std::size_t slot = 0; slot < colors.size(); ++slot) {
        frame[slot * 3] = colors[slot].r;
        frame[slot * 3 + 1] = colors[slot].g;
        frame[slot * 3 + 2] = colors[slot].b;
    }
    heartbeat_ = frame[kHeartbeatOffset];

    // On initial activation, transmit the complete RGB image. Subsequent
    // updates can send only dirty ranges because command 0x12 accepts a byte
    // offset and count (also used by the established one-byte keepalive).
    // This prevents retransmitting all 378 bytes on every 1/16 tip change.
    const bool fullFrame = !lastFrameValid_ || !sparseUpdates_;
    std::size_t position = 0;
    while (position < frame.size()) {
        std::size_t start = position;
        if (!fullFrame) {
            while (start < frame.size() && frame[start] == lastRgbFrame_[start])
                ++start;
            if (start == frame.size()) break;
        }

        const std::size_t windowEnd = std::min(start + ev2::kMaximumPayload, frame.size());
        std::size_t end = windowEnd;
        if (!fullFrame) {
            // Include unchanged bytes between modifications if they fit one
            // report; this minimizes HID round trips, not only byte volume.
            end = start + 1;
            for (std::size_t i = start + 1; i < windowEnd; ++i) {
                if (frame[i] != lastRgbFrame_[i]) end = i + 1;
            }
        }

        const auto report = ev2::makeTransientRgbRequest(
            static_cast<std::uint16_t>(start), frame.data() + start, end - start);
        if (!query(report, error)) {
            // On any error, do not trust the keyboard's partial-frame state.
            // A later retry (if supported by caller) must resend all colors.
            lastFrameValid_ = false;
            return false;
        }
        ++rgbReportsSent_;
        position = fullFrame ? end : windowEnd;
    }
    lastRgbFrame_ = frame;
    lastFrameValid_ = true;
    return true;
}

bool TransientRgbPreview::keepAlive(std::string &error)
{
    if (!active_) {
        error = "RGB: náhled není aktivní.";
        return false;
    }
    return query(ev2::makeTransientRgbRequest(kHeartbeatOffset,
                                             &heartbeat_, 1), error);
}

bool TransientRgbPreview::stop(std::string &error)
{
    if (!active_) return true;
    if (!query(ev2::makeEndTransientRgbRequest(), error)) return false;
    active_ = false;
    closeDevice();
    return true;
}
