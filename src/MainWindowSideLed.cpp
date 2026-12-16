#include "MainWindow.h"
#include "KeyboardWriter.h"
#include "SideLedModes.h"

#include <QComboBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>

namespace {
QString sideLedHex(const side_led::Values &values)
{
    return QStringLiteral("%1 %2 %3")
        .arg(static_cast<qlonglong>(values[0]), 2, 16, QLatin1Char('0'))
        .arg(static_cast<qlonglong>(values[1]), 2, 16, QLatin1Char('0'))
        .arg(static_cast<qlonglong>(values[2]), 2, 16, QLatin1Char('0')).toUpper();
}
} // namespace

void MainWindow::updateSideLedControls()
{
    if (!sideLedSelect_ || !sideLedApplyButton_) return;
    const bool supported = loadedSnapshot_.ok && loadedSnapshot_.profile == 0 &&
        loadedSnapshot_.mapSize == 126 &&
        loadedSnapshot_.rolloverMode >= 0 && loadedSnapshot_.rolloverMode <= 1 &&
        loadedSnapshot_.pollingRate >= 0 && loadedSnapshot_.pollingRate <= 3 &&
        side_led::validIndex(loadedSnapshot_.sideLedMode);
    const bool busy = static_cast<bool>(preview_) || refreshInProgress_ ||
        mappingPhase_ != MappingPhase::Idle || rolloverUncertain_;
    sideLedSelect_->setEnabled(supported && !busy);
    sideLedApplyButton_->setEnabled(supported && !busy &&
        sideLedSelect_->currentData().isValid() &&
        side_led::validIndex(sideLedSelect_->currentData().toInt()) &&
        sideLedSelect_->currentData().toInt() != loadedSnapshot_.sideLedMode);
    if (rolloverUncertain_) {
        sideLedState_->setText(QStringLiteral(
            "Stav po neověřeném zápisu je nejistý. Nejdřív Načíst stav."));
    } else if (!loadedSnapshot_.ok) {
        sideLedState_->setText(QStringLiteral("Klávesnice není dostupná."));
    } else if (!supported) {
        sideLedState_->setText(QStringLiteral(
            "Tato kombinace zatím není podporována: profil %1, data %2. "
            "Povoleno jen pro profil 0 a jeden z 12 pozorovaných stavů.")
            .arg(loadedSnapshot_.profile).arg(sideLedHex(loadedSnapshot_.sideLedBytes)));
    } else {
        sideLedState_->setText(QStringLiteral(
            "Aktuálně v klávesnici: %1. %2 (raw %3).")
            .arg(loadedSnapshot_.sideLedMode + 1)
            .arg(QString::fromUtf8(side_led::kNames[static_cast<std::size_t>(loadedSnapshot_.sideLedMode)]))
            .arg(sideLedHex(loadedSnapshot_.sideLedBytes)));
    }
}

void MainWindow::applySideLedMode()
{
    if (!loadedSnapshot_.ok || loadedSnapshot_.profile != 0 ||
        !side_led::validIndex(loadedSnapshot_.sideLedMode) ||
        rolloverUncertain_ || preview_ || refreshInProgress_ ||
        mappingPhase_ != MappingPhase::Idle ||
        !sideLedSelect_ || !sideLedApplyButton_->isEnabled()) return;
    const int target = sideLedSelect_->currentData().toInt();
    const int previous = loadedSnapshot_.sideLedMode;
    if (!side_led::validIndex(target) || target == previous) return;
    sideLedApplyButton_->setEnabled(false);
    const auto result = setKeyboardSideLedMode(loadedSnapshot_, target);
    const QString backup = QString::fromStdString(result.backupPath);
    if (result.ok) {
        loadedSnapshot_.sideLedMode = target;
        loadedSnapshot_.sideLedBytes = side_led::kModes[static_cast<std::size_t>(target)];
        sideLedActionStatus_->setText(QString::fromStdString(result.message) +
            (backup.isEmpty() ? QString() : QStringLiteral("\nZáloha: %1").arg(backup)));
        updateSideLedControls();
        updateRolloverControls();
        updatePollingControls();
        return; // preserve pending main-RGB edits and all other tabs
    }

    rolloverUncertain_ = true; // block further guarded writes until explicit refresh
    sideLedActionStatus_->setText(QString::fromStdString(result.message) +
        (backup.isEmpty() ? QString() : QStringLiteral("\nZáloha: %1").arg(backup)));
    updateSideLedControls();
    updateRolloverControls();
    updatePollingControls();
    QMessageBox::critical(this, QStringLiteral("Nelze ověřit boční RGB"),
                          sideLedActionStatus_->text());
}
