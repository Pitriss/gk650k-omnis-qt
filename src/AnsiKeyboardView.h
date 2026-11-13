#pragma once

#include "CzechKeyLegends.h"

#include <QColor>
#include <QHash>
#include <QRectF>
#include <QString>
#include <QVector>
#include <QWidget>

#include <functional>
#include <initializer_list>
#include <utility>
#include <vector>

// Full ANSI 104-key model. Logical IDs are stable across Czech/English labels.
// OEM right-side Fn/Spectra position is labelled Spectra, not Right Win.
class AnsiKeyboardView final : public QWidget {
public:
    struct KeyInfo {
        QString id;
        QString caption;
    };

    explicit AnsiKeyboardView(QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QVector<KeyInfo> keyInfos() const;
    QString keyForSlot(int index) const;
    void setMapping(const QHash<QString, int> &mapping);
    void setKeyLegendLayout(CzechKeyLegendLayout layout);
    void setRgbColors(const std::vector<QColor> &colors);
    void setSelectedSlot(int index);
    void blinkKey(const QString &id, bool visible);
    void onKeyActivated(std::function<void(const QString &)> callback);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    struct Spec {
        const char *id;
        const char *caption;
        float width;
    };
    struct Key {
        QString id;
        QString caption;
        QRectF rect;
    };
    void addRow(int row, float start, std::initializer_list<Spec> descriptions);
    void addKey(const char *id, const char *caption, float x, float y,
                float width = 1.0f, float height = 1.0f);
    float scaling() const;

    std::vector<Key> keys_;
    CzechKeyLegendLayout keyLegendLayout_ = CzechKeyLegendLayout::Qwertz;
    QHash<QString, int> rgbMap_;
    std::vector<QColor> colors_;
    int selectedSlot_ = -1;
    QString blinkingKey_;
    bool blinkVisible_ = false;
    std::function<void(const QString &)> keyActivated_;
};
