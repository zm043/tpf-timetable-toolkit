#ifndef TPF_TIMETABLE_TOOLKIT_PROJECT_MODEL_H
#define TPF_TIMETABLE_TOOLKIT_PROJECT_MODEL_H

#include "data/save_loader.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPair>
#include <QPointF>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace tpft {

struct ProjectSnapshotInfo {
    QString filePath;
    QString fileName;
    QDateTime timestamp;
    QString reason;
    qint64 sizeBytes = 0;
};

QString projectSnapshotDir(const QString& projectFilePath);
bool createProjectSnapshot(const QString& projectFilePath,
                           const QString& reason,
                           int maxKeep = 20,
                           QString* outSnapshotPath = nullptr,
                           QString* errorOut = nullptr);
QList<ProjectSnapshotInfo> listProjectSnapshots(const QString& projectFilePath);
bool restoreProjectSnapshot(const QString& projectFilePath,
                            const QString& snapshotPath,
                            QString* errorOut = nullptr);

struct StoredDepartureBox {
    bool valid = false;
    double exitDistAfterStationM = 0.0;
    double exitSpeedMs = 0.0;
    double internalTimeSec = 0.0;
    double doorAnimTimeSec = 0.0;
};

struct StoredArrivalBox {
    bool valid = false;
    double entryDistBeforeStationM = 0.0;
    double entrySpeedMs = 0.0;
    double internalTimeSec = 0.0;
};

struct StoredPassThroughBox {
    bool valid = false;
    double preDistM = 0.0;
    double postDistM = 0.0;
    QVector<QPair<double, double>> throatSpeedProfile;  // (signedOffsetM, speedMs)
};

struct StoredTrainDynamics {
    bool valid = false;
    double trainLengthM = 500.0;
    double maxSpeedMs = 0.0;
    double decelMs2 = 0.0;
    double slopeCoeff = 3.0;
    QVector<QPair<double, double>> accelCurve;  // (speedMs, accelMs2)
};

// A physical track corridor strictly between two stations/waypoints (no depot/stray tracks).
// Multiple parallel segments may exist between the same pair of stations (parallelIndex = 1, 2, ...).
struct PhysicalSegment {
    QString id;              // e.g. "seg_52614_52668_1"
    QString fromNodeId;      // canonical ordered: fromNodeId <= toNodeId
    QString toNodeId;
    int parallelIndex = 1;
    double lengthM = 0.0;
    double lengthFwdM = 0.0;  // directional track length fromNodeId -> toNodeId
    double lengthRevM = 0.0;  // directional track length toNodeId -> fromNodeId
    double maxSpeedKmh = 0.0;
    QVector<QPointF> polyline;        // world (x, y) primary track
    QVector<QPointF> returnPolyline;  // optional opposite-direction track when Up/Down split apart
    QVector<QPointF> polylineFwd;     // strictly fromNodeId -> toNodeId measured track polyline
    QVector<QPointF> polylineRev;     // strictly toNodeId -> fromNodeId measured track polyline
    QSet<int> midEdgeIds;             // TF2 track edge entity IDs for parallel matching
    // Directional elevation (localDistM, zM) & inferred speed limit (localDistM, maxSpeedMs)
    QVector<QPair<double, double>> zProfileFwd;
    QVector<QPair<double, double>> zProfileRev;
    QVector<QPair<double, double>> speedLimitFwd;
    QVector<QPair<double, double>> speedLimitRev;
};

// Per-ruler coverage status for one PhysicalSegment.
struct RulerSegmentData {
    bool hasBodyData = false;        // segment traversed under this ruler
    bool fromHasStop = false;        // stopped/arrived/departed at fromNodeId
    bool fromHasPassThrough = false; // non-stop pass-through observed at fromNodeId
    bool toHasStop = false;          // stopped/arrived/departed at toNodeId
    bool toHasPassThrough = false;   // non-stop pass-through observed at toNodeId
    double minRunTimeSec = 0.0;
    double stopToStopTimeSec = 0.0;  // 站站乐纯运行时分 (both ends stopped)
    double maxObservedSpeedKmh = 0.0;
    // Directional calibrated station throat black boxes
    StoredDepartureBox depFwd;  // depart fromNodeId -> toNodeId
    StoredArrivalBox arrFwd;    // arrive toNodeId from fromNodeId
    StoredDepartureBox depRev;  // depart toNodeId -> fromNodeId
    StoredArrivalBox arrRev;    // arrive fromNodeId from toNodeId
};

// Separated ruler (标尺): speed tier + first non-locomotive car name, user-renameable.
struct RulerProfile {
    QString id;              // e.g. "ruler_1"
    QString key;             // auto-matching signature: "<tierKmh>|<coachHint>"
    QString name;            // display name, e.g. "160km/h · YZ25G"
    bool isAutoNamed = true; // true until user renames it (UI gently recommends renaming)
    int speedTierKmh = 120;
    QString coachHint;
    double measuredDoorOpenSec = 0.0;   // 实测开门动画时长 (AT_TERMINAL doors=1 最短时长)
    double measuredDoorCloseSec = 0.0;  // 实测关门动画时长 (doors=0 至车轮动车)
    double customDoorOpenSec = -1.0;    // 用户手动调整覆盖值 (<0 表示使用实测值)
    double customDoorCloseSec = -1.0;   // 用户手动调整覆盖值 (<0 表示使用实测值)
    StoredTrainDynamics dynamics;  // Calibrated acceleration curve, braking decel, slope coeff

