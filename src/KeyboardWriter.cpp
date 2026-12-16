#include "KeyboardWriter.h"
#include "EvisionProtocol.h"
#include "KeyboardEffects.h"
#include "RolloverConfig.h"
#include "SideLedModes.h"

#include <hidapi.h>

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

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

KeyboardWriteResult failed(const std::string &message) { return {false, message, {}}; }
KeyboardWriteResult success(const std::string &message) { return {true, message, {}}; }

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

    bool readConfigImage(rollover_config::Image &bytes, std::string &error)
    {
        for (std::size_t offset = 0; offset < bytes.size(); offset += ev2::kMaximumPayload) {
            const auto count = static_cast<std::uint8_t>(
                std::min(ev2::kMaximumPayload, bytes.size() - offset));
            const auto request = ev2::makeReadRequest(ev2::kReadConfig,
                static_cast<std::uint16_t>(offset), count);
            if (!device_ || hid_write(device_, request.data(), request.size()) !=
                                static_cast<int>(request.size())) {
                error = "HID: nelze odeslat READ_CONFIG pro zálohu.";
                return false;
            }
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            bool received = false;
            std::array<unsigned char, ev2::kReportSize> response{};
            while (std::chrono::steady_clock::now() < until) {
                const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                    until - std::chrono::steady_clock::now());
                const int size = hid_read_timeout(device_, response.data(), response.size(),
                    std::max(1, static_cast<int>(remaining.count())));
                if (size < 0) {
                    error = "HID: chyba při čtení zálohy konfigurace.";
                    return false;
                }
                if (size == 0) continue;
                if (size < 8 || response[0] != request[0] ||
                    response[1] != request[1] || response[2] != request[2] ||
                    response[3] != request[3] || response[5] != request[5] ||
                    response[6] != request[6]) continue;
                std::vector<unsigned char> part;
                if (!ev2::parseReadReply(request, response.data(),
                                         static_cast<std::size_t>(size), part, error) ||
                    part.size() != count) return false;
                std::copy(part.begin(), part.end(), bytes.begin() + offset);
                received = true;
                break;
            }
            if (!received) {
                error = "HID: READ_CONFIG neodpověděl při čtení úplné zálohy.";
                return false;
            }
        }
        return true;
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

