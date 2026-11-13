#include "MainWindow.h"
#include "KeyboardEffects.h"
#include "KeyboardWriter.h"

#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdint>

namespace {

void setColorButton(QPushButton *button, const QColor &color)
{
    if (!button) return;
    button->setText(QStringLiteral("Barva: %1").arg(color.name().toUpper()));
    QPixmap swatch(22, 22);
    swatch.fill(color);
    button->setIcon(QIcon(swatch));
}

} // namespace

void MainWindow::setupEffectsTab(QTabWidget *tabs)
{
    auto *scroll = new QScrollArea(tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *page = new QWidget(scroll);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    auto *intro = new QLabel(QStringLiteral(
        "Hardwarov\u00e9 efekty EVision V2 b\u011b\u017e\u00ed p\u0159\u00edmo v kl\u00e1vesnici, i po zav\u0159en\u00ed aplikace. "
        "Zvolen\u00e9 nastaven\u00ed se zap\u00ed\u0161e do aktu\u00e1ln\u00edho profilu a\u017e tla\u010d\u00edtkem Pou\u017e\u00edt efekt. "
        "Obsah deseti ulo\u017een\u00fdch RGB bank se nem\u011bn\u00ed."), page);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *group = new QGroupBox(QStringLiteral("Efekt aktivn\u00edho profilu"), page);
    auto *form = new QFormLayout(group);
    effectModeInput_ = new QComboBox(group);
    for (const auto &mode : keyboard_effects::kModes) {
        effectModeInput_->addItem(QString::fromLatin1(mode.name), static_cast<int>(mode.value));
    }
    form->addRow(QStringLiteral("Re\u017eim:"), effectModeInput_);

    effectBrightnessInput_ = new QSpinBox(group);
    effectBrightnessInput_->setRange(0, 10);
    effectBrightnessInput_->setSuffix(QStringLiteral(" / 10"));
    form->addRow(QStringLiteral("Jas:"), effectBrightnessInput_);
    auto *experimentalNote = new QLabel(QStringLiteral(
        "Jas 5–10 je experimentální. Příkaz se odešle až tlačítkem Použít efekt."), group);
    experimentalNote->setWordWrap(true);
    form->addRow(QString(), experimentalNote);

    effectSpeedInput_ = new QSpinBox(group);
    effectSpeedInput_->setRange(0, 5);
    effectSpeedInput_->setToolTip(QStringLiteral("0 = nejrychlej\u0161\u00ed, 5 = nejpomalej\u0161\u00ed"));
    form->addRow(QStringLiteral("Rychlost:"), effectSpeedInput_);

    effectDirectionInput_ = new QComboBox(group);
    effectDirectionInput_->addItem(QStringLiteral("Sm\u011br 0"), 0);
    effectDirectionInput_->addItem(QStringLiteral("Sm\u011br 1 (opa\u010dn\u00fd)"), 1);
    form->addRow(QStringLiteral("Sm\u011br:"), effectDirectionInput_);

    effectRandomInput_ = new QCheckBox(QStringLiteral("N\u00e1hodn\u00e9 barvy"), group);
    form->addRow(QString(), effectRandomInput_);

    effectColorButton_ = new QPushButton(group);
    setColorButton(effectColorButton_, QColor(effectColorHex_));
    form->addRow(QStringLiteral("Barva efektu:"), effectColorButton_);

    effectPresetInput_ = new QComboBox(group);
    effectPresetInput_->addItem(QStringLiteral("\u010cerven\u00e1"), 0);
    effectPresetInput_->addItem(QStringLiteral("\u017dlut\u00e1"), 1);
    effectPresetInput_->addItem(QStringLiteral("Zelen\u00e1"), 2);
    effectPresetInput_->addItem(QStringLiteral("Azurov\u00e1"), 3);
    form->addRow(QStringLiteral("Surmount barva:"), effectPresetInput_);
    layout->addWidget(group);

    auto *buttons = new QHBoxLayout;
    effectApplyButton_ = new QPushButton(QStringLiteral("Pou\u017e\u00edt efekt"), page);
    auto *reload = new QPushButton(QStringLiteral("Na\u010d\u00edst z kl\u00e1vesnice"), page);
    buttons->addWidget(effectApplyButton_);
    buttons->addWidget(reload);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    effectStatus_ = new QLabel(QStringLiteral("\u010cek\u00e1m na na\u010dten\u00ed nastaven\u00ed."), page);
    effectStatus_->setWordWrap(true);
    layout->addWidget(effectStatus_);
    auto *note = new QLabel(QStringLiteral(
        "Rychlost a sm\u011br nejsou dostupn\u00e9 u v\u0161ech re\u017eim\u016f. "
        "Re\u017eim Custom znovu pou\u017eije naposledy zvolenou RGB banku. "
        "Kdy\u017e je aktivn\u00ed gk650k-omnis-dim off, zm\u011bna efektu je zablokov\u00e1. "
        "P\u0159\u00edkaz WRITE_CONFIG ukl\u00e1d\u00e1 nastaven\u00ed do kl\u00e1vesnice; "
        "nejde o \u010dty\u0159sekundov\u00fd n\u00e1hled."), page);
    note->setWordWrap(true);
    layout->addWidget(note);
    layout->addStretch();
    scroll->setWidget(page);
    tabs->addTab(scroll, QStringLiteral("Efekty"));

    connect(effectModeInput_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { effectsEdited_ = true; updateEffectControls(); });
    connect(effectBrightnessInput_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int) { effectsEdited_ = true; updateEffectControls(); });
    connect(effectSpeedInput_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int) { effectsEdited_ = true; updateEffectControls(); });
    connect(effectDirectionInput_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { effectsEdited_ = true; updateEffectControls(); });
    connect(effectPresetInput_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { effectsEdited_ = true; updateEffectControls(); });
    connect(effectRandomInput_, &QCheckBox::toggled,
            this, [this](bool) { effectsEdited_ = true; updateEffectControls(); });
    connect(effectColorButton_, &QPushButton::clicked, this, [this] {
        const QColor picked = QColorDialog::getColor(QColor(effectColorHex_), this,
            QStringLiteral("Barva hardwarov\u00e9ho efektu"));
        if (!picked.isValid()) return;
        effectColorHex_ = picked.name().toUpper();
        setColorButton(effectColorButton_, picked);
        effectsEdited_ = true;
        updateEffectControls();
    });
    connect(reload, &QPushButton::clicked, this, [this] {
        effectsEdited_ = false;
        refresh();
    });
    connect(effectApplyButton_, &QPushButton::clicked,
            this, [this] { applyHardwareEffect(); });
    updateEffectControls();
}

