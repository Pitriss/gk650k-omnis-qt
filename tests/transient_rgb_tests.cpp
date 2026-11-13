#include "EvisionProtocol.h"

#include <array>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <stdexcept>
#include <string>

int main()
{
    std::array<unsigned char, ev2::kGk650RgbBytes> frame{};
    for (std::size_t i = 0; i < frame.size(); ++i) {
        frame[i] = static_cast<unsigned char>(i & 255);
    }
    std::size_t packetCount = 0;
    std::size_t written = 0;
    for (std::size_t offset = 0; offset < frame.size(); offset += ev2::kMaximumPayload) {
        const std::size_t amount = std::min(ev2::kMaximumPayload, frame.size() - offset);
        const auto req = ev2::makeTransientRgbRequest(
            static_cast<std::uint16_t>(offset), frame.data() + offset, amount);
        assert(req[0] == 4 && req[3] == 0x12 && req[4] == amount);
        assert(req[5] == (offset & 255) && req[6] == (offset >> 8));
        std::uint16_t checksum = 0;
        for (std::size_t i = 3; i < req.size(); ++i) checksum += req[i];
        assert(req[1] == (checksum & 255) && req[2] == (checksum >> 8));
        for (std::size_t i = 0; i < amount; ++i) assert(req[8+i] == frame[offset+i]);
        std::string error;
        assert(ev2::parseConfigureReply(req, req.data(), req.size(), error));
        auto invalid = req;
        invalid[7] = 1;
        assert(!ev2::parseConfigureReply(req, invalid.data(), invalid.size(), error));
        written += amount;
        ++packetCount;
    }
    assert(written == 378 && packetCount == 7);
    const auto end = ev2::makeEndTransientRgbRequest();
    assert(end[0] == 4 && end[1] == 0x13 && end[3] == 0x13 && end[4] == 0);
    std::string error;
    assert(ev2::parseConfigureReply(end, end.data(), end.size(), error));
    const auto rejected = [&](std::size_t start, std::size_t size) {
        try {
            (void)ev2::makeTransientRgbRequest(static_cast<std::uint16_t>(start),
                                               frame.data(), size);
        } catch (const std::invalid_argument &) {
            return true;
        }
        return false;
    };
    assert(rejected(0, 0));
    assert(rejected(0, 57));
    assert(rejected(377, 2));
    assert(rejected(378, 1));
    return 0;
}
