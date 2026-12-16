#include "MainWindow.h"
#include "SideLedModes.h"
#include "AnsiKeyboardView.h"
#include "KeyboardReader.h"
#include "TransientRgbPreview.h"
#include "TrayPolicy.h"

#include <QAction>
#include <QApplication>
#include <QBrush>
#include <QCheckBox>
#include <QComboBox>
#include <QCloseEvent>
#include <QColor>
#include <QColorDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QKeyEvent>
#include <QScrollArea>
#include <QSpinBox>
#include <QStandardPaths>
#include <QEvent>
#include <QFont>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QSlider>
#include <QSignalBlocker>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <string>
#include <utility>

namespace {

QString modeName(int mode)
{
    switch (mode) {
    case 0x01: return QStringLiteral("Color Wave (short)");
    case 0x02: return QStringLiteral("Color Wave (long)");
    case 0x03: return QStringLiteral("Color Wheel");
    case 0x04: return QStringLiteral("Spectrum Cycle");
    case 0x05: return QStringLiteral("Breathing");
    case 0x06: return QStringLiteral("Static");
    case 0x07: return QStringLiteral("Reactive");
    case 0x08: return QStringLiteral("Reactive Ripple");
    case 0x09: return QStringLiteral("Reactive Line");
    case 0x0A: return QStringLiteral("Starlight (fast)");
    case 0x0B: return QStringLiteral("Blooming");
    case 0x0C: return QStringLiteral("Rainbow Wave (vertical)");
    case 0x0D: return QStringLiteral("Hurricane");
    case 0x0E: return QStringLiteral("Accumulate");
    case 0x0F: return QStringLiteral("Starlight (slow)");
    case 0x10: return QStringLiteral("Visor");
    case 0x11: return QStringLiteral("Surmount");
    case 0x12: return QStringLiteral("Rainbow Wave (circle)");
    case 0x14: return QStringLiteral("Custom");
    default: return QStringLiteral("Neznámý režim");
    }
}

QString valueOrDash(int value)
{
    return value < 0 ? QStringLiteral("–") : QString::number(value);
}

QString rgbString(const RgbSlot &slot)
{
    return QStringLiteral("#%1%2%3")
        .arg(static_cast<int>(slot.r), 2, 16, QLatin1Char('0'))
        .arg(static_cast<int>(slot.g), 2, 16, QLatin1Char('0'))
        .arg(static_cast<int>(slot.b), 2, 16, QLatin1Char('0')).toUpper();
}

QColor rgbColor(const RgbSlot &slot)
{
    return QColor(slot.r, slot.g, slot.b);
}

bool sameColors(const std::vector<RgbSlot> &a, const std::vector<RgbSlot> &b)
{
    if (a.size() != b.size()) return false;
    return std::equal(a.begin(), a.end(), b.begin(),
        [](const RgbSlot &left, const RgbSlot &right) {
            return left.r == right.r && left.g == right.g && left.b == right.b;
        });
}

} // namespace

