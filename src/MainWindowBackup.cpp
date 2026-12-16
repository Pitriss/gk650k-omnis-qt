#include "MainWindow.h"

#include <QCheckBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QStringList>
#include <QVBoxLayout>

#include <memory>

namespace {
constexpr int kExport = 1;
constexpr int kVerify = 2;
constexpr int kDryRun = 3;
constexpr int kApply = 4;
const QString kExporter = QStringLiteral("gk650-ev2-full-export-readonly-v1.sh");
const QString kImporter = QStringLiteral("gk650-ev2-rgb-multibank-import-guarded-v2.sh");

QString stateRoot()
{
    const QString env = qEnvironmentVariable("XDG_STATE_HOME");
    return env.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/state") : env;
}

QString backupFolder()
{
    return QDir(stateRoot()).filePath(QStringLiteral("gk650k-omnis-qt/backups"));
}
}

void MainWindow::setupBackupTab(QTabWidget *tabs)
{
    auto *scroll = new QScrollArea(tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *page = new QWidget(scroll);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(12, 14, 12, 14);
    layout->setSpacing(10);

    auto *intro = new QLabel(QStringLiteral(
        "Úplný export uloží čitelných 4 484 bajtů: 3 hardwarové profily (193 B), "
        "10 RGB bank (3 780 B), tabulku přiřazení (378 B), fyzické pozice (126 B) "
        "a identifikaci (7 B). Export nic nezapisuje do klávesnice. "
        "Makra ani firmware nejsou součástí exportu."), page);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *fileGroup = new QGroupBox(QStringLiteral("Úplný export / soubor zálohy"), page);
    auto *fileLayout = new QVBoxLayout(fileGroup);
    auto *fileRow = new QHBoxLayout;
    backupFile_ = new QLineEdit(fileGroup);
    backupFile_->setReadOnly(true);
    backupFile_->setPlaceholderText(QStringLiteral("Zatím nebyla vybrána žádná záloha"));
    fileRow->addWidget(backupFile_, 1);
    backupChooseButton_ = new QPushButton(QStringLiteral("Vybrat JSON…"), fileGroup);
    fileRow->addWidget(backupChooseButton_);
    fileLayout->addLayout(fileRow);
    auto *fileButtons = new QHBoxLayout;
    backupExportButton_ = new QPushButton(QStringLiteral("Exportovat celou konfiguraci…"), fileGroup);
    backupVerifyButton_ = new QPushButton(QStringLiteral("Ověřit JSON"), fileGroup);
    fileButtons->addWidget(backupExportButton_);
    fileButtons->addWidget(backupVerifyButton_);
    fileButtons->addStretch();
    fileLayout->addLayout(fileButtons);
    layout->addWidget(fileGroup);

    auto *restoreGroup = new QGroupBox(QStringLiteral("Obnova ze zálohy: pouze RGB banky"), page);
    auto *restoreLayout = new QVBoxLayout(restoreGroup);
    auto *note = new QLabel(QStringLiteral(
        "Vyber banky 0–9, které dovolíš obnovit. Zapisují se jen banky odlišné "
        "od zálohy; žádné profily, přiřazení kláves ani firmware. "
        "Ostatní oblasti musí přesně odpovídat záloze. Pro zápis je nutný "
        "úspěšný dry-run; aplikace poté znovu ověřuje aktuální stav. "
        "Před zápisem se vytvoří trvalá záloha a při chybě se zkusí obnova. "
        "Zápis více bank není atomický."), restoreGroup);
    note->setWordWrap(true);
    restoreLayout->addWidget(note);
    auto *grid = new QGridLayout;
    for (int bank = 0; bank < 10; ++bank) {
        backupBankChecks_[static_cast<std::size_t>(bank)] =
            new QCheckBox(QStringLiteral("Banka %1").arg(bank), restoreGroup);
        // Set the default before connecting toggled: during construction the
        // dry-run/apply buttons do not exist yet. Emitting the signal here would
        // call updateBackupControls() on null pointers and crash at startup.
        if (bank == 9) backupBankChecks_[9]->setChecked(true);
        grid->addWidget(backupBankChecks_[static_cast<std::size_t>(bank)], bank / 5, bank % 5);
        connect(backupBankChecks_[static_cast<std::size_t>(bank)], &QCheckBox::toggled,
                this, [this] { invalidateBackupPlan(); });
    }
    restoreLayout->addLayout(grid);
    auto *actions = new QHBoxLayout;
    backupDryRunButton_ = new QPushButton(QStringLiteral("Zkontrolovat rozdíly (dry-run)"), restoreGroup);
    backupApplyButton_ = new QPushButton(QStringLiteral("Obnovit vybrané RGB banky"), restoreGroup);
    backupApplyButton_->setEnabled(false);
    actions->addWidget(backupDryRunButton_);
    actions->addWidget(backupApplyButton_);
    actions->addStretch();
    restoreLayout->addLayout(actions);
    layout->addWidget(restoreGroup);

    backupStatus_ = new QLabel(QStringLiteral("Připraveno. Nejdřív exportuj nebo vyber ověřený JSON."), page);
    backupStatus_->setWordWrap(true);
    backupStatus_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(backupStatus_);
    backupLog_ = new QPlainTextEdit(page);
    backupLog_->setReadOnly(true);
    backupLog_->setPlaceholderText(QStringLiteral("Zde bude průběh exportu, kontroly a obnovy."));
    backupLog_->setMinimumHeight(160);
    backupLog_->setMaximumBlockCount(700);
    layout->addWidget(backupLog_, 1);
    scroll->setWidget(page);
    backupTabIndex_ = tabs->addTab(scroll, QStringLiteral("Zálohy"));

    connect(backupChooseButton_, &QPushButton::clicked, this, [this] { chooseBackupFile(); });
    connect(backupExportButton_, &QPushButton::clicked, this, [this] { exportFullBackup(); });
    connect(backupVerifyButton_, &QPushButton::clicked, this, [this] { verifyFullBackup(); });
    connect(backupDryRunButton_, &QPushButton::clicked, this, [this] { dryRunRgbRestore(); });
    connect(backupApplyButton_, &QPushButton::clicked, this, [this] { applyRgbRestore(); });
    connect(backupFile_, &QLineEdit::textChanged, this, [this] { invalidateBackupPlan(); });
    updateBackupControls();
}

void MainWindow::invalidateBackupPlan()
{
    backupPlanReady_ = false;
    backupPlanFingerprint_.clear();
    backupPlanBanks_.clear();
    backupPlanFile_.clear();
    updateBackupControls();
}

QString MainWindow::selectedBackupBanks() const
{
    QStringList values;
    for (int i = 0; i < 10; ++i) {
        if (backupBankChecks_[static_cast<std::size_t>(i)]->isChecked()) {
            values.append(QString::number(i));
        }
    }
    return values.join(QLatin1Char(','));
}

QByteArray MainWindow::currentBackupFingerprint() const
{
    if (!backupFile_) return {};
    const QFileInfo info(backupFile_->text());
    // Full export is around 12 KiB; refuse huge/unreadable/special inputs.
    if (!info.isFile() || !info.isReadable() || info.size() <= 0 || info.size() > 1024 * 1024) return {};
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

void MainWindow::updateBackupControls()
{
    // Initialization may emit Qt signals before every control is constructed.
    // Never dereference a not-yet-created button during setupBackupTab().
    if (!backupFile_ || !backupChooseButton_ || !backupExportButton_ ||
        !backupVerifyButton_ || !backupDryRunButton_ || !backupApplyButton_) return;
    const bool running = backupProcess_ != nullptr;
    const bool hasFile = !currentBackupFingerprint().isEmpty();
    const bool hasBanks = !selectedBackupBanks().isEmpty();
    const bool editorAvailable = !preview_ && mappingPhase_ == MappingPhase::Idle &&
                                 !refreshInProgress_;
    const bool validContext = loadedSnapshot_.ok;
    const bool canWrite = editorAvailable && !colorsDiffer() && validContext;
    backupChooseButton_->setEnabled(!running);
    backupExportButton_->setEnabled(!running && editorAvailable && validContext);
    backupVerifyButton_->setEnabled(!running && hasFile);
    backupDryRunButton_->setEnabled(!running && hasFile && hasBanks && canWrite);
    const bool matchingPlan = backupPlanReady_ &&
        backupPlanFile_ == backupFile_->text() &&
        backupPlanBanks_ == selectedBackupBanks() &&
        backupPlanFingerprint_ == currentBackupFingerprint();
    backupApplyButton_->setEnabled(!running && hasFile && hasBanks && canWrite && matchingPlan);
    for (QCheckBox *check : backupBankChecks_) check->setEnabled(!running);
    if (tabs_ && backupTabIndex_ >= 0) {
        for (int i = 0; i < tabs_->count(); ++i) {
            if (i != backupTabIndex_) tabs_->setTabEnabled(i, !running);
        }
    }
    if (refreshButton_) refreshButton_->setEnabled(!running && !refreshInProgress_);
}

bool MainWindow::prepareBackupTools(QString &error)
{
    if (backupToolsDir_ && backupToolsDir_->isValid()) return true;
    auto directory = std::make_unique<QTemporaryDir>(
        QDir::tempPath() + QStringLiteral("/gk650k-backup-tools-XXXXXX"));
    if (!directory->isValid()) {
        error = QStringLiteral("Nepodařilo se vytvořit dočasnou složku pro ověřené nástroje.");
        return false;
    }
    for (const QString &name : {kExporter, kImporter}) {
        QFile source(QStringLiteral(":/gk650/backup/") + name);
        if (!source.open(QIODevice::ReadOnly)) {
            error = QStringLiteral("V aplikaci chybí zabalený nástroj %1.").arg(name);
            return false;
        }
        QSaveFile output(QDir(directory->path()).filePath(name));
        const QByteArray contents = source.readAll();
        if (contents.isEmpty() || !output.open(QIODevice::WriteOnly) ||
            output.write(contents) != contents.size() || !output.commit()) {
            error = QStringLiteral("Nelze připravit zabalený nástroj %1.").arg(name);
            return false;
        }
    }
    backupToolsDir_ = std::move(directory);
    return true;
}

void MainWindow::chooseBackupFile()
{
    const QString initial = backupFile_->text().isEmpty()
        ? QDir::homePath() : backupFile_->text();
    const QString chosen = QFileDialog::getOpenFileName(this, QStringLiteral("Vybrat úplný export GK650K"),
        initial, QStringLiteral("Úplný export GK650K (*.json)"));
    if (!chosen.isEmpty()) backupFile_->setText(QFileInfo(chosen).absoluteFilePath());
}

void MainWindow::exportFullBackup()
{
    if (backupProcess_ || !loadedSnapshot_.ok || preview_ ||
        mappingPhase_ != MappingPhase::Idle) return;
    const QString date = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddThhmmssZ"));
    const QString initial = QDir(QDir::homePath()).filePath(
        QStringLiteral("gk650-full-export-%1.json").arg(date));
    const QString chosen = QFileDialog::getSaveFileName(this,
        QStringLiteral("Uložit úplný export GK650K"), initial,
        QStringLiteral("Úplný export GK650K (*.json)"));
    if (chosen.isEmpty()) return;
    const QString path = QFileInfo(chosen).absoluteFilePath();
    if (QFileInfo::exists(path)) {
        backupStatus_->setText(QStringLiteral("Soubor již existuje. Export nikdy nepřepisuje existující zálohu."));
        return;
    }
    backupExportTarget_ = path;
    invalidateBackupPlan();
    runBackupTool(kExporter, {QStringLiteral("--capture"), QStringLiteral("--output"), path},
                  QStringLiteral("Čtu všechny ověřené oblasti (dva průchody)…"), kExport);
}

void MainWindow::verifyFullBackup()
{
    if (backupProcess_ || currentBackupFingerprint().isEmpty()) return;
    runBackupTool(kExporter, {QStringLiteral("--verify"), backupFile_->text()},
                  QStringLiteral("Ověřuji strukturu a SHA-256 zálohy…"), kVerify);
}

void MainWindow::dryRunRgbRestore()
{
    if (backupProcess_ || currentBackupFingerprint().isEmpty() ||
        selectedBackupBanks().isEmpty() || colorsDiffer()) return;
    invalidateBackupPlan();
    backupPlanFile_ = backupFile_->text();
    backupPlanBanks_ = selectedBackupBanks();
    backupPlanFingerprint_ = currentBackupFingerprint();
    runBackupTool(kImporter,
        {QStringLiteral("--dry-run"), QStringLiteral("--banks"), backupPlanBanks_,
         QStringLiteral("--baseline"), backupPlanFile_,
         QStringLiteral("--exporter"), QDir(backupToolsDir_ ? backupToolsDir_->path() : QString())
                                        .filePath(kExporter)},
        QStringLiteral("Čtu klávesnici a porovnávám zvolené RGB banky…"), kDryRun);
}

void MainWindow::applyRgbRestore()
{
    if (backupProcess_ || !backupPlanReady_ || colorsDiffer() ||
        backupPlanFile_ != backupFile_->text() ||
        backupPlanBanks_ != selectedBackupBanks() ||
        backupPlanFingerprint_.isEmpty() ||
        backupPlanFingerprint_ != currentBackupFingerprint()) {
        invalidateBackupPlan();
        return;
    }
    const QString baseline = backupPlanFile_;
    const QString banks = backupPlanBanks_;
    invalidateBackupPlan();
    runBackupTool(kImporter,
        {QStringLiteral("--apply"), QStringLiteral("--banks"), banks,
         QStringLiteral("--baseline"), baseline,
         QStringLiteral("--exporter"), QDir(backupToolsDir_ ? backupToolsDir_->path() : QString())
                                        .filePath(kExporter)},
        QStringLiteral("Obnovuji změněné RGB banky, nepřerušuj proces ani neodpojuj USB…"), kApply);
}

void MainWindow::runBackupTool(const QString &toolName, const QStringList &arguments,
                                const QString &action, int operation)
{
    if (backupProcess_ || preview_ || mappingPhase_ != MappingPhase::Idle ||
        refreshInProgress_) return;
    QString error;
    if (!prepareBackupTools(error)) {
        backupStatus_->setText(error);
        invalidateBackupPlan();
        return;
    }
    if (operation == kApply && !QDir().mkpath(backupFolder())) {
        backupStatus_->setText(QStringLiteral("Nelze vytvořit trvalý adresář záloh %1.").arg(backupFolder()));
        return;
    }
    // Every helper is embedded in the binary: no assumptions about the current directory
    // or the install prefix. The importer stores its durable recovery backup here.
    const QString scriptPath = QDir(backupToolsDir_->path()).filePath(toolName);
    QStringList effective = arguments;
    for (int i = 0; i + 1 < effective.size(); ++i) {
        if (effective[i] == QStringLiteral("--exporter")) {
            effective[i + 1] = QDir(backupToolsDir_->path()).filePath(kExporter);
            ++i;
        }
    }
    if (!QDir().mkpath(backupFolder())) {
        backupStatus_->setText(QStringLiteral("Nelze připravit adresář záloh: %1").arg(backupFolder()));
        return;
    }
    auto *process = new QProcess(this);
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->setWorkingDirectory(backupFolder());
    backupProcess_ = process;
    backupOperation_ = operation;
    backupProcessOutput_.clear();
    backupLog_->clear();
    backupStatus_->setText(action);
    updateBackupControls();
    const auto drain = [this, process] {
        const QByteArray data = process->readAllStandardOutput();
        // Python prints line-by-line; keep the text log as an audit trail.
        backupProcessOutput_ += QString::fromUtf8(data);
        auto cursor = backupLog_->textCursor();
        cursor.movePosition(QTextCursor::End);
        cursor.insertText(QString::fromUtf8(data));
        backupLog_->setTextCursor(cursor);
        backupLog_->ensureCursorVisible();
    };
    connect(process, &QProcess::readyReadStandardOutput, this, drain);
    connect(process, &QProcess::finished, this,
        [this, drain](int exitCode, QProcess::ExitStatus status) {
            drain();
            finishBackupTool(exitCode, status == QProcess::NormalExit);
        });
    QStringList commandArguments{scriptPath};
    commandArguments.append(effective);
    process->start(QStringLiteral("/bin/bash"), commandArguments);
    if (!process->waitForStarted(2000)) {
        backupStatus_->setText(QStringLiteral("Nepodařilo se spustit nástroj: %1").arg(process->errorString()));
        disconnect(process, nullptr, this, nullptr);
        process->deleteLater();
        backupProcess_ = nullptr;
        backupOperation_ = 0;
        invalidateBackupPlan();
    }
}

void MainWindow::finishBackupTool(int exitCode, bool normalExit)
{
    const int operation = backupOperation_;
    const bool ok = normalExit && exitCode == 0;
    const QString output = backupProcessOutput_;
    backupProcess_->deleteLater();
    backupProcess_ = nullptr;
    backupOperation_ = 0;
    if (!ok) {
        invalidateBackupPlan();
        backupStatus_->setText(QStringLiteral(
            "Operace skončila chybou (kód %1). Zkontroluj výstup níže a případnou zálohu "
            "BACKUP_RETAINED / MANUAL_RECOVERY_BACKUP. Stav klávesnice nepovažuj za obnovený.")
            .arg(exitCode));
    } else if (operation == kExport) {
        if (QFileInfo::exists(backupExportTarget_) && output.contains(QStringLiteral("FINISHED: READ_ONLY"))) {
            backupFile_->setText(backupExportTarget_);
            backupStatus_->setText(QStringLiteral("Export dokončen: %1. Pouze čtení, bez zápisu do klávesnice.")
                .arg(backupExportTarget_));
        } else {
            backupStatus_->setText(QStringLiteral("Export nemá potvrzený výsledek. Zkontroluj log."));
        }
    } else if (operation == kVerify) {
        backupStatus_->setText(output.contains(QStringLiteral("VERIFIED: payload_sha256="))
            ? QStringLiteral("Ověřen formát JSON a součty SHA-256.")
            : QStringLiteral("Ověření skončilo bez očekávaného potvrzení; zkontroluj log."));
    } else if (operation == kDryRun) {
        backupPlanReady_ = output.contains(QStringLiteral("RESTORE_PLAN:")) &&
                           output.contains(QStringLiteral("OTHER_REGIONS: IDENTICAL")) &&
                           backupPlanFingerprint_ == currentBackupFingerprint() &&
                           backupPlanFile_ == backupFile_->text() &&
                           backupPlanBanks_ == selectedBackupBanks();
        backupStatus_->setText(backupPlanReady_
            ? QStringLiteral("Dry-run prošel. Obnova je připravená pro označené RGB banky.")
            : output.contains(QStringLiteral("RESTORE: NO_OP"))
                ? QStringLiteral("Všechny vybrané banky už odpovídají záloze; není co zapisovat.")
                : QStringLiteral("Dry-run skončil bez bezpečného plánu obnovy; žádný zápis není povolen."));
    } else if (operation == kApply) {
        if (output.contains(QStringLiteral("RESTORED: selected RGB banks match baseline"))) {
            backupStatus_->setText(QStringLiteral("RGB banky byly obnoveny a celý exportovaný stav ověřen."));
        } else if (output.contains(QStringLiteral("RESTORE: NO_OP"))) {
            backupStatus_->setText(QStringLiteral("RGB banky už odpovídají záloze; nebyl proveden zápis."));
        } else {
            backupStatus_->setText(QStringLiteral("Import skončil bez potvrzení obnovy. Zkontroluj log."));
        }
    }
    updateBackupControls();
    if (operation == kApply && ok) refresh(true);
}
