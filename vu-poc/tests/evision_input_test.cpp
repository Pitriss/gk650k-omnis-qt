#include "EvisionInputFix.h"
#include <linux/input.h>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

namespace {
constexpr std::uint32_t first = 0xc0500;
constexpr std::uint32_t last = 0xc06ff;
using Map = std::map<std::uint32_t, std::uint32_t>;
void require(bool result, const char *message)
{
    if (!result) { std::cerr << message << '\n'; std::exit(1); }
}
Map initial()
{
    Map m = {{0xc00e2, KEY_MUTE}, {0xc00e9, KEY_VOLUMEUP}, {0xc00ea, KEY_VOLUMEDOWN},
             {0xc00cd, KEY_PLAYPAUSE}, {0xc0701, KEY_UNKNOWN}};
    for (auto s = first; s <= last; ++s) m[s] = KEY_UNKNOWN;
    return m;
}
}
int main()
{
    Map m = initial();
    std::string error;
    unsigned int writes = 0;
    const auto read = [&](std::uint32_t s, std::uint32_t &v, std::string &why) {
        const auto i = m.find(s);
        if (i == m.end()) { why = "missing mapping"; return false; }
        v = i->second; return true;
    };
    const auto write = [&](std::uint32_t s, std::uint32_t v, std::string &) {
        require(s >= first && s <= last, "write outside proprietary range");
        ++writes; m[s] = v; return true;
    };
    require(evision_input::correctMappings(read, write, error), "initial mapping failed");
    require(writes == 512, "wrong number of changes");
    for (auto s = first; s <= last; ++s) require(m[s] == KEY_RESERVED, "phantom mapping remains");
    require(m[0xc00e2] == KEY_MUTE && m[0xc00e9] == KEY_VOLUMEUP &&
            m[0xc00ea] == KEY_VOLUMEDOWN && m[0xc00cd] == KEY_PLAYPAUSE &&
            m[0xc0701] == KEY_UNKNOWN, "unrelated mapping changed");
    require(evision_input::correctMappings(read, write, error) && writes == 512, "not idempotent");
    m = initial(); m[first] = KEY_RESERVED; m[first+1] = KEY_A;
    const auto custom = m; writes = 0;
    require(!evision_input::correctMappings(read, write, error) && m == custom && !writes,
            "custom mapping was overwritten");
    m = initial(); m[0xc00e9] = KEY_F22; const auto customMedia = m;
    require(!evision_input::correctMappings(read, write, error) && m == customMedia && !writes,
            "custom media mapping was overwritten");
    m = initial(); m[first] = KEY_RESERVED; const auto before = m;
    const auto failWrite = [&](std::uint32_t s, std::uint32_t v, std::string &why) {
        if (s == first+20 && v == KEY_RESERVED) { why = "simulated ioctl failure"; return false; }
        m[s] = v; return true;
    };
    require(!evision_input::correctMappings(read, failWrite, error) && m == before,
            "failed transaction did not roll back");
    m = initial(); const auto beforeReadback = m;
    const auto badReadback = [&](std::uint32_t s, std::uint32_t v, std::string &) {
        if (s != first+3 || v != KEY_RESERVED) m[s] = v;
        return true;
    };
    require(!evision_input::correctMappings(read, badReadback, error) && m == beforeReadback,
            "readback mismatch did not roll back");
    require(!evision_input::prepare("/dev/null", error), "invalid device accepted");
    std::cout << "PASS: mapping, media preservation, idempotence, custom mapping rejection, rollback, invalid device\n";
}
