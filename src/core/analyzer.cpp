#include "core/analyzer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tpf2 {

namespace {

void addDiag(
    IngestReport* report,
    DiagLevel level,
    const std::string& tripId,
    const std::string& context,
    double timeSec,
    const std::string& message) {
    if (!report) return;
    report->diagnostics.push_back({level, tripId, context, timeSec, message});
}

std::string findNearestNode(const Vec3& pos, const std::map<std::string, NodeInfo>& nodes, double maxDistM) {
    std::string bestId;
    double bestDist = maxDistM;
    for (const auto& [id, node] : nodes) {
        const double d = pos.dist2D(node.pos);
        if (d < bestDist) {
            bestDist = d;
            bestId = id;
        }
    }
    return bestId;
}

double computeMedian(std::vector<double> values) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const size_t n = values.size();
    if (n % 2 == 1) return values[n / 2];
    return 0.5 * (values[n / 2 - 1] + values[n / 2]);
}

double localAccelAt(const std::vector<TelemetrySample>& samples, size_t idx) {
    if (samples.size() < 3) return 0.0;
    const size_t i0 = (idx >= 2) ? (idx - 2) : 0;
    const size_t i1 = std::min(samples.size() - 1, idx + 2);
    const double dt = samples[i1].timeSec - samples[i0].timeSec;
    if (dt < 1e-4) return 0.0;
    return (samples[i1].speedMs - samples[i0].speedMs) / dt;
}

double localGradeAt(const std::vector<TelemetrySample>& samples, size_t idx) {
    if (samples.size() < 3) return 0.0;
    const size_t i0 = (idx >= 2) ? (idx - 2) : 0;
    const size_t i1 = std::min(samples.size() - 1, idx + 2);
    const double ds = samples[i1].cumDistM - samples[i0].cumDistM;
    if (ds < 1.0) return 0.0;
    return (samples[i1].pos.z - samples[i0].pos.z) / ds;
}

// 2D perpendicular distance from point P to line segment AB.
double pointToSegmentDist2D(const Vec3& p, const Vec3& a, const Vec3& b) {
    const double abx = b.x - a.x;
    const double aby = b.y - a.y;
    const double len2 = abx * abx + aby * aby;
    if (len2 < 1e-8) return p.dist2D(a);
    double t = ((p.x - a.x) * abx + (p.y - a.y) * aby) / len2;
    t = std::max(0.0, std::min(1.0, t));
    const Vec3 proj{a.x + t * abx, a.y + t * aby, 0.0};
    return p.dist2D(proj);
}

double pointToPolylineDist2D(const Vec3& p, const std::vector<Vec3>& poly) {
    if (poly.empty()) return 1e9;
    if (poly.size() == 1) return p.dist2D(poly[0]);
    double best = 1e9;
    for (size_t i = 0; i + 1 < poly.size(); ++i) {
        best = std::min(best, pointToSegmentDist2D(p, poly[i], poly[i + 1]));
    }
    return best;
}

// Extracts mid-section polyline points (trimming up to 600m or 30% from each end to ignore throat spread)
// and optional mid-section edgeEntityIds.
void extractMidSectionFeatures(
    const TripRecord& trip,
    size_t i0,
    size_t i1,
    double s0,
    double segLen,
    std::vector<Vec3>& outMidPts,
    std::set<int>& outMidEdges) {

    const double trimM = std::min(850.0, 0.30 * segLen);
    const double sLow = s0 + trimM;
    const double sHigh = s0 + segLen - trimM;

    double lastSaved = -1e9;
    for (size_t i = i0; i <= i1; ++i) {
        const double s = trip.samples[i].cumDistM;
        if (s < sLow || s > sHigh) continue;
        if (trip.samples[i].edgeEntityId > 0) {
            outMidEdges.insert(trip.samples[i].edgeEntityId);
        }
        if (s - lastSaved >= 30.0) {
            outMidPts.push_back(trip.samples[i].pos);
            lastSaved = s;
        }
    }
}

bool segmentMatchesExisting(
    const SegmentData& existing,
    const std::vector<Vec3>& candMidPts,
    const std::set<int>& candMidEdges) {

    // 1. If mid-section track edge IDs are present on both, overlap ratio decides with 100% precision.
    if (!existing.midEdgeIds.empty() && !candMidEdges.empty()) {
        size_t inter = 0;
        for (int eid : candMidEdges) {
            if (existing.midEdgeIds.count(eid)) ++inter;
        }
        const size_t minSz = std::min(existing.midEdgeIds.size(), candMidEdges.size());
        const double overlap = static_cast<double>(inter) / std::max<size_t>(1, minSz);
        return overlap >= 0.50;
    }

    // 2. Otherwise use perpendicular distance to existing polyline in the mid-section:
    //    Same track (< 1.5m), tight 4-track parallel (>= 5.0m), outer bypass (up to 40m).
    if (candMidPts.empty() || existing.polyline.size() < 2) return true;

    std::vector<double> dists;
    dists.reserve(candMidPts.size());
    for (const auto& p : candMidPts) {
        dists.push_back(pointToPolylineDist2D(p, existing.polyline));
    }
    std::sort(dists.begin(), dists.end());
    const double medianDist = dists[dists.size() / 2];

    // Same mainline: majority of mid-section lies directly on the existing track (< 2.5m).
    // Tight 4-track parallel (>= 5m spacing) or outer bypass: medianDist is >= 5.0m.
    return medianDist < 2.5;
}

std::string findOrCreateSegment(
    NetworkGraph& graph,
    const std::string& fromId,
    const std::string& toId,
    const TripRecord& trip,
    size_t i0,
    size_t i1,
    double segLen,
    IngestReport* report,
    bool& outCreatedNew) {

    const std::string pKey = NetworkGraph::pairKey(fromId, toId);
    auto& segIds = graph.pairToSegmentIds[pKey];

    std::vector<Vec3> candMidPts;
    std::set<int> candMidEdges;
    extractMidSectionFeatures(trip, i0, i1, trip.samples[i0].cumDistM, segLen, candMidPts, candMidEdges);

    for (const std::string& sid : segIds) {
        const auto& existing = graph.segments.at(sid);
        if (segmentMatchesExisting(existing, candMidPts, candMidEdges)) {
            outCreatedNew = false;
            if (report) ++report->mergedSegments;
            return sid;
        }
    }

    // Create new parallel segment
    const size_t nextNum = segIds.size() + 1;
    const std::string newId = pKey + "#" + std::to_string(nextNum);
    segIds.push_back(newId);
    outCreatedNew = true;
    if (report && nextNum > 1) {
        ++report->createdParallelSegments;
        const std::string fromName = graph.nodes.count(fromId) ? graph.nodes.at(fromId).name : fromId;
        const std::string toName = graph.nodes.count(toId) ? graph.nodes.at(toId).name : toId;
        addDiag(report, DiagLevel::INFO, trip.tripId, newId, trip.samples[i0].timeSec,
                "Detected parallel track #" + std::to_string(nextNum) +
                " between " + fromName + " -> " + toName + " (mid-section did not overlap existing route).");
    }
    return newId;
}

}  // namespace

