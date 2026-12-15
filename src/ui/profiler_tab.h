#ifndef TPF_TIMETABLE_TOOLKIT_PROFILER_TAB_H
#define TPF_TIMETABLE_TOOLKIT_PROFILER_TAB_H

#include "data/project_model.h"
#include "project/project_config.h"

#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QFrame;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QStackedWidget;
class QTableWidget;

namespace tpft {

class MapCanvas;
struct ExportRoutePlan;

enum class MapDeleteMode {
    None = 0,
    DeleteSegment = 1,    // Delete physical segment + all ruler data on it
    DeleteRulerData = 2,  // Delete ONLY active ruler's data on clicked segment
};

struct ExportRouteLeg {
    QStringList fullNodeIds;
    QSet<QString> stopNodeIds;
    QStringList segmentIds;
};

struct ExportRouteState {
    QVector<ExportRouteLeg> committedLegs;  // Frozen previous legs (for multi-leg turnback / closed loops)
    QStringList fullNodeIds;                // Active leg being edited on map
    QSet<QString> stopNodeIds;
    QStringList segmentIds;
    QString lastCorridorId;
};

class ProfilerTab : public QWidget {
    Q_OBJECT

public:
    explicit ProfilerTab(const ProjectConfig& config,
                         const QJsonObject* preloadedRoot = nullptr,
                         QWidget* parent = nullptr);

public slots:
    void importOrRefreshSave();
    void refreshStationRelations();

signals:
    void doorAnimLibraryUpdated();
    void saveCacheStatusChanged();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private slots:
    void onRulerComboChanged(int index);
    void onRenameRulerClicked();
    void onMergeRulersClicked();
    void onStatusModeToggled(bool checked);
    void onThresholdSettingsClicked();
    void onSnapshotsClicked();
    void onManageWaypointsClicked();

    void onStationClicked(const QString& stationId);
    void onSegmentClicked(const QString& segmentId);
    void onEmptyClicked();
    void onDeleteSegmentRequested(const QString& segmentId);

    void onToggleDeleteSegmentMode(bool checked);
    void onToggleDeleteRulerDataMode(bool checked);
    void exitDeleteMode();

    void onToggleExportMode(bool checked);
    void onCommitNextExportLeg();
    void onMirrorCloseExportRoute();
    void onUndoExportStep();
    void onGenerateXlsxClicked();
    void exitExportMode();

    void onStartNewCorridor();
    void onUndoCorridorStep();
    void onFinishNewCorridor();
    void onCancelNewCorridor();
    void onCorridorTabClicked(QListWidgetItem* item);
    void onCorridorStationCellClicked(int row, int column);
    void onDeleteSelectedCorridor();

private:
    void loadProjectAndRefresh(const QJsonObject* preloadedRoot = nullptr);
    void runSaveImport();
    bool snapshotBeforeChange(const QString& reason);
    void refreshAfterImport();
    bool persistModel();
    void refreshRulerCombo();
    void refreshCorridorTabs();
    void applyActiveCorridorHighlight();
    void updateCorridorBuilderPreview();
    void setDeleteMode(MapDeleteMode mode);
    void setExportMode(bool enabled);
    void deleteRulerDataOnSegment(const QString& segmentId);

    void handleExportStationPickOnMap(const QString& stationId);
    void handleExportSegmentPickOnMap(const QString& segmentId);
    void updateExportRouteVisuals();
    void refreshExportHistoryPanel();
    ExportRoutePlan buildCombinedExportPlan() const;
    QString findCorridorSegmentBetween(const NamedCorridor& corridor,
                                       const QString& nodeA,
                                       const QString& nodeB) const;

    ProjectConfig m_config;
    ProfilerModel m_model;

    QStackedWidget* m_stack = nullptr;
    QLabel* m_errorLabel = nullptr;

    // Top toolbar & mode banners
    QWidget* m_normalToolsWidget = nullptr;
    QPushButton* m_snapshotBtn = nullptr;
    QPushButton* m_manageWaypointsBtn = nullptr;
    QPushButton* m_exportModeBtn = nullptr;
    QWidget* m_deleteBtnsWidget = nullptr;
    QPushButton* m_delSegModeBtn = nullptr;
    QPushButton* m_delRulerModeBtn = nullptr;

    QFrame* m_deleteBanner = nullptr;
    QLabel* m_deleteBannerLabel = nullptr;
    MapDeleteMode m_deleteMode = MapDeleteMode::None;

    QFrame* m_exportBanner = nullptr;
    QLabel* m_exportBannerLabel = nullptr;
    QPushButton* m_exportNextLegBtn = nullptr;
    QPushButton* m_exportMirrorCloseBtn = nullptr;
    QPushButton* m_exportUndoBtn = nullptr;
    QPushButton* m_exportGenBtn = nullptr;
    QGroupBox* m_exportHistoryGroup = nullptr;
    QLabel* m_exportClosureLabel = nullptr;
    QTableWidget* m_exportHistoryTable = nullptr;
    bool m_isExportMode = false;
    ExportRouteState m_exportState;
    QVector<ExportRouteState> m_exportHistory;

    // Map
    MapCanvas* m_mapCanvas = nullptr;
    QCheckBox* m_gridCheck = nullptr;
    QCheckBox* m_stationCheck = nullptr;
    QCheckBox* m_labelCheck = nullptr;

    // Right panel
    QWidget* m_rightPanel = nullptr;
    QGroupBox* m_rulerGroup = nullptr;
    QGroupBox* m_corridorGroup = nullptr;

    // Right panel: Ruler & Mode switcher
    QComboBox* m_rulerCombo = nullptr;
    QPushButton* m_renameRulerBtn = nullptr;
    QPushButton* m_mergeRulersBtn = nullptr;
    QLabel* m_rulerHintLabel = nullptr;
    QCheckBox* m_statusModeCheck = nullptr;

    // Right panel: Global Corridors
    QListWidget* m_corridorTabList = nullptr;
    QTableWidget* m_corridorStationTable = nullptr;
    QPushButton* m_newCorridorBtn = nullptr;
    QPushButton* m_delCorridorBtn = nullptr;
    QString m_activeCorridorId;

    // Inline Corridor Builder
    bool m_isBuildingCorridor = false;
    QGroupBox* m_builderBox = nullptr;
    QLineEdit* m_corridorNameEdit = nullptr;
    QLabel* m_builderPreviewLabel = nullptr;
    QStringList m_draftNodeIds;
    QStringList m_draftSegmentIds;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_PROFILER_TAB_H