MainWindow::MainWindow(QWidget *parent) : QWidget(parent)
{
    setWindowTitle(QStringLiteral("SPC Gear GK650K Omnis RGB"));
    setMinimumSize(740, 600);
    resize(1070, 750);

    QSettings settings;
    lastVisibleGeometry_ = settings.value(QStringLiteral("window/geometry")).toByteArray();
    if (!lastVisibleGeometry_.isEmpty()) restoreGeometry(lastVisibleGeometry_);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(9);

    auto *heading = new QLabel(QStringLiteral("SPC Gear GK650K Omnis RGB"), this);
    QFont headingFont = heading->font();
    if (headingFont.pointSizeF() > 0) headingFont.setPointSizeF(headingFont.pointSizeF() * 1.2);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    root->addWidget(heading);

    auto *statusRow = new QHBoxLayout;
    status_ = new QLabel(QStringLiteral("Kontroluji připojení klávesnice…"), this);
    status_->setWordWrap(true);
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusRow->addWidget(status_, 1);
    refreshButton_ = new QPushButton(QStringLiteral("Načíst stav"), this);
    statusRow->addWidget(refreshButton_);
    root->addLayout(statusRow);

    auto *tabs = new QTabWidget(this);
    tabs_ = tabs;
    root->addWidget(tabs, 1);

    auto *overview = new QWidget(tabs);
    auto *overviewLayout = new QVBoxLayout(overview);
    overviewLayout->setContentsMargins(12, 14, 12, 14);
    auto *group = new QGroupBox(QStringLiteral("Aktuální konfigurace"), overview);
    auto *table = new QGridLayout(group);
    table->setHorizontalSpacing(20);
    int row = 0;
    const auto addField = [&](const QString &caption, QLabel *&field) {
        table->addWidget(new QLabel(caption, group), row, 0);
        field = new QLabel(QStringLiteral("–"), group);
        field->setTextInteractionFlags(Qt::TextSelectableByMouse);
        field->setWordWrap(true);
        table->addWidget(field, row++, 1);
    };
    addField(QStringLiteral("HID zařízení:"), path_);
    addField(QStringLiteral("Kapacita:"), capabilities_);
    addField(QStringLiteral("Aktivní profil:"), profile_);
    addField(QStringLiteral("Režim podsvícení:"), mode_);
    addField(QStringLiteral("Jas:"), brightness_);
    addField(QStringLiteral("Rychlost:"), speed_);
    addField(QStringLiteral("Směr:"), direction_);
    addField(QStringLiteral("Původní barvy:"), random_);
    addField(QStringLiteral("Barva režimu:"), color_);
    addField(QStringLiteral("Vlastní RGB banka:"), bank_);
    table->setColumnStretch(1, 1);
    overviewLayout->addWidget(group);
    auto *brightnessGroup = new QGroupBox(QStringLiteral("Jas aktivního profilu"), overview);
    auto *brightnessLayout = new QVBoxLayout(brightnessGroup);
    auto *brightnessRow = new QHBoxLayout;
    brightnessRow->addWidget(new QLabel(QStringLiteral("Jas 0–10:"), brightnessGroup));
    brightnessSlider_ = new QSlider(Qt::Horizontal, brightnessGroup);
    brightnessSlider_->setRange(0, 10);
    brightnessRow->addWidget(brightnessSlider_, 1);
    brightnessInput_ = new QSpinBox(brightnessGroup);
    brightnessInput_->setRange(0, 10);
    brightnessInput_->setSuffix(QStringLiteral(" / 10"));
    brightnessRow->addWidget(brightnessInput_);
    brightnessApplyButton_ = new QPushButton(QStringLiteral("Nastavit jas"), brightnessGroup);
    brightnessRow->addWidget(brightnessApplyButton_);
    brightnessLayout->addLayout(brightnessRow);
    brightnessActionStatus_ = new QLabel(QStringLiteral(
        "0 = vypnuto. Změna jasu se uloží do aktivního profilu až po potvrzení tlačítkem."),
        brightnessGroup);
    brightnessActionStatus_->setWordWrap(true);
    brightnessLayout->addWidget(brightnessActionStatus_);
    auto *brightnessExperimentalNote = new QLabel(QStringLiteral(
        "Hodnoty 5–10 jsou experimentální (OpenRGB uvádí rozsah 0–4). "
        "Zkoušej je postupně. Zápis proběhne pouze tlačítkem Nastavit jas."),
        brightnessGroup);
    brightnessExperimentalNote->setWordWrap(true);
    brightnessLayout->addWidget(brightnessExperimentalNote);
    overviewLayout->addWidget(brightnessGroup);
    auto *overviewHelp = new QLabel(QStringLiteral(
        "Nastavení čteme z klávesnice. Náhled barev v RGB editoru je dočasný a nic "
        "neukládá. Pro zhasnutí při uspání monitoru slouží gk650k-omnis-dim off|on."), overview);
    overviewHelp->setWordWrap(true);
    overviewLayout->addWidget(overviewHelp);
    overviewLayout->addStretch();
    tabs->addTab(overview, QStringLiteral("Přehled"));

    auto *rgbScroll = new QScrollArea(tabs);
    rgbScroll->setWidgetResizable(true);
    rgbScroll->setFrameShape(QFrame::NoFrame);
    auto *rgb = new QWidget(rgbScroll);
    auto *rgbLayout = new QVBoxLayout(rgb);
    rgbLayout->setContentsMargins(10, 10, 10, 10);
    rgbLayout->setSpacing(7);
    rgbStatus_ = new QLabel(QStringLiteral("RGB data zatím nebyla načtena."), rgb);
    rgbStatus_->setWordWrap(true);
    rgbLayout->addWidget(rgbStatus_);

    auto *bankGroup = new QGroupBox(QStringLiteral("Uložené RGB banky (0–9)"), rgb);
    auto *bankLayout = new QVBoxLayout(bankGroup);
    auto *bankSelectRow = new QHBoxLayout;
    bankSelectRow->addWidget(new QLabel(QStringLiteral("Editovat banku:"), bankGroup));
    bankSelector_ = new QComboBox(bankGroup);
    for (int i = 0; i < 10; ++i) {
        bankSelector_->addItem(QStringLiteral("Banka %1").arg(i), i);
    }
    bankSelectRow->addWidget(bankSelector_, 1);
    bankReloadButton_ = new QPushButton(QStringLiteral("Načíst z klávesnice"), bankGroup);
    bankActivateButton_ = new QPushButton(QStringLiteral("Aktivovat na klávesnici"), bankGroup);
    bankSelectRow->addWidget(bankReloadButton_);
    bankSelectRow->addWidget(bankActivateButton_);
    bankLayout->addLayout(bankSelectRow);
    auto *bankFileRow = new QHBoxLayout;
    bankExportButton_ = new QPushButton(QStringLiteral("Export banky…"), bankGroup);
    bankImportButton_ = new QPushButton(QStringLiteral("Import JSON…"), bankGroup);
    bankSaveButton_ = new QPushButton(QStringLiteral("Uložit barvy do banky"), bankGroup);
    bankFileRow->addWidget(bankExportButton_);
    bankFileRow->addWidget(bankImportButton_);
    bankFileRow->addStretch();
    bankFileRow->addWidget(bankSaveButton_);
    bankLayout->addLayout(bankFileRow);
    rgbLayout->addWidget(bankGroup);

    auto *ansiGroup = new QGroupBox(QStringLiteral("Fyzická klávesnice · ANSI"), rgb);
    auto *ansiLayout = new QVBoxLayout(ansiGroup);
    ansiLayout->setContentsMargins(8, 8, 8, 8);
    auto *ansiNote = new QLabel(QStringLiteral(
        "Dlouhý levý Shift, Backspace, vodorovný Enter a klávesa Spectra. "
        "Kliknutím na namapovanou klávesu vybereš její RGB slot. "
        "Nové přiřazení se učí v záložce Mapování."), ansiGroup);
    ansiNote->setWordWrap(true);
    ansiLayout->addWidget(ansiNote);
    ansiView_ = new AnsiKeyboardView(ansiGroup);
    ansiLayout->addWidget(ansiView_);
    rgbLayout->addWidget(ansiGroup);

    rgbTable_ = new QTableWidget(7, 18, rgb);
    rgbTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    rgbTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    rgbTable_->setSelectionBehavior(QAbstractItemView::SelectItems);
    rgbTable_->horizontalHeader()->hide();
    rgbTable_->verticalHeader()->hide();
    rgbTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    rgbTable_->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    rgbTable_->setMinimumHeight(170);
    rgbTable_->setShowGrid(true);
    rgbLayout->addWidget(rgbTable_, 1);

    rgbSelection_ = new QLabel(QStringLiteral("Vyber interní RGB slot 0–125."), rgb);
    rgbSelection_->setWordWrap(true);
    rgbLayout->addWidget(rgbSelection_);
    auto *editorRow = new QHBoxLayout;
    editColorButton_ = new QPushButton(QStringLiteral("Změnit barvu…"), rgb);
    revertColorButton_ = new QPushButton(QStringLiteral("Vrátit pozici"), rgb);
    revertAllButton_ = new QPushButton(QStringLiteral("Zahodit úpravy"), rgb);
    previewButton_ = new QPushButton(QStringLiteral("Náhled 4 s"), rgb);
    stopPreviewButton_ = new QPushButton(QStringLiteral("Ukončit náhled"), rgb);
    editorRow->addWidget(editColorButton_);
    editorRow->addWidget(revertColorButton_);
    editorRow->addWidget(revertAllButton_);
    editorRow->addStretch(1);
    editorRow->addWidget(previewButton_);
    editorRow->addWidget(stopPreviewButton_);
    rgbLayout->addLayout(editorRow);
    rgbEditStatus_ = new QLabel(QStringLiteral("Změny existují pouze v editoru, dokud nespustíš náhled."), rgb);
    rgbEditStatus_->setWordWrap(true);
    rgbLayout->addWidget(rgbEditStatus_);
    rgbScroll->setWidget(rgb);
    tabs->addTab(rgbScroll, QStringLiteral("RGB editor"));
    setupEffectsTab(tabs);
    setupBackupTab(tabs);
    connect(tabs, &QTabWidget::currentChanged, this, [this](int) { updateBackupControls(); });

    // Mapping wizard: full ANSI model, real keypress capture and physical
    // RGB-slot identification are deliberately two separate steps.
    auto *mappingScroll = new QScrollArea(tabs);
    mappingScroll->setWidgetResizable(true);
    mappingScroll->setFrameShape(QFrame::NoFrame);
    auto *mappingPage = new QWidget(mappingScroll);
    auto *mappingLayout = new QVBoxLayout(mappingPage);
    mappingLayout->setContentsMargins(12, 12, 12, 12);
    mappingLayout->setSpacing(9);
    auto *mappingIntro = new QLabel(QStringLiteral(
        "GK650K Omnis ANSI: dlouhý levý Shift a Backspace, nízký Enter, "
        "pravý Windows nahrazuje Spectra. Průvodce nezaměňuje stisk klávesy "
        "s její RGB adresou. Scancody a RGB sloty se ověřují odděleně."), mappingPage);
    mappingIntro->setWordWrap(true);
    mappingLayout->addWidget(mappingIntro);
    mapView_ = new AnsiKeyboardView(mappingPage);
    mappingLayout->addWidget(mapView_);
    mappingStats_ = new QLabel(mappingPage);
    mappingLayout->addWidget(mappingStats_);

    auto *learnGroup = new QGroupBox(QStringLiteral("1. Naučit fyzické stisky kláves"), mappingPage);
    auto *learnLayout = new QVBoxLayout(learnGroup);
    learningStatus_ = new QLabel(QStringLiteral(
        "Po spuštění bliká klávesa na modelu. Stiskni odpovídající fyzickou "
        "klávesu při aktivním okně; u Fn/Spectra lze krok přeskočit. "
        "PrintScreen se automaticky přeskočí: KDE by provedlo screenshot. "
        "Jeho RGB slot přiřaď kliknutím na PrtSc v modelu."), learnGroup);
    learningStatus_->setWordWrap(true);
    learnLayout->addWidget(learningStatus_);
    auto *learnActions = new QHBoxLayout;
    learnStartButton_ = new QPushButton(QStringLiteral("Učit stisky"), learnGroup);
    learnBackButton_ = new QPushButton(QStringLiteral("Zpět"), learnGroup);
    learnSkipButton_ = new QPushButton(QStringLiteral("Přeskočit"), learnGroup);
    learnStopButton_ = new QPushButton(QStringLiteral("Ukončit učení"), learnGroup);
    learnActions->addWidget(learnStartButton_);
    learnActions->addWidget(learnBackButton_);
    learnActions->addWidget(learnSkipButton_);
    learnActions->addWidget(learnStopButton_);
    learnActions->addStretch();
    learnLayout->addLayout(learnActions);
    mappingLayout->addWidget(learnGroup);

    auto *probeGroup = new QGroupBox(QStringLiteral("2. Přiřadit skutečné RGB sloty"), mappingPage);
    auto *probeLayout = new QVBoxLayout(probeGroup);
    probeStatus_ = new QLabel(QStringLiteral(
        "Pro každý slot rozblikáme pouze jeho LED na skutečné klávesnici. "
        "Stiskni rozsvícenou klávesu nebo ji klikni v modelu (vhodné pro "
        "Spectra). PrintScreen nikdy nemačkej fyzicky: přiřaď jej kliknutím "
        "na PrtSc v modelu, aby KDE nespustilo screenshot. Neobsazený slot přeskoč."), probeGroup);
    probeStatus_->setWordWrap(true);
    probeLayout->addWidget(probeStatus_);
    auto *probeActions = new QHBoxLayout;
    probeActions->addWidget(new QLabel(QStringLiteral("RGB slot:"), probeGroup));
    probeSlotInput_ = new QSpinBox(probeGroup);
    probeSlotInput_->setRange(0, 125);
    probeSlotInput_->setValue(0);
    probeActions->addWidget(probeSlotInput_);
    probeStartButton_ = new QPushButton(QStringLiteral("Rozsvítit a čekat na stisk"), probeGroup);
    probeBackButton_ = new QPushButton(QStringLiteral("Zpět"), probeGroup);
    probeSkipButton_ = new QPushButton(QStringLiteral("Přeskočit slot"), probeGroup);
    probeStopButton_ = new QPushButton(QStringLiteral("Ukončit test"), probeGroup);
    probeActions->addWidget(probeStartButton_);
    probeActions->addWidget(probeBackButton_);
    probeActions->addWidget(probeSkipButton_);
    probeActions->addWidget(probeStopButton_);
    probeActions->addStretch();
    probeLayout->addLayout(probeActions);
    mappingLayout->addWidget(probeGroup);

    auto *fileGroup = new QGroupBox(QStringLiteral("JSON mapování a dynamické načítání"), mappingPage);
    auto *fileLayout = new QVBoxLayout(fileGroup);
    mappingFile_ = new QLabel(fileGroup);
    mappingFile_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    mappingFile_->setWordWrap(true);
    fileLayout->addWidget(mappingFile_);
    auto *fileActions = new QHBoxLayout;
    auto *mappingLoadButton = new QPushButton(QStringLiteral("Otevřít jiné JSON…"), fileGroup);
    auto *mappingReloadButton = new QPushButton(QStringLiteral("Znovu načíst"), fileGroup);
    auto *mappingExportButton = new QPushButton(QStringLiteral("Exportovat kopii…"), fileGroup);
    auto *mappingDefaultButton = new QPushButton(QStringLiteral("Obnovit výchozí mapu"), fileGroup);
    fileActions->addWidget(mappingLoadButton);
    fileActions->addWidget(mappingReloadButton);
    fileActions->addWidget(mappingExportButton);
    fileActions->addWidget(mappingDefaultButton);
    fileActions->addStretch();
    fileLayout->addLayout(fileActions);
    mappingStatus_ = new QLabel(QStringLiteral("Vestavěné mapování: 104 kláves, 22 neobsazených RGB pozic."), fileGroup);
    mappingStatus_->setWordWrap(true);
    fileLayout->addWidget(mappingStatus_);
    mappingLayout->addWidget(fileGroup);
    mappingLayout->addStretch();
    mappingScroll->setWidget(mappingPage);
    tabs->addTab(mappingScroll, QStringLiteral("Mapování"));

    const QString storedLegend = settings.value(QStringLiteral("keyboard/legend"),
                                                 QStringLiteral("qwertz")).toString();
    keyLegendLayout_ = storedLegend == QStringLiteral("qwerty")
        ? CzechKeyLegendLayout::Qwerty : CzechKeyLegendLayout::Qwertz;
    ansiView_->setKeyLegendLayout(keyLegendLayout_);
    mapView_->setKeyLegendLayout(keyLegendLayout_);
    keySequence_ = mapView_->keyInfos();
    for (const auto &key : keySequence_) knownKeyIds_.insert(key.id);
    {
        QString defaultError;
        if (!keyMapping_.load(QStringLiteral(":/gk650k/default-keymap.json"),
                              knownKeyIds_, defaultError)) {
            mappingStatus_->setText(QStringLiteral("CHYBA vestavěné mapy: %1").arg(defaultError));
        }
    }
    mappingPath_ = settings.value(QStringLiteral("mapping/path")).toString();
    if (mappingPath_.isEmpty()) {
        mappingPath_ = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
                       + QStringLiteral("/keymap.json");
    }
    mappingPath_ = QFileInfo(mappingPath_).absoluteFilePath();
    mappingWatcher_ = new QFileSystemWatcher(this);
    mappingReloadTimer_ = new QTimer(this);
    mappingReloadTimer_->setSingleShot(true);
    mappingReloadTimer_->setInterval(250);
    connect(mappingWatcher_, &QFileSystemWatcher::fileChanged,
            this, [this](const QString &) { mappingReloadTimer_->start(); });
    connect(mappingWatcher_, &QFileSystemWatcher::directoryChanged,
            this, [this](const QString &) { mappingReloadTimer_->start(); });
    connect(mappingReloadTimer_, &QTimer::timeout, this, [this] { reloadMapping(true); });
    connect(mappingLoadButton, &QPushButton::clicked, this, [this] {
        if (mappingPhase_ != MappingPhase::Idle) return;
        const QString path = QFileDialog::getOpenFileName(this,
            QStringLiteral("Otevřít mapování GK650K"), mappingPath_,
            QStringLiteral("JSON (*.json)"));
        if (path.isEmpty()) return;
        KeyboardMapping loaded;
        QString error;
        if (!loaded.load(path, knownKeyIds_, error)) {
            QMessageBox::warning(this, QStringLiteral("Mapování"), error);
            return;
        }
        keyMapping_ = std::move(loaded);
        knownMappingHash_.clear();
        learnUndo_.clear();
        probeUndo_.clear();
        mappingPath_ = QFileInfo(path).absoluteFilePath();
        QSettings().setValue(QStringLiteral("mapping/path"), mappingPath_);
        refreshMappingFileWatch();
        refreshMappingViews();
        mappingStatus_->setText(QStringLiteral("Načteno z externího souboru. Změny se budou ukládat sem."));
    });
    connect(mappingReloadButton, &QPushButton::clicked, this, [this] {
        reloadMapping();
    });
    connect(mappingDefaultButton, &QPushButton::clicked, this, [this] {
        if (mappingPhase_ != MappingPhase::Idle || preview_) return;
        if (QMessageBox::question(this, QStringLiteral("Výchozí mapování"),
              QStringLiteral("Nahradit aktuální uživatelské mapování vestavěnou "
                             "ověřenou ANSI mapou 104 kláves?"),
              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        KeyboardMapping defaults;
        QString error;
        if (!defaults.load(QStringLiteral(":/gk650k/default-keymap.json"),
                           knownKeyIds_, error)) {
            QMessageBox::warning(this, QStringLiteral("Mapování"), error);
            return;
        }
        keyMapping_ = std::move(defaults);
        learnUndo_.clear();
        probeUndo_.clear();
        saveMapping();
        mappingStatus_->setText(QStringLiteral("Vestavěná mapa 104 kláves obnovena a uložena."));
    });
    connect(mappingExportButton, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this,
            QStringLiteral("Exportovat mapování GK650K"),
            QStringLiteral("gk650k-omnis-ansi-map.json"), QStringLiteral("JSON (*.json)"));
        if (path.isEmpty()) return;
        QString error;
        if (!keyMapping_.save(path, error)) {
            QMessageBox::warning(this, QStringLiteral("Export mapování"), error);
        } else {
            mappingStatus_->setText(QStringLiteral("Exportováno do: %1").arg(path));
        }
    });

    connect(learnStartButton_, &QPushButton::clicked, this, [this] {
        learnUndo_.clear();
        startKeyLearning();
    });
    connect(learnBackButton_, &QPushButton::clicked, this, [this] { undoKeyLearning(); });
    connect(learnSkipButton_, &QPushButton::clicked, this, [this] { skipKeyLearning(); });
    connect(learnStopButton_, &QPushButton::clicked, this, [this] { stopKeyLearning(); });
    connect(probeStartButton_, &QPushButton::clicked, this, [this] {
        probeUndo_.clear();
        startRgbProbe();
    });
    connect(probeBackButton_, &QPushButton::clicked, this, [this] { undoRgbProbe(); });
    connect(probeSkipButton_, &QPushButton::clicked, this, [this] { nextRgbProbe(true); });
    connect(probeStopButton_, &QPushButton::clicked, this, [this] { stopRgbProbe(); });
    mapView_->onKeyActivated([this](const QString &id) { handleModelClick(id); });

    keyBlinkTimer_ = new QTimer(this);
    keyBlinkTimer_->setInterval(350);
    connect(keyBlinkTimer_, &QTimer::timeout, this, [this] {
        if (mappingPhase_ != MappingPhase::LearnKeys ||
            learningIndex_ >= keySequence_.size()) return;
        blinkPhase_ = !blinkPhase_;
        mapView_->blinkKey(keySequence_.at(learningIndex_).id, blinkPhase_);
    });
    probeBlinkTimer_ = new QTimer(this);
    probeBlinkTimer_->setInterval(650);
    connect(probeBlinkTimer_, &QTimer::timeout, this, [this] {
        if (mappingPhase_ != MappingPhase::ProbeRgb || !preview_) return;
        blinkPhase_ = !blinkPhase_;
        std::string error;
        if (!preview_->update(rgbProbeFrame(blinkPhase_), error)) {
            stopRgbProbe(QString::fromStdString(error));
        }
    });
    if (QFileInfo::exists(mappingPath_)) reloadMapping();
    refreshMappingFileWatch();
    refreshMappingViews();

    auto *preferencesScroll = new QScrollArea(tabs);
    preferencesScroll->setWidgetResizable(true);
    preferencesScroll->setFrameShape(QFrame::NoFrame);
    auto *preferences = new QWidget(preferencesScroll);
    auto *preferencesLayout = new QVBoxLayout(preferences);
    preferencesLayout->setContentsMargins(12, 14, 12, 14);

    auto *rolloverGroup = new QGroupBox(QStringLiteral("6KRO / NKRO (profil 0)"), preferences);
    auto *rolloverLayout = new QVBoxLayout(rolloverGroup);
    auto *rolloverRow = new QHBoxLayout;
    rolloverRow->addWidget(new QLabel(QStringLiteral("Režim:"), rolloverGroup));
    rolloverSelect_ = new QComboBox(rolloverGroup);
    rolloverSelect_->addItem(QStringLiteral("6KRO (max. 6 kláves)"), 1);
    rolloverSelect_->addItem(QStringLiteral("NKRO (N-Key rollover)"), 0);
    rolloverRow->addWidget(rolloverSelect_, 1);
    rolloverApplyButton_ = new QPushButton(QStringLiteral("Uložit do klávesnice"), rolloverGroup);
    rolloverRow->addWidget(rolloverApplyButton_);
    rolloverLayout->addLayout(rolloverRow);
    rolloverState_ = new QLabel(QStringLiteral("Stav klávesnice se načítá."), rolloverGroup);
    rolloverState_->setWordWrap(true);
    rolloverLayout->addWidget(rolloverState_);
    auto *rolloverNote = new QLabel(QStringLiteral(
        "Ověřeno pouze pro HW profil 0 při 1000 Hz. Uložení změní jediný "
        "bajt konfigurace (0x0014). Před zápisem se zálohuje 192 bajtů. "
        "Změna může přetrvat odpojení klávesnice."), rolloverGroup);
    rolloverNote->setWordWrap(true);
    rolloverLayout->addWidget(rolloverNote);
    rolloverActionStatus_ = new QLabel(rolloverGroup);
    rolloverActionStatus_->setWordWrap(true);
    rolloverActionStatus_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rolloverLayout->addWidget(rolloverActionStatus_);
    preferencesLayout->addWidget(rolloverGroup);

    auto *pollingGroup = new QGroupBox(QStringLiteral("Polling rate (profil 0)"), preferences);
    auto *pollingLayout = new QVBoxLayout(pollingGroup);
    auto *pollingRow = new QHBoxLayout;
    pollingRow->addWidget(new QLabel(QStringLiteral("Frekvence:"), pollingGroup));
    pollingSelect_ = new QComboBox(pollingGroup);
    pollingSelect_->addItem(QStringLiteral("1000 Hz"), 0);
    pollingSelect_->addItem(QStringLiteral("500 Hz"), 1);
    pollingSelect_->addItem(QStringLiteral("250 Hz"), 2);
    pollingSelect_->addItem(QStringLiteral("125 Hz"), 3);
    pollingRow->addWidget(pollingSelect_, 1);
    pollingApplyButton_ = new QPushButton(QStringLiteral("Uložit do klávesnice"), pollingGroup);
    pollingRow->addWidget(pollingApplyButton_);
    pollingLayout->addLayout(pollingRow);
    pollingState_ = new QLabel(QStringLiteral("Stav klávesnice se načítá."), pollingGroup);
    pollingState_->setWordWrap(true);
    pollingLayout->addWidget(pollingState_);
    auto *pollingNote = new QLabel(QStringLiteral(
        "Odvozeno z originálního softwaru GK650K, zatím bez měření skutečné frekvence. "
        "Zápis mění jediný bajt (0x0016), předem zálohuje 192 bajtů konfigurace "
        "a po zápisu porovná celý blok. Při jiné frekvenci než 1000 Hz je "
        "přepínání 6KRO/NKRO dočasně vypnuté, dokud kombinaci neověříme."), pollingGroup);
    pollingNote->setWordWrap(true);
    pollingLayout->addWidget(pollingNote);
    pollingActionStatus_ = new QLabel(pollingGroup);
    pollingActionStatus_->setWordWrap(true);
    pollingActionStatus_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pollingLayout->addWidget(pollingActionStatus_);
    preferencesLayout->addWidget(pollingGroup);
    auto *sideLedGroup = new QGroupBox(QStringLiteral("Boční RGB (profil 0)"), preferences);
    auto *sideLedLayout = new QVBoxLayout(sideLedGroup);
    auto *sideLedRow = new QHBoxLayout;
    sideLedRow->addWidget(new QLabel(QStringLiteral("Režim:"), sideLedGroup));
    sideLedSelect_ = new QComboBox(sideLedGroup);
    for (int i = 0; i < static_cast<int>(side_led::kModes.size()); ++i) {
        sideLedSelect_->addItem(QStringLiteral("%1. %2")
            .arg(i + 1)
            .arg(QString::fromUtf8(side_led::kNames[static_cast<std::size_t>(i)])), i);
    }
    sideLedRow->addWidget(sideLedSelect_, 1);
    sideLedApplyButton_ = new QPushButton(QStringLiteral("Uložit do klávesnice"), sideLedGroup);
    sideLedRow->addWidget(sideLedApplyButton_);
    sideLedLayout->addLayout(sideLedRow);
    sideLedState_ = new QLabel(QStringLiteral("Stav klávesnice se načítá."), sideLedGroup);
    sideLedState_->setWordWrap(true);
    sideLedLayout->addWidget(sideLedState_);
    auto *sideLedNote = new QLabel(QStringLiteral(
        "Režimy a jejich názvy byly ověřeny na skutečných bočních LED; "
        "přímé přepnutí z azurové na modrou bylo potvrzeno v GUI. "
        "Při uložení se zapisují pouze tři bajty 0x001B–0x001D, "
        "předem se zálohuje 192 bajtů. Samostatný jas a rychlost "
        "bočního osvětlení zatím nejsou doloženy."), sideLedGroup);
    sideLedNote->setWordWrap(true);
    sideLedLayout->addWidget(sideLedNote);
    sideLedActionStatus_ = new QLabel(sideLedGroup);
    sideLedActionStatus_->setWordWrap(true);
    sideLedActionStatus_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sideLedLayout->addWidget(sideLedActionStatus_);
    preferencesLayout->addWidget(sideLedGroup);
    auto *windowGroup = new QGroupBox(QStringLiteral("Okno a systémová oblast"), preferences);
    auto *windowLayout = new QVBoxLayout(windowGroup);
    trayEnabled_ = new QCheckBox(QStringLiteral("Zobrazovat ikonu v systémové oblasti"), windowGroup);
    trayEnabled_->setChecked(settings.value(QStringLiteral("window/trayEnabled"), true).toBool());
    windowLayout->addWidget(trayEnabled_);
    closeToTray_ = new QCheckBox(
        QStringLiteral("Při zavření křížkem skrýt okno do systémové oblasti"), windowGroup);
    closeToTray_->setChecked(settings.value(QStringLiteral("window/closeToTray"), false).toBool());
    windowLayout->addWidget(closeToTray_);
    auto *trayNote = new QLabel(QStringLiteral(
        "Zapnutí ikony a skrývání při zavření jsou dvě nezávislá nastavení. "
        "Kliknutí na ikonu přepíná zobrazení/skrytí. Okno si zachová pozici, "
        "velikost a maximalizaci. Skutečné ukončení je v nabídce ikony."), windowGroup);
    trayNote->setWordWrap(true);
    windowLayout->addWidget(trayNote);
    trayStatus_ = new QLabel(windowGroup);
    trayStatus_->setWordWrap(true);
    windowLayout->addWidget(trayStatus_);
    preferencesLayout->addWidget(windowGroup);

    auto *layoutGroup = new QGroupBox(QStringLiteral("České popisky kláves"), preferences);
    auto *keyboardLayout = new QVBoxLayout(layoutGroup);
    auto *legendRow = new QHBoxLayout;
    legendRow->addWidget(new QLabel(QStringLiteral("Rozložení:"), layoutGroup));
    keyLegendLayoutCombo_ = new QComboBox(layoutGroup);
    keyLegendLayoutCombo_->addItem(QStringLiteral("Čeština – QWERTZ"), QStringLiteral("qwertz"));
    keyLegendLayoutCombo_->addItem(QStringLiteral("Čeština – QWERTY"), QStringLiteral("qwerty"));
    keyLegendLayoutCombo_->setCurrentIndex(
        keyLegendLayout_ == CzechKeyLegendLayout::Qwerty ? 1 : 0);
    legendRow->addWidget(keyLegendLayoutCombo_, 1);
    keyboardLayout->addLayout(legendRow);
    auto *layoutNote = new QLabel(QStringLiteral(
        "Přepíná české popisky na modelu klávesnice (včetně Y/Z a diakritiky). "
        "Fyzické pozice kláves, scancody a RGB mapování zůstávají stejné. "
        "Rozložení systému KDE se nemění."), layoutGroup);
    layoutNote->setWordWrap(true);
    keyboardLayout->addWidget(layoutNote);
    preferencesLayout->addWidget(layoutGroup);

    auto *generalGroup = new QGroupBox(QStringLiteral("Načítání a vzhled"), preferences);
    auto *generalLayout = new QVBoxLayout(generalGroup);
    autoRefresh_ = new QCheckBox(QStringLiteral(
        "Automaticky aktualizovat stav otevřeného okna (15 s)"), generalGroup);
    autoRefresh_->setChecked(settings.value(QStringLiteral("window/autoRefresh"), true).toBool());
    generalLayout->addWidget(autoRefresh_);
    auto *themeNote = new QLabel(QStringLiteral(
        "Systémové barvy, písmo, ikony a styl přebírá aplikace z Qt/KDE. "
        "Barevné čtverečky RGB editoru zobrazují přímo RGB hodnoty zařízení."), generalGroup);
    themeNote->setWordWrap(true);
    generalLayout->addWidget(themeNote);
    preferencesLayout->addWidget(generalGroup);
    preferencesLayout->addStretch();
    preferencesScroll->setWidget(preferences);
    tabs->addTab(preferencesScroll, QStringLiteral("Nastavení"));

    refreshTimer_ = new QTimer(this);
    refreshTimer_->setInterval(15000);
    connect(refreshTimer_, &QTimer::timeout, this, [this] {
        updateTrayAction(); // tray can appear after the application was started
        if (autoRefresh_->isChecked() && isVisible() && !isMinimized()) refresh(true);
    });
    refreshTimer_->start();
    connect(refreshButton_, &QPushButton::clicked, this, [this] { refresh(); });
    connect(rolloverSelect_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateRolloverControls(); });
    connect(rolloverApplyButton_, &QPushButton::clicked,
            this, [this] { applyRollover(); });
    connect(pollingSelect_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updatePollingControls(); });
    connect(pollingApplyButton_, &QPushButton::clicked,
            this, [this] { applyPollingRate(); });
    connect(sideLedSelect_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateSideLedControls(); });
    connect(sideLedApplyButton_, &QPushButton::clicked,
            this, [this] { applySideLedMode(); });
    connect(rgbTable_, &QTableWidget::itemSelectionChanged, this, [this] {
        if (auto *item = rgbTable_->currentItem()) {
            selectedSlot_ = item->data(Qt::UserRole).toInt();
        } else {
            selectedSlot_ = -1;
        }
        updateRgbControls();
    });
    ansiView_->onKeyActivated([this](const QString &id) {
        if (mappingPhase_ != MappingPhase::Idle) return;
        const int slot = keyMapping_.slotForKey(id);
        if (slot >= 0) selectRgbSlot(slot);
        else rgbSelection_->setText(QStringLiteral("Klávesa %1 zatím nemá přiřazený RGB slot.").arg(id));
    });
    connect(brightnessSlider_, &QSlider::valueChanged, brightnessInput_,
            &QSpinBox::setValue);
    connect(brightnessInput_, QOverload<int>::of(&QSpinBox::valueChanged),
            brightnessSlider_, &QSlider::setValue);
    connect(brightnessInput_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int) { updateBankControls(); });
    connect(brightnessApplyButton_, &QPushButton::clicked,
            this, [this] { applyBrightness(); });
    connect(bankSelector_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) { selectEditorBank(index); });
    connect(bankReloadButton_, &QPushButton::clicked, this, [this] { loadEditorBank(); });
    connect(bankExportButton_, &QPushButton::clicked, this, [this] { exportEditorBank(); });
    connect(bankImportButton_, &QPushButton::clicked, this, [this] { importEditorBank(); });
    connect(bankSaveButton_, &QPushButton::clicked, this, [this] { saveEditorBank(); });
    connect(bankActivateButton_, &QPushButton::clicked,
            this, [this] { activateEditorBank(); });
    connect(editColorButton_, &QPushButton::clicked, this, [this] { editSelectedColor(); });
    connect(revertColorButton_, &QPushButton::clicked, this, [this] { revertSelectedColor(); });
    connect(revertAllButton_, &QPushButton::clicked, this, [this] { revertAllColors(); });
    connect(previewButton_, &QPushButton::clicked, this, [this] { beginPreview(); });
    connect(stopPreviewButton_, &QPushButton::clicked, this, [this] {
        finishPreview(QStringLiteral("Náhled ukončen; hardwarový režim obnoven."));
    });
    connect(keyLegendLayoutCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) {
        if (mappingPhase_ != MappingPhase::Idle) return;
        const auto next = index == 1 ? CzechKeyLegendLayout::Qwerty
                                     : CzechKeyLegendLayout::Qwertz;
        if (next == keyLegendLayout_) return;
        keyLegendLayout_ = next;
        QSettings().setValue(QStringLiteral("keyboard/legend"),
                             next == CzechKeyLegendLayout::Qwerty
                                 ? QStringLiteral("qwerty") : QStringLiteral("qwertz"));
        ansiView_->setKeyLegendLayout(next);
        mapView_->setKeyLegendLayout(next);
        keySequence_ = mapView_->keyInfos();
        refreshMappingViews();
    });
    connect(autoRefresh_, &QCheckBox::toggled, this, [](bool enabled) {
        QSettings().setValue(QStringLiteral("window/autoRefresh"), enabled);
    });
    connect(trayEnabled_, &QCheckBox::toggled, this, [this](bool enabled) {
        QSettings().setValue(QStringLiteral("window/trayEnabled"), enabled);
        updateTrayVisibility();
    });
    connect(closeToTray_, &QCheckBox::toggled, this, [this](bool enabled) {
        QSettings().setValue(QStringLiteral("window/closeToTray"), enabled);
    });

    previewKeepaliveTimer_ = new QTimer(this);
    previewKeepaliveTimer_->setInterval(150);
    connect(previewKeepaliveTimer_, &QTimer::timeout, this, [this] {
        if (!preview_) return;
        std::string error;
        if (!preview_->keepAlive(error)) {
            if (mappingPhase_ == MappingPhase::ProbeRgb) {
                stopRgbProbe(QString::fromStdString(error));
            } else {
                finishPreview(QString::fromStdString(error));
            }
        }
    });
    previewFinishTimer_ = new QTimer(this);
    previewFinishTimer_->setSingleShot(true);
    previewFinishTimer_->setInterval(4000);
    connect(previewFinishTimer_, &QTimer::timeout, this, [this] {
        finishPreview(QStringLiteral("Náhled skončil; původní hardwarové podsvícení obnoveno."));
    });

    trayIcon_ = new QSystemTrayIcon(this);
    auto *trayMenu = new QMenu(this);
    toggleAction_ = trayMenu->addAction(QStringLiteral("Zobrazit okno"));
    connect(toggleAction_, &QAction::triggered, this, [this] { toggleWindow(); });
    trayMenu->addAction(QStringLiteral("Načíst stav"), this, [this] { refresh(); });
    trayMenu->addSeparator();
    trayMenu->addAction(QStringLiteral("Ukončit aplikaci"), this, [this] { quitFromTray(); });
    trayIcon_->setContextMenu(trayMenu);
    trayIcon_->setToolTip(QStringLiteral("GK650K Omnis RGB"));

    trayClickTimer_ = new QTimer(this);
    trayClickTimer_->setSingleShot(true);
    trayClickTimer_->setInterval(QApplication::doubleClickInterval());
    connect(trayClickTimer_, &QTimer::timeout, this, [this] { toggleWindow(); });
    connect(trayIcon_, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            trayClickTimer_->start();
        } else if (reason == QSystemTrayIcon::DoubleClick) {
            trayClickTimer_->stop();
            toggleWindow();
        }
    });
    qApp->installEventFilter(this);
    updateThemedIcons();
    updateTrayVisibility();
    updateRgbControls();
}

