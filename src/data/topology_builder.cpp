#include "data/topology_builder.h"

#include "core/analyzer.h"
#include "core/i18n.h"
#include "core/types.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tpft {

namespace {

double dist2D(double x1, double y1, double x2, double y2) {
    return std::hypot(x2 - x1, y2 - y1);
}

double pointToSegmentDist2D(const QPointF& p, const QPointF& a, const QPointF& b) {
    const double abx = b.x() - a.x();
    const double aby = b.y() - a.y();
    const double len2 = abx * abx + aby * aby;
    if (len2 < 1e-8) return dist2D(p.x(), p.y(), a.x(), a.y());
    double t = ((p.x() - a.x()) * abx + (p.y() - a.y()) * aby) / len2;
    t = std::max(0.0, std::min(1.0, t));
    const double projX = a.x() + t * abx;
    const double projY = a.y() + t * aby;
    return dist2D(p.x(), p.y(), projX, projY);
}

double pointToPolylineDist2D(const QPointF& p, const QVector<QPointF>& poly) {
    if (poly.isEmpty()) return 1e9;
    if (poly.size() == 1) return dist2D(p.x(), p.y(), poly[0].x(), poly[0].y());
    double best = 1e9;
    for (int i = 0; i + 1 < poly.size(); ++i) {
        best = std::min(best, pointToSegmentDist2D(p, poly[i], poly[i + 1]));
    }
    return best;
}

int inferSpeedTierKmh(double peakSpeedKmh) {
    const int tiers[] = {60, 80, 100, 120, 140, 160, 200, 250, 300, 350, 400};
    int best = 120;
    double bestDiff = 1e9;
    for (int t : tiers) {
        const double diff = std::abs(peakSpeedKmh - (t - 4.0));
        if (diff < bestDiff) {
            bestDiff = diff;
            best = t;
        }
    }
    return best;
}

QVector<QPointF> buildSimplifiedPolyline(const QVector<TrajectoryPoint>& pts,
                                         int startIdx,
                                         int endIdx,
                                         bool reverseOrder,
                                         const StationNode& canonFromNode,
                                         const StationNode& canonToNode,
                                         double* outLengthM,
                                         double* outMaxSpeedKmh,
                                         QSet<int>* outMidEdgeIds) {
    QVector<QPointF> raw;
    double totalLen = 0.0;
    double maxSpdKmh = 0.0;

    const int lo = std::max(0, std::min(startIdx, endIdx));
    const int hi = std::min(static_cast<int>(pts.size()) - 1, std::max(startIdx, endIdx));

    const int fromNodeInt = canonFromNode.id.toInt();
    const int toNodeInt = canonToNode.id.toInt();

    for (int k = lo; k <= hi; ++k) {
        maxSpdKmh = std::max(maxSpdKmh, pts[k].speedMs * 3.6);
        if (k > lo) {
            const double dt = std::max(0.0, pts[k].timeSec - pts[k - 1].timeSec);
            const double dp = dist2D(pts[k - 1].x, pts[k - 1].y, pts[k].x, pts[k].y);
            const double maxReasonable = std::max(30.0, (pts[k - 1].speedMs + pts[k].speedMs) * dt * 1.5 + 5.0);
            if (pts[k].state == 2 || pts[k - 1].state == 2) {
                continue;
            }
            if (dp > maxReasonable) {
                totalLen += 0.5 * (pts[k - 1].speedMs + pts[k].speedMs) * dt;
                continue;
            }
            totalLen += dp;
        }

        const bool insideEndStation =
            (pts[k].inStationGroupId > 0 &&
             (pts[k].inStationGroupId == fromNodeInt || pts[k].inStationGroupId == toNodeInt));
        const double dFrom = dist2D(pts[k].x, pts[k].y, canonFromNode.x, canonFromNode.y);
        const double dTo = dist2D(pts[k].x, pts[k].y, canonToNode.x, canonToNode.y);
        if (insideEndStation || dFrom < 75.0 || dTo < 75.0) {
            continue;
        }

        const QPointF pt(pts[k].x, pts[k].y);
        if (raw.isEmpty() || dist2D(raw.back().x(), raw.back().y(), pt.x(), pt.y()) >= 18.0) {
            raw.push_back(pt);
        }
    }

    if (outMidEdgeIds) {
        const int margin = std::max(2, (hi - lo) / 6);
        for (int k = lo + margin; k <= hi - margin; ++k) {
            if (pts[k].inStationGroupId == 0 && pts[k].edgeEntityId > 0) {
                outMidEdgeIds->insert(pts[k].edgeEntityId);
            }
        }
    }

    if (reverseOrder) {
        std::reverse(raw.begin(), raw.end());
    }

    // Anchor both ends smoothly to exact station coordinates so lines never crack/split at stations
    QVector<QPointF> anchored;
    anchored.reserve(raw.size() + 2);
    anchored.push_back(QPointF(canonFromNode.x, canonFromNode.y));
    for (const QPointF& p : raw) {
        anchored.push_back(p);
    }
    anchored.push_back(QPointF(canonToNode.x, canonToNode.y));

    // Trim any platform-overshoot tail at either station end (e.g. train nose stopping at far end of a long platform)
    auto trimTail = [](QVector<QPointF>& poly, bool atEnd) {
        if (poly.size() < 4) return;
        const QPointF anchor = atEnd ? poly.back() : poly.front();
        // Pick a corridor reference point ~200-400m away from anchor along the polyline
        QPointF ref = atEnd ? poly[poly.size() - 2] : poly[1];
        if (atEnd) {
            for (int i = poly.size() - 2; i >= 1; --i) {
                ref = poly[i];
                if (dist2D(ref.x(), ref.y(), anchor.x(), anchor.y()) >= 220.0) break;
            }
        } else {
            for (int i = 1; i <= poly.size() - 2; ++i) {
                ref = poly[i];
                if (dist2D(ref.x(), ref.y(), anchor.x(), anchor.y()) >= 220.0) break;
            }
        }
        const double dx = ref.x() - anchor.x();
        const double dy = ref.y() - anchor.y();
        if (dx * dx + dy * dy < 1.0) return;

        if (atEnd) {
            while (poly.size() > 3) {
                const QPointF& p = poly[poly.size() - 2];
                const double d = dist2D(p.x(), p.y(), anchor.x(), anchor.y());
                if (d > 260.0) break;
                const double dot = (p.x() - anchor.x()) * dx + (p.y() - anchor.y()) * dy;
                if (dot <= 0.0) {
                    poly.remove(poly.size() - 2);
                } else {
                    break;
                }
            }
        } else {
            while (poly.size() > 3) {
                const QPointF& p = poly[1];
                const double d = dist2D(p.x(), p.y(), anchor.x(), anchor.y());
                if (d > 260.0) break;
                const double dot = (p.x() - anchor.x()) * dx + (p.y() - anchor.y()) * dy;
                if (dot <= 0.0) {
                    poly.remove(1);
                } else {
                    break;
                }
            }
        }
    };
    trimTail(anchored, false);
    trimTail(anchored, true);

    if (outLengthM) {
        *outLengthM = std::max(totalLen, dist2D(canonFromNode.x, canonFromNode.y, canonToNode.x, canonToNode.y));
    }
    if (outMaxSpeedKmh) *outMaxSpeedKmh = maxSpdKmh;
    return anchored;
}

double edgeOverlapRatio(const QSet<int>& a, const QSet<int>& b) {
    if (a.isEmpty() || b.isEmpty()) return -1.0;
    int inter = 0;
    for (int id : a) {
        if (b.contains(id)) ++inter;
    }
    const int minSize = std::min(a.size(), b.size());
    return (minSize > 0) ? (static_cast<double>(inter) / static_cast<double>(minSize)) : 0.0;
}

struct CorridorComparison {
    double overlapRatio = 0.0;       // [0..1] fraction of interior corridor within 8.5m (or shared edges)
    double maxDivergentSpanM = 0.0;  // longest contiguous interior run > 8.5m from existing polyline
    double medianDistM = 1e9;
};

CorridorComparison compareCorridorGeometry(const QVector<QPointF>& candPoly,
                                           const QVector<QPointF>& existingPoly,
                                           const QSet<int>& candMidEdges,
                                           const QSet<int>& existingMidEdges) {
    CorridorComparison res;
    if (candPoly.size() < 2 || existingPoly.size() < 2) return res;

    // Precompute cumulative distance along candPoly so we can exclude large-station throat zones
    QVector<double> cum(candPoly.size(), 0.0);
    for (int i = 1; i < candPoly.size(); ++i) {
        cum[i] = cum[i - 1] + dist2D(candPoly[i - 1].x(), candPoly[i - 1].y(), candPoly[i].x(), candPoly[i].y());
    }
    const double polyTotalLen = cum.back();
    // Exclude standard multi-track station platforms & turnout throats (up to 400m or 25% from each station center)
    const double throatTrimM = std::min(400.0, 0.25 * polyTotalLen);

    constexpr double kNearThresholdM = 8.5;
    double totalLen = 0.0;
    double nearLen = 0.0;
    double curDivLen = 0.0;
    double maxDivLen = 0.0;

    std::vector<double> dists;
    dists.reserve(static_cast<size_t>(candPoly.size()));

    for (int i = 1; i + 1 < candPoly.size(); ++i) {
        if (cum[i] < throatTrimM || (polyTotalLen - cum[i]) < throatTrimM) {
            curDivLen = 0.0;
            continue;
        }
        const double d = pointToPolylineDist2D(candPoly[i], existingPoly);
        dists.push_back(d);

        const double segStep = dist2D(candPoly[i - 1].x(), candPoly[i - 1].y(), candPoly[i].x(), candPoly[i].y());
        totalLen += segStep;
        if (d <= kNearThresholdM) {
            nearLen += segStep;
            curDivLen = 0.0;
        } else {
            curDivLen += segStep;
            maxDivLen = std::max(maxDivLen, curDivLen);
        }
    }

    if (!dists.empty()) {
        std::sort(dists.begin(), dists.end());
        res.medianDistM = dists[dists.size() / 2];
    } else {
        // Very short segment completely inside station throats
        res.medianDistM = 0.0;
    }

    const double geomOverlap = (totalLen > 1.0) ? (nearLen / totalLen) : (res.medianDistM <= kNearThresholdM ? 1.0 : 0.0);
    const double edgeOverlap = edgeOverlapRatio(candMidEdges, existingMidEdges);
    res.overlapRatio = (edgeOverlap >= 0.0) ? std::max(geomOverlap, edgeOverlap) : geomOverlap;
    res.maxDivergentSpanM = maxDivLen;
    return res;
}

tpf2::TripRecord buildCoreTrip(const RecordedTrack& track, const QString& rulerId) {
    tpf2::TripRecord trip;
    trip.tripId = (track.sessionLabel + QLatin1Char('_') + track.vehicleId).toStdString();
    trip.lineName = track.lineName.toStdString();
    trip.trainType = rulerId.toStdString();
    trip.trainLengthM = 500.0;
    trip.samples.reserve(static_cast<size_t>(track.points.size()));

    for (const TrajectoryPoint& pt : track.points) {
        tpf2::TelemetrySample s;
        s.timeSec = pt.timeSec;
        s.pos = {pt.x, pt.y, pt.z};
        s.speedMs = pt.speedMs;
        s.state = (pt.state == 2) ? tpf2::VehicleState::AT_TERMINAL : tpf2::VehicleState::EN_ROUTE;
        s.doorsOpen = pt.doorsOpen;
        s.doorDirty = pt.doorDirty;
        s.stopIndex = pt.stopIndex;
        s.lineId = pt.lineId;
        s.inStationGroupId = pt.inStationGroupId;
        s.edgeEntityId = pt.edgeEntityId;
        trip.samples.push_back(s);
    }
    return trip;
}

std::map<std::string, tpf2::NodeInfo> buildCoreNodes(const QMap<QString, StationNode>& nodes) {
    std::map<std::string, tpf2::NodeInfo> out;
    for (auto it = nodes.constBegin(); it != nodes.constEnd(); ++it) {
        tpf2::NodeInfo ni;
        ni.id = it->id.toStdString();
        ni.name = it->name.toStdString();
        ni.pos = {it->x, it->y, it->z};
        ni.isWaypoint = it->isWaypoint;
        if (!it->mergedAnchors.isEmpty()) {
            ni.extraAnchors.reserve(static_cast<size_t>(it->mergedAnchors.size()));
            for (const auto& anc : it->mergedAnchors) {
                ni.extraAnchors.push_back({anc.x, anc.y, anc.z});
            }
        }
        out.emplace(ni.id, std::move(ni));
    }
    return out;
}

bool hasSignalHoldInSpan(const tpf2::TripRecord& trip, size_t i0, size_t i1, double s0, double s1) {
    double maxHoldSec = 0.0;
    double curHoldStart = -1.0;
    for (size_t i = i0; i <= i1 && i < trip.samples.size(); ++i) {
        const auto& smp = trip.samples[i];
        if (smp.state == tpf2::VehicleState::EN_ROUTE &&
            smp.inStationGroupId == 0 &&
            smp.speedMs >= 0.0 &&
            smp.speedMs < 0.5 &&
            (smp.cumDistM - s0) > 15.0 &&
            (s1 - smp.cumDistM) > 15.0) {
            if (curHoldStart < 0.0) curHoldStart = smp.timeSec;
            maxHoldSec = std::max(maxHoldSec, smp.timeSec - curHoldStart);
        } else {
            curHoldStart = -1.0;
        }
    }
    return maxHoldSec >= 1.0;
}

double interpStoredAccel(const StoredTrainDynamics& dyn, double speedMs) {
    if (dyn.accelCurve.isEmpty()) return 0.0;
    if (speedMs <= dyn.accelCurve.front().first) return dyn.accelCurve.front().second;
    if (speedMs >= dyn.accelCurve.back().first) return dyn.accelCurve.back().second;
    for (int i = 0; i + 1 < dyn.accelCurve.size(); ++i) {
        const auto& a = dyn.accelCurve[i];
        const auto& b = dyn.accelCurve[i + 1];
        if (speedMs >= a.first && speedMs <= b.first) {
            const double t = (speedMs - a.first) / std::max(1e-6, b.first - a.first);
            return a.second + t * (b.second - a.second);
        }
    }
    return dyn.accelCurve.back().second;
}

// Returns a similarity score >= 0 if dynamics are very similar, or -1.0 if clearly different.
// When `ignorePeakSpeedDiff` is true (e.g. same speedTier + same firstCoachName), short-hop
// stopping runs that did not reach full top speed still match faster non-stop runs of the same train
// as long as their overlapping acceleration curve and braking deceleration agree.
double dynamicsSimilarityScore(const tpf2::TrainDynamics& a,
                               const StoredTrainDynamics& b,
                               bool ignorePeakSpeedDiff = false) {
    if (!b.valid || a.accelCurve.empty() || b.accelCurve.isEmpty()) return -1.0;

    const double maxVRef = std::max({10.0, a.maxSpeedMs, b.maxSpeedMs});
    const double vDiff = std::abs(a.maxSpeedMs - b.maxSpeedMs);
    if (!ignorePeakSpeedDiff && vDiff > std::max(3.0, 0.08 * maxVRef)) return -1.0;

    const double decelRef = std::max({0.5, a.decelMs2, b.decelMs2});
    const double dDiff = std::abs(a.decelMs2 - b.decelMs2);
    if (dDiff > std::max(0.25, 0.18 * decelRef)) return -1.0;

    const double vLo = std::max(a.accelCurve.front().speedMs, b.accelCurve.front().first);
    const double vHi = std::min(a.accelCurve.back().speedMs, b.accelCurve.back().first);
    std::vector<double> relDiffs;
    std::vector<double> absDiffs;
    if (vHi > vLo + 1.0) {
        for (double v = vLo; v <= vHi + 0.1; v += 3.0) {
            const double aa = a.getAccel(v);
            const double ab = interpStoredAccel(b, v);
            const double absD = std::abs(aa - ab);
            const double ref = std::max({0.15, std::abs(aa), std::abs(ab)});
            absDiffs.push_back(absD);
            relDiffs.push_back(absD / ref);
        }
    }
    if (!relDiffs.empty()) {
        std::sort(relDiffs.begin(), relDiffs.end());
        std::sort(absDiffs.begin(), absDiffs.end());
        const double medRel = relDiffs[relDiffs.size() / 2];
        const double medAbs = absDiffs[absDiffs.size() / 2];
        if (medRel > 0.18 && medAbs > 0.12) return -1.0;
        return (ignorePeakSpeedDiff ? 0.0 : vDiff / maxVRef) + dDiff / decelRef + medRel;
    }
    return (ignorePeakSpeedDiff ? 0.0 : vDiff / maxVRef) + dDiff / decelRef;
}

StoredTrainDynamics toStoredDynamics(const tpf2::TrainDynamics& dyn) {
    StoredTrainDynamics out;
    out.valid = true;
    out.trainLengthM = dyn.trainLengthM;
    out.maxSpeedMs = dyn.maxSpeedMs;
    out.decelMs2 = dyn.decelMs2;
    out.slopeCoeff = dyn.slopeCoeff;
    out.accelCurve.reserve(static_cast<int>(dyn.accelCurve.size()));
    for (const auto& bin : dyn.accelCurve) {
        out.accelCurve.push_back({bin.speedMs, bin.accelMs2});
    }
    return out;
}

QString nodeLabel(const QMap<QString, StationNode>& nodes, const QString& id) {
    const auto it = nodes.constFind(id);
    return it == nodes.constEnd() || it->name.isEmpty() ? id : it->name;
}

QString segmentDescription(const ProfilerModel& model, const PhysicalSegment& segment) {
    return nodeLabel(model.nodes, segment.fromNodeId) + QStringLiteral(" ↔ ")
         + nodeLabel(model.nodes, segment.toNodeId);
}

PruneObsoleteSummary pruneNodes(ProfilerModel& model,
                                const QMap<QString, StationNode>& validNodes,
                                QStringList* removedDescriptions) {
    PruneObsoleteSummary summary;
    if (validNodes.isEmpty()) return summary;

    QStringList obsoleteNodeIds;
    for (auto it = model.nodes.constBegin(); it != model.nodes.constEnd(); ++it) {
        bool stillValid = validNodes.contains(it.key());
        if (!stillValid && it->isMergedWaypoint()) {
            for (const auto& anc : it->mergedAnchors) {
                if (validNodes.contains(anc.sourceId)) {
                    stillValid = true;
                    break;
                }
            }
        }
        if (!stillValid) {
            obsoleteNodeIds.push_back(it.key());
            summary.removedNodeNames.push_back(it->name.isEmpty() ? it.key() : it->name);
        }
    }
    if (obsoleteNodeIds.isEmpty()) return summary;

    auto orientedPoly = [](const QVector<QPointF>& poly, bool fwd) -> QVector<QPointF> {
        if (fwd || poly.size() <= 1) return poly;
        QVector<QPointF> rev = poly;
        std::reverse(rev.begin(), rev.end());
        return rev;
    };
    auto concatPoly = [](const QVector<QPointF>& a, const QVector<QPointF>& b) -> QVector<QPointF> {
        QVector<QPointF> out = a;
        if (!b.isEmpty()) {
            const int startIdx = (!out.isEmpty() && dist2D(out.back().x(), out.back().y(), b.front().x(), b.front().y()) < 1.0) ? 1 : 0;
            out.reserve(out.size() + b.size() - startIdx);
            for (int i = startIdx; i < b.size(); ++i) {
                out.push_back(b[i]);
            }
        }
        return out;
    };
    auto concatProfile = [](const QVector<QPair<double, double>>& p1, double len1,
                            const QVector<QPair<double, double>>& p2) -> QVector<QPair<double, double>> {
        QVector<QPair<double, double>> out = p1;
        out.reserve(out.size() + p2.size());
        for (const auto& kv : p2) {
            out.push_back({kv.first + len1, kv.second});
        }
        return out;
    };
    auto nextParallelIdx = [&](const QString& fromId, const QString& toId) -> int {
        int maxIdx = 0;
        for (auto it = model.segments.constBegin(); it != model.segments.constEnd(); ++it) {
            if (it->fromNodeId == fromId && it->toNodeId == toId) {
                maxIdx = std::max(maxIdx, it->parallelIndex);
            }
        }
        return maxIdx + 1;
    };

    // Process obsolete nodes one by one so chains of deleted intermediate stations (A-B1-B2-C)
    // stitch cleanly end-to-end before obsolete segments are deleted.
    for (const QString& obsId : obsoleteNodeIds) {
        QStringList incidentIds;
        for (auto it = model.segments.constBegin(); it != model.segments.constEnd(); ++it) {
            if (it->fromNodeId == obsId || it->toNodeId == obsId) {
                incidentIds.push_back(it.key());
            }
        }

        // Try stitching every eligible pair (seg1, seg2) that had real non-stop pass-through at obsId
        for (int i = 0; i < incidentIds.size(); ++i) {
            for (int j = i + 1; j < incidentIds.size(); ++j) {
                if (!model.segments.contains(incidentIds[i]) || !model.segments.contains(incidentIds[j])) continue;
                const PhysicalSegment s1 = model.segments.value(incidentIds[i]);
                const PhysicalSegment s2 = model.segments.value(incidentIds[j]);

                const QString endA = (s1.fromNodeId == obsId) ? s1.toNodeId : s1.fromNodeId;
                const QString endC = (s2.fromNodeId == obsId) ? s2.toNodeId : s2.fromNodeId;
                if (endA == endC || endA == obsId || endC == obsId) continue;

                // Determine which rulers genuinely passed non-stop through obsId between s1 and s2
                QVector<int> eligibleRulerIndices;
                for (int ri = 0; ri < model.rulers.size(); ++ri) {
                    const RulerProfile& ruler = model.rulers[ri];
                    const auto it1 = ruler.segments.constFind(s1.id);
                    const auto it2 = ruler.segments.constFind(s2.id);
                    if (it1 == ruler.segments.constEnd() || it2 == ruler.segments.constEnd()) continue;
                    if (!it1->hasBodyData || !it2->hasBodyData) continue;

                    const bool bPass1 = (s1.fromNodeId == obsId) ? it1->fromHasPassThrough : it1->toHasPassThrough;
                    const bool bPass2 = (s2.fromNodeId == obsId) ? it2->fromHasPassThrough : it2->toHasPassThrough;
                    if (!bPass1 || !bPass2) continue;

                    // At junctions with >2 incident segments, require an explicit observed passThroughPairs transition
                    if (incidentIds.size() > 2 && !ruler.hasPassThroughTransition(s1.id, s2.id)) continue;

                    eligibleRulerIndices.push_back(ri);
                }
                if (eligibleRulerIndices.isEmpty()) continue;

                // Canonical order: canonFrom < canonTo, with segA: canonFrom -> obsId and segC: obsId -> canonTo
                const bool swapAC = (endA > endC);
                const QString canonFrom = swapAC ? endC : endA;
                const QString canonTo = swapAC ? endA : endC;
                const PhysicalSegment& segA = swapAC ? s2 : s1;
                const PhysicalSegment& segC = swapAC ? s1 : s2;
                const bool segAFwd = (segA.fromNodeId == canonFrom);
                const bool segCFwd = (segC.fromNodeId == obsId);

                const double lenAFwd = (segAFwd ? segA.lengthFwdM : segA.lengthRevM) > 0.0
                    ? (segAFwd ? segA.lengthFwdM : segA.lengthRevM) : segA.lengthM;
                const double lenCFwd = (segCFwd ? segC.lengthFwdM : segC.lengthRevM) > 0.0
                    ? (segCFwd ? segC.lengthFwdM : segC.lengthRevM) : segC.lengthM;
                const double lenARev = (segAFwd ? segA.lengthRevM : segA.lengthFwdM) > 0.0
                    ? (segAFwd ? segA.lengthRevM : segA.lengthFwdM) : segA.lengthM;
                const double lenCRev = (segCFwd ? segC.lengthRevM : segC.lengthFwdM) > 0.0
                    ? (segCFwd ? segC.lengthRevM : segC.lengthFwdM) : segC.lengthM;

                PhysicalSegment stitched;
                stitched.fromNodeId = canonFrom;
                stitched.toNodeId = canonTo;
                stitched.parallelIndex = nextParallelIdx(canonFrom, canonTo);
                stitched.id = QStringLiteral("seg_%1_%2_%3")
                    .arg(canonFrom, canonTo).arg(stitched.parallelIndex);
                stitched.lengthFwdM = lenAFwd + lenCFwd;
                stitched.lengthRevM = lenCRev + lenARev;
                stitched.lengthM = 0.5 * (stitched.lengthFwdM + stitched.lengthRevM);
                stitched.maxSpeedKmh = std::max(segA.maxSpeedKmh, segC.maxSpeedKmh);
                stitched.polyline = concatPoly(
                    orientedPoly(segA.polyline, segAFwd),
                    orientedPoly(segC.polyline, segCFwd));
                const QVector<QPointF>& segAFwdPoly = segA.polylineFwd.isEmpty()
                    ? segA.polyline : segA.polylineFwd;
                const QVector<QPointF>& segCFwdPoly = segC.polylineFwd.isEmpty()
                    ? segC.polyline : segC.polylineFwd;
                const QVector<QPointF>& segARevPoly = segA.polylineRev.isEmpty()
                    ? segA.polyline : segA.polylineRev;
                const QVector<QPointF>& segCRevPoly = segC.polylineRev.isEmpty()
                    ? segC.polyline : segC.polylineRev;
                if (!segAFwdPoly.isEmpty() && !segCFwdPoly.isEmpty()) {
                    stitched.polylineFwd = concatPoly(
                        orientedPoly(segAFwdPoly, segAFwd),
                        orientedPoly(segCFwdPoly, segCFwd));
                }
                if (!segARevPoly.isEmpty() && !segCRevPoly.isEmpty()) {
                    stitched.polylineRev = concatPoly(
                        orientedPoly(segCRevPoly, !segCFwd),
                        orientedPoly(segARevPoly, !segAFwd));
                }
                if (!segA.returnPolyline.isEmpty() || !segC.returnPolyline.isEmpty()) {
                    const QVector<QPointF>& retA = segA.returnPolyline.isEmpty() ? segA.polyline : segA.returnPolyline;
                    const QVector<QPointF>& retC = segC.returnPolyline.isEmpty() ? segC.polyline : segC.returnPolyline;
                    stitched.returnPolyline = concatPoly(
                        orientedPoly(retA, segAFwd),
                        orientedPoly(retC, segCFwd));
                }
                stitched.midEdgeIds = segA.midEdgeIds;
                for (int eid : segC.midEdgeIds) stitched.midEdgeIds.insert(eid);

                stitched.zProfileFwd = concatProfile(
                    segAFwd ? segA.zProfileFwd : segA.zProfileRev, lenAFwd,
                    segCFwd ? segC.zProfileFwd : segC.zProfileRev);
                stitched.speedLimitFwd = concatProfile(
                    segAFwd ? segA.speedLimitFwd : segA.speedLimitRev, lenAFwd,
                    segCFwd ? segC.speedLimitFwd : segC.speedLimitRev);
                stitched.zProfileRev = concatProfile(
                    segCFwd ? segC.zProfileRev : segC.zProfileFwd, lenCRev,
                    segAFwd ? segA.zProfileRev : segA.zProfileFwd);
                stitched.speedLimitRev = concatProfile(
                    segCFwd ? segC.speedLimitRev : segC.speedLimitFwd, lenCRev,
                    segAFwd ? segA.speedLimitRev : segA.speedLimitFwd);

                model.segments.insert(stitched.id, stitched);
                ++summary.stitchedSegmentCount;

                // Stitch RulerSegmentData & preserve outer passThroughPairs transitions
                for (int ri : eligibleRulerIndices) {
                    RulerProfile& ruler = model.rulers[ri];
                    const RulerSegmentData rA = ruler.segments.value(segA.id);
                    const RulerSegmentData rC = ruler.segments.value(segC.id);

                    RulerSegmentData rNew;
                    rNew.hasBodyData = true;
                    rNew.fromHasStop = segAFwd ? rA.fromHasStop : rA.toHasStop;
                    rNew.fromHasPassThrough = segAFwd ? rA.fromHasPassThrough : rA.toHasPassThrough;
                    rNew.toHasStop = segCFwd ? rC.toHasStop : rC.fromHasStop;
                    rNew.toHasPassThrough = segCFwd ? rC.toHasPassThrough : rC.fromHasPassThrough;
                    rNew.depFwd = segAFwd ? rA.depFwd : rA.depRev;
                    rNew.arrRev = segAFwd ? rA.arrRev : rA.arrFwd;
                    rNew.arrFwd = segCFwd ? rC.arrFwd : rC.arrRev;
                    rNew.depRev = segCFwd ? rC.depRev : rC.depFwd;
                    rNew.minRunTimeSec = (rA.minRunTimeSec > 0.0 && rC.minRunTimeSec > 0.0)
                        ? (rA.minRunTimeSec + rC.minRunTimeSec) : 0.0;
                    rNew.stopToStopTimeSec = 0.0;  // Never sum stop-at-B times; physics uses speed/z/box profiles
                    rNew.maxObservedSpeedKmh = std::max(rA.maxObservedSpeedKmh, rC.maxObservedSpeedKmh);
                    ruler.segments.insert(stitched.id, rNew);

                    // Carry over pass-through transitions at canonFrom (from segA) and canonTo (from segC)
                    QSet<QString> newPairs;
                    for (const QString& pairKey : ruler.passThroughPairs) {
                        const QStringList parts = pairKey.split(QLatin1Char('|'));
                        if (parts.size() != 2) continue;
                        if (parts[0] == segA.id && parts[1] != segC.id) {
                            newPairs.insert(RulerProfile::makeTransitionKey(stitched.id, parts[1]));
                        } else if (parts[1] == segA.id && parts[0] != segC.id) {
                            newPairs.insert(RulerProfile::makeTransitionKey(stitched.id, parts[0]));
                        } else if (parts[0] == segC.id && parts[1] != segA.id) {
                            newPairs.insert(RulerProfile::makeTransitionKey(stitched.id, parts[1]));
                        } else if (parts[1] == segC.id && parts[0] != segA.id) {
                            newPairs.insert(RulerProfile::makeTransitionKey(stitched.id, parts[0]));
                        }
                    }
                    for (const QString& np : newPairs) {
                        ruler.passThroughPairs.insert(np);
                    }
                }
            }
        }

        // Now cascade-delete all segments still touching obsId and remove obsId itself
        for (const QString& segId : incidentIds) {
            QString description;
            if (removedDescriptions) {
                description = segmentDescription(model, model.segments.value(segId));
            }
            if (model.deleteSegmentCascade(segId)) {
                ++summary.removedSegmentCount;
                if (removedDescriptions) removedDescriptions->push_back(description);
            }
        }
        model.nodes.remove(obsId);
        ++summary.removedNodeCount;
    }

    if (summary.removedSegmentCount > 0) {
        model.pruneEmptyRulers();
    }
    std::sort(summary.removedNodeNames.begin(), summary.removedNodeNames.end());
    return summary;
}

}  // namespace

