#ifndef TPF2_PROFILER_CORE_ESTIMATOR_H
#define TPF2_PROFILER_CORE_ESTIMATOR_H

#include "core/types.h"

#include <string>
#include <vector>

namespace tpf2 {

// Predicts pure running timetable and speed-distance curve for any user-chosen node sequence
// and arbitrary stop pattern (supports repeated start/end nodes and parallel segments).
// Strictly fails (ok = false) if any required segment, train dynamics, or station black box is missing,
// or if multiple parallel segments exist between two nodes without specifying segmentId.
EstimationResult estimateRoute(
    const NetworkGraph& graph,
    const std::string& routeName,
    const std::string& trainType,
    const std::vector<RouteStopSpec>& route);

// Exports UTF-8 BOM CSV files ready to open directly in Microsoft Excel.
bool exportTimetableCsv(const EstimationResult& res, const std::string& filePath);
bool exportSpeedProfileCsv(const EstimationResult& res, const std::string& filePath);

// Formats seconds as MM:SS (e.g. "03:42" or "03:42.4").
std::string formatTimeMMSS(double sec, bool withDecimal = false);

}  // namespace tpf2

#endif  // TPF2_PROFILER_CORE_ESTIMATOR_H
