#ifndef TPF2_PROFILER_CORE_TYPES_H
#define TPF2_PROFILER_CORE_TYPES_H

#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace tpf2 {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    double dist2D(const Vec3& other) const {
        const double dx = x - other.x;
        const double dy = y - other.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    double dist3D(const Vec3& other) const {
        const double dx = x - other.x;
        const double dy = y - other.y;
        const double dz = z - other.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }
};

struct NodeInfo {
    std::string id;
    std::string name;
    Vec3 pos;
    bool isWaypoint = false;
    // Physical 3D anchors for merged multi-track / grade-separated waypoints
    // (empty means use `pos` directly).
    std::vector<Vec3> extraAnchors;
};

enum class VehicleState {
    EN_ROUTE = 1,
    AT_TERMINAL = 2
};

struct TelemetrySample {
    double timeSec = 0.0;
    Vec3 pos;
    double speedMs = 0.0;
    VehicleState state = VehicleState::EN_ROUTE;
    bool doorsOpen = false;
    int stopIndex = 0;
    int lineId = 0;
    int inStationGroupId = 0;  // non-zero when vehicle is on station's frozenEdges
    int edgeEntityId = 0;      // optional physical track edge entity ID
    bool doorDirty = false;    // true if boarding/alighting or manualDeparture occurred at stop

    // Populated during analysis: cumulative track distance from trip start (m).
    double cumDistM = 0.0;
};

struct LineInfo {
    std::string id;
    std::string name;
    std::vector<std::string> stopNodeIds;
};

struct TripRecord {
    std::string tripId;
    std::string lineName;
    std::string trainType;
    double trainLengthM = 500.0;
    bool isExpressBaseline = false;
    std::vector<TelemetrySample> samples;
};

// Automatically detected station stop or non-stop pass / waypoint crossing.
struct PassEvent {
    std::string nodeId;
    std::string nodeName;
    bool isWaypoint = false;
    bool isStop = false;
    bool doorDirty = false;  // true if stop had boarding/alighting or Timetables hold

    // Timestamps in simulation seconds.
    // For stops:
    //   arrivalTimeSec   = moment state enters AT_TERMINAL
    //   departureTimeSec = moment doorsOpen changes true -> false (Timetables Mod convention)
    //   wheelMoveTimeSec = moment state changes AT_TERMINAL -> EN_ROUTE
    // For non-stop passes (via frozenEdges):
    //   all three equal the symmetric center time 0.5 * (t_enter + t_exit).
    double arrivalTimeSec = 0.0;
    double departureTimeSec = 0.0;
    double wheelMoveTimeSec = 0.0;

    double passSpeedMs = 0.0;
    double cumDistM = 0.0;
    size_t enterSampleIdx = 0;
    size_t exitSampleIdx = 0;
    size_t arrivalSampleIdx = 0;
    size_t departureSampleIdx = 0;
    size_t wheelMoveSampleIdx = 0;
};

struct SpeedPoint {
    double distM = 0.0;
    double speedMs = 0.0;
    double timeSec = 0.0;
    Vec3 pos;
};

// Pure physical track segment between two consecutive nodes (decoupled from any specific train type).
// Multiple parallel SegmentData instances may share the same (fromId, toId) pair in a multi-graph.
struct SegmentData {
    std::string segmentId;  // e.g. "219867->204651#1"
    std::string fromId;
    std::string toId;
    double lengthM = 0.0;

    // Downsampled world coordinates for rendering the track network in Qt QGraphicsView.
    std::vector<Vec3> polyline;

    // Elevation profile (localDistM, zM) for slope-aware physics integration.
    std::vector<std::pair<double, double>> zProfile;

    // Mid-section track edge IDs (when available) for 100% exact parallel-track disambiguation.
    std::set<int> midEdgeIds;

    // Inferred static track speed limit envelope (localDistM, maxSpeedMs) outside station throats.
    std::vector<std::pair<double, double>> speedLimitEnvelope;

    // Marks whether this segment has ever been traversed non-stop at both ends (pure pass-through).
    // Terminal-only segments keep hasNonStopPass == false so the UI can render them distinctly.
    bool hasNonStopPass = false;
    bool startEverPassed = false;
    bool endEverPassed = false;
};

// Train-specific baseline run data on a physical segment (separated from SegmentData).
struct SegmentRunProfile {
    std::string segmentId;
    std::string trainType;
    double basePassTimeSec = 0.0;
    std::vector<SpeedPoint> speedProfile;
};

// Encapsulates the station entry throat on a specific segment & trainType.
struct ArrivalBlackBox {
    std::string segmentId;
    std::string stationId;
    std::string trainType;
    double entryDistBeforeStationM = 0.0;  // s_in
    double entrySpeedMs = 0.0;             // v_in
    double internalTimeSec = 0.0;          // T_in from s_in to AT_TERMINAL
};

// Encapsulates door-closing animation + departure throat + tail clearance on a specific segment & trainType.
struct DepartureBlackBox {
    std::string segmentId;
    std::string stationId;
    std::string trainType;
    double exitDistAfterStationM = 0.0;    // s_out
    double exitSpeedMs = 0.0;              // v_out
    double internalTimeSec = 0.0;          // T_out from doorsOpen(false) to s_out
    double doorAnimTimeSec = 0.0;          // doorsOpen(false) -> wheels moving
};

 // Encapsulates the non-stop pass-through throat speed envelope around an intermediate station
 // for a specific directed transition: inSegmentId -> outSegmentId & trainType.
 // Offsets in throatSpeedProfile are signed distances (m) relative to station center ([-preDistM, +postDistM]).