// The backup is durable and independently re-read before any firmware config
// write. Newly created files use the user's umask; existing files and their
// permissions are never touched. This is config only, NOT an RGB bank export.
bool saveConfigurationBackup(const rollover_config::Image &original,
                             const std::string &operation,
                             std::string &backupPath, std::string &error)
{
    if (operation != "nkro" && operation != "polling" && operation != "sideled") {
        error = "Neznámý typ zálohy konfigurace.";
        return false;
    }
    const char *xdg = std::getenv("XDG_STATE_HOME");
    const char *home = std::getenv("HOME");
    if ((!xdg || !*xdg) && (!home || !*home)) {
        error = "Nelze určit adresář pro zálohu konfigurace.";
        return false;
    }
    const fs::path state = (xdg && *xdg)
        ? fs::path(xdg) : fs::path(home) / ".local" / "state";
    const fs::path directory = state / "gk650k-omnis-qt" / "backups";
    std::error_code fsError;
    fs::create_directories(directory, fsError);
    if (fsError) {
        error = "Nelze vytvořit adresář záloh: " + fsError.message();
        return false;
    }

    const QByteArray bytes(reinterpret_cast<const char *>(original.data()),
                           static_cast<qsizetype>(original.size()));
    const QByteArray hex = bytes.toHex();
    const QByteArray digest = QCryptographicHash::hash(
        bytes, QCryptographicHash::Sha256).toHex();
    QJsonObject object;
    object.insert(QStringLiteral("schema"), QStringLiteral("gk650k-omnis-config-backup-v1"));
    object.insert(QStringLiteral("device"), QStringLiteral("3299:4EA2"));
    object.insert(QStringLiteral("operation"), QString::fromStdString(operation));
    object.insert(QStringLiteral("active_profile"), 0);
    object.insert(QStringLiteral("rollover_offset"), 0x14);
    object.insert(QStringLiteral("previous_rollover"), static_cast<int>(original[0x14]));
    object.insert(QStringLiteral("polling_rate_raw"), static_cast<int>(original[0x16]));
    object.insert(QStringLiteral("sideled_1b"), static_cast<int>(original[0x1B]));
    object.insert(QStringLiteral("sideled_1c"), static_cast<int>(original[0x1C]));
    object.insert(QStringLiteral("sideled_1d"), static_cast<int>(original[0x1D]));
    object.insert(QStringLiteral("created_utc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    object.insert(QStringLiteral("config_hex"), QString::fromLatin1(hex));
    object.insert(QStringLiteral("config_sha256"), QString::fromLatin1(digest));
    const QByteArray content = QJsonDocument(object).toJson(QJsonDocument::Indented);

    const auto millis = QDateTime::currentMSecsSinceEpoch();
    for (int candidate = 0; candidate < 10; ++candidate) {
        const auto filename = operation + "-config-" + std::to_string(millis) + "-" +
            std::to_string(::getpid()) + "-" + std::to_string(candidate) + ".json";
        const fs::path target = directory / filename;
        const auto path = target.string();
        const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                              0666); // respect existing OS umask
        if (fd < 0) {
            if (errno == EEXIST) continue;
            error = "Nelze vytvořit bezpečnou zálohu: " + std::string(std::strerror(errno));
            return false;
        }
        std::size_t written = 0;
        bool ok = true;
        while (written < static_cast<std::size_t>(content.size())) {
            const auto n = ::write(fd, content.constData() + written,
                                   static_cast<std::size_t>(content.size()) - written);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { ok = false; break; }
            written += static_cast<std::size_t>(n);
        }
        if (ok && ::fsync(fd) != 0) ok = false;
        if (::close(fd) != 0) ok = false;
        if (!ok) {
            const int saved = errno;
            ::unlink(path.c_str());
            error = "Nelze úplně uložit zálohu: " + std::string(std::strerror(saved));
            return false;
        }
        QFile verify(QString::fromStdString(path));
        if (!verify.open(QIODevice::ReadOnly)) {
            error = "Záloha existuje, ale nelze ji zpětně přečíst: " + path;
            return false;
        }
        const auto parsed = QJsonDocument::fromJson(verify.readAll());
        const auto check = parsed.object();
        if (!parsed.isObject() || check.value(QStringLiteral("config_hex")).toString()
                != QString::fromLatin1(hex) ||
            check.value(QStringLiteral("config_sha256")).toString()
                != QString::fromLatin1(digest)) {
            error = "Přečtená záloha neodpovídá původní konfiguraci: " + path;
            return false;
        }
        backupPath = path;
        return true;
    }
    error = "Nebylo nalezeno jedinečné jméno pro zálohu; konfigurace nebyla změněna.";
    return false;
}

} // namespace

KeyboardWriteResult setKeyboardRollover(const KeyboardSnapshot &expected, int mode)
{
    if (mode != 0 && mode != 1) return failed("Neplatný režim rollover (povoleno jen 0/1).");
    DimCompatibleLock lock;
    std::string error;
    if (!lock.acquire(error)) return failed(error);
    if (lock.isDimActive()) {
        return failed("gk650k-omnis-dim je v režimu OFF. Nejdřív spusť dim on.");
    }
    KeyboardSnapshot current;
    if (!checkSnapshot(expected, current, error)) return failed(error);
    if (current.profile != 0 || expected.profile != 0 ||
        current.rolloverMode < 0 || current.rolloverMode > 1 ||
        current.pollingRate != 0 ||
        expected.rolloverMode != current.rolloverMode ||
        expected.pollingRate != current.pollingRate ||
        expected.modeParameters != current.modeParameters) {
        return failed("NKRO bylo ověřeno jen v profilu 0 při polling=1000 Hz. "
                      "Při změně konfigurace nejdřív obnov stav aplikace.");
    }
    if (current.rolloverMode == mode) return success("Režim rollover již odpovídá volbě.");

    HidConfigDevice device;
    if (!device.open(current.devicePath, error)) return failed(error);
    rollover_config::Image before{};
    if (!device.readConfigImage(before, error)) return failed(error);
    if (!rollover_config::matchesSnapshot(before, current)) {
        return failed("Úplná konfigurace nesouhlasí s načteným stavem; zápis NKRO odmítnut.");
    }
    std::string backupPath;
    if (!saveConfigurationBackup(before, "nkro", backupPath, error)) return failed(error);
    const auto packet = ev2::makeRolloverWriteRequest(0, static_cast<std::uint8_t>(mode));
    std::string writeError;
    const bool sent = device.configuration({packet}, writeError);
    rollover_config::Image after{};
    std::string readError;
    const bool readOk = device.readConfigImage(after, readError);
    if (sent && readOk && rollover_config::onlyFlagChanged(
            before, after, static_cast<std::uint8_t>(mode))) {
        return {true, "NKRO/6KRO zapsáno a ověřeno porovnáním celé konfigurace.", backupPath};
    }

    // A write may have committed even if ACK was lost. Try to put the old
    // single byte back before returning an error to the GUI.
    const auto restore = ev2::makeRolloverWriteRequest(0, before[rollover_config::kFlagOffset]);
    std::string restoreError;
    bool restored = readOk && after == before;
    if (!restored && device.configuration({restore}, restoreError)) {
        rollover_config::Image recovered{};
        std::string verifyError;
        restored = device.readConfigImage(recovered, verifyError) && recovered == before;
        if (!restored && restoreError.empty()) restoreError = verifyError;
    }
    std::string message = "NKRO zápis nebyl bezpečně ověřen.";
    if (!sent) message += " Zápis: " + writeError + ".";
    if (!readOk) message += " Kontrola: " + readError + ".";
    message += restored ? " Původní konfigurace byla automaticky obnovena a ověřena."
                        : " POZOR: Obnovení celé konfigurace se nepotvrdilo. "
                          "Před dalšími zápisy zkontroluj klávesnici a zálohu.";
    if (!restored && !restoreError.empty()) message += " Obnova: " + restoreError + ".";
    return {false, message, backupPath};
}

