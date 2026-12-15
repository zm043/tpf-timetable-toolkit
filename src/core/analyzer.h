#ifndef TPF2_PROFILER_CORE_ANALYZER_H
#define TPF2_PROFILER_CORE_ANALYZER_H

#include "core/types.h"

#include <map>
#include <string>
#include <vector>

namespace tpf2 {

struct SegmentSpan {
    PassEvent fromEvent;
    PassEvent toEvent;
    std::string segmentId;
    bool dirtySignalStop = false;
    std::string dirtyReason;
};

// Accumulates cumulative track distance (suppressing terminus reversal position teleports)
// and detects station stops & symmetric non-stop passes (using frozenEdges when available,
// with 1-frame/elevation glitch filtering and pre-first-stop depot pull-out handling).
std::vector<PassEvent> detectPassEvents(
    TripRecord& trip,
    const std::map<std::string, NodeInfo>& nodes,
    IngestReport* report = nullptr);

// Slices a trip into clean atomic spans (discarding pre-first-stop pull-outs and red-light stops),
// clusters parallel tracks by mid-section overlap (edgeIds or perpendicular distance),
// and ingests segments + runProfiles into `graph`.
// Returns the ordered list of clean SegmentSpans (with resolved segmentIds) for calibration/route tracing.
std::vector<SegmentSpan> ingestTrip(
    NetworkGraph& graph,
    TripRecord& trip,
    bool useAsExpressBaseline = false,
    IngestReport* report = nullptr);

// Extracts ArrivalBlackBox and DepartureBlackBox for each clean stop span in `trip`
// (keyed by segmentId | trainType).
void calibrateStopsFromSpans(
    NetworkGraph& graph,
    const TripRecord& trip,
    const std::vector<SegmentSpan>& spans,
    double refPeakSpeedMs = 0.0);

// Fits TrainDynamics (flat accelCurve a(v), decelMs2, and slopeCoeff k_slope)
// using ONLY clean mainline samples strictly outside all calibrated station throats.
// Returns false with errorMsg if insufficient clean mainline data exists.
bool calibrateTrainDynamics(
    NetworkGraph& graph,
    const std::string& trainType,
    const std::vector<std::pair<const TripRecord*, std::vector<SegmentSpan>>>& calibrationTrips,
    std::string& errorMsg);

// Updates SegmentData.speedLimitEnvelope using fitted TrainDynamics (detecting where the train
// cruises steadily below maxSpeed despite positive expected flat+slope acceleration).
void refineSpeedLimitEnvelopes(
    NetworkGraph& graph,
    const TripRecord& expressTrip,
    const std::vector<SegmentSpan>& spans);

// Extracts directed PassThroughBlackBox throat speed profiles for consecutive clean non-stop
// pass-through spans (inSeg -> outSeg at shared intermediate station) using fitted TrainDynamics.
void calibratePassThroughBoxes(
    NetworkGraph& graph,
    const TripRecord& expressTrip,
    const std::vector<SegmentSpan>& spans);

}  // namespace tpf2

#endif  // TPF2_PROFILER_CORE_ANALYZER_H
