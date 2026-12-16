#include "MainWindow.h"
#include "KeyboardWriter.h"
#include "RgbBankFile.h"

#include <QComboBox>
#include <QDateTime>
#include <QMessageBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSystemTrayIcon>
#include <QSpinBox>

#include <cstdlib>
#include <string>
#include <utility>

namespace {

bool sameColors(const std::vector<RgbSlot> &a, const std::vector<RgbSlot> &b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].r != b[i].r || a[i].g != b[i].g || a[i].b != b[i].b) return false;
    }
    return true;
}

bool sameDeviceState(const KeyboardSnapshot &a, const KeyboardSnapshot &b)
{
    return a.ok && b.ok && a.devicePath == b.devicePath &&
           a.mapSize == b.mapSize && a.profile == b.profile &&
           a.mode == b.mode && a.customBank == b.customBank &&
           a.brightness == b.brightness;
}

QString backupDirectory()
{
    const char *xdg = std::getenv("XDG_STATE_HOME");
    const QString base = (xdg && *xdg) ? QString::fromLocal8Bit(xdg)
        : QDir::homePath() + QStringLiteral("/.local/state");
    return QDir(base).filePath(QStringLiteral("gk650k-omnis-qt/backups"));
}

QString defaultFileName(int bank)
{
    return QStringLiteral("gk650k-rgb-bank-%1.json").arg(bank);
}

} // namespace

void MainWindow::setKeyLegendEnabled(bool enabled)
{
    if (keyLegendLayoutCombo_) keyLegendLayoutCombo_->setEnabled(enabled);
}

void MainWindow::updateBankControls()
{
    const bool ready = loadedSnapshot_.ok && loadedSnapshot_.mode == 0x14 &&
                       loadedSnapshot_.mapSize == 126;
    const bool busy = static_cast<bool>(preview_) || refreshInProgress_ ||
                      mappingPhase_ != MappingPhase::Idle;
    const bool bankReady = ready && editorBank_ >= 0 && editorBank_ <= 9 &&
                           savedColors_.size() == 126 && editedColors_.size() == 126;
    if (bankSelector_) bankSelector_->setEnabled(ready && !busy);
    if (bankReloadButton_) bankReloadButton_->setEnabled(ready && !busy);
    if (bankExportButton_) bankExportButton_->setEnabled(bankReady && !busy);
    if (bankImportButton_) bankImportButton_->setEnabled(bankReady && !busy);
    if (bankSaveButton_) bankSaveButton_->setEnabled(bankReady && !busy && colorsDiffer());
    if (bankActivateButton_) {
        bankActivateButton_->setEnabled(bankReady && !busy && !colorsDiffer());
        bankActivateButton_->setText(loadedSnapshot_.customBank == editorBank_
            ? QStringLiteral("Znovu aktivovat na klávesnici")
            : QStringLiteral("Aktivovat na klávesnici"));
    }
    if (brightnessInput_) brightnessInput_->setEnabled(loadedSnapshot_.ok && !busy);
    if (brightnessSlider_) brightnessSlider_->setEnabled(loadedSnapshot_.ok && !busy);
    if (brightnessApplyButton_) {
        brightnessApplyButton_->setEnabled(loadedSnapshot_.ok && !busy &&
            loadedSnapshot_.brightness >= 0 && loadedSnapshot_.brightness <= 10 &&
            brightnessInput_->value() != loadedSnapshot_.brightness);
    }
    updateEffectControls();
    updateRolloverControls();
    updatePollingControls();
    updateSideLedControls();
}