PruneObsoleteSummary pruneObsoleteNodesAndSegments(ProfilerModel& model,
                                                   const QMap<QString, StationNode>& validNodes) {
    return pruneNodes(model, validNodes, nullptr);
}

QString makeTrackKey(const RecordedTrack& track) {
    if (track.points.isEmpty()) return QString();
    return QStringLiteral("%1|%2|%3|%4")
        .arg(track.vehicleId, track.lineId)
        .arg(track.points.size())
        .arg(track.points.front().timeSec, 0, 'f', 1);
}

SaveMapData filterNewTracks(const SaveMapData& saveData, const ProfilerModel& model) {
    SaveMapData filtered;
    filtered.ok = saveData.ok;
    filtered.errorMessage = saveData.errorMessage;
    filtered.mapInfo = saveData.mapInfo;
    filtered.nodes = saveData.nodes;
    filtered.lines = saveData.lines;
    for (const RecordedTrack& t : saveData.tracks) {
        const QString key = makeTrackKey(t);
        if (!key.isEmpty() && !model.importedTrackKeys.contains(key)) {
            filtered.tracks.push_back(t);
        }
    }
    return filtered;
}

namespace {

struct PreviewObservations {
    QMap<QPair<QString, QString>, QStringList> directSegments;
    QMap<QString, ObsoleteDirectSegmentCandidate> candidates;
    QSet<QString> acceptedSegments;
};

void observeStationTriples(const std::vector<tpf2::PassEvent>& events,
                           const ProfilerModel& model, PreviewObservations& observations) {
    auto segmentPassesNearAnchor3D = [&](const PhysicalSegment& seg, double bx, double by, double bz,
                                         bool isWp) -> bool {
        const QVector<QPointF>& poly = !seg.polyline.isEmpty() ? seg.polyline : seg.polylineFwd;
        if (poly.size() < 2) return true;  // Legacy segment without geometry
        double bestDist = 1e18;
        double bestAlong = 0.0;
        double totalLen = 0.0;
        for (int i = 0; i + 1 < poly.size(); ++i) {
            const QPointF& a = poly[i];
            const QPointF& b = poly[i + 1];
            const double dx = b.x() - a.x();
            const double dy = b.y() - a.y();
            const double segLen = std::hypot(dx, dy);
            double t = 0.0;
            if (segLen > 1e-6) {
                t = ((bx - a.x()) * dx + (by - a.y()) * dy) / (segLen * segLen);
                t = std::max(0.0, std::min(1.0, t));
            }
            const double d = std::hypot(bx - (a.x() + t * dx), by - (a.y() + t * dy));
            if (d < bestDist) {
                bestDist = d;
                bestAlong = totalLen + t * segLen;
            }
            totalLen += segLen;
        }
        const double maxDist2D = isWp ? 4.2 : 45.0;
        if (bestDist > maxDist2D) return false;
        if (totalLen > 1.0 && !seg.zProfileFwd.isEmpty()) {
            const double frac = std::max(0.0, std::min(1.0, bestAlong / totalLen));
            const double targetDist = ((seg.lengthFwdM > 1.0) ? seg.lengthFwdM : seg.lengthM) * frac;
            double zEst = seg.zProfileFwd.back().second;
            if (targetDist <= seg.zProfileFwd.front().first) {
                zEst = seg.zProfileFwd.front().second;
            } else {
                for (int i = 0; i + 1 < seg.zProfileFwd.size(); ++i) {
                    if (seg.zProfileFwd[i].first <= targetDist && targetDist <= seg.zProfileFwd[i + 1].first) {
                        const double span = seg.zProfileFwd[i + 1].first - seg.zProfileFwd[i].first;
                        const double t = (span > 1e-6) ? ((targetDist - seg.zProfileFwd[i].first) / span) : 0.0;
                        zEst = seg.zProfileFwd[i].second + t * (seg.zProfileFwd[i + 1].second - seg.zProfileFwd[i].second);
                        break;
                    }
                }
            }
            if (std::abs(zEst - bz) > 5.0) return false;
        }
        return true;
    };
    auto segmentPassesNearNode3D = [&](const PhysicalSegment& seg, const StationNode& bNode) -> bool {
        if (bNode.isMergedWaypoint()) {
            for (const auto& anc : bNode.mergedAnchors) {
                if (segmentPassesNearAnchor3D(seg, anc.x, anc.y, anc.z, true)) return true;
            }
            return false;
        }
        return segmentPassesNearAnchor3D(seg, bNode.x, bNode.y, bNode.z, bNode.isWaypoint);
    };

    for (size_t i = 2; i < events.size(); ++i) {
        const QString a = QString::fromStdString(events[i - 2].nodeId);
        const QString b = QString::fromStdString(events[i - 1].nodeId);
        const QString c = QString::fromStdString(events[i].nodeId);
        if (a == b || b == c || a == c) continue;
        const auto it = observations.directSegments.constFind({std::min(a, c), std::max(a, c)});
        if (it == observations.directSegments.constEnd()) continue;
        const auto bIt = model.nodes.constFind(b);
        for (const QString& id : it.value()) {
            if (observations.candidates.contains(id)) continue;
            if (bIt != model.nodes.constEnd() && model.segments.contains(id)) {
                if (!segmentPassesNearNode3D(model.segments.value(id), bIt.value())) {
                    continue;
                }
            }
            observations.candidates.insert(id, {id, a, c, nodeLabel(model.nodes, a),
                                                nodeLabel(model.nodes, c), nodeLabel(model.nodes, b)});
        }
    }
}

ImportMergeSummary mergeTracks(const SaveMapData& saveData, ProfilerModel& model,
                               const MergeOptions& options, const MergeSaveOptions& saveOptions,
                               PreviewObservations* preview) {
    ImportMergeSummary summary;

    // Work on a copy so Tier-2 warnings without user confirmation leave `model` untouched.
    ProfilerModel working = model;
    working.mapInfo = saveData.mapInfo;
    // Preserve manually merged multi-anchor waypoints so re-syncing saveData never revives
    // their absorbed source waypoints as separate nodes, while keeping anchor coordinates fresh.
    QHash<QString, QString> absorbedWpToLogicalId;
    for (auto wit = working.nodes.constBegin(); wit != working.nodes.constEnd(); ++wit) {
        if (!wit->isMergedWaypoint()) continue;
        for (const auto& anc : wit->mergedAnchors) {
            absorbedWpToLogicalId.insert(anc.sourceId, wit.key());
        }
    }
    for (auto it = saveData.nodes.constBegin(); it != saveData.nodes.constEnd(); ++it) {
        const auto mIt = absorbedWpToLogicalId.constFind(it.key());
        if (mIt != absorbedWpToLogicalId.constEnd() && working.nodes.contains(mIt.value())) {
            StationNode& logical = working.nodes[mIt.value()];
            // Only overwrite a physical anchor's coordinates when `it` is a raw single waypoint
            // from the save file; never overwrite with an already-merged logical midpoint!
            if (!it->isMergedWaypoint()) {
                double sx = 0.0, sy = 0.0, sz = 0.0;
                for (auto& anc : logical.mergedAnchors) {
                    if (anc.sourceId == it.key()) {
                        anc.x = it->x;
                        anc.y = it->y;
                        anc.z = it->z;
                    }
                    sx += anc.x;
                    sy += anc.y;
                    sz += anc.z;
                }
                if (!logical.mergedAnchors.isEmpty()) {
                    const double inv = 1.0 / static_cast<double>(logical.mergedAnchors.size());
                    logical.x = sx * inv;
                    logical.y = sy * inv;
                    logical.z = sz * inv;
                }
            }
            continue;
        }
        StationNode fresh = it.value();
        // Older saves do not carry construction/type metadata. Keep metadata
        // already learned by the project instead of silently downgrading a
        // station to legacy status during a refresh.
        if (working.nodes.contains(it.key())) {
            const StationNode& previous = working.nodes.value(it.key());
            if (fresh.constructionId.isEmpty()) fresh.constructionId = previous.constructionId;
            if (fresh.railKind.isEmpty() || fresh.railKind == QStringLiteral("unknown")) {
                fresh.railKind = previous.railKind;
            }
        }
        working.nodes.insert(it.key(), std::move(fresh));
    }

    // Snap any station whose STATION_GROUP bbox center is > 30m off its actual rail tracks
    // (e.g. a station with a large bus terminal/plaza attached on one side, like 昆山)
    // directly onto the mean coordinate of recorded rail samples inside its frozenEdges!
    {
        struct Acc { double sx = 0.0; double sy = 0.0; int cnt = 0; };
        QMap<QString, Acc> trackCenters;
        for (const RecordedTrack& tr : saveData.tracks) {
            for (const TrajectoryPoint& pt : tr.points) {
                if (pt.inStationGroupId > 0) {
                    const QString sid = QString::number(pt.inStationGroupId);
                    if (working.nodes.contains(sid)) {
                        Acc& a = trackCenters[sid];
                        a.sx += pt.x;
                        a.sy += pt.y;
                        ++a.cnt;
                    }
                }
            }
        }
        for (auto it = trackCenters.constBegin(); it != trackCenters.constEnd(); ++it) {
            if (it->cnt < 5) continue;
            StationNode& n = working.nodes[it.key()];
            const double mx = it->sx / it->cnt;
            const double my = it->sy / it->cnt;
            if (dist2D(n.x, n.y, mx, my) > 30.0) {
                n.x = mx;
                n.y = my;
            }
        }
    }

    const std::map<std::string, tpf2::NodeInfo> coreNodes = buildCoreNodes(working.nodes);

    // Keep owned TripRecords & clean SegmentSpans per ruler for physics calibration
    std::vector<std::unique_ptr<tpf2::TripRecord>> ownedTrips;
    std::map<std::string, std::vector<std::pair<const tpf2::TripRecord*, std::vector<tpf2::SegmentSpan>>>> rulerCalTrips;
    tpf2::NetworkGraph coreGraph;
    coreGraph.nodes = coreNodes;

    QSet<QString> resetDirections;
    QMap<QString, QSet<QString>> resetRulerDirections;
    QSet<QString> remeasuredSegments;

    // Untouched directions retain their seeds. An accepted remeasurement discards
    // its seed immediately before the first sample is aggregated for that direction.
    for (auto sit = working.segments.constBegin(); sit != working.segments.constEnd(); ++sit) {
        const PhysicalSegment& ps = sit.value();
        auto seedDir = [&](bool fwd) {
            const std::string dirId = ps.id.toStdString() + (fwd ? "|fwd" : "|rev");
            tpf2::SegmentData sd;
            sd.segmentId = dirId;
            sd.fromId = (fwd ? ps.fromNodeId : ps.toNodeId).toStdString();
            sd.toId = (fwd ? ps.toNodeId : ps.fromNodeId).toStdString();
            sd.lengthM = fwd ? (ps.lengthFwdM > 1.0 ? ps.lengthFwdM : ps.lengthM)
                             : (ps.lengthRevM > 1.0 ? ps.lengthRevM : ps.lengthM);
            const auto& zp = fwd ? ps.zProfileFwd : ps.zProfileRev;
            for (const auto& p : zp) sd.zProfile.emplace_back(p.first, p.second);
            const auto& sl = fwd ? ps.speedLimitFwd : ps.speedLimitRev;
            for (const auto& p : sl) sd.speedLimitEnvelope.emplace_back(p.first, p.second);
            coreGraph.segments[dirId] = std::move(sd);
        };
        seedDir(true);
        seedDir(false);
    }

    for (const RecordedTrack& track : saveData.tracks) {
        if (track.points.size() < 2) continue;

        double peakSpeedKmh = 0.0;
        for (const auto& pt : track.points) {
            peakSpeedKmh = std::max(peakSpeedKmh, pt.speedMs * 3.6);
        }
        const int speedTier = inferSpeedTierKmh(peakSpeedKmh);
        const QString explicitCoach = track.firstCoachName.trimmed();
        const QString fallbackName = !track.vehicleName.trimmed().isEmpty()
            ? track.vehicleName.trimmed() : track.lineName;
        const QString legacyKey = QStringLiteral("%1|%2").arg(speedTier).arg(
            !explicitCoach.isEmpty() ? explicitCoach : fallbackName);

        // First detect station passes and pre-calibrate this track's own dynamics for similarity matching!
        auto tripPtr = std::make_unique<tpf2::TripRecord>(buildCoreTrip(track, QStringLiteral("__cand__")));
        const std::vector<tpf2::PassEvent> rawEvents = tpf2::detectPassEvents(*tripPtr, coreNodes);
        std::vector<tpf2::PassEvent> events;
        events.reserve(rawEvents.size());
        for (const auto& ev : rawEvents) {
            if (!events.empty() && events.back().nodeId == ev.nodeId) {
                if (ev.isStop && !events.back().isStop) {
                    events.back() = ev;
                } else {
                    events.back().exitSampleIdx = ev.exitSampleIdx;
                    if (!events.back().isStop) {
                        events.back().wheelMoveSampleIdx = ev.wheelMoveSampleIdx;
                        events.back().wheelMoveTimeSec = ev.wheelMoveTimeSec;
                    }
                }
            } else {
                events.push_back(ev);
            }
        }
        if (preview) observeStationTriples(events, working, *preview);
        if (events.size() < 2) continue;

        // Pre-fit candidate dynamics from clean spans of this track
        bool hasCandDyn = false;
        tpf2::TrainDynamics candDyn;
        {
            std::vector<tpf2::SegmentSpan> preSpans;
            for (size_t e = 0; e + 1 < events.size(); ++e) {
                if (events[e].nodeId == events[e + 1].nodeId) continue;
                if (events[e + 1].arrivalSampleIdx <= events[e].wheelMoveSampleIdx + 5) continue;
                if (!hasSignalHoldInSpan(*tripPtr, events[e].wheelMoveSampleIdx, events[e + 1].arrivalSampleIdx,
                                         events[e].cumDistM, events[e + 1].cumDistM)) {
                    tpf2::SegmentSpan sp;
                    sp.fromEvent = events[e];
                    sp.toEvent = events[e + 1];
                    sp.segmentId = "cand";
                    preSpans.push_back(std::move(sp));
                }
            }
            if (!preSpans.empty()) {
                tpf2::NetworkGraph tmpG;
                std::string tmpErr;
                std::vector<std::pair<const tpf2::TripRecord*, std::vector<tpf2::SegmentSpan>>> oneTrip = {
                    {tripPtr.get(), preSpans}
                };
                if (tpf2::calibrateTrainDynamics(tmpG, "__cand__", oneTrip, tmpErr)) {
                    candDyn = tmpG.trainDynamics.at("__cand__");
                    hasCandDyn = true;
                }
            }
        }

        // Measure this track's door-opening and door-closing animation durations across all stops
        double candDoorOpenSec = 0.0;
        double candDoorCloseSec = 0.0;
        {
            std::vector<double> openDurs;
            std::vector<double> closeDurs;
            for (const auto& ev : events) {
                if (!ev.isStop) continue;
                const double openD = ev.departureTimeSec - ev.arrivalTimeSec;
                const double closeD = ev.wheelMoveTimeSec - ev.departureTimeSec;
                // Exclude stops where passenger/cargo boarding or Timetables hold inflated door-open time.
                if (!ev.doorDirty && openD > 0.1 && openD < 60.0) openDurs.push_back(openD);
                if (closeD > 0.1 && closeD < 60.0) closeDurs.push_back(closeD);
            }
            if (!openDurs.empty()) {
                std::sort(openDurs.begin(), openDurs.end());
                // Minimum captures pure door-opening animation on empty stops.
                candDoorOpenSec = openDurs.front();
            }
            if (!closeDurs.empty()) {
                std::sort(closeDurs.begin(), closeDurs.end());
                candDoorCloseSec = closeDurs[closeDurs.size() / 2];
            }
        }

        // Match existing ruler by PHYSICS DYNAMICS + DOOR ANIMATION SIMILARITY first!
        RulerProfile* ruler = nullptr;
        if (options.onlyUpdateExistingRulers) {
            // During legacy .tpft upgrade, prefer exact legacy key match first, then dynamics similarity
            for (auto& existing : working.rulers) {
                if (existing.key == legacyKey) {
                    ruler = &existing;
                    break;
                }
            }
        }
        if (!ruler && hasCandDyn) {
            double bestScore = 1e9;
            for (auto& existing : working.rulers) {
                if (existing.speedTierKmh != speedTier) continue;
                if (existing.dynamics.valid) {
                    // Door-closing animation differs drastically (>3.5s) -> distinct consist ruler!
                    if (candDoorCloseSec > 0.1 && existing.measuredDoorCloseSec > 0.1 &&
                        std::abs(candDoorCloseSec - existing.measuredDoorCloseSec) > 3.5) {
                        continue;
                    }
                    const double sc = dynamicsSimilarityScore(candDyn, existing.dynamics);
                    if (sc >= 0.0 && sc < bestScore) {
                        bestScore = sc;
                        ruler = &existing;
                    }
                }
            }
        }
        if (!ruler && !explicitCoach.isEmpty()) {
            // Secondary match: same speedTier + same explicit firstCoachName.
            // Ignore peak-speed gap because a stopping run may not reach top speed on short hops,
            // while still checking overlapping acceleration curve, deceleration, and door close time.
            for (auto& existing : working.rulers) {
                if (existing.speedTierKmh == speedTier && existing.coachHint == explicitCoach) {
                    if (candDoorCloseSec > 0.1 && existing.measuredDoorCloseSec > 0.1 &&
                        std::abs(candDoorCloseSec - existing.measuredDoorCloseSec) > 3.5) {
                        continue;
                    }
                    if (!hasCandDyn || !existing.dynamics.valid ||
                        dynamicsSimilarityScore(candDyn, existing.dynamics, true) >= 0.0) {
                        ruler = &existing;
                        break;
                    }
                }
            }
        }
        if (!ruler && !hasCandDyn) {
            // Track too short to fit dynamics: attach to existing ruler of same speed tier if unique
            for (auto& existing : working.rulers) {
                if (existing.speedTierKmh == speedTier) {
                    ruler = &existing;
                    break;
                }
            }
        }

        if (!ruler) {
            if (options.onlyUpdateExistingRulers) {
                continue;  // Never spawn unexpected extra rulers during legacy .tpft upgrade
            }
            RulerProfile created;
            auto nextRulerNumber = working.rulers.size() + 1;
            do {
                created.id = QStringLiteral("ruler_%1").arg(nextRulerNumber++);
            } while (working.findRuler(created.id));
            created.key = legacyKey;
            created.speedTierKmh = speedTier;
            created.coachHint = explicitCoach;
            created.measuredDoorOpenSec = candDoorOpenSec;
            created.measuredDoorCloseSec = candDoorCloseSec;
            created.name = !explicitCoach.isEmpty()
                ? QStringLiteral("%1km/h · %2").arg(speedTier).arg(explicitCoach)
                : i18n::tr("%1km/h 标尺", "%1 km/h Ruler").arg(speedTier);
            created.isAutoNamed = true;
            if (hasCandDyn) {
                created.dynamics = toStoredDynamics(candDyn);
            }
            working.rulers.push_back(created);
            ruler = &working.rulers.last();
            ++summary.newRulersCreated;
        } else {
            if (!ruler->dynamics.valid && hasCandDyn) {
                ruler->dynamics = toStoredDynamics(candDyn);
            }
            if (ruler->measuredDoorOpenSec <= 0.05 && candDoorOpenSec > 0.05) {
                ruler->measuredDoorOpenSec = candDoorOpenSec;
            }
            if (ruler->measuredDoorCloseSec <= 0.05 && candDoorCloseSec > 0.05) {
                ruler->measuredDoorCloseSec = candDoorCloseSec;
            }
            if (ruler->coachHint.isEmpty() && !explicitCoach.isEmpty()) {
                ruler->coachHint = explicitCoach;
                if (ruler->isAutoNamed) {
                    ruler->name = QStringLiteral("%1km/h · %2").arg(ruler->speedTierKmh).arg(explicitCoach);
                }
            }
        }

        const QString rulerId = ruler->id;
        const std::string rulerIdStd = rulerId.toStdString();
        tripPtr->trainType = rulerIdStd;

        const QString trackLabel = QStringLiteral("%1 (%2)").arg(track.lineName, track.vehicleName);
        QMap<QString, QString> vehiclePairToSegId;
        QString prevMatchedSegId;
        QString prevEndNodeId;
        bool prevEndWasStop = true;
        bool trackHadBlockingError = false;
        std::vector<tpf2::SegmentSpan> trackCleanSpans;

        for (size_t e = 0; e + 1 < events.size(); ++e) {
            const tpf2::PassEvent& evA = events[e];
            const tpf2::PassEvent& evB = events[e + 1];
            if (evA.nodeId == evB.nodeId) continue;

            const QString nodeAId = QString::fromStdString(evA.nodeId);
            const QString nodeBId = QString::fromStdString(evB.nodeId);
            if (!working.nodes.contains(nodeAId) || !working.nodes.contains(nodeBId)) continue;

            const bool canonicalForward = (nodeAId < nodeBId);
            const QString canonFrom = canonicalForward ? nodeAId : nodeBId;
            const QString canonTo = canonicalForward ? nodeBId : nodeAId;
            const QString pairKey = canonFrom + QLatin1Char('|') + canonTo;

            const int startSampleIdx = static_cast<int>(evA.wheelMoveSampleIdx);
            const int endSampleIdx = static_cast<int>(evB.arrivalSampleIdx);
            if (endSampleIdx <= startSampleIdx + 1) continue;

            double segLenM = 0.0;
            double maxSpdKmh = 0.0;
            QSet<int> midEdges;
            const StationNode& fromNode = working.nodes[canonFrom];
            const StationNode& toNode = working.nodes[canonTo];
            const QVector<QPointF> poly = buildSimplifiedPolyline(
                track.points, startSampleIdx, endSampleIdx, !canonicalForward,
                fromNode, toNode, &segLenM, &maxSpdKmh, &midEdges);

            if (poly.size() < 2 || segLenM < 30.0) continue;

            QString matchedSegId;
            int maxParallelIdx = 0;
            bool rejectedByError = false;

            // 1. Single-train round-trip rule: the return leg of the SAME train on the SAME trip
            //    belongs to the same double-track corridor (even if Up & Down split around a hill/junction).
            bool matchedAsSplitReturn = false;
            if (vehiclePairToSegId.contains(pairKey)) {
                const QString prevSegId = vehiclePairToSegId[pairKey];
                if (working.segments.contains(prevSegId)) {
                    matchedSegId = prevSegId;
                    const PhysicalSegment& prevSeg = working.segments[prevSegId];
                    const CorridorComparison cmp = compareCorridorGeometry(
                        poly, prevSeg.polyline, midEdges, prevSeg.midEdgeIds);
                    if (cmp.maxDivergentSpanM > working.throatIgnoreM) {
                        matchedAsSplitReturn = true;
                    }
                }
            }

            // If either endpoint is a manually merged multi-anchor waypoint (e.g. grade-separated
            // junction with up/down anchors 264m apart), add the inherent anchor span to the local
            // throat ignore & warning thresholds so opposite-direction legs aren't falsely flagged.
            auto maxAnchorSpanM = [](const StationNode& nd) -> double {
                double maxSpan = 0.0;
                for (int ai = 0; ai < nd.mergedAnchors.size(); ++ai) {
                    for (int aj = ai + 1; aj < nd.mergedAnchors.size(); ++aj) {
                        maxSpan = std::max(maxSpan,
                                           dist2D(nd.mergedAnchors[ai].x, nd.mergedAnchors[ai].y,
                                                  nd.mergedAnchors[aj].x, nd.mergedAnchors[aj].y));
                    }
                }
                return maxSpan;
            };
            const double endpointAnchorSpanM = maxAnchorSpanM(fromNode) + maxAnchorSpanM(toNode);
            const double effThroatIgnoreM = working.throatIgnoreM + endpointAnchorSpanM;
            const double effDivergenceWarnMaxM = working.divergenceWarnMaxM + endpointAnchorSpanM;

            // 2. General matching with 3-tier partial-overlap corridor divergence check
            //    Compare against BOTH primary polyline AND returnPolyline (if split double-track)
            if (matchedSegId.isEmpty()) {
                for (auto sit = working.segments.constBegin(); sit != working.segments.constEnd(); ++sit) {
                    const PhysicalSegment& existing = sit.value();
                    if (existing.fromNodeId != canonFrom || existing.toNodeId != canonTo) continue;
                    maxParallelIdx = std::max(maxParallelIdx, existing.parallelIndex);

                    CorridorComparison cmp = compareCorridorGeometry(
                        poly, existing.polyline, midEdges, existing.midEdgeIds);
                    if (!existing.returnPolyline.isEmpty()) {
                        const CorridorComparison cmpRet = compareCorridorGeometry(
                            poly, existing.returnPolyline, midEdges, existing.midEdgeIds);
                        if (cmpRet.maxDivergentSpanM < cmp.maxDivergentSpanM) {
                            cmp = cmpRet;
                        }
                    }

                    const bool hasSignificantOverlap = (cmp.overlapRatio >= 0.15) || (cmp.medianDistM < 8.5);
                    if (!hasSignificantOverlap) {
                        continue;  // Separate parallel corridor
                    }

                    if (cmp.maxDivergentSpanM <= effThroatIgnoreM) {
                        // Tier 1: normal throat / turnout spread -> silently merge
                        matchedSegId = existing.id;
                        break;
                    } else if (cmp.maxDivergentSpanM <= effDivergenceWarnMaxM) {
                        // Tier 2: warning band (e.g. 250m ~ 500m)
                        DivergenceIssue issue;
                        issue.severity = DivergenceSeverity::Warning;
                        issue.existingSegmentId = existing.id;
                        issue.fromStationName = fromNode.name;
                        issue.toStationName = toNode.name;
                        issue.trackLabel = trackLabel;
                        issue.overlapPercent = cmp.overlapRatio * 100.0;
                        issue.maxDivergentSpanM = cmp.maxDivergentSpanM;
                        issue.message = i18n::tr(
                            "区间「%1 ↔ %2」(#%3) 与新录入车次「%4」重合度 %5%，但存在约 %6 m 的非重合走线（超过咽喉忽略阈值 %7 m）。",
                            "Segment \"%1 ↔ %2\" (#%3) overlaps new train \"%4\" by %5%, but diverges locally by ~%6 m (exceeding station throat tolerance %7 m).")
                            .arg(fromNode.name, toNode.name)
                            .arg(existing.parallelIndex)
                            .arg(trackLabel)
                            .arg(cmp.overlapRatio * 100.0, 0, 'f', 0)
                            .arg(cmp.maxDivergentSpanM, 0, 'f', 0)
                            .arg(effThroatIgnoreM, 0, 'f', 0);
                        summary.warnings.push_back(issue);
                        matchedSegId = existing.id;
                        break;
                    } else {
                        // Tier 3: > effDivergenceWarnMaxM -> strict ERROR & reject!
                        DivergenceIssue issue;
                        issue.severity = DivergenceSeverity::Error;
                        issue.existingSegmentId = existing.id;
                        issue.fromStationName = fromNode.name;
                        issue.toStationName = toNode.name;
                        issue.trackLabel = trackLabel;
                        issue.overlapPercent = cmp.overlapRatio * 100.0;
                        issue.maxDivergentSpanM = cmp.maxDivergentSpanM;
                        issue.message = i18n::tr(
                            "区间「%1 ↔ %2」(#%3) 与新录入车次「%4」存在大幅部分重合（重合度 %5%），但局部走线偏离长达 %6 m（超过错误上限 %7 m），已拒绝合并该区间！请先删除旧区间或在游戏内修正径路后重试。",
                            "Segment \"%1 ↔ %2\" (#%3) overlaps new train \"%4\" by %5%, but diverges locally by ~%6 m (exceeding error limit %7 m). Merge rejected. Delete the old segment or fix the route in-game and retry.")
                            .arg(fromNode.name, toNode.name)
                            .arg(existing.parallelIndex)
                            .arg(trackLabel)
                            .arg(cmp.overlapRatio * 100.0, 0, 'f', 0)
                            .arg(cmp.maxDivergentSpanM, 0, 'f', 0)
                            .arg(effDivergenceWarnMaxM, 0, 'f', 0);
                        summary.errors.push_back(issue);
                        rejectedByError = true;
                        trackHadBlockingError = true;
                        break;
                    }
                }
            }

            if (rejectedByError) {
                prevMatchedSegId.clear();
                prevEndNodeId.clear();
                continue;
            }

            if (matchedSegId.isEmpty()) {
                if (options.onlyUpdateExistingSegments) {
                    prevMatchedSegId.clear();
                    prevEndNodeId.clear();
                    continue;
                }
                const int nextIdx = maxParallelIdx + 1;
                PhysicalSegment seg;
                seg.id = QStringLiteral("seg_%1_%2_%3").arg(canonFrom, canonTo).arg(nextIdx);
                seg.fromNodeId = canonFrom;
                seg.toNodeId = canonTo;
                seg.parallelIndex = nextIdx;
                seg.lengthM = segLenM;
                seg.maxSpeedKmh = maxSpdKmh;
                seg.polyline = poly;
                if (canonicalForward) {
                    seg.polylineFwd = poly;
                } else {
                    seg.polylineRev = poly;
                }
                seg.midEdgeIds = midEdges;
                working.segments.insert(seg.id, seg);
                matchedSegId = seg.id;
                ++summary.newSegmentsAdded;
            } else {
                PhysicalSegment& seg = working.segments[matchedSegId];
                const bool remeasure = saveOptions.overwriteMatchedSegments &&
                                       model.segments.contains(matchedSegId);
                if (remeasure) {
                    const QString direction = matchedSegId + (canonicalForward
                        ? QStringLiteral("|fwd") : QStringLiteral("|rev"));
                    auto& geometry = canonicalForward ? seg.polyline : seg.returnPolyline;
                    if (!resetDirections.contains(direction)) {
                        resetDirections.insert(direction);
                        (canonicalForward ? seg.lengthFwdM : seg.lengthRevM) = 0.0;
                        (canonicalForward ? seg.zProfileFwd : seg.zProfileRev).clear();
                        (canonicalForward ? seg.speedLimitFwd : seg.speedLimitRev).clear();
                        (canonicalForward ? seg.polylineFwd : seg.polylineRev).clear();
                        coreGraph.segments.erase(direction.toStdString());
                        geometry.clear();
                    }
                    if (geometry.size() < poly.size()) geometry = poly;
                    if (!remeasuredSegments.contains(matchedSegId)) {
                        remeasuredSegments.insert(matchedSegId);
                        seg.maxSpeedKmh = 0.0;
                    }
                    auto& directions = resetRulerDirections[rulerId];
                    if (!directions.contains(direction)) {
                        const QString opposite = matchedSegId + (canonicalForward
                            ? QStringLiteral("|rev") : QStringLiteral("|fwd"));
                        RulerSegmentData& data = ruler->segments[matchedSegId];
                        if (!directions.contains(opposite)) {
                            // The persistent schema shares these extrema across directions.
                            // Rebuild them once from all accepted spans for this ruler.
                            data.maxObservedSpeedKmh = 0.0;
                            data.minRunTimeSec = 0.0;
                            data.stopToStopTimeSec = 0.0;
                            const QString prefix = matchedSegId + QLatin1Char('|');
                            for (auto it = ruler->passThroughBoxes.begin();
                                 it != ruler->passThroughBoxes.end();) {
                                if (it.key().startsWith(prefix) ||
                                    it.key().contains(QStringLiteral("->") + prefix)) {
                                    it = ruler->passThroughBoxes.erase(it);
                                } else {
                                    ++it;
                                }
                            }
                        }
                        directions.insert(direction);
                        (canonicalForward ? data.depFwd : data.depRev) = StoredDepartureBox{};
                        (canonicalForward ? data.arrFwd : data.arrRev) = StoredArrivalBox{};
                    }
                } else if (matchedAsSplitReturn && seg.returnPolyline.isEmpty()) {
                    seg.returnPolyline = poly;
                } else if (!matchedAsSplitReturn && seg.polyline.size() < poly.size()) {
                    seg.polyline = poly;
                    seg.lengthM = segLenM;
                }
                auto& dirPoly = canonicalForward ? seg.polylineFwd : seg.polylineRev;
                if (dirPoly.size() < poly.size()) dirPoly = poly;
                seg.maxSpeedKmh = std::max(seg.maxSpeedKmh, maxSpdKmh);
                for (int eid : midEdges) seg.midEdgeIds.insert(eid);
                ++summary.existingSegmentsUpdated;
            }
            if (preview) preview->acceptedSegments.insert(matchedSegId);
            vehiclePairToSegId.insert(pairKey, matchedSegId);

            // Populate directional length & elevation zProfile on PhysicalSegment + coreGraph
            const double spanTrackLen = std::max(segLenM, evB.cumDistM - evA.cumDistM);
            PhysicalSegment& ps = working.segments[matchedSegId];
            if (canonicalForward) {
                if (ps.lengthFwdM < 1.0) ps.lengthFwdM = spanTrackLen;
            } else {
                if (ps.lengthRevM < 1.0) ps.lengthRevM = spanTrackLen;
            }

            const std::string dirSegId = matchedSegId.toStdString() + (canonicalForward ? "|fwd" : "|rev");
            tpf2::SegmentData& coreSeg = coreGraph.segments[dirSegId];
            if (coreSeg.segmentId.empty()) {
                coreSeg.segmentId = dirSegId;
                coreSeg.fromId = evA.nodeId;
                coreSeg.toId = evB.nodeId;
                coreSeg.lengthM = spanTrackLen;
            }
            if (coreSeg.zProfile.empty()) {
                const double sBase = evA.cumDistM;
                double lastZDist = -100.0;
                for (size_t k = evA.wheelMoveSampleIdx; k <= evB.arrivalSampleIdx; ++k) {
                    const double ld = std::max(0.0, tripPtr->samples[k].cumDistM - sBase);
                    if (k == evA.wheelMoveSampleIdx || k == evB.arrivalSampleIdx || ld - lastZDist >= 15.0) {
                        coreSeg.zProfile.emplace_back(ld, tripPtr->samples[k].pos.z);
                        lastZDist = ld;
                    }
                }
                auto& targetZ = canonicalForward ? ps.zProfileFwd : ps.zProfileRev;
                targetZ.clear();
                targetZ.reserve(static_cast<int>(coreSeg.zProfile.size()));
                for (const auto& zp : coreSeg.zProfile) {
                    targetZ.push_back({zp.first, zp.second});
                }
            }

            // Update per-ruler coverage status (separating stop vs pass-through at each end)
            RulerProfile* curRuler = working.findRuler(rulerId);
            RulerSegmentData& rsd = curRuler->segments[matchedSegId];
            rsd.hasBodyData = true;
            rsd.maxObservedSpeedKmh = std::max(rsd.maxObservedSpeedKmh, maxSpdKmh);

            const double pureRunSec = std::max(0.0, evB.arrivalTimeSec - evA.departureTimeSec);
            if (pureRunSec > 0.5 && (rsd.minRunTimeSec <= 0.0 || pureRunSec < rsd.minRunTimeSec)) {
                rsd.minRunTimeSec = pureRunSec;
            }
            if (evA.isStop && evB.isStop && pureRunSec > 0.5) {
                if (rsd.stopToStopTimeSec <= 0.0 || pureRunSec < rsd.stopToStopTimeSec) {
                    rsd.stopToStopTimeSec = pureRunSec;
                }
            }

            if (canonicalForward) {
                if (evA.isStop) rsd.fromHasStop = true; else rsd.fromHasPassThrough = true;
                if (evB.isStop) rsd.toHasStop = true; else rsd.toHasPassThrough = true;
            } else {
                if (evB.isStop) rsd.fromHasStop = true; else rsd.fromHasPassThrough = true;
                if (evA.isStop) rsd.toHasStop = true; else rsd.toHasPassThrough = true;
            }

            // Record exact junction pass-through transition (seg_in -> seg_out)
            if (!prevMatchedSegId.isEmpty() && prevEndNodeId == nodeAId &&
                !prevEndWasStop && !evA.isStop && prevMatchedSegId != matchedSegId) {
                curRuler->passThroughPairs.insert(
                    RulerProfile::makeTransitionKey(prevMatchedSegId, matchedSegId));
            }
            prevMatchedSegId = matchedSegId;
            prevEndNodeId = nodeBId;
            prevEndWasStop = evB.isStop;

            // Collect clean span (free of mainline red-light stops) for physics calibration
            const bool dirtySignal = hasSignalHoldInSpan(
                *tripPtr, evA.wheelMoveSampleIdx, evB.arrivalSampleIdx, evA.cumDistM, evB.cumDistM);
            if (!dirtySignal) {
                tpf2::SegmentSpan span;
                span.fromEvent = evA;
                span.toEvent = evB;
                span.segmentId = dirSegId;
                span.dirtySignalStop = false;
                trackCleanSpans.push_back(std::move(span));
            }

            ++summary.totalTraversalsMerged;
        }

        // Only mark track as imported if it had no Tier-3 blocking errors
        if (!trackHadBlockingError) {
            const QString tk = makeTrackKey(track);
            if (!tk.isEmpty()) {
                working.importedTrackKeys.insert(tk);
            }
        }

        if (!trackCleanSpans.empty()) {
            const tpf2::TripRecord* rawPtr = tripPtr.get();
            ownedTrips.push_back(std::move(tripPtr));
            tpf2::calibrateStopsFromSpans(coreGraph, *rawPtr, trackCleanSpans);
            rulerCalTrips[rulerIdStd].push_back({rawPtr, std::move(trackCleanSpans)});
        }
    }

    // If Tier-2 warnings were found and not yet confirmed by the user, abort before mutating `model`
    if (!summary.warnings.isEmpty() && !options.allowDivergenceWarnings) {
        summary.abortedForConfirmation = true;
        return summary;
    }

    // Run physics dynamics calibration & speed-limit envelope refinement per ruler
    for (auto& [rulerIdStd, calTrips] : rulerCalTrips) {
        std::string errMsg;
        if (tpf2::calibrateTrainDynamics(coreGraph, rulerIdStd, calTrips, errMsg)) {
            ++summary.rulersCalibrated;
            const auto& dyn = coreGraph.trainDynamics.at(rulerIdStd);
            if (RulerProfile* r = working.findRuler(QString::fromStdString(rulerIdStd))) {
                r->dynamics.valid = true;
                r->dynamics.trainLengthM = dyn.trainLengthM;
                r->dynamics.maxSpeedMs = dyn.maxSpeedMs;
                r->dynamics.decelMs2 = dyn.decelMs2;
                r->dynamics.slopeCoeff = dyn.slopeCoeff;
                r->dynamics.accelCurve.clear();
                for (const auto& bin : dyn.accelCurve) {
                    r->dynamics.accelCurve.push_back({bin.speedMs, bin.accelMs2});
                }
            }
            for (const auto& [tripPtr, spans] : calTrips) {
                tpf2::refineSpeedLimitEnvelopes(coreGraph, *tripPtr, spans);
                tpf2::calibratePassThroughBoxes(coreGraph, *tripPtr, spans);
            }
        } else {
            // If incremental import had too few samples to refit dynamics, reuse existing dynamics for envelope refinement
            if (const RulerProfile* r = working.findRuler(QString::fromStdString(rulerIdStd))) {
                if (r->dynamics.valid && !r->dynamics.accelCurve.isEmpty()) {
                    tpf2::TrainDynamics dyn;
                    dyn.trainType = rulerIdStd;
                    dyn.trainLengthM = r->dynamics.trainLengthM;
                    dyn.maxSpeedMs = r->dynamics.maxSpeedMs;
                    dyn.decelMs2 = r->dynamics.decelMs2;
                    dyn.slopeCoeff = r->dynamics.slopeCoeff;
                    for (const auto& b : r->dynamics.accelCurve) {
                        dyn.accelCurve.push_back({b.first, b.second});
                    }
                    coreGraph.trainDynamics[rulerIdStd] = std::move(dyn);
                    for (const auto& [tripPtr, spans] : calTrips) {
                        tpf2::refineSpeedLimitEnvelopes(coreGraph, *tripPtr, spans);
                        tpf2::calibratePassThroughBoxes(coreGraph, *tripPtr, spans);
                    }
                }
            }
        }
    }

    // Copy calibrated DepartureBlackBox / ArrivalBlackBox from coreGraph into working.rulers
    for (const auto& [typedKey, dbox] : coreGraph.departureBoxes) {
        const size_t sep = dbox.segmentId.rfind('|');
        if (sep == std::string::npos) continue;
        const QString segId = QString::fromStdString(dbox.segmentId.substr(0, sep));
        const bool isFwd = (dbox.segmentId.substr(sep + 1) == "fwd");
        if (RulerProfile* r = working.findRuler(QString::fromStdString(dbox.trainType))) {
            auto sit = r->segments.find(segId);
            if (sit != r->segments.end()) {
                StoredDepartureBox& dst = isFwd ? sit->depFwd : sit->depRev;
                dst.valid = true;
                dst.exitDistAfterStationM = dbox.exitDistAfterStationM;
                dst.exitSpeedMs = dbox.exitSpeedMs;
                dst.internalTimeSec = dbox.internalTimeSec;
                dst.doorAnimTimeSec = dbox.doorAnimTimeSec;
            }
        }
    }
    for (const auto& [typedKey, abox] : coreGraph.arrivalBoxes) {
        const size_t sep = abox.segmentId.rfind('|');
        if (sep == std::string::npos) continue;
        const QString segId = QString::fromStdString(abox.segmentId.substr(0, sep));
        const bool isFwd = (abox.segmentId.substr(sep + 1) == "fwd");
        if (RulerProfile* r = working.findRuler(QString::fromStdString(abox.trainType))) {
            auto sit = r->segments.find(segId);
            if (sit != r->segments.end()) {
                StoredArrivalBox& dst = isFwd ? sit->arrFwd : sit->arrRev;
                dst.valid = true;
                dst.entryDistBeforeStationM = abox.entryDistBeforeStationM;
                dst.entrySpeedMs = abox.entrySpeedMs;
                dst.internalTimeSec = abox.internalTimeSec;
            }
        }
    }

    for (const auto& [ptKey, ptbox] : coreGraph.passThroughBoxes) {
        RulerProfile* r = working.findRuler(QString::fromStdString(ptbox.trainType));
        if (!r) continue;
        const QString dirKey = QString::fromStdString(ptbox.inSegmentId + "->" + ptbox.outSegmentId);
        StoredPassThroughBox sbox;
        sbox.valid = true;
        sbox.preDistM = ptbox.preDistM;
        sbox.postDistM = ptbox.postDistM;
        for (const auto& sample : ptbox.throatSpeedProfile) {
            sbox.throatSpeedProfile.push_back({sample.first, sample.second});
        }
        r->passThroughBoxes[dirKey] = std::move(sbox);
    }

    // Copy refined speedLimitEnvelopes from coreGraph back into working.segments
    for (const auto& [dirSegId, coreSeg] : coreGraph.segments) {
        if (coreSeg.speedLimitEnvelope.empty()) continue;
        const size_t sep = dirSegId.rfind('|');
        if (sep == std::string::npos) continue;
        const QString segId = QString::fromStdString(dirSegId.substr(0, sep));
        const bool isFwd = (dirSegId.substr(sep + 1) == "fwd");
        auto sit = working.segments.find(segId);
        if (sit != working.segments.end()) {
            auto& dst = isFwd ? sit->speedLimitFwd : sit->speedLimitRev;
            dst.clear();
            dst.reserve(static_cast<int>(coreSeg.speedLimitEnvelope.size()));
            for (const auto& p : coreSeg.speedLimitEnvelope) {
                dst.push_back({p.first, p.second});
            }
        }
    }

    for (const QString& id : remeasuredSegments) {
        PhysicalSegment& seg = working.segments[id];
        if (seg.lengthFwdM > 0.0 && seg.lengthRevM > 0.0) {
            seg.lengthM = 0.5 * (seg.lengthFwdM + seg.lengthRevM);
        } else {
            seg.lengthM = std::max(seg.lengthFwdM, seg.lengthRevM);
        }
        for (const auto* envelope : {&seg.speedLimitFwd, &seg.speedLimitRev}) {
            for (const auto& sample : *envelope) {
                seg.maxSpeedKmh = std::max(seg.maxSpeedKmh, sample.second * 3.6);
            }
        }
        for (const auto& profile : working.rulers) {
            const auto it = profile.segments.constFind(id);
            if (it != profile.segments.constEnd()) {
                seg.maxSpeedKmh = std::max(seg.maxSpeedKmh, it->maxObservedSpeedKmh);
            }
        }
    }

    bool removedDirectSegment = false;
    for (const QString& id : saveOptions.obsoleteDirectSegmentIdsToRemove) {
        if (working.segments.contains(id) && working.deleteSegmentCascade(id)) {
            removedDirectSegment = true;
        }
    }
    if (removedDirectSegment) working.pruneEmptyRulers();

    if (working.activeRulerId.isEmpty() && !working.rulers.isEmpty()) {
        working.activeRulerId = working.rulers.first().id;
    }

    model = std::move(working);
    return summary;
}

}  // namespace