std::vector<PassEvent> detectPassEvents(
    TripRecord& trip,
    const std::map<std::string, NodeInfo>& nodes,
    IngestReport* report) {

    std::vector<PassEvent> events;
    auto& samples = trip.samples;
    if (samples.empty()) return events;

    std::sort(samples.begin(), samples.end(),
              [](const TelemetrySample& a, const TelemetrySample& b) {
                  return a.timeSec < b.timeSec;
              });

    // 1. Accumulate track distance while guarding against terminus reversal coordinate teleports (+500m jumps).
    bool hasEdgeData = false;
    samples[0].cumDistM = 0.0;
    if (samples[0].inStationGroupId != 0) hasEdgeData = true;

    for (size_t i = 1; i < samples.size(); ++i) {
        if (samples[i].inStationGroupId != 0) hasEdgeData = true;
        const double dt = std::max(0.0, samples[i].timeSec - samples[i - 1].timeSec);
        double dp = samples[i].pos.dist2D(samples[i - 1].pos);
        const double maxPlausible = std::max(30.0, (samples[i].speedMs + samples[i - 1].speedMs) * dt * 1.5 + 5.0);
        if (samples[i - 1].state == VehicleState::AT_TERMINAL ||
            samples[i].state == VehicleState::AT_TERMINAL ||
            dp > maxPlausible) {
            dp = (samples[i - 1].state == VehicleState::EN_ROUTE && samples[i].state == VehicleState::EN_ROUTE)
                ? 0.5 * (samples[i].speedMs + samples[i - 1].speedMs) * dt
                : 0.0;
        }
        samples[i].cumDistM = samples[i - 1].cumDistM + dp;
    }

    if (hasEdgeData) {
        // Primary Mode: exact frozenEdges detection (`inStationGroupId`)
        const size_t n = samples.size();
        size_t i = 0;
        while (i < n) {
            const int sg = samples[i].inStationGroupId;
            if (sg == 0) {
                ++i;
                continue;
            }
            size_t j = i;
            while (j < n) {
                if (samples[j].inStationGroupId == sg) {
                    ++j;
                } else {
                    // Allow tiny <= 6-frame gap between station track modules
                    bool bridged = false;
                    for (size_t k = j + 1; k < std::min(n, j + 7); ++k) {
                        if (samples[k].inStationGroupId == sg) {
                            j = k + 1;
                            bridged = true;
                            break;
                        } else if (samples[k].inStationGroupId != 0) {
                            break;
                        }
                    }
                    if (!bridged) break;
                }
            }
            const size_t spanEnd = j - 1;
            const std::string sgStr = std::to_string(sg);
            const std::string nodeName = nodes.count(sgStr) ? nodes.at(sgStr).name : sgStr;
            const bool isWp = nodes.count(sgStr) ? nodes.at(sgStr).isWaypoint : false;

            size_t firstStopIdx = std::string::npos;
            size_t lastStopIdx = std::string::npos;
            bool stopDoorDirty = false;
            for (size_t k = i; k <= spanEnd; ++k) {
                if (samples[k].state == VehicleState::AT_TERMINAL) {
                    if (firstStopIdx == std::string::npos) firstStopIdx = k;
                    lastStopIdx = k;
                    if (samples[k].doorDirty) stopDoorDirty = true;
                }
            }

            if (firstStopIdx != std::string::npos) {
                // Stop visit: arrival = first AT_TERMINAL; departure = doorsOpen true->false
                size_t depIdx = firstStopIdx;
                for (size_t k = firstStopIdx + 1; k <= std::min(n - 1, lastStopIdx + 1); ++k) {
                    if (samples[k - 1].doorsOpen && !samples[k].doorsOpen) {
                        depIdx = k;
                        break;
                    }
                }
                const size_t wheelIdx = (lastStopIdx + 1 < n) ? (lastStopIdx + 1) : lastStopIdx;
                if (depIdx == firstStopIdx && wheelIdx > firstStopIdx) {
                    // Fallback if doorsOpen flag wasn't caught
                    depIdx = firstStopIdx;
                }

                PassEvent ev;
                ev.nodeId = sgStr;
                ev.nodeName = nodeName;
                ev.isWaypoint = isWp;
                ev.isStop = true;
                ev.doorDirty = stopDoorDirty;
                ev.enterSampleIdx = i;
                ev.exitSampleIdx = spanEnd;
                ev.arrivalSampleIdx = firstStopIdx;
                ev.departureSampleIdx = depIdx;
                ev.wheelMoveSampleIdx = wheelIdx;
                ev.arrivalTimeSec = samples[firstStopIdx].timeSec;
                ev.departureTimeSec = samples[depIdx].timeSec;
                ev.wheelMoveTimeSec = samples[wheelIdx].timeSec;
                ev.passSpeedMs = 0.0;
                ev.cumDistM = samples[firstStopIdx].cumDistM;
                events.push_back(ev);
            } else {
                // Non-stop PASS: filter 1-frame / overpass glitches using minimum span length & elevation check
                const size_t frameCount = spanEnd - i + 1;
                const double spanLenM = samples[spanEnd].cumDistM - samples[i].cumDistM;
                const size_t midIdx = (i + spanEnd) / 2;
                double dz = 0.0;
                if (nodes.count(sgStr)) {
                    dz = std::abs(samples[midIdx].pos.z - nodes.at(sgStr).pos.z);
                }

                const bool truncatedNonStop = (i == 0 || spanEnd + 1 == n);
                if (truncatedNonStop || frameCount < 3 || spanLenM < 50.0 || (spanLenM < 150.0 && dz > 8.0)) {
                    if (report) ++report->filteredGlitches;
                    addDiag(report, DiagLevel::WARNING, trip.tripId, nodeName, samples[i].timeSec,
                            "Filtered spurious station edge glitch at " + nodeName +
                            " (frames=" + std::to_string(frameCount) +
                            ", span=" + std::to_string(static_cast<int>(std::round(spanLenM))) + "m" +
                            ", |dz|=" + std::to_string(static_cast<int>(std::round(dz))) + "m).");
                } else {
                    // Symmetric center time (train centered on station frozenEdges)
                    const double tCenter = 0.5 * (samples[i].timeSec + samples[spanEnd].timeSec);
                    size_t centerIdx = midIdx;
                    double bestTimeDiff = 1e9;
                    for (size_t k = i; k <= spanEnd; ++k) {
                        const double td = std::abs(samples[k].timeSec - tCenter);
                        if (td < bestTimeDiff) {
                            bestTimeDiff = td;
                            centerIdx = k;
                        }
                    }

                    PassEvent ev;
                    ev.nodeId = sgStr;
                    ev.nodeName = nodeName;
                    ev.isWaypoint = isWp;
                    ev.isStop = false;
                    ev.enterSampleIdx = i;
                    ev.exitSampleIdx = spanEnd;
                    ev.arrivalSampleIdx = centerIdx;
                    ev.departureSampleIdx = centerIdx;
                    ev.wheelMoveSampleIdx = centerIdx;
                    ev.arrivalTimeSec = tCenter;
                    ev.departureTimeSec = tCenter;
                    ev.wheelMoveTimeSec = tCenter;
                    ev.passSpeedMs = samples[centerIdx].speedMs;
                    ev.cumDistM = samples[centerIdx].cumDistM;
                    events.push_back(ev);
                }
            }
            i = j;
        }

        // Waypoint (# 线路所) entities are signals/waypoints rather than StationGroups,
        // so samples[].inStationGroupId never carries them. Scan isWaypoint nodes via
        // 2D proximity + elevation check and merge them into events (sorted by cumDistM below).
        bool hasAnyWaypoint = false;
        for (const auto& [nid, node] : nodes) {
            if (node.isWaypoint) {
                hasAnyWaypoint = true;
                break;
            }
        }
        if (hasAnyWaypoint) {
            // Compute exact 2D perpendicular distance & interpolated |dz| from waypoint to local
            // trajectory segments around minIdx. In TPF2, a waypoint/signal pole sits ~2.5m beside
            // its own track centerline while an adjacent parallel double-track lies ~7.5-8.0m away.
            auto computeLocalPerpDistAndDz = [&](size_t centerIdx, const Vec3& wpPos,
                                                 double* outPerpDist, double* outDz) {
                double bestD = samples[centerIdx].pos.dist2D(wpPos);
                double bestDz = std::abs(samples[centerIdx].pos.z - wpPos.z);
                auto testSeg = [&](size_t aIdx, size_t bIdx) {
                    const Vec3& a = samples[aIdx].pos;
                    const Vec3& b = samples[bIdx].pos;
                    const double dx = b.x - a.x;
                    const double dy = b.y - a.y;
                    const double len2 = dx * dx + dy * dy;
                    double t = (len2 > 1e-9) ? (((wpPos.x - a.x) * dx + (wpPos.y - a.y) * dy) / len2) : 0.0;
                    t = std::max(0.0, std::min(1.0, t));
                    const double px = a.x + t * dx;
                    const double py = a.y + t * dy;
                    const double pz = a.z + t * (b.z - a.z);
                    const double d = std::hypot(wpPos.x - px, wpPos.y - py);
                    if (d < bestD) {
                        bestD = d;
                        bestDz = std::abs(pz - wpPos.z);
                    }
                };
                if (centerIdx > 0) testSeg(centerIdx - 1, centerIdx);
                if (centerIdx + 1 < n) testSeg(centerIdx, centerIdx + 1);
                *outPerpDist = bestD;
                *outDz = bestDz;
            };

            struct WpTracker {
                bool active = false;
                double minDist = std::numeric_limits<double>::max();
                size_t minIdx = 0;
            };
            // Track each physical anchor separately while sharing a per-logical-node cooldown.
            std::map<std::pair<std::string, size_t>, WpTracker> wpTrackers;
            std::map<std::string, double> logicalLastEmittedDist;
            constexpr double kWpTrackWindowM = 45.0;  // Wide capture window for high-speed 5Hz samples
            constexpr double kWpPerpMaxM = 4.2;       // Own track ~2.5m vs adjacent parallel track ~7.5-8.0m
            constexpr double kWpPassDzM = 5.0;
            for (size_t idx = 0; idx < n; ++idx) {
                const auto& cur = samples[idx];
                if (cur.state == VehicleState::AT_TERMINAL) continue;
                for (const auto& [nid, node] : nodes) {
                    if (!node.isWaypoint) continue;
                    const double lastDist = logicalLastEmittedDist.count(nid)
                                                ? logicalLastEmittedDist[nid]
                                                : -1e9;
                    if (cur.cumDistM - lastDist < 300.0) continue;
                    const size_t ancCount = node.extraAnchors.empty() ? 1 : node.extraAnchors.size();
                    for (size_t ai = 0; ai < ancCount; ++ai) {
                        const Vec3& ancPos = node.extraAnchors.empty() ? node.pos : node.extraAnchors[ai];
                        auto& tr = wpTrackers[{nid, ai}];
                        const double d = cur.pos.dist2D(ancPos);
                        const double dz = std::abs(cur.pos.z - ancPos.z);
                        if (!tr.active) {
                            if (d <= kWpTrackWindowM && dz <= kWpPassDzM) {
                                tr.active = true;
                                tr.minDist = d;
                                tr.minIdx = idx;
                            }
                        } else {
                            if (d < tr.minDist && dz <= kWpPassDzM) {
                                tr.minDist = d;
                                tr.minIdx = idx;
                            } else if (d > tr.minDist + 1.0 || dz > kWpPassDzM) {
                                const auto& closest = samples[tr.minIdx];
                                tr.active = false;

                                double perpDist = 0.0, perpDz = 0.0;
                                computeLocalPerpDistAndDz(tr.minIdx, ancPos, &perpDist, &perpDz);
                                if (perpDist > kWpPerpMaxM || perpDz > kWpPassDzM) {
                                    continue;
                                }

                                logicalLastEmittedDist[nid] = closest.cumDistM;
                                // Reset sibling anchor trackers for this logical waypoint.
                                for (size_t aj = 0; aj < ancCount; ++aj) {
                                    wpTrackers[{nid, aj}].active = false;
                                }

                                const bool truncated = (tr.minIdx <= 2 || idx + 1 >= n);
                                if (truncated) {
                                    if (report != nullptr) ++report->filteredGlitches;
                                    addDiag(report, DiagLevel::WARNING, trip.tripId, node.name, closest.timeSec,
                                            "Filtered waypoint pass at " + node.name +
                                            " (recording boundary truncation).");
                                    break;
                                }

                                PassEvent ev;
                                ev.nodeId = nid;
                                ev.nodeName = node.name;
                                ev.isWaypoint = true;
                                ev.isStop = false;
                                ev.enterSampleIdx = tr.minIdx;
                                ev.exitSampleIdx = tr.minIdx;
                                ev.arrivalSampleIdx = tr.minIdx;
                                ev.departureSampleIdx = tr.minIdx;
                                ev.wheelMoveSampleIdx = tr.minIdx;
                                ev.arrivalTimeSec = closest.timeSec;
                                ev.departureTimeSec = closest.timeSec;
                                ev.wheelMoveTimeSec = closest.timeSec;
                                ev.passSpeedMs = closest.speedMs;
                                ev.cumDistM = closest.cumDistM;
                                events.push_back(ev);
                                break;
                            }
                        }
                    }
                }
            }
        }
    } else {
        // Fallback Mode: distance-inflection detection (for mock dataset or v1 data without inStationGroupId)
        struct PassTracker {
            bool active = false;
            double minDist = std::numeric_limits<double>::max();
            size_t minIdx = 0;
            double lastEmittedDist = -1e9;
        };
        std::map<std::string, PassTracker> trackers;

        bool inStop = false;
        PassEvent activeStopEvent;
        bool capturedDoorClose = false;

        auto startStopEvent = [&](size_t idx) {
            const std::string nodeId = findNearestNode(samples[idx].pos, nodes, 450.0);
            if (nodeId.empty()) return;
            if (!events.empty() && !events.back().isStop &&
                events.back().nodeId == nodeId &&
                (samples[idx].cumDistM - events.back().cumDistM) < 400.0) {
                events.pop_back();
            }
            const auto& node = nodes.at(nodeId);
            inStop = true;
            capturedDoorClose = false;
            activeStopEvent = PassEvent{};
            activeStopEvent.nodeId = nodeId;
            activeStopEvent.nodeName = node.name;
            activeStopEvent.isWaypoint = node.isWaypoint;
            activeStopEvent.isStop = true;
            activeStopEvent.arrivalTimeSec = samples[idx].timeSec;
            activeStopEvent.departureTimeSec = samples[idx].timeSec;
            activeStopEvent.wheelMoveTimeSec = samples[idx].timeSec;
            activeStopEvent.cumDistM = samples[idx].cumDistM;
            activeStopEvent.arrivalSampleIdx = idx;
            activeStopEvent.departureSampleIdx = idx;
            activeStopEvent.wheelMoveSampleIdx = idx;
            activeStopEvent.doorDirty = samples[idx].doorDirty;
            trackers[nodeId].active = false;
            trackers[nodeId].lastEmittedDist = samples[idx].cumDistM;
        };

        if (samples[0].state == VehicleState::AT_TERMINAL) {
            startStopEvent(0);
        }

        for (size_t i = 1; i < samples.size(); ++i) {
            const auto& prev = samples[i - 1];
            const auto& cur = samples[i];

            if (prev.state == VehicleState::EN_ROUTE && cur.state == VehicleState::AT_TERMINAL) {
                const std::string stopNodeId = findNearestNode(cur.pos, nodes, 450.0);
                if (!stopNodeId.empty()) {
                    trackers[stopNodeId].active = false;
                    trackers[stopNodeId].lastEmittedDist = cur.cumDistM;
                }
                startStopEvent(i);
            }

            if (inStop) {
                if (cur.doorDirty) activeStopEvent.doorDirty = true;
                if (prev.doorsOpen && !cur.doorsOpen && !capturedDoorClose) {
                    activeStopEvent.departureTimeSec = cur.timeSec;
                    activeStopEvent.departureSampleIdx = i;
                    capturedDoorClose = true;
                }
                if (prev.state == VehicleState::AT_TERMINAL && cur.state == VehicleState::EN_ROUTE) {
                    activeStopEvent.wheelMoveTimeSec = cur.timeSec;
                    activeStopEvent.wheelMoveSampleIdx = i;
                    if (!capturedDoorClose) {
                        activeStopEvent.departureTimeSec = cur.timeSec;
                        activeStopEvent.departureSampleIdx = i;
                    }
                    events.push_back(activeStopEvent);
                    inStop = false;
                }
                continue;
            }

            for (const auto& [nid, node] : nodes) {
                auto& tr = trackers[nid];
                if (cur.cumDistM - tr.lastEmittedDist < 300.0) continue;
                Vec3 bestPos = node.pos;
                double d = cur.pos.dist2D(node.pos);
                double dz = std::abs(cur.pos.z - node.pos.z);
                if (node.isWaypoint && !node.extraAnchors.empty()) {
                    d = std::numeric_limits<double>::max();
                    for (const Vec3& anc : node.extraAnchors) {
                        const double ad = cur.pos.dist2D(anc);
                        const double adz = std::abs(cur.pos.z - anc.z);
                        if (ad < d) {
                            d = ad;
                            dz = adz;
                            bestPos = anc;
                        }
                    }
                }
                const double maxPassRadius = node.isWaypoint ? 45.0 : 150.0;
                const double maxPassDz = node.isWaypoint ? 5.0 : 6.5;
                if (!tr.active) {
                    if (d <= maxPassRadius && dz <= maxPassDz) {
                        tr.active = true;
                        tr.minDist = d;
                        tr.minIdx = i;
                    }
                } else {
                    if (d < tr.minDist && dz <= maxPassDz) {
                        tr.minDist = d;
                        tr.minIdx = i;
                    } else if (d > tr.minDist + 1.0 || dz > maxPassDz) {
                        const auto& closest = samples[tr.minIdx];
                        tr.active = false;

                        if (node.isWaypoint) {
                            double bestD = std::numeric_limits<double>::max();
                            double bestDz = std::numeric_limits<double>::max();
                            const size_t ancCount = node.extraAnchors.empty() ? 1 : node.extraAnchors.size();
                            for (size_t ai = 0; ai < ancCount; ++ai) {
                                const Vec3& ancPos = node.extraAnchors.empty() ? bestPos : node.extraAnchors[ai];
                                double localD = closest.pos.dist2D(ancPos);
                                double localDz = std::abs(closest.pos.z - ancPos.z);
                                auto testSeg = [&](size_t aIdx, size_t bIdx) {
                                    const Vec3& a = samples[aIdx].pos;
                                    const Vec3& b = samples[bIdx].pos;
                                    const double dx = b.x - a.x;
                                    const double dy = b.y - a.y;
                                    const double len2 = dx * dx + dy * dy;
                                    double t = (len2 > 1e-9) ? (((ancPos.x - a.x) * dx + (ancPos.y - a.y) * dy) / len2) : 0.0;
                                    t = std::max(0.0, std::min(1.0, t));
                                    const double dd = std::hypot(ancPos.x - (a.x + t * dx), ancPos.y - (a.y + t * dy));
                                    if (dd < localD) {
                                        localD = dd;
                                        localDz = std::abs((a.z + t * (b.z - a.z)) - ancPos.z);
                                    }
                                };
                                if (tr.minIdx > 0) testSeg(tr.minIdx - 1, tr.minIdx);
                                if (tr.minIdx + 1 < samples.size()) testSeg(tr.minIdx, tr.minIdx + 1);
                                if (localD < bestD) {
                                    bestD = localD;
                                    bestDz = localDz;
                                }
                            }
                            if (bestD > 4.2 || bestDz > maxPassDz) {
                                continue;
                            }
                        }

                        tr.lastEmittedDist = closest.cumDistM;

                        const bool truncated = (tr.minIdx <= 2 || i + 1 >= samples.size());
                        const bool slowStationPass = (!node.isWaypoint && closest.speedMs < 2.0);
                        if (truncated || slowStationPass) {
                            if (report != nullptr) {
                                ++report->filteredGlitches;
                            }
                            addDiag(report, DiagLevel::WARNING, trip.tripId, node.name, closest.timeSec,
                                    "Filtered fallback pass at " + node.name +
                                    (truncated
                                        ? " (recording boundary truncation)."
                                        : " (station speed below 2.0 m/s)."));
                            continue;
                        }

                        PassEvent ev;
                        ev.nodeId = nid;
                        ev.nodeName = node.name;
                        ev.isWaypoint = node.isWaypoint;
                        ev.isStop = false;
                        ev.arrivalTimeSec = closest.timeSec;
                        ev.departureTimeSec = closest.timeSec;
                        ev.wheelMoveTimeSec = closest.timeSec;
                        ev.passSpeedMs = closest.speedMs;
                        ev.cumDistM = closest.cumDistM;
                        ev.arrivalSampleIdx = tr.minIdx;
                        ev.departureSampleIdx = tr.minIdx;
                        ev.wheelMoveSampleIdx = tr.minIdx;
                        events.push_back(ev);
                    }
                }
            }
        }

        if (inStop) {
            events.push_back(activeStopEvent);
        }
    }

    std::sort(events.begin(), events.end(), [](const PassEvent& a, const PassEvent& b) {
        return a.cumDistM < b.cumDistM;
    });

    if (report) report->rawEvents += static_cast<int>(events.size());
    return events;
}

