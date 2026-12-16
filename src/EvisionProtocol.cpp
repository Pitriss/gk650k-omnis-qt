#include "EvisionProtocol.h"
#include "SideLedModes.h"

#include <stdexcept>

namespace ev2 {

Report makeReadRequest(std::uint8_t command, std::uint16_t offset,
                       std::uint8_t payloadSize)
{
    if (command != kReadCapabilities && command != kReadConfig &&
        command != kReadCustomColors) {
        throw std::invalid_argument("EVision: příkaz není povolené čtení");
    }
    if (payloadSize == 0 || payloadSize > kMaximumPayload) {
        throw std::invalid_argument("EVision: neplatná délka čtení");
    }

    Report report{};
    report[0] = kReportId;
    report[3] = command;
    report[4] = payloadSize;
    report[5] = static_cast<unsigned char>(offset & 0xFF);
    report[6] = static_cast<unsigned char>((offset >> 8) & 0xFF);

    std::uint16_t sum = 0;
    for (std::size_t i = 3; i < report.size(); ++i) {
        sum = static_cast<std::uint16_t>(sum + report[i]);
    }
    report[1] = static_cast<unsigned char>(sum & 0xFF);
    report[2] = static_cast<unsigned char>((sum >> 8) & 0xFF);
    return report;
}

bool parseReadReply(const Report &request, const unsigned char *response,
                    std::size_t length, std::vector<unsigned char> &payload,
                    std::string &error)
{
    payload.clear();
    error.clear();
    if (response == nullptr || length != kReportSize) {
        error = "EVision: odpověď nemá 64 bajtů";
        return false;
    }
    if (response[0] != kReportId || response[3] != request[3]) {
        error = "EVision: nesouhlasí ID reportu nebo příkaz";
        return false;
    }
    if (response[1] != request[1] || response[2] != request[2]) {
        error = "EVision: nesouhlasí kontrolní součet";
        return false;
    }
    if (response[5] != request[5] || response[6] != request[6]) {
        error = "EVision: nesouhlasí offset";
        return false;
    }
    if (response[7] != 0) {
        error = "EVision: zařízení vrátilo chybový status " + std::to_string(response[7]);
        return false;
    }
    if (response[4] != request[4] || response[4] > kMaximumPayload) {
        error = "EVision: nesouhlasí délka dat";
        return false;
    }
    payload.assign(response + 8, response + 8 + response[4]);
    return true;
}

} // namespace ev2

