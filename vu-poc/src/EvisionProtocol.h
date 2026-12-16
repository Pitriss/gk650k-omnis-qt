#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ev2 {

constexpr std::size_t kReportSize = 64;
constexpr std::uint8_t kReportId = 0x04;
constexpr std::uint8_t kReadCapabilities = 0x03;
constexpr std::uint8_t kReadConfig = 0x05;
constexpr std::uint8_t kReadCustomColors = 0x0A;
constexpr std::size_t kMaximumPayload = kReportSize - 8;
using Report = std::array<unsigned char, kReportSize>;

// Only allows the known read-only commands.
Report makeReadRequest(std::uint8_t command, std::uint16_t offset,
                       std::uint8_t payloadSize);

bool parseReadReply(const Report &request, const unsigned char *response,
                    std::size_t length, std::vector<unsigned char> &payload,
                    std::string &error);


// Explicitly permitted configuration commands for the standalone dim utility.
constexpr std::uint8_t kBeginConfigure = 0x01;
constexpr std::uint8_t kEndConfigure   = 0x02;
constexpr std::uint8_t kWriteConfig    = 0x06;
constexpr std::uint8_t kWriteCustomColors = 0x0B;

Report makeConfigureRequest(std::uint8_t command);
Report makeBrightnessWriteRequest(std::uint8_t profile, std::uint8_t brightness);
Report makeCustomBankSelectRequest(std::uint8_t profile, std::uint8_t bank);
// EVision V2 applies a Custom colorset by reapplying the mode block first,
// then selecting the colorset in the same BEGIN/END transaction.
std::array<Report, 2> makeCustomBankActivationRequests(
    std::uint8_t profile, std::uint8_t bank,
    const std::array<std::uint8_t, 18> &currentModeParameters);
Report makeEffectWriteRequest(std::uint8_t profile,
                              const std::array<std::uint8_t, 18> &parameters);
Report makeCustomColorsWriteRequest(std::uint8_t bank, std::uint16_t byteOffset,
                                    const unsigned char *rgb, std::size_t count);
bool parseConfigureReply(const Report &request, const unsigned char *response,
                         std::size_t length, std::string &error);

// Volatile, full-frame RGB preview. These commands never write Custom banks.
constexpr std::uint8_t kSendDynamicColors = 0x12;
constexpr std::uint8_t kEndDynamicColors  = 0x13;
constexpr std::size_t kGk650RgbBytes     = 126 * 3;

Report makeTransientRgbRequest(std::uint16_t offset,
                               const unsigned char *data, std::size_t count);
Report makeEndTransientRgbRequest();

} // namespace ev2