void MainWindow::loadEffectsFromSnapshot()
{
    if (!effectModeInput_) return;
    const QSignalBlocker modeBlock(effectModeInput_);
    const QSignalBlocker brightnessBlock(effectBrightnessInput_);
    const QSignalBlocker speedBlock(effectSpeedInput_);
    const QSignalBlocker directionBlock(effectDirectionInput_);
    const QSignalBlocker randomBlock(effectRandomInput_);
    const QSignalBlocker presetBlock(effectPresetInput_);

    effectModeInput_->setCurrentIndex(loadedSnapshot_.ok
        ? effectModeInput_->findData(loadedSnapshot_.mode) : -1);
    if (loadedSnapshot_.brightness >= 0 && loadedSnapshot_.brightness <= 10)
        effectBrightnessInput_->setValue(loadedSnapshot_.brightness);
    if (keyboard_effects::validSpeed(loadedSnapshot_.speed))
        effectSpeedInput_->setValue(loadedSnapshot_.speed);
    if (keyboard_effects::validDirection(loadedSnapshot_.direction))
        effectDirectionInput_->setCurrentIndex(loadedSnapshot_.direction);
    effectRandomInput_->setChecked(loadedSnapshot_.randomColor);
    if (keyboard_effects::validPreset(loadedSnapshot_.effectPreset))
        effectPresetInput_->setCurrentIndex(loadedSnapshot_.effectPreset);
    const QColor actual(QString::fromStdString(loadedSnapshot_.modeColor));
    if (actual.isValid()) effectColorHex_ = actual.name().toUpper();
    setColorButton(effectColorButton_, QColor(effectColorHex_));
    effectsEdited_ = false;
    if (!loadedSnapshot_.ok) {
        effectStatus_->setText(QStringLiteral("Kl\u00e1vesnice nen\u00ed dostupn\u00e1."));
    } else {
        effectStatus_->setText(QStringLiteral("Na\u010dten re\u017eim 0x%1 z profilu %2.")
            .arg(loadedSnapshot_.mode, 2, 16, QLatin1Char('0'))
            .arg(loadedSnapshot_.profile));
    }
    updateEffectControls();
}

