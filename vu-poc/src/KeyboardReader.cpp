#include "KeyboardReader.h"
#include "EvisionInputFix.h"
#include "EvisionProtocol.h"
#include "KeyboardEffects.h"

#include <hidapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

constexpr std::array<unsigned char, 9> kVendorCollection = {
    0x06, 0x1C, 0xFF, 0x09, 0x92, 0xA1, 0x01, 0x85, 0x04
};

std::vector<std::string> findVendorInterfaces()
{
    std::vector<std::string> matches;
    std::error_code error;
    if (!fs::is_directory("/sys/class/hidraw", error)) {
        return matches;
    }
    for (const auto &entry : fs::directory_iterator("/sys/class/hidraw", error)) {
        if (error) break;
        const fs::path name = entry.path().filename();
        if (name.string().rfind("hidraw", 0) != 0) continue;

        const fs::path base = entry.path() / "device";
        std::ifstream uevent(base / "uevent");
        if (!uevent) continue;
        std::string line;
        bool matchedId = false;
        while (std::getline(uevent, line)) {
            if (line == "HID_ID=0003:00003299:00004EA2") {
                matchedId = true;
                break;
            }
        }
        if (!matchedId) continue;

        std::ifstream descriptor(base / "report_descriptor", std::ios::binary);
        if (!descriptor) continue;
        const std::vector<unsigned char> bytes(
            (std::istreambuf_iterator<char>(descriptor)),
            std::istreambuf_iterator<char>());
        if (std::search(bytes.begin(), bytes.end(), kVendorCollection.begin(),
                        kVendorCollection.end()) == bytes.end()) {
            continue;
        }
        const fs::path node = fs::path("/dev") / name;
        if (fs::exists(node, error) && fs::is_character_file(node, error)) {
            matches.push_back(node.string());
        }
    }
    std::sort(matches.begin(), matches.end());
    return matches;
}

bool readFromHid(hid_device *device, std::uint8_t command,
                 std::uint16_t offset, std::uint8_t size,
                 std::vector<unsigned char> &payload, std::string &error)
{
    const ev2::Report request = ev2::makeReadRequest(command, offset, size);
    if (hid_write(device, request.data(), request.size()) !=
        static_cast<int>(request.size())) {
        error = "HID: odeslání požadavku se nezdařilo";
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    std::array<unsigned char, ev2::kReportSize> response{};
    while (std::chrono::steady_clock::now() < deadline) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now());
        const int timeoutMs = std::max(1, static_cast<int>(remaining.count()));
        const int count = hid_read_timeout(device, response.data(),
                                           response.size(), timeoutMs);
        if (count < 0) {
            error = "HID: chyba při čtení odpovědi";
            return false;
        }
        if (count == 0) continue;
        // Input events of other report IDs are never recorded or displayed.
        if (count < 8 || response[0] != ev2::kReportId ||
            response[3] != command || response[1] != request[1] ||
            response[2] != request[2] || response[5] != request[5] ||
            response[6] != request[6]) {
            continue;
        }
        return ev2::parseReadReply(request, response.data(), count, payload, error);
    }
    error = "HID: vypršel čas při čekání na odpověď (3 s)";
    return false;
}

std::string rgbHex(unsigned char r, unsigned char g, unsigned char b)
{
    std::ostringstream output;
    output << '#' << std::uppercase << std::hex << std::setfill('0')
           << std::setw(2) << static_cast<int>(r)
           << std::setw(2) << static_cast<int>(g)
           << std::setw(2) << static_cast<int>(b);
    return output.str();
}

} // namespace

bool prepareKeyboardInput(std::string &error)
{
    const auto paths = findVendorInterfaces();
    if (paths.size() != 1) {
        error = "Expected exactly one GK650K vendor HID interface";
        return false;
    }
    return evision_input::prepare(paths.front(), error);
}

