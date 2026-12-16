#include <QCryptographicHash>
#include <QFile>

#include <iostream>

int main()
{
    struct Tool {
        const char *path;
        const char *sha256;
    };
    const Tool tools[] = {
        {":/gk650/backup/gk650-ev2-full-export-readonly-v1.sh",
         "0b1af21aead627a79f98769b774a28734bfa9c9ada10af20ac4df4f8ab1f768e"},
        {":/gk650/backup/gk650-ev2-rgb-multibank-import-guarded-v2.sh",
         "0b32ac4bfce30c5ab62af44130f9435187deea1f637ac60ef5216c319a4e96a2"}
    };
    for (const Tool &tool : tools) {
        QFile file(QString::fromLatin1(tool.path));
        if (!file.open(QIODevice::ReadOnly)) {
            std::cerr << "Missing resource: " << tool.path << '\n';
            return 1;
        }
        const QByteArray sha = QCryptographicHash::hash(
            file.readAll(), QCryptographicHash::Sha256).toHex();
        if (sha != QByteArray(tool.sha256)) {
            std::cerr << "Modified backup tool: " << tool.path << '\n';
            return 2;
        }
    }
    std::cout << "Embedded readonly exporter and guarded RGB importer match tested sources\n";
    return 0;
}