MainWindow::~MainWindow()
{
    qApp->removeEventFilter(this);
    if (mappingPhase_ == MappingPhase::ProbeRgb) stopRgbProbe();
    if (mappingPhase_ == MappingPhase::LearnKeys) stopKeyLearning();
    if (preview_) {
        std::string ignored;
        (void)preview_->stop(ignored);
        preview_.reset();
    }
    rememberWindowGeometry();
    if (trayIcon_) trayIcon_->hide();
}

void MainWindow::rememberWindowGeometry()
{
    if (isVisible() && !isMinimized()) {
        lastVisibleGeometry_ = saveGeometry();
    }
    if (!lastVisibleGeometry_.isEmpty()) {
        QSettings().setValue(QStringLiteral("window/geometry"), lastVisibleGeometry_);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (backupProcess_) {
        event->ignore();
        QMessageBox::warning(this, QStringLiteral("Probíhá práce se zálohou"),
            QStringLiteral("Počkej na dokončení operace se zálohou. "
                           "Ukončení by mohlo přerušit obnovu RGB bank."));
        return;
    }
    if (mappingPhase_ == MappingPhase::ProbeRgb) stopRgbProbe();
    if (mappingPhase_ == MappingPhase::LearnKeys) stopKeyLearning();
    if (preview_) finishPreview(QStringLiteral("Náhled při zavření ukončen."));
    rememberWindowGeometry();
    if (tray_policy::hideOnClose(trayEnabled_->isChecked(), closeToTray_->isChecked(),
                                 QSystemTrayIcon::isSystemTrayAvailable(),
                                 trayIcon_->isVisible(), quitRequested_)) {
        hide();
        event->ignore();
        return;
    }
    if (preview_) {
        std::string ignored;
        (void)preview_->stop(ignored);
        preview_.reset();
    }
    QWidget::closeEvent(event);
}

void MainWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateTrayAction();
    QTimer::singleShot(0, this, [this] {
        if (isVisible() && savedColors_.empty() && !preview_) refresh(true);
    });
}