KeyboardWriteResult setKeyboardPollingRate(const KeyboardSnapshot &expected, int rate)
{
    if (rate < 0 || rate > 3) {
        return failed("Neplatný polling rate (povoleno jen 0..3).");
    }
    DimCompatibleLock lock;
    std::string error;
    if (!lock.acquire(error)) return failed(error);
    if (lock.isDimActive()) {
        return failed("gk650k-omnis-dim je v režimu OFF. Nejdřív spusť dim on.");
    }
    KeyboardSnapshot current;
    if (!checkSnapshot(expected, current, error)) return failed(error);
    if (current.profile != 0 || expected.profile != 0 ||
        current.rolloverMode < 0 || current.rolloverMode > 1 ||
        current.pollingRate < 0 || current.pollingRate > 3 ||
        expected.rolloverMode != current.rolloverMode ||
        expected.pollingRate != current.pollingRate ||
        expected.modeParameters != current.modeParameters) {
        return failed("Polling rate je znám jen pro profil 0 a hodnoty 0..3. "
                      "Při změně konfigurace nejdřív obnov stav aplikace.");
    }
    if (current.pollingRate == rate) {
        return success("Polling rate již odpovídá požadované volbě.");
    }

    HidConfigDevice device;
    if (!device.open(current.devicePath, error)) return failed(error);
    rollover_config::Image before{};
    if (!device.readConfigImage(before, error)) return failed(error);
    if (!rollover_config::matchesSnapshot(before, current)) {
        return failed("Úplná konfigurace nesouhlasí s načteným stavem; polling zápis odmítnut.");
    }
    std::string backupPath;
    if (!saveConfigurationBackup(before, "polling", backupPath, error)) return failed(error);
    const auto packet = ev2::makePollingWriteRequest(0, static_cast<std::uint8_t>(rate));
    std::string writeError;
    const bool sent = device.configuration({packet}, writeError);
    rollover_config::Image after{};
    std::string readError;
    const bool readOk = device.readConfigImage(after, readError);
    if (sent && readOk && rollover_config::onlyPollingChanged(
            before, after, static_cast<std::uint8_t>(rate))) {
        return {true, "Polling rate zapsán a ověřen porovnáním celé konfigurace. "
                      "Skutečná frekvence USB zatím nebyla změřena.", backupPath};
    }

    // Even with a lost acknowledgement the write might have committed.
    // Restore only offset 0x0016; all other configuration bytes are preserved.
    const auto restore = ev2::makePollingWriteRequest(0, before[rollover_config::kPollingOffset]);
    std::string restoreError;
    bool restored = readOk && after == before;
    if (!restored && device.configuration({restore}, restoreError)) {
        rollover_config::Image recovered{};
        std::string verifyError;
        restored = device.readConfigImage(recovered, verifyError) && recovered == before;
        if (!restored && restoreError.empty()) restoreError = verifyError;
    }
    std::string message = "Polling zápis se nepodařilo bezpečně ověřit.";
    if (!sent) message += " Zápis: " + writeError + ".";
    if (!readOk) message += " Kontrola: " + readError + ".";
    message += restored ? " Původní konfigurace byla automaticky obnovena a ověřena."
                        : " POZOR: Obnovení celé konfigurace se nepotvrdilo. "
                          "Před dalšími zápisy zkontroluj klávesnici a zálohu.";
    if (!restored && !restoreError.empty()) message += " Obnova: " + restoreError + ".";
    return {false, message, backupPath};
}

