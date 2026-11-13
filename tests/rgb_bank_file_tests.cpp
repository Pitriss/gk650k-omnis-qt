#include "RgbBankFile.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <stdexcept>

int main()
{
    const auto check = [](bool value) {
        if (!value) throw std::runtime_error("RGB bank JSON test failed");
    };
    QTemporaryDir tmp;
    check(tmp.isValid());
    const QString filename = tmp.filePath(QStringLiteral("bank.json"));
    RgbBankDocument original;
    original.sourceBank = 7;
    for (int i = 0; i < 126; ++i) {
        original.colors.push_back({static_cast<std::uint8_t>(i),
                                   static_cast<std::uint8_t>(255 - i),
                                   static_cast<std::uint8_t>((i * 3) & 255)});
    }
    QString error;
    check(RgbBankFile::save(filename, original, error));
    RgbBankDocument loaded;
    check(RgbBankFile::load(filename, loaded, error));
    check(loaded.sourceBank == 7 && loaded.colors.size() == 126);
    for (int i = 0; i < 126; ++i) {
        const auto &a = original.colors[static_cast<std::size_t>(i)];
        const auto &b = loaded.colors[static_cast<std::size_t>(i)];
        check(a.r == b.r && a.g == b.g && a.b == b.b);
    }
    check(!RgbBankFile::save(filename, {10, original.colors}, error));
    check(!RgbBankFile::save(filename, {1, {}}, error));

    QFile file(filename);
    check(file.open(QIODevice::ReadOnly));
    auto json = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    auto array = json.value(QStringLiteral("colors")).toArray();
    array.replace(2, QStringLiteral("#ZFFFFF"));
    json.insert(QStringLiteral("colors"), array);
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    check(file.write(QJsonDocument(json).toJson()) > 0);
    file.close();
    check(!RgbBankFile::load(filename, loaded, error));
    check(loaded.sourceBank == 7 && loaded.colors.size() == 126); // no partial mutation
    array.removeAt(array.size() - 1);
    json.insert(QStringLiteral("colors"), array);
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    check(file.write(QJsonDocument(json).toJson()) > 0);
    file.close();
    check(!RgbBankFile::load(filename, loaded, error));
    return 0;
}