std::vector<SegmentSpan> ingestTrip(
    NetworkGraph& graph,
    TripRecord& trip,
    bool useAsExpressBaseline,
    IngestReport* report) {

    std::vector<SegmentSpan> cleanSpans;
    const auto events = detectPassEvents(trip, graph.nodes, report);
    if (events.size() < 2) return cleanSpans;

    // 1. Discard depot pull-out / incomplete events before the first actual STOP.
    size_t startEvIdx = 0;
    while (startEvIdx < events.size() && !events[startEvIdx].isStop) {
        ++startEvIdx;
    }
    if (startEvIdx >= events.size()) {
        addDiag(report, DiagLevel::WARNING, trip.tripId, "TripStart", trip.samples.front().timeSec,
                "Trip has no station STOP events; discarding entire trip.");
        return cleanSpans;
    }
    if (startEvIdx > 0) {
        if (report) report->discardedPreFirstStop += static_cast<int>(startEvIdx);
        addDiag(report, DiagLevel::INFO, trip.tripId, events[0].nodeName, events[0].arrivalTimeSec,
                "Discarded " + std::to_string(startEvIdx) +
                " pre-first-stop depot pull-out event(s) before first stop " + events[startEvIdx].nodeName + ".");
    }

    double peakSpeedMs = 0.0;
    for (const auto& s : trip.samples) {
        peakSpeedMs = std::max(peakSpeedMs, s.speedMs);
    }

    // 2. Process consecutive event pairs from first STOP onward.
    for (size_t k = startEvIdx; k + 1 < events.size(); ++k) {
        const auto& evFrom = events[k];
        const auto& evTo = events[k + 1];
        const size_t i0 = evFrom.wheelMoveSampleIdx;
        const size_t i1 = evTo.arrivalSampleIdx;
        if (i1 <= i0 + 2) continue;

        const double segLen = evTo.cumDistM - evFrom.cumDistM;
        if (segLen < 50.0) continue;

        // Check for mid-trip line change
        bool lineChanged = false;
        const int baseLineId = trip.samples[i0].lineId;
        if (baseLineId != 0) {
            for (size_t i = i0; i <= i1; ++i) {
                if (trip.samples[i].lineId != 0 && trip.samples[i].lineId != baseLineId) {
                    lineChanged = true;
                    break;
                }
            }
        }
        if (lineChanged) {
            addDiag(report, DiagLevel::WARNING, trip.tripId, evFrom.nodeName + "->" + evTo.nodeName,
                    evFrom.departureTimeSec, "Discarded segment due to mid-segment lineId change.");
            continue;
        }

        // Red-light / congestion check: EN_ROUTE outside station with speed < 0.5 m/s for >= 1.0s
        double maxHoldSec = 0.0;
        double curHoldStart = -1.0;
        double holdTimeAt = 0.0;
        for (size_t i = i0; i <= i1; ++i) {
            const auto& smp = trip.samples[i];
            if (smp.state == VehicleState::EN_ROUTE &&
                smp.inStationGroupId == 0 &&
                smp.speedMs >= 0.0 &&
                smp.speedMs < 0.5 &&
                (smp.cumDistM - evFrom.cumDistM) > 15.0 &&
                (evTo.cumDistM - smp.cumDistM) > 15.0) {
                if (curHoldStart < 0.0) curHoldStart = smp.timeSec;
                const double held = smp.timeSec - curHoldStart;
                if (held > maxHoldSec) {
                    maxHoldSec = held;
                    holdTimeAt = smp.timeSec;
                }
            } else {
                curHoldStart = -1.0;
            }
        }
        if (maxHoldSec >= 1.0) {
            if (report) ++report->discardedSignalStops;
            addDiag(report, DiagLevel::ERROR, trip.tripId, evFrom.nodeName + "->" + evTo.nodeName,
                    holdTimeAt,
                    "SIGNAL_HOLD_DIRTY: Train stopped on mainline for " +
                    std::to_string(static_cast<int>(std::round(maxHoldSec))) +
                    "s; discarded segment to avoid polluting timetable & black boxes.");
            continue;
        }

        // Resolve or create multi-graph SegmentData using mid-section overlap clustering
        bool createdNew = false;
        const std::string segId = findOrCreateSegment(
            graph, evFrom.nodeId, evTo.nodeId, trip, i0, i1, segLen, report, createdNew);

        SegmentData& seg = graph.segments[segId];
        if (createdNew) {
            seg.segmentId = segId;
            seg.fromId = evFrom.nodeId;
            seg.toId = evTo.nodeId;
            seg.lengthM = segLen;
        } else {
            // Update length smoothly if existing segment came from a slightly shifted stop
            if (seg.lengthM < 1.0) seg.lengthM = segLen;
        }

        seg.startEverPassed = seg.startEverPassed || !evFrom.isStop;
        seg.endEverPassed = seg.endEverPassed || !evTo.isStop;
        seg.hasNonStopPass = seg.hasNonStopPass || (!evFrom.isStop && !evTo.isStop);

        // Populate physical polyline & elevation profile once (or if empty)
        const double sBase = evFrom.cumDistM;
        if (seg.polyline.empty()) {
            double lastSavedDist = -100.0;
            double lastZDist = -100.0;
            for (size_t i = i0; i <= i1; ++i) {
                const double ld = std::max(0.0, trip.samples[i].cumDistM - sBase);
                if (trip.samples[i].edgeEntityId > 0) {
                    const double trimM = std::min(850.0, 0.30 * segLen);
                    if (ld >= trimM && ld <= segLen - trimM) {
                        seg.midEdgeIds.insert(trip.samples[i].edgeEntityId);
                    }
                }
                if (i == i0 || i == i1 || ld - lastSavedDist >= 25.0) {
                    seg.polyline.push_back(trip.samples[i].pos);
                    lastSavedDist = ld;
                }
                if (i == i0 || i == i1 || ld - lastZDist >= 15.0) {
                    seg.zProfile.emplace_back(ld, trip.samples[i].pos.z);
                    lastZDist = ld;
                }
            }
        }

        // Store separated per-(segmentId, trainType) run profile
        const std::string profKey = NetworkGraph::typedKey(segId, trip.trainType);
        const bool shouldUpdateProf =
            useAsExpressBaseline || !graph.runProfiles.count(profKey) || (!evFrom.isStop && !evTo.isStop);
        if (shouldUpdateProf) {
            SegmentRunProfile prof;
            prof.segmentId = segId;
            prof.trainType = trip.trainType;
            prof.basePassTimeSec = evTo.arrivalTimeSec - evFrom.departureTimeSec;
            const double tBase = evFrom.departureTimeSec;
            for (size_t i = i0; i <= i1; ++i) {
                SpeedPoint sp;
                sp.distM = std::max(0.0, trip.samples[i].cumDistM - sBase);
                sp.speedMs = trip.samples[i].speedMs;
                sp.timeSec = std::max(0.0, trip.samples[i].timeSec - tBase);
                sp.pos = trip.samples[i].pos;
                prof.speedProfile.push_back(sp);
            }
            graph.runProfiles[profKey] = std::move(prof);
        }

        SegmentSpan span;
        span.fromEvent = evFrom;
        span.toEvent = evTo;
        span.segmentId = segId;
        cleanSpans.push_back(std::move(span));
    }

    return cleanSpans;
}