void MainWindow::hideEvent(QHideEvent *event)
{
    if (mappingPhase_ == MappingPhase::ProbeRgb) stopRgbProbe();
    if (mappingPhase_ == MappingPhase::LearnKeys) stopKeyLearning();
    if (preview_) finishPreview(QStringLiteral("Náhled při skrytí ukončen."));
    QWidget::hideEvent(event);
    updateTrayAction();
}

void MainWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
        updateThemedIcons();
    }
    if (event->type() == QEvent::WindowStateChange) updateTrayAction();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (mappingPhase_ != MappingPhase::Idle &&
        event->type() == QEvent::KeyPress && QApplication::activeWindow() == this) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (!key->isAutoRepeat()) handleMappingKey(key);
        return true;
    }
    if (watched == qApp &&
        (event->type() == QEvent::ApplicationPaletteChange ||
         event->type() == QEvent::ApplicationFontChange)) {
        updateThemedIcons();
    }
    return QWidget::eventFilter(watched, event);
}

void MainWindow::updateThemedIcons()
{
    QIcon icon = QIcon::fromTheme(QStringLiteral("input-keyboard"));
    if (icon.isNull()) icon = style()->standardIcon(QStyle::SP_ComputerIcon);
    setWindowIcon(icon);
    if (trayIcon_) trayIcon_->setIcon(icon);
}

