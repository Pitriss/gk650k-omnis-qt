#pragma once

#include "KeyboardReader.h"

#include <QString>

#include <vector>

// Versioned, portable backup of one full 126-slot GK650K custom RGB bank.
// The source bank is provenance only; import does not write to the device.
struct RgbBankDocument {
    int sourceBank = -1;
    std::vector<RgbSlot> colors;
};

class RgbBankFile final {
public:
    static bool load(const QString &path, RgbBankDocument &out, QString &error);
    static bool save(const QString &path, const RgbBankDocument &data, QString &error);
};
