#include "EvisionInputFix.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <linux/input.h>
#include <sstream>
#include <string>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <fcntl.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace evision_input {
namespace {
namespace fs = std::filesystem;
constexpr std::uint32_t firstScan = 0x000c0500;
constexpr std::uint32_t lastScan = 0x000c06ff;
constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 3> media = {{
    {0x000c00e2, KEY_MUTE}, {0x000c00e9, KEY_VOLUMEUP},
    {0x000c00ea, KEY_VOLUMEDOWN}
}};
constexpr char consumerModalias[] = "input:b0003v3299p4EA2e0111-e0,1,2,3,4,14,k";
constexpr std::array<unsigned char, 23> consumerDescriptor = {{
    0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01, 0x85, 0x03,
    0x15, 0x00, 0x26, 0xff, 0x1f, 0x19, 0x00, 0x2a,
    0xff, 0x1f, 0x75, 0x10, 0x95, 0x01, 0x81
}};
constexpr std::array<unsigned char, 9> vendorDescriptor = {{
    0x06, 0x1c, 0xff, 0x09, 0x92, 0xa1, 0x01, 0x85, 0x04
}};
struct Fd {
    explicit Fd(int fd) : value(fd) {}
    ~Fd() { if (value >= 0) close(value); }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    int value;
};
std::string line(const fs::path &path)
{
    std::ifstream file(path);
    std::string result;
    std::getline(file, result);
    return result;
}
std::string hex(std::uint32_t v)
{
    std::ostringstream out;
    out << "0x" << std::hex << v;
    return out.str();
}
std::string sysError(const std::string &prefix)
{
    const int saved = errno;
    return prefix + ": " + std::strerror(saved);
}
input_keymap_entry entry(std::uint32_t scan, std::uint32_t keycode = 0)
{
    input_keymap_entry e{};
    e.len = sizeof(scan);
    e.keycode = keycode;
    std::memcpy(e.scancode, &scan, sizeof(scan));
    return e;
}
bool checkMedia(const ReadMapping &read, std::string &error)
{
    for (const auto &mapping : media) {
        std::uint32_t code = 0;
        if (!read(mapping.first, code, error)) return false;
        if (code != mapping.second) {
            error = "EVision: unexpected media mapping " + hex(mapping.first) +
                    " -> " + std::to_string(code) + "; refusing to change custom mappings";
            return false;
        }
    }
    return true;
}
bool checkUnknownReleased(int fd, std::string &error)
{
    std::array<unsigned char, (KEY_MAX + 8) / 8> keys{};
    if (ioctl(fd, EVIOCGKEY(keys.size()), keys.data()) < 0) {
        error = sysError("EVision: EVIOCGKEY");
        return false;
    }
    if (keys[KEY_UNKNOWN / 8] & (1u << (KEY_UNKNOWN % 8))) {
        error = "EVision: KEY_UNKNOWN is already stuck; reconnect the keyboard before starting";
        return false;
    }
    return true;
}
}

bool correctMappings(const ReadMapping &read, const WriteMapping &write,
                     std::string &error)
{
    // Do not touch standard media keys, even if the user has customized them.
    // Refuse unexpected layouts rather than silently overriding anything.
    if (!checkMedia(read, error)) return false;
    std::vector<std::uint32_t> plan;
    for (std::uint32_t scan = firstScan; scan <= lastScan; ++scan) {
        std::uint32_t code = 0;
        if (!read(scan, code, error)) return false;
        if (code == KEY_UNKNOWN) plan.push_back(scan);
        else if (code != KEY_RESERVED) {
            error = "EVision: unexpected mapping " + hex(scan) + " -> " +
                    std::to_string(code) + "; no mappings changed";
            return false;
        }
    }
    std::vector<std::uint32_t> changed;
    auto rollback = [&]() {
        for (auto i = changed.rbegin(); i != changed.rend(); ++i) {
            std::string why;
            std::uint32_t code = 0;
            if (!write(*i, KEY_UNKNOWN, why) || !read(*i, code, why) || code != KEY_UNKNOWN) {
                error += "; rollback failed for " + hex(*i) + "; reconnect GK650K";
            }
        }
        return false;
    };
    for (const auto scan : plan) {
        if (!write(scan, KEY_RESERVED, error)) return rollback();
        changed.push_back(scan);
    }
    for (std::uint32_t scan = firstScan; scan <= lastScan; ++scan) {
        std::uint32_t code = 0;
        if (!read(scan, code, error)) return rollback();
        if (code != KEY_RESERVED) {
            error = "EVision: keymap readback mismatch for " + hex(scan);
            return rollback();
        }
    }
    if (!checkMedia(read, error)) return rollback();
    return true;
}

