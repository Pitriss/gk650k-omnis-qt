#include "EvisionProtocol.h"
#include "KeyboardReader.h"

#include <hidapi/hidapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;

struct SavedBrightness {
    int profile;
    int brightness;
};

[[noreturn]] void fail(const std::string &message)
{
    throw std::runtime_error(message);
}

fs::path stateDirectory()
{
    if (const char *dir = std::getenv("XDG_STATE_HOME"); dir && *dir) {
        return fs::path(dir);
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return fs::path(home) / ".local" / "state";
    }
    fail("Neni nastaven XDG_STATE_HOME ani HOME.");
}

class StateLock {
public:
    explicit StateLock(const fs::path &dir)
    {
        fs::create_directories(dir);
        const auto file = (dir / "gk650k-omnis-dim.lock").string();
        fd_ = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd_ < 0) {
            fail("Nelze otevrit zamek gk650k-omnis-dim: " +
                 std::string(std::strerror(errno)));
        }
        if (::flock(fd_, LOCK_EX) != 0) {
            const int savedErrno = errno;
            ::close(fd_);
            fd_ = -1;
            fail("Nelze zamknout stav gk650k-omnis-dim: " +
                 std::string(std::strerror(savedErrno)));
        }
    }
    ~StateLock() { if (fd_ >= 0) ::close(fd_); }
    StateLock(const StateLock &) = delete;
    StateLock &operator=(const StateLock &) = delete;
private:
    int fd_ = -1;
};

std::optional<SavedBrightness> readState(const fs::path &path)
{
    if (!fs::exists(path)) return std::nullopt;
    std::ifstream input(path);
    int profile = -1;
    int brightness = -1;
    std::string extra;
    if (!(input >> profile >> brightness) || (input >> extra) ||
        profile < 0 || profile > 2 || brightness < 1 || brightness > 10) {
        fail("Neplatny ulozeny stav: " + path.string());
    }
    return SavedBrightness{profile, brightness};
}

void writeState(const fs::path &path, SavedBrightness state)
{
    const auto temporary = path.string() + ".tmp." + std::to_string(::getpid());
    const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL |
                                           O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) fail("Nelze vytvorit soubor se stavem: " + temporary);
    const std::string content = std::to_string(state.profile) + " " +
                                std::to_string(state.brightness) + "\n";
    const ssize_t written = ::write(fd, content.data(), content.size());
    const int closed = ::close(fd);
    if (written != static_cast<ssize_t>(content.size()) || closed != 0 ||
        ::rename(temporary.c_str(), path.c_str()) != 0) {
        ::unlink(temporary.c_str());
        fail("Nelze ulozit puvodni jas klavesnice.");
    }
}

class Device {
public:
    explicit Device(const std::string &path)
    {
        if (hid_init() != 0) fail("hid_init selhalo.");
        initialized_ = true;
        handle_ = hid_open_path(path.c_str());
        if (!handle_) {
            hid_exit();
            initialized_ = false;
            fail("Nelze otevrit HID zarizeni: " + path);
        }
    }
    ~Device()
    {
        if (handle_) hid_close(handle_);
        if (initialized_) hid_exit();
    }
    Device(const Device &) = delete;
    Device &operator=(const Device &) = delete;

    void command(const ev2::Report &request)
    {
        if (hid_write(handle_, request.data(), request.size()) !=
            static_cast<int>(request.size())) {
            fail("HID write selhal (prikaz " + std::to_string(request[3]) + ").");
        }
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        std::array<unsigned char, ev2::kReportSize> reply{};
        while (std::chrono::steady_clock::now() < end) {
            const auto rest = std::chrono::duration_cast<std::chrono::milliseconds>(
                end - std::chrono::steady_clock::now());
            const int count = hid_read_timeout(handle_, reply.data(), reply.size(),
                                               std::max(1, static_cast<int>(rest.count())));
            if (count < 0) fail("HID read selhal.");
            if (count == 0) continue;
            if (count < 8 || reply[0] != ev2::kReportId ||
                reply[3] != request[3] || reply[1] != request[1] ||
                reply[2] != request[2] || reply[5] != request[5] ||
                reply[6] != request[6]) {
                continue; // unrelated HID input, never log keypresses
            }
            std::string error;
            if (!ev2::parseConfigureReply(request, reply.data(), count, error)) {
                fail(error);
            }
            return;
        }
        fail("EVision: timeout pri cekani na potvrzeni.");
    }
private:
    bool initialized_ = false;
    hid_device *handle_ = nullptr;
};

KeyboardSnapshot snapshot()
{
    const auto state = readKeyboardSnapshot();
    if (!state.ok) fail(state.message);
    if (state.profile < 0 || state.profile > 2 ||
        state.brightness < 0 || state.brightness > 10) {
        fail("Neplatny profil nebo jas z klavesnice.");
    }
    return state;
}

void setBrightness(const KeyboardSnapshot &initial, int target)
{
    Device device(initial.devicePath);
    device.command(ev2::makeConfigureRequest(ev2::kBeginConfigure));
    try {
        device.command(ev2::makeBrightnessWriteRequest(
            static_cast<std::uint8_t>(initial.profile),
            static_cast<std::uint8_t>(target)));
    } catch (...) {
        try { device.command(ev2::makeConfigureRequest(ev2::kEndConfigure)); }
        catch (...) { /* keep original error; state file remains for recovery */ }
        throw;
    }
    device.command(ev2::makeConfigureRequest(ev2::kEndConfigure));
}

void verify(const KeyboardSnapshot &initial, int target)
{
    const auto now = snapshot();
    if (now.profile != initial.profile || now.brightness != target) {
        fail("Kontrola po zapisu nesouhlasi; puvodni jas zustal ulozen pro obnoveni.");
    }
}

int run(const std::string &action)
{
    const auto dir = stateDirectory();
    StateLock lock(dir);
    const fs::path stateFile = dir / "gk650k-omnis-dim.state";
    const auto saved = readState(stateFile);

    if (action == "on" && !saved) {
        return 0;
    }

    const auto current = snapshot();
    if (action == "off") {
        if (saved) {
            if (saved->profile == current.profile && current.brightness == 0) {
                return 0;
            }
            fail("Existuje predchozi dim stav; nejdrive spust 'on'.");
        }
        if (current.brightness == 0) {
            return 0;
        }
        writeState(stateFile, {current.profile, current.brightness});
        setBrightness(current, 0);
        verify(current, 0);
        return 0;
    }

    if (current.profile != saved->profile) {
        fail("Aktivni profil se zmenil; obnova jasu odmitnuta, ulozeny stav zachovan.");
    }
    if (current.brightness != 0) {
        fs::remove(stateFile); // user already restored/changed brightness manually
        return 0;
    }
    setBrightness(current, saved->brightness);
    verify(current, saved->brightness);
    fs::remove(stateFile);
    return 0;
}

} // namespace

int main(int argc, char *argv[])
{
    if (argc != 2 || (std::string(argv[1]) != "off" &&
                      std::string(argv[1]) != "on")) {
        std::cerr << "Pouziti: gk650k-omnis-dim off|on\n";
        return 2;
    }
    ::umask(0077);
    try {
        return run(argv[1]);
    } catch (const std::exception &error) {
        std::cerr << "gk650k-omnis-dim: " << error.what() << '\n';
        return 1;
    }
}
