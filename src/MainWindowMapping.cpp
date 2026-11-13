#include "MainWindow.h"
#include <QComboBox>
#include "MappingInputPolicy.h"
#include "TransientRgbPreview.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>

#include <algorithm>
#include <string>
#include <utility>

namespace {

QByteArray mappingFileHash(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 128 * 1024) return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

bool sameBank(const std::vector<RgbSlot> &a, const std::vector<RgbSlot> &b)
{
    if (a.size() != b.size()) return false;
    return std::equal(a.begin(), a.end(), b.begin(),
        [](const RgbSlot &x, const RgbSlot &y) {
            return x.r == y.r && x.g == y.g && x.b == y.b;
        });
}

} // namespace

void MainWindow::refreshMappingViews()
{
    const auto map = keyMapping_.rgbMapping();
    if (ansiView_) ansiView_->setMapping(map);
    if (mapView_) mapView_->setMapping(map);
    if (mappingFile_) mappingFile_->setText(mappingPath_);
    if (mappingStats_) {
        int learnable = 0;
        int learned = 0;
        for (const auto &key : keySequence_) {
            if (mapping_input_policy::needsVisualAssignment(key.id)) continue;
            ++learnable;
            const auto entry = keyMapping_.entries().value(key.id);
            if (entry.qtKey || entry.nativeScanCode) ++learned;
        }
        mappingStats_->setText(QStringLiteral(
            "Fyzické stisky: %1/%2 · Namapované klávesy: %3/104 · "
            "Space = %4 · PrtSc pouze kliknutím. Zpět vrací poslední krok.")
            .arg(learned).arg(learnable)
            .arg(keyMapping_.knownRgbCount())
            .arg(keyMapping_.slotForKey(QStringLiteral("space"))));
    }
    if (rgbTable_ && !editedColors_.empty()) refreshRgbTable();
    updateMappingControls();
}

void MainWindow::refreshMappingFileWatch()
{
    if (!mappingWatcher_) return;
    if (!mappingWatcher_->files().isEmpty()) {
        mappingWatcher_->removePaths(mappingWatcher_->files());
    }
    if (!mappingWatcher_->directories().isEmpty()) {
        mappingWatcher_->removePaths(mappingWatcher_->directories());
    }
    if (QFileInfo::exists(mappingPath_)) mappingWatcher_->addPath(mappingPath_);
    const QString dir = QFileInfo(mappingPath_).absolutePath();
    if (QDir(dir).exists()) mappingWatcher_->addPath(dir);
}

void MainWindow::reloadMapping(bool externalChange)
{
    // QFileSystemWatcher sees QSaveFile's atomic replacement after our own save.
    // Ignore that notification so it cannot erase the current undo history.
    if (externalChange && !knownMappingHash_.isEmpty() &&
        mappingFileHash(mappingPath_) == knownMappingHash_) {
        refreshMappingFileWatch();
        return;
    }
    if (mappingPhase_ != MappingPhase::Idle || preview_) {
        if (externalChange) mappingReloadTimer_->start(1300);
        else mappingStatus_->setText(QStringLiteral("Nejprve ukonči aktivní test nebo učení."));
        return;
    }
    if (!QFileInfo::exists(mappingPath_)) {
        mappingStatus_->setText(QStringLiteral("Soubor neexistuje; zachovávám mapu v paměti."));
        refreshMappingFileWatch();
        return;
    }
    KeyboardMapping loaded;
    QString error;
    if (!loaded.load(mappingPath_, knownKeyIds_, error)) {
        mappingStatus_->setText(QStringLiteral("CHYBA načtení: %1").arg(error));
        refreshMappingFileWatch();
        return; // never destroy a good mapping due to malformed external JSON
    }
    keyMapping_ = std::move(loaded);
    knownMappingHash_ = mappingFileHash(mappingPath_);
    learnUndo_.clear();
    probeUndo_.clear();
    mappingStatus_->setText(externalChange
        ? QStringLiteral("Mapování aktualizováno po změně souboru.")
        : QStringLiteral("Mapování načteno ze souboru."));
    refreshMappingFileWatch();
    refreshMappingViews();
}

