#include "core/estimator.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace tpf2 {

std::string formatTimeMMSS(double sec, bool withDecimal) {
    if (sec < 0.0) sec = 0.0;
    const int mins = static_cast<int>(sec / 60.0);
    const double rem = sec - mins * 60.0;
    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(2) << mins << ":";
    if (withDecimal) {
        oss << std::fixed << std::setprecision(1) << std::setw(4) << rem;
    } else {
        const int wholeSec = static_cast<int>(std::round(rem));
        if (wholeSec >= 60) {
            std::ostringstream ossCarry;
            ossCarry << std::setfill('0') << std::setw(2) << (mins + 1) << ":00";
            return ossCarry.str();
        }
        oss << std::setfill('0') << std::setw(2) << wholeSec;
    }
    return oss.str();
}

namespace {

double samplePairList(
    const std::vector<std::pair<double, double>>& pts,
    double localDistM,
    double fallbackVal) {
    if (pts.empty()) return fallbackVal;
    if (localDistM <= pts.front().first) return pts.front().second;
    if (localDistM >= pts.back().first) return pts.back().second;
    auto it = std::lower_bound(
        pts.begin(), pts.end(), localDistM,
        [](const std::pair<double, double>& a, double d) { return a.first < d; });
    if (it == pts.begin()) return it->second;
    const auto prev = std::prev(it);
    const double span = std::max(1e-6, it->first - prev->first);
    const double t = (localDistM - prev->first) / span;
    return prev->second + t * (it->second - prev->second);
}

}  // namespace