void MainWindow::updateEffectControls()
{
    if (!effectModeInput_) return;
    const bool busy = static_cast<bool>(preview_) || refreshInProgress_ ||
                      mappingPhase_ != MappingPhase::Idle;
    const bool ready = loadedSnapshot_.ok && !busy;
    const auto *mode = keyboard_effects::find(static_cast<std::uint8_t>(
        effectModeInput_->currentData().toInt()));
    const unsigned flags = mode ? mode->flags : 0;
    effectModeInput_->setEnabled(ready);
    effectBrightnessInput_->setEnabled(ready && mode);
    effectSpeedInput_->setEnabled(ready && (flags & keyboard_effects::kSpeed));
    effectDirectionInput_->setEnabled(ready && (flags & keyboard_effects::kDirection));
    effectRandomInput_->setEnabled(ready && (flags & keyboard_effects::kRandomColor));
    effectColorButton_->setEnabled(ready && (flags & keyboard_effects::kColor) &&
                                   !effectRandomInput_->isChecked());
    effectPresetInput_->setEnabled(ready && (flags & keyboard_effects::kSurmountPreset));
    effectApplyButton_->setEnabled(ready && mode && effectsEdited_);
}

void MainWindow::applyHardwareEffect()
{
    if (!loadedSnapshot_.ok || preview_ || refreshInProgress_ ||
        mappingPhase_ != MappingPhase::Idle || !effectsEdited_) return;
    const auto *mode = keyboard_effects::find(static_cast<std::uint8_t>(
        effectModeInput_->currentData().toInt()));
    if (!mode) return;
    if (colorsDiffer() && QMessageBox::question(this,
            QStringLiteral("Neulo\u017een\u00e9 \u00fapravy RGB"),
            QStringLiteral("P\u0159epnut\u00ed efektu zahod\u00ed rozpracovan\u00e9 \u00fapravy v RGB editoru. Pokra\u010dovat?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;

    KeyboardEffectSettings target;
    target.mode = mode->value;
    target.brightness = effectBrightnessInput_->value();
    target.speed = (mode->flags & keyboard_effects::kSpeed)
        ? effectSpeedInput_->value() : loadedSnapshot_.speed;
    target.direction = (mode->flags & keyboard_effects::kDirection)
        ? effectDirectionInput_->currentData().toInt() : loadedSnapshot_.direction;
    target.randomColors = (mode->flags & keyboard_effects::kRandomColor)
        ? effectRandomInput_->isChecked() : loadedSnapshot_.randomColor;
    QColor color(QString::fromStdString(loadedSnapshot_.modeColor));
    if (mode->flags & keyboard_effects::kColor) color = QColor(effectColorHex_);
    if (mode->flags & keyboard_effects::kSurmountPreset) {
        static const QColor presets[] = {
            QColor(255, 0, 0), QColor(255, 255, 0),
            QColor(0, 255, 0), QColor(0, 255, 255)
        };
        target.surmountPreset = effectPresetInput_->currentData().toInt();
        color = presets[std::clamp(target.surmountPreset, 0, 3)];
        target.randomColors = false;
    } else {
        target.surmountPreset = keyboard_effects::validPreset(loadedSnapshot_.effectPreset)
            ? loadedSnapshot_.effectPreset : 0;
    }
    if (!color.isValid()) {
        QMessageBox::warning(this, QStringLiteral("Efekty"),
            QStringLiteral("Neplatn\u00e1 barva efektu."));
        return;
    }
    target.red = static_cast<std::uint8_t>(color.red());
    target.green = static_cast<std::uint8_t>(color.green());
    target.blue = static_cast<std::uint8_t>(color.blue());
    if (!keyboard_effects::validSpeed(target.speed) ||
        !keyboard_effects::validDirection(target.direction)) {
        QMessageBox::warning(this, QStringLiteral("Efekty"),
            QStringLiteral("Na\u010dten\u00e9 parametry neodpov\u00eddaj\u00ed protokolu. Obnov stav."));
        return;
    }
    effectApplyButton_->setEnabled(false);
    const KeyboardWriteResult result = setKeyboardEffect(loadedSnapshot_, target);
    if (!result.ok) {
        effectStatus_->setText(QString::fromStdString(result.message));
        QMessageBox::warning(this, QStringLiteral("Efekty"),
            QString::fromStdString(result.message));
        updateEffectControls();
        return;
    }
    editedColors_ = savedColors_; // No user edits can survive a mode change.
    effectsEdited_ = false;
    refresh();
    effectStatus_->setText(QStringLiteral("Efekt byl ulo\u017een a ov\u011b\u0159en. RGB banky z\u016fstaly zachovan\u00e9."));
}