bool prepare(const std::string &hidrawPath, std::string &error)
{
    std::error_code ec;
    const fs::path raw(hidrawPath);
    if (raw.parent_path() != "/dev" || raw.filename().string().rfind("hidraw", 0) != 0) {
        error = "EVision: invalid hidraw path";
        return false;
    }
    const auto hid = fs::canonical(fs::path("/sys/class/hidraw") / raw.filename() / "device", ec);
    if (ec || hid.filename().string().rfind("0003:3299:4EA2.", 0) != 0 ||
        line(hid.parent_path() / "bInterfaceNumber") != "01") {
        error = "EVision: GK650K extended HID interface not found";
        return false;
    }
    std::ifstream descriptor(hid / "report_descriptor", std::ios::binary);
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(descriptor)), {});
    const auto consumer = std::search(bytes.begin(), bytes.end(),
                                      consumerDescriptor.begin(), consumerDescriptor.end());
    if (consumer == bytes.end() || bytes.end() - consumer <= static_cast<std::ptrdiff_t>(consumerDescriptor.size()) ||
        consumer[consumerDescriptor.size()] != 0x00 ||
        std::search(bytes.begin(), bytes.end(), vendorDescriptor.begin(), vendorDescriptor.end()) == bytes.end()) {
        error = "EVision: unsupported GK650K HID report descriptor";
        return false;
    }
    std::vector<fs::path> matches;
    for (const auto &item : fs::directory_iterator("/sys/class/input", ec)) {
        if (ec) break;
        if (item.path().filename().string().rfind("event", 0) != 0) continue;
        std::error_code local;
        const auto input = fs::canonical(item.path() / "device", local);
        if (local || input.parent_path().parent_path() != hid) continue;
        if (line(input / "modalias").rfind(consumerModalias, 0) == 0) matches.push_back(item.path());
    }
    if (ec || matches.size() != 1) {
        error = "EVision: expected exactly one Consumer Control event node on " + hidrawPath;
        return false;
    }
    const auto node = fs::path("/dev/input") / matches.front().filename();
    Fd fd(open(node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW));
    if (fd.value < 0) {
        error = sysError("EVision: cannot open " + node.string()) +
                "; check the device-specific uaccess rule; do not run the RGB program as root";
        return false;
    }
    struct stat st{};
    unsigned int ma = 0, mi = 0;
    char separator = 0;
    std::istringstream dev(line(matches.front() / "dev"));
    if (!(dev >> ma >> separator >> mi) || separator != ':' || fstat(fd.value, &st) < 0 ||
        !S_ISCHR(st.st_mode) || major(st.st_rdev) != ma || minor(st.st_rdev) != mi) {
        error = "EVision: input device changed during discovery";
        return false;
    }
    input_id id{};
    if (ioctl(fd.value, EVIOCGID, &id) < 0 || id.bustype != BUS_USB ||
        id.vendor != 0x3299 || id.product != 0x4ea2 || id.version != 0x0111) {
        error = "EVision: input device identity mismatch";
        return false;
    }
    if (!checkUnknownReleased(fd.value, error)) return false;
    const ReadMapping read = [&](std::uint32_t scan, std::uint32_t &code, std::string &why) {
        auto e = entry(scan);
        if (ioctl(fd.value, EVIOCGKEYCODE_V2, &e) < 0) {
            why = sysError("EVision: read mapping " + hex(scan));
            return false;
        }
        code = e.keycode;
        return true;
    };
    const WriteMapping write = [&](std::uint32_t scan, std::uint32_t code, std::string &why) {
        auto e = entry(scan, code);
        if (ioctl(fd.value, EVIOCSKEYCODE_V2, &e) < 0) {
            why = sysError("EVision: set mapping " + hex(scan));
            return false;
        }
        return true;
    };
    if (!correctMappings(read, write, error)) return false;
    // The firmware may continue sending notifications after configuration.
    // Deliberately keep the volatile correction until disconnect; reverting it
    // on exit could reintroduce phantom key presses. No files are changed.
    return checkUnknownReleased(fd.value, error);
}
}
