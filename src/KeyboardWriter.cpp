#include "KeyboardWriter.h"
#include "EvisionProtocol.h"
#include "KeyboardEffects.h"

#include <hidapi/hidapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <cstdio>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;

KeyboardWriteResult failed(const std::string &message) { return {false, message}; }
KeyboardWriteResult success(const std::string &message) { return {true, message}; }

bool sameColors(const std::vector<RgbSlot> &a, const std::vector<RgbSlot> &b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
        [](const RgbSlot &l, const RgbSlot &r) {
            return l.r == r.r && l.g == r.g && l.b == r.b;
        });
}

class DimCompatibleLock final {
public:
    DimCompatibleLock() = default;
    ~DimCompatibleLock() { if (fd_ >= 0) ::close(fd_); }
    DimCompatibleLock(const DimCompatibleLock &) = delete;
    DimCompatibleLock &operator=(const DimCompatibleLock &) = delete;

    bool acquire(std::string &error)
    {
        const char *xdg = std::getenv("XDG_STATE_HOME");
        const char *home = std::getenv("HOME");
        if ((!xdg || !*xdg) && (!home || !*home)) {
            error = "Nelze určit HOME ani XDG_STATE_HOME.";
            return false;
        }
        const fs::path directory = (xdg && *xdg)
            ? fs::path(xdg) : fs::path(home) / ".local" / "state";
        std::error_code ec;
        fs::create_directories(directory, ec);
        if (ec) {
            error = "Nelze vytvořit adresář se stavem: " + ec.message();
            return false;
        }
        const std::string lockPath = (directory / "gk650k-omnis-dim.lock").string();
        fd_ = ::open(lockPath.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd_ < 0 || ::flock(fd_, LOCK_EX) != 0) {
            error = "Nelze zamknout konfiguraci klávesnice: " +
                    std::string(std::strerror(errno));
            return false;
        }
        stateFile_ = directory / "gk650k-omnis-dim.state";
        return true;
    }

    bool isDimActive() const
    {
        std::error_code ec;
        return fs::exists(stateFile_, ec) || ec;
    }

private:
    int fd_ = -1;
    fs::path stateFile_;
};

class HidConfigDevice final {
public:
    HidConfigDevice() = default;
    ~HidConfigDevice()
    {
        if (device_) hid_close(device_);
        if (initialized_) hid_exit();
    }
    HidConfigDevice(const HidConfigDevice &) = delete;
    HidConfigDevice &operator=(const HidConfigDevice &) = delete;

    bool open(const std::string &path, std::string &error)
    {
        if (hid_init() != 0) {
            error = "HID: inicializace selhala.";
            return false;
        }
        initialized_ = true;
        device_ = hid_open_path(path.c_str());
        if (!device_) {
            error = "HID: nelze otevřít " + path;
            return false;
        }
        return true;
    }

    bool query(const ev2::Report &request, std::string &error)
    {
        if (!device_ || hid_write(device_, request.data(), request.size()) !=
                            static_cast<int>(request.size())) {
            error = "HID: zápis příkazu se nezdařil.";
            return false;
        }
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        std::array<unsigned char, ev2::kReportSize> response{};
        while (std::chrono::steady_clock::now() < until) {
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                until - std::chrono::steady_clock::now());
            const int count = hid_read_timeout(device_, response.data(), response.size(),
                std::max(1, static_cast<int>(remaining.count())));
            if (count < 0) {
                error = "HID: chyba odpovědi.";
                return false;
            }
            if (count == 0) continue;
            if (count < 8 || response[0] != request[0] ||
                response[1] != request[1] || response[2] != request[2] ||
                response[3] != request[3] || response[5] != request[5] ||
                response[6] != request[6]) continue; // unrelated input; not logged
            return ev2::parseConfigureReply(request, response.data(), count, error);
        }
        error = "EVision: zařízení nepotvrdilo zápis (timeout).";
        return false;
    }

    bool configuration(const std::vector<ev2::Report> &writes, std::string &error)
    {
        // Always attempt END, even if BEGIN's acknowledgement is lost.
        if (!query(ev2::makeConfigureRequest(ev2::kBeginConfigure), error)) {
            std::string ignored;
            (void)query(ev2::makeConfigureRequest(ev2::kEndConfigure), ignored);
            return false;
        }
        bool writesOk = true;
        for (const auto &write : writes) {
            if (!query(write, error)) {
                writesOk = false;
                break;
            }
        }
        std::string endError;
        const bool ended = query(ev2::makeConfigureRequest(ev2::kEndConfigure), endError);
        if (!ended) {
            if (writesOk) error = endError;
            else error += " Navíc se nepodařilo potvrdit END_CONFIGURE: " + endError;
        }
        return writesOk && ended;
    }