void calibrateStopsFromSpans(
    NetworkGraph& graph,
    const TripRecord& trip,
    const std::vector<SegmentSpan>& spans,
    double refPeakSpeedMs) {

    double peakSpeedMs = refPeakSpeedMs;
    if (peakSpeedMs < 1.0) {
        for (const auto& s : trip.samples) {
            peakSpeedMs = std::max(peakSpeedMs, s.speedMs);
        }
    }

    for (const auto& span : spans) {
        if (span.dirtySignalStop) continue;
        const auto& evFrom = span.fromEvent;
        const auto& evTo = span.toEvent;
        const double segLen = evTo.cumDistM - evFrom.cumDistM;
        if (segLen < 100.0) continue;

        // --- DepartureBlackBox for (span.segmentId | trainType) ---
        if (evFrom.isStop) {
            const size_t iWheel = evFrom.wheelMoveSampleIdx;
            const size_t iNext = evTo.arrivalSampleIdx;
            const double t0 = evFrom.departureTimeSec;
            const double s0 = evFrom.cumDistM;
            const double doorAnim = std::max(0.0, trip.samples[iWheel].timeSec - t0);

            size_t iOut = iWheel;
            bool foundPlateauEnd = false;
            size_t lastPlateauIdx = iWheel;
            bool inPlateau = false;
            const double maxScanM = std::min(900.0, 0.45 * segLen);

            for (size_t i = iWheel + 3; i + 3 < iNext; ++i) {
                const double ds = trip.samples[i].cumDistM - s0;
                if (ds > maxScanM) break;

                const double v = trip.samples[i].speedMs;
                const double a = localAccelAt(trip.samples, i);
                if (ds >= 80.0 && v > 8.0 && v < 0.85 * peakSpeedMs && std::abs(a) < 0.08) {
                    inPlateau = true;
                    lastPlateauIdx = i;
                } else if (inPlateau && a > 0.12) {
                    iOut = lastPlateauIdx + 1;
                    foundPlateauEnd = true;
                    inPlateau = false;  // keep scanning in case of stepped turnouts (60 -> 80)
                }
            }

            if (!foundPlateauEnd) {
                const double targetDs = std::min(350.0, 0.35 * segLen);
                double bestDiff = 1e9;
                for (size_t i = iWheel; i < iNext; ++i) {
                    const double diff = std::abs((trip.samples[i].cumDistM - s0) - targetDs);
                    if (diff < bestDiff) {
                        bestDiff = diff;
                        iOut = i;
                    }
                }
            }

            DepartureBlackBox dbox;
            dbox.segmentId = span.segmentId;
            dbox.stationId = evFrom.nodeId;
            dbox.trainType = trip.trainType;
            dbox.exitDistAfterStationM = trip.samples[iOut].cumDistM - s0;
            dbox.exitSpeedMs = trip.samples[iOut].speedMs;
            dbox.internalTimeSec = trip.samples[iOut].timeSec - t0;
            dbox.doorAnimTimeSec = doorAnim;
            graph.departureBoxes[NetworkGraph::typedKey(span.segmentId, trip.trainType)] = dbox;
        }

        // --- ArrivalBlackBox for (span.segmentId | trainType) ---
        if (evTo.isStop) {
            const size_t iPrev = evFrom.wheelMoveSampleIdx;
            const size_t iArr = evTo.arrivalSampleIdx;
            const double sArr = evTo.cumDistM;
            const double tArr = evTo.arrivalTimeSec;

            size_t iIn = iArr;
            bool foundPlateauEntry = false;
            bool inPlateau = false;
            const double maxScanM = std::min(900.0, 0.45 * segLen);

            for (size_t i = (iArr > 3 ? iArr - 3 : iArr); i > iPrev + 3; --i) {
                const double dsBefore = sArr - trip.samples[i].cumDistM;
                if (dsBefore > maxScanM) break;

                const double v = trip.samples[i].speedMs;
                const double a = localAccelAt(trip.samples, i);
                if (dsBefore >= 80.0 && v > 8.0 && v < 0.85 * peakSpeedMs && std::abs(a) < 0.08) {
                    inPlateau = true;
                    iIn = i;
                    foundPlateauEntry = true;
                } else if (inPlateau && a < -0.35) {
                    break;
                }
            }

            if (!foundPlateauEntry) {
                const double targetDs = std::min(350.0, 0.35 * segLen);
                double bestDiff = 1e9;
                for (size_t i = iArr; i > iPrev; --i) {
                    const double diff = std::abs((sArr - trip.samples[i].cumDistM) - targetDs);
                    if (diff < bestDiff) {
                        bestDiff = diff;
                        iIn = i;
                    }
                }
            }

            ArrivalBlackBox abox;
            abox.segmentId = span.segmentId;
            abox.stationId = evTo.nodeId;
            abox.trainType = trip.trainType;
            abox.entryDistBeforeStationM = sArr - trip.samples[iIn].cumDistM;
            abox.entrySpeedMs = trip.samples[iIn].speedMs;
            abox.internalTimeSec = tArr - trip.samples[iIn].timeSec;
            graph.arrivalBoxes[NetworkGraph::typedKey(span.segmentId, trip.trainType)] = abox;
        }
    }
}