struct PassThroughBlackBox {
    std::string inSegmentId;
    std::string outSegmentId;
    std::string stationId;
    std::string trainType;
    double preDistM = 0.0;
    double postDistM = 0.0;
    std::vector<std::pair<double, double>> throatSpeedProfile;
};

struct AccelBin {
    double speedMs = 0.0;
    double accelMs2 = 0.0;
};

struct TrainDynamics {
    std::string trainType;
    double trainLengthM = 500.0;
    double maxSpeedMs = 0.0;
    double decelMs2 = 0.0;
    double slopeCoeff = 3.0;  // k_slope fitted from (a_flat(v) - a_actual) / grade
    std::vector<AccelBin> accelCurve;

    double getAccel(double speedMs) const {
        if (accelCurve.empty()) {
            return 0.0;
        }
        if (speedMs <= accelCurve.front().speedMs) {
            return accelCurve.front().accelMs2;
        }
        if (speedMs >= accelCurve.back().speedMs) {
            return accelCurve.back().accelMs2;
        }
        for (size_t i = 0; i + 1 < accelCurve.size(); ++i) {
            const auto& a = accelCurve[i];
            const auto& b = accelCurve[i + 1];
            if (speedMs >= a.speedMs && speedMs <= b.speedMs) {
                const double t = (speedMs - a.speedMs) / std::max(1e-6, b.speedMs - a.speedMs);
                return a.accelMs2 + t * (b.accelMs2 - a.accelMs2);
            }
        }
        return accelCurve.back().accelMs2;
    }
};

enum class DiagLevel {
    INFO = 0,
    WARNING = 1,
    ERROR = 2
};

struct DiagnosticItem {
    DiagLevel level = DiagLevel::INFO;
    std::string tripId;
    std::string context;
    double timeSec = 0.0;
    std::string message;
};

struct IngestReport {
    int rawEvents = 0;
    int filteredGlitches = 0;
    int discardedPreFirstStop = 0;
    int discardedSignalStops = 0;
    int mergedSegments = 0;
    int createdParallelSegments = 0;
    std::vector<DiagnosticItem> diagnostics;
};

struct NetworkGraph {
    std::map<std::string, NodeInfo> nodes;
    std::map<std::string, LineInfo> lines;

    // Multi-graph segments keyed by unique segmentId (e.g. "A->B#1", "A->B#2").
    std::map<std::string, SegmentData> segments;

    // Index from (fromId, toId) -> list of parallel segmentIds.
    std::map<std::string, std::vector<std::string>> pairToSegmentIds;

    // Separated per-(segmentId, trainType) baseline speed profiles.
    std::map<std::string, SegmentRunProfile> runProfiles;

    // Calibrated throat black boxes keyed by segmentId + "|" + trainType.
    std::map<std::string, ArrivalBlackBox> arrivalBoxes;
    std::map<std::string, DepartureBlackBox> departureBoxes;
    std::map<std::string, PassThroughBlackBox> passThroughBoxes;

    std::map<std::string, TrainDynamics> trainDynamics;

    static std::string pairKey(const std::string& fromId, const std::string& toId) {
        return fromId + "->" + toId;
    }

    static std::string typedKey(const std::string& segmentId, const std::string& trainType) {
        return segmentId + "|" + trainType;
    }

    static std::string passThroughKey(const std::string& inSegId,
                                      const std::string& outSegId,
                                      const std::string& trainType) {
        return inSegId + "->" + outSegId + "|" + trainType;
    }
};

// Route node specification. Start and end nodes may repeat the same nodeId
// (e.g. round-trip or loop A -> B -> ... -> A: N nodes correspond to N - 1 segments i -> i + 1).
// Passenger dwell time is intentionally excluded here (handled later during timetabling).
// segmentId is optional: if empty, estimator auto-selects only when there is a unique segment
// between node[i] and node[i+1]; if multiple parallel segments exist, estimator returns an error.
struct RouteStopSpec {
    std::string nodeId;
    bool isStop = true;
    std::string segmentId;  // applies to segment leaving this node toward node[i+1]
};

struct EstimatedStopResult {
    std::string nodeId;
    std::string nodeName;
    bool isWaypoint = false;
    bool isStop = false;
    double cumDistM = 0.0;
    // Pure running times (excluding any passenger dwell time; door-closing anim is inside DepartureBlackBox).
    double cumRunTimeSec = 0.0;  // cumulative pure running time from start node departure (00:00.0)
    double legRunTimeSec = 0.0;  // pure running time since previous stop departure
    double passSpeedMs = 0.0;    // 0 if stopping
};

struct EstimationResult {
    bool ok = false;
    std::string errorMsg;
    std::string routeName;
    std::string trainType;
    double totalDistM = 0.0;
    double totalRunTimeSec = 0.0;
    std::vector<EstimatedStopResult> stops;
    std::vector<SpeedPoint> speedProfile;
};

}  // namespace tpf2

#endif  // TPF2_PROFILER_CORE_TYPES_H