private:
    hid_device *device_ = nullptr;
    bool initialized_ = false;
};

bool checkSnapshot(const KeyboardSnapshot &expected, KeyboardSnapshot &now,
                   std::string &error)
{
    now = readKeyboardSnapshot();
    if (!now.ok) {
        error = now.message;
        return false;
    }
    if (!expected.ok || expected.devicePath != now.devicePath ||
        expected.profile != now.profile || expected.mode != now.mode ||
        expected.customBank != now.customBank ||
        expected.brightness != now.brightness || now.mapSize != 126) {
        error = "Konfigurace se od načtení změnila. Obnov stav aplikace.";
        return false;
    }
    return true;
}

} // namespace

KeyboardWriteResult setKeyboardBrightness(const KeyboardSnapshot &expected, int brightness)
{
    if (brightness < 0 || brightness > 10) return failed("Jas musí být v rozsahu 0–10.");
    DimCompatibleLock lock;
    std::string error;
    if (!lock.acquire(error)) return failed(error);
    KeyboardSnapshot current;
    if (!checkSnapshot(expected, current, error)) return failed(error);
    if (current.brightness == brightness) return success("Jas už má požadovanou hodnotu.");
    if (lock.isDimActive()) {
        return failed("gk650k-omnis-dim má uložený stav OFF. Nejdřív spusť dim on.");
    }
    {
        HidConfigDevice device;
        if (!device.open(current.devicePath, error)) return failed(error);
        if (!device.configuration({ev2::makeBrightnessWriteRequest(
                static_cast<std::uint8_t>(current.profile),
                static_cast<std::uint8_t>(brightness))}, error)) return failed(error);
    }
    const auto verified = readKeyboardSnapshot();
    if (!verified.ok || verified.profile != current.profile ||
        verified.brightness != brightness || verified.devicePath != current.devicePath) {
        return failed("Jas byl odeslán, ale ověření následným čtením selhalo.");
    }
    return success("Jas aktualizován a ověřen čtením z klávesnice.");
}

KeyboardWriteResult selectKeyboardCustomBank(const KeyboardSnapshot &expected, int bank)
{
    if (bank < 0 || bank > 9) return failed("Neplatná banka 0–9.");
    DimCompatibleLock lock;
    std::string error;
    if (!lock.acquire(error)) return failed(error);
    KeyboardSnapshot current;
    if (!checkSnapshot(expected, current, error)) return failed(error);
    if (current.mode != 0x14) return failed("Aktivace banky vyžaduje režim Custom.");
    if (current.modeParameters != expected.modeParameters) {
        return failed("Parametry režimu se od posledního načtení změnily. Obnov stav.");
    }
    if (lock.isDimActive()) {
        return failed("gk650k-omnis-dim je v režimu OFF. Nejdřív spusť dim on.");
    }
    // A previously selected bank may still be visually stale. Reapply it
    // even when the stored bank number already matches the requested one.
    const auto target = readKeyboardColorBank(current, bank);
    if (!target.ok || target.rgbSlots.size() != 126)
        return failed("Cílovou banku se nepodařilo přečíst.");
    std::array<ev2::Report, 2> writes;
    try {
        writes = ev2::makeCustomBankActivationRequests(
            static_cast<std::uint8_t>(current.profile),
            static_cast<std::uint8_t>(bank), current.modeParameters);
    } catch (const std::exception &ex) {
        return failed(std::string("Neplatné parametry režimu Custom: ") + ex.what());
    }
    {
        HidConfigDevice device;
        if (!device.open(current.devicePath, error)) return failed(error);
        const std::vector<ev2::Report> sequence(writes.begin(), writes.end());
        if (!device.configuration(sequence, error)) {
            return failed("Reaktivace režimu Custom nebo volba banky selhala: " + error);
        }
    }
    const auto verified = readKeyboardSnapshot();
    if (!verified.ok || verified.devicePath != current.devicePath ||
        verified.profile != current.profile || verified.mode != 0x14 ||
        verified.brightness != current.brightness || verified.customBank != bank ||
        verified.modeParameters[4] != 0x00) {
        return failed("Zápis byl odeslán, ale ověření Custom režimu, příznaku a banky selhalo.");
    }
    return success("Režim Custom, příznak 0x00 a RGB banka ověřeny čtením konfigurace.");
}