void MainWindow::saveMapping()
{
    QString error;
    if (!keyMapping_.save(mappingPath_, error)) {
        mappingStatus_->setText(QStringLiteral("CHYBA ukládání: %1").arg(error));
        QMessageBox::warning(this, QStringLiteral("Mapování GK650K"), error);
        return;
    }
    knownMappingHash_ = mappingFileHash(mappingPath_);
    refreshMappingFileWatch();
    refreshMappingViews();
    mappingStatus_->setText(QStringLiteral("Mapování uloženo: %1").arg(mappingPath_));
}

void MainWindow::updateMappingControls()
{
    const bool idle = mappingPhase_ == MappingPhase::Idle;
    const bool learning = mappingPhase_ == MappingPhase::LearnKeys;
    const bool probing = mappingPhase_ == MappingPhase::ProbeRgb;
    const bool ready = loadedSnapshot_.ok && loadedSnapshot_.mode == 0x14 &&
                       loadedSnapshot_.brightness > 0 && savedColors_.size() == 126 &&
                       editorBank_ == loadedSnapshot_.customBank;
    if (learnStartButton_) learnStartButton_->setEnabled(idle && !preview_);
    if (learnBackButton_) learnBackButton_->setEnabled(
        !learnUndo_.empty() && !preview_ && !probing);
    if (learnSkipButton_) learnSkipButton_->setEnabled(learning);
    if (learnStopButton_) learnStopButton_->setEnabled(learning);
    if (probeStartButton_) probeStartButton_->setEnabled(idle && ready && !preview_);
    if (probeBackButton_) probeBackButton_->setEnabled(
        !probeUndo_.empty() && ready && !learning && (probing || !preview_));
    if (probeSkipButton_) probeSkipButton_->setEnabled(probing);
    if (probeStopButton_) probeStopButton_->setEnabled(probing);
    if (probeSlotInput_) probeSlotInput_->setEnabled(idle);
    setKeyLegendEnabled(idle);
    if (refreshButton_) refreshButton_->setEnabled(idle && !refreshInProgress_ && !preview_);
}

void MainWindow::startKeyLearning()
{
    if (mappingPhase_ != MappingPhase::Idle || preview_ || keySequence_.isEmpty()) return;
    // Advance selects the first still-unlearned key (starting at index 0).
    learningIndex_ = -1;
    mappingPhase_ = MappingPhase::LearnKeys;
    blinkPhase_ = true;
    keyBlinkTimer_->start();
    advanceKeyLearning();
    setFocus(Qt::OtherFocusReason);
    activateWindow();
}

void MainWindow::advanceKeyLearning()
{
    if (mappingPhase_ != MappingPhase::LearnKeys) return;
    // Starts at the first unlearned key on a fresh invocation and afterwards
    // advances by exactly one. Skipped keys stay missing for another session.
    if (learningIndex_ < 0) learningIndex_ = 0;
    else ++learningIndex_;
    while (learningIndex_ < keySequence_.size()) {
        const QString &id = keySequence_.at(learningIndex_).id;
        if (mapping_input_policy::needsVisualAssignment(id)) {
            // On KDE/Wayland the compositor may handle PrintScreen before Qt.
            // Do not make the user press it just to learn a scan code.
            ++learningIndex_;
            continue;
        }
        const auto entry = keyMapping_.entries().value(id);
        if (entry.qtKey == 0 && entry.nativeScanCode == 0) break;
        ++learningIndex_;
    }
    if (learningIndex_ >= keySequence_.size()) {
        stopKeyLearning();
        learningStatus_->setText(QStringLiteral(
            "Učení dokončeno. PrintScreen byl bezpečně vynechán; jeho RGB pozici "
            "přiřaď kliknutím na model v druhém kroku."));
        return;
    }
    showLearningStep();
}