EstimationResult estimateRoute(
    const NetworkGraph& graph,
    const std::string& routeName,
    const std::string& trainType,
    const std::vector<RouteStopSpec>& route) {

    EstimationResult res;
    res.routeName = routeName;
    res.trainType = trainType;

    if (route.size() < 2) {
        res.errorMsg = "Route requires at least 2 nodes.";
        return res;
    }

    // Strict check: refuse to fall back to another train's dynamics.
    const auto dynIt = graph.trainDynamics.find(trainType);
    if (dynIt == graph.trainDynamics.end()) {
        res.errorMsg = "Missing calibrated TrainDynamics for trainType: " + trainType;
        return res;
    }
    const TrainDynamics& dyn = dynIt->second;
    if (dyn.accelCurve.empty() || dyn.decelMs2 <= 0.0) {
        res.errorMsg = "Incomplete TrainDynamics (empty accelCurve or invalid decelMs2) for: " + trainType;
        return res;
    }

    // 1. Resolve segments in the multi-graph (N nodes -> N - 1 segments i -> i + 1).
    std::vector<double> nodeCumDist(route.size(), 0.0);
    std::vector<const SegmentData*> segPtrs;
    segPtrs.reserve(route.size() - 1);

    for (size_t i = 0; i + 1 < route.size(); ++i) {
        const std::string& fromId = route[i].nodeId;
        const std::string& toId = route[i + 1].nodeId;
        const std::string pKey = NetworkGraph::pairKey(fromId, toId);

        std::string chosenSegId;
        if (!route[i].segmentId.empty()) {
            const auto segIt = graph.segments.find(route[i].segmentId);
            if (segIt == graph.segments.end()) {
                res.errorMsg = "Specified segmentId not found in NetworkGraph: " + route[i].segmentId;
                return res;
            }
            if (segIt->second.fromId != fromId || segIt->second.toId != toId) {
                res.errorMsg = "Specified segmentId '" + route[i].segmentId +
                               "' does not match nodes " + pKey;
                return res;
            }
            chosenSegId = route[i].segmentId;
        } else {
            const auto pairIt = graph.pairToSegmentIds.find(pKey);
            if (pairIt == graph.pairToSegmentIds.end() || pairIt->second.empty()) {
                res.errorMsg = "Missing measured segment in NetworkGraph: " + pKey;
                return res;
            }
            if (pairIt->second.size() > 1) {
                res.errorMsg = "Ambiguous parallel segments between " + pKey +
                               " (" + std::to_string(pairIt->second.size()) +
                               " parallel tracks exist); specify segmentId explicitly.";
                return res;
            }
            chosenSegId = pairIt->second.front();
        }

        const auto& seg = graph.segments.at(chosenSegId);
        segPtrs.push_back(&seg);
        nodeCumDist[i + 1] = nodeCumDist[i] + seg.lengthM;
    }
    res.totalDistM = nodeCumDist.back();

    std::vector<size_t> stopIndices;
    for (size_t i = 0; i < route.size(); ++i) {
        if (i == 0 || i + 1 == route.size() || route[i].isStop) {
            stopIndices.push_back(i);
        }
    }

    res.stops.resize(route.size());
    for (size_t i = 0; i < route.size(); ++i) {
        auto& st = res.stops[i];
        st.nodeId = route[i].nodeId;
        st.nodeName = graph.nodes.count(route[i].nodeId) ? graph.nodes.at(route[i].nodeId).name : route[i].nodeId;
        st.isWaypoint = graph.nodes.count(route[i].nodeId) ? graph.nodes.at(route[i].nodeId).isWaypoint : false;
        st.isStop = (i == 0 || i + 1 == route.size() || route[i].isStop);
        st.cumDistM = nodeCumDist[i];
    }

    // Start at 00:00.0 (start node departure; pure running time only).
    double curRunClockSec = 0.0;
    res.stops[0].cumRunTimeSec = 0.0;
    res.stops[0].legRunTimeSec = 0.0;
    res.stops[0].passSpeedMs = 0.0;

    // 2. Integrate each stop-to-stop leg on a 5m spatial grid.
    const double ds = 5.0;

    for (size_t legIdx = 0; legIdx + 1 < stopIndices.size(); ++legIdx) {
        const size_t idxStart = stopIndices[legIdx];
        const size_t idxEnd = stopIndices[legIdx + 1];
        const double sStartGlobal = nodeCumDist[idxStart];
        const double sEndGlobal = nodeCumDist[idxEnd];
        const double legLen = sEndGlobal - sStartGlobal;

        // Strict lookup keyed by (segmentId | trainType)
        const std::string depKey = NetworkGraph::typedKey(segPtrs[idxStart]->segmentId, trainType);
        const std::string arrKey = NetworkGraph::typedKey(segPtrs[idxEnd - 1]->segmentId, trainType);

        const auto dboxIt = graph.departureBoxes.find(depKey);
        if (dboxIt == graph.departureBoxes.end()) {
            res.errorMsg = "Missing calibrated DepartureBlackBox for segment+train: " + depKey;
            return res;
        }
        const auto aboxIt = graph.arrivalBoxes.find(arrKey);
        if (aboxIt == graph.arrivalBoxes.end()) {
            res.errorMsg = "Missing calibrated ArrivalBlackBox for segment+train: " + arrKey;
            return res;
        }
        const DepartureBlackBox& dbox = dboxIt->second;
        const ArrivalBlackBox& abox = aboxIt->second;

        const size_t nGrid = static_cast<size_t>(std::ceil(legLen / ds)) + 1;
        std::vector<double> vLimit(nGrid, dyn.maxSpeedMs);
        std::vector<double> zGrid(nGrid, 0.0);

        for (size_t gi = 0; gi < nGrid; ++gi) {
            const double sLocal = std::min(legLen, gi * ds);
            const double sGlobal = sStartGlobal + sLocal;
            for (size_t segIdx = idxStart; segIdx < idxEnd; ++segIdx) {
                if (sGlobal <= nodeCumDist[segIdx + 1] + 1e-6) {
                    const double segLocal = sGlobal - nodeCumDist[segIdx];
                    vLimit[gi] = std::min(
                        vLimit[gi],
                        samplePairList(segPtrs[segIdx]->speedLimitEnvelope, segLocal, dyn.maxSpeedMs));
                    zGrid[gi] = samplePairList(segPtrs[segIdx]->zProfile, segLocal, 0.0);
                    break;
                }
            }
        }

        for (size_t midIdx = idxStart + 1; midIdx < idxEnd; ++midIdx) {
            const std::string ptKey = NetworkGraph::passThroughKey(
                segPtrs[midIdx - 1]->segmentId, segPtrs[midIdx]->segmentId, trainType);
            const auto ptIt = graph.passThroughBoxes.find(ptKey);
            if (ptIt == graph.passThroughBoxes.end() || ptIt->second.throatSpeedProfile.empty()) {
                continue;
            }

            const auto& box = ptIt->second;
            const double sMid = nodeCumDist[midIdx];
            for (size_t gi = 0; gi < nGrid; ++gi) {
                const double sGlobal = sStartGlobal + std::min(legLen, static_cast<double>(gi) * ds);
                if (sGlobal < sMid - box.preDistM - 1e-6) continue;
                if (sGlobal > sMid + box.postDistM + 1e-6) break;
                vLimit[gi] = std::min(
                    dyn.maxSpeedMs,
                    samplePairList(box.throatSpeedProfile, sGlobal - sMid, dyn.maxSpeedMs));
            }
        }

        const double sOutLocal = std::min(legLen * 0.45, dbox.exitDistAfterStationM);
        const double sInLocal = std::max(sOutLocal + ds, legLen - abox.entryDistBeforeStationM);
        const size_t giOut = std::min(nGrid - 1, static_cast<size_t>(std::round(sOutLocal / ds)));
        const size_t giIn = std::min(nGrid - 1, std::max(giOut + 1, static_cast<size_t>(std::round(sInLocal / ds))));

        // Forward acceleration pass with real fitted slope physics: a_eff = a_flat(v) - k_slope * grade
        std::vector<double> vFwd(nGrid, 0.0);
        vFwd[giOut] = std::min(dbox.exitSpeedMs, vLimit[giOut]);
        for (size_t gi = giOut; gi < giIn; ++gi) {
            const double grade = (zGrid[gi + 1] - zGrid[gi]) / ds;
            const double aEff = dyn.getAccel(vFwd[gi]) - dyn.slopeCoeff * grade;
            const double v2 = std::max(0.0, vFwd[gi] * vFwd[gi] + 2.0 * aEff * ds);
            vFwd[gi + 1] = std::min(vLimit[gi + 1], std::sqrt(v2));
        }

        // Backward braking pass from (s_in, v_in) and any track speed limit drops
        std::vector<double> vBwd = vLimit;
        vBwd[giIn] = std::min(vBwd[giIn], abox.entrySpeedMs);
        for (size_t gi = giIn; gi > giOut; --gi) {
            const double vPrevMax = std::sqrt(vBwd[gi] * vBwd[gi] + 2.0 * dyn.decelMs2 * ds);
            vBwd[gi - 1] = std::min(vBwd[gi - 1], vPrevMax);
        }

        // Merge & integrate time
        std::vector<double> vMerged(nGrid, 0.0);
        std::vector<double> tGrid(nGrid, curRunClockSec);
        tGrid[giOut] = curRunClockSec + dbox.internalTimeSec;
        vMerged[giOut] = std::min(vFwd[giOut], vBwd[giOut]);

        for (size_t gi = giOut; gi < giIn; ++gi) {
            vMerged[gi + 1] = std::min(vFwd[gi + 1], vBwd[gi + 1]);
            const double vAvg = std::max(1.0, 0.5 * (vMerged[gi] + vMerged[gi + 1]));
            tGrid[gi + 1] = tGrid[gi] + ds / vAvg;
        }

        const double tAtEnd = tGrid[giIn] + abox.internalTimeSec;

        for (size_t gi = 0; gi <= giIn; ++gi) {
            if (gi < giOut) {
                const double frac = (giOut > 0) ? static_cast<double>(gi) / giOut : 0.0;
                SpeedPoint sp;
                sp.distM = sStartGlobal + gi * ds;
                sp.speedMs = frac * vMerged[giOut];
                sp.timeSec = curRunClockSec + frac * dbox.internalTimeSec;
                res.speedProfile.push_back(sp);
            } else {
                SpeedPoint sp;
                sp.distM = sStartGlobal + gi * ds;
                sp.speedMs = vMerged[gi];
                sp.timeSec = tGrid[gi];
                res.speedProfile.push_back(sp);
            }
        }
        {
            SpeedPoint sp;
            sp.distM = sEndGlobal;
            sp.speedMs = 0.0;
            sp.timeSec = tAtEnd;
            res.speedProfile.push_back(sp);
        }

        // Interpolate intermediate non-stop passes / waypoints
        for (size_t m = idxStart + 1; m < idxEnd; ++m) {
            const double sLocal = nodeCumDist[m] - sStartGlobal;
            double tPass = tAtEnd;
            double vPass = 0.0;
            if (sLocal <= sOutLocal) {
                const double frac = sLocal / std::max(1.0, sOutLocal);
                tPass = curRunClockSec + frac * dbox.internalTimeSec;
                vPass = frac * vMerged[giOut];
            } else if (sLocal >= sInLocal) {
                const double frac = (sLocal - sInLocal) / std::max(1.0, legLen - sInLocal);
                tPass = tGrid[giIn] + frac * abox.internalTimeSec;
                vPass = (1.0 - frac) * vMerged[giIn];
            } else {
                const size_t gi = std::min(giIn - 1, static_cast<size_t>(std::floor(sLocal / ds)));
                const double frac = (sLocal - gi * ds) / ds;
                tPass = tGrid[gi] + frac * (tGrid[gi + 1] - tGrid[gi]);
                vPass = vMerged[gi] + frac * (vMerged[gi + 1] - vMerged[gi]);
            }
            res.stops[m].cumRunTimeSec = tPass;
            res.stops[m].legRunTimeSec = tPass - curRunClockSec;
            res.stops[m].passSpeedMs = vPass;
        }

        res.stops[idxEnd].cumRunTimeSec = tAtEnd;
        res.stops[idxEnd].legRunTimeSec = tAtEnd - curRunClockSec;
        res.stops[idxEnd].passSpeedMs = 0.0;
        curRunClockSec = tAtEnd;
    }

    res.totalRunTimeSec = curRunClockSec;
    res.ok = true;
    return res;
}

