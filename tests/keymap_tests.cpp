#include "KeyboardMapping.h"
#include "CzechKeyLegends.h"
#include "MappingInputPolicy.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>

namespace {
void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QSet<QString> ids = {
        QStringLiteral("space"), QStringLiteral("spectra"),
        QStringLiteral("a"), QStringLiteral("shift_left"),
        QStringLiteral("shift_right"), QStringLiteral("num_1")};
    check(czechKeyLegend(QStringLiteral("y"), QStringLiteral("Y"),
                         CzechKeyLegendLayout::Qwertz) == QStringLiteral("Z"),
          "CZ QWERTZ has Z on ANSI Y position");
    check(czechKeyLegend(QStringLiteral("z"), QStringLiteral("Z"),
                         CzechKeyLegendLayout::Qwertz) == QStringLiteral("Y"),
          "CZ QWERTZ has Y on ANSI Z position");
    check(czechKeyLegend(QStringLiteral("y"), QStringLiteral("Y"),
                         CzechKeyLegendLayout::Qwerty) == QStringLiteral("Y"),
          "CZ QWERTY has Y on ANSI Y position");
    check(czechKeyLegend(QStringLiteral("digit2"), QStringLiteral("2"),
                         CzechKeyLegendLayout::Qwerty) == QStringLiteral("ě"),
          "CZ QWERTY preserves Czech number-row legends");
    check(czechKeyLegend(QStringLiteral("bracket_left"), QStringLiteral("["),
                         CzechKeyLegendLayout::Qwertz) == QStringLiteral("ú"),
          "Czech letter legends");
    check(!mapping_input_policy::needsVisualAssignment(QStringLiteral("space")),
          "Space supports normal learning");
    check(mapping_input_policy::needsVisualAssignment(QStringLiteral("print_screen")),
          "PrintScreen must be assigned visually to avoid KDE screenshot");
    KeyboardMapping mapping;
    QString error;
    check(mapping.slotForKey(QStringLiteral("space")) == 111,
          "verified space fallback");

    QFile bundled(QStringLiteral(":/gk650k/default-keymap.json"));
    check(bundled.open(QIODevice::ReadOnly), "default keymap is bundled in Qt resource");
    const QJsonDocument bundledJson = QJsonDocument::fromJson(bundled.readAll());
    check(bundledJson.isObject(), "bundled JSON valid");
    const QJsonObject bundledKeys = bundledJson.object().value(QStringLiteral("keys")).toObject();
    check(bundledKeys.size() == 104, "104 known physical keys");
    QSet<QString> bundledIds;
    for (auto it = bundledKeys.begin(); it != bundledKeys.end(); ++it) bundledIds.insert(it.key());
    KeyboardMapping bundledMap;
    check(bundledMap.load(QStringLiteral(":/gk650k/default-keymap.json"),
                          bundledIds, error), "load bundled default keymap");
    check(bundledMap.knownRgbCount() == 104, "all 104 RGB key locations mapped");
    check(bundledMap.slotForKey(QStringLiteral("esc")) == 0, "Esc is RGB slot 0");
    check(bundledMap.slotForKey(QStringLiteral("f1")) == 2, "F1 is RGB slot 2");
    check(bundledMap.slotForKey(QStringLiteral("print_screen")) == 14,
          "PrintScreen is RGB slot 14");
    check(bundledMap.slotForKey(QStringLiteral("space")) == 111,
          "Space stays RGB slot 111");
    check(bundledMap.slotForKey(QStringLiteral("spectra")) == 116,
          "Spectra RGB slot 116");
    int assigned = 0, skipped = 0;
    for (int index = 0; index < 126; ++index) {
        const bool exists = !bundledMap.keyForSlot(index).isEmpty();
        const bool unused = bundledMap.isSkippedRgb(index);
        check(exists != unused, "each RGB slot mapped or marked unused, never both");
        if (exists) ++assigned;
        else ++skipped;
    }
    check(assigned == 104 && skipped == 22, "complete 126-slot coverage");
    check(mapping.knownRgbCount() == 1, "only one built-in RGB assignment");
    check(mapping.learnKey(QStringLiteral("a"), 65, 38, error), "learn A");
    check(mapping.learnKey(QStringLiteral("shift_left"), 0x01000020, 50, error),
          "learn left Shift");
    check(mapping.learnKey(QStringLiteral("shift_right"), 0x01000020, 62, error),
          "learn right Shift");
    check(mapping.keyForPress(0x01000020, 62) == QStringLiteral("shift_right"),
          "distinguish modifiers with native scan codes");
    check(mapping.keyForPress(0x01000020, 0).isEmpty(),
          "ambiguous modifiers are not guessed");
    check(!mapping.learnKey(QStringLiteral("num_1"), 65, 38, error),
          "duplicate native scan codes rejected");
    check(mapping.assignRgb(QStringLiteral("a"), 25, error), "assign RGB slot");
    check(!mapping.assignRgb(QStringLiteral("spectra"), 111, error),
          "do not silently overwrite known Space RGB slot");
    check(mapping.assignRgb(QStringLiteral("spectra"), 108, error),
          "Spectra can be mapped even without a key event");
    check(mapping.markSkippedRgb(7, error), "mark unused RGB slot");
    check(!mapping.markSkippedRgb(111, error), "can't skip mapped slot");

    QTemporaryDir dir;
    check(dir.isValid(), "temporary directory");
    const QString path = dir.path() + QStringLiteral("/map.json");
    check(mapping.save(path, error), "atomic save");
    KeyboardMapping restored;
    check(restored.load(path, ids, error), "valid JSON load");
    check(restored.keyForPress(65, 38) == QStringLiteral("a"),
          "input code round-trip");
    check(restored.slotForKey(QStringLiteral("spectra")) == 108,
          "Spectra RGB round-trip");
    check(restored.isSkippedRgb(7), "skipped RGB slot round-trip");
    check(restored.slotForKey(QStringLiteral("space")) == 111,
          "verified fallback survives JSON load");

    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "read JSON for validation");
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    QJsonObject root = doc.object();
    auto keys = root.value(QStringLiteral("keys")).toObject();
    keys.insert(QStringLiteral("unknown_key"), QJsonObject{});
    root.insert(QStringLiteral("keys"), keys);
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "write invalid JSON");
    file.write(QJsonDocument(root).toJson());
    file.close();
    check(!restored.load(path, ids, error), "reject unknown key");
    check(restored.slotForKey(QStringLiteral("spectra")) == 108,
          "invalid external data must preserve loaded mapping");
    std::cout << "Keymap tests passed\n";
    return 0;
}
