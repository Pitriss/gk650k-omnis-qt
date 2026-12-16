#include "MainWindow.h"
#include "KeyboardWriter.h"

#include <QComboBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>

namespace {
QString modeName(int flag)
{
    if (flag == 1) return QStringLiteral("6KRO");
    if (flag == 0) return QStringLiteral("NKRO");
    return QStringLiteral("neznámý");
}
} // namespace

void MainWindow::updateRolloverControls()
{
    if (!rolloverSelect_ || !rolloverApplyButton_) return;
    const bool supported = loadedSnapshot_.ok && loadedSnapshot_.profile == 0 &&
        loadedSnapshot_.mapSize == 126 && loadedSnapshot_.pollingRate == 0 &&
        (loadedSnapshot_.rolloverMode == 0 || loadedSnapshot_.rolloverMode == 1);
    const bool busy = static_cast<bool>(preview_) || refreshInProgress_ ||
                      mappingPhase_ != MappingPhase::Idle || rolloverUncertain_;
    rolloverSelect_->setEnabled(supported && !busy);
    rolloverApplyButton_->setEnabled(supported && !busy &&
        rolloverSelect_->currentData().isValid() &&
        rolloverSelect_->currentData().toInt() != loadedSnapshot_.rolloverMode);
    if (rolloverUncertain_) {
        rolloverState_->setText(QStringLiteral(
            "Stav po pokusu o zápis není potvrzen. Zkontroluj zprávu a klikni Načíst stav."));
    } else if (!loadedSnapshot_.ok) {
        rolloverState_->setText(QStringLiteral("Klávesnice není dostupná."));
    } else if (!supported) {
        rolloverState_->setText(QStringLiteral(
            "Přepínání je dovoleno jen v profilu 0 při 1000 Hz a známé hodnotě 0/1. "
            "Aktuálně: profil %1, flag %2, polling %3.")
                .arg(loadedSnapshot_.profile).arg(loadedSnapshot_.rolloverMode)
                .arg(loadedSnapshot_.pollingRate));
    } else {
        rolloverState_->setText(QStringLiteral(
            "Aktuálně v klávesnici: %1. Polling rate: 1000 Hz (raw 0x00).")
                .arg(modeName(loadedSnapshot_.rolloverMode)));
    }
}

