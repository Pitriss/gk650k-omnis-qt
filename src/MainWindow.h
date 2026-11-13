#pragma once

#include "AnsiKeyboardView.h"
#include "KeyboardMapping.h"
#include "KeyboardReader.h"

#include <QByteArray>
#include <QSet>
#include <QString>
#include <QWidget>

#include <memory>
#include <vector>

class QAction;
class QCheckBox;
class QComboBox;
class QCloseEvent;
class QEvent;
class QFileSystemWatcher;
class QHideEvent;
class QKeyEvent;
class QLabel;
class QPushButton;
class QShowEvent;
class QSlider;
class QSpinBox;
class QSystemTrayIcon;
class QTableWidget;
class QTabWidget;
class QTimer;
class TransientRgbPreview;

class MainWindow final : public QWidget {
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class MappingPhase { Idle, LearnKeys, ProbeRgb };
    struct MappingUndoStep {
        int position = -1;
        KeyboardMapping before;
    };

    void refresh(bool automatic = false);
    void refreshRgbTable();
    void updateRgbControls();
    void selectRgbSlot(int index);
    void editSelectedColor();
    void revertSelectedColor();
    void revertAllColors();
    void beginPreview();
    void finishPreview(const QString &message);
    bool colorsDiffer() const;
    void updateBankControls();
    void setKeyLegendEnabled(bool enabled);
    void selectEditorBank(int bank);
    void loadEditorBank();
    void exportEditorBank();
    void importEditorBank();
    void saveEditorBank();
    void activateEditorBank();
    void applyBrightness();
    void setupEffectsTab(QTabWidget *tabs);
    void loadEffectsFromSnapshot();
    void updateEffectControls();
    void applyHardwareEffect();

    // Bundled verified 104-key map; user JSON remains an independent override.
    void refreshMappingViews();
    void refreshMappingFileWatch();
    void reloadMapping(bool externalChange = false);
    void saveMapping();
    void updateMappingControls();
    void startKeyLearning();
    void advanceKeyLearning();
    void showLearningStep();
    void skipKeyLearning();
    void undoKeyLearning();
    void stopKeyLearning();
    void startRgbProbe();
    bool stopRgbProbe(const QString &message = {});
    void nextRgbProbe(bool skipped);
    void undoRgbProbe();
    void assignCurrentSlot(const QString &keyId);
    void handleMappingKey(QKeyEvent *event);
    void handleModelClick(const QString &keyId);
    bool preflightRgbProbe(QString &error) const;
    std::vector<RgbSlot> rgbProbeFrame(bool highlighted) const;
    int nextUnassignedRgbSlot(int after) const;

    void rememberWindowGeometry();
    void restoreWindow();
    void toggleWindow();
    void quitFromTray();
    void updateTrayAction();
    void updateTrayVisibility();
    void updateThemedIcons();

    QLabel *status_ = nullptr;
    QLabel *path_ = nullptr;
    QLabel *capabilities_ = nullptr;
    QLabel *profile_ = nullptr;
    QLabel *mode_ = nullptr;
    QLabel *brightness_ = nullptr;
    QLabel *speed_ = nullptr;
    QLabel *direction_ = nullptr;
    QLabel *random_ = nullptr;
    QLabel *color_ = nullptr;
    QLabel *bank_ = nullptr;
    QLabel *rgbStatus_ = nullptr;
    QLabel *brightnessActionStatus_ = nullptr;
    QLabel *effectStatus_ = nullptr;
    QLabel *rgbSelection_ = nullptr;
    QLabel *rgbEditStatus_ = nullptr;
    QLabel *trayStatus_ = nullptr;
    QLabel *mappingStatus_ = nullptr;
    QLabel *mappingStats_ = nullptr;
    QLabel *mappingFile_ = nullptr;
    QLabel *learningStatus_ = nullptr;
    QLabel *probeStatus_ = nullptr;

