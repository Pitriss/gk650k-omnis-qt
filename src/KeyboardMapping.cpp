#include "KeyboardMapping.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

namespace {
constexpr auto kSchema = "gk650k-omnis-keymap-v1";
constexpr auto kDevice = "3299:4EA2";

bool jsonInteger(const QJsonObject &obj, const QString &name,
                 int minimum, int maximum, int fallback, int &out)
{
    if (!obj.contains(name)) {
        out = fallback;
        return true;
    }
    const QJsonValue value = obj.value(name);
    if (!value.isDouble()) return false;
    const double number = value.toDouble();
    if (!std::isfinite(number) || std::trunc(number) != number ||
        number < minimum || number > maximum) return false;
    out = static_cast<int>(number);
    return true;
}
} // namespace

KeyboardMapping::KeyboardMapping()
{
    entries_.insert(QStringLiteral("space"), KeyMappingEntry{111, 0, 0});
}

int KeyboardMapping::slotForKey(const QString &id) const
{
    return entries_.value(id).rgbSlot;
}

QString KeyboardMapping::keyForSlot(int slot) const
{
    for (auto it = entries_.cbegin(); it != entries_.cend(); ++it) {
        if (it.value().rgbSlot == slot) return it.key();
    }
    return {};
}

QString KeyboardMapping::keyForPress(int qtKey, quint32 nativeScanCode) const
{
    // Native scan codes distinguish L/R modifiers and numpad keys. They are
    // local to the active X11/Wayland backend, never used as RGB positions.
    if (nativeScanCode != 0) {
        for (auto it = entries_.cbegin(); it != entries_.cend(); ++it) {
            if (it.value().nativeScanCode == nativeScanCode &&
                (it.value().qtKey == 0 || it.value().qtKey == qtKey)) return it.key();
        }
    }
    // If native codes are unavailable after changing display backends, only
    // accept a unique Qt::Key; Shift/Ctrl and numpad may otherwise collide.
    QString match;
    if (qtKey != 0) {
        for (auto it = entries_.cbegin(); it != entries_.cend(); ++it) {
            if (it.value().qtKey != qtKey) continue;
            if (!match.isEmpty()) return {};
            match = it.key();
        }
    }
    return match;
}

QHash<QString, int> KeyboardMapping::rgbMapping() const
{
    QHash<QString, int> result;
    for (auto it = entries_.cbegin(); it != entries_.cend(); ++it) {
        if (it.value().rgbSlot >= 0) result.insert(it.key(), it.value().rgbSlot);
    }
    return result;
}

int KeyboardMapping::knownInputCount() const
{
    int count = 0;
    for (const auto &entry : entries_) if (entry.qtKey || entry.nativeScanCode) ++count;
    return count;
}

int KeyboardMapping::knownRgbCount() const
{
    int count = 0;
    for (const auto &entry : entries_) if (entry.rgbSlot >= 0) ++count;
    return count;
}

bool KeyboardMapping::learnKey(const QString &id, int qtKey,
                               quint32 nativeScanCode, QString &error)
{
    if (id.isEmpty() || (qtKey == 0 && nativeScanCode == 0)) {
        error = QStringLiteral("Nelze rozpoznat stisk této klávesy.");
        return false;
    }
    for (auto it = entries_.cbegin(); it != entries_.cend(); ++it) {
        if (it.key() == id) continue;
        if (nativeScanCode != 0 && it.value().nativeScanCode == nativeScanCode) {
            error = QStringLiteral("Tento fyzický scancode už patří klávese %1.").arg(it.key());
            return false;
        }
        if (nativeScanCode == 0 && qtKey != 0 &&
            it.value().nativeScanCode == 0 && it.value().qtKey == qtKey) {
            error = QStringLiteral("Bez scancode nelze rozlišit dvě klávesy se stejným Qt kódem.");
            return false;
        }
    }
    auto entry = entries_.value(id);
    entry.qtKey = qtKey;
    entry.nativeScanCode = nativeScanCode;
    entries_.insert(id, entry);
    error.clear();
    return true;
}

bool KeyboardMapping::assignRgb(const QString &id, int rgbSlot, QString &error)
{
    if (id.isEmpty() || rgbSlot < 0 || rgbSlot >= 126) {
        error = QStringLiteral("Neplatná klávesa nebo RGB pozice.");
        return false;
    }
    const QString occupied = keyForSlot(rgbSlot);
    if (!occupied.isEmpty() && occupied != id) {
        error = QStringLiteral("RGB slot %1 už je přiřazený klávese %2.")
                    .arg(rgbSlot).arg(occupied);
        return false;
    }
    auto entry = entries_.value(id);
    entry.rgbSlot = rgbSlot;
    entries_.insert(id, entry);
    skippedRgbSlots_.remove(rgbSlot);
    error.clear();
    return true;
}

bool KeyboardMapping::markSkippedRgb(int slot, QString &error)
{
    if (slot < 0 || slot >= 126 || !keyForSlot(slot).isEmpty()) {
        error = QStringLiteral("Nelze přeskočit již přiřazený nebo neplatný RGB slot.");
        return false;
    }
    skippedRgbSlots_.insert(slot);
    error.clear();
    return true;
}

