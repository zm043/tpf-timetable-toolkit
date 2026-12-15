#ifndef TPF_TIMETABLE_TOOLKIT_SAVE_LOADER_H
#define TPF_TIMETABLE_TOOLKIT_SAVE_LOADER_H

#include <QMap>
#include <QPointF>
#include <QString>
#include <QVector>

namespace tpft {

struct MapInfo {
    double minX = 0.0;
    double maxX = 0.0;
    double minY = 0.0;
    double maxY = 0.0;
    double widthM = 0.0;
    double heightM = 0.0;
    double aspectRatio = 1.0;

    bool isValid() const {
        return widthM > 10.0 && heightM > 10.0 && maxX > minX && maxY > minY;
    }

    QString formatRatioText() const;
};

struct WaypointAnchor {
    QString sourceId;
    QString sourceName;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct StationNode {
    QString id;
    QString name;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    bool isWaypoint = false;
    QVector<WaypointAnchor> mergedAnchors;

    QString constructionId; // Empty for legacy saves or multi-construction groups
    QString railKind;       // passenger, cargo or unknown
    bool isMergedWaypoint() const { return isWaypoint && mergedAnchors.size() >= 2; }
};

struct LineMeta {
    QString id;
    QString name;
    QVector<QString> stopNodeIds;
};

struct TrajectoryPoint {
    double timeSec = 0.0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double speedMs = 0.0;
    int state = 0;
    bool doorsOpen = false;
    int stopIndex = 0;
    int lineId = 0;
    int inStationGroupId = 0;
    int edgeEntityId = 0;
    int terminalGroup = 0; // Recording-time stop, independent of subsequent line edits
    int trackGroup = 0;    // Unique terminal-edge evidence, if available
    bool doorDirty = false;  // true if boarding/alighting or Timetables manualDeparture occurred during this stop
};

struct RecordedTrack {
    int sessionIndex = 0;  // 1-based index into ["rail_profiler.lua"].sessions
    QString sessionLabel;
    QString vehicleId;
    QString vehicleName;
    QString firstCoachName;
    QString lineId;
    QString lineName;
    QVector<TrajectoryPoint> points;
};

struct SaveMapData {
    bool ok = false;
    QString errorMessage;

    MapInfo mapInfo;
    QMap<QString, StationNode> nodes;
    QMap<QString, LineMeta> lines;
    QVector<RecordedTrack> tracks;
};

struct MergedWaypointGroup {
    QString canonicalId;        // 主节点 ID
    QString displayName;        // 去掉前缀后的名称（如 "常淮线路所"）
    QStringList rawNodeIds;     // 合并进来的所有原始路径点 ID（1 个或 2+ 个）
    QStringList rawNames;       // 合并前的原始名称
    double maxPairDistM = 0.0;  // 组内最大点距（米）
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct WaypointFilterReport {
    QString prefix;
    double mergeRadiusM = 15.0;
    int totalRawWaypoints = 0;
    int ignoredNoPrefixCount = 0;
    QStringList ignoredSampleNames;
    QVector<MergedWaypointGroup> mergedGroups;
};

SaveMapData loadSaveMapData(const QString& savLuaPath);

// Filter waypoints in SaveMapData by prefix (only waypoints starting with `prefix` are kept;
// empty prefix keeps all waypoints) and merge same-name waypoints within `mergeRadiusM` (default 15m)
// into a single canonical StationNode, remapping LineMeta::stopNodeIds accordingly.
WaypointFilterReport filterAndMergeSaveWaypoints(SaveMapData* data,
                                                 const QString& prefix,
                                                 double mergeRadiusM = 15.0);

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_SAVE_LOADER_H
