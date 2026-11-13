#include "TransientRgbPreview.h"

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
    std::vector<unsigned char> frame;
    frame.reserve(ev2::kGk650RgbBytes);
    for (const auto &color : colors) {
        frame.push_back(color.r);
        frame.push_back(color.g);
        frame.push_back(color.b);
    }
    heartbeat_ = frame[kHeartbeatOffset];
    for (std::size_t offset = 0; offset < frame.size(); offset += ev2::kMaximumPayload) {
        const std::size_t count = std::min(ev2::kMaximumPayload, frame.size() - offset);
        const auto report = ev2::makeTransientRgbRequest(
            static_cast<std::uint16_t>(offset), frame.data() + offset, count);
        if (!query(report, error)) return false;
    }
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
    return true;
}
