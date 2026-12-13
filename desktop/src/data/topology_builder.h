#ifndef TPF_TIMETABLE_TOOLKIT_TOPOLOGY_BUILDER_H
#define TPF_TIMETABLE_TOOLKIT_TOPOLOGY_BUILDER_H

#include "data/project_model.h"
#include "data/save_loader.h"

#include <QString>
#include <QVector>

namespace tpf2 {
using RawTrack = tpft::RecordedTrack;
}

namespace tpft {

using SaveNode = StationNode;

struct ObsoleteDirectSegmentCandidate {
    QString segmentId;
    QString nodeAId;
    QString nodeBId;
    QString nodeAName;
    QString nodeBName;
    QString viaStationName;
};

struct SaveImportPreview {
    int removedNodeCount = 0;
    QStringList removedNodeNames;
    int stitchedSegmentCount = 0;
    int removedSegmentCount = 0;
    QStringList removedSegmentDescriptions;
    int newTrackCount = 0;
    int predictedNewSegments = 0;
    int predictedUpdatedSegments = 0;
    QStringList predictedNewSegmentDescriptions;
    QStringList predictedUpdatedSegmentDescriptions;
    int splitSegmentCount = 0;
    QStringList splitSegmentDescriptions;
    QList<ObsoleteDirectSegmentCandidate> obsoleteDirectCandidates;
};

struct MergeSaveOptions {
    bool overwriteMatchedSegments = false;
    QStringList obsoleteDirectSegmentIdsToRemove;
};

SaveImportPreview previewSaveImportChanges(
    const ProfilerModel& model,
    const QList<SaveNode>& currentSaveNodes,
    const QList<tpf2::RawTrack>& tracksToImport);

struct WaypointSplitSummary {
    int splitCount = 0;
    QStringList descriptions;
};

// Losslessly split existing physical segments when a recognized '#' waypoint lies directly on them.
// Preserves all rulers' data, speed/elevation envelopes, outer throat black boxes, passThroughPairs,
// passThroughBoxes, and NamedCorridor references without requiring re-recording.
WaypointSplitSummary splitSegmentsByWaypoints(ProfilerModel& model,
                                              double maxSnapDistM = 4.2);

// Merge geometrically overlapping parallel segments with a shared waypoint endpoint.
// Preserves ruler coverage, directed throat boxes, and named corridor references.
// Returns the number of duplicate physical segments removed.
int mergeOverlappingWaypointSegments(ProfilerModel& model);

enum class DivergenceSeverity {
    None = 0,
    Warning = 1,  // (throatIgnoreM, divergenceWarnMaxM]: ask user to confirm
    Error = 2,    // > divergenceWarnMaxM: strictly reject conflicting segment
};

struct DivergenceIssue {
    DivergenceSeverity severity = DivergenceSeverity::Warning;
    QString existingSegmentId;
    QString fromStationName;
    QString toStationName;
    QString trackLabel;
    double overlapPercent = 0.0;
    double maxDivergentSpanM = 0.0;
    QString message;
};

struct MergeOptions {
    bool allowDivergenceWarnings = false;     // When false, Tier-2 warnings are reported without mutating model
    bool onlyUpdateExistingSegments = false;  // When true, never creates new segments (safe upgrade for old .tpft)
    bool onlyUpdateExistingRulers = false;    // When true, never creates new rulers (safe upgrade for old .tpft)
};

struct ImportMergeSummary {
    int newSegmentsAdded = 0;
    int existingSegmentsUpdated = 0;
    int newRulersCreated = 0;
    int totalTraversalsMerged = 0;
    int rulersCalibrated = 0;
    bool abortedForConfirmation = false;
    QVector<DivergenceIssue> warnings;
    QVector<DivergenceIssue> errors;
};

struct PruneObsoleteSummary {
    int removedNodeCount = 0;
    int removedSegmentCount = 0;
    int stitchedSegmentCount = 0;
    QStringList removedNodeNames;
};

// Plan B sync: removes any historical/deleted stations, legacy non-rail stops, or waypoints
// no longer present in validNodes, along with any segments & ruler data referencing them.
PruneObsoleteSummary pruneObsoleteNodesAndSegments(ProfilerModel& model,
                                                   const QMap<QString, StationNode>& validNodes);

// Deterministic signature for a RecordedTrack to detect incremental newly added recordings.
QString makeTrackKey(const RecordedTrack& track);

// Filters saveData.tracks to only tracks whose makeTrackKey is not in model.importedTrackKeys.
SaveMapData filterNewTracks(const SaveMapData& saveData, const ProfilerModel& model);

// Strictly extracts station/waypoint-to-station/waypoint segments from SaveMapData
// (discarding any depot/stray runs outside stations), checks 3-tier partial-overlap divergence,
// calibrates TrainDynamics / ArrivalBlackBox / DepartureBlackBox / speedLimitEnvelope,
// and merges them into ProfilerModel.
ImportMergeSummary mergeSaveDataIntoModel(const SaveMapData& saveData,
                                          ProfilerModel& model,
                                          const MergeOptions& mergeOptions = MergeOptions{},
                                          const MergeSaveOptions& options = MergeSaveOptions{});

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_TOPOLOGY_BUILDER_H
