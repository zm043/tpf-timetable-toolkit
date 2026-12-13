#ifndef TPF_TIMETABLE_TOOLKIT_DOOR_ANIM_TAB_H
#define TPF_TIMETABLE_TOOLKIT_DOOR_ANIM_TAB_H

#include "data/project_model.h"
#include "data/save_loader.h"
#include "project/project_config.h"

#include <QJsonObject>
#include <QVector>
#include <QWidget>

class QLabel;
class QTableWidget;
class QTableWidgetItem;

namespace tpft {

class DoorAnimTab : public QWidget {
    Q_OBJECT

public:
    explicit DoorAnimTab(const ProjectConfig& config,
                         const QJsonObject* preloadedRoot = nullptr,
                         QWidget* parent = nullptr);

    // Extracts valid door open/close animation durations from recorded tracks and persists
    // them into the project's doorAnimLibrary, deduplicating by preserved sourceVehicleName.
    static bool collectDoorAnimsFromTracks(const QString& projectFilePath,
                                           const QVector<RecordedTrack>& tracks,
                                           int* outAdded = nullptr,
                                           int* outUpdated = nullptr,
                                           int* outSkippedExisting = nullptr);

    // Extracts valid measured door open/close durations from rulers stored in the .tpft project.
    static bool collectDoorAnimsFromProjectRulers(const QString& projectFilePath,
                                                  int* outAdded = nullptr,
                                                  int* outUpdated = nullptr,
                                                  int* outSkippedExisting = nullptr);

public slots:
    void reloadFromProject();

private slots:
    void onScanFromSaveClicked();
    void onAddManualClicked();
    void onDeleteSelectedClicked();
    void onTableItemChanged(QTableWidgetItem* item);

private:
    void loadLibrary(const QJsonObject* preloadedRoot = nullptr);
    void persistLibrary();
    void refreshTable();

    ProjectConfig m_config;
    QVector<DoorAnimEntry> m_entries;

    QTableWidget* m_table = nullptr;
    QLabel* m_statusLabel = nullptr;
    bool m_updatingTable = false;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_DOOR_ANIM_TAB_H