void MainWindow::showLearningStep()
{
    if (mappingPhase_ != MappingPhase::LearnKeys || learningIndex_ < 0 ||
        learningIndex_ >= keySequence_.size()) return;
    const auto &key = keySequence_.at(learningIndex_);
    blinkPhase_ = true;
    mapView_->blinkKey(key.id, true);
    learningStatus_->setText(QStringLiteral(
        "Klávesa %1 (%2 z %3): bliká na modelu. Stiskni právě ji na skutečné "
        "klávesnici. Při nefunkčním Fn/Spectra použij Přeskočit.")
        .arg(key.caption).arg(learningIndex_ + 1).arg(static_cast<int>(keySequence_.size())));
    updateMappingControls();
}

void MainWindow::skipKeyLearning()
{
    if (mappingPhase_ != MappingPhase::LearnKeys || learningIndex_ < 0 ||
        learningIndex_ >= keySequence_.size()) return;
    learnUndo_.push_back({learningIndex_, keyMapping_});
    advanceKeyLearning();
}

void MainWindow::undoKeyLearning()
{
    if (learnUndo_.empty() || preview_ || mappingPhase_ == MappingPhase::ProbeRgb) return;
    const auto step = learnUndo_.back();
    learnUndo_.pop_back();
    keyMapping_ = step.before;
    if (mappingPhase_ == MappingPhase::Idle) {
        mappingPhase_ = MappingPhase::LearnKeys;
        keyBlinkTimer_->start();
    }
    learningIndex_ = step.position;
    saveMapping();
    showLearningStep();
}

void MainWindow::stopKeyLearning()
{
    if (mappingPhase_ != MappingPhase::LearnKeys) return;
    keyBlinkTimer_->stop();
    mapView_->blinkKey({}, false);
    mappingPhase_ = MappingPhase::Idle;
    learningStatus_->setText(QStringLiteral("Učení pozastaveno. Potvrzené klávesy zůstaly uložené."));
    updateMappingControls();
}

void MainWindow::handleMappingKey(QKeyEvent *event)
{
    if (event->isAutoRepeat()) return;
    const int qtKey = event->key() == Qt::Key_unknown ? 0 : event->key();
    // This only consumes events delivered to Qt. KDE may already have handled
    // the global screenshot shortcut, so do not request physical PrintScreen.
    if (qtKey == Qt::Key_Print || qtKey == Qt::Key_SysReq) {
        const QString warning = QStringLiteral(
            "PrintScreen nestiskávej: systém může vytvořit screenshot. "
            "RGB pozici přiřaď kliknutím na PrtSc v modelu.");
        if (mappingPhase_ == MappingPhase::LearnKeys) learningStatus_->setText(warning);
        else if (mappingPhase_ == MappingPhase::ProbeRgb) probeStatus_->setText(warning);
        return;
    }
    const quint32 scanCode = event->nativeScanCode();
    if (mappingPhase_ == MappingPhase::LearnKeys) {
        if (learningIndex_ < 0 || learningIndex_ >= keySequence_.size()) return;
        const QString keyId = keySequence_.at(learningIndex_).id;
        const KeyboardMapping before = keyMapping_;
        QString error;
        if (!keyMapping_.learnKey(keyId, qtKey, scanCode, error)) {
            learningStatus_->setText(QStringLiteral("Stisk nepřijat: %1").arg(error));
            return;
        }
        learnUndo_.push_back({learningIndex_, before});
        saveMapping();
        advanceKeyLearning();
    } else if (mappingPhase_ == MappingPhase::ProbeRgb) {
        const QString keyId = keyMapping_.keyForPress(qtKey, scanCode);
        if (keyId.isEmpty()) {
            probeStatus_->setText(QStringLiteral(
                "Stisk nemá jednoznačně naučený kód (Qt=%1, scan=%2). "
                "Klikni odpovídající klávesu na modelu nebo nejprve spusť učení.")
                .arg(qtKey).arg(scanCode));
            return;
        }
        assignCurrentSlot(keyId);
    }
}