bool calibrateTrainDynamics(
    NetworkGraph& graph,
    const std::string& trainType,
    const std::vector<std::pair<const TripRecord*, std::vector<SegmentSpan>>>& calibrationTrips,
    std::string& errorMsg) {

    double peakSpeedMs = 0.0;
    double trainLengthM = 500.0;
    for (const auto& [tripPtr, spans] : calibrationTrips) {
        if (!tripPtr || tripPtr->trainType != trainType) continue;
        trainLengthM = tripPtr->trainLengthM;
        for (const auto& span : spans) {
            if (span.dirtySignalStop) continue;
            for (size_t i = span.fromEvent.wheelMoveSampleIdx; i <= span.toEvent.arrivalSampleIdx; ++i) {
                peakSpeedMs = std::max(peakSpeedMs, tripPtr->samples[i].speedMs);
            }
        }
    }
    if (peakSpeedMs < 5.0) {
        errorMsg = "No clean samples found to calibrate trainType: " + trainType;
        return false;
    }

    std::vector<double> flatAccelV;
    std::vector<double> flatAccelA;
    std::vector<double> slopeV;
    std::vector<double> slopeA;
    std::vector<double> slopeG;
    std::vector<double> brakeDecels;

    // Collect clean full-speed-range accel/decel samples (including 0-70 km/h station pull-out
    // and pre-braking half of short non-full-speed hops), surgically excluding:
    //   1. Speed-limit cruise plateaus (|a| < 0.08) and their +/- 1.0s (+/- 5 frames) buffers
    //   2. Accel<->Brake sign-flip peaks and stop boundaries (+/- 0.6s / +/- 3 frames)
    for (const auto& [tripPtr, spans] : calibrationTrips) {
        if (!tripPtr || tripPtr->trainType != trainType) continue;
        const auto& samples = tripPtr->samples;

        for (const auto& span : spans) {
            if (span.dirtySignalStop) continue;
            const auto& e0 = span.fromEvent;
            const auto& e1 = span.toEvent;
            const size_t iStart = e0.wheelMoveSampleIdx;
            const size_t iEnd = e1.arrivalSampleIdx;
            if (iEnd <= iStart + 10) continue;

            for (size_t i = iStart + 3; i + 3 < iEnd; ++i) {
                const auto& smp = samples[i];
                if (smp.state != VehicleState::EN_ROUTE) continue;

                const double dt = samples[i + 2].timeSec - samples[i - 2].timeSec;
                if (dt < 0.25 || dt > 1.2) continue;

                const double a = localAccelAt(samples, i);
                const bool isAccel = (a > 0.08 && smp.speedMs < peakSpeedMs - 0.5);
                const bool isBrake = (a < -0.35 && smp.speedMs > 2.0);
                if (!isAccel && !isBrake) continue;

                // Check +/- 3 frames: all EN_ROUTE and no accel/brake sign flip
                bool cleanTransition = true;
                for (size_t k = i - 3; k <= i + 3; ++k) {
                    if (samples[k].state != VehicleState::EN_ROUTE) {
                        cleanTransition = false;
                        break;
                    }
                    const double ak = localAccelAt(samples, k);
                    if ((isAccel && ak <= 0.0) || (isBrake && ak >= 0.0)) {
                        cleanTransition = false;
                        break;
                    }
                }
                if (!cleanTransition) continue;

                // Check +/- 5 frames (~1.0s): no speed-cap cruise plateau (|a| < 0.08)
                bool nearPlateau = false;
                const size_t pLo = (i >= iStart + 5) ? (i - 5) : iStart;
                const size_t pHi = std::min(iEnd - 1, i + 5);
                for (size_t k = pLo; k <= pHi; ++k) {
                    if (std::abs(localAccelAt(samples, k)) < 0.08) {
                        nearPlateau = true;
                        break;
                    }
                }
                if (nearPlateau) continue;

                const double grade = localGradeAt(samples, i);
                if (isBrake) {
                    brakeDecels.push_back(-a);
                } else {
                    if (std::abs(grade) < 0.002) {
                        flatAccelV.push_back(smp.speedMs);
                        flatAccelA.push_back(a);
                    } else if (std::abs(grade) > 0.004) {
                        slopeV.push_back(smp.speedMs);
                        slopeA.push_back(a);
                        slopeG.push_back(grade);
                    }
                }
            }
        }
    }

    if (brakeDecels.empty()) {
        errorMsg = "Insufficient mainline braking samples for trainType: " + trainType;
        return false;
    }

    TrainDynamics dyn;
    dyn.trainType = trainType;
    dyn.trainLengthM = trainLengthM;
    dyn.maxSpeedMs = peakSpeedMs;
    dyn.decelMs2 = computeMedian(brakeDecels);

    // Bin flat acceleration in 3 m/s intervals
    const double binWidth = 3.0;
    const int maxBin = static_cast<int>(std::ceil(peakSpeedMs / binWidth));
    std::vector<AccelBin> populated;
    for (int b = 0; b <= maxBin; ++b) {
        const double vLow = b * binWidth;
        const double vHigh = (b + 1) * binWidth;
        std::vector<double> bucket;
        for (size_t idx = 0; idx < flatAccelV.size(); ++idx) {
            if (flatAccelV[idx] >= vLow && flatAccelV[idx] < vHigh) {
                bucket.push_back(flatAccelA[idx]);
            }
        }
        if (bucket.size() >= 3) {
            populated.push_back({0.5 * (vLow + vHigh), computeMedian(bucket)});
        }
    }

    if (populated.size() < 2) {
        errorMsg = "Insufficient clean flat acceleration samples outside station throats for: " + trainType;
        return false;
    }

    // Extrapolate smoothly down to v = 0 if low-speed bins happened inside station throats
    if (populated[0].speedMs > 1.0) {
        const double slope = (populated[1].accelMs2 - populated[0].accelMs2) /
                             std::max(1e-4, populated[1].speedMs - populated[0].speedMs);
        const double a0 = std::max(0.25, populated[0].accelMs2 - slope * populated[0].speedMs);
        populated.insert(populated.begin(), {0.0, a0});
    }
    dyn.accelCurve = std::move(populated);

    // Fit k_slope = (a_flat(v) - a_actual) / grade
    std::vector<double> kVals;
    for (size_t i = 0; i < slopeV.size(); ++i) {
        const double k = (dyn.getAccel(slopeV[i]) - slopeA[i]) / slopeG[i];
        if (k > 0.0 && k < 15.0) {
            kVals.push_back(k);
        }
    }
    if (kVals.size() >= 10) {
        dyn.slopeCoeff = computeMedian(kVals);
    } else {
        dyn.slopeCoeff = 3.0;  // standard TF2 baseline when track is entirely flat
    }

    graph.trainDynamics[trainType] = dyn;
    return true;
}