ImportMergeSummary mergeSaveDataIntoModel(const SaveMapData& saveData, ProfilerModel& model,
                                         const MergeOptions& mergeOptions,
                                         const MergeSaveOptions& options) {
    if (!saveData.ok || !saveData.mapInfo.isValid()) return {};
    return mergeTracks(saveData, model, mergeOptions, options, nullptr);
}

namespace {

bool projectPointOnPolyline(const QVector<QPointF>& poly,
                            const QPointF& pt,
                            double* outDistM,
                            double* outAlongM,
                            double* outTotalLenM,
                            QPointF* outProjPt) {
    if (poly.size() < 2) return false;
    double cumLen = 0.0;
    double bestDist = 1e18;
    double bestAlong = 0.0;
    QPointF bestProj = poly.front();
    for (int i = 0; i + 1 < poly.size(); ++i) {
        const QPointF& a = poly[i];
        const QPointF& b = poly[i + 1];
        const double vx = b.x() - a.x();
        const double vy = b.y() - a.y();
        const double segLen = std::hypot(vx, vy);
        const double len2 = vx * vx + vy * vy;
        double t = 0.0;
        if (len2 > 1e-9) {
            t = std::clamp(((pt.x() - a.x()) * vx + (pt.y() - a.y()) * vy) / len2, 0.0, 1.0);
        }
        const QPointF proj(a.x() + t * vx, a.y() + t * vy);
        const double d = std::hypot(pt.x() - proj.x(), pt.y() - proj.y());
        if (d < bestDist) {
            bestDist = d;
            bestAlong = cumLen + t * segLen;
            bestProj = proj;
        }
        cumLen += segLen;
    }
    if (cumLen < 1.0) return false;
    if (outDistM) *outDistM = bestDist;
    if (outAlongM) *outAlongM = bestAlong;
    if (outTotalLenM) *outTotalLenM = cumLen;
    if (outProjPt) *outProjPt = bestProj;
    return true;
}

void splitPolylineAtAlong(const QVector<QPointF>& poly,
                          double splitAlongM,
                          QVector<QPointF>* outFirst,
                          QVector<QPointF>* outSecond) {
    outFirst->clear();
    outSecond->clear();
    if (poly.size() < 2) return;
    double cumLen = 0.0;
    outFirst->push_back(poly.front());
    bool splitDone = false;
    for (int i = 0; i + 1 < poly.size(); ++i) {
        const QPointF& a = poly[i];
        const QPointF& b = poly[i + 1];
        const double segLen = std::hypot(b.x() - a.x(), b.y() - a.y());
        if (!splitDone && cumLen + segLen >= splitAlongM) {
            const double t = (segLen > 1e-6) ? std::clamp((splitAlongM - cumLen) / segLen, 0.0, 1.0) : 0.0;
            const QPointF mid(a.x() + t * (b.x() - a.x()), a.y() + t * (b.y() - a.y()));
            if (std::hypot(mid.x() - outFirst->back().x(), mid.y() - outFirst->back().y()) > 1e-3) {
                outFirst->push_back(mid);
            }
            outSecond->push_back(mid);
            if (std::hypot(b.x() - mid.x(), b.y() - mid.y()) > 1e-3) {
                outSecond->push_back(b);
            }
            splitDone = true;
        } else if (!splitDone) {
            outFirst->push_back(b);
        } else {
            outSecond->push_back(b);
        }
        cumLen += segLen;
    }
    if (!splitDone) {
        outSecond->push_back(poly.back());
    }
    if (outFirst->size() < 2) outFirst->push_back(outFirst->front());
    if (outSecond->size() < 2) outSecond->push_back(outSecond->front());
}

void splitPolylineForPoint(const QVector<QPointF>& poly,
                           const QPointF& wpPt,
                           double fallbackFrac,
                           QVector<QPointF>* outFirst,
                           QVector<QPointF>* outSecond) {
    if (poly.size() < 2) {
        outFirst->clear();
        outSecond->clear();
        return;
    }
    double d = 0.0, along = 0.0, tot = 0.0;
    if (projectPointOnPolyline(poly, wpPt, &d, &along, &tot, nullptr) && along > 1.0 && along < tot - 1.0) {
        splitPolylineAtAlong(poly, along, outFirst, outSecond);
    } else {
        splitPolylineAtAlong(poly, tot * std::clamp(fallbackFrac, 0.02, 0.98), outFirst, outSecond);
    }
}

QVector<QPointF> reversePolyVec(const QVector<QPointF>& poly) {
    QVector<QPointF> rev;
    rev.reserve(poly.size());
    for (int i = poly.size() - 1; i >= 0; --i) rev.push_back(poly[i]);
    return rev;
}

void splitProfileAtDist(const QVector<QPair<double, double>>& prof,
                        double splitDistM,
                        QVector<QPair<double, double>>* outFirst,
                        QVector<QPair<double, double>>* outSecond) {
    outFirst->clear();
    outSecond->clear();
    if (prof.isEmpty()) return;

    auto interpVal = [&]() -> double {
        if (splitDistM <= prof.front().first) return prof.front().second;
        if (splitDistM >= prof.back().first) return prof.back().second;
        for (int i = 0; i + 1 < prof.size(); ++i) {
            if (prof[i].first <= splitDistM && splitDistM <= prof[i + 1].first) {
                const double span = prof[i + 1].first - prof[i].first;
                if (span < 1e-6) return prof[i].second;
                const double t = (splitDistM - prof[i].first) / span;
                return prof[i].second + t * (prof[i + 1].second - prof[i].second);
            }
        }
        return prof.back().second;
    };
    const double midVal = interpVal();

    for (const auto& p : prof) {
        if (p.first < splitDistM - 1e-3) {
            outFirst->push_back(p);
        }
    }
    outFirst->push_back({splitDistM, midVal});

    outSecond->push_back({0.0, midVal});
    for (const auto& p : prof) {
        if (p.first > splitDistM + 1e-3) {
            outSecond->push_back({p.first - splitDistM, p.second});
        }
    }
}

QString allocateSplitSegId(const ProfilerModel& model,
                           const QString& canonFrom,
                           const QString& canonTo,
                           int* outParallelIdx) {
    int idx = 1;
    while (true) {
        const QString cand = QStringLiteral("seg_%1_%2_%3").arg(canonFrom, canonTo).arg(idx);
        if (!model.segments.contains(cand)) {
            if (outParallelIdx) *outParallelIdx = idx;
            return cand;
        }
        ++idx;
    }
}

StoredPassThroughBox extractWaypointPassThroughBox(
    const QVector<QPair<double, double>>& speedLimit,
    double centerDistM) {
    constexpr double kHalfWindowM = 600.0;
    StoredPassThroughBox box;

    // Both speedLimit and throatSpeedProfile store speeds in m/s.
    // Convert only the distance coordinate to a signed offset from the waypoint.
    for (const auto& sample : speedLimit) {
        const double offsetM = sample.first - centerDistM;
        if (offsetM < -kHalfWindowM || offsetM > kHalfWindowM) continue;
        box.throatSpeedProfile.push_back({offsetM, sample.second});
    }

    if (box.throatSpeedProfile.size() < 2) return StoredPassThroughBox{};

    box.preDistM = std::max(0.0, -box.throatSpeedProfile.front().first);
    box.postDistM = std::max(0.0, box.throatSpeedProfile.back().first);
    box.valid = true;
    return box;
}

void insertWaypointPassThroughBox(
    QMap<QString, StoredPassThroughBox>& boxes,
    const QString& key,
    const StoredPassThroughBox& box) {
    if (!box.valid) return;
    const auto existing = boxes.constFind(key);
    if (existing == boxes.constEnd() || !existing.value().valid) {
        boxes.insert(key, box);
    }
}

bool waypointMidSectionsOverlap(const QVector<QPointF>& polyA,
                                const QVector<QPointF>& polyB) {
    if (polyA.size() < 2 || polyB.size() < 2) return false;

    constexpr int kSampleCount = 11;
    constexpr double kPercentileLimitM = 35.0;
    constexpr double kMaximumLimitM = 80.0;

    QVector<double> cumulativeM;
    cumulativeM.reserve(polyB.size());
    cumulativeM.push_back(0.0);
    for (int i = 1; i < polyB.size(); ++i) {
        const QPointF delta = polyB[i] - polyB[i - 1];
        const double lengthM = std::sqrt(QPointF::dotProduct(delta, delta));
        cumulativeM.push_back(cumulativeM.back() + lengthM);
    }

    const double totalM = cumulativeM.back();
    if (!(totalM > 1e-6)) return false;

    QVector<double> distancesM;
    distancesM.reserve(kSampleCount);
    int edge = 1;
    for (int i = 0; i < kSampleCount; ++i) {
        const double fraction = 0.25 + 0.50 * static_cast<double>(i)
                                          / static_cast<double>(kSampleCount - 1);
        const double targetM = totalM * fraction;
        while (edge + 1 < cumulativeM.size() && cumulativeM[edge] < targetM) {
            ++edge;
        }

        const double spanM = cumulativeM[edge] - cumulativeM[edge - 1];
        if (!(spanM > 0.0)) return false;
        const double t = (targetM - cumulativeM[edge - 1]) / spanM;
        const QPointF point = polyB[edge - 1] + (polyB[edge] - polyB[edge - 1]) * t;

        double distanceM = 0.0;
        double alongM = 0.0;
        double polyALengthM = 0.0;
        if (!projectPointOnPolyline(polyA, point, &distanceM, &alongM,
                                    &polyALengthM, nullptr)) {
            return false;
        }
        if (!(polyALengthM > 1e-6) || !(distanceM <= kMaximumLimitM)) {
            return false;
        }
        distancesM.push_back(distanceM);
    }

    std::sort(distancesM.begin(), distancesM.end());
    // For 11 ordered samples, the 80th percentile is the ninth sample.
    return distancesM[8] <= kPercentileLimitM;
}

void mergeWaypointSpeedLimit(QVector<QPair<double, double>>& kept,
                             const QVector<QPair<double, double>>& incoming) {
    if (incoming.isEmpty()) return;
    if (kept.isEmpty()) {
        kept = incoming;
        return;
    }

    // Retain the denser distance grid and take the maximum of both envelopes
    // wherever the other profile has measured coverage.
    QVector<QPair<double, double>> other = incoming;
    if (other.size() > kept.size()) kept.swap(other);

    int right = 0;
    for (auto& sample : kept) {
        const double distM = sample.first;
        if (distM < other.front().first || distM > other.back().first) continue;

        while (right < other.size() && other[right].first < distM) ++right;
        if (right >= other.size()) break;

        double speedMs = other[right].second;
        if (right > 0 && other[right].first > distM) {
            const auto& leftSample = other[right - 1];
            const double spanM = other[right].first - leftSample.first;
            if (spanM <= 1e-6) continue;
            const double t = (distM - leftSample.first) / spanM;
            speedMs = leftSample.second + t * (other[right].second - leftSample.second);
        }
        sample.second = std::max(sample.second, speedMs);
    }
}

void mergeWaypointPhysicalData(PhysicalSegment& kept,
                               const PhysicalSegment& incoming) {
    auto keepRicherPolyline = [](QVector<QPointF>& dst, const QVector<QPointF>& src) {
        if (src.size() > dst.size()) dst = src;
    };

    keepRicherPolyline(kept.polyline, incoming.polyline);
    keepRicherPolyline(kept.returnPolyline, incoming.returnPolyline);
    keepRicherPolyline(kept.polylineFwd, incoming.polylineFwd);
    keepRicherPolyline(kept.polylineRev, incoming.polylineRev);

    if (kept.lengthM <= 0.0 && incoming.lengthM > 0.0) {
        kept.lengthM = incoming.lengthM;
    }
    if (kept.lengthFwdM <= 0.0 && incoming.lengthFwdM > 0.0) {
        kept.lengthFwdM = incoming.lengthFwdM;
    }
    if (kept.lengthRevM <= 0.0 && incoming.lengthRevM > 0.0) {
        kept.lengthRevM = incoming.lengthRevM;
    }

    if (incoming.zProfileFwd.size() > kept.zProfileFwd.size()) {
        kept.zProfileFwd = incoming.zProfileFwd;
    }
    if (incoming.zProfileRev.size() > kept.zProfileRev.size()) {
        kept.zProfileRev = incoming.zProfileRev;
    }

    kept.midEdgeIds.unite(incoming.midEdgeIds);
    kept.maxSpeedKmh = std::max(kept.maxSpeedKmh, incoming.maxSpeedKmh);
    mergeWaypointSpeedLimit(kept.speedLimitFwd, incoming.speedLimitFwd);
    mergeWaypointSpeedLimit(kept.speedLimitRev, incoming.speedLimitRev);
}

void mergeWaypointRulerData(RulerSegmentData& kept,
                            const RulerSegmentData& incoming) {
    kept.hasBodyData = kept.hasBodyData || incoming.hasBodyData;
    kept.fromHasStop = kept.fromHasStop || incoming.fromHasStop;
    kept.fromHasPassThrough = kept.fromHasPassThrough || incoming.fromHasPassThrough;
    kept.toHasStop = kept.toHasStop || incoming.toHasStop;
    kept.toHasPassThrough = kept.toHasPassThrough || incoming.toHasPassThrough;

    if (!kept.depFwd.valid && incoming.depFwd.valid) kept.depFwd = incoming.depFwd;
    if (!kept.depRev.valid && incoming.depRev.valid) kept.depRev = incoming.depRev;
    if (!kept.arrFwd.valid && incoming.arrFwd.valid) kept.arrFwd = incoming.arrFwd;
    if (!kept.arrRev.valid && incoming.arrRev.valid) kept.arrRev = incoming.arrRev;

    kept.maxObservedSpeedKmh = std::max(kept.maxObservedSpeedKmh,
                                       incoming.maxObservedSpeedKmh);

    auto minPositive = [](double a, double b) -> double {
        if (a <= 0.0) return std::max(0.0, b);
        if (b <= 0.0) return a;
        return std::min(a, b);
    };
    kept.minRunTimeSec = minPositive(kept.minRunTimeSec, incoming.minRunTimeSec);
    kept.stopToStopTimeSec = minPositive(kept.stopToStopTimeSec,
                                         incoming.stopToStopTimeSec);
}

void remapWaypointRulerReferences(RulerProfile& ruler,
                                 const QString& removedId,
                                 const QString& keptId) {
    if (ruler.segments.contains(removedId)) {
        const RulerSegmentData incoming = ruler.segments.take(removedId);
        if (ruler.segments.contains(keptId)) {
            mergeWaypointRulerData(ruler.segments[keptId], incoming);
        } else {
            ruler.segments.insert(keptId, incoming);
        }
    }

    QSet<QString> nextPairs;
    for (const QString& key : ruler.passThroughPairs) {
        const QStringList parts = key.split(QLatin1Char('|'));
        if (parts.size() != 2 || (parts[0] != removedId && parts[1] != removedId)) {
            nextPairs.insert(key);
            continue;
        }

        const QString first = (parts[0] == removedId) ? keptId : parts[0];
        const QString second = (parts[1] == removedId) ? keptId : parts[1];
        nextPairs.insert(RulerProfile::makeTransitionKey(first, second));
    }
    ruler.passThroughPairs = std::move(nextPairs);

    // Seed with all original keys so an existing valid destination box always
    // wins a collision, independently of QMap iteration order.
    QMap<QString, StoredPassThroughBox> nextBoxes = ruler.passThroughBoxes;
    for (auto it = ruler.passThroughBoxes.constBegin();
         it != ruler.passThroughBoxes.constEnd(); ++it) {
        const QStringList sides = it.key().split(QStringLiteral("->"));
        if (sides.size() != 2) continue;

        const QStringList inParts = sides[0].split(QLatin1Char('|'));
        const QStringList outParts = sides[1].split(QLatin1Char('|'));
        if (inParts.size() != 2 || outParts.size() != 2) continue;
        if (inParts[0] != removedId && outParts[0] != removedId) continue;

        const bool inFwd = inParts[1] == QStringLiteral("fwd");
        const bool outFwd = outParts[1] == QStringLiteral("fwd");
        if ((!inFwd && inParts[1] != QStringLiteral("rev")) ||
            (!outFwd && outParts[1] != QStringLiteral("rev"))) {
            continue;
        }

        // Canonical endpoints are identical, so both direction flags survive.
        // Preserve the opposite segment and the incoming/outgoing ordering.
        const QString inId = (inParts[0] == removedId) ? keptId : inParts[0];
        const QString outId = (outParts[0] == removedId) ? keptId : outParts[0];
        const QString newKey = RulerProfile::makeDirectedTransitionKey(
            inId, inFwd, outId, outFwd);

        nextBoxes.remove(it.key());
        const auto existing = nextBoxes.constFind(newKey);
        if (existing == nextBoxes.constEnd() ||
            (!existing.value().valid && it.value().valid)) {
            nextBoxes.insert(newKey, it.value());
        }
    }
    ruler.passThroughBoxes = std::move(nextBoxes);
}

}  // namespace