void MainWindow::handleModelClick(const QString &keyId)
{
    if (mappingPhase_ == MappingPhase::ProbeRgb) {
        assignCurrentSlot(keyId);
        return;
    }
    if (mappingPhase_ == MappingPhase::LearnKeys) return;
    const int slot = keyMapping_.slotForKey(keyId);
    if (slot < 0) {
        mappingStatus_->setText(QStringLiteral("Klávesa %1 nemá RGB slot.").arg(keyId));
    } else {
        selectRgbSlot(slot);
    }
}

bool MainWindow::preflightRgbProbe(QString &error) const
{
    if (savedColors_.size() != 126 || !loadedSnapshot_.ok ||
        editorBank_ != loadedSnapshot_.customBank ||
        loadedSnapshot_.mode != 0x14 || loadedSnapshot_.brightness == 0) {
        error = QStringLiteral("Nutný je připojený GK650 v režimu Custom s nenulovým jasem.");
        return false;
    }
    const auto current = readKeyboardSnapshot();
    if (!current.ok || current.mode != 0x14 || current.brightness == 0 ||
        current.profile != loadedSnapshot_.profile ||
        current.customBank != loadedSnapshot_.customBank ||
        current.devicePath != loadedSnapshot_.devicePath || current.mapSize != 126) {
        error = QStringLiteral("Změnil se profil, banka, jas nebo zařízení. Klikni Načíst stav.");
        return false;
    }
    const auto bank = readKeyboardColorBank(current);
    if (!bank.ok || !sameBank(bank.rgbSlots, savedColors_)) {
        error = QStringLiteral("Uložená RGB banka se změnila. Nejdřív znovu načti stav.");
        return false;
    }
    error.clear();
    return true;
}

std::vector<RgbSlot> MainWindow::rgbProbeFrame(bool highlighted) const
{
    auto frame = savedColors_;
    if (highlighted && probingSlot_ >= 0 && probingSlot_ < static_cast<int>(frame.size())) {
        const auto &saved = frame[probingSlot_];
        // Contrasting marker, not a persistent edit to the saved bank.
        if (saved.r == 255 && saved.g == 0 && saved.b == 255) {
            frame[probingSlot_] = {0, 255, 0};
        } else {
            frame[probingSlot_] = {255, 0, 255};
        }
    }
    return frame;
}

void MainWindow::startRgbProbe()
{
    if (mappingPhase_ != MappingPhase::Idle || preview_) return;
    QString warning;
    if (!preflightRgbProbe(warning)) {
        QMessageBox::warning(this, QStringLiteral("RGB mapování"), warning);
        return;
    }
    probingSlot_ = probeSlotInput_->value();
    auto controller = std::make_unique<TransientRgbPreview>();
    std::string error;
    if (!controller->start(loadedSnapshot_.devicePath, rgbProbeFrame(true), error)) {
        probeStatus_->setText(QString::fromStdString(error));
        probingSlot_ = -1;
        return;
    }
    preview_ = std::move(controller);
    mappingPhase_ = MappingPhase::ProbeRgb;
    blinkPhase_ = true;
    previewKeepaliveTimer_->start();
    probeBlinkTimer_->start();
    const QString assigned = keyMapping_.keyForSlot(probingSlot_);
    mapView_->blinkKey(assigned, !assigned.isEmpty());
    probeStatus_->setText(QStringLiteral(
        "RGB slot %1 bliká RŮŽOVĚ na fyzické klávesnici. Stiskni "
        "příslušnou fyzickou klávesu (pokud už byla naučená), případně na "
        "ni klikni v modelu. PrtSc přiřazuj výhradně kliknutím, "
        "nikoli fyzickým stiskem. Slot bez fyzické LED přeskoč.").arg(probingSlot_));
    updateRgbControls();
    updateMappingControls();
    setFocus(Qt::OtherFocusReason);
    activateWindow();
}