void refineSpeedLimitEnvelopes(
    NetworkGraph& graph,
    const TripRecord& expressTrip,
    const std::vector<SegmentSpan>& spans) {

    if (!graph.trainDynamics.count(expressTrip.trainType)) return;
    const auto& dyn = graph.trainDynamics.at(expressTrip.trainType);

    for (const auto& span : spans) {
        if (span.dirtySignalStop) continue;
        if (!graph.segments.count(span.segmentId)) continue;
        auto& seg = graph.segments.at(span.segmentId);

        const size_t i0 = span.fromEvent.wheelMoveSampleIdx;
        const size_t i1 = span.toEvent.arrivalSampleIdx;
        const double sBase = span.fromEvent.cumDistM;
        double lastEnvDist = -100.0;

        std::vector<std::pair<double, double>> newEnv;
        for (size_t i = i0; i <= i1; ++i) {
            const double localDist = std::max(0.0, expressTrip.samples[i].cumDistM - sBase);
            if (i == i0 || i == i1 || localDist - lastEnvDist >= 10.0) {
                const double v = expressTrip.samples[i].speedMs;
                const double a = localAccelAt(expressTrip.samples, i);
                const double grade = localGradeAt(expressTrip.samples, i);
                const double expectedA = dyn.getAccel(v) - dyn.slopeCoeff * grade;

                double lim = dyn.maxSpeedMs;
                if (v > 5.0 && v < dyn.maxSpeedMs - 0.8 && expectedA > 0.08 && std::abs(a) <= 0.05) {
                    lim = v;
                }
                newEnv.emplace_back(localDist, lim);
                lastEnvDist = localDist;
            }
        }
        if (seg.speedLimitEnvelope.empty()) {
            seg.speedLimitEnvelope = std::move(newEnv);
        } else {
            // Keep the higher observed limit if another faster train ran on this physical segment
            for (size_t idx = 0; idx < newEnv.size() && idx < seg.speedLimitEnvelope.size(); ++idx) {
                seg.speedLimitEnvelope[idx].second =
                    std::max(seg.speedLimitEnvelope[idx].second, newEnv[idx].second);
            }
        }
    }

    calibratePassThroughBoxes(graph, expressTrip, spans);
}