KeyboardWriteResult writeKeyboardCustomBank(
    const KeyboardSnapshot &expected, int bank,
    const std::vector<RgbSlot> &expectedBefore,
    const std::vector<RgbSlot> &newColors)
{
    if (bank < 0 || bank > 9 || expectedBefore.size() != 126 || newColors.size() != 126) {
        return failed("Neplatná cílová RGB banka nebo délka barev.");
    }
    DimCompatibleLock lock;
    std::string error;
    if (!lock.acquire(error)) return failed(error);
    KeyboardSnapshot current;
    if (!checkSnapshot(expected, current, error)) return failed(error);
    if (current.mode != 0x14) return failed("Zápis banky vyžaduje režim Custom.");
    const auto saved = readKeyboardColorBank(current, bank);
    if (!saved.ok || !sameColors(saved.rgbSlots, expectedBefore)) {
        return failed("Cílová banka se mezitím změnila. Načti ji znovu.");
    }
    if (sameColors(expectedBefore, newColors)) return success("Banka již obsahuje tyto barvy.");

    std::vector<unsigned char> bytes;
    bytes.reserve(ev2::kGk650RgbBytes);
    for (const auto &rgb : newColors) {
        bytes.push_back(rgb.r); bytes.push_back(rgb.g); bytes.push_back(rgb.b);
    }
    std::vector<ev2::Report> writes;
    for (std::size_t i = 0; i < bytes.size(); i += ev2::kMaximumPayload) {
        const auto count = std::min(ev2::kMaximumPayload, bytes.size() - i);
        writes.push_back(ev2::makeCustomColorsWriteRequest(
            static_cast<std::uint8_t>(bank), static_cast<std::uint16_t>(i),
            bytes.data() + i, count));
    }
    {
        HidConfigDevice device;
        if (!device.open(current.devicePath, error)) return failed(error);
        if (!device.configuration(writes, error)) {
            return failed("Zápis banky není potvrzen; mohl se provést jen částečně. "
                          "Použij uloženou zálohu JSON. " + error);
        }
    }
    const auto verified = readKeyboardColorBank(current, bank);
    if (!verified.ok || !sameColors(verified.rgbSlots, newColors)) {
        return failed("Zápis nebyl ověřen následným čtením; "
                      "použij zálohu banky JSON a zkontroluj stav.");
    }
    return success("RGB banka zapsána a ověřena následným čtením.");
}

