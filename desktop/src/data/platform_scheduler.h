#ifndef TPF_TIMETABLE_TOOLKIT_PLATFORM_SCHEDULER_H
#define TPF_TIMETABLE_TOOLKIT_PLATFORM_SCHEDULER_H

#include "data/project_model.h"
#include "data/station_layout.h"
#include "data/timetable_importer.h"

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace tpft {

// Display only. Negative track IDs remain unchanged in project files and route keys.
inline QString trackDisplayNumber(int id) {
    if (id >= 0) return QString::number(id);
    static constexpr struct { int value; const char* digits; } roman[] = {
        {1000,"M"},{900,"CM"},{500,"D"},{400,"CD"},{100,"C"},{90,"XC"},{50,"L"},
        {40,"XL"},{10,"X"},{9,"IX"},{5,"V"},{4,"IV"},{1,"I"}
    };
    QString result;
    int remaining = -id;
    for (const auto& part : roman) {
        while (remaining >= part.value) {
            result += QLatin1String(part.digits);
            remaining -= part.value;
        }
    }
    return result;
}

struct ThroatRouteResult {
    QVector<double> elevations;
    bool east = false;
    QSet<qint64> edgeIds;
    QSet<qint64> nodeIds;
    QVector<QPointF> orderedScenePath;  // Smooth polyline in aligned station scene coords (start -> end of train motion)
    QVector<QPointF> chordNodeUV;       // Ordered node UV points along throat (for exact 2D crossing checks)
    double parkWestU = -207.5;
    double parkEastU = 207.5;
    double zigzagM = 0.0;
    double lengthM = 0.0;
    int switchCount = 0;                // Total degree>=3 switch nodes passed
    int divergingSwitchCount = 0;       // Actual diverging/merging turnout transitions (0 = straight mainline)
    double routeScore = 0.0;            // Lower is straighter & cleaner
    int candidateRank = 0;              // 0 = straightest preferred route; >0 = fallback detour route
};

struct TimetableTrainVisit {
    QString trainName;
    QString lineName;         // Source line name from *_list.xlsx (optional)
    int arrSec = 0;           // [0, 3600) cyclic arrival second (train stops at platform at arrSec)
    int depSec = 0;           // [0, 3600) cyclic departure second (train departs platform at depSec)
    int durSec = 0;           // (dep - arr) mod 3600
    QString corridor;         // Primary/legacy corridor name (turnback stations)
    QString arrCorridor;      // Arrival direction / previous station name (falls back to corridor if empty)
    QString depCorridor;      // Departure direction / next station name (falls back to corridor if empty)
    QString arrNamedCorridor;       // Excel Col 6 on arrival row: Tab 1 NamedCorridor name for prevSt -> curSt
    QString depNamedCorridor;       // Excel Col 6 on next row: Tab 1 NamedCorridor name for curSt -> nextSt
    QString arrPhysicalSegmentId;   // Resolved PhysicalSegment::id at curSt for arrival
    QString depPhysicalSegmentId;   // Resolved PhysicalSegment::id at curSt for departure
    int protectedArrivalSec = 0;
    QStringList lineConnections; // Ordered physical segment pairs at this yard.
    QString originalArrStation, originalDepStation; // Never replace timetable neighbours with resolved exits.
    QString rawRoute;         // e.g. "镇江 → 南京 → 镇江"
    int assignedTrack = 1;    // >0: official platform #; <0: non-platform pass-through mainline track
    int arrRouteRank = 0;     // Chosen candidate route rank for arrival (0 = straightest)
    int depRouteRank = 0;     // Chosen candidate route rank for departure (0 = straightest)
    bool arrIsDetour = false; // True only when arrival uses a genuine conflict-avoidance parallel route
    bool depIsDetour = false; // True only when departure uses a genuine conflict-avoidance parallel route
    bool isPassThrough = false;  // True when arr == dep (0s non-stop pass-through)
    QString targetStationId;     // Optional source station ID restricting stopping tracks in a merged hub

    QString sourceFile, sourceSheet;
    int sourceRow = 0, closingRow = 0, stopPosition = 0;

    QString effectiveArrCorridor() const {
        return !arrCorridor.isEmpty() ? arrCorridor : corridor;
    }
    QString effectiveDepCorridor() const {
        return !depCorridor.isEmpty() ? depCorridor : corridor;
    }
};

struct TimelineStepEvent {
    int timeSec = 0;            // Nominal timetable timestamp (arrival stop or departure start)
    double halfBeforeSec = 60.0;  // Arrival occupies [arr - D, arr + M] -> halfBefore=D, halfAfter=M
    double halfAfterSec = 0.0;    // Departure occupies [dep - M, dep + D] -> halfBefore=M, halfAfter=D
    bool isArrival = true;
    int visitIndex = -1;
    QString trainName;
    int trackIdx = 7;
    QString corridor;
    QString physicalSegmentId;
    int routeRank = 0;          // 0 = straightest preferred route, >0 = fallback detour route
    bool isDetour = false;      // True only when using a genuine conflict-avoidance parallel route
    QVector<int> pairedEventIndices;       // Physically conflicting events (shared switch/edge/2D crossing)
    QVector<int> overlappingEventIndices;  // All events whose physical throat occupancy [start, end] overlaps
    bool hasCrossingConflict = false;      // Solvable throat route conflict (different exits or same track)
    bool hasTimetableExitConflict = false; // Inherent timetable same-corridor same-direction overlap (< D)
    QString throatStatus;
};

struct ScheduledMotionItem {
    int eventIndex = -1;
    double startSec = 0.0;    // Unwrapped start time in cluster/slice timeline
    double nominalSec = 0.0;  // Unwrapped nominal timestamp
    double endSec = 0.0;      // Unwrapped end time in cluster/slice timeline
};

struct EventCluster {
    int clusterIndex = 0;
    double startSec = 0.0;  // Normalized into [0, 3600)
    double endSec = 0.0;    // >= startSec; may exceed 3600 when wrapping across 00:00
    QVector<ScheduledMotionItem> items;
    bool hasCrossingConflict = false;
};

struct PlaybackSlice {
    bool isFocusedEvent = false;
    int clusterIndex = -1;
    int focusedEventIndex = -1;
    double startSec = 0.0;  // Normalized into [0, 3600)
    double endSec = 0.0;    // >= startSec; may exceed 3600 when wrapping across 00:00
    QVector<ScheduledMotionItem> items;
    bool hasCrossingConflict = false;
};

struct StationTrackInfo {
    int trackIdx1Based = 1;           // >0: platform terminal #; <0: non-platform pass-through mainline
    bool isPassThroughMainline = false;
    double vMean = 0.0;
    double westU = -273.0;
    double eastU = 273.0;
    qint64 westBoundaryNodeId = 0;
    qint64 eastBoundaryNodeId = 0;
    QSet<qint64> edgeIds;
    QString ownerStationId;        // Source station owning this platform in a merged hub
    int rawPlatformIdx1Based = 1;  // Original in-game terminal number within the owning station
};

struct MainlineView {
    QString corridor;
    QString segment;
    bool arrival = false;
    bool manual = false;
    bool fullTrack = false;
    QVector<int> reachable;
    QVector<int> selected;
    QVector<QVector<QPointF>> lines;
    QVector<QPointF> cuts;
    QString key() const {
        return (arrival ? QStringLiteral("A|") : QStringLiteral("D|")) + segment + "|" + corridor;
    }
};

struct ThroughMovement {
    QString key, label, side, line;
    QVector<int> reachable;
    int selected = 0;
};

struct PlatformSolveStats {
    QVector<ThroughMovement> movements;
    QStringList review;
    QString signature;
    QVector<MainlineView> mainlines;
    int usedTrackCount = 0;
    int throatConflictCount = 0;         // Solvable physical throat route conflicts remaining
    int timetableExitConflictCount = 0;  // Inherent same-corridor same-direction overlaps (< throatOccSec)
    int totalDivergingSwitches = 0;      // Sum of diverging switches across all visits (arr + dep)
    int detourRouteCount = 0;            // Number of events forced to use genuine conflict-avoidance parallel route
    int effectiveThroatOccSec = 40;      // Actual throat occupancy used (may compress if hard-locked)
    int effectiveThroatMarginSec = 5;    // Actual throat margin used (may drop to 0 if hard-locked)
    int compressedPlatformPairCount = 0; // Pairs whose same-platform gap was locally compressed (15s..headwaySec)
    int minCompressedPlatformGapSec = 0; // Minimum actual gap among compressed platform pairs (0 if none)
    QStringList conflictDetails;         // Explicit human-readable list of any remaining conflicts
    QStringList compressionNotes;        // Explicit human-readable list of any platform/throat compressions
};

struct TrajectoryExitHint {
    QString corridorName;
    QSet<qint64> arrExitNodeIds;  // Exit nodes matched by measured incoming trajectory polylines
    QSet<qint64> depExitNodeIds;  // Exit nodes matched by measured outgoing trajectory polylines
};

// Match measured physical segment polylines (from ProfilerTab) against a station's exits
// so multi-track corridors (e.g. 4-track parallel Kunshan at Shanghai) can identify which
// exact inner/outer tracks real trains use without guessing.
QHash<QString, TrajectoryExitHint> buildTrajectoryExitHints(const StationLayout& layout,
                                                            const QMap<QString, PhysicalSegment>& segments,
                                                            double matchToleranceM = 3.0);

// Build per-PhysicalSegment directional exit hints for a station (key = "seg:<segmentId>").
// Matches each segment's polylines (preferring polylineFwd/polylineRev, fallback to polyline/returnPolyline)
// to station exits within matchToleranceM, forms an exit pair {eA, eB}, and applies geometric tangent
// + leftHandRunning to assign arrival vs departure.
QHash<QString, TrajectoryExitHint> buildSegmentExitHints(
    const StationLayout& layout,
    const QMap<QString, PhysicalSegment>& segments,
    bool leftHandRunning = true,
    double matchToleranceM = 15.0);

struct LoadedScheduleLine {
    QString lineName;
    QString sourceSummary;
    int stopCount = 0;
    int trainGroupCount = 0;
    QStringList stationNames;
    QHash<QString, QVector<TimetableTrainVisit>> visitsByStation;
};

struct MultiLineScheduleLoadResult {
    bool ok = false;
    QString listFilePath;
    QVector<LoadedScheduleLine> lines;
    QStringList warnings;
    QString errorMessage;
};

// Load all configured timetable lines with valid stop data from <prefix>_list.xlsx in TimetableImportConfig::workDir.
MultiLineScheduleLoadResult loadScheduleLinesFromImportConfig(
    GameVersion gameVersion,
    const TimetableImportConfig& cfg,
    const ProfilerModel* profilerModel = nullptr);

// Load all Nanjing station turnback/stop visits from a timetable .xlsx (skips *Z unused sheets)
bool loadNanjingTimetableFromXlsx(const QString& xlsxPath,
                                  QVector<TimetableTrainVisit>* outVisits,
                                  QString* errorMessage = nullptr);

// Extract official station platforms (or geometric tracks for legacy scans) from a scanned StationLayout
QVector<StationTrackInfo> extractStationTracks(const StationLayout& layout);

// Extract non-platform pass-through mainline tracks (isStation && platformIdx == 0) with negative IDs (-1, -2, ...)
QVector<StationTrackInfo> extractPassThroughMainlines(const StationLayout& layout);

// Enumerate and rank candidate tangent-smooth physical routes (Rank 0 = straightest, fewest diverging switches)
QVector<ThroatRouteResult> computeCandidateThroatRoutes(const StationLayout& layout,
                                                        const QVector<StationTrackInfo>& tracks,
                                                        int trackIdx1Based,
                                                        const QString& corridor,
                                                        bool isArrival,
                                                        int maxCandidates = 6,
                                                        bool leftHandRunning = true,
                                                        const QHash<QString, TrajectoryExitHint>* trajectoryHints = nullptr,
                                                        const QString& physicalSegmentId = QString());

// Return the specific ranked physical route (default rank 0 = straightest)
ThroatRouteResult computeThroatRoute(const StationLayout& layout,
                                     const QVector<StationTrackInfo>& tracks,
                                     int trackIdx1Based,
                                     const QString& corridor,
                                     bool isArrival,
                                     int candidateRank = 0,
                                     bool leftHandRunning = true,
                                     const QHash<QString, TrajectoryExitHint>* trajectoryHints = nullptr,
                                     const QString& physicalSegmentId = QString());

// Exact physical route conflict test (shared node, shared edge, or 2D geometric crossing)
bool throatRoutesPhysicallyConflict(const ThroatRouteResult& a, const ThroatRouteResult& b);

// Resolve a timetable's prev/next station name (which may skip intermediate non-stop stations
// or refer to a passenger/freight sibling at the same modular hub) into the exact physical
// exit `toStationName` on `currentStationId` using the full-network station-exit graph.
// Returns empty string when unreachable (never guesses silently).
QString resolveExitCorridorViaNetwork(const StationLayoutLibrary& layoutLib,
                                      const QString& currentStationId,
                                      const QString& targetStationName);

// Return all distinct physical exit `toStationName`s on `currentStationId` that can reach
// `targetStationName` in the station-exit graph, ordered by shortest path distance.
// Used when a multi-yard hub (e.g. Zhenjiang HSR + conventional) has one exit directly named
// "南京" on the HSR yard and another via "宝华" on the conventional yard.
QStringList resolveExitCorridorsViaNetwork(const StationLayoutLibrary& layoutLib,
                                           const QString& currentStationId,
                                           const QString& targetStationName);

// Resolve both arrCorridor and depCorridor for every visit at `currentStationId`, picking the
// shortest network-reachable exit pair (arrExit, depExit) that actually shares at least one
// physically reachable platform on `currentStationId` (handles multi-yard hubs like Zhenjiang).
void resolveVisitCorridorsViaNetwork(const StationLayoutLibrary& layoutLib,
                                     const QString& currentStationId,
                                     const QVector<StationTrackInfo>& tracks,
                                     QVector<TimetableTrainVisit>* visits,
                                     bool leftHandRunning = true,
                                     const ProfilerModel* profilerModel = nullptr,
                                     QStringList* outErrors = nullptr);

struct StationTrackRule {
    QString arrCorridor;        // Empty = any arrival direction; otherwise matched against effectiveArrCorridor
    QString depCorridor;        // Empty = any departure direction; otherwise matched against effectiveDepCorridor
    int trainFilter = 0;        // 0 = all, 1 = pass-through only, 2 = stopping only
    int action = 0;             // 0 = prefer, 1 = restrict (only), 2 = forbid
    QVector<int> trackIndices;  // 1-based platform indices (or negative pass-through mainline indices)
};

enum class ThroughMode { Automatic, StationWide, PerMovement };

struct StationScheduleRules {
    ThroughMode throughMode = ThroughMode::Automatic;
    QVector<StationTrackRule> rules;
    // Per-visit manual track lock: key = makeVisitLockKey(v) -> assigned track index (>0 platform, <0 mainline)
    QMap<QString, int> lockedVisitTracks;

    QSet<QString> noThroughMainline; // Direction keys, independent of actual route reservations.
    QMap<QString, int> mainlineTracks;
    QMap<QString, int> throughTracks; // LR/RL or a directed pair of physical legs.
    QString confirmedSignature;
    QString trackSignature;
    bool isEmpty() const { return throughMode == ThroughMode::Automatic && rules.isEmpty() && lockedVisitTracks.isEmpty() && mainlineTracks.isEmpty() && noThroughMainline.isEmpty() && throughTracks.isEmpty() && confirmedSignature.isEmpty(); }
    QJsonObject toJson() const;
    static StationScheduleRules fromJson(const QJsonObject& obj);
};

QString makeVisitLockKey(const TimetableTrainVisit& v);
QMap<QString, StationScheduleRules> loadStationScheduleRulesFromJson(const QJsonObject& root);
bool saveStationScheduleRulesToProjectFile(const QString& projectFilePath,
                                           const QMap<QString, StationScheduleRules>& rulesByStation,
                                           QString* errorMessage = nullptr);

// General-purpose physical platform solver for ANY scanned station layout (east and/or west throats).
bool solveStationPlatforms(const StationLayout& layout,
                           const QVector<StationTrackInfo>& tracks,
                           QVector<TimetableTrainVisit>* visits,
                           int headwaySec,
                           int throatOccSec,
                           int throatMarginSec = 0,
                           PlatformSolveStats* outStats = nullptr,
                           QString* errorMessage = nullptr,
                           bool leftHandRunning = true,
                           const QHash<QString, TrajectoryExitHint>* trajectoryHints = nullptr,
                           const StationScheduleRules* stationRules = nullptr,
                           int passDepOccSec = -1);

// Live physical conflict re-check for manual platform overrides (does NOT reassign other visits' tracks).
// Re-selects optimal throat route ranks for the current assignedTrack of each visit and reports
// platform overlap, throat conflicts, and timetable exit conflicts in outStats & outEvents.
void evaluateManualStationSchedule(const StationLayout& layout,
                                   const QVector<StationTrackInfo>& tracks,
                                   QVector<TimetableTrainVisit>* visits,
                                   int headwaySec,
                                   int throatOccSec,
                                   int throatMarginSec,
                                   bool leftHandRunning,
                                   const QHash<QString, TrajectoryExitHint>* trajectoryHints,
                                   QVector<TimelineStepEvent>* outEvents,
                                   PlatformSolveStats* outStats,
                                   int passDepOccSec = -1,
                                   const StationScheduleRules* rules = nullptr);

// Solve compact, straightest-route, zero-physical-conflict platform assignment on real scanned Nanjing layout.
// Uses exact physical occupancy intervals:
//   Arrival   = [arrSec - throatOccSec, arrSec + throatMarginSec]
//   Departure = [depSec - throatMarginSec, depSec + throatOccSec]
bool solveNanjingPlatforms(const StationLayout& layout,
                           const QVector<StationTrackInfo>& tracks,
                           QVector<TimetableTrainVisit>* visits,
                           int headwaySec,
                           int throatOccSec,
                           int throatMarginSec = 0,
                           PlatformSolveStats* outStats = nullptr,
                           QString* errorMessage = nullptr);

// Build chronological arrival/departure event list with exact physical
// [arr - D, arr + M] / [dep - M, dep + D] intervals and real physical route conflict checks
QVector<TimelineStepEvent> buildChronologicalEvents(const StationLayout& layout,
                                                    const QVector<StationTrackInfo>& tracks,
                                                    const QVector<TimetableTrainVisit>& visits,
                                                    int throatOccSec,
                                                    int throatMarginSec = 0,
                                                    bool leftHandRunning = true,
                                                    const QHash<QString, TrajectoryExitHint>* trajectoryHints = nullptr,
                                                    int passDepOccSec = -1);

// Merge overlapping/chained events into contiguous circular timeline blocks for the progress bar
QVector<EventCluster> buildEventClusters(const QVector<TimelineStepEvent>& events);

// Build a playback slice covering an entire merged timeline cluster
PlaybackSlice buildClusterSlice(const EventCluster& cluster);

// Build a focused playback slice covering ONLY eventIndex and events directly overlapping it in time
PlaybackSlice buildFocusedEventSlice(const QVector<TimelineStepEvent>& events,
                                     int eventIndex,
                                     int parentClusterIndex = -1);

// Natural alphabetical list of unique train names (e.g. 1201, K33, K37, K109, T1, T3, Z1, Z111)
QStringList sortedUniqueTrainNames(const QVector<TimetableTrainVisit>& visits);

// Assign one deterministic, globally unified, high-contrast color per unique trainName
QHash<QString, QColor> buildTrainColorMap(const QVector<TimetableTrainVisit>& visits,
                                          int throatOccSec);

QString formatCyclicSec(int sec);
QString formatCyclicDoubleSec(double sec);

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_PLATFORM_SCHEDULER_H