void MainWindow::updateTrayVisibility()
{
    const bool showIcon = trayEnabled_->isChecked();
    if (trayIcon_) trayIcon_->setVisible(showIcon);
    closeToTray_->setEnabled(showIcon && QSystemTrayIcon::isSystemTrayAvailable());
    updateTrayAction();
}

void MainWindow::updateTrayAction()
{
    if (toggleAction_) {
        toggleAction_->setText(isVisible() && !isMinimized()
            ? QStringLiteral("Skrýt okno") : QStringLiteral("Zobrazit okno"));
    }
    if (closeToTray_) {
        closeToTray_->setEnabled(trayEnabled_->isChecked() &&
                                QSystemTrayIcon::isSystemTrayAvailable());
    }
    if (trayStatus_) {
        if (!trayEnabled_->isChecked()) {
            trayStatus_->setText(QStringLiteral("Ikona je vypnutá. Křížek aplikaci ukončí."));
        } else if (QSystemTrayIcon::isSystemTrayAvailable()) {
            trayStatus_->setText(QStringLiteral("Systémová oblast je dostupná."));
        } else {
            trayStatus_->setText(QStringLiteral(
                "Systémová oblast není dostupná. Křížek aplikaci ukončí."));
        }
    }
}

void MainWindow::restoreWindow()
{
    if (!lastVisibleGeometry_.isEmpty()) restoreGeometry(lastVisibleGeometry_);
    if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
    updateTrayAction();
}