KeyboardWriteResult setKeyboardEffect(const KeyboardSnapshot &expected,
                                      const KeyboardEffectSettings &settings)
{
    if (settings.mode < 0 || settings.mode > 0xff ||
        !keyboard_effects::find(static_cast<std::uint8_t>(settings.mode)) ||
        !keyboard_effects::validBrightness(settings.brightness) ||
        !keyboard_effects::validSpeed(settings.speed) ||
        !keyboard_effects::validDirection(settings.direction) ||
        !keyboard_effects::validPreset(settings.surmountPreset)) {
        return failed("Neplatne parametry hardwaroveho efektu.");
    }

    DimCompatibleLock lock;
    std::string error;
    if (!lock.acquire(error)) return failed(error);
    KeyboardSnapshot current;
    if (!checkSnapshot(expected, current, error)) return failed(error);
    if (current.speed != expected.speed ||
        current.direction != expected.direction ||
        current.randomColor != expected.randomColor ||
        current.modeColor != expected.modeColor ||
        current.effectPreset != expected.effectPreset ||
        current.modeParameters != expected.modeParameters) {
        return failed("Parametry efektu se zmenily od posledniho nacteni. Obnov stav.");
    }
    if (lock.isDimActive()) {
        return failed("gk650k-omnis-dim je v rezimu OFF. Nejdrive proved dim on.");
    }
    if (current.profile < 0 || current.profile > 2 || current.customBank < 0 ||
        current.customBank > 9) {
        return failed("Neplatny profil nebo Custom banka.");
    }

    char rgb[8] = {};
    std::snprintf(rgb, sizeof(rgb), "#%02X%02X%02X",
        static_cast<unsigned>(settings.red), static_cast<unsigned>(settings.green),
        static_cast<unsigned>(settings.blue));
    const bool randomFlagMatches = settings.mode == 0x14
        ? current.modeParameters[4] == 0x00
        : current.randomColor == settings.randomColors;
    const bool alreadySet = current.mode == settings.mode &&
        current.brightness == settings.brightness &&
        current.speed == settings.speed &&
        current.direction == settings.direction &&
        randomFlagMatches &&
        current.modeColor == rgb &&
        (settings.mode != 0x11 || current.effectPreset == settings.surmountPreset);
    // Even when the stored Custom settings match, reapply the mode because
    // firmware can report a selected bank while keeping its LEDs dark.
    if (alreadySet && settings.mode != 0x14) return success("Efekt uz je nastaven.");

    // Read-modify-write the 18-byte EVision V2 mode block. All unspecified
    // fields are preserved rather than replaced with zero-filled guesses.
    auto modeData = current.modeParameters;
    modeData[0] = static_cast<std::uint8_t>(settings.mode);
    modeData[1] = static_cast<std::uint8_t>(settings.brightness);
    modeData[2] = static_cast<std::uint8_t>(settings.speed);
    modeData[3] = static_cast<std::uint8_t>(settings.direction);
    // Native Custom-bank editor writes 0x00; other effects keep the
    // GK650K-specific, reverse-polarity checkbox behavior unchanged.
    modeData[4] = settings.mode == 0x14 ? 0x00
        : keyboard_effects::encodeRandomColorFlag(settings.randomColors);
    modeData[5] = settings.red;
    modeData[6] = settings.green;
    modeData[7] = settings.blue;
    // Matches OpenRGB mode handling; Custom bank select at +0x19 is untouched.
    modeData[8] = 0;
    if (settings.mode != 0x14) {
        modeData[0x11] = settings.mode == 0x11
            ? static_cast<std::uint8_t>(settings.surmountPreset) : 0;
    }
    const std::vector<ev2::Report> writes = {
        ev2::makeEffectWriteRequest(
            static_cast<std::uint8_t>(current.profile), modeData)
    };
    {
        HidConfigDevice device;
        if (!device.open(current.devicePath, error)) return failed(error);
        if (!device.configuration(writes, error)) {
            return failed("Nelze potvrdit zapis efektu. Stav muze byt zmenen: " + error);
        }
    }

    const KeyboardSnapshot verified = readKeyboardSnapshot();
    if (!verified.ok || verified.devicePath != current.devicePath ||
        verified.profile != current.profile ||
        verified.mode != settings.mode ||
        verified.brightness != settings.brightness ||
        verified.speed != settings.speed ||
        verified.direction != settings.direction ||
        (settings.mode == 0x14 ? verified.modeParameters[4] != 0x00
                               : verified.randomColor != settings.randomColors) ||
        verified.modeColor != rgb ||
        verified.customBank != current.customBank ||
        (settings.mode != 0x14 && verified.effectPreset !=
            (settings.mode == 0x11 ? settings.surmountPreset : 0))) {
        return failed("Efekt byl odeslan, ale overeni ctenim nesouhlasi. Obnov stav.");
    }
    return success("Efekt a parametry byly ulozeny a overeny ctenim.");
}