bool exportTimetableCsv(const EstimationResult& res, const std::string& filePath) {
    std::ofstream ofs(filePath, std::ios::binary);
    if (!ofs.is_open()) return false;

    ofs << "\xEF\xBB\xBF";
    ofs << "NodeId,Name,Type,Action,CumDist_km,CumRunTime,LegRunTime,CumRun_Sec,LegRun_Sec,PassSpeed_kmh\n";
    for (const auto& st : res.stops) {
        ofs << st.nodeId << ","
            << st.nodeName << ","
            << (st.isWaypoint ? "Waypoint" : "Station") << ","
            << (st.isStop ? "Stop" : "Pass") << ","
            << std::fixed << std::setprecision(3) << (st.cumDistM / 1000.0) << ","
            << formatTimeMMSS(st.cumRunTimeSec, true) << ","
            << formatTimeMMSS(st.legRunTimeSec, true) << ","
            << std::setprecision(2) << st.cumRunTimeSec << ","
            << st.legRunTimeSec << ","
            << std::setprecision(1) << (st.passSpeedMs * 3.6) << "\n";
    }
    return true;
}

bool exportSpeedProfileCsv(const EstimationResult& res, const std::string& filePath) {
    std::ofstream ofs(filePath, std::ios::binary);
    if (!ofs.is_open()) return false;

    ofs << "\xEF\xBB\xBF";
    ofs << "Dist_m,Dist_km,RunTime_sec,Speed_ms,Speed_kmh\n";
    for (const auto& pt : res.speedProfile) {
        ofs << std::fixed << std::setprecision(1) << pt.distM << ","
            << std::setprecision(3) << (pt.distM / 1000.0) << ","
            << std::setprecision(2) << pt.timeSec << ","
            << std::setprecision(2) << pt.speedMs << ","
            << std::setprecision(1) << (pt.speedMs * 3.6) << "\n";
    }
    return true;
}

}  // namespace tpf2