void MainWindow::selectEditorBank(int bank)
{
    if (bank < 0 || bank > 9 || bank == editorBank_) return;
    const auto revertSelection = [this] {
        const QSignalBlocker blocker(bankSelector_);
        bankSelector_->setCurrentIndex(editorBank_);
    };
    if (preview_ || mappingPhase_ != MappingPhase::Idle || refreshInProgress_ ||
        !loadedSnapshot_.ok || loadedSnapshot_.mode != 0x14) {
        revertSelection();
        return;
    }
    if (colorsDiffer() && QMessageBox::question(this, QStringLiteral("Zahodit úpravy?"),
            QStringLiteral("Přepnutí banky zahodí rozpracované RGB změny. Pokračovat?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        revertSelection();
        return;
    }
    const auto current = readKeyboardSnapshot();
    if (!sameDeviceState(current, loadedSnapshot_)) {
        QMessageBox::warning(this, QStringLiteral("RGB banky"),
            QStringLiteral("Zařízení změnilo stav. Nejdřív klikni Načíst stav."));
        revertSelection();
        return;
    }
    const auto colors = readKeyboardColorBank(current, bank);
    if (!colors.ok || colors.rgbSlots.size() != 126) {
        QMessageBox::warning(this, QStringLiteral("RGB banky"),
            QString::fromStdString(colors.message));
        revertSelection();
        return;
    }
    editorBank_ = bank;
    savedColors_ = colors.rgbSlots;
    editedColors_ = savedColors_;
    refreshRgbTable();
    updateMappingControls();
    rgbStatus_->setText(QStringLiteral("Načtena banka %1; aktivní banka klávesnice je %2.")
        .arg(editorBank_).arg(current.customBank));
}

void MainWindow::loadEditorBank()
{
    if (preview_ || mappingPhase_ != MappingPhase::Idle || editorBank_ < 0) return;
    if (colorsDiffer() && QMessageBox::question(this, QStringLiteral("Načíst banku?"),
            QStringLiteral("Zahodit rozpracované změny a načíst banku %1 z klávesnice?")
                .arg(editorBank_), QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No) != QMessageBox::Yes) return;
    const auto current = readKeyboardSnapshot();
    if (!sameDeviceState(current, loadedSnapshot_)) {
        QMessageBox::warning(this, QStringLiteral("RGB banky"),
                             QStringLiteral("Stav klávesnice se změnil. Obnov stav."));
        return;
    }
    const auto colors = readKeyboardColorBank(current, editorBank_);
    if (!colors.ok || colors.rgbSlots.size() != 126) {
        QMessageBox::warning(this, QStringLiteral("RGB banky"),
                             QString::fromStdString(colors.message));
        return;
    }
    savedColors_ = colors.rgbSlots;
    editedColors_ = savedColors_;
    refreshRgbTable();
    rgbStatus_->setText(QStringLiteral("Banka %1 znovu načtena z klávesnice.").arg(editorBank_));
}

void MainWindow::exportEditorBank()
{
    if (preview_ || mappingPhase_ != MappingPhase::Idle || editorBank_ < 0 ||
        savedColors_.size() != 126) return;
    const auto now = readKeyboardSnapshot();
    if (!sameDeviceState(now, loadedSnapshot_)) {
        QMessageBox::warning(this, QStringLiteral("Export RGB banky"),
            QStringLiteral("Zařízení změnilo konfiguraci. Obnov stav."));
        return;
    }
    const auto actual = readKeyboardColorBank(now, editorBank_);
    if (!actual.ok || actual.rgbSlots.size() != 126) {
        QMessageBox::warning(this, QStringLiteral("Export RGB banky"),
                             QString::fromStdString(actual.message));
        return;
    }
    const QString file = QFileDialog::getSaveFileName(this,
        QStringLiteral("Exportovat uloženou RGB banku"), defaultFileName(editorBank_),
        QStringLiteral("JSON (*.json)"));
    if (file.isEmpty()) return;
    QString error;
    if (!RgbBankFile::save(file, {editorBank_, actual.rgbSlots}, error)) {
        QMessageBox::warning(this, QStringLiteral("Export RGB banky"), error);
        return;
    }
    rgbEditStatus_->setText(QStringLiteral(
        "Exportována skutečně uložená banka %1 do %2. Neuložené úpravy v editoru nejsou v exportu.")
        .arg(editorBank_).arg(file));
}

void MainWindow::importEditorBank()
{
    if (preview_ || mappingPhase_ != MappingPhase::Idle || editorBank_ < 0 ||
        savedColors_.size() != 126) return;
    const QString file = QFileDialog::getOpenFileName(this,
        QStringLiteral("Importovat RGB barvy do editoru"), QString(),
        QStringLiteral("JSON (*.json)"));
    if (file.isEmpty()) return;
    RgbBankDocument data;
    QString error;
    if (!RgbBankFile::load(file, data, error)) {
        QMessageBox::warning(this, QStringLiteral("Import RGB banky"), error);
        return;
    }
    if (colorsDiffer() && QMessageBox::question(this, QStringLiteral("Nahradit úpravy?"),
            QStringLiteral("Import nahradí současné rozpracované barvy v editoru. Pokračovat?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    if (data.sourceBank != editorBank_ && QMessageBox::question(this,
            QStringLiteral("Import do jiné banky"),
            QStringLiteral("Soubor pochází z banky %1. Importovat jej do editoru banky %2?")
                .arg(data.sourceBank).arg(editorBank_),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    editedColors_ = std::move(data.colors);
    refreshRgbTable();
    rgbEditStatus_->setText(QStringLiteral(
        "Importováno z %1 do editoru banky %2. Hardware nebyl změněn; "
        "pro trvalý zápis použij Uložit barvy do banky.").arg(file).arg(editorBank_));
}

void MainWindow::saveEditorBank()
{
    if (preview_ || mappingPhase_ != MappingPhase::Idle ||
        !loadedSnapshot_.ok || editorBank_ < 0 || !colorsDiffer() ||
        savedColors_.size() != 126 || editedColors_.size() != 126) return;
    if (QMessageBox::question(this, QStringLiteral("TRVALÝ zápis RGB banky"),
        QStringLiteral("Zapsat rozpracované barvy do banky %1 v paměti klávesnice? "
                       "Před zápisem se vytvoří záloha původní banky v JSON. "
                       "Operace mění uloženou konfiguraci, nikoli pouze dočasný náhled.")
            .arg(editorBank_), QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No) != QMessageBox::Yes) return;
    const auto now = readKeyboardSnapshot();
    if (!sameDeviceState(now, loadedSnapshot_)) {
        QMessageBox::warning(this, QStringLiteral("Zápis RGB banky"),
            QStringLiteral("Zařízení změnilo konfiguraci; zápis odmítnut."));
        return;
    }
    const auto actual = readKeyboardColorBank(now, editorBank_);
    if (!actual.ok || !sameColors(actual.rgbSlots, savedColors_)) {
        QMessageBox::warning(this, QStringLiteral("Zápis RGB banky"),
            QStringLiteral("Původní banka se změnila. Znovu ji načti; zápis odmítnut."));
        return;
    }
    const QString directory = backupDirectory();
    if (!QDir().mkpath(directory)) {
        QMessageBox::warning(this, QStringLiteral("Zápis RGB banky"),
                             QStringLiteral("Nelze vytvořit adresář záloh: %1").arg(directory));
        return;
    }
    const QString backup = QDir(directory).filePath(QStringLiteral("bank-%1-%2-%3.json")
        .arg(editorBank_)
        .arg(QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddTHHmmsszzzZ")))
        .arg(QDateTime::currentMSecsSinceEpoch()));
    QString fileError;
    if (!RgbBankFile::save(backup, {editorBank_, actual.rgbSlots}, fileError)) {
        QMessageBox::warning(this, QStringLiteral("Zápis RGB banky"),
            QStringLiteral("Záloha selhala. Do zařízení se nic nezapsalo: %1").arg(fileError));
        return;
    }
    RgbBankDocument checkBackup;
    if (!RgbBankFile::load(backup, checkBackup, fileError) ||
        !sameColors(checkBackup.colors, actual.rgbSlots)) {
        QMessageBox::critical(this, QStringLiteral("Zápis RGB banky"),
            QStringLiteral("Zálohu nebylo možné ověřit; do klávesnice nic nezapisuji."));
        return;
    }
    const auto result = writeKeyboardCustomBank(now, editorBank_,
                                                 actual.rgbSlots, editedColors_);
    if (!result.ok) {
        QMessageBox::critical(this, QStringLiteral("Zápis RGB banky se nezdařil"),
            QStringLiteral("%1\n\nZáloha původních barev: %2")
                .arg(QString::fromStdString(result.message)).arg(backup));
        rgbEditStatus_->setText(QStringLiteral("CHYBA zápisu; původní banka zálohována: %1")
            .arg(backup));
        return;
    }
    savedColors_ = editedColors_;
    refreshRgbTable();
    rgbEditStatus_->setText(QStringLiteral(
        "Banka %1 trvale uložena a ověřena. Původní barvy: %2")
        .arg(editorBank_).arg(backup));
}

void MainWindow::activateEditorBank()
{
    if (preview_ || mappingPhase_ != MappingPhase::Idle || !loadedSnapshot_.ok ||
        editorBank_ < 0 || colorsDiffer()) return;
    const QString confirmation = loadedSnapshot_.customBank == editorBank_
        ? QStringLiteral("Znovu aplikovat Custom režim a banku %1? "
                         "Obsah RGB bank se nezmění.").arg(editorBank_)
        : QStringLiteral("Přepnout Custom banku z %1 na %2 a aplikovat "
                         "její barvy? Obsah RGB bank se nezmění.")
              .arg(loadedSnapshot_.customBank).arg(editorBank_);
    if (QMessageBox::question(this, QStringLiteral("Aktivace RGB banky"),
        confirmation, QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No) != QMessageBox::Yes) return;
    const auto result = selectKeyboardCustomBank(loadedSnapshot_, editorBank_);
    if (!result.ok) {
        QMessageBox::warning(this, QStringLiteral("Aktivace RGB banky"),
                             QString::fromStdString(result.message));
        return;
    }
    refresh();
    rgbEditStatus_->setText(QStringLiteral(
        "Custom režim a banka %1 zapsány; firmware potvrdil číslo banky. "
        "Fyzické podsvícení je potřeba ověřit pohledem.").arg(editorBank_));
}

void MainWindow::applyBrightness()
{
    if (preview_ || mappingPhase_ != MappingPhase::Idle || !loadedSnapshot_.ok) return;
    const int target = brightnessInput_->value();
    if (target == loadedSnapshot_.brightness) return;
    const auto result = setKeyboardBrightness(loadedSnapshot_, target);
    if (!result.ok) {
        QMessageBox::warning(this, QStringLiteral("Změna jasu"),
                             QString::fromStdString(result.message));
        return;
    }
    // Preserve an independently edited brightness on the Effects tab.
    if (effectBrightnessInput_->value() == loadedSnapshot_.brightness) {
        const QSignalBlocker blocker(effectBrightnessInput_);
        effectBrightnessInput_->setValue(target);
    }
    loadedSnapshot_.setVerifiedBrightness(static_cast<std::uint8_t>(target));
    brightness_->setText(QString::number(target));
    brightnessActionStatus_->setText(QStringLiteral(
        "Jas nastaven na %1 a potvrzen následným čtením.").arg(target));
    if (trayIcon_) trayIcon_->setToolTip(QStringLiteral(
        "GK650K Omnis · profil %1 · jas %2")
        .arg(loadedSnapshot_.profile).arg(target));
    updateBankControls();
    updateRgbControls();
    updateMappingControls();
}