void MainWindow::toggleWindow()
{
    if (backupProcess_) { restoreWindow(); return; }
    if (isVisible() && !isMinimized()) {
        rememberWindowGeometry();
        hide();
    } else {
        restoreWindow();
    }
    updateTrayAction();
}

void MainWindow::quitFromTray()
{
    if (backupProcess_) {
        restoreWindow();
        QMessageBox::warning(this, QStringLiteral("Probíhá práce se zálohou"),
            QStringLiteral("Během exportu nebo obnovy RGB bank nelze aplikaci ukončit."));
        return;
    }
    quitRequested_ = true;
    trayClickTimer_->stop();
    close();
    qApp->quit();
}

bool MainWindow::colorsDiffer() const
{
    return !sameColors(savedColors_, editedColors_);
}

void MainWindow::selectRgbSlot(int index)
{
    if (index < 0 || index >= static_cast<int>(editedColors_.size()) || preview_ ||
        mappingPhase_ != MappingPhase::Idle) return;
    tabs_->setCurrentIndex(1); // RGB editor
    rgbTable_->setCurrentCell(index / 18, index % 18);
    rgbTable_->scrollToItem(rgbTable_->currentItem());
}

void MainWindow::refreshRgbTable()
{
    const QSignalBlocker block(rgbTable_);
    rgbTable_->clearContents();
    const bool ready = !editedColors_.empty();
    rgbTable_->setEnabled(ready && !preview_);
    if (!ready) {
        selectedSlot_ = -1;
        rgbSelection_->setText(QStringLiteral("Vyber interní RGB slot 0–125."));
        ansiView_->setRgbColors({});
        if (mapView_) mapView_->setRgbColors({});
        updateRgbControls();
        return;
    }
    for (std::size_t i = 0; i < editedColors_.size(); ++i) {
        const RgbSlot &slot = editedColors_[i];
        const QString hex = rgbString(slot);
        auto *item = new QTableWidgetItem(QString::number(static_cast<int>(i)));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        item->setTextAlignment(Qt::AlignCenter);
        item->setBackground(QBrush(rgbColor(slot)));
        const int luminance = (299 * slot.r + 587 * slot.g + 114 * slot.b) / 1000;
        item->setForeground(QBrush(luminance < 125 ? Qt::white : Qt::black));
        item->setData(Qt::UserRole, static_cast<int>(i));
        const QString keyId = keyMapping_.keyForSlot(static_cast<int>(i));
        item->setToolTip(QStringLiteral("RGB slot %1 · %2%3")
            .arg(static_cast<unsigned long long>(i)).arg(hex)
            .arg(keyId.isEmpty() ? QString() : QStringLiteral(" · %1").arg(keyId)));
        rgbTable_->setItem(static_cast<int>(i / 18), static_cast<int>(i % 18), item);
    }
    if (selectedSlot_ >= 0 && selectedSlot_ < static_cast<int>(editedColors_.size())) {
        rgbTable_->setCurrentCell(selectedSlot_ / 18, selectedSlot_ % 18);
    } else {
        selectedSlot_ = -1;
    }
    std::vector<QColor> swatches;
    swatches.reserve(editedColors_.size());
    for (const auto &slot : editedColors_) swatches.push_back(rgbColor(slot));
    ansiView_->setRgbColors(swatches);
    if (mapView_) mapView_->setRgbColors(swatches);
    updateRgbControls();
}