int mergeOverlappingWaypointSegments(ProfilerModel& model) {
    using EndpointPair = QPair<QString, QString>;
    QMap<EndpointPair, QStringList> groups;

    for (auto it = model.segments.constBegin(); it != model.segments.constEnd(); ++it) {
        const PhysicalSegment& seg = it.value();
        const auto fromNode = model.nodes.constFind(seg.fromNodeId);
        const auto toNode = model.nodes.constFind(seg.toNodeId);
        const bool fromIsWaypoint = fromNode != model.nodes.constEnd()
                                    && fromNode.value().isWaypoint;
        const bool toIsWaypoint = toNode != model.nodes.constEnd()
                                  && toNode.value().isWaypoint;
        if (!fromIsWaypoint && !toIsWaypoint) continue;

        groups[{seg.fromNodeId, seg.toNodeId}].push_back(it.key());
    }

    int removedCount = 0;
    for (auto group = groups.begin(); group != groups.end(); ++group) {
        QStringList& ids = group.value();
        if (ids.size() < 2) continue;

        // Prefer the original lower parallel index, with a deterministic ID tie-break.
        std::sort(ids.begin(), ids.end(), [&model](const QString& lhs, const QString& rhs) {
            const int leftIndex = model.segments.constFind(lhs).value().parallelIndex;
            const int rightIndex = model.segments.constFind(rhs).value().parallelIndex;
            return (leftIndex != rightIndex) ? (leftIndex < rightIndex) : (lhs < rhs);
        });

        QStringList survivors;
        for (const QString& candidateId : ids) {
            const PhysicalSegment candidate = model.segments.value(candidateId);
            QString keptId;

            for (const QString& survivorId : survivors) {
                const auto survivor = model.segments.constFind(survivorId);
                if (waypointMidSectionsOverlap(survivor.value().polyline,
                                               candidate.polyline)) {
                    keptId = survivorId;
                    break;
                }
            }

            if (keptId.isEmpty()) {
                survivors.push_back(candidateId);
                continue;
            }

            mergeWaypointPhysicalData(model.segments[keptId], candidate);

            for (auto& ruler : model.rulers) {
                remapWaypointRulerReferences(ruler, candidateId, keptId);
            }

            for (auto& corridor : model.corridors) {
                for (QString& segmentId : corridor.segmentIds) {
                    if (segmentId == candidateId) segmentId = keptId;
                }
            }

            model.segments.remove(candidateId);
            ++removedCount;
        }

        // Keep persistent segment IDs stable while closing parallel-index gaps.
        int parallelIndex = 1;
        for (const QString& survivorId : survivors) {
            model.segments[survivorId].parallelIndex = parallelIndex++;
        }
    }

    return removedCount;
}

