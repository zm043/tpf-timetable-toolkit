#ifndef TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_TAB_H
#define TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_TAB_H

#include "data/project_model.h"
#include "data/station_layout.h"
#include "project/project_config.h"

#include <QHash>
#include <QString>
#include <QVector>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QTableWidgetItem;

namespace tpft {

class MapCanvas;
class StationGeoCanvas;

class StationLayoutTab : public QWidget {
    Q_OBJECT

public:
    explicit StationLayoutTab(const ProjectConfig& config, QWidget* parent = nullptr);

signals:
    void saveCacheStatusChanged();
    void stationRelationsChanged();

protected:
    void showEvent(QShowEvent* event) override;

private slots:
    void onImportFromSaveClicked();
    void onSyncMapClicked();
    void onMapStationClicked(const QString& stationId);
    void onStationListDoubleClicked();
    void onFilterTextChanged(const QString& text);
    void onDeleteSelectedStations();
    void onMergeSelectedStations();
    void onSplitSelectedMergedStation();
    void onBackToMapClicked();
    void onStationComboChanged(int index);
    void onCropButtonToggled(bool checked);
    void onLayoutCropped(const StationLayout& cropped);
    void onPendingEraseChanged(bool hasPending,
                               int directEdges,
                               int cascadeEdges,
                               int erasedSwitches,
                               bool emptyHit = false);
    void onUndoCropClicked();
    void onRestoreOriginalClicked();
    void onExitTableItemChanged(QTableWidgetItem* item);

private:
    void reloadFromProject();
    void rebuildMapDisplayModel();
    void rebuildStationList();
    void openStationInspector(const QString& stationId);
    void updateInspectorHeader(const StationLayout& layout);
    void updateCropActionButtons();
    void rebuildExitTable(const StationLayout& layout);

    ProjectConfig m_config;
    ProfilerModel m_displayModel;
    StationLayoutLibrary m_layoutLib;
    QHash<QString, QVector<StationLayout>> m_undoStacks;
    QString m_currentStationId;
    QString m_lastProjectFileStamp;

    QStackedWidget* m_stack = nullptr;

    // Page 0: Global Map
    QLabel* m_mapStatusLabel = nullptr;
    MapCanvas* m_mapCanvas = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QListWidget* m_stationList = nullptr;

    // Page 1: Single Station Geo Yard Inspector
    QComboBox* m_stationCombo = nullptr;
    QCheckBox* m_alignHorizCheck = nullptr;
    QCheckBox* m_showSignalsCheck = nullptr;
    QCheckBox* m_showExitsCheck = nullptr;
    QDoubleSpinBox* m_yStretchSpin = nullptr;
    QDoubleSpinBox* m_compressSpin = nullptr;
    QPushButton* m_cropBtn = nullptr;
    QPushButton* m_undoCropBtn = nullptr;
    QPushButton* m_restoreOrigBtn = nullptr;
    QWidget* m_cropBanner = nullptr;
    QLabel* m_cropBannerText = nullptr;
    QPushButton* m_confirmEraseBtn = nullptr;
    QPushButton* m_clearSelBtn = nullptr;
    QLabel* m_statsLabel = nullptr;
    StationGeoCanvas* m_geoCanvas = nullptr;
    QTableWidget* m_exitTable = nullptr;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_TAB_H
