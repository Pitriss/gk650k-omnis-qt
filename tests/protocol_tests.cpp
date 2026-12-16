#include "EvisionProtocol.h"
#include "RolloverConfig.h"
#include "SideLedModes.h"

#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main()
{
    const auto require = [](bool ok) {
        if (!ok) throw std::runtime_error("EVision V2 protocol test failed");
    };
    const auto caps = ev2::makeReadRequest(ev2::kReadCapabilities, 0, 7);
    const std::array<unsigned char, 8> expectedCaps = {
        0x04, 0x0A, 0x00, 0x03, 0x07, 0x00, 0x00, 0x00
    };
    for (std::size_t i = 0; i < expectedCaps.size(); ++i) {
        require(caps[i] == expectedCaps[i]);
    }
    auto answer = caps;
    const std::array<unsigned char, 7> capabilities = {
        0xAA, 0x55, 0x00, 0x00, 0x17, 0x7E, 0x30
    };
    for (std::size_t i = 0; i < capabilities.size(); ++i) {
        answer[8 + i] = capabilities[i];
    }
    std::string error;
    std::vector<unsigned char> payload;
    require(ev2::parseReadReply(caps, answer.data(), answer.size(), payload, error));
    require(payload.size() == 7 && payload[5] == 126 && payload[6] == 48);

    const auto read = ev2::makeReadRequest(ev2::kReadConfig, 0x20, 32);
    const std::array<unsigned char, 8> expectedRead = {
        0x04, 0x45, 0x00, 0x05, 0x20, 0x20, 0x00, 0x00
    };
    for (std::size_t i = 0; i < expectedRead.size(); ++i) {
        require(read[i] == expectedRead[i]);
    }
    answer = read;
    answer[7] = 1;
    require(!ev2::parseReadReply(read, answer.data(), answer.size(), payload, error));
    answer[7] = 0;
    answer[5] ^= 1;
    require(!ev2::parseReadReply(read, answer.data(), answer.size(), payload, error));
    answer[5] ^= 1;
    require(ev2::parseReadReply(read, answer.data(), answer.size(), payload, error));
    require(payload.size() == 32);

    const auto customColors = ev2::makeReadRequest(ev2::kReadCustomColors, 0x200, 56);
    require(customColors[0] == 4 && customColors[1] == 0x44 &&
            customColors[3] == 0x0A && customColors[4] == 56 &&
            customColors[5] == 0 && customColors[6] == 2);
    auto customAnswer = customColors;
    require(ev2::parseReadReply(customColors, customAnswer.data(),
                                customAnswer.size(), payload, error));
    require(payload.size() == 56);

    bool rejectedWrite = false;
    try {
        (void)ev2::makeReadRequest(0x06, 0, 1);
    } catch (const std::invalid_argument &) {
        rejectedWrite = true;
    }
    require(rejectedWrite);
    // Dim utility may send only configuration begin/end and a single brightness byte.
    const auto begin = ev2::makeConfigureRequest(ev2::kBeginConfigure);
    require(begin[0] == 4 && begin[1] == 1 && begin[3] == 1 && begin[4] == 0);
    const auto off = ev2::makeBrightnessWriteRequest(0, 0);
    require(off[0] == 4 && off[1] == 9 && off[2] == 0 &&
            off[3] == 6 && off[4] == 1 && off[5] == 2 && off[8] == 0);
    const auto highBrightness = ev2::makeBrightnessWriteRequest(0, 10);
    require(highBrightness[1] == 19 && highBrightness[3] == 6 &&
            highBrightness[4] == 1 && highBrightness[5] == 2 &&
            highBrightness[8] == 10);
    bool rejectedHighBrightness = false;
    try { (void)ev2::makeBrightnessWriteRequest(0, 11); }
    catch (const std::invalid_argument &) { rejectedHighBrightness = true; }
    require(rejectedHighBrightness);
    const auto on = ev2::makeBrightnessWriteRequest(2, 3);
    require(on[1] == 0x8C && on[5] == 0x82 && on[8] == 3);
    const auto end = ev2::makeConfigureRequest(ev2::kEndConfigure);
    require(end[1] == 2 && end[3] == 2 && end[4] == 0);
    require(ev2::parseConfigureReply(on, on.data(), on.size(), error));
    auto invalid = on;
    invalid[7] = 1;
    require(!ev2::parseConfigureReply(on, invalid.data(), invalid.size(), error));
    bool rejected = false;
    try { (void)ev2::makeConfigureRequest(0x0B); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    try { (void)ev2::makeBrightnessWriteRequest(3, 1); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);

    // Profile-0 NKRO transaction must be one and only one byte at 0x0014.
    const auto nkro = ev2::makeRolloverWriteRequest(0, 0);
    const auto sixKro = ev2::makeRolloverWriteRequest(0, 1);
    require(nkro.size() == 64 && nkro[0] == 4 && nkro[1] == 0x1B &&
            nkro[2] == 0 && nkro[3] == 6 && nkro[4] == 1 &&
            nkro[5] == 0x14 && nkro[6] == 0 && nkro[7] == 0 &&
            nkro[8] == 0 && nkro[9] == 0);
    require(sixKro[1] == 0x1C && sixKro[8] == 1);
    require(ev2::parseConfigureReply(nkro, nkro.data(), nkro.size(), error));
    rejected = false;
    try { (void)ev2::makeRolloverWriteRequest(1, 0); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    try { (void)ev2::makeRolloverWriteRequest(0, 2); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    // Polling writes are one byte at 0x0016. These are raw OEM values.
    for (std::uint8_t rate = 0; rate <= 3; ++rate) {
        const auto polling = ev2::makePollingWriteRequest(0, rate);
        require(polling.size() == 64 && polling[0] == 0x04 &&
                polling[1] == static_cast<unsigned char>(0x1D + rate) &&
                polling[2] == 0 && polling[3] == 0x06 && polling[4] == 1 &&
                polling[5] == 0x16 && polling[6] == 0 && polling[7] == 0 &&
                polling[8] == rate && polling[9] == 0);
        require(ev2::parseConfigureReply(polling, polling.data(), polling.size(), error));
    }
    rejected = false;
    try { (void)ev2::makePollingWriteRequest(1, 0); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    try { (void)ev2::makePollingWriteRequest(0, 4); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);

    require(side_led::kModes.size() == 12);
    static_assert(side_led::kNames.size() == side_led::kModes.size(),
                  "Side LED mode labels must correspond 1:1 to hardware tuples");
    require(std::string(side_led::kNames[0]) == "Azurová");
    require(std::string(side_led::kNames[3]) == "Vypnuto");
    require(std::string(side_led::kNames[11]) == "Zelená");
    for (std::size_t i = 0; i < side_led::kNames.size(); ++i)
        require(side_led::kNames[i] && side_led::kNames[i][0] != '\0');
    const std::array<side_led::Values, 12> observedModes = {{{4, 4, 0},
        {4, 5, 0}, {4, 6, 0}, {5, 0, 0}, {1, 0, 0}, {2, 0, 0},
        {3, 0, 0}, {4, 0, 1}, {4, 0, 0}, {4, 1, 0}, {4, 2, 0}, {4, 3, 0}}};
    for (std::size_t index = 0; index < observedModes.size(); ++index) {
        const auto tuple = observedModes[index];
        require(side_led::kModes[index] == tuple);
        require(side_led::indexOf(tuple) == static_cast<int>(index));
        const auto write = ev2::makeSideLedWriteRequest(0, tuple);
        require(write.size() == 64 && write[0] == 4 && write[3] == 6 &&
                write[4] == 3 && write[5] == 0x1B && write[6] == 0 &&
                write[7] == 0 && write[8] == tuple[0] &&
                write[9] == tuple[1] && write[10] == tuple[2]);
        std::uint16_t checksum = 0;
        for (std::size_t i = 3; i < write.size(); ++i) checksum += write[i];
        require(write[1] == (checksum & 255) && write[2] == (checksum >> 8));
        for (std::size_t i = 11; i < write.size(); ++i) require(write[i] == 0);
        require(ev2::parseConfigureReply(write, write.data(), write.size(), error));
    }
    require(!side_led::validIndex(-1) && !side_led::validIndex(12));
    require(side_led::indexOf({{0, 0, 0}}) == -1);
    rejected = false;
    try { (void)ev2::makeSideLedWriteRequest(1, side_led::kModes[0]); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    try { (void)ev2::makeSideLedWriteRequest(0, {{4, 7, 0}}); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);

    rollover_config::Image baseline{};
    baseline[0] = 0;
    baseline[1] = 0x14;
    baseline[2] = 5;
    baseline[0x1A] = 9;
    baseline[rollover_config::kFlagOffset] = 1;
    baseline[rollover_config::kPollingOffset] = 0;
    std::copy(side_led::kModes[0].begin(), side_led::kModes[0].end(),
              baseline.begin() + side_led::kOffset);
    KeyboardSnapshot rollSnapshot;
    rollSnapshot.ok = true;
    rollSnapshot.profile = 0;
    rollSnapshot.mapSize = 126;
    rollSnapshot.mode = 0x14;
    rollSnapshot.brightness = 5;
    rollSnapshot.customBank = 9;
    rollSnapshot.rolloverMode = 1;
    rollSnapshot.pollingRate = 0;
    std::copy_n(baseline.begin() + 1, 18, rollSnapshot.modeParameters.begin());
    rollSnapshot.sideLedBytes = side_led::kModes[0];
    rollSnapshot.sideLedMode = 0;
    require(rollover_config::matchesSnapshot(baseline, rollSnapshot));
    // A verified brightness write must not invalidate the next guarded edit.
    auto brighter = baseline;
    brighter[2] = 6;
    auto updated = rollSnapshot;
    updated.setVerifiedBrightness(6);
    require(rollover_config::matchesSnapshot(brighter, updated));
    require(!rollover_config::matchesSnapshot(baseline, updated));
    auto changed = baseline;
    changed[rollover_config::kFlagOffset] = 0;
    require(rollover_config::onlyFlagChanged(baseline, changed, 0));
    require(!rollover_config::onlyFlagChanged(baseline, changed, 1));
    changed[0x1A] = 8; // an RGB bank change is never an acceptable side effect
    require(!rollover_config::onlyFlagChanged(baseline, changed, 0));
    rollSnapshot.pollingRate = 1;
    require(!rollover_config::matchesSnapshot(baseline, rollSnapshot));
    rollSnapshot.pollingRate = 0;
    changed = baseline;
    changed[rollover_config::kPollingOffset] = 1;
    require(rollover_config::onlyPollingChanged(baseline, changed, 1));
    require(!rollover_config::onlyPollingChanged(baseline, changed, 0));
    changed[0x1A] = 8;
    require(!rollover_config::onlyPollingChanged(baseline, changed, 1));
    changed = baseline;
    changed[rollover_config::kPollingOffset] = 3;
    rollSnapshot.pollingRate = 3;
    require(rollover_config::matchesSnapshot(changed, rollSnapshot));
    changed[rollover_config::kPollingOffset] = 4;
    rollSnapshot.pollingRate = 4;
    require(!rollover_config::matchesSnapshot(changed, rollSnapshot));
    rollSnapshot.pollingRate = 0;
    rollSnapshot.profile = 1;
    require(!rollover_config::matchesSnapshot(baseline, rollSnapshot));

    // Side LED writes must be limited to exactly the 3 observed config fields.
    rollSnapshot.profile = 0;
    auto sideAfter = baseline;
    const auto chosen = side_led::kModes[7]; // {4,0,1}, special third byte
    std::copy(chosen.begin(), chosen.end(), sideAfter.begin() + side_led::kOffset);
    require(rollover_config::onlySideLedChanged(baseline, sideAfter, chosen));
    require(!rollover_config::onlySideLedChanged(baseline, sideAfter, side_led::kModes[0]));
    sideAfter[0x16] = 1;
    require(!rollover_config::onlySideLedChanged(baseline, sideAfter, chosen));
    sideAfter = baseline;
    sideAfter[0x1B] = 5;
    rollSnapshot.sideLedBytes = side_led::kModes[3];
    rollSnapshot.sideLedMode = 3;
    require(rollover_config::matchesSnapshot(sideAfter, rollSnapshot) == false);
    sideAfter[0x1C] = 0;
    require(rollover_config::matchesSnapshot(sideAfter, rollSnapshot));
    rollSnapshot.sideLedBytes = side_led::kModes[0];
    rollSnapshot.sideLedMode = 0;

    // Persistent write framing: seven acknowledged chunks per 378-byte bank.
    std::array<unsigned char, 56> bankPayload{};
    bankPayload[0] = 0x12;
    bankPayload[55] = 0x9A;
    auto bankWrite = ev2::makeCustomColorsWriteRequest(3, 56, bankPayload.data(), 56);
    require(bankWrite[0] == 4 && bankWrite[3] == 0x0B && bankWrite[4] == 56 &&
            bankWrite[5] == 0xA6 && bankWrite[6] == 0x04 &&
            bankWrite[8] == 0x12 && bankWrite[63] == 0x9A &&
            bankWrite[1] == 0x99 && bankWrite[2] == 0x01);
    require(ev2::parseConfigureReply(bankWrite, bankWrite.data(), bankWrite.size(), error));
    const auto selectBank = ev2::makeCustomBankSelectRequest(2, 9);
    require(selectBank[3] == 6 && selectBank[4] == 1 &&
            selectBank[5] == 0x9A && selectBank[8] == 9);
    require(ev2::parseConfigureReply(selectBank, selectBank.data(), selectBank.size(), error));
    // A bank switch must reapply the complete Custom mode before the 1-byte
    // bank selector. The single-byte write alone does not reliably refresh LEDs.
    std::array<std::uint8_t, 18> customMode{};
    customMode[0] = 0x06; // mode is overwritten by activation helper
    customMode[1] = 5;
    customMode[2] = 3;
    customMode[3] = 1;
    customMode[4] = 0xff;
    customMode[8] = 9; // must reset mode color offset to 0
    customMode[12] = 0xA6; // other bytes must remain unchanged
    const auto activateBank = ev2::makeCustomBankActivationRequests(2, 8, customMode);
    require(activateBank[0][3] == 0x06 && activateBank[0][4] == 18 &&
            activateBank[0][5] == 0x81 && activateBank[0][8] == 0x14 &&
            activateBank[0][9] == 5 && activateBank[0][12] == 0x00 &&
            activateBank[0][16] == 0 && activateBank[0][20] == 0xA6);
    // Test input above contains 0xFF. Custom activation must explicitly
    // normalize it to the flag that the native GK650K editor writes.
    require(customMode[4] == 0xFF);
    require(activateBank[1][3] == 0x06 && activateBank[1][4] == 1 &&
            activateBank[1][5] == 0x9A && activateBank[1][8] == 8);
    require(ev2::parseConfigureReply(activateBank[0], activateBank[0].data(),
                                    activateBank[0].size(), error));
    require(ev2::parseConfigureReply(activateBank[1], activateBank[1].data(),
                                    activateBank[1].size(), error));
    rejected = false;
    try { (void)ev2::makeCustomColorsWriteRequest(10, 0, bankPayload.data(), 1); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    try { (void)ev2::makeCustomColorsWriteRequest(0, 375, bankPayload.data(), 4); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    try { (void)ev2::makeCustomBankSelectRequest(0, 10); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);

    // Persistent effect framing: 18-byte mode config; the 10 RGB banks are
    // stored by a different command/address space and remain untouched.
    std::array<std::uint8_t, 18> params{};
    params[0] = 0x05;
    params[1] = 4;
    params[2] = 2;
    params[3] = 1;
    params[4] = 0xff;
    params[6] = 128;
    params[7] = 255;
    const auto effect = ev2::makeEffectWriteRequest(1, params);
    require(effect[0] == 4 && effect[3] == 6 && effect[4] == 18 &&
            effect[5] == 0x41 && effect[6] == 0 &&
            effect[8] == 5 && effect[9] == 4 && effect[10] == 2 &&
            effect[11] == 1 && effect[12] == 0xff && effect[13] == 0 &&
            effect[14] == 128 && effect[15] == 255 &&
            effect[1] == 0xE3 && effect[2] == 0x02);
    require(ev2::parseConfigureReply(effect, effect.data(), effect.size(), error));
    params[1] = 10;
    const auto highEffect = ev2::makeEffectWriteRequest(1, params);
    require(highEffect[9] == 10);
    params[1] = 11;
    rejected = false;
    try { (void)ev2::makeEffectWriteRequest(1, params); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    params[1] = 4;
    params[0] = 0x11;
    params[0x11] = 3;
    const auto surmount = ev2::makeEffectWriteRequest(2, params);
    require(surmount[3] == 6 && surmount[4] == 18 && surmount[5] == 0x81 &&
            surmount[8] == 0x11 && surmount[8 + 0x11] == 3);
    rejected = false;
    params[0] = 0x13;
    try { (void)ev2::makeEffectWriteRequest(0, params); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    params[0] = 0xff;
    try { (void)ev2::makeEffectWriteRequest(0, params); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    params[0] = 0x11;
    try { (void)ev2::makeEffectWriteRequest(3, params); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);
    rejected = false;
    params[0x11] = 4;
    try { (void)ev2::makeEffectWriteRequest(0, params); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected);

    std::cout << "EVision V2 read protocol: OK\n";
    return 0;
}