WaypointSplitSummary splitSegmentsByWaypoints(ProfilerModel& model, double maxSnapDistM) {
    WaypointSplitSummary summary;
    QVector<StationNode> waypoints;
    for (auto it = model.nodes.constBegin(); it != model.nodes.constEnd(); ++it) {
        if (it.value().isWaypoint) waypoints.push_back(it.value());
    }
    if (waypoints.isEmpty() || model.segments.isEmpty()) return summary;

    constexpr int kMaxSplits = 256;
    for (int iter = 0; iter < kMaxSplits; ++iter) {
        bool didSplit = false;
        const QStringList segKeys = model.segments.keys();
        for (const QString& oldId : segKeys) {
            if (!model.segments.contains(oldId)) continue;
            const PhysicalSegment oldSeg = model.segments.value(oldId);
            const QVector<QPointF>& refPoly = !oldSeg.polyline.isEmpty() ? oldSeg.polyline : oldSeg.polylineFwd;
            if (refPoly.size() < 2) continue;

            const QString A = oldSeg.fromNodeId;
            const QString C = oldSeg.toNodeId;
            const StationNode* bestWp = nullptr;
            double bestAlong = 1e18;
            double bestTotalLen = 0.0;

            auto interpProfileZ = [](const QVector<QPair<double, double>>& prof, double distM, double* outZ) -> bool {
                if (prof.isEmpty()) return false;
                if (distM <= prof.front().first) { *outZ = prof.front().second; return true; }
                if (distM >= prof.back().first) { *outZ = prof.back().second; return true; }
                for (int i = 0; i + 1 < prof.size(); ++i) {
                    if (prof[i].first <= distM && distM <= prof[i + 1].first) {
                        const double span = prof[i + 1].first - prof[i].first;
                        const double t = (span > 1e-6) ? ((distM - prof[i].first) / span) : 0.0;
                        *outZ = prof[i].second + t * (prof[i + 1].second - prof[i].second);
                        return true;
                    }
                }
                *outZ = prof.back().second;
                return true;
            };

            QPointF bestAnchorPt;
            for (const StationNode& wp : waypoints) {
                if (wp.id == A || wp.id == C) continue;
                QVector<WaypointAnchor> anchorsToCheck;
                if (wp.isMergedWaypoint()) {
                    anchorsToCheck = wp.mergedAnchors;
                } else {
                    anchorsToCheck.push_back({wp.id, wp.name, wp.x, wp.y, wp.z});
                }
                for (const auto& anc : anchorsToCheck) {
                    double distM = 0.0, alongM = 0.0, totLenM = 0.0;
                    if (!projectPointOnPolyline(refPoly, QPointF(anc.x, anc.y), &distM, &alongM, &totLenM, nullptr)) {
                        continue;
                    }
                    if (distM <= maxSnapDistM && alongM >= 150.0 && (totLenM - alongM) >= 150.0) {
                        // Elevation guard: skip grade-separated overpasses/underpasses (|dz| > 5.0m)
                        const double fracEst = std::clamp(alongM / totLenM, 0.0, 1.0);
                        const double fwdDist = ((oldSeg.lengthFwdM > 1.0) ? oldSeg.lengthFwdM : oldSeg.lengthM) * fracEst;
                        double segZ = 0.0;
                        if (interpProfileZ(oldSeg.zProfileFwd, fwdDist, &segZ)) {
                            if (std::abs(anc.z - segZ) > 5.0) continue;
                        }
                        if (alongM < bestAlong) {
                            bestAlong = alongM;
                            bestTotalLen = totLenM;
                            bestWp = &wp;
                            bestAnchorPt = QPointF(anc.x, anc.y);
                        }
                    }
                }
            }
            if (!bestWp || bestTotalLen < 1.0) continue;

            const StationNode W = *bestWp;
            const QPointF wpPt = bestAnchorPt;
            const double frac = std::clamp(bestAlong / bestTotalLen, 0.02, 0.98);

            const double oldLenFwd = (oldSeg.lengthFwdM > 1.0) ? oldSeg.lengthFwdM : oldSeg.lengthM;
            const double oldLenRev = (oldSeg.lengthRevM > 1.0) ? oldSeg.lengthRevM : oldSeg.lengthM;
            const double lenAW_fwd = oldLenFwd * frac;
            const double lenWC_fwd = oldLenFwd - lenAW_fwd;
            const double lenWC_rev = oldLenRev * (1.0 - frac);
            const double lenAW_rev = oldLenRev - lenWC_rev;

            QVector<QPointF> polyAW, polyWC, retAW, retWC, fwdAW, fwdWC, revWC, revAW;
            splitPolylineForPoint(oldSeg.polyline, wpPt, frac, &polyAW, &polyWC);
            splitPolylineForPoint(oldSeg.returnPolyline, wpPt, frac, &retAW, &retWC);
            splitPolylineForPoint(oldSeg.polylineFwd, wpPt, frac, &fwdAW, &fwdWC);
            splitPolylineForPoint(oldSeg.polylineRev, wpPt, 1.0 - frac, &revWC, &revAW);

            QVector<QPair<double, double>> zFwdAW, zFwdWC, zRevWC, zRevAW;
            QVector<QPair<double, double>> spdFwdAW, spdFwdWC, spdRevWC, spdRevAW;
            splitProfileAtDist(oldSeg.zProfileFwd, lenAW_fwd, &zFwdAW, &zFwdWC);
            splitProfileAtDist(oldSeg.zProfileRev, lenWC_rev, &zRevWC, &zRevAW);
            splitProfileAtDist(oldSeg.speedLimitFwd, lenAW_fwd, &spdFwdAW, &spdFwdWC);
            splitProfileAtDist(oldSeg.speedLimitRev, lenWC_rev, &spdRevWC, &spdRevAW);

            // Build canonical seg1 (A <-> W)
            const bool awCanon = (A <= W.id);
            PhysicalSegment seg1;
            seg1.fromNodeId = awCanon ? A : W.id;
            seg1.toNodeId = awCanon ? W.id : A;
            seg1.id = allocateSplitSegId(model, seg1.fromNodeId, seg1.toNodeId, &seg1.parallelIndex);
            seg1.maxSpeedKmh = oldSeg.maxSpeedKmh;
            seg1.midEdgeIds = oldSeg.midEdgeIds;
            if (awCanon) {
                seg1.lengthFwdM = lenAW_fwd;
                seg1.lengthRevM = lenAW_rev;
                seg1.polyline = polyAW;
                seg1.returnPolyline = retAW;
                seg1.polylineFwd = fwdAW;
                seg1.polylineRev = revAW;
                seg1.zProfileFwd = zFwdAW;
                seg1.zProfileRev = zRevAW;
                seg1.speedLimitFwd = spdFwdAW;
                seg1.speedLimitRev = spdRevAW;
            } else {
                seg1.lengthFwdM = lenAW_rev;
                seg1.lengthRevM = lenAW_fwd;
                seg1.polyline = reversePolyVec(polyAW);
                seg1.returnPolyline = reversePolyVec(retAW);
                seg1.polylineFwd = revAW;
                seg1.polylineRev = fwdAW;
                seg1.zProfileFwd = zRevAW;
                seg1.zProfileRev = zFwdAW;
                seg1.speedLimitFwd = spdRevAW;
                seg1.speedLimitRev = spdFwdAW;
            }
            seg1.lengthM = 0.5 * (seg1.lengthFwdM + seg1.lengthRevM);

            // Temporarily register seg1 id check by passing model (seg2 won't collide with seg1 since endpoints differ)
            const bool wcCanon = (W.id <= C);
            PhysicalSegment seg2;
            seg2.fromNodeId = wcCanon ? W.id : C;
            seg2.toNodeId = wcCanon ? C : W.id;
            seg2.id = allocateSplitSegId(model, seg2.fromNodeId, seg2.toNodeId, &seg2.parallelIndex);
            if (seg2.id == seg1.id) {
                seg2.parallelIndex += 1;
                seg2.id = QStringLiteral("seg_%1_%2_%3").arg(seg2.fromNodeId, seg2.toNodeId).arg(seg2.parallelIndex);
            }
            seg2.maxSpeedKmh = oldSeg.maxSpeedKmh;
            seg2.midEdgeIds = oldSeg.midEdgeIds;
            if (wcCanon) {
                seg2.lengthFwdM = lenWC_fwd;
                seg2.lengthRevM = lenWC_rev;
                seg2.polyline = polyWC;
                seg2.returnPolyline = retWC;
                seg2.polylineFwd = fwdWC;
                seg2.polylineRev = revWC;
                seg2.zProfileFwd = zFwdWC;
                seg2.zProfileRev = zRevWC;
                seg2.speedLimitFwd = spdFwdWC;
                seg2.speedLimitRev = spdRevWC;
            } else {
                seg2.lengthFwdM = lenWC_rev;
                seg2.lengthRevM = lenWC_fwd;
                seg2.polyline = reversePolyVec(polyWC);
                seg2.returnPolyline = reversePolyVec(retWC);
                seg2.polylineFwd = revWC;
                seg2.polylineRev = fwdWC;
                seg2.zProfileFwd = zRevWC;
                seg2.zProfileRev = zFwdWC;
                seg2.speedLimitFwd = spdRevWC;
                seg2.speedLimitRev = spdFwdWC;
            }
            seg2.lengthM = 0.5 * (seg2.lengthFwdM + seg2.lengthRevM);

            // Slice the original directional envelopes before migrating ruler data.
            // Reverse distances are measured from C towards A.
            const StoredPassThroughBox waypointFwdBox =
                extractWaypointPassThroughBox(oldSeg.speedLimitFwd, lenAW_fwd);
            const StoredPassThroughBox waypointRevBox =
                extractWaypointPassThroughBox(oldSeg.speedLimitRev, lenWC_rev);
            const QString waypointFwdKey = RulerProfile::makeDirectedTransitionKey(
                seg1.id, awCanon, seg2.id, wcCanon);
            const QString waypointRevKey = RulerProfile::makeDirectedTransitionKey(
                seg2.id, !wcCanon, seg1.id, !awCanon);

            // Migrate every ruler's segment data, passThroughPairs, and passThroughBoxes
            for (auto& r : model.rulers) {
                if (!r.segments.contains(oldId)) continue;
                const RulerSegmentData oldRsd = r.segments.take(oldId);

                RulerSegmentData rsd1;
                rsd1.hasBodyData = oldRsd.hasBodyData;
                rsd1.maxObservedSpeedKmh = oldRsd.maxObservedSpeedKmh;
                rsd1.minRunTimeSec = oldRsd.minRunTimeSec * frac;
                rsd1.stopToStopTimeSec = 0.0;
                if (awCanon) {
                    rsd1.fromHasStop = oldRsd.fromHasStop;
                    rsd1.fromHasPassThrough = oldRsd.fromHasPassThrough;
                    rsd1.toHasStop = false;
                    rsd1.toHasPassThrough = true;
                    rsd1.depFwd = oldRsd.depFwd;
                    rsd1.arrRev = oldRsd.arrRev;
                } else {
                    rsd1.toHasStop = oldRsd.fromHasStop;
                    rsd1.toHasPassThrough = oldRsd.fromHasPassThrough;
                    rsd1.fromHasStop = false;
                    rsd1.fromHasPassThrough = true;
                    rsd1.depRev = oldRsd.depFwd;
                    rsd1.arrFwd = oldRsd.arrRev;
                }

                RulerSegmentData rsd2;
                rsd2.hasBodyData = oldRsd.hasBodyData;
                rsd2.maxObservedSpeedKmh = oldRsd.maxObservedSpeedKmh;
                rsd2.minRunTimeSec = oldRsd.minRunTimeSec * (1.0 - frac);
                rsd2.stopToStopTimeSec = 0.0;
                if (wcCanon) {
                    rsd2.fromHasStop = false;
                    rsd2.fromHasPassThrough = true;
                    rsd2.toHasStop = oldRsd.toHasStop;
                    rsd2.toHasPassThrough = oldRsd.toHasPassThrough;
                    rsd2.arrFwd = oldRsd.arrFwd;
                    rsd2.depRev = oldRsd.depRev;
                } else {
                    rsd2.toHasStop = false;
                    rsd2.toHasPassThrough = true;
                    rsd2.fromHasStop = oldRsd.toHasStop;
                    rsd2.fromHasPassThrough = oldRsd.toHasPassThrough;
                    rsd2.arrRev = oldRsd.arrFwd;
                    rsd2.depFwd = oldRsd.depRev;
                }

                r.segments.insert(seg1.id, rsd1);
                r.segments.insert(seg2.id, rsd2);

                // Migrate passThroughPairs
                QSet<QString> nextPairs;
                nextPairs.insert(RulerProfile::makeTransitionKey(seg1.id, seg2.id));
                for (const QString& pairKey : r.passThroughPairs) {
                    const QStringList parts = pairKey.split(QLatin1Char('|'));
                    if (parts.size() == 2 && (parts[0] == oldId || parts[1] == oldId)) {
                        const QString otherId = (parts[0] == oldId) ? parts[1] : parts[0];
                        if (model.segments.contains(otherId)) {
                            const auto& os = model.segments.value(otherId);
                            if (os.fromNodeId == A || os.toNodeId == A) {
                                nextPairs.insert(RulerProfile::makeTransitionKey(seg1.id, otherId));
                            } else if (os.fromNodeId == C || os.toNodeId == C) {
                                nextPairs.insert(RulerProfile::makeTransitionKey(seg2.id, otherId));
                            }
                        }
                    } else {
                        nextPairs.insert(pairKey);
                    }
                }
                r.passThroughPairs = std::move(nextPairs);

                // Migrate passThroughBoxes
                QMap<QString, StoredPassThroughBox> nextBoxes;
                for (auto bit = r.passThroughBoxes.constBegin(); bit != r.passThroughBoxes.constEnd(); ++bit) {
                    const QStringList lr = bit.key().split(QStringLiteral("->"));
                    if (lr.size() != 2) {
                        nextBoxes.insert(bit.key(), bit.value());
                        continue;
                    }
                    QString inSeg = lr[0].section(QLatin1Char('|'), 0, 0);
                    bool inFwd = (lr[0].section(QLatin1Char('|'), 1, 1) == QStringLiteral("fwd"));
                    QString outSeg = lr[1].section(QLatin1Char('|'), 0, 0);
                    bool outFwd = (lr[1].section(QLatin1Char('|'), 1, 1) == QStringLiteral("fwd"));

                    // If incoming segment was oldId: fwd arrives at C (use seg2), rev arrives at A (use seg1)
                    if (inSeg == oldId) {
                        if (inFwd) {
                            inSeg = seg2.id;
                            inFwd = wcCanon;
                        } else {
                            inSeg = seg1.id;
                            inFwd = !awCanon;
                        }
                    }
                    // If outgoing segment was oldId: fwd departs from A (use seg1), rev departs from C (use seg2)
                    if (outSeg == oldId) {
                        if (outFwd) {
                            outSeg = seg1.id;
                            outFwd = awCanon;
                        } else {
                            outSeg = seg2.id;
                            outFwd = !wcCanon;
                        }
                    }
                    const QString migratedKey = RulerProfile::makeDirectedTransitionKey(
                        inSeg, inFwd, outSeg, outFwd);
                    const auto existing = nextBoxes.constFind(migratedKey);
                    if (existing == nextBoxes.constEnd() ||
                        (!existing.value().valid && bit.value().valid)) {
                        nextBoxes.insert(migratedKey, bit.value());
                    }
                }

                // Preserve existing calibrated boxes and fill missing or invalid
                // waypoint transitions only when at least two samples were available.
                insertWaypointPassThroughBox(nextBoxes, waypointFwdKey, waypointFwdBox);
                insertWaypointPassThroughBox(nextBoxes, waypointRevKey, waypointRevBox);
                r.passThroughBoxes = std::move(nextBoxes);
            }

            // Migrate NamedCorridors in-place
            for (auto& c : model.corridors) {
                for (int k = 0; k < c.segmentIds.size(); ++k) {
                    if (c.segmentIds[k] != oldId) continue;
                    const bool forwardInCorridor = (k < c.nodeIds.size() && c.nodeIds[k] == A);
                    c.segmentIds[k] = forwardInCorridor ? seg1.id : seg2.id;
                    c.segmentIds.insert(k + 1, forwardInCorridor ? seg2.id : seg1.id);
                    if (k + 1 <= c.nodeIds.size()) {
                        c.nodeIds.insert(k + 1, W.id);
                    }
                    ++k;
                }
            }

            const QString desc = i18n::tr("%1 ↔ %2 → 经「%3」无损切分为 2 段（保留全部标尺与全局线路）",
                                          "%1 ↔ %2 -> split losslessly into 2 segments via \"%3\" (all rulers & corridors preserved)")
                                     .arg(model.nodes.value(A).name, model.nodes.value(C).name, W.name);
            model.segments.remove(oldId);
            model.segments.insert(seg1.id, seg1);
            model.segments.insert(seg2.id, seg2);
            ++summary.splitCount;
            summary.descriptions.push_back(desc);
            didSplit = true;
            break;
        }
        if (!didSplit) break;
    }

    // Splitting overlapping recordings can produce duplicate waypoint segments.
    // Consolidate only after all splits so intermediate references remain stable.
    mergeOverlappingWaypointSegments(model);

    return summary;
}