    double effectiveDoorOpenSec() const {
        return (customDoorOpenSec >= 0.0) ? customDoorOpenSec : measuredDoorOpenSec;
    }
    double effectiveDoorCloseSec() const {
        return (customDoorCloseSec >= 0.0) ? customDoorCloseSec : measuredDoorCloseSec;
    }
    bool hasCustomDoorAnim() const {
        return customDoorOpenSec >= 0.0 || customDoorCloseSec >= 0.0;
    }
    QMap<QString, RulerSegmentData> segments;  // keyed by PhysicalSegment::id
    // Exact junction pass-through pairs: canonical "segA|segB" (segA < segB) observed when a train
    // passes non-stop through a shared station directly from segA into segB.
    // Ensures A-B-C + D-B-E does NOT allow A-B(pass)-D!
    QSet<QString> passThroughPairs;

    // Directed non-stop pass-through throat speed envelopes keyed by "inSegId|fwd->outSegId|fwd"
    // (captures distinct turnout/curve speed limits per 4-way junction route).
    QMap<QString, StoredPassThroughBox> passThroughBoxes;

    static QString makeDirectedTransitionKey(const QString& inSegId, bool inFwd,
                                             const QString& outSegId, bool outFwd) {
        return inSegId + (inFwd ? QStringLiteral("|fwd->") : QStringLiteral("|rev->"))
             + outSegId + (outFwd ? QStringLiteral("|fwd") : QStringLiteral("|rev"));
    }

    static QString makeTransitionKey(const QString& segA, const QString& segB) {
        return (segA < segB) ? (segA + QLatin1Char('|') + segB) : (segB + QLatin1Char('|') + segA);
    }
    bool hasPassThroughTransition(const QString& segA, const QString& segB) const {
        return passThroughPairs.contains(makeTransitionKey(segA, segB));
    }
};

// Global user-defined named corridor/line (e.g. "沪宁线"), independent of rulers.
struct NamedCorridor {
    QString id;
    QString name;
    QStringList nodeIds;
    QStringList segmentIds;
};

// Per-vehicle-model measured or manually entered door open/close animation durations.
struct DoorAnimEntry {
    QString vehicleName;        // Display name (user-renameable, e.g. "CR400AF", "中国铁路25G")
    QString sourceVehicleName;  // Original auto-detected name preserved across renames for deduplication
    double peakSpeedKmh = 0.0;
    double doorOpenSec = 0.0;
    double doorCloseSec = 0.0;
    bool isManual = false;
};

// Complete persistent profiler workspace model stored inside .tpft JSON under "profiler".
struct ProfilerModel {
    MapInfo mapInfo;
    QMap<QString, StationNode> nodes;
    QMap<QString, PhysicalSegment> segments;
    QVector<RulerProfile> rulers;
    QVector<NamedCorridor> corridors;
    QSet<QString> importedTrackKeys;  // Tracks already imported from .sav.lua to detect newly added data

    // 3-tier partial-overlap corridor divergence thresholds (meters)
    double throatIgnoreM = 250.0;       // <= this: ignored as station throat spread
    double divergenceWarnMaxM = 500.0;  // (throatIgnoreM, this]: warning; > this: error & reject

    QString activeRulerId;

    bool hasValidMap() const { return mapInfo.isValid(); }
    const RulerProfile* findRuler(const QString& rulerId) const;
    RulerProfile* findRuler(const QString& rulerId);
    QStringList corridorNamesForSegment(const QString& segmentId) const;

    // Delete a physical segment and purge all ruler data & corridor references passing through it.
    bool deleteSegmentCascade(const QString& segmentId);
    // Delete only one ruler's data on a specific segment (keeps the physical segment & other rulers).
    bool deleteRulerSegmentData(const QString& rulerId, const QString& segmentId);
    // Remove any ruler that has no remaining segment data and repair activeRulerId.
    int pruneEmptyRulers();
    // Merge multiple rulers in priority order (orderedRulerIds[0] = highest priority; conflicts obey higher priority).
    bool mergeRulers(const QStringList& orderedRulerIds, const QString& mergedName);

    QJsonObject toJson() const;
    static ProfilerModel fromJson(const QJsonObject& obj);

    static bool saveToProjectFile(const QString& projectFilePath,
                                  const ProfilerModel& model,
                                  QString* errorMessage = nullptr);
    static bool loadFromProjectFile(const QString& projectFilePath,
                                    ProfilerModel* outModel,
                                    QString* errorMessage = nullptr);

    static QVector<DoorAnimEntry> loadDoorAnimLibrary(const QString& projectFilePath);
    static bool saveDoorAnimLibrary(const QString& projectFilePath,
                                    const QVector<DoorAnimEntry>& entries,
                                    QString* errorMessage = nullptr);
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_PROJECT_MODEL_H
