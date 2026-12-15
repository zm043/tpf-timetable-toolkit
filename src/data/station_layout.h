#ifndef TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_H
#define TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_H

#include <QJsonObject>
#include <QMap>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QVector>

namespace tpft {

struct YardNode {
    qint64 id = 0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    int degree = 0;       // Total rail edges touching this node globally (>=3 is a switch)
    bool doubleSlip = false;
};

struct YardEdge {
    qint64 id = 0;
    qint64 n0 = 0;
    qint64 n1 = 0;
    double t0x = 0.0;
    double t0y = 0.0;
    double t1x = 0.0;
    double t1y = 0.0;
    double speedKmh = 0.0;
    bool catenary = false;
    bool isStation = false;
    int platformIdx = 0;   // >0: platform terminal #; 0 & isStation: pass-through mainline track
    int signalMask = 0;    // bit1=fwd signal, bit2=bwd signal
    bool hasWaypoint = false;
    QString ownerStationId;  // Source station owning this platform edge in a merged layout
};

struct YardExit {
    qint64 nodeId = 0;
    qint64 toStationId = 0;
    double distM = 0.0;
    QString toStationName;
    bool enabled = true;        // Manual switch: false hides/excludes this exit from platform scheduling
    int directionOverride = 0;  // 0=auto, 1=arrival-only, 2=departure-only
};

struct YardPlatformClaim {
    qint64 edgeId = 0;
    int platformIdx = 0;
    QString ownerStationId;
};

struct StationLayout {
    QString stationId;
    QString name;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    int platformCount = 0;
    int switchCount = 0;
    QVector<YardNode> nodes;
    QVector<YardEdge> edges;
    QVector<YardExit> exits;
    QVector<YardPlatformClaim> platformClaims;
    QStringList mergedSourceIds;
    QStringList mergedSourceNames;

    bool isMerged() const { return mergedSourceIds.size() >= 2; }

    // Principal platform axis unit vector (cosA, sinA), pointing generally left-to-right (+X)
    QPointF principalAxis() const;

    // Evaluate cubic Hermite spline point & derivative at t in [0, 1]
    static QPointF evalHermite(const QPointF& p0,
                               const QPointF& p1,
                               const QPointF& t0,
                               const QPointF& t1,
                               double t);
    static QPointF evalHermiteTangent(const QPointF& p0,
                                      const QPointF& p1,
                                      const QPointF& t0,
                                      const QPointF& t1,
                                      double t);

    // True if at least one station edge carries a valid game platform index (> 0)
    bool hasPlatformIndices() const;

    QJsonObject toJson() const;
    static StationLayout fromJson(const QJsonObject& obj);
};

struct StationLayoutLibrary {
    double throatRadiusM = 600.0;
    QMap<QString, StationLayout> stations;          // key = stationId (active/edited layouts)
    QMap<QString, StationLayout> originalStations;  // Uncropped originals and absorbed station backups

    QJsonObject toJson() const;
    static StationLayoutLibrary fromJson(const QJsonObject& obj);
};

// Build a merged layout with deterministic identity and source-specific platform ownership.
StationLayout buildMergedStationLayout(const QVector<StationLayout>& sources,
                                       const QString& mergedName);

// Restore absorbed stations from their original backups. Fails atomically if a backup is missing.
bool splitMergedStationLayout(StationLayoutLibrary& lib, const QString& mergedStationId);

// Merge newly loaded station layouts into an existing project library.
// - appendOnly == true: refresh changed layouts and merged hubs, preserve manual crops and
//   exit overrides, and prune deleted stations. Returns the count of additions and refreshes.
// - appendOnly == false: replace target entirely with incoming; returns count of stations after overwrite.
int mergeStationLayouts(StationLayoutLibrary& target,
                        const StationLayoutLibrary& incoming,
                        bool appendOnly);

// Parse station structures written by station_analyzer.lua (or future rail_profiler.lua) in .sav.lua
bool loadStationLayoutsFromSave(const QString& savLuaPath,
                                StationLayoutLibrary* outLib,
                                QString* errorMessage = nullptr);

// Silent auto-save / load under .tpft JSON key "stationLayouts"
StationLayoutLibrary loadStationLayoutsFromProject(const QString& projectFilePath);
bool saveStationLayoutsToProject(const QString& projectFilePath,
                                 const StationLayoutLibrary& lib,
                                 QString* errorMessage = nullptr);

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_H