void MainWindow::updateRgbControls()
{
    const bool ready = !editedColors_.empty();
    const bool running = static_cast<bool>(preview_) || mappingPhase_ != MappingPhase::Idle;
    const bool selected = ready && selectedSlot_ >= 0 &&
                          selectedSlot_ < static_cast<int>(editedColors_.size());
    const bool changed = ready && colorsDiffer();
    if (rgbTable_) rgbTable_->setEnabled(ready && !running);
    if (editColorButton_) editColorButton_->setEnabled(selected && !running);
    if (revertColorButton_) {
        bool selectedChanged = false;
        if (selected) {
            const auto &before = savedColors_[selectedSlot_];
            const auto &after = editedColors_[selectedSlot_];
            selectedChanged = before.r != after.r || before.g != after.g || before.b != after.b;
        }
        revertColorButton_->setEnabled(selectedChanged && !running);
    }
    if (revertAllButton_) revertAllButton_->setEnabled(changed && !running);
    if (previewButton_) previewButton_->setEnabled(changed && !running && loadedSnapshot_.brightness > 0);
    if (stopPreviewButton_) stopPreviewButton_->setEnabled(preview_ &&
        mappingPhase_ == MappingPhase::Idle);
    updateBankControls();
    if (ansiView_) ansiView_->setSelectedSlot(selectedSlot_);
    if (mapView_) mapView_->setSelectedSlot(selectedSlot_);
    if (rgbSelection_) {
        if (selected) {
            const QString original = rgbString(savedColors_[selectedSlot_]);
            const QString edited = rgbString(editedColors_[selectedSlot_]);
            rgbSelection_->setText(QStringLiteral("RGB slot %1 · offset 0x%2 · %3%4%5")
                .arg(selectedSlot_)
                .arg(selectedSlot_ * 3, 4, 16, QLatin1Char('0'))
                .arg(edited)
                .arg(original == edited ? QString() : QStringLiteral(" (původně %1)").arg(original))
                .arg(keyMapping_.keyForSlot(selectedSlot_).isEmpty() ? QString() :
                    QStringLiteral(" · %1").arg(keyMapping_.keyForSlot(selectedSlot_))));
        } else {
            rgbSelection_->setText(QStringLiteral("Vyber interní RGB slot 0–125."));
        }
    }
    if (rgbEditStatus_ && !running) {
        if (!ready) {
            rgbEditStatus_->setText(QStringLiteral("RGB editor je dostupný v režimu Custom."));
        } else if (changed) {
            int count = 0;
            for (std::size_t i = 0; i < editedColors_.size(); ++i) {
                if (savedColors_[i].r != editedColors_[i].r ||
                    savedColors_[i].g != editedColors_[i].g ||
                    savedColors_[i].b != editedColors_[i].b) ++count;
            }
            rgbEditStatus_->setText(QStringLiteral(
                "%1 upravených RGB pozic. Změny jsou pouze v paměti aplikace; "
                "Náhled 4 s je dočasně zobrazí, nic trvale neuloží.").arg(count));
        } else {
            rgbEditStatus_->setText(QStringLiteral("Žádné úpravy. Uložené barvy klávesnice nebyly změněny."));
        }
    }
}

void MainWindow::editSelectedColor()
{
    if (preview_ || selectedSlot_ < 0 ||
        selectedSlot_ >= static_cast<int>(editedColors_.size())) return;
    const QColor previous = rgbColor(editedColors_[selectedSlot_]);
    const QColor chosen = QColorDialog::getColor(previous, this,
                                                 QStringLiteral("Barva RGB pozice"));
    if (!chosen.isValid()) return;
    editedColors_[selectedSlot_] = {
        static_cast<std::uint8_t>(chosen.red()),
        static_cast<std::uint8_t>(chosen.green()),
        static_cast<std::uint8_t>(chosen.blue())
    };
    refreshRgbTable();
}

void MainWindow::revertSelectedColor()
{
    if (preview_ || selectedSlot_ < 0 ||
        selectedSlot_ >= static_cast<int>(editedColors_.size())) return;
    editedColors_[selectedSlot_] = savedColors_[selectedSlot_];
    refreshRgbTable();
}

void MainWindow::revertAllColors()
{
    if (preview_) return;
    editedColors_ = savedColors_;
    refreshRgbTable();
}

void MainWindow::beginPreview()
{
    if (preview_ || mappingPhase_ != MappingPhase::Idle || editedColors_.empty() || !colorsDiffer()) return;
    const KeyboardSnapshot current = readKeyboardSnapshot();
    if (!current.ok || current.mode != 0x14 || current.brightness == 0 ||
        current.profile != loadedSnapshot_.profile ||
        current.customBank != loadedSnapshot_.customBank ||
        current.devicePath != loadedSnapshot_.devicePath ||
        current.mapSize != static_cast<int>(editedColors_.size())) {
        QMessageBox::warning(this, QStringLiteral("RGB náhled"), QStringLiteral(
            "Konfigurace klávesnice se změnila, je odpojená nebo má jas 0. "
            "Před náhledem obnov stav a případně zapni podsvícení příkazem dim on."));
        return;
    }
    const KeyboardColorBank freshBank = readKeyboardColorBank(current, editorBank_);
    if (!freshBank.ok || !sameColors(freshBank.rgbSlots, savedColors_)) {
        QMessageBox::warning(this, QStringLiteral("RGB náhled"), QStringLiteral(
            "Uložená RGB banka se od načtení změnila. Náhled byl z bezpečnostních "
            "důvodů odmítnut. Znovu načti stav."));
        return;
    }
    auto controller = std::make_unique<TransientRgbPreview>();
    std::string error;
    if (!controller->start(current.devicePath, editedColors_, error)) {
        QMessageBox::warning(this, QStringLiteral("RGB náhled"),
                             QString::fromStdString(error));
        return;
    }
    preview_ = std::move(controller);
    rgbEditStatus_->setText(QStringLiteral(
        "Dočasný RGB náhled je aktivní. Za 4 s obnovím původní hardware režim (0x13)."));
    updateRgbControls();
    previewKeepaliveTimer_->start();
    previewFinishTimer_->start();
}