    QPushButton *refreshButton_ = nullptr;
    QPushButton *editColorButton_ = nullptr;
    QPushButton *revertColorButton_ = nullptr;
    QPushButton *revertAllButton_ = nullptr;
    QPushButton *previewButton_ = nullptr;
    QPushButton *bankReloadButton_ = nullptr;
    QPushButton *bankExportButton_ = nullptr;
    QPushButton *bankImportButton_ = nullptr;
    QPushButton *bankSaveButton_ = nullptr;
    QPushButton *bankActivateButton_ = nullptr;
    QPushButton *brightnessApplyButton_ = nullptr;
    QPushButton *effectApplyButton_ = nullptr;
    QPushButton *effectColorButton_ = nullptr;
    QPushButton *stopPreviewButton_ = nullptr;
    QPushButton *learnStartButton_ = nullptr;
    QPushButton *learnBackButton_ = nullptr;
    QPushButton *learnSkipButton_ = nullptr;
    QPushButton *learnStopButton_ = nullptr;
    QPushButton *probeStartButton_ = nullptr;
    QPushButton *probeBackButton_ = nullptr;
    QPushButton *probeSkipButton_ = nullptr;
    QPushButton *probeStopButton_ = nullptr;

    QTableWidget *rgbTable_ = nullptr;
    QTabWidget *tabs_ = nullptr;
    AnsiKeyboardView *ansiView_ = nullptr;
    AnsiKeyboardView *mapView_ = nullptr;
    QSpinBox *probeSlotInput_ = nullptr;
    QSpinBox *brightnessInput_ = nullptr;
    QComboBox *effectModeInput_ = nullptr;
    QComboBox *effectDirectionInput_ = nullptr;
    QComboBox *effectPresetInput_ = nullptr;
    QSpinBox *effectBrightnessInput_ = nullptr;
    QSpinBox *effectSpeedInput_ = nullptr;
    QCheckBox *effectRandomInput_ = nullptr;
    QSlider *brightnessSlider_ = nullptr;
    QComboBox *bankSelector_ = nullptr;
    QCheckBox *trayEnabled_ = nullptr;
    QCheckBox *closeToTray_ = nullptr;
    QCheckBox *autoRefresh_ = nullptr;
    QComboBox *keyLegendLayoutCombo_ = nullptr;
    QTimer *refreshTimer_ = nullptr;
    QTimer *trayClickTimer_ = nullptr;
    QTimer *previewKeepaliveTimer_ = nullptr;
    QTimer *previewFinishTimer_ = nullptr;
    QTimer *keyBlinkTimer_ = nullptr;
    QTimer *probeBlinkTimer_ = nullptr;
    QTimer *mappingReloadTimer_ = nullptr;
    QFileSystemWatcher *mappingWatcher_ = nullptr;
    QSystemTrayIcon *trayIcon_ = nullptr;
    QAction *toggleAction_ = nullptr;

    KeyboardSnapshot loadedSnapshot_;
    std::vector<RgbSlot> savedColors_;
    std::vector<RgbSlot> editedColors_;
    std::unique_ptr<TransientRgbPreview> preview_;
    KeyboardMapping keyMapping_;
    QVector<AnsiKeyboardView::KeyInfo> keySequence_;
    QSet<QString> knownKeyIds_;
    QString mappingPath_;
    QByteArray lastVisibleGeometry_;
    QByteArray knownMappingHash_;
    std::vector<MappingUndoStep> learnUndo_;
    std::vector<MappingUndoStep> probeUndo_;
    CzechKeyLegendLayout keyLegendLayout_ = CzechKeyLegendLayout::Qwertz;
    int selectedSlot_ = -1;
    int editorBank_ = -1;
    QString effectColorHex_ = QStringLiteral("#FFFFFF");
    bool effectsEdited_ = false;
    int learningIndex_ = 0;
    int probingSlot_ = -1;
    bool blinkPhase_ = false;
    bool quitRequested_ = false;
    bool refreshInProgress_ = false;
    MappingPhase mappingPhase_ = MappingPhase::Idle;
};