void calibratePassThroughBoxes(
    NetworkGraph& graph,
    const TripRecord& expressTrip,
    const std::vector<SegmentSpan>& spans) {

    if (!graph.trainDynamics.count(expressTrip.trainType)) return;
    const auto& dyn = graph.trainDynamics.at(expressTrip.trainType);
    const auto& samples = expressTrip.samples;

    const auto sampleProfileAt = [](const auto& profile, double offset) {
        const auto right = std::lower_bound(
            profile.begin(), profile.end(), offset,
            [](const auto& point, double distance) { return point.first < distance; });
        if (right == profile.end()) return profile.back().second;
        if (right == profile.begin() || right->first == offset) return right->second;
        const auto left = right - 1;
        const double fraction = (offset - left->first) / (right->first - left->first);
        return left->second + fraction * (right->second - left->second);
    };

    for (size_t k = 0; k + 1 < spans.size(); ++k) {
        const auto& inSpan = spans[k];
        const auto& outSpan = spans[k + 1];
        const auto& pass = inSpan.toEvent;
        if (inSpan.dirtySignalStop || outSpan.dirtySignalStop ||
            pass.nodeId != outSpan.fromEvent.nodeId ||
            pass.isStop || outSpan.fromEvent.isStop ||
            inSpan.segmentId == outSpan.segmentId ||
            pass.arrivalSampleIdx != outSpan.fromEvent.arrivalSampleIdx) {
            continue;
        }

        const double sPass = pass.cumDistM;
        const double inLen = std::max(0.0, sPass - inSpan.fromEvent.cumDistM);
        const double outLen = std::max(0.0, outSpan.toEvent.cumDistM - sPass);
        const double preDist = std::min(600.0, 0.45 * inLen);
        const double postDist = std::min(600.0, 0.45 * outLen);
        if (preDist < 50.0 || postDist < 50.0) continue;

        const size_t i0 = inSpan.fromEvent.wheelMoveSampleIdx;
        const size_t i1 = outSpan.toEvent.arrivalSampleIdx;
        if (i0 >= samples.size() || i1 >= samples.size() || i0 >= i1) continue;

        size_t first = samples.size();
        size_t last = samples.size();
        double minV = samples[i0].speedMs;
        for (size_t i = i0; i <= i1; ++i) {
            const double offset = samples[i].cumDistM - sPass;
            if (offset < -preDist) continue;
            if (offset > postDist) break;
            if (first == samples.size()) {
                first = i;
                minV = samples[i].speedMs;
            }
            minV = std::min(minV, samples[i].speedMs);
            last = i;
        }
        if (first == last || minV < 2.0) continue;

        std::vector<std::pair<double, double>> newProfile;
        for (size_t i = first; i <= last; ++i) {
            const double offset = samples[i].cumDistM - sPass;
            if (!newProfile.empty() && i != last && offset - newProfile.back().first < 10.0) {
                continue;
            }

            const double v = samples[i].speedMs;
            const double a = localAccelAt(samples, i);
            const double grade = localGradeAt(samples, i);
            const double expectedA = dyn.getAccel(v) - dyn.slopeCoeff * grade;
            double lim = dyn.maxSpeedMs;
            if (v > 2.0 && v < dyn.maxSpeedMs - 0.5 && (a <= 0.06 || expectedA - a > 0.08)) {
                lim = v;
            }
            if (!newProfile.empty() && offset == newProfile.back().first) {
                newProfile.back().second = std::max(newProfile.back().second, lim);
            } else {
                newProfile.emplace_back(offset, lim);
            }
        }
        if (newProfile.size() < 2) continue;

        const auto key = NetworkGraph::passThroughKey(
            inSpan.segmentId, outSpan.segmentId, expressTrip.trainType);
        auto& box = graph.passThroughBoxes[key];
        if (box.throatSpeedProfile.empty()) {
            box = {inSpan.segmentId, outSpan.segmentId, pass.nodeId, expressTrip.trainType,
                   preDist, postDist, std::move(newProfile)};
            continue;
        }

        // Preserve the knots from both runs, comparing speeds only within each run's window.
        const auto& existing = box.throatSpeedProfile;
        std::set<double> offsets;
        for (const auto& point : existing) offsets.insert(point.first);
        for (const auto& point : newProfile) offsets.insert(point.first);

        std::vector<std::pair<double, double>> merged;
        merged.reserve(offsets.size());
        for (const double offset : offsets) {
            double limit;
            if (offset < -box.preDistM || offset > box.postDistM) {
                limit = sampleProfileAt(newProfile, offset);
            } else {
                limit = sampleProfileAt(existing, offset);
                if (offset >= -preDist && offset <= postDist) {
                    limit = std::max(limit, sampleProfileAt(newProfile, offset));
                }
            }
            merged.emplace_back(offset, limit);
        }
        box.preDistM = std::max(box.preDistM, preDist);
        box.postDistM = std::max(box.postDistM, postDist);
        box.throatSpeedProfile = std::move(merged);
    }
}

}  // namespace tpf2
