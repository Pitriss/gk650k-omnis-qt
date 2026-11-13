#pragma once

#include <QHash>
#include <QMap>
#include <QSet>
#include <QString>
#include <QtGlobal>

// The built-in verified fallback is space -> RGB 111. Everything else is
// learned from actual key presses and visually confirmed transient RGB probes.
struct KeyMappingEntry {
    int rgbSlot = -1;
    int qtKey = 0;
    quint32 nativeScanCode = 0;
};

class KeyboardMapping final {
public:
    KeyboardMapping();

    const QMap<QString, KeyMappingEntry> &entries() const { return entries_; }
    int slotForKey(const QString &id) const;
    QString keyForSlot(int slot) const;
    QString keyForPress(int qtKey, quint32 nativeScanCode) const;
    QHash<QString, int> rgbMapping() const;
    int knownInputCount() const;
    int knownRgbCount() const;
    bool isSkippedRgb(int slot) const { return skippedRgbSlots_.contains(slot); }
    bool markSkippedRgb(int slot, QString &error);

    bool learnKey(const QString &id, int qtKey, quint32 nativeScanCode,
                  QString &error);
    bool assignRgb(const QString &id, int rgbSlot, QString &error);
    bool load(const QString &path, const QSet<QString> &knownIds, QString &error);
    bool save(const QString &path, QString &error) const;

private:
    QMap<QString, KeyMappingEntry> entries_;
    QSet<int> skippedRgbSlots_;
};