bool KeyboardMapping::load(const QString &path, const QSet<QString> &knownIds,
                           QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Nelze otevřít mapování %1: %2").arg(path, file.errorString());
        return false;
    }
    if (file.size() > 128 * 1024) {
        error = QStringLiteral("Soubor mapování je příliš velký.");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        error = QStringLiteral("Neplatný JSON: %1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("schema")).toString() != QString::fromLatin1(kSchema) ||
        root.value(QStringLiteral("device")).toString() != QString::fromLatin1(kDevice) ||
        root.value(QStringLiteral("layout")).toString() != QStringLiteral("ANSI") ||
        !root.value(QStringLiteral("keys")).isObject()) {
        error = QStringLiteral("Soubor neodpovídá schématu GK650K ANSI v1.");
        return false;
    }
    QMap<QString, KeyMappingEntry> next;
    next.insert(QStringLiteral("space"), KeyMappingEntry{111, 0, 0});
    const QJsonObject object = root.value(QStringLiteral("keys")).toObject();
    QSet<int> usedSlots;
    QSet<quint32> usedScancodes;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!knownIds.contains(it.key()) || !it.value().isObject()) {
            error = QStringLiteral("Neznámý identifikátor klávesy: %1").arg(it.key());
            return false;
        }
        const auto item = it.value().toObject();
        int slot = -1, qtKey = 0, scan = 0;
        if (!jsonInteger(item, QStringLiteral("rgb_slot"), -1, 125, -1, slot) ||
            !jsonInteger(item, QStringLiteral("qt_key"), 0, 0x01ffffff, 0, qtKey) ||
            !jsonInteger(item, QStringLiteral("native_scan_code"), 0, 0x7fffffff, 0, scan)) {
            error = QStringLiteral("Neplatný číselný údaj u klávesy %1.").arg(it.key());
            return false;
        }
        next.insert(it.key(), KeyMappingEntry{slot, qtKey, static_cast<quint32>(scan)});
    }
    for (auto it = next.cbegin(); it != next.cend(); ++it) {
        const auto &entry = it.value();
        if (entry.rgbSlot >= 0 && usedSlots.contains(entry.rgbSlot)) {
            error = QStringLiteral("RGB slot %1 je přiřazen více klávesám.").arg(entry.rgbSlot);
            return false;
        }
        if (entry.rgbSlot >= 0) usedSlots.insert(entry.rgbSlot);
        if (entry.nativeScanCode != 0 && usedScancodes.contains(entry.nativeScanCode)) {
            error = QStringLiteral("Duplicitní scancode %1.").arg(entry.nativeScanCode);
            return false;
        }
        if (entry.nativeScanCode != 0) usedScancodes.insert(entry.nativeScanCode);
    }
    QSet<int> skipped;
    const QJsonValue skippedValue = root.value(QStringLiteral("skipped_rgb_slots"));
    if (!skippedValue.isUndefined() && !skippedValue.isArray()) {
        error = QStringLiteral("Pole skipped_rgb_slots musí být seznam.");
        return false;
    }
    for (const auto &value : skippedValue.toArray()) {
        if (!value.isDouble() || std::trunc(value.toDouble()) != value.toDouble() ||
            value.toDouble() < 0 || value.toDouble() >= 126 ||
            usedSlots.contains(value.toInt()) || skipped.contains(value.toInt())) {
            error = QStringLiteral("Neplatný nebo duplicitní přeskočený RGB slot.");
            return false;
        }
        skipped.insert(value.toInt());
    }
    entries_ = next;
    skippedRgbSlots_ = skipped;
    error.clear();
    return true;
}

bool KeyboardMapping::save(const QString &path, QString &error) const
{
    if (path.isEmpty()) {
        error = QStringLiteral("Není zadaná cesta k souboru mapování.");
        return false;
    }
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        error = QStringLiteral("Nelze vytvořit adresář pro mapování.");
        return false;
    }
    QJsonObject object;
    for (auto it = entries_.cbegin(); it != entries_.cend(); ++it) {
        const auto &entry = it.value();
        QJsonObject item;
        item.insert(QStringLiteral("rgb_slot"), entry.rgbSlot);
        item.insert(QStringLiteral("qt_key"), entry.qtKey);
        item.insert(QStringLiteral("native_scan_code"), static_cast<int>(entry.nativeScanCode));
        object.insert(it.key(), item);
    }
    QJsonObject root;
    root.insert(QStringLiteral("schema"), QString::fromLatin1(kSchema));
    root.insert(QStringLiteral("device"), QString::fromLatin1(kDevice));
    root.insert(QStringLiteral("layout"), QStringLiteral("ANSI"));
    root.insert(QStringLiteral("keys"), object);
    QJsonArray skipped;
    QList<int> skippedList = skippedRgbSlots_.values();
    std::sort(skippedList.begin(), skippedList.end());
    for (int slot : skippedList) skipped.push_back(slot);
    root.insert(QStringLiteral("skipped_rgb_slots"), skipped);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = QStringLiteral("Nelze uložit %1: %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        error = QStringLiteral("Zápis mapování selhal: %1").arg(file.errorString());
        return false;
    }
    error.clear();
    return true;
}
