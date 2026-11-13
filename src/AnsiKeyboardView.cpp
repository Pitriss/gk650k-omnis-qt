#include "AnsiKeyboardView.h"

#include <QFont>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPalette>
#include <QSizePolicy>
#include <QStyle>
#include <QStyleOptionButton>

#include <algorithm>
#include <utility>

namespace {
constexpr float kUnit = 41.0f;
constexpr float kRow = 40.0f;
constexpr float kMargin = 7.0f;
constexpr float kGap = 4.0f;
constexpr float kCanvasWidth = 24.5f * kUnit + 2 * kMargin;
constexpr float kCanvasHeight = 6.0f * kRow + 2 * kMargin;
} // namespace

AnsiKeyboardView::AnsiKeyboardView(QWidget *parent) : QWidget(parent)
{
    setToolTip(QStringLiteral("Fyzické ANSI rozložení GK650K; RGB sloty se přiřazují průvodcem."));
    addRow(0, 0.0f, {{"esc","Esc",1},{"","",.5f},
        {"f1","F1",1},{"f2","F2",1},{"f3","F3",1},{"f4","F4",1},
        {"","",.5f},{"f5","F5",1},{"f6","F6",1},{"f7","F7",1},{"f8","F8",1},
        {"","",.5f},{"f9","F9",1},{"f10","F10",1},{"f11","F11",1},{"f12","F12",1},
        {"","",1.5f},{"print_screen","Prt",1},{"scroll_lock","Scr",1},{"pause","Pau",1}});

    addRow(1, 0.0f, {{"grave","~",1},{"digit1","1",1},{"digit2","2",1},
        {"digit3","3",1},{"digit4","4",1},{"digit5","5",1},{"digit6","6",1},
        {"digit7","7",1},{"digit8","8",1},{"digit9","9",1},{"digit0","0",1},
        {"minus","-",1},{"equals","=",1},{"backspace","Backspace",2}});
    addRow(2, 0.0f, {{"tab","Tab",1.5f},{"q","Q",1},{"w","W",1},
        {"e","E",1},{"r","R",1},{"t","T",1},{"y","Y",1},{"u","U",1},
        {"i","I",1},{"o","O",1},{"p","P",1},{"bracket_left","[",1},
        {"bracket_right","]",1},{"backslash","\\",1.5f}});
    addRow(3, 0.0f, {{"caps_lock","Caps",1.75f},{"a","A",1},{"s","S",1},
        {"d","D",1},{"f","F",1},{"g","G",1},{"h","H",1},{"j","J",1},
        {"k","K",1},{"l","L",1},{"semicolon",";",1},{"apostrophe","'",1},
        {"enter","Enter",2.25f}});
    addRow(4, 0.0f, {{"shift_left","Shift",2.25f},{"z","Z",1},
        {"x","X",1},{"c","C",1},{"v","V",1},{"b","B",1},{"n","N",1},
        {"m","M",1},{"comma",",",1},{"period",".",1},{"slash","/",1},
        {"shift_right","Shift",2.75f}});
    addRow(5, 0.0f, {{"ctrl_left","Ctrl",1.25f},{"win_left","Win",1.25f},
        {"alt_left","Alt",1.25f},{"space","Mezerník",6.25f},
        {"alt_right","AltGr",1.25f},{"spectra","Spectra",1.25f},
        {"menu","Menu",1.25f},{"ctrl_right","Ctrl",1.25f}});

    addRow(1, 16.0f, {{"insert","Ins",1},{"home","Home",1},{"page_up","PgUp",1}});
    addRow(2, 16.0f, {{"delete","Del",1},{"end","End",1},{"page_down","PgDn",1}});
    addRow(4, 17.0f, {{"up","↑",1}});
    addRow(5, 16.0f, {{"left","←",1},{"down","↓",1},{"right","→",1}});

    addRow(1, 20.0f, {{"num_lock","Num",1},{"num_divide","/",1},
        {"num_multiply","*",1},{"num_subtract","-",1}});
    addRow(2, 20.0f, {{"num_7","7",1},{"num_8","8",1},{"num_9","9",1}});
    addKey("num_add", "+", 23.0f, 2.0f, 1.0f, 2.0f);
    addRow(3, 20.0f, {{"num_4","4",1},{"num_5","5",1},{"num_6","6",1}});
    addRow(4, 20.0f, {{"num_1","1",1},{"num_2","2",1},{"num_3","3",1}});
    addKey("num_enter", "Enter", 23.0f, 4.0f, 1.0f, 2.0f);
    addRow(5, 20.0f, {{"num_0","0",2},{"num_decimal",".",1}});

    setMinimumHeight(198);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
}

