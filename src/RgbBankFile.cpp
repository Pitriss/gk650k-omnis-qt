#include "RgbBankFile.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>

#include <cmath>
#include <utility>

namespace {
constexpr int kSlotCount = 126;
constexpr auto kSchema = "gk650k-omnis-rgb-bank-v1";
constexpr auto kDevice = "3299:4EA2";

QString colorString(const RgbSlot &rgb)
{
    return QStringLiteral("#%1%2%3")
        .arg(static_cast<int>(rgb.r), 2, 16, QLatin1Char('0'))
        .arg(static_cast<int>(rgb.g), 2, 16, QLatin1Char('0'))
        .arg(static_cast<int>(rgb.b), 2, 16, QLatin1Char('0')).toUpper();
}

bool validSourceBank(const QJsonValue &v, int &out)
{
    if (!v.isDouble()) return false;
    const double n = v.toDouble();
    if (!std::isfinite(n) || std::trunc(n) != n || n < 0 || n > 9) return false;
    out = static_cast<int>(n);
    return true;
}
} // namespace

bool RgbBankFile::load(const QString &path, RgbBankDocument &out, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Nelze otevřít soubor: %1").arg(file.errorString());
        return false;
    }
    if (file.size() > 32 * 1024) {
        error = QStringLiteral("Soubor RGB banky je příliš velký.");
        return false;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = QStringLiteral("Neplatný JSON: %1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toString() != QString::fromLatin1(kSchema) ||
        root.value(QStringLiteral("device")).toString() != QString::fromLatin1(kDevice) ||
        root.value(QStringLiteral("map_size")).toInt(-1) != kSlotCount ||
        !root.value(QStringLiteral("colors")).isArray()) {
        error = QStringLiteral("Soubor není RGB banka GK650K, schéma v1 (126 pozic).");
        return false;
    }
    RgbBankDocument next;
    if (!validSourceBank(root.value(QStringLiteral("source_bank")), next.sourceBank)) {
        error = QStringLiteral("Chybí platné číslo původní banky 0–9.");
        return false;
    }
    const QJsonArray colors = root.value(QStringLiteral("colors")).toArray();
    if (colors.size() != kSlotCount) {
        error = QStringLiteral("RGB banka musí obsahovat přesně 126 barev.");
        return false;
    }
    static const QRegularExpression kHex(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    next.colors.reserve(kSlotCount);
    for (int i = 0; i < colors.size(); ++i) {
        if (!colors.at(i).isString()) {
            error = QStringLiteral("RGB pozice %1 není řetězec #RRGGBB.").arg(i);
            return false;
        }
        const QString value = colors.at(i).toString();
        if (!kHex.match(value).hasMatch()) {
            error = QStringLiteral("Neplatná barva na RGB pozici %1.").arg(i);
            return false;
        }
        bool ok = false;
        const uint number = value.mid(1).toUInt(&ok, 16);
        if (!ok) {
            error = QStringLiteral("Neplatné RGB na pozici %1.").arg(i);
            return false;
        }
        next.colors.push_back({static_cast<std::uint8_t>((number >> 16) & 0xff),
                               static_cast<std::uint8_t>((number >> 8) & 0xff),
                               static_cast<std::uint8_t>(number & 0xff)});
    }
    out = std::move(next);
    error.clear();
    return true;
}

bool RgbBankFile::save(const QString &path, const RgbBankDocument &data, QString &error)
{
    if (data.sourceBank < 0 || data.sourceBank > 9 ||
        data.colors.size() != kSlotCount) {
        error = QStringLiteral("Neplatná velikost nebo číslo RGB banky.");
        return false;
    }
    QJsonArray colors;
    for (const auto &color : data.colors) colors.append(colorString(color));
    QJsonObject root;
    root.insert(QStringLiteral("schema"), QString::fromLatin1(kSchema));
    root.insert(QStringLiteral("device"), QString::fromLatin1(kDevice));
    root.insert(QStringLiteral("map_size"), kSlotCount);
    root.insert(QStringLiteral("source_bank"), data.sourceBank);
    root.insert(QStringLiteral("colors"), colors);
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QStringLiteral("Nelze vytvořit soubor: %1").arg(file.errorString());
        return false;
    }
    // A backup may contain personal color preferences; never require broad ACL.
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        file.cancelWriting();
        error = QStringLiteral("Nelze nastavit přístupová práva souboru.");
        return false;
    }
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        error = QStringLiteral("Nepodařilo se bezpečně uložit RGB banku.");
        file.cancelWriting();
        return false;
    }
    error.clear();
    return true;
}