void MainWindow::finishPreview(const QString &message)
{
    previewKeepaliveTimer_->stop();
    previewFinishTimer_->stop();
    if (!preview_) return;
    std::string error;
    const bool restored = preview_->stop(error);
    preview_.reset();
    updateRgbControls();
    if (restored) {
        rgbEditStatus_->setText(message);
    } else {
        rgbEditStatus_->setText(QStringLiteral("POZOR: Nepodařilo se potvrdit obnovení hardwarového režimu."));
        QMessageBox::warning(this, QStringLiteral("RGB náhled"),
            QStringLiteral("Příkaz 0x13 nebyl potvrzen: %1").arg(QString::fromStdString(error)));
    }
}

void MainWindow::refresh(bool automatic)
{
    if (backupProcess_ || refreshInProgress_ || preview_ || mappingPhase_ != MappingPhase::Idle) return;
    if (automatic && (effectsEdited_ || rolloverUncertain_)) return;
    if (automatic && loadedSnapshot_.ok && loadedSnapshot_.profile == 0 &&
        loadedSnapshot_.pollingRate == 0 &&
        (loadedSnapshot_.rolloverMode == 0 || loadedSnapshot_.rolloverMode == 1) &&
        rolloverSelect_ && rolloverSelect_->currentData().isValid() &&
        rolloverSelect_->currentData().toInt() != loadedSnapshot_.rolloverMode) return;
    if (automatic && loadedSnapshot_.ok && loadedSnapshot_.profile == 0 &&
        loadedSnapshot_.pollingRate >= 0 && loadedSnapshot_.pollingRate <= 3 &&
        pollingSelect_ && pollingSelect_->currentData().isValid() &&
        pollingSelect_->currentData().toInt() != loadedSnapshot_.pollingRate) return;
    if (automatic && loadedSnapshot_.ok && loadedSnapshot_.profile == 0 &&
        side_led::validIndex(loadedSnapshot_.sideLedMode) &&
        sideLedSelect_ && sideLedSelect_->currentData().isValid() &&
        sideLedSelect_->currentData().toInt() != loadedSnapshot_.sideLedMode) return;
    if (colorsDiffer()) {
        if (automatic) return;
        if (QMessageBox::question(this, QStringLiteral("Zahodit úpravy?"),
                QStringLiteral("V RGB editoru jsou neuložené změny. "
                               "Zahodit je a znovu načíst barvy z klávesnice?"))
            != QMessageBox::Yes) return;
    }
    refreshInProgress_ = true;
    refreshButton_->setEnabled(false);
    const KeyboardSnapshot state = readKeyboardSnapshot();
    loadedSnapshot_ = state;
    rolloverUncertain_ = !state.ok;
    if (state.ok && (state.rolloverMode == 0 || state.rolloverMode == 1)) {
        const QSignalBlocker blocker(rolloverSelect_);
        rolloverSelect_->setCurrentIndex(rolloverSelect_->findData(state.rolloverMode));
    }
    if (state.ok && state.pollingRate >= 0 && state.pollingRate <= 3) {
        const QSignalBlocker blocker(pollingSelect_);
        pollingSelect_->setCurrentIndex(pollingSelect_->findData(state.pollingRate));
    }
    if (state.ok && side_led::validIndex(state.sideLedMode)) {
        const QSignalBlocker blocker(sideLedSelect_);
        sideLedSelect_->setCurrentIndex(sideLedSelect_->findData(state.sideLedMode));
    }
    status_->setText(QString::fromStdString(state.message));
    path_->setText(state.devicePath.empty() ? QStringLiteral("–") :
                   QString::fromStdString(state.devicePath));
    capabilities_->setText(state.ok ?
        QStringLiteral("%1 RGB pozic · %2 B pro makra").arg(state.mapSize).arg(state.macroCapacity)
        : QStringLiteral("–"));
    profile_->setText(state.ok ? valueOrDash(state.profile) : QStringLiteral("–"));
    mode_->setText(state.ok ? QStringLiteral("0x%1 · %2")
                   .arg(state.mode, 2, 16, QLatin1Char('0'))
                   .arg(modeName(state.mode)) : QStringLiteral("–"));
    brightness_->setText(state.ok ? valueOrDash(state.brightness) : QStringLiteral("–"));
    if (state.ok && state.brightness >= 0 && state.brightness <= 10) {
        const QSignalBlocker sliderBlock(brightnessSlider_);
        const QSignalBlocker spinBlock(brightnessInput_);
        brightnessSlider_->setValue(state.brightness);
        brightnessInput_->setValue(state.brightness);
    }
    speed_->setText(state.ok ? valueOrDash(state.speed) : QStringLiteral("–"));
    direction_->setText(state.ok ? valueOrDash(state.direction) : QStringLiteral("–"));
    random_->setText(state.ok ? (state.randomColor ? QStringLiteral("Ano") :
                                      QStringLiteral("Ne")) : QStringLiteral("–"));
    color_->setText(state.ok ? QString::fromStdString(state.modeColor) : QStringLiteral("–"));
    bank_->setText(state.ok ? valueOrDash(state.customBank) : QStringLiteral("–"));
    if (trayIcon_) {
        trayIcon_->setToolTip(state.ok
            ? QStringLiteral("GK650K Omnis · profil %1 · jas %2").arg(state.profile).arg(state.brightness)
            : QStringLiteral("GK650K Omnis · nepřipojeno"));
    }
    if (state.ok && editorBank_ < 0 && state.customBank >= 0 && state.customBank <= 9) {
        editorBank_ = state.customBank;
    }
    if (editorBank_ >= 0 && editorBank_ <= 9) {
        const QSignalBlocker selectorBlock(bankSelector_);
        bankSelector_->setCurrentIndex(editorBank_);
    }
    savedColors_.clear();
    editedColors_.clear();
    if (!state.ok) {
        rgbStatus_->setText(QStringLiteral("RGB nelze načíst: klávesnice není dostupná."));
    } else if (state.mode != 0x14) {
        rgbStatus_->setText(QStringLiteral("RGB editor je dostupný po přepnutí do Custom režimu."));
    } else {
        const KeyboardColorBank colors = readKeyboardColorBank(state, editorBank_);
        if (!colors.ok) {
            rgbStatus_->setText(QString::fromStdString(colors.message));
        } else if (colors.rgbSlots.size() != 126) {
            rgbStatus_->setText(QStringLiteral("Očekáváno 126 RGB pozic; jinou mapu nepovolujeme."));
        } else {
            savedColors_ = colors.rgbSlots;
            editedColors_ = savedColors_;
            std::map<QString, int> counts;
            for (const auto &slot : savedColors_) counts[rgbString(slot)]++;
            QStringList topColors;
            for (const auto &entry : counts) {
                topColors << QStringLiteral("%1: %2×").arg(entry.first).arg(entry.second);
            }
            rgbStatus_->setText(QStringLiteral("Editor: banka %1 · aktivní banka %2 · 126 RGB pozic · %3 barev. %4")
                .arg(colors.bank).arg(state.customBank)
                .arg(static_cast<unsigned long long>(counts.size()))
                .arg(topColors.join(QStringLiteral(" · "))));
        }
    }
    refreshRgbTable();
    loadEffectsFromSnapshot();
    refreshInProgress_ = false;
    updateRgbControls();
    updateMappingControls();
    updateRolloverControls();
    updatePollingControls();
    updateSideLedControls();
    updateBackupControls();
}