bool MainWindow::stopRgbProbe(const QString &message)
{
    if (mappingPhase_ != MappingPhase::ProbeRgb) return true;
    probeBlinkTimer_->stop();
    previewKeepaliveTimer_->stop();
    mapView_->blinkKey({}, false);
    std::string error;
    bool restored = true;
    if (preview_) restored = preview_->stop(error);
    preview_.reset();
    mappingPhase_ = MappingPhase::Idle;
    probingSlot_ = -1;
    if (!restored) {
        probeStatus_->setText(QStringLiteral("POZOR: obnovení podsvícení 0x13 nepotvrzeno: %1")
                                  .arg(QString::fromStdString(error)));
        QMessageBox::warning(this, QStringLiteral("RGB mapování"), probeStatus_->text());
    } else if (!message.isEmpty()) {
        probeStatus_->setText(message);
    } else {
        probeStatus_->setText(QStringLiteral("RGB test ukončen, původní podsvícení obnoveno."));
    }
    updateRgbControls();
    updateMappingControls();
    return restored;
}

int MainWindow::nextUnassignedRgbSlot(int after) const
{
    for (int i = after + 1; i < 126; ++i) {
        if (keyMapping_.keyForSlot(i).isEmpty() && !keyMapping_.isSkippedRgb(i)) return i;
    }
    return -1;
}

void MainWindow::nextRgbProbe(bool skipped)
{
    if (mappingPhase_ != MappingPhase::ProbeRgb) return;
    const int previous = probingSlot_;
    if (skipped) {
        const KeyboardMapping before = keyMapping_;
        QString error;
        if (!keyMapping_.markSkippedRgb(previous, error)) {
            probeStatus_->setText(error);
            return;
        }
        probeUndo_.push_back({previous, before});
        saveMapping();
    }
    if (!stopRgbProbe()) return; // never start another test after a failed 0x13
    const int next = nextUnassignedRgbSlot(previous);
    if (next < 0) {
        probeStatus_->setText(QStringLiteral("Konec mapování RGB slotů. JSON je uložený."));
        return;
    }
    probeSlotInput_->setValue(next);
    // Allow the previous END_DYNAMIC_COLORS 0x13 to settle first.
    QTimer::singleShot(250, this, [this, next] {
        if (isVisible() && mappingPhase_ == MappingPhase::Idle &&
            probeSlotInput_->value() == next) startRgbProbe();
    });
}

void MainWindow::assignCurrentSlot(const QString &keyId)
{
    if (mappingPhase_ != MappingPhase::ProbeRgb) return;
    if (!knownKeyIds_.contains(keyId)) return;
    const KeyboardMapping before = keyMapping_;
    QString error;
    if (!keyMapping_.assignRgb(keyId, probingSlot_, error)) {
        probeStatus_->setText(error);
        return;
    }
    const int assigned = probingSlot_;
    probeUndo_.push_back({assigned, before});
    saveMapping();
    nextRgbProbe(false);
    // After auto-advance status belongs to the new slot; report is in JSON.
    mappingStatus_->setText(QStringLiteral("Potvrzeno: %1 → RGB slot %2. Uloženo do JSON.")
                                .arg(keyId).arg(assigned));
}

void MainWindow::undoRgbProbe()
{
    if (probeUndo_.empty() || mappingPhase_ == MappingPhase::LearnKeys ||
        (mappingPhase_ == MappingPhase::Idle && preview_)) return;
    const auto step = probeUndo_.back();
    probeUndo_.pop_back();
    const bool restored = mappingPhase_ != MappingPhase::ProbeRgb || stopRgbProbe();
    keyMapping_ = step.before;
    saveMapping();
    probeSlotInput_->setValue(step.position);
    probeStatus_->setText(QStringLiteral(
        "Předchozí přiřazení vráceno a uloženo. Opakuji test RGB slotu %1.")
        .arg(step.position));
    updateMappingControls();
    if (!restored) return;
    const int position = step.position;
    QTimer::singleShot(300, this, [this, position] {
        if (isVisible() && mappingPhase_ == MappingPhase::Idle && !preview_ &&
            probeSlotInput_->value() == position) startRgbProbe();
    });
}