void AnsiKeyboardView::addKey(const char *id, const char *caption, float x, float y,
                              float width, float height)
{
    keys_.push_back({QString::fromLatin1(id), QString::fromUtf8(caption),
        QRectF(kMargin + x * kUnit + kGap / 2.0f,
               kMargin + y * kRow + kGap / 2.0f,
               width * kUnit - kGap, height * kRow - kGap)});
}

void AnsiKeyboardView::addRow(int row, float start,
                              std::initializer_list<Spec> descriptions)
{
    float x = start;
    for (const auto &description : descriptions) {
        if (description.id[0] != '\0') {
            addKey(description.id, description.caption, x,
                   static_cast<float>(row), description.width);
        }
        x += description.width;
    }
}

QSize AnsiKeyboardView::sizeHint() const
{
    return QSize(static_cast<int>(kCanvasWidth), static_cast<int>(kCanvasHeight));
}

float AnsiKeyboardView::scaling() const
{
    return std::min(static_cast<float>(width()) / kCanvasWidth,
                    static_cast<float>(height()) / kCanvasHeight);
}

QVector<AnsiKeyboardView::KeyInfo> AnsiKeyboardView::keyInfos() const
{
    QVector<KeyInfo> result;
    result.reserve(static_cast<int>(keys_.size()));
    for (const auto &key : keys_) {
        result.push_back({key.id, czechKeyLegend(key.id, key.caption, keyLegendLayout_)});
    }
    return result;
}

QString AnsiKeyboardView::keyForSlot(int index) const
{
    for (const auto &key : keys_) {
        if (rgbMap_.value(key.id, -1) == index) return key.id;
    }
    return {};
}

void AnsiKeyboardView::setKeyLegendLayout(CzechKeyLegendLayout layout)
{
    if (keyLegendLayout_ == layout) return;
    keyLegendLayout_ = layout;
    update();
}

void AnsiKeyboardView::setMapping(const QHash<QString, int> &mapping)
{
    rgbMap_ = mapping;
    update();
}

void AnsiKeyboardView::setRgbColors(const std::vector<QColor> &colors)
{
    colors_ = colors;
    update();
}

void AnsiKeyboardView::setSelectedSlot(int index)
{
    selectedSlot_ = index;
    update();
}

void AnsiKeyboardView::blinkKey(const QString &id, bool visible)
{
    blinkingKey_ = id;
    blinkVisible_ = visible;
    update();
}

void AnsiKeyboardView::onKeyActivated(std::function<void(const QString &)> callback)
{
    keyActivated_ = std::move(callback);
}

void AnsiKeyboardView::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const float s = std::max(0.01f, scaling());
    painter.translate((width() - kCanvasWidth * s) / 2.0f,
                      (height() - kCanvasHeight * s) / 2.0f);
    painter.scale(s, s);
    QFont keyFont = font();
    if (keyFont.pointSizeF() > 7.8) keyFont.setPointSizeF(7.8);
    painter.setFont(keyFont);
    for (const auto &key : keys_) {
        QStyleOptionButton button;
        button.initFrom(this);
        button.rect = key.rect.toAlignedRect();
        button.text = czechKeyLegend(key.id, key.caption, keyLegendLayout_);
        button.state |= QStyle::State_Enabled;
        const int slot = rgbMap_.value(key.id, -1);
        if (slot >= 0 && slot == selectedSlot_) button.state |= QStyle::State_HasFocus;
        style()->drawControl(QStyle::CE_PushButton, &button, &painter, this);

        if (key.id == blinkingKey_ && blinkVisible_) {
            const QColor accent = palette().color(QPalette::Highlight);
            painter.setPen(QPen(accent, 3.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(key.rect.adjusted(2.0, 2.0, -2.0, -2.0), 3.0, 3.0);
        }
        if (slot >= 0 && slot < static_cast<int>(colors_.size()) &&
            colors_[slot].isValid()) {
            const QRectF marker(key.rect.right() - 13.0,
                                key.rect.bottom() - 14.0, 8.0, 8.0);
            painter.fillRect(marker, colors_[slot]);
            painter.setPen(palette().color(QPalette::Mid));
            painter.drawRect(marker);
        }
    }
}

void AnsiKeyboardView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && keyActivated_) {
        const float s = std::max(0.01f, scaling());
        const QPointF point((event->position().x() -
                              (width() - kCanvasWidth * s) / 2.0f) / s,
                             (event->position().y() -
                              (height() - kCanvasHeight * s) / 2.0f) / s);
        for (const auto &key : keys_) {
            if (key.rect.contains(point)) {
                keyActivated_(key.id);
                event->accept();
                return;
            }
        }
    }
    QWidget::mousePressEvent(event);
}