void MainWindow::applyRollover()
{
    if (!loadedSnapshot_.ok || loadedSnapshot_.profile != 0 ||
        loadedSnapshot_.pollingRate != 0 || rolloverUncertain_ || preview_ ||
        refreshInProgress_ || mappingPhase_ != MappingPhase::Idle ||
        !rolloverSelect_ || !rolloverApplyButton_->isEnabled()) return;
    const int target = rolloverSelect_->currentData().toInt();
    const int previous = loadedSnapshot_.rolloverMode;
    if (target == previous || (target != 0 && target != 1)) return;

    rolloverApplyButton_->setEnabled(false);
    const auto result = setKeyboardRollover(loadedSnapshot_, target);
    const QString backup = QString::fromStdString(result.backupPath);
    if (result.ok) {
        loadedSnapshot_.rolloverMode = target;
        rolloverActionStatus_->setText(QStringLiteral(
            "%1 Původní konfigurace: %2")
            .arg(QString::fromStdString(result.message),
                 backup.isEmpty() ? QStringLiteral("bez nového zápisu") : backup));
        updateRolloverControls();
        updatePollingControls();
        updateSideLedControls();
        return; // RGB edits and other tabs must remain untouched
    }

    rolloverUncertain_ = true;
    rolloverActionStatus_->setText(QString::fromStdString(result.message) +
        (backup.isEmpty() ? QString() : QStringLiteral("\nZáloha: %1").arg(backup)));
    updateRolloverControls();
    QMessageBox::critical(this, QStringLiteral("Nelze ověřit přepnutí rollover"),
        rolloverActionStatus_->text());

    // Offer a guarded, independent recovery attempt only if a fresh read
    // confirms that this same device now reports the other rollover value.
    const auto live = readKeyboardSnapshot();
    if (live.ok && live.devicePath == loadedSnapshot_.devicePath &&
        live.profile == 0 && live.pollingRate == 0 &&
        live.mode == loadedSnapshot_.mode &&
        live.customBank == loadedSnapshot_.customBank &&
        live.brightness == loadedSnapshot_.brightness &&
        live.rolloverMode >= 0 && live.rolloverMode <= 1 &&
        live.rolloverMode != previous &&
        QMessageBox::question(this, QStringLiteral("Obnovit předchozí režim?"),
            QStringLiteral("Klávesnice hlásí %1 místo původního %2. "
                           "Pokusit se vrátit původní režim samostatným "
                           "ověřeným zápisem? Vytvoří se nová záloha.")
                .arg(modeName(live.rolloverMode), modeName(previous)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
        const auto restored = setKeyboardRollover(live, previous);
        rolloverActionStatus_->setText(QString::fromStdString(restored.message) +
            (restored.backupPath.empty() ? QString() :
             QStringLiteral("\nZáloha obnovy: %1")
                 .arg(QString::fromStdString(restored.backupPath))));
        if (!restored.ok) {
            QMessageBox::critical(this, QStringLiteral("Obnova se nepodařila"),
                                  rolloverActionStatus_->text());
        }
    }
    // Deliberately require a fresh read to re-enable editing after a failed
    // transaction. Do not discard pending RGB colors by calling refresh().
    updateRolloverControls();
    updatePollingControls();
    updateSideLedControls();
}

namespace {
QString pollingName(int raw)
{
    switch (raw) {
    case 0: return QStringLiteral("1000 Hz");
    case 1: return QStringLiteral("500 Hz");
    case 2: return QStringLiteral("250 Hz");
    case 3: return QStringLiteral("125 Hz");
    default: return QStringLiteral("neznámý");
    }
}
} // namespace

void MainWindow::updatePollingControls()
{
    if (!pollingSelect_ || !pollingApplyButton_) return;
    const bool supported = loadedSnapshot_.ok && loadedSnapshot_.profile == 0 &&
        loadedSnapshot_.mapSize == 126 &&
        (loadedSnapshot_.rolloverMode == 0 || loadedSnapshot_.rolloverMode == 1) &&
        loadedSnapshot_.pollingRate >= 0 && loadedSnapshot_.pollingRate <= 3;
    const bool busy = static_cast<bool>(preview_) || refreshInProgress_ ||
                      mappingPhase_ != MappingPhase::Idle || rolloverUncertain_;
    pollingSelect_->setEnabled(supported && !busy);
    pollingApplyButton_->setEnabled(supported && !busy &&
        pollingSelect_->currentData().isValid() &&
        pollingSelect_->currentData().toInt() != loadedSnapshot_.pollingRate);
    if (rolloverUncertain_) {
        pollingState_->setText(QStringLiteral(
            "Po zápisu není stav potvrzen. Nejdřív použij Načíst stav."));
    } else if (!loadedSnapshot_.ok) {
        pollingState_->setText(QStringLiteral("Klávesnice není dostupná."));
    } else if (!supported) {
        pollingState_->setText(QStringLiteral(
            "Nastavení je omezeno na profil 0, flag NKRO 0/1 a raw polling 0..3. "
            "Aktuálně: profil %1, flag %2, polling %3.")
                .arg(loadedSnapshot_.profile).arg(loadedSnapshot_.rolloverMode)
                .arg(loadedSnapshot_.pollingRate));
    } else {
        pollingState_->setText(QStringLiteral(
            "Aktuálně v klávesnici: %1 (raw %2), odvozeno ze softwaru GK650K.")
                .arg(pollingName(loadedSnapshot_.pollingRate))
                .arg(loadedSnapshot_.pollingRate));
    }
}

void MainWindow::applyPollingRate()
{
    if (!loadedSnapshot_.ok || loadedSnapshot_.profile != 0 ||
        loadedSnapshot_.pollingRate < 0 || loadedSnapshot_.pollingRate > 3 ||
        rolloverUncertain_ || preview_ || refreshInProgress_ ||
        mappingPhase_ != MappingPhase::Idle ||
        !pollingSelect_ || !pollingApplyButton_->isEnabled()) return;
    const int target = pollingSelect_->currentData().toInt();
    const int previous = loadedSnapshot_.pollingRate;
    if (target == previous || target < 0 || target > 3) return;

    pollingApplyButton_->setEnabled(false);
    const auto result = setKeyboardPollingRate(loadedSnapshot_, target);
    const QString backup = QString::fromStdString(result.backupPath);
    if (result.ok) {
        loadedSnapshot_.pollingRate = target;
        pollingActionStatus_->setText(QStringLiteral("%1\nZáloha: %2")
            .arg(QString::fromStdString(result.message),
                 backup.isEmpty() ? QStringLiteral("bez nového zápisu") : backup));
        updatePollingControls();
        updateSideLedControls();
        updateRolloverControls();
        return; // leave pending RGB edits intact
    }

    rolloverUncertain_ = true; // block both config controls until fresh read
    pollingActionStatus_->setText(QString::fromStdString(result.message) +
        (backup.isEmpty() ? QString() : QStringLiteral("\nZáloha: %1").arg(backup)));
    updatePollingControls();
    updateSideLedControls();
    updateRolloverControls();
    QMessageBox::critical(this, QStringLiteral("Nelze ověřit polling rate"),
                          pollingActionStatus_->text());

    const auto live = readKeyboardSnapshot();
    if (live.ok && live.devicePath == loadedSnapshot_.devicePath &&
        live.profile == 0 && live.rolloverMode == loadedSnapshot_.rolloverMode &&
        live.mode == loadedSnapshot_.mode &&
        live.customBank == loadedSnapshot_.customBank &&
        live.brightness == loadedSnapshot_.brightness &&
        live.pollingRate >= 0 && live.pollingRate <= 3 &&
        live.pollingRate != previous &&
        QMessageBox::question(this, QStringLiteral("Obnovit původní frekvenci?"),
            QStringLiteral("Klávesnice hlásí %1 místo %2. "
                           "Pokusit se vrátit původní hodnotu samostatným "
                           "ověřeným zápisem? Vytvoří se nová záloha.")
                .arg(pollingName(live.pollingRate), pollingName(previous)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
        const auto restored = setKeyboardPollingRate(live, previous);
        pollingActionStatus_->setText(QString::fromStdString(restored.message) +
            (restored.backupPath.empty() ? QString() :
             QStringLiteral("\nZáloha obnovy: %1")
                 .arg(QString::fromStdString(restored.backupPath))));
        if (!restored.ok) {
            QMessageBox::critical(this, QStringLiteral("Obnova se nepodařila"),
                                  pollingActionStatus_->text());
        }
    }
    // Demand an explicit hardware refresh after any unverified write.
    updatePollingControls();
    updateSideLedControls();
    updateRolloverControls();
}
