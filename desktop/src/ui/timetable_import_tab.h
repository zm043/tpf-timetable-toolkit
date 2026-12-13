#ifndef TPF_TIMETABLE_TOOLKIT_TIMETABLE_IMPORT_TAB_H
#define TPF_TIMETABLE_TOOLKIT_TIMETABLE_IMPORT_TAB_H

#include "data/timetable_importer.h"
#include "project/project_config.h"

#include <QDialog>
#include <QJsonObject>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QResizeEvent;
class QShowEvent;
class QTimer;

namespace tpft {

// ================= 站点 / 线路对照表录入对话框 =================

class StationLineImportDialog : public QDialog {
    Q_OBJECT

public:
    StationLineImportDialog(GameVersion gameVersion,
                            TimetableImportConfig& cfg,
                            QVector<IdNameEntry>& stationTable,
                            QVector<IdNameEntry>& lineTable,
                            QWidget* parent = nullptr);

signals:
    void configChanged();
    void lookupDataUpdated();

private slots:
    void onImportStations();
    void onImportLines();
    void onEditTruncateChar();

private:
    bool confirmPreviewText(const QString& title,
                            const QString& header,
                            const QString& body,
                            const QString& footer);

    GameVersion m_gameVersion;
    TimetableImportConfig& m_cfg;
    QVector<IdNameEntry>& m_stationTable;
    QVector<IdNameEntry>& m_lineTable;

    QRadioButton* m_stationCoverRadio = nullptr;
    QRadioButton* m_stationAddRadio = nullptr;
    QRadioButton* m_lineCoverRadio = nullptr;
    QRadioButton* m_lineAddRadio = nullptr;
    QCheckBox* m_truncateCheck = nullptr;
};

// ================= 游戏内变更 & 时刻表写入确认对话框 =================

class TimetableImportReviewDialog : public QDialog {
    Q_OBJECT

public:
    explicit TimetableImportReviewDialog(const TimetableImportPlan& plan, QWidget* parent = nullptr);
};

// ================= 时刻表导入主标签页 =================

class TimetableImportTab : public QWidget {
    Q_OBJECT

public:
    explicit TimetableImportTab(const ProjectConfig& projectConfig,
                                const QJsonObject* preloadedRoot = nullptr,
                                QWidget* parent = nullptr);
    ~TimetableImportTab() override;

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void onBrowseWorkDir();
    void onOpenWorkDir();
    void onChangeTargetClicked();
    void onOpenLookupDialog();
    void onGenerateListTemplate();
    void onReloadLookupFiles();
    void onExecuteImport();
    void onSteamUserChanged(int index);
    void pollBridgeProbe();

private:
    void buildUi();
    void loadFromProjectFile(const QJsonObject* preloadedRoot);
    void saveToProjectFile() const;

    void reloadLookupTables();
    void ensureTpf3BridgeDir(bool allowManualPrompt);
    void startBridgeProbe(bool silent);
    void refreshUiState();
    void updateApplyStatusBanner();
    void updatePrimaryActionBar();
    void updateElidedPathLabels();

    bool isTpf3() const { return m_projectConfig.gameVersion == GameVersion::TransportFever3; }

    ProjectConfig m_projectConfig;
    TimetableImportConfig m_cfg;

    QVector<IdNameEntry> m_stationTable;
    QVector<IdNameEntry> m_lineTable;
    int m_listEntryCount = -1;  // -1 表示列表文件缺失

    // TPF3 实时探测状态（运行时状态，不写入 .tpft）
    bool m_probeOk = false;
    QString m_probeSaveId;
    int m_probeCycleSec = 0;
    QString m_applyReceipt;
    QTimer* m_probePollTimer = nullptr;
    QTimer* m_bgStatusTimer = nullptr;
    QString m_probeToken;
    int m_probeStepsLeft = 0;
    bool m_probeSilent = false;
    QStringList m_cachedSteamAccounts;
    bool m_initialized = false;

    // Card 1: 路径与连接
    QLabel* m_workDirBox = nullptr;
    QLabel* m_targetLabel = nullptr;
    QLabel* m_targetBox = nullptr;
    QPushButton* m_targetBtn = nullptr;
    QLabel* m_steamLabel = nullptr;
    QWidget* m_steamRowWidget = nullptr;
    QComboBox* m_steamCombo = nullptr;
    QPushButton* m_steamPickBtn = nullptr;
    QLabel* m_versionOrCycleLabel = nullptr;
    QComboBox* m_tpf2CompatCombo = nullptr;
    QComboBox* m_tpf3CycleCombo = nullptr;
    QLabel* m_tpf3OrigCycleLabel = nullptr;
    QLabel* m_applyStatusBanner = nullptr;

    // Card 2: 对照表与列表状态
    QLabel* m_stationIcon = nullptr;
    QLabel* m_stationStatus = nullptr;
    QLabel* m_lineIcon = nullptr;
    QLabel* m_lineStatus = nullptr;
    QLabel* m_listIcon = nullptr;
    QLabel* m_listStatus = nullptr;
    QPushButton* m_lookupBtn = nullptr;
    QPushButton* m_listTemplateBtn = nullptr;

    // Card 3: 导入与线路同步选项
    QButtonGroup* m_formatGroup = nullptr;
    QRadioButton* m_xlsxRadio = nullptr;
    QRadioButton* m_csvRadio = nullptr;
    QLabel* m_csvHintLabel = nullptr;

    QButtonGroup* m_clearGroup = nullptr;
    QRadioButton* m_clearCoverRadio = nullptr;
    QRadioButton* m_clearListRadio = nullptr;
    QRadioButton* m_clearAllRadio = nullptr;

    QCheckBox* m_ignoreLastRowCheck = nullptr;
    QCheckBox* m_stackCheck = nullptr;
    QCheckBox* m_skipZeroStopCheck = nullptr;

    QCheckBox* m_allowAddLineCheck = nullptr;
    QCheckBox* m_allowOverwriteLineCheck = nullptr;

    // Bottom action bar
    QLabel* m_actionHintLabel = nullptr;
    QPushButton* m_importBtn = nullptr;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_TIMETABLE_IMPORT_TAB_H