KeyboardSnapshot readKeyboardSnapshot()
{
    KeyboardSnapshot state;
    const auto paths = findVendorInterfaces();
    if (paths.empty()) {
        state.message = "Nenalezeno vendor HID rozhraní GK650K (3299:4EA2, FF1C/0092).";
        return state;
    }
    if (paths.size() != 1) {
        state.message = "Nalezeno více kompatibilních HID zařízení; automatický výběr není bezpečný.";
        return state;
    }
    state.devicePath = paths.front();
    if (!evision_input::prepare(state.devicePath, state.message)) return state;

    if (hid_init() != 0) {
        state.message = "Nepodařilo se inicializovat HIDAPI.";
        return state;
    }
    hid_device *device = hid_open_path(state.devicePath.c_str());
    if (device == nullptr) {
        state.message = "Nelze otevřít " + state.devicePath +
                        ". Zkontroluj oprávnění k hidraw (udev/uaccess).";
        hid_exit();
        return state;
    }

    std::vector<unsigned char> cap;
    std::vector<unsigned char> data;
    std::string error;
    bool success = readFromHid(device, ev2::kReadCapabilities, 0, 7, cap, error);
    if (success && (cap.size() != 7 || cap[0] != 0xAA || cap[1] != 0x55)) {
        error = "EVision: nesouhlasí signatura AA 55.";
        success = false;
    }
    if (success) {
        state.mapSize = cap[5];
        state.macroCapacity = cap[6] * 128;
        success = readFromHid(device, ev2::kReadConfig, 0, 1, data, error);
    }
    if (success) {
        state.profile = data[0];
        if (state.profile > 2) {
            error = "EVision: neplatný aktivní profil (mimo rozsah 0..2).";
            success = false;
        }
    }
    if (success) {
        const auto offset = static_cast<std::uint16_t>(1 + state.profile * 0x40);
        success = readFromHid(device, ev2::kReadConfig, offset, 0x2B, data, error);
    }
    if (success) {
        state.mode = data[0];
        state.brightness = data[1];
        state.speed = data[2];
        state.direction = data[3];
        state.randomColor = keyboard_effects::decodeRandomColorFlag(data[4]);
        state.modeColor = rgbHex(data[5], data[6], data[7]);
        state.customBank = data[0x19];
        state.effectPreset = data[0x11];
        std::copy_n(data.begin(), state.modeParameters.size(),
                    state.modeParameters.begin());
        state.ok = true;
        state.message = "Připojeno. Konfigurace pouze přečtena, nic nebylo změněno.";
    } else {
        state.message = error;
    }

    hid_close(device);
    hid_exit();
    return state;
}

KeyboardColorBank readKeyboardColorBank(const KeyboardSnapshot &snapshot, int bank)
{
    KeyboardColorBank result;
    if (!snapshot.ok || snapshot.devicePath.empty()) {
        result.message = "RGB: klávesnice není připojená.";
        return result;
    }
    if (snapshot.mode != 0x14) {
        result.message = "RGB: vlastní banka je dostupná jen v režimu Custom.";
        return result;
    }
    if (bank < 0) bank = snapshot.customBank;
    if (bank < 0 || bank > 9 || snapshot.customBank < 0 ||
        snapshot.customBank > 9 || snapshot.mapSize < 1 || snapshot.mapSize > 126) {
        result.message = "RGB: neplatné parametry vlastní banky.";
        return result;
    }
    if (!evision_input::prepare(snapshot.devicePath, result.message)) return result;
    if (hid_init() != 0) {
        result.message = "RGB: nepodařilo se inicializovat HIDAPI.";
        return result;
    }
    hid_device *device = hid_open_path(snapshot.devicePath.c_str());
    if (device == nullptr) {
        result.message = "RGB: nelze otevřít HID rozhraní.";
        hid_exit();
        return result;
    }
    const std::size_t length = static_cast<std::size_t>(snapshot.mapSize) * 3;
    std::vector<unsigned char> colors;
    colors.reserve(length);
    std::string error;
    bool success = true;
    while (colors.size() < length) {
        const auto offset = static_cast<std::uint16_t>(bank * ev2::kGk650RgbBytes + colors.size());
        const auto count = static_cast<std::uint8_t>(
            std::min<std::size_t>(ev2::kMaximumPayload, length - colors.size()));
        std::vector<unsigned char> packet;
        if (!readFromHid(device, ev2::kReadCustomColors, offset, count, packet, error)) {
            success = false;
            break;
        }
        colors.insert(colors.end(), packet.begin(), packet.end());
    }
    hid_close(device);
    hid_exit();
    if (!success || colors.size() != length) {
        result.message = "RGB: " + (error.empty() ? std::string("neúplný rámec") : error);
        return result;
    }
    result.bank = bank;
    for (std::size_t i = 0; i < colors.size(); i += 3) {
        result.rgbSlots.push_back({colors[i], colors[i + 1], colors[i + 2]});
    }
    result.ok = true;
    result.message = "RGB banka úspěšně přečtena.";
    return result;
}