KeyboardWriteResult setKeyboardSideLedMode(const KeyboardSnapshot &expected, int index)
{
    if (!side_led::validIndex(index)) return failed("Neznámý režim bočního RGB (povoleno 1 až 12).");
    DimCompatibleLock lock;
    std::string error;
    if (!lock.acquire(error)) return failed(error);
    if (lock.isDimActive()) {
        return failed("gk650k-omnis-dim je ve stavu OFF. Nejdřív použij dim on.");
    }
    KeyboardSnapshot current;
    if (!checkSnapshot(expected, current, error)) return failed(error);
    if (current.profile != 0 || expected.profile != 0 ||
        current.rolloverMode < 0 || current.rolloverMode > 1 ||
        current.pollingRate < 0 || current.pollingRate > 3 ||
        current.sideLedMode < 0 ||
        expected.sideLedBytes != current.sideLedBytes ||
        expected.sideLedMode != current.sideLedMode ||
        expected.rolloverMode != current.rolloverMode ||
        expected.pollingRate != current.pollingRate ||
        expected.modeParameters != current.modeParameters) {
        return failed("Stav bočního RGB není známý nebo se změnil. Nejdřív obnov stav aplikace.");
    }
    if (current.sideLedMode == index) return success("Boční RGB je již nastaveno na tento režim.");

    HidConfigDevice device;
    if (!device.open(current.devicePath, error)) return failed(error);
    rollover_config::Image before{};
    if (!device.readConfigImage(before, error)) return failed(error);
    if (!rollover_config::matchesSnapshot(before, current) ||
        side_led::indexOf({{before[0x1B], before[0x1C], before[0x1D]}}) != current.sideLedMode) {
        return failed("Úplná konfigurace nesouhlasí s načteným stavem; zápis bočního RGB odmítnut.");
    }
    std::string backupPath;
    if (!saveConfigurationBackup(before, "sideled", backupPath, error)) return failed(error);
    const auto target = side_led::kModes[static_cast<std::size_t>(index)];
    const auto write = ev2::makeSideLedWriteRequest(0, target);
    std::string writeError;
    const bool sent = device.configuration({write}, writeError);
    rollover_config::Image after{};
    std::string readError;
    const bool readOk = device.readConfigImage(after, readError);
    if (sent && readOk && rollover_config::onlySideLedChanged(before, after, target)) {
        return {true, "Režim bočního RGB zapsán; ověřeno 192 bajtů konfigurace. Vizuální efekt zatím není ověřen.",
                backupPath};
    }

    // ACK can be lost after commit; restore only the three side LED bytes.
    const side_led::Values original{{before[0x1B], before[0x1C], before[0x1D]}};
    const auto restore = ev2::makeSideLedWriteRequest(0, original);
    std::string restoreError;
    bool restored = readOk && after == before;
    if (!restored && device.configuration({restore}, restoreError)) {
        rollover_config::Image recovered{};
        std::string verifyError;
        restored = device.readConfigImage(recovered, verifyError) && recovered == before;
        if (!restored && restoreError.empty()) restoreError = verifyError;
    }
    std::string message = "Zápis bočního RGB se nepodařilo bezpečně ověřit.";
    if (!sent) message += " Zápis: " + writeError + ".";
    if (!readOk) message += " Kontrola: " + readError + ".";
    message += restored ? " Původní konfigurace byla obnovena a ověřena."
                        : " POZOR: obnovení nebylo ověřeno; před dalším zápisem zkontroluj klávesnici a zálohu.";
    if (!restored && !restoreError.empty()) message += " Obnova: " + restoreError + ".";
    return {false, message, backupPath};
}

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