SaveImportPreview previewSaveImportChanges(const ProfilerModel& model,
                                           const QList<SaveNode>& currentSaveNodes,
                                           const QList<tpf2::RawTrack>& tracksToImport) {
    ProfilerModel simModel = model;
    SaveImportPreview preview;
    preview.newTrackCount = static_cast<int>(tracksToImport.size());

    SaveMapData input;
    input.ok = true;
    input.mapInfo = model.mapInfo;
    for (const auto& node : currentSaveNodes) input.nodes.insert(node.id, node);
    if (!input.nodes.isEmpty()) {
        const auto pruned = pruneNodes(simModel, input.nodes, &preview.removedSegmentDescriptions);
        preview.removedNodeCount = pruned.removedNodeCount;
        preview.removedNodeNames = pruned.removedNodeNames;
        preview.stitchedSegmentCount = pruned.stitchedSegmentCount;
        preview.removedSegmentCount = pruned.removedSegmentCount;

        for (auto it = input.nodes.constBegin(); it != input.nodes.constEnd(); ++it) {
            if (it.value().isWaypoint) {
                simModel.nodes.insert(it.key(), it.value());
            }
        }
        const auto splitSum = splitSegmentsByWaypoints(simModel);
        preview.splitSegmentCount = splitSum.splitCount;
        preview.splitSegmentDescriptions = splitSum.descriptions;
    }
    if (tracksToImport.isEmpty()) return preview;

    QSet<QString> existingSegIds;
    PreviewObservations observations;
    for (auto it = simModel.segments.constBegin(); it != simModel.segments.constEnd(); ++it) {
        existingSegIds.insert(it.key());
        observations.directSegments[{it->fromNodeId, it->toNodeId}].push_back(it.key());
    }

    input.tracks.reserve(tracksToImport.size());
    for (const auto& track : tracksToImport) input.tracks.push_back(track);
    MergeOptions mergeOptions;
    mergeOptions.allowDivergenceWarnings = true;
    mergeTracks(input, simModel, mergeOptions, MergeSaveOptions{}, &observations);

    preview.obsoleteDirectCandidates = observations.candidates.values();
    for (auto it = simModel.segments.constBegin(); it != simModel.segments.constEnd(); ++it) {
        if (!existingSegIds.contains(it.key())) {
            ++preview.predictedNewSegments;
            preview.predictedNewSegmentDescriptions.push_back(segmentDescription(simModel, it.value()));
        } else if (observations.acceptedSegments.contains(it.key())) {
            ++preview.predictedUpdatedSegments;
            preview.predictedUpdatedSegmentDescriptions.push_back(segmentDescription(simModel, it.value()));
        }
    }
    return preview;
}

}  // namespace tpft