namespace ev2 {

namespace {
void fillChecksum(Report &request)
{
    std::uint16_t checksum = 0;
    for (std::size_t i = 3; i < request.size(); ++i) {
        checksum = static_cast<std::uint16_t>(checksum + request[i]);
    }
    request[1] = static_cast<unsigned char>(checksum & 0xff);
    request[2] = static_cast<unsigned char>((checksum >> 8) & 0xff);
}
} // namespace

Report makeConfigureRequest(std::uint8_t command)
{
    if (command != kBeginConfigure && command != kEndConfigure) {
        throw std::invalid_argument("EVision: nepovoleny konfiguracni prikaz");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = command;
    fillChecksum(request);
    return request;
}

Report makeBrightnessWriteRequest(std::uint8_t profile, std::uint8_t brightness)
{
    if (profile > 2 || brightness > 10) {
        throw std::invalid_argument("EVision: neplatny profil nebo jas");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = kWriteConfig;
    request[4] = 1;
    // Current profile at 0x000; profiles at 0x001/0x041/0x081;
    // brightness is at +1 from each profile base.
    request[5] = static_cast<unsigned char>(0x02 + profile * 0x40);
    request[8] = brightness;
    fillChecksum(request);
    return request;
}

Report makeRolloverWriteRequest(std::uint8_t profile, std::uint8_t mode)
{
    if (profile != 0 || mode > 1) {
        throw std::invalid_argument("EVision: NKRO je ověřeno jen pro profil 0, hodnoty 0/1");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = kWriteConfig;
    request[4] = 1;
    request[5] = 0x14;
    request[8] = mode;
    fillChecksum(request);
    return request;
}

Report makePollingWriteRequest(std::uint8_t profile, std::uint8_t rate)
{
    if (profile != 0 || rate > 3) {
        throw std::invalid_argument("EVision: polling je podporován jen pro profil 0, hodnoty 0..3");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = kWriteConfig;
    request[4] = 1;
    request[5] = 0x16;
    request[8] = rate;
    fillChecksum(request);
    return request;
}

Report makeSideLedWriteRequest(std::uint8_t profile,
                               const std::array<std::uint8_t, 3> &values)
{
    if (profile != 0 || side_led::indexOf(values) < 0) {
        throw std::invalid_argument("EVision: side LED is verified only for profile 0 and 12 known states");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = kWriteConfig;
    request[4] = static_cast<std::uint8_t>(values.size());
    request[5] = static_cast<std::uint8_t>(side_led::kOffset);
    for (std::size_t i = 0; i < values.size(); ++i) request[8 + i] = values[i];
    fillChecksum(request);
    return request;
}

Report makeCustomBankSelectRequest(std::uint8_t profile, std::uint8_t bank)
{
    if (profile > 2 || bank > 9) {
        throw std::invalid_argument("EVision: neplatny profil nebo banka");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = kWriteConfig;
    request[4] = 1;
    // Active custom colorset at profile_base + 0x19.
    request[5] = static_cast<unsigned char>(0x1A + profile * 0x40);
    request[8] = bank;
    fillChecksum(request);
    return request;
}

Report makeEffectWriteRequest(std::uint8_t profile,
                              const std::array<std::uint8_t, 18> &parameters)
{
    const auto mode = parameters[0];
    if (profile > 2 || (mode < 0x01 || (mode > 0x12 && mode != 0x14)) ||
        parameters[1] > 10 || parameters[2] > 5 || parameters[3] > 1 ||
        (mode == 0x11 && parameters[0x11] > 3)) {
        throw std::invalid_argument("EVision: neplatne parametry hardwaroveho efektu");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = kWriteConfig;
    request[4] = 18;
    // Profile base: 0x001, 0x041, 0x081; protocol uses 18 mode bytes.
    request[5] = static_cast<unsigned char>(0x01 + profile * 0x40);
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        request[8 + i] = parameters[i];
    }
    fillChecksum(request);
    return request;
}

std::array<Report, 2> makeCustomBankActivationRequests(
    std::uint8_t profile, std::uint8_t bank,
    const std::array<std::uint8_t, 18> &currentModeParameters)
{
    auto mode = currentModeParameters;
    mode[0] = 0x14; // Custom; do not replace other mode parameters.
    // GK650K native Custom editor writes 0x00 here. With 0xFF, nonzero
    // imported banks may be selected in config yet leave all LEDs dark.
    // This is a hardware-derived hypothesis pending a bank-8/9 display test.
    mode[4] = 0x00;
    mode[8] = 0;    // EVision V2 mode color offset, as in OpenRGB SetMode.
    // The order is deliberate. Writing only the bank selector can update the
    // stored number without reactivating the selected RGB colors in hardware.
    return {makeEffectWriteRequest(profile, mode),
            makeCustomBankSelectRequest(profile, bank)};
}

Report makeCustomColorsWriteRequest(std::uint8_t bank, std::uint16_t byteOffset,
                                    const unsigned char *rgb, std::size_t count)
{
    if (bank > 9 || rgb == nullptr || count == 0 || count > kMaximumPayload ||
        static_cast<std::size_t>(byteOffset) + count > kGk650RgbBytes) {
        throw std::invalid_argument("EVision: neplatny zapis RGB banky");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = kWriteCustomColors;
    request[4] = static_cast<unsigned char>(count);
    const auto absoluteOffset = static_cast<std::uint16_t>(bank * kGk650RgbBytes + byteOffset);
    request[5] = static_cast<unsigned char>(absoluteOffset & 0xff);
    request[6] = static_cast<unsigned char>(absoluteOffset >> 8);
    for (std::size_t i = 0; i < count; ++i) request[8 + i] = rgb[i];
    fillChecksum(request);
    return request;
}

bool parseConfigureReply(const Report &request, const unsigned char *response,
                         std::size_t length, std::string &error)
{
    error.clear();
    if (!response || length != kReportSize) {
        error = "EVision: neplatna delka odpovedi";
        return false;
    }
    if (response[0] != kReportId || response[3] != request[3] ||
        response[1] != request[1] || response[2] != request[2] ||
        response[5] != request[5] || response[6] != request[6]) {
        error = "EVision: nesouhlasi potvrzeni prikazu";
        return false;
    }
    if (response[7] != 0) {
        error = "EVision: chyba zarizeni, status=" + std::to_string(response[7]);
        return false;
    }
    if (response[4] != request[4]) {
        error = "EVision: nesouhlasi delka potvrzeneho zapisu";
        return false;
    }
    return true;
}

} // namespace ev2

namespace ev2 {

Report makeTransientRgbRequest(std::uint16_t offset,
                               const unsigned char *data, std::size_t count)
{
    if (data == nullptr || count == 0 || count > kMaximumPayload ||
        static_cast<std::size_t>(offset) + count > kGk650RgbBytes) {
        throw std::invalid_argument("EVision: neplatný rozsah dočasného RGB rámce");
    }
    Report request{};
    request[0] = kReportId;
    request[3] = kSendDynamicColors;
    request[4] = static_cast<unsigned char>(count);
    request[5] = static_cast<unsigned char>(offset & 0xFF);
    request[6] = static_cast<unsigned char>((offset >> 8) & 0xFF);
    for (std::size_t i = 0; i < count; ++i) {
        request[8 + i] = data[i];
    }
    std::uint16_t checksum = 0;
    for (std::size_t i = 3; i < request.size(); ++i) {
        checksum = static_cast<std::uint16_t>(checksum + request[i]);
    }
    request[1] = static_cast<unsigned char>(checksum & 0xFF);
    request[2] = static_cast<unsigned char>(checksum >> 8);
    return request;
}

Report makeEndTransientRgbRequest()
{
    Report request{};
    request[0] = kReportId;
    request[3] = kEndDynamicColors;
    request[1] = kEndDynamicColors;
    return request;
}

} // namespace ev2
