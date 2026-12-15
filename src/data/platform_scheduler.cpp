#include "data/platform_scheduler.h"
#include "core/i18n.h"

#include "xlsxcell.h"
#include "xlsxdocument.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQueue>
#include <QLineF>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QSet>
#include <QTime>
#include <QVariant>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <queue>
#include <utility>
#include <tuple>

namespace tpft {

namespace {

int signedCyclicDelta(int fromSec, int toSec) {
    int d = (toSec - fromSec) % 3600;
    if (d < -1800) d += 3600;
    if (d >= 1800) d -= 3600;
    return d;
}

// Circular separation of two stops or instantaneous passages. A point
// strictly inside a stop occupies that track even though its duration is zero.
int cyclicPlatformMinGapSec(int a1, int dur1, int a2, int dur2) {
    const int delta = ((a2 % 3600 - a1 % 3600) + 7200) % 3600;
    if (delta == 0) return dur1 > 0 && dur2 > 0 ? -1 : 0;
    const int gap = std::min(delta - std::max(0, dur1), 3600 - delta - std::max(0, dur2));
    return std::max(-1, gap);
}

bool cyclicIntervalsOverlapStrict(double a1, double b1, double a2, double b2) {
    for (int shift : {-3600, 0, 3600}) {
        if (std::max(a1, a2 + shift) < std::min(b1, b2 + shift) - 1e-6) {
            return true;
        }
    }
    return false;
}

bool cyclicIntervalsTouchOrOverlap(double a1, double b1, double a2, double b2) {
    for (int shift : {-3600, 0, 3600}) {
        if (std::max(a1, a2 + shift) <= std::min(b1, b2 + shift) + 1e-6) {
            return true;
        }
    }
    return false;
}

bool cyclicPlatformOverlap(int a1, int d1, int a2, int d2, int bufSec) {
    const double dur1 = static_cast<double>(std::max(1, d1));
    const double dur2 = static_cast<double>(std::max(1, d2));
    return cyclicIntervalsOverlapStrict(static_cast<double>(a1) - bufSec,
                                        static_cast<double>(a1) + dur1 + bufSec,
                                        static_cast<double>(a2),
                                        static_cast<double>(a2) + dur2);
}

bool eventsMotionOverlapStrict(const TimelineStepEvent& a, const TimelineStepEvent& b) {
    return cyclicIntervalsOverlapStrict(static_cast<double>(a.timeSec) - a.halfBeforeSec,
                                        static_cast<double>(a.timeSec) + a.halfAfterSec,
                                        static_cast<double>(b.timeSec) - b.halfBeforeSec,
                                        static_cast<double>(b.timeSec) + b.halfAfterSec);
}

bool eventsMotionTouchOrOverlap(const TimelineStepEvent& a, const TimelineStepEvent& b) {
    return cyclicIntervalsTouchOrOverlap(static_cast<double>(a.timeSec) - a.halfBeforeSec,
                                         static_cast<double>(a.timeSec) + a.halfAfterSec,
                                         static_cast<double>(b.timeSec) - b.halfBeforeSec,
                                         static_cast<double>(b.timeSec) + b.halfAfterSec);
}

bool segmentsProperlyIntersect(const QPointF& a, const QPointF& b, const QPointF& c, const QPointF& d) {
    auto ccw = [](const QPointF& p, const QPointF& q, const QPointF& r) -> double {
        return (r.y() - p.y()) * (q.x() - p.x()) - (q.y() - p.y()) * (r.x() - p.x());
    };
    const double d1 = ccw(a, b, c);
    const double d2 = ccw(a, b, d);
    const double d3 = ccw(c, d, a);
    const double d4 = ccw(c, d, b);
    const bool abStraddles = (d1 > 1e-4 && d2 < -1e-4) || (d1 < -1e-4 && d2 > 1e-4);
    const bool cdStraddles = (d3 > 1e-4 && d4 < -1e-4) || (d3 < -1e-4 && d4 > 1e-4);
    return abStraddles && cdStraddles;
}

double colorPerceptualDistSq(const QColor& c1, const QColor& c2) {
    const double rMean = 0.5 * (c1.red() + c2.red());
    const double dr = c1.red() - c2.red();
    const double dg = c1.green() - c2.green();
    const double db = c1.blue() - c2.blue();
    return (2.0 + rMean / 256.0) * dr * dr + 4.0 * dg * dg + (2.0 + (255.0 - rMean) / 256.0) * db * db;
}

bool parseExcelCyclicSec(const QVariant& v, int* outSec) {
    if (!v.isValid() || v.isNull()) return false;
    if (v.metaType().id() == QMetaType::QTime) {
        const QTime t = v.toTime();
        if (!t.isValid()) return false;
        *outSec = (t.minute() * 60 + t.second()) % 3600;
        return true;
    }
    if (v.metaType().id() == QMetaType::QDateTime) {
        const QTime t = v.toDateTime().time();
        if (!t.isValid()) return false;
        *outSec = (t.minute() * 60 + t.second()) % 3600;
        return true;
    }
    bool ok = false;
    const double d = v.toDouble(&ok);
    if (!ok) return false;
    int sec = static_cast<int>(std::llround(std::fmod(d * 86400.0, 3600.0)));
    if (sec < 0) sec += 3600;
    *outSec = sec % 3600;
    return true;
}

int popcountMask(int mask) {
    int c = 0;
    unsigned int u = static_cast<unsigned int>(mask);
    while (u) {
        u &= (u - 1u);
        ++c;
    }
    return c;
}

}  // namespace

QString formatCyclicSec(int sec) {
    int s = sec % 3600;
    if (s < 0) s += 3600;
    return QStringLiteral("%1:%2")
        .arg(s / 60, 2, 10, QLatin1Char('0'))
        .arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString formatCyclicDoubleSec(double sec) {
    const int rounded = static_cast<int>(std::llround(sec));
    return formatCyclicSec(rounded);
}

bool loadNanjingTimetableFromXlsx(const QString& xlsxPath,
                                  QVector<TimetableTrainVisit>* outVisits,
                                  QString* errorMessage) {
    if (!outVisits) return false;
    outVisits->clear();

    QXlsx::Document doc(xlsxPath);
    if (!doc.load()) {
        if (errorMessage) *errorMessage = QStringLiteral("无法打开时刻表文件：%1").arg(xlsxPath);
        return false;
    }

    static const QSet<QString> kSkipSheets = {
        QStringLiteral("车次"), QStringLiteral("沪宁线"), QStringLiteral("沪杭线"),
        QStringLiteral("杭淮线"), QStringLiteral("宁杭线"), QStringLiteral("马盐线"),
        QStringLiteral("苏嘉线"), QStringLiteral("K4201Z"), QStringLiteral("T5Z"),
        QStringLiteral("T157Z"),
    };

    const QStringList sheets = doc.sheetNames();
    for (const QString& rawName : sheets) {
        const QString name = rawName.trimmed();
        if (kSkipSheets.contains(name) || name.endsWith(QLatin1Char('Z'))) continue;
        if (!doc.selectSheet(rawName)) continue;

        const QXlsx::CellRange dim = doc.dimension();
        if (!dim.isValid()) continue;

        struct RowRec {
            int row = 0;
            QString st;
            int arr = 0;
            int dep = 0;
            bool hasTimes = false;
        };
        QVector<RowRec> mainRows;
        int prevRow = 0;
        const int maxR = std::min(dim.lastRow(), 60);
        for (int r = dim.firstRow(); r <= maxR; ++r) {
            const QString st = doc.read(r, 2).toString().trimmed();
            if (st.isEmpty()) {
                if (!mainRows.isEmpty()) break;
                continue;
            }
            if (prevRow > 0 && r - prevRow > 1 && !mainRows.isEmpty()) break;
            RowRec rec;
            rec.row = r;
            rec.st = st;
            auto readCachedVal = [&](int col) -> QVariant {
                auto cell = doc.cellAt(r, col);
                if (!cell) return {};
                const QVariant raw = cell->value();
                if (raw.isValid() && !raw.isNull()) return raw;
                return cell->readValue();
            };
            int a = 0, d = 0;
            if (parseExcelCyclicSec(readCachedVal(3), &a) && parseExcelCyclicSec(readCachedVal(4), &d)) {
                rec.arr = a;
                rec.dep = d;
                rec.hasTimes = true;
            }
            mainRows.push_back(rec);
            prevRow = r;
        }

        for (int i = 0; i < mainRows.size(); ++i) {
            const auto& rec = mainRows[i];
            if (rec.st != QStringLiteral("南京") || !rec.hasTimes) continue;
            if (i == mainRows.size() - 1 && !mainRows.isEmpty() &&
                mainRows.front().st == QStringLiteral("南京") && rec.arr == rec.dep) {
                continue;
            }
            const QString prevSt = (i > 0) ? mainRows[i - 1].st
                                           : (mainRows.size() >= 2 ? mainRows[mainRows.size() - 2].st : QString());
            const QString nextSt = (i + 1 < mainRows.size()) ? mainRows[i + 1].st
                                                             : (mainRows.size() >= 2 ? mainRows[1].st : QString());
            if (prevSt == QStringLiteral("南京") || nextSt == QStringLiteral("南京")) continue;

            TimetableTrainVisit v;
            v.trainName = name;
            v.arrSec = rec.arr;
            v.depSec = rec.dep;
            v.durSec = (rec.dep - rec.arr + 3600) % 3600;
            v.corridor = (prevSt == QStringLiteral("濮塘") || nextSt == QStringLiteral("濮塘"))
                             ? QStringLiteral("濮塘")
                             : QStringLiteral("宝华");
            v.rawRoute = QStringLiteral("%1 → 南京 → %2").arg(prevSt, nextSt);
            outVisits->push_back(v);
        }
    }

    std::sort(outVisits->begin(), outVisits->end(),
              [](const TimetableTrainVisit& a, const TimetableTrainVisit& b) {
                  return a.arrSec < b.arrSec;
              });

    if (outVisits->isEmpty()) {
        if (errorMessage) *errorMessage = QStringLiteral("未在时刻表中找到任何停靠「南京」的车次。");
        return false;
    }
    return true;
}

QVector<StationTrackInfo> extractStationTracks(const StationLayout& layout) {
    QVector<StationTrackInfo> result;
    if (layout.nodes.isEmpty() || layout.edges.isEmpty()) return result;

    const QPointF axis = layout.principalAxis();
    const double ax = axis.x();
    const double ay = axis.y();
    const double cx = layout.x;
    const double cy = layout.y;

    QHash<qint64, YardNode> nodeMap;
    QHash<qint64, QPointF> nodeUV;
    QHash<qint64, QVector<int>> stAdj;
    for (const auto& n : layout.nodes) {
        nodeMap.insert(n.id, n);
        const double dx = n.x - cx;
        const double dy = n.y - cy;
        nodeUV.insert(n.id, QPointF(dx * ax + dy * ay, -(-dx * ay + dy * ax)));
    }
    for (int i = 0; i < layout.edges.size(); ++i) {
        if (layout.edges[i].isStation) {
            stAdj[layout.edges[i].n0].push_back(i);
            stAdj[layout.edges[i].n1].push_back(i);
        }
    }

    struct RawTrack {
        int platformIdx = 0;
        double vMean = 0.0;
        QSet<qint64> nodeIds;
        QSet<qint64> edgeIds;
    };

    // Official terminal numbers are local to each source station. Merged hubs
    // need unique scheduling indices while retaining the original terminal numbers.
    if (layout.hasPlatformIndices()) {
        const bool merged = layout.isMerged();
        QMap<int, RawTrack> byPlatform;
        QMap<QPair<QString, int>, RawTrack> byOwnerPlatform;
        auto addEdgeToTrack = [&](qint64 id, const QString& owner, int number) {
            auto edge = std::find_if(layout.edges.cbegin(),layout.edges.cend(),
                [&](const YardEdge& e){return e.id==id;});
            if (edge==layout.edges.cend()) return;
            auto& rt = merged ? byOwnerPlatform[qMakePair(owner,number)] : byPlatform[number];
            rt.platformIdx=number;
            rt.edgeIds.insert(id); rt.nodeIds.insert(edge->n0); rt.nodeIds.insert(edge->n1);
        };
        if (merged && !layout.platformClaims.isEmpty()) {
            for (const auto& claim : layout.platformClaims)
                if (claim.platformIdx>0) addEdgeToTrack(claim.edgeId,claim.ownerStationId,claim.platformIdx);
        } else {
            for (const auto& e : layout.edges) {
                if (!e.isStation || e.platformIdx <= 0) continue;
                addEdgeToTrack(e.id,e.ownerStationId,e.platformIdx);
            }
        }

        const auto appendPlatform = [&](const RawTrack& rt, const QString& ownerId,
                                        int trackIdx1Based) {
            double vSum = 0.0;
            double minU = 1e9;
            double maxU = -1e9;
            qint64 westN = 0;
            qint64 eastN = 0;
            for (qint64 nid : rt.nodeIds) {
                const QPointF uv = nodeUV.value(nid);
                vSum += uv.y();
                if (uv.x() < minU) {
                    minU = uv.x();
                    westN = nid;
                }
                if (uv.x() > maxU) {
                    maxU = uv.x();
                    eastN = nid;
                }
            }
            StationTrackInfo info;
            info.trackIdx1Based = trackIdx1Based;
            info.ownerStationId = ownerId;
            info.rawPlatformIdx1Based = rt.platformIdx;
            info.vMean = rt.nodeIds.isEmpty() ? 0.0 : (vSum / rt.nodeIds.size());
            info.edgeIds = rt.edgeIds;
            info.westBoundaryNodeId = westN;
            info.eastBoundaryNodeId = eastN;
            if (minU < maxU) {
                info.westU = minU;
                info.eastU = maxU;
            }
            result.push_back(info);
        };

        if (!merged) {
            for (auto it = byPlatform.constBegin(); it != byPlatform.constEnd(); ++it) {
                appendPlatform(it.value(), layout.stationId, it.key());
            }
        } else {
            // Preserve merged source order, then ascending local terminal number.
            // Only platforms with declared source ownership enter the merged pool.
            int nextTrackIdx = 1;
            for (const QString& ownerId : layout.mergedSourceIds) {
                auto it = byOwnerPlatform.lowerBound(qMakePair(ownerId, 1));
                while (it != byOwnerPlatform.constEnd() && it.key().first == ownerId) {
                    appendPlatform(it.value(), ownerId, nextTrackIdx);
                    ++nextTrackIdx;
                    ++it;
                }
            }
        }
        return result;
    }

    QVector<bool> vis(layout.edges.size(), false);
    QVector<RawTrack> raw;

    for (int i = 0; i < layout.edges.size(); ++i) {
        if (vis[i] || !layout.edges[i].isStation) continue;
        RawTrack rt;
        QVector<int> stk{i};
        vis[i] = true;
        while (!stk.isEmpty()) {
            const int ei = stk.back();
            stk.pop_back();
            const auto& e = layout.edges[ei];
            rt.edgeIds.insert(e.id);
            rt.nodeIds.insert(e.n0);
            rt.nodeIds.insert(e.n1);
            for (qint64 nid : {e.n0, e.n1}) {
                if (nodeMap.value(nid).degree >= 3) continue;
                for (int nei : stAdj.value(nid)) {
                    if (!vis[nei]) {
                        vis[nei] = true;
                        stk.push_back(nei);
                    }
                }
            }
        }
        double vSum = 0.0;
        for (qint64 nid : rt.nodeIds) vSum += nodeUV.value(nid).y();
        rt.vMean = rt.nodeIds.isEmpty() ? 0.0 : (vSum / rt.nodeIds.size());
        raw.push_back(rt);
    }

    std::sort(raw.begin(), raw.end(), [](const RawTrack& a, const RawTrack& b) {
        return a.vMean < b.vMean;
    });

    QVector<RawTrack> merged;
    for (const auto& rt : raw) {
        if (!merged.isEmpty() && std::abs(rt.vMean - merged.back().vMean) < 2.2) {
            auto& dst = merged.back();
            const double w1 = std::max(1.0, static_cast<double>(dst.nodeIds.size()));
            const double w2 = std::max(1.0, static_cast<double>(rt.nodeIds.size()));
            dst.vMean = (dst.vMean * w1 + rt.vMean * w2) / (w1 + w2);
            dst.nodeIds.unite(rt.nodeIds);
            dst.edgeIds.unite(rt.edgeIds);
        } else {
            merged.push_back(rt);
        }
    }

    for (int i = 0; i < merged.size(); ++i) {
        StationTrackInfo info;
        info.trackIdx1Based = i + 1;
        info.vMean = merged[i].vMean;
        info.edgeIds = merged[i].edgeIds;
        double minU = 1e9;
        double maxU = -1e9;
        for (qint64 nid : merged[i].nodeIds) {
            const double u = nodeUV.value(nid).x();
            if (u < minU) {
                minU = u;
                info.westBoundaryNodeId = nid;
            }
            if (u > maxU) {
                maxU = u;
                info.eastBoundaryNodeId = nid;
            }
        }
        if (minU < maxU) {
            info.westU = minU;
            info.eastU = maxU;
        }
        result.push_back(info);
    }
    return result;
}

QVector<StationTrackInfo> extractPassThroughMainlines(const StationLayout& layout) {
    QVector<StationTrackInfo> result;
    if (layout.nodes.isEmpty() || layout.edges.isEmpty() || !layout.hasPlatformIndices()) {
        return result;
    }
    const QPointF axis = layout.principalAxis();
    const double ax = axis.x();
    const double ay = axis.y();
    const double cx = layout.x;
    const double cy = layout.y;

    QHash<qint64, YardNode> nodeMap;
    QHash<qint64, QPointF> nodeUV;
    QHash<qint64, QVector<int>> stAdj;
    for (const auto& n : layout.nodes) {
        nodeMap.insert(n.id, n);
        const double dx = n.x - cx;
        const double dy = n.y - cy;
        nodeUV.insert(n.id, QPointF(dx * ax + dy * ay, -(-dx * ay + dy * ax)));
    }
    for (int i = 0; i < layout.edges.size(); ++i) {
        if (layout.edges[i].isStation && layout.edges[i].platformIdx == 0) {
            stAdj[layout.edges[i].n0].push_back(i);
            stAdj[layout.edges[i].n1].push_back(i);
        }
    }

    struct RawMain {
        double vMean = 0.0;
        QSet<qint64> nodeIds;
        QSet<qint64> edgeIds;
    };
    QVector<bool> vis(layout.edges.size(), false);
    QVector<RawMain> raw;
    for (int i = 0; i < layout.edges.size(); ++i) {
        if (vis[i] || !layout.edges[i].isStation || layout.edges[i].platformIdx != 0) continue;
        RawMain rm;
        QVector<int> stk{i};
        vis[i] = true;
        while (!stk.isEmpty()) {
            const int ei = stk.back();
            stk.pop_back();
            const auto& e = layout.edges[ei];
            rm.edgeIds.insert(e.id);
            rm.nodeIds.insert(e.n0);
            rm.nodeIds.insert(e.n1);
            for (qint64 nid : {e.n0, e.n1}) {
                if (nodeMap.value(nid).degree >= 3) continue;
                for (int nei : stAdj.value(nid)) {
                    if (!vis[nei]) {
                        vis[nei] = true;
                        stk.push_back(nei);
                    }
                }
            }
        }
        double vSum = 0.0;
        for (qint64 nid : rm.nodeIds) vSum += nodeUV.value(nid).y();
        rm.vMean = rm.nodeIds.isEmpty() ? 0.0 : (vSum / rm.nodeIds.size());
        raw.push_back(rm);
    }

    std::sort(raw.begin(), raw.end(), [](const RawMain& a, const RawMain& b) {
        return a.vMean < b.vMean;
    });

    QVector<RawMain> merged;
    for (const auto& rm : raw) {
        if (!merged.isEmpty() && std::abs(rm.vMean - merged.back().vMean) < 2.2) {
            auto& dst = merged.back();
            const double w1 = std::max(1.0, static_cast<double>(dst.nodeIds.size()));
            const double w2 = std::max(1.0, static_cast<double>(rm.nodeIds.size()));
            dst.vMean = (dst.vMean * w1 + rm.vMean * w2) / (w1 + w2);
            dst.nodeIds.unite(rm.nodeIds);
            dst.edgeIds.unite(rm.edgeIds);
        } else {
            merged.push_back(rm);
        }
    }

    for (int i = 0; i < merged.size(); ++i) {
        StationTrackInfo info;
        info.trackIdx1Based = -(i + 1);
        info.isPassThroughMainline = true;
        info.vMean = merged[i].vMean;
        info.edgeIds = merged[i].edgeIds;
        double minU = 1e9;
        double maxU = -1e9;
        for (qint64 nid : merged[i].nodeIds) {
            const double u = nodeUV.value(nid).x();
            if (u < minU) {
                minU = u;
                info.westBoundaryNodeId = nid;
            }
            if (u > maxU) {
                maxU = u;
                info.eastBoundaryNodeId = nid;
            }
        }
        if (minU < maxU) {
            info.westU = minU;
            info.eastU = maxU;
        }
        result.push_back(info);
    }
    return result;
}

QHash<QString, TrajectoryExitHint> buildTrajectoryExitHints(const StationLayout& layout,
                                                            const QMap<QString, PhysicalSegment>& segments,
                                                            double matchToleranceM) {
    // PhysicalSegment::polyline stores interval geometry without a guaranteed direction.
    // Using it to infer arrivals and departures can create false running-direction hints
    // and incorrectly assign the same track to both directions.
    Q_UNUSED(layout);
    Q_UNUSED(segments);
    Q_UNUSED(matchToleranceM);
    return {};
}

QHash<QString, TrajectoryExitHint> buildSegmentExitHints(
    const StationLayout& layout,
    const QMap<QString, PhysicalSegment>& segments,
    bool leftHandRunning,
    double matchToleranceM) {
    QHash<QString, TrajectoryExitHint> hints;
    const QPointF axis = layout.principalAxis();
    const double cx = layout.x;
    const double cy = layout.y;

    auto toScene = [&](double wx, double wy) -> QPointF {
        const double dx = wx - cx;
        const double dy = wy - cy;
        return QPointF(dx * axis.x() + dy * axis.y(),
                       -(-dx * axis.y() + dy * axis.x()));
    };

    QHash<qint64, YardNode> nodeMap;
    QHash<qint64, QPointF> nodeUV;
    for (const auto& node : layout.nodes) {
        nodeMap.insert(node.id, node);
        nodeUV.insert(node.id, toScene(node.x, node.y));
    }

    QHash<qint64, QVector<int>> allAdj;
    for (int i = 0; i < layout.edges.size(); ++i) {
        allAdj[layout.edges[i].n0].push_back(i);
        allAdj[layout.edges[i].n1].push_back(i);
    }

    auto outTangent = [&](qint64 nodeId) -> QPointF {
        double sx = 0.0;
        double sy = 0.0;
        for (int edgeIndex : allAdj.value(nodeId)) {
            const auto& edge = layout.edges[edgeIndex];
            double tx = 0.0;
            double ty = 0.0;
            if (edge.n0 == nodeId) {
                tx = edge.t0x;
                ty = edge.t0y;
                if (std::hypot(tx, ty) < 1e-3) {
                    tx = nodeMap.value(edge.n1).x - nodeMap.value(edge.n0).x;
                    ty = nodeMap.value(edge.n1).y - nodeMap.value(edge.n0).y;
                }
            } else {
                tx = -edge.t1x;
                ty = -edge.t1y;
                if (std::hypot(tx, ty) < 1e-3) {
                    tx = nodeMap.value(edge.n0).x - nodeMap.value(edge.n1).x;
                    ty = nodeMap.value(edge.n0).y - nodeMap.value(edge.n1).y;
                }
            }
            const double length = std::hypot(tx, ty);
            if (length > 1e-5) {
                sx -= tx / length;
                sy -= ty / length;
            }
        }
        QPointF tangent(sx * axis.x() + sy * axis.y(),
                        -(-sx * axis.y() + sy * axis.x()));
        const double length = std::hypot(tangent.x(), tangent.y());
        if (length > 1e-5) {
            return QPointF(tangent.x() / length, tangent.y() / length);
        }
        const QPointF uv = nodeUV.value(nodeId);
        return uv.x() >= 0.0 ? QPointF(1.0, 0.0) : QPointF(-1.0, 0.0);
    };

    auto stripStationSuffix = [](QString name) {
        name = name.trimmed();
        if (name.endsWith(QStringLiteral("站")) && name.size() > 1) {
            name.chop(1);
        }
        return name;
    };

    auto pointSegmentDistance = [](const QPointF& point, const QPointF& a, const QPointF& b) {
        const QPointF delta = b - a;
        const double lengthSquared = delta.x() * delta.x() + delta.y() * delta.y();
        if (lengthSquared <= 1e-12) {
            return std::hypot(point.x() - a.x(), point.y() - a.y());
        }
        const QPointF offset = point - a;
        const double t = std::clamp((offset.x() * delta.x() + offset.y() * delta.y()) /
                                        lengthSquared,
                                    0.0, 1.0);
        const QPointF projection = a + delta * t;
        return std::hypot(point.x() - projection.x(), point.y() - projection.y());
    };

    // A merged yard can have parallel, disconnected throats with identical names.
    // Only match a measured segment to exits that can reach its source yard.
    QHash<QString, QSet<qint64>> sourceExits;
    if (layout.isMerged()) {
        const auto tracks = extractStationTracks(layout);
        for (const auto& ex : layout.exits) {
            if (!ex.enabled) continue;
            QHash<QString, TrajectoryExitHint> probe;
            auto& target = probe[QStringLiteral("seg:probe")];
            target.arrExitNodeIds.insert(ex.nodeId);
            target.depExitNodeIds.insert(ex.nodeId);
            for (const auto& tk : tracks) {
                if (sourceExits.value(tk.ownerStationId).contains(ex.nodeId)) continue;
                if (!computeCandidateThroatRoutes(layout, tracks, tk.trackIdx1Based, QString(),
                        ex.directionOverride != 2, 1, leftHandRunning, &probe, QStringLiteral("probe")).isEmpty())
                    sourceExits[tk.ownerStationId].insert(ex.nodeId);
            }
        }
    }
    struct MatchedExit {
        qint64 nodeId = 0;
        double distance = 0.0;
    };

    for (auto it = segments.constBegin(); it != segments.constEnd(); ++it) {
        const PhysicalSegment& segment = it.value();
        const auto local = [&](const QString& id) {
            return id == layout.stationId || layout.mergedSourceIds.contains(id);
        };
        if (local(segment.fromNodeId) == local(segment.toNodeId)) continue;

        const auto& source = local(segment.fromNodeId) ? segment.fromNodeId : segment.toNodeId;
        const auto usable = [&](const YardExit& ex) {
            return ex.enabled && (!layout.isMerged() || sourceExits.value(source).contains(ex.nodeId));
        };
        struct PolyWithDir {
            const QVector<QPointF>* pts = nullptr;
            bool isArrival = true;
        };
        auto classifyPolyIsArrival = [&](const QVector<QPointF>& pl) -> bool {
            if (pl.size() < 2) return true;
            const double dFront = std::hypot(pl.front().x() - cx, pl.front().y() - cy);
            const double dBack = std::hypot(pl.back().x() - cx, pl.back().y() - cy);
            return dBack < dFront;
        };
        QVector<PolyWithDir> polylines;
        if (!segment.polylineFwd.isEmpty()) {
            polylines.push_back({&segment.polylineFwd, classifyPolyIsArrival(segment.polylineFwd)});
        }
        if (!segment.polylineRev.isEmpty()) {
            polylines.push_back({&segment.polylineRev, classifyPolyIsArrival(segment.polylineRev)});
        }
        if (polylines.isEmpty()) {
            if (!segment.polyline.isEmpty()) {
                polylines.push_back({&segment.polyline, classifyPolyIsArrival(segment.polyline)});
            }
            if (!segment.returnPolyline.isEmpty()) {
                polylines.push_back({&segment.returnPolyline, classifyPolyIsArrival(segment.returnPolyline)});
            }
        }
        if (polylines.isEmpty()) continue;

        qint64 measuredArrNode = 0;
        double measuredArrDist = std::numeric_limits<double>::infinity();
        qint64 measuredDepNode = 0;
        double measuredDepDist = std::numeric_limits<double>::infinity();
        for (const auto& item : polylines) {
            const auto& polyline = *item.pts;
            if (polyline.isEmpty()) continue;
            MatchedExit best;
            best.distance = std::numeric_limits<double>::infinity();
            for (const auto& exit : layout.exits) {
                if (!usable(exit)) continue;
                const QPointF exitPoint = nodeUV.value(exit.nodeId);
                double distance = std::numeric_limits<double>::infinity();
                if (polyline.size() == 1) {
                    const QPointF point = toScene(polyline[0].x(), polyline[0].y());
                    distance = std::hypot(exitPoint.x() - point.x(), exitPoint.y() - point.y());
                } else {
                    for (int i = 1; i < polyline.size(); ++i) {
                        const QPointF a = toScene(polyline[i - 1].x(), polyline[i - 1].y());
                        const QPointF b = toScene(polyline[i].x(), polyline[i].y());
                        distance = std::min(distance, pointSegmentDistance(exitPoint, a, b));
                    }
                }
                if (distance < best.distance) {
                    best.nodeId = exit.nodeId;
                    best.distance = distance;
                }
            }
            if (best.distance <= matchToleranceM) {
                if (item.isArrival) {
                    if (best.distance < measuredArrDist) {
                        measuredArrDist = best.distance;
                        measuredArrNode = best.nodeId;
                    }
                } else {
                    if (best.distance < measuredDepDist) {
                        measuredDepDist = best.distance;
                        measuredDepNode = best.nodeId;
                    }
                }
            }
        }
        if (measuredArrNode == 0 && measuredDepNode == 0) continue;

        // Case 1: Both arrival and departure polylines matched distinct exits directly.
        if (measuredArrNode != 0 && measuredDepNode != 0 && measuredArrNode != measuredDepNode) {
            TrajectoryExitHint& hint = hints[QStringLiteral("seg:") + segment.id];
            hint.arrExitNodeIds.insert(measuredArrNode);
            hint.depExitNodeIds.insert(measuredDepNode);
            continue;
        }

        // Case 2: Single-direction polyline (or both hit the same exit): pair with the adjacent
        // same-corridor exit on the side dictated by leftHandRunning + measured travel direction
        // (critical for 4-track corridors like Shanghai-Kunshan where the inner track has equal
        // ~5m spacing on both sides). Fall back to the opposite side only if no exit exists on
        // the preferred side (legacy normalized single polyline).
        const qint64 e1 = (measuredArrNode != 0) ? measuredArrNode : measuredDepNode;
        const bool e1IsArr = (measuredArrNode != 0);
        const auto firstExit = std::find_if(layout.exits.cbegin(), layout.exits.cend(),
                                            [e1](const YardExit& exit) {
                                                return exit.enabled && exit.nodeId == e1;
                                            });
        if (firstExit == layout.exits.cend()) continue;
        const QPointF uv1 = nodeUV.value(e1);
        const QPointF tangent1 = outTangent(e1);
        const QPointF leftN1(tangent1.y(), -tangent1.x());
        const double p1Side = uv1.x() * leftN1.x() + uv1.y() * leftN1.y();
        // In left-hand running: dep has larger p (left of outgoing tangent), arr has smaller p.
        // In right-hand running: opposite.
        const double wantSign = leftHandRunning ? (e1IsArr ? 1.0 : -1.0) : (e1IsArr ? -1.0 : 1.0);

        double bestPreferredSideDist = std::numeric_limits<double>::infinity();
        double bestAlignedDistance = std::numeric_limits<double>::infinity();
        double bestDistance = std::numeric_limits<double>::infinity();
        qint64 preferredSideNode = 0;
        qint64 alignedNode = 0;
        qint64 nearestNode = 0;
        for (const auto& exit : layout.exits) {
            if (!usable(exit) || exit.nodeId == e1 ||
                stripStationSuffix(exit.toStationName) != stripStationSuffix(firstExit->toStationName)) {
                continue;
            }
            const QPointF uv = nodeUV.value(exit.nodeId);
            if ((uv.x() >= 0.0) != (uv1.x() >= 0.0)) continue;
            const double distance = std::hypot(uv.x() - uv1.x(), uv.y() - uv1.y());
            if (distance < bestDistance) {
                bestDistance = distance;
                nearestNode = exit.nodeId;
            }
            const QPointF tangent = outTangent(exit.nodeId);
            const double dot = tangent1.x() * tangent.x() + tangent1.y() * tangent.y();
            if (dot >= 0.70) {
                if (distance < bestAlignedDistance) {
                    bestAlignedDistance = distance;
                    alignedNode = exit.nodeId;
                }
                const double pCand = uv.x() * leftN1.x() + uv.y() * leftN1.y();
                if ((pCand - p1Side) * wantSign > 1.0 && distance < bestPreferredSideDist) {
                    bestPreferredSideDist = distance;
                    preferredSideNode = exit.nodeId;
                }
            }
        }
        const qint64 e2 = (preferredSideNode != 0) ? preferredSideNode
                                                   : (alignedNode != 0 ? alignedNode : nearestNode);
        if (e2 == 0) {
            TrajectoryExitHint& hint = hints[QStringLiteral("seg:") + segment.id];
            hint.arrExitNodeIds.insert(e1);
            hint.depExitNodeIds.insert(e1);
            continue;
        }

        QPointF avgT = outTangent(e1) + outTangent(e2);
        double tangentLength = std::hypot(avgT.x(), avgT.y());
        if (tangentLength <= 1e-5) {
            avgT = outTangent(e1);
            tangentLength = std::hypot(avgT.x(), avgT.y());
        }
        if (tangentLength <= 1e-5) continue;
        avgT = QPointF(avgT.x() / tangentLength, avgT.y() / tangentLength);
        const QPointF leftN(avgT.y(), -avgT.x());
        const QPointF uv2 = nodeUV.value(e2);
        const double p1 = uv1.x() * leftN.x() + uv1.y() * leftN.y();
        const double p2 = uv2.x() * leftN.x() + uv2.y() * leftN.y();
        const qint64 frontNode = p1 < p2 ? e1 : e2;
        const qint64 backNode = p1 < p2 ? e2 : e1;
        const qint64 arrNode = leftHandRunning ? frontNode : backNode;
        const qint64 depNode = leftHandRunning ? backNode : frontNode;
        TrajectoryExitHint& hint = hints[QStringLiteral("seg:") + segment.id];
        hint.arrExitNodeIds.insert(arrNode);
        hint.depExitNodeIds.insert(depNode);
    }
    return hints;
}

namespace {

struct CorridorExitSelection {
    QSet<qint64> eastTargets;
    QSet<qint64> westTargets;
    bool hasDoubleTrackGroup = false;
};

 // Select target exit nodes for a corridor using 2-layer priority:
 //   Layer 1: Manual per-exit enabled / directionOverride (highest priority)
 //   Layer 2: Geometric tangent + left/right-hand running pairing (splits 4+ parallel tracks
 //            into adjacent double-track pairs instead of dropping inner tracks!)
 // Directionless PhysicalSegment::polyline data is not used to override these rules.
CorridorExitSelection selectCorridorTargetExits(const StationLayout& layout,
                                                const QHash<qint64, YardNode>& nodeMap,
                                                const QHash<qint64, QPointF>& nodeUV,
                                                const QPointF& axis,
                                                const QString& corridor,
                                                bool isArrival,
                                                bool leftHandRunning = true,
                                                const QHash<QString, TrajectoryExitHint>* trajectoryHints = nullptr,
                                                const QString& physicalSegmentId = QString()) {
    CorridorExitSelection sel;
    auto stripStationSuffix = [](const QString& s) -> QString {
        QString t = s.trimmed();
        if (t.endsWith(QStringLiteral("站")) && t.size() > 1) t.chop(1);
        return t;
    };
    const QString targetCorrNorm = stripStationSuffix(corridor);

    QVector<qint64> matchedNodeIds;
    QVector<int> matchedDirOverrides;
    QSet<qint64> seenNodes;
    for (const auto& ex : layout.exits) {
        if (!ex.enabled || (ex.directionOverride && ex.directionOverride != (isArrival ? 1 : 2))) continue;
        if (ex.toStationName.trimmed() == corridor.trimmed() && !seenNodes.contains(ex.nodeId)) {
            seenNodes.insert(ex.nodeId);
            matchedNodeIds.push_back(ex.nodeId);
            matchedDirOverrides.push_back(ex.directionOverride);
        }
    }
    if (matchedNodeIds.isEmpty() && !targetCorrNorm.isEmpty()) {
        for (const auto& ex : layout.exits) {
            if (!ex.enabled || (ex.directionOverride && ex.directionOverride != (isArrival ? 1 : 2))) continue;
            if (stripStationSuffix(ex.toStationName) == targetCorrNorm && !seenNodes.contains(ex.nodeId)) {
                seenNodes.insert(ex.nodeId);
                matchedNodeIds.push_back(ex.nodeId);
                matchedDirOverrides.push_back(ex.directionOverride);
            }
        }
    }
    // Layer 1: Manual directionOverride (1=arrival-only, 2=departure-only)
    if (!matchedNodeIds.isEmpty()) {
        const int wantOverride = isArrival ? 1 : 2;
        QSet<qint64> manualDirNodes;
        bool hasAnyDirOverride = false;
        for (int i = 0; i < matchedNodeIds.size(); ++i) {
            if (matchedDirOverrides[i] != 0) hasAnyDirOverride = true;
            if (matchedDirOverrides[i] == wantOverride) {
                manualDirNodes.insert(matchedNodeIds[i]);
            }
        }
        if (hasAnyDirOverride && !manualDirNodes.isEmpty()) {
            sel.hasDoubleTrackGroup = (matchedNodeIds.size() >= 2);
            for (qint64 nid : manualDirNodes) {
                if (nodeUV.value(nid).x() >= 0.0) sel.eastTargets.insert(nid);
                else sel.westTargets.insert(nid);
            }
            return sel;
        }
    }

    // Layer 2: Exact physical segment exit pair (also works when corridor is a # waypoint
    // such as 常淮线路所 whose name does not match any physical station exit directly).
    if (!physicalSegmentId.isEmpty() && trajectoryHints != nullptr) {
        const auto it = trajectoryHints->constFind(QStringLiteral("seg:") + physicalSegmentId);
        if (it != trajectoryHints->constEnd()) {
            const QSet<qint64>& hinted = isArrival ? it->arrExitNodeIds : it->depExitNodeIds;
            for (qint64 nodeId : hinted) {
                const bool enabled = std::any_of(layout.exits.cbegin(), layout.exits.cend(),
                                                 [nodeId, isArrival](const YardExit& exit) {
                                                     return exit.enabled && exit.nodeId == nodeId &&
                                                             (!exit.directionOverride || exit.directionOverride == (isArrival ? 1 : 2));
                                                 });
                if (!enabled) continue;
                if (nodeUV.value(nodeId).x() >= 0.0) sel.eastTargets.insert(nodeId);
                else sel.westTargets.insert(nodeId);
            }
            if (!sel.eastTargets.isEmpty() || !sel.westTargets.isEmpty()) {
                sel.hasDoubleTrackGroup = true;
                return sel;
            }
        }
    }

    if (matchedNodeIds.isEmpty()) return sel;

    // Layer 2: Measured trajectory polyline hints (when present for this corridor & direction)
    if (trajectoryHints && !trajectoryHints->isEmpty()) {
        const TrajectoryExitHint* hintPtr = nullptr;
        auto it = trajectoryHints->constFind(corridor.trimmed());
        if (it != trajectoryHints->constEnd()) {
            hintPtr = &it.value();
        } else if (!targetCorrNorm.isEmpty()) {
            for (auto hit = trajectoryHints->constBegin(); hit != trajectoryHints->constEnd(); ++hit) {
                if (stripStationSuffix(hit.key()) == targetCorrNorm) {
                    hintPtr = &hit.value();
                    break;
                }
            }
        }
        if (hintPtr) {
            const QSet<qint64>& hinted = isArrival ? hintPtr->arrExitNodeIds : hintPtr->depExitNodeIds;
            QVector<qint64> validHinted;
            for (qint64 nid : matchedNodeIds) {
                if (hinted.contains(nid)) validHinted.push_back(nid);
            }
            if (!validHinted.isEmpty()) {
                sel.hasDoubleTrackGroup = (matchedNodeIds.size() >= 2);
                for (qint64 nid : validHinted) {
                    if (nodeUV.value(nid).x() >= 0.0) sel.eastTargets.insert(nid);
                    else sel.westTargets.insert(nid);
                }
                return sel;
            }
        }
    }

    const double ax = axis.x();
    const double ay = axis.y();
    auto vecToScene = [&](double vx, double vy) -> QPointF {
        return QPointF(vx * ax + vy * ay, -(-vx * ay + vy * ax));
    };

    // Map each exit node to its outgoing unit tangent vector T in aligned scene coords (pointing away from station)
    QHash<qint64, QVector<int>> allAdj;
    for (int i = 0; i < layout.edges.size(); ++i) {
        allAdj[layout.edges[i].n0].push_back(i);
        allAdj[layout.edges[i].n1].push_back(i);
    }

    auto computeExitOutTangent = [&](qint64 nid) -> QPointF {
        const auto& inc = allAdj.value(nid);
        double sx = 0.0, sy = 0.0;
        for (int ei : inc) {
            const auto& e = layout.edges[ei];
            double tx = 0.0, ty = 0.0;
            // Direction pointing INTO the station along edge ei from nid
            if (e.n0 == nid) {
                tx = e.t0x;
                ty = e.t0y;
                if (std::hypot(tx, ty) < 1e-3) {
                    tx = nodeMap.value(e.n1).x - nodeMap.value(e.n0).x;
                    ty = nodeMap.value(e.n1).y - nodeMap.value(e.n0).y;
                }
            } else {
                tx = -e.t1x;
                ty = -e.t1y;
                if (std::hypot(tx, ty) < 1e-3) {
                    tx = nodeMap.value(e.n0).x - nodeMap.value(e.n1).x;
                    ty = nodeMap.value(e.n0).y - nodeMap.value(e.n1).y;
                }
            }
            const double len = std::hypot(tx, ty);
            if (len > 1e-5) {
                // Outgoing tangent (away from station) is the opposite of inward direction
                sx -= tx / len;
                sy -= ty / len;
            }
        }
        QPointF t = vecToScene(sx, sy);
        const double l = std::hypot(t.x(), t.y());
        if (l > 1e-5) return QPointF(t.x() / l, t.y() / l);
        const QPointF uv = nodeUV.value(nid);
        return (uv.x() >= 0.0) ? QPointF(1.0, 0.0) : QPointF(-1.0, 0.0);
    };

    struct ExitGeom {
        qint64 nodeId = 0;
        QPointF uv;
        QPointF outT;  // unit vector pointing away from station in (u, y)
    };
    QVector<ExitGeom> geoms;
    geoms.reserve(matchedNodeIds.size());
    for (qint64 nid : matchedNodeIds) {
        geoms.push_back(ExitGeom{nid, nodeUV.value(nid), computeExitOutTangent(nid)});
    }

    // Cluster exits into parallel line groups (single-track, double-track, etc.).
    // Special case: if a side (east or west) has exactly 2 exits with the same corridor name,
    // they are a directional double-track pair even if separated by a grade-separated flying
    // junction (> 14m lateral spacing, e.g. Wuxi's Nanxun corridor separated by ~130m).
    // Only apply tight 14m lateral clustering when a side has >= 3 exits (e.g. 4-track HSR + conv).
    QVector<int> eastIdx, westIdx;
    for (int i = 0; i < geoms.size(); ++i) {
        if (geoms[i].uv.x() >= 0.0) eastIdx.push_back(i);
        else westIdx.push_back(i);
    }

    auto processSide = [&](const QVector<int>& sideIndices, bool sideIsEast) {
        if (sideIndices.isEmpty()) return;
        QVector<QVector<int>> groups;
        if (sideIndices.size() == 2) {
            groups.push_back(sideIndices);
        } else {
            QVector<bool> used(sideIndices.size(), false);
            for (int i = 0; i < sideIndices.size(); ++i) {
                if (used[i]) continue;
                QVector<int> grp;
                QVector<int> queue{i};
                used[i] = true;
                while (!queue.isEmpty()) {
                    const int ui = queue.back();
                    queue.pop_back();
                    const int u = sideIndices[ui];
                    grp.push_back(u);
                    for (int vi = 0; vi < sideIndices.size(); ++vi) {
                        if (used[vi]) continue;
                        const int v = sideIndices[vi];
                        const double dotT = geoms[u].outT.x() * geoms[v].outT.x() + geoms[u].outT.y() * geoms[v].outT.y();
                        if (dotT < 0.70) continue;
                        QPointF avgT = geoms[u].outT + geoms[v].outT;
                        const double tl = std::hypot(avgT.x(), avgT.y());
                        if (tl < 1e-5) continue;
                        avgT = QPointF(avgT.x() / tl, avgT.y() / tl);
                        const QPointF leftN(avgT.y(), -avgT.x());
                        const QPointF d = geoms[v].uv - geoms[u].uv;
                        const double perpDist = std::abs(d.x() * leftN.x() + d.y() * leftN.y());
                        const double longDist = std::abs(d.x() * avgT.x() + d.y() * avgT.y());
                        if (perpDist <= 14.0 && longDist <= 260.0) {
                            used[vi] = true;
                            queue.push_back(vi);
                        }
                    }
                }
                groups.push_back(std::move(grp));
            }
        }

        auto addTarget = [&](qint64 nid) {
            if (sideIsEast) sel.eastTargets.insert(nid);
            else sel.westTargets.insert(nid);
        };

        for (auto& grp : groups) {
            if (grp.size() == 1) {
                addTarget(geoms[grp[0]].nodeId);
            } else {
                sel.hasDoubleTrackGroup = true;
                QPointF sumT(0.0, 0.0);
                for (int idx : grp) sumT += geoms[idx].outT;
                const double tl = std::hypot(sumT.x(), sumT.y());
                const QPointF avgT = (tl > 1e-5) ? QPointF(sumT.x() / tl, sumT.y() / tl)
                                                 : (sideIsEast ? QPointF(1.0, 0.0) : QPointF(-1.0, 0.0));
                const QPointF leftN(avgT.y(), -avgT.x());
                std::sort(grp.begin(), grp.end(), [&](int a, int b) {
                    const double pa = geoms[a].uv.x() * leftN.x() + geoms[a].uv.y() * leftN.y();
                    const double pb = geoms[b].uv.x() * leftN.x() + geoms[b].uv.y() * leftN.y();
                    return pa < pb;
                });
                const bool pickFront = leftHandRunning ? isArrival : !isArrival;
                if (grp.size() >= 4 && (grp.size() % 2 == 0)) {
                    // Tightly parallel 4-track / 2k-track corridor (e.g. Shanghai 4-track Kunshan):
                    // split into adjacent double-track pairs [0,1], [2,3], ... so inner tracks are
                    // NEVER silently discarded!
                    for (int p = 0; p + 1 < grp.size(); p += 2) {
                        const qint64 chosen = pickFront ? geoms[grp[p]].nodeId : geoms[grp[p + 1]].nodeId;
                        addTarget(chosen);
                    }
                } else {
                    const qint64 chosen = pickFront ? geoms[grp.front()].nodeId : geoms[grp.back()].nodeId;
                    addTarget(chosen);
                }
            }
        }
    };

    processSide(eastIdx, true);
    processSide(westIdx, false);
    return sel;
}

}  // namespace

QVector<ThroatRouteResult> computeCandidateThroatRoutes(const StationLayout& layout,
                                                        const QVector<StationTrackInfo>& tracks,
                                                        int trackIdx1Based,
                                                        const QString& corridor,
                                                        bool isArrival,
                                                        int maxCandidates,
                                                        bool leftHandRunning,
                                                        const QHash<QString, TrajectoryExitHint>* trajectoryHints,
                                                        const QString& physicalSegmentId) {
    QVector<ThroatRouteResult> results;
    if (maxCandidates <= 0) return results;

    const StationTrackInfo* tkPtr = nullptr;
    for (const auto& tk : tracks) {
        if (tk.trackIdx1Based == trackIdx1Based) {
            tkPtr = &tk;
            break;
        }
    }
    QVector<StationTrackInfo> fallbackMainlines;
    if (!tkPtr && trackIdx1Based < 0) {
        fallbackMainlines = extractPassThroughMainlines(layout);
        for (const auto& tk : fallbackMainlines) {
            if (tk.trackIdx1Based == trackIdx1Based) {
                tkPtr = &tk;
                break;
            }
        }
    }
    if (!tkPtr) return results;
    const auto& tkInfo = *tkPtr;

    const QPointF axis = layout.principalAxis();
    const double ax = axis.x();
    const double ay = axis.y();
    const double cx = layout.x;
    const double cy = layout.y;

    auto toScene = [&](double wx, double wy) -> QPointF {
        const double dx = wx - cx;
        const double dy = wy - cy;
        return QPointF(dx * ax + dy * ay, -(-dx * ay + dy * ax));
    };
    auto vecToScene = [&](double vx, double vy) -> QPointF {
        return QPointF(vx * ax + vy * ay, -(-vx * ay + vy * ax));
    };

    QHash<qint64, YardNode> nodeMap;
    QHash<qint64, QPointF> nodeUV;
    for (const auto& n : layout.nodes) {
        nodeMap.insert(n.id, n);
        nodeUV.insert(n.id, toScene(n.x, n.y));
    }

    const CorridorExitSelection exitSel =
        selectCorridorTargetExits(layout, nodeMap, nodeUV, axis, corridor, isArrival,
                                  leftHandRunning, trajectoryHints, physicalSegmentId);
    if (exitSel.eastTargets.isEmpty() && exitSel.westTargets.isEmpty()) return results;

    const bool hasPlatIds = layout.hasPlatformIndices();
    QHash<qint64, QVector<int>> adj;
    for (int i = 0; i < layout.edges.size(); ++i) {
        const auto& e = layout.edges[i];
        if (tkInfo.edgeIds.contains(e.id)) continue;
        // When official platformIdx is present, allow routing over non-platform pass-through
        // station edges (platformIdx == 0), while forbidding cutting through other platforms.
        if (hasPlatIds) {
            if (e.isStation && e.platformIdx > 0) continue;
        } else {
            if (e.isStation) continue;
        }
        adj[e.n0].push_back(i);
        adj[e.n1].push_back(i);
    }

    auto edgeOutDir = [&](int ei, qint64 atNode) -> QPointF {
        const auto& e = layout.edges[ei];
        double tx = 0.0, ty = 0.0;
        if (e.n0 == atNode) {
            tx = e.t0x;
            ty = e.t0y;
            if (std::hypot(tx, ty) < 1e-3) {
                tx = nodeMap.value(e.n1).x - nodeMap.value(e.n0).x;
                ty = nodeMap.value(e.n1).y - nodeMap.value(e.n0).y;
            }
        } else {
            tx = -e.t1x;
            ty = -e.t1y;
            if (std::hypot(tx, ty) < 1e-3) {
                tx = nodeMap.value(e.n0).x - nodeMap.value(e.n1).x;
                ty = nodeMap.value(e.n0).y - nodeMap.value(e.n1).y;
            }
        }
        const double len = std::hypot(tx, ty);
        return (len > 1e-5) ? QPointF(tx / len, ty / len) : QPointF(1.0, 0.0);
    };

    auto chordDir = [&](qint64 nA, qint64 nB) -> QPointF {
        const QPointF pA = nodeUV.value(nA);
        const QPointF pB = nodeUV.value(nB);
        const double dx = pB.x() - pA.x();
        const double dy = pB.y() - pA.y();
        const double l = std::hypot(dx, dy);
        return (l > 1e-5) ? QPointF(dx / l, dy / l) : QPointF(1.0, 0.0);
    };

    struct RawPath {
        bool isEastThroat = true;
        qint64 startNode = 0;
        QVector<int> edgeIndices;
        QVector<qint64> nodeIds;  // startNode -> ... -> targetExitNode
        double zigzagM = 0.0;
        double lengthM = 0.0;
        int switchCount = 0;
        int divergingSwitchCount = 0;
        double score = 0.0;
    };

    QVector<RawPath> rawPaths;
    constexpr int maxBranchDepth = 64;
    constexpr int kMaxEnumerated = 400;

    auto runSideDfs = [&](bool eastSide, qint64 startNode, const QSet<qint64>& targetSet) {
        if (startNode == 0 || targetSet.isEmpty()) return;
        QVector<int> curEdges;
        QVector<qint64> curNodes;
        QSet<qint64> curNodeSet;

        // Collapse degree-two runs in the traversal stack only. Retain each
        // original node/edge for geometry, signal and collision checks.
        auto dfs = [&](auto&& self, qint64 curN, int viaE, int depth) -> void {
            const auto base = curEdges.size();
            while (rawPaths.size() < kMaxEnumerated) {
                if (targetSet.contains(curN)) {
                    RawPath rp;
                    rp.isEastThroat = eastSide;
                    rp.startNode = startNode;
                    rp.edgeIndices = curEdges;
                    rp.nodeIds = curNodes;
                    rawPaths.push_back(std::move(rp));
                    break;
                }
                const auto inc = adj.value(curN);
                const bool branch = inc.size() > 2;
                if (branch && depth >= maxBranchDepth) break;
                const auto in = edgeOutDir(viaE, curN);
                bool advance = false;
                for (int ei : inc) {
                    if (ei == viaE || QPointF::dotProduct(edgeOutDir(ei, curN), in) >= -0.5) continue;
                    const auto& edge = layout.edges[ei];
                    const auto next = edge.n0 == curN ? edge.n1 : edge.n0;
                    if (curNodeSet.contains(next)) continue;
                    curEdges.append(ei);
                    curNodes.append(next);
                    curNodeSet.insert(next);
                    if (!branch) {
                        curN = next;
                        viaE = ei;
                        advance = true;
                        break;
                    }
                    self(self, next, ei, depth + 1);
                    curNodeSet.remove(curNodes.takeLast());
                    curEdges.removeLast();
                }
                if (!advance) break;
            }
            while (curEdges.size() > base) {
                curNodeSet.remove(curNodes.takeLast());
                curEdges.removeLast();
            }
        };

        const double throatDirSign = eastSide ? 1.0 : -1.0;
        curNodes.push_back(startNode);
        curNodeSet.insert(startNode);
        for (int ei : adj.value(startNode)) {
            const QPointF d0 = edgeOutDir(ei, startNode);
            if (throatDirSign * (d0.x() * ax + d0.y() * ay) > 0.3) {
                const auto& e = layout.edges[ei];
                const qint64 nxt = (e.n0 == startNode) ? e.n1 : e.n0;
                if (curNodeSet.contains(nxt)) continue;
                curEdges.push_back(ei);
                curNodes.push_back(nxt);
                curNodeSet.insert(nxt);
                dfs(dfs, nxt, ei, 0);
                curNodeSet.remove(nxt);
                curNodes.pop_back();
                curEdges.pop_back();
            }
        }
    };

    runSideDfs(true, tkInfo.eastBoundaryNodeId, exitSel.eastTargets);
    runSideDfs(false, tkInfo.westBoundaryNodeId, exitSel.westTargets);

    if (rawPaths.isEmpty()) return results;

    // Score each path by: lateral zig-zag detour + true diverging switch transitions + physical length
    for (auto& rp : rawPaths) {
        double totDv = 0.0;
        double totLen = 0.0;
        for (int k = 1; k < rp.nodeIds.size(); ++k) {
            const QPointF p0 = nodeUV.value(rp.nodeIds[k - 1]);
            const QPointF p1 = nodeUV.value(rp.nodeIds[k]);
            totDv += std::abs(p1.y() - p0.y());
            totLen += std::hypot(p1.x() - p0.x(), p1.y() - p0.y());
        }
        const double directDv = std::abs(nodeUV.value(rp.nodeIds.back()).y() - nodeUV.value(rp.nodeIds.front()).y());
        rp.zigzagM = std::max(0.0, totDv - directDv);
        rp.lengthM = totLen;

        int swCnt = 0;
        int divCnt = 0;
        for (int k = 0; k + 1 < rp.edgeIndices.size(); ++k) {
            const qint64 midN = rp.nodeIds[k + 1];
            if (nodeMap.value(midN).degree < 3) continue;
            ++swCnt;

            const QPointF inChord = chordDir(rp.nodeIds[k], midN);
            const QPointF outChord = chordDir(midN, rp.nodeIds[k + 2]);
            const double curCos = inChord.x() * outChord.x() + inChord.y() * outChord.y();

            const QPointF inTan = edgeOutDir(rp.edgeIndices[k], midN);
            bool hasStraighter = false;
            for (int oei : adj.value(midN)) {
                if (oei == rp.edgeIndices[k] || oei == rp.edgeIndices[k + 1]) continue;
                const QPointF ot = edgeOutDir(oei, midN);
                if (ot.x() * inTan.x() + ot.y() * inTan.y() < -0.5) {
                    const auto& oe = layout.edges[oei];
                    const qint64 onxt = (oe.n0 == midN) ? oe.n1 : oe.n0;
                    const QPointF oc = chordDir(midN, onxt);
                    if (inChord.x() * oc.x() + inChord.y() * oc.y() > curCos + 0.0008) {
                        hasStraighter = true;
                        break;
                    }
                }
            }
            if (!hasStraighter) {
                const QPointF outTan = edgeOutDir(rp.edgeIndices[k + 1], midN);
                for (int oei : adj.value(midN)) {
                    if (oei == rp.edgeIndices[k] || oei == rp.edgeIndices[k + 1]) continue;
                    const QPointF ot = edgeOutDir(oei, midN);
                    if (ot.x() * outTan.x() + ot.y() * outTan.y() < -0.5) {
                        const auto& oe = layout.edges[oei];
                        const qint64 oprev = (oe.n0 == midN) ? oe.n1 : oe.n0;
                        const QPointF oc = chordDir(oprev, midN);
                        if (oc.x() * outChord.x() + oc.y() * outChord.y() > curCos + 0.0008) {
                            hasStraighter = true;
                            break;
                        }
                    }
                }
            }
            if (hasStraighter) ++divCnt;
        }
        rp.switchCount = swCnt;
        rp.divergingSwitchCount = divCnt;
        rp.score = rp.zigzagM * 3.0 + static_cast<double>(rp.divergingSwitchCount) * 8.0 + rp.lengthM * 0.1;
    }

    std::sort(rawPaths.begin(), rawPaths.end(), [](const RawPath& a, const RawPath& b) {
        if (std::abs(a.score - b.score) > 1e-4) return a.score < b.score;
        if (a.divergingSwitchCount != b.divergingSwitchCount) return a.divergingSwitchCount < b.divergingSwitchCount;
        return a.lengthM < b.lengthM;
    });

    const double platformLen = std::max(20.0, tkInfo.eastU - tkInfo.westU);
    const double parkMargin = platformLen * 0.12;
    const double parkWestU = tkInfo.westU + parkMargin;
    const double parkEastU = tkInfo.eastU - parkMargin;

    const int takeCount = std::min<int>(maxCandidates, rawPaths.size());
    results.reserve(takeCount);

    for (int ri = 0; ri < takeCount; ++ri) {
        const auto& rp = rawPaths[ri];
        const double trackY = nodeUV.value(rp.startNode).y();
        ThroatRouteResult res;
        res.parkWestU = parkWestU;
        res.parkEastU = parkEastU;
        res.zigzagM = rp.zigzagM;
        res.lengthM = rp.lengthM;
        res.switchCount = rp.switchCount;
        res.divergingSwitchCount = rp.divergingSwitchCount;
        res.routeScore = rp.score;
        res.candidateRank = ri;
        res.east = rp.isEastThroat;

        for (qint64 nid : rp.nodeIds) {
            res.nodeIds.insert(nid);
            res.chordNodeUV.push_back(nodeUV.value(nid));
            res.elevations.append(nodeMap.value(nid).z);
        }

        if (rp.isEastThroat) {
            res.orderedScenePath.push_back(QPointF(parkWestU, trackY));
            res.orderedScenePath.push_back(QPointF(parkEastU, trackY));
            if (nodeUV.value(rp.startNode).x() > parkEastU + 1.0) {
                res.orderedScenePath.push_back(nodeUV.value(rp.startNode));
            }
        } else {
            res.orderedScenePath.push_back(QPointF(parkEastU, trackY));
            res.orderedScenePath.push_back(QPointF(parkWestU, trackY));
            if (nodeUV.value(rp.startNode).x() < parkWestU - 1.0) {
                res.orderedScenePath.push_back(nodeUV.value(rp.startNode));
            }
        }

        qint64 prevNode = rp.startNode;
        for (int k = 0; k < rp.edgeIndices.size(); ++k) {
            const int ei = rp.edgeIndices[k];
            const qint64 endN = rp.nodeIds[k + 1];
            const auto& e = layout.edges[ei];
            res.edgeIds.insert(e.id);

            const bool fwd = (e.n0 == prevNode);
            const QPointF p0 = nodeUV.value(e.n0);
            const QPointF p1 = nodeUV.value(e.n1);
            const QPointF t0 = vecToScene(e.t0x, e.t0y);
            const QPointF t1 = vecToScene(e.t1x, e.t1y);

            constexpr int kSteps = 10;
            for (int step = 1; step <= kSteps; ++step) {
                const double t = fwd ? (static_cast<double>(step) / kSteps)
                                     : (1.0 - static_cast<double>(step) / kSteps);
                res.orderedScenePath.push_back(StationLayout::evalHermite(p0, p1, t0, t1, t));
            }
            prevNode = endN;
        }

        if (isArrival) {
            std::reverse(res.orderedScenePath.begin(), res.orderedScenePath.end());
        }
        results.push_back(std::move(res));
    }

    return results;
}

ThroatRouteResult computeThroatRoute(const StationLayout& layout,
                                     const QVector<StationTrackInfo>& tracks,
                                     int trackIdx1Based,
                                     const QString& corridor,
                                     bool isArrival,
                                     int candidateRank,
                                     bool leftHandRunning,
                                     const QHash<QString, TrajectoryExitHint>* trajectoryHints,
                                     const QString& physicalSegmentId) {
    const int needCount = std::max(1, candidateRank + 1);
    const auto cands = computeCandidateThroatRoutes(
        layout, tracks, trackIdx1Based, corridor, isArrival, needCount, leftHandRunning, trajectoryHints,
        physicalSegmentId);
    if (cands.isEmpty()) return {};
    const int idx = std::clamp(candidateRank, 0, static_cast<int>(cands.size()) - 1);
    return cands[idx];
}

// Grade separation applies only to geometric crossings. Shared resources always conflict.
static bool crossingAtGrade(const ThroatRouteResult& a, int i, const ThroatRouteResult& b, int j) {
    const QLineF x(a.chordNodeUV[i], a.chordNodeUV[i+1]), y(b.chordNodeUV[j], b.chordNodeUV[j+1]);
    if (!segmentsProperlyIntersect(x.p1(), x.p2(), y.p1(), y.p2())) return false;
    QPointF p;
    if (x.intersects(y, &p) != QLineF::BoundedIntersection || a.elevations.size() != a.chordNodeUV.size() ||
        b.elevations.size() != b.chordNodeUV.size()) return true;
    auto height = [&](const ThroatRouteResult& r, int k, const QLineF& edge) {
        const double fraction = QLineF(edge.p1(), p).length() / edge.length();
        return r.elevations[k] + fraction * (r.elevations[k+1] - r.elevations[k]);
    };
    const double dz = height(a,i,x) - height(b,j,y);
    return !std::isfinite(dz) || std::abs(dz) <= 5.0;
}

bool throatRoutesPhysicallyConflict(const ThroatRouteResult& a, const ThroatRouteResult& b) {
    if (a.nodeIds.isEmpty() || b.nodeIds.isEmpty()) return false;
    for (qint64 nid : a.nodeIds) {
        if (b.nodeIds.contains(nid)) return true;
    }
    for (qint64 eid : a.edgeIds) {
        if (b.edgeIds.contains(eid)) return true;
    }
    for (int i = 0; i + 1 < a.chordNodeUV.size(); ++i) {
        for (int j = 0; j + 1 < b.chordNodeUV.size(); ++j) {
            if (crossingAtGrade(a, i, b, j)) {
                return true;
            }
        }
    }
    return false;
}

bool solveNanjingPlatforms(const StationLayout& layout,
                           const QVector<StationTrackInfo>& tracks,
                           QVector<TimetableTrainVisit>* visits,
                           int headwaySec,
                           int throatOccSec,
                           int throatMarginSec,
                           PlatformSolveStats* outStats,
                           QString* errorMessage) {
    if (outStats) *outStats = PlatformSolveStats{};
    if (!visits || visits->isEmpty()) return false;
    if (layout.nodes.isEmpty() || tracks.size() < 14) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("缺少有效的「南京」站场扫描拓扑数据（至少需要 14 条站内股道），无法执行基于真实咽喉进路的排站台求解。");
        }
        return false;
    }

    constexpr int kTrackMin = 7;
    auto samePhysicalTrack = [&](int a,int b) {
        if (a==b) return true;
        const int ia=a+kTrackMin-1, ib=b+kTrackMin-1;
        return ia>=0 && ib>=0 && ia<tracks.size() && ib<tracks.size()
            && tracks[ia].edgeIds.intersects(tracks[ib].edgeIds);
    };
    constexpr int kTrackMax = 14;
    constexpr int kTrackCount = kTrackMax - kTrackMin + 1;  // 8 tracks (7..14)
    constexpr int kMaxCand = 6;

    // 1. Precompute ranked physical candidate routes for all (corridorIdx 0=宝华/1=濮塘, isArr 0/1, trackOffset 0..7)
    auto corrToIdx = [](const QString& c) -> int {
        return (c == QStringLiteral("濮塘")) ? 1 : 0;
    };
    const QString kCorrNames[2] = {QStringLiteral("宝华"), QStringLiteral("濮塘")};

    QVector<ThroatRouteResult> routeTable[2][2][kTrackCount];
    for (int ci = 0; ci < 2; ++ci) {
        for (int arr = 0; arr < 2; ++arr) {
            for (int t = 0; t < kTrackCount; ++t) {
                routeTable[ci][arr][t] = computeCandidateThroatRoutes(
                    layout, tracks, kTrackMin + t, kCorrNames[ci], arr == 1, kMaxCand);
            }
        }
    }

    // Verify every visit has at least one reachable track
    const int n = visits->size();
    for (int i = 0; i < n; ++i) {
        const int ci = corrToIdx((*visits)[i].corridor);
        bool anyTrack = false;
        for (int t = 0; t < kTrackCount; ++t) {
            if (!routeTable[ci][0][t].isEmpty() && !routeTable[ci][1][t].isEmpty()) {
                anyTrack = true;
                break;
            }
        }
        if (!anyTrack) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("车次 %1（方向：%2）在南京东咽喉找不到任何可达站台进路，请检查站场扫描出口数据。")
                                    .arg((*visits)[i].trainName, (*visits)[i].corridor);
            }
            return false;
        }
    }

    // Precompute exact physical conflict matrix between all route candidates
    // Key id = ((ci * 2 + arr) * kTrackCount + t) * kMaxCand + rank  (size = 2*2*8*6 = 192)
    constexpr int kTotalSlots = 2 * 2 * kTrackCount * kMaxCand;
    auto slotOf = [](int ci, int arr, int t, int rank) -> int {
        return ((ci * 2 + arr) * kTrackCount + t) * kMaxCand + rank;
    };
    QVector<bool> conflictMat(kTotalSlots * kTotalSlots, false);
    for (int ci1 = 0; ci1 < 2; ++ci1) {
        for (int arr1 = 0; arr1 < 2; ++arr1) {
            for (int t1 = 0; t1 < kTrackCount; ++t1) {
                const auto& list1 = routeTable[ci1][arr1][t1];
                for (int r1 = 0; r1 < list1.size(); ++r1) {
                    const int s1 = slotOf(ci1, arr1, t1, r1);
                    for (int ci2 = 0; ci2 < 2; ++ci2) {
                        for (int arr2 = 0; arr2 < 2; ++arr2) {
                            for (int t2 = 0; t2 < kTrackCount; ++t2) {
                                const auto& list2 = routeTable[ci2][arr2][t2];
                                for (int r2 = 0; r2 < list2.size(); ++r2) {
                                    const int s2 = slotOf(ci2, arr2, t2, r2);
                                    if (s2 < s1) continue;
                                    const bool c = throatRoutesPhysicallyConflict(list1[r1], list2[r2]);
                                    conflictMat[s1 * kTotalSlots + s2] = c;
                                    conflictMat[s2 * kTotalSlots + s1] = c;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    auto routesConflict = [&](int ci1, int arr1, int t1, int r1,
                              int ci2, int arr2, int t2, int r2) -> bool {
        if (r1 >= routeTable[ci1][arr1][t1].size() || r2 >= routeTable[ci2][arr2][t2].size()) return true;
        return conflictMat[slotOf(ci1, arr1, t1, r1) * kTotalSlots + slotOf(ci2, arr2, t2, r2)];
    };

    // 2. Build physical interval overlap constraints using [arr - D, arr + M] and [dep - M, dep + D]
    const double D = static_cast<double>(std::max(10, throatOccSec));
    const double M = static_cast<double>(std::max(0, throatMarginSec));
    const int effectiveMarginSec = std::max(0, throatMarginSec);
    const int effectiveCycleSec = std::max(10, throatOccSec) + effectiveMarginSec;
    QVector<QVector<bool>> sameTrackForb(n, QVector<bool>(n, false));
    struct OverlapLink {
        int myArr = 0;     // 1 = arrival, 0 = departure
        int otherIdx = -1;
        int otherArr = 0;
    };
    QVector<QVector<OverlapLink>> solvableLinks(n);
    QVector<QPair<int, int>> visitCorrs(n);
    for (int i = 0; i < n; ++i) {
        visitCorrs[i] = {corrToIdx((*visits)[i].corridor), i};
    }

    int timetableExitConflicts = 0;
    QStringList timetableExitNotes;

    for (int i = 0; i < n; ++i) {
        const auto& vi = (*visits)[i];
        const int ci = corrToIdx(vi.corridor);
        const double sArrI = static_cast<double>(vi.arrSec) - D;
        const double eArrI = static_cast<double>(vi.arrSec) + M;
        const double sDepI = static_cast<double>(vi.depSec) - M;
        const double eDepI = static_cast<double>(vi.depSec) + D;

        for (int j = i + 1; j < n; ++j) {
            const auto& vj = (*visits)[j];
            const int cj = corrToIdx(vj.corridor);

            if (cyclicPlatformOverlap(vi.arrSec, vi.durSec, vj.arrSec, vj.durSec, headwaySec)) {
                sameTrackForb[i][j] = true;
                sameTrackForb[j][i] = true;
            }

            const double sArrJ = static_cast<double>(vj.arrSec) - D;
            const double eArrJ = static_cast<double>(vj.arrSec) + M;
            const double sDepJ = static_cast<double>(vj.depSec) - M;
            const double eDepJ = static_cast<double>(vj.depSec) + D;

            const double startsI[2] = {sDepI, sArrI};
            const double endsI[2] = {eDepI, eArrI};
            const double startsJ[2] = {sDepJ, sArrJ};
            const double endsJ[2] = {eDepJ, eArrJ};

            for (int ai = 0; ai < 2; ++ai) {
                for (int aj = 0; aj < 2; ++aj) {
                    if (!cyclicIntervalsOverlapStrict(startsI[ai], endsI[ai], startsJ[aj], endsJ[aj])) {
                        continue;
                    }
                    if (ci == cj && ai == aj) {
                        // Same corridor & same direction share the single mainline outside the station:
                        // inherent timetable conflict regardless of track assignment.
                        ++timetableExitConflicts;
                        const int tI = (ai == 1) ? vi.arrSec : vi.depSec;
                        const int tJ = (aj == 1) ? vj.arrSec : vj.depSec;
                        const QString marginSuffix =
                            (effectiveMarginSec > 0)
                                ? tpft::i18n::tr("（含%1s冗余）", " (including a %1 s margin)").arg(effectiveMarginSec)
                                : QString();
                        timetableExitNotes.push_back(
                            tpft::i18n::tr("时刻表同口冲突：%1 %2(%3) 与 %4 %5(%6) 间隔不足 %7s%8",
                                           "Timetable conflict at the same exit: %1 %2 (%3) and %4 %5 (%6) are less than %7 s apart%8")
                                .arg(vi.trainName, ai == 1 ? tpft::i18n::tr("进站", "arrival") : tpft::i18n::tr("出站", "departure"),
                                     formatCyclicSec(tI),
                                     vj.trainName, aj == 1 ? tpft::i18n::tr("进站", "arrival") : tpft::i18n::tr("出站", "departure"),
                                     formatCyclicSec(tJ))
                                .arg(effectiveCycleSec)
                                .arg(marginSuffix));
                    } else {
                        solvableLinks[i].push_back({ai, j, aj});
                        solvableLinks[j].push_back({aj, i, ai});
                    }
                }
            }
        }
    }

    auto visitRouteCost = [&](int vi, int t, int arrRank, int depRank) -> double {
        const int ci = corrToIdx((*visits)[vi].corridor);
        const auto& ra = routeTable[ci][1][t][arrRank];
        const auto& rd = routeTable[ci][0][t][depRank];
        double cost = static_cast<double>(ra.divergingSwitchCount + rd.divergingSwitchCount) * 10.0 +
                      (ra.zigzagM + rd.zigzagM) * 2.0 +
                      (ra.lengthM + rd.lengthM) * 0.02;
        if (arrRank > 0) cost += 45.0 + static_cast<double>(arrRank) * 12.0;
        if (depRank > 0) cost += 45.0 + static_cast<double>(depRank) * 12.0;
        return cost;
    };

    // Precompute visit-track straightness costs & sorted track order ONCE (zero allocation inside backtracking!)
    QVector<QVector<double>> rank0CostVec(n, QVector<double>(kTrackCount, 1e9));
    QVector<QVector<int>> baseTrackOrder(n);
    QVector<double> minVisitCost(n, 0.0);
    for (int i = 0; i < n; ++i) {
        const int ci = corrToIdx((*visits)[i].corridor);
        double mCost = 1e18;
        for (int t = 0; t < kTrackCount; ++t) {
            if (routeTable[ci][0][t].isEmpty() || routeTable[ci][1][t].isEmpty()) continue;
            const double c = visitRouteCost(i, t, 0, 0);
            rank0CostVec[i][t] = c;
            mCost = std::min(mCost, c);
            baseTrackOrder[i].push_back(t);
        }
        minVisitCost[i] = (mCost < 1e17) ? mCost : 0.0;
        std::sort(baseTrackOrder[i].begin(), baseTrackOrder[i].end(), [&](int a, int b) {
            if (std::abs(rank0CostVec[i][a] - rank0CostVec[i][b]) > 1e-4) {
                return rank0CostVec[i][a] < rank0CostVec[i][b];
            }
            return a < b;
        });
    }

    // Compute static priority score (most constrained visits break MRV ties first)
    QVector<double> staticPriority(n, 0.0);
    double totalMinVisitCost = 0.0;
    for (int i = 0; i < n; ++i) {
        int forbCnt = 0;
        for (int k = 0; k < n; ++k) {
            if (sameTrackForb[i][k]) ++forbCnt;
        }
        staticPriority[i] = solvableLinks[i].size() * 6.0 + forbCnt * 2.0 + (*visits)[i].durSec / 300.0;
        totalMinVisitCost += minVisitCost[i];
    }

    // Order most constrained visits first for Tier-3 fallback greedy pass
    QVector<int> order(n);
    for (int i = 0; i < n; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return staticPriority[a] > staticPriority[b];
    });

    QVector<int> bestTrack(n, -1);
    QVector<int> bestArrRank(n, 0);
    QVector<int> bestDepRank(n, 0);
    bool solvedZeroConflict = false;

    auto runExactSearch = [&](bool allowDetours, int maxTracks, int budget, bool stopAtFirst,
                              QVector<int>* outT, QVector<int>* outAr, QVector<int>* outDr) -> bool {
        QVector<int> assignT(n, -1);
        QVector<int> assignArrR(n, 0);
        QVector<int> assignDepR(n, 0);
        double bestCost = 1e18;
        int stepBudget = budget;
        bool foundAny = false;

        auto findFeasibleRanks = [&](int u, int t, int* outArBest, int* outDrBest) -> bool {
            for (int o = 0; o < n; ++o) {
                if (samePhysicalTrack(assignT[o],t) && sameTrackForb[u][o]) return false;
            }
            const int ci = corrToIdx((*visits)[u].corridor);
            const int maxArrR = allowDetours ? static_cast<int>(routeTable[ci][1][t].size()) : 1;
            const int maxDepR = allowDetours ? static_cast<int>(routeTable[ci][0][t].size()) : 1;
            if (maxArrR <= 0 || maxDepR <= 0) return false;

            int chosenArrR = -1;
            for (int ar = 0; ar < maxArrR; ++ar) {
                bool ok = true;
                for (const auto& lnk : solvableLinks[u]) {
                    if (lnk.myArr != 1) continue;
                    const int ot = assignT[lnk.otherIdx];
                    if (ot < 0) continue;
                    const int oci = corrToIdx((*visits)[lnk.otherIdx].corridor);
                    const int orank = (lnk.otherArr == 1) ? assignArrR[lnk.otherIdx] : assignDepR[lnk.otherIdx];
                    if (routesConflict(ci, 1, t, ar, oci, lnk.otherArr, ot, orank)) {
                        ok = false;
                        break;
                    }
                }
                if (ok) {
                    chosenArrR = ar;
                    break;
                }
            }
            if (chosenArrR < 0) return false;

            int chosenDepR = -1;
            for (int dr = 0; dr < maxDepR; ++dr) {
                bool ok = true;
                for (const auto& lnk : solvableLinks[u]) {
                    if (lnk.myArr != 0) continue;
                    const int ot = assignT[lnk.otherIdx];
                    if (ot < 0) continue;
                    const int oci = corrToIdx((*visits)[lnk.otherIdx].corridor);
                    const int orank = (lnk.otherArr == 1) ? assignArrR[lnk.otherIdx] : assignDepR[lnk.otherIdx];
                    if (routesConflict(ci, 0, t, dr, oci, lnk.otherArr, ot, orank)) {
                        ok = false;
                        break;
                    }
                }
                if (ok) {
                    chosenDepR = dr;
                    break;
                }
            }
            if (chosenDepR < 0) return false;

            if (outArBest) *outArBest = chosenArrR;
            if (outDrBest) *outDrBest = chosenDepR;
            return true;
        };

        std::function<void(int, double, int, double)> bt =
            [&](int assignedCnt, double curCost, int usedMask, double remMinCost) {
                if (--stepBudget <= 0) return;
                if (stopAtFirst && foundAny) return;
                if (curCost + remMinCost >= bestCost) return;
                if (assignedCnt == n) {
                    bestCost = curCost;
                    *outT = assignT;
                    *outAr = assignArrR;
                    *outDr = assignDepR;
                    foundAny = true;
                    return;
                }

                const int usedCnt = popcountMask(usedMask);
                const bool canOpenNew = (usedCnt < maxTracks);

                // Forward-checking + MRV: pick unassigned visit with fewest feasible tracks; prune if any has 0
                int bestVar = -1;
                int bestAvail = 999;
                int bestTracksBuf[kTrackCount];
                int bestArBuf[kTrackCount];
                int bestDrBuf[kTrackCount];
                int bestCandCount = 0;

                int tmpTracks[kTrackCount];
                int tmpAr[kTrackCount];
                int tmpDr[kTrackCount];

                for (int u = 0; u < n; ++u) {
                    if (assignT[u] >= 0) continue;
                    int cnt = 0;
                    for (int t : baseTrackOrder[u]) {
                        const bool isUsed = ((usedMask & (1 << t)) != 0);
                        if (!isUsed && !canOpenNew) continue;
                        int ar = 0, dr = 0;
                        if (findFeasibleRanks(u, t, &ar, &dr)) {
                            tmpTracks[cnt] = t;
                            tmpAr[cnt] = ar;
                            tmpDr[cnt] = dr;
                            ++cnt;
                        }
                    }
                    if (cnt == 0) return;  // Immediate forward-checking dead-end prune!
                    if (cnt < bestAvail ||
                        (cnt == bestAvail && (bestVar < 0 || staticPriority[u] > staticPriority[bestVar]))) {
                        bestAvail = cnt;
                        bestVar = u;
                        bestCandCount = cnt;
                        for (int c = 0; c < cnt; ++c) {
                            bestTracksBuf[c] = tmpTracks[c];
                            bestArBuf[c] = tmpAr[c];
                            bestDrBuf[c] = tmpDr[c];
                        }
                    }
                }
                if (bestVar < 0) return;

                const int idx = bestVar;
                const double nextRemMin = remMinCost - minVisitCost[idx];

                // Pass 0: already-used tracks (compactness first); Pass 1: new tracks if under maxTracks
                for (int pass = 0; pass < 2; ++pass) {
                    if (pass == 1 && !canOpenNew) break;
                    for (int c = 0; c < bestCandCount; ++c) {
                        const int t = bestTracksBuf[c];
                        const bool isUsed = ((usedMask & (1 << t)) != 0);
                        if ((pass == 0 && !isUsed) || (pass == 1 && isUsed)) continue;

                        const int chosenArrR = bestArBuf[c];
                        const int chosenDepR = bestDrBuf[c];
                        const double addCost = (chosenArrR == 0 && chosenDepR == 0)
                                                   ? rank0CostVec[idx][t]
                                                   : visitRouteCost(idx, t, chosenArrR, chosenDepR);
                        assignT[idx] = t;
                        assignArrR[idx] = chosenArrR;
                        assignDepR[idx] = chosenDepR;
                        bt(assignedCnt + 1, curCost + addCost, usedMask | (1 << t), nextRemMin);
                        assignT[idx] = -1;
                        if (stepBudget <= 0 || (stopAtFirst && foundAny)) return;
                    }
                }
            };

        bt(0, 0.0, 0, totalMinVisitCost);
        return foundAny;
    };

    // 3. Tier 1 (Rank-0 straightest routes ONLY) then Tier 2 (allow fallback detour routes Rank 1..K).
    //    Check maxTracks = kTrackCount first as a fast feasibility gate so infeasible cases exit immediately!
    for (int tier = 0; tier < 2 && !solvedZeroConflict; ++tier) {
        const bool allowDetours = (tier == 1);
        QVector<int> probeT, probeAr, probeDr;
        if (!runExactSearch(allowDetours, kTrackCount, 60000, true, &probeT, &probeAr, &probeDr)) {
            continue;
        }
        // Feasible with <= kTrackCount tracks! Now find the most compact track count and optimize straightness.
        int bestCap = 0;
        {
            QSet<int> s(probeT.begin(), probeT.end());
            bestCap = s.size();
        }
        bestTrack = probeT;
        bestArrRank = probeAr;
        bestDepRank = probeDr;
        solvedZeroConflict = true;

        for (int maxTracks = 5; maxTracks <= bestCap; ++maxTracks) {
            QVector<int> candT, candAr, candDr;
            if (runExactSearch(allowDetours, maxTracks, 80000, false, &candT, &candAr, &candDr)) {
                bestTrack = candT;
                bestArrRank = candAr;
                bestDepRank = candDr;
                break;
            }
        }
    }

    // 4. Tier 3 (Over-saturated timetable soft fallback: minimize total physical conflicts, then straightness & compactness)
    if (!solvedZeroConflict) {
        bestTrack.fill(-1);
        bestArrRank.fill(0);
        bestDepRank.fill(0);

        auto evalCandidate = [&](int idx, int t, int* outBestAr, int* outBestDr) -> double {
            const int ci = corrToIdx((*visits)[idx].corridor);
            double pen = 0.0;
            for (int o = 0; o < n; ++o) {
                if (o != idx && samePhysicalTrack(bestTrack[o],t) && sameTrackForb[idx][o]) {
                    pen += 100000.0;
                }
            }
            // Pick best arrival route rank & best departure route rank independently
            int bestAr = 0;
            double bestArPen = 1e18;
            for (int ar = 0; ar < routeTable[ci][1][t].size(); ++ar) {
                double p = (ar > 0 ? 45.0 + ar * 12.0 : 0.0) +
                           routeTable[ci][1][t][ar].divergingSwitchCount * 10.0 +
                           routeTable[ci][1][t][ar].zigzagM * 2.0;
                for (const auto& lnk : solvableLinks[idx]) {
                    if (lnk.myArr != 1 || bestTrack[lnk.otherIdx] < 0) continue;
                    const int oci = corrToIdx((*visits)[lnk.otherIdx].corridor);
                    const int orank = (lnk.otherArr == 1) ? bestArrRank[lnk.otherIdx] : bestDepRank[lnk.otherIdx];
                    if (routesConflict(ci, 1, t, ar, oci, lnk.otherArr, bestTrack[lnk.otherIdx], orank)) {
                        p += 2000.0;
                    }
                }
                if (p < bestArPen) {
                    bestArPen = p;
                    bestAr = ar;
                }
            }
            int bestDr = 0;
            double bestDrPen = 1e18;
            for (int dr = 0; dr < routeTable[ci][0][t].size(); ++dr) {
                double p = (dr > 0 ? 45.0 + dr * 12.0 : 0.0) +
                           routeTable[ci][0][t][dr].divergingSwitchCount * 10.0 +
                           routeTable[ci][0][t][dr].zigzagM * 2.0;
                for (const auto& lnk : solvableLinks[idx]) {
                    if (lnk.myArr != 0 || bestTrack[lnk.otherIdx] < 0) continue;
                    const int oci = corrToIdx((*visits)[lnk.otherIdx].corridor);
                    const int orank = (lnk.otherArr == 1) ? bestArrRank[lnk.otherIdx] : bestDepRank[lnk.otherIdx];
                    if (routesConflict(ci, 0, t, dr, oci, lnk.otherArr, bestTrack[lnk.otherIdx], orank)) {
                        p += 2000.0;
                    }
                }
                if (p < bestDrPen) {
                    bestDrPen = p;
                    bestDr = dr;
                }
            }
            if (outBestAr) *outBestAr = bestAr;
            if (outBestDr) *outBestDr = bestDr;
            return pen + bestArPen + bestDrPen;
        };

        for (int k = 0; k < n; ++k) {
            const int idx = order[k];
            const int ci = corrToIdx((*visits)[idx].corridor);
            int chosenT = 0, chosenAr = 0, chosenDr = 0;
            double minPen = 1e18;
            for (int t = 0; t < kTrackCount; ++t) {
                if (routeTable[ci][0][t].isEmpty() || routeTable[ci][1][t].isEmpty()) continue;
                int ar = 0, dr = 0;
                const double p = evalCandidate(idx, t, &ar, &dr);
                if (p < minPen) {
                    minPen = p;
                    chosenT = t;
                    chosenAr = ar;
                    chosenDr = dr;
                }
            }
            bestTrack[idx] = chosenT;
            bestArrRank[idx] = chosenAr;
            bestDepRank[idx] = chosenDr;
        }
        // Local refinement passes
        for (int pass = 0; pass < 3; ++pass) {
            bool improved = false;
            for (int idx = 0; idx < n; ++idx) {
                const int ci = corrToIdx((*visits)[idx].corridor);
                const int oldT = bestTrack[idx];
                const int oldAr = bestArrRank[idx];
                const int oldDr = bestDepRank[idx];
                int curAr = oldAr, curDr = oldDr;
                double curPen = evalCandidate(idx, oldT, &curAr, &curDr);
                int bestT = oldT;
                for (int t = 0; t < kTrackCount; ++t) {
                    if (routeTable[ci][0][t].isEmpty() || routeTable[ci][1][t].isEmpty()) continue;
                    int ar = 0, dr = 0;
                    const double p = evalCandidate(idx, t, &ar, &dr);
                    if (p + 1e-4 < curPen) {
                        curPen = p;
                        bestT = t;
                        curAr = ar;
                        curDr = dr;
                        improved = true;
                    }
                }
                bestTrack[idx] = bestT;
                bestArrRank[idx] = curAr;
                bestDepRank[idx] = curDr;
            }
            if (!improved) break;
        }
    }

    // 5. Write solution back to visits and compute exact physical stats
    QSet<int> usedTracksSet;
    int totalDivSw = 0;
    int detourCount = 0;
    for (int i = 0; i < n; ++i) {
        const int t = std::clamp(bestTrack[i], 0, kTrackCount - 1);
        const int ci = corrToIdx((*visits)[i].corridor);
        const int ar = std::clamp(bestArrRank[i], 0, std::max<int>(0, static_cast<int>(routeTable[ci][1][t].size()) - 1));
        const int dr = std::clamp(bestDepRank[i], 0, std::max<int>(0, static_cast<int>(routeTable[ci][0][t].size()) - 1));
        (*visits)[i].assignedTrack = kTrackMin + t;
        (*visits)[i].arrRouteRank = ar;
        (*visits)[i].depRouteRank = dr;
        usedTracksSet.insert(kTrackMin + t);
        if (!routeTable[ci][1][t].isEmpty()) totalDivSw += routeTable[ci][1][t][ar].divergingSwitchCount;
        if (!routeTable[ci][0][t].isEmpty()) totalDivSw += routeTable[ci][0][t][dr].divergingSwitchCount;
        if (ar > 0) ++detourCount;
        if (dr > 0) ++detourCount;
    }

    int throatConflicts = 0;
    QStringList conflictNotes;
    for (int i = 0; i < n; ++i) {
        const int ci = corrToIdx((*visits)[i].corridor);
        const int ti = (*visits)[i].assignedTrack - kTrackMin;
        for (const auto& lnk : solvableLinks[i]) {
            if (lnk.otherIdx <= i) continue;
            const int j = lnk.otherIdx;
            const int cj = corrToIdx((*visits)[j].corridor);
            const int tj = (*visits)[j].assignedTrack - kTrackMin;
            const int ri = (lnk.myArr == 1) ? (*visits)[i].arrRouteRank : (*visits)[i].depRouteRank;
            const int rj = (lnk.otherArr == 1) ? (*visits)[j].arrRouteRank : (*visits)[j].depRouteRank;
            if (routesConflict(ci, lnk.myArr, ti, ri, cj, lnk.otherArr, tj, rj)) {
                ++throatConflicts;
                const int tI = (lnk.myArr == 1) ? (*visits)[i].arrSec : (*visits)[i].depSec;
                const int tJ = (lnk.otherArr == 1) ? (*visits)[j].arrSec : (*visits)[j].depSec;
                conflictNotes.push_back(
                    tpft::i18n::tr("咽喉进路冲突：%1 %2(%3道,%4) 与 %5 %6(%7道,%8)",
                                   "Station throat route conflict: %1 %2 (track %3, %4) and %5 %6 (track %7, %8)")
                        .arg((*visits)[i].trainName,
                             lnk.myArr == 1 ? tpft::i18n::tr("进", "arr.") : tpft::i18n::tr("出", "dep."))
                        .arg((*visits)[i].assignedTrack)
                        .arg(formatCyclicSec(tI),
                             (*visits)[j].trainName,
                             lnk.otherArr == 1 ? tpft::i18n::tr("进", "arr.") : tpft::i18n::tr("出", "dep."))
                        .arg((*visits)[j].assignedTrack)
                        .arg(formatCyclicSec(tJ)));
            }
        }
    }
    conflictNotes.append(timetableExitNotes);

    if (outStats) {
        outStats->usedTrackCount = usedTracksSet.size();
        outStats->throatConflictCount = throatConflicts;
        outStats->timetableExitConflictCount = timetableExitConflicts;
        outStats->totalDivergingSwitches = totalDivSw;
        outStats->detourRouteCount = detourCount;
        outStats->conflictDetails = conflictNotes;
    }
    return true;
}

QVector<TimelineStepEvent> buildChronologicalEvents(const StationLayout& layout,
                                                    const QVector<StationTrackInfo>& tracks,
                                                    const QVector<TimetableTrainVisit>& visits,
                                                    int throatOccSec,
                                                    int throatMarginSec,
                                                    bool leftHandRunning,
                                                    const QHash<QString, TrajectoryExitHint>* trajectoryHints,
                                                    int passDepOccSec) {
    QVector<TimelineStepEvent> events;
    events.reserve(visits.size() * 2);

    const double D = static_cast<double>(std::max(10, throatOccSec));
    const double DpassDep = (passDepOccSec > 0) ? std::min(D, static_cast<double>(passDepOccSec)) : D;
    const double M = static_cast<double>(std::max(0, throatMarginSec));

    for (int i = 0; i < visits.size(); ++i) {
        const auto& v = visits[i];

        // Arrival ALWAYS occupies full [arrSec - D, arrSec + M] (even for pass-through trains,
        // so high-speed non-stop trains never hit a yellow/red signal and decelerate on approach).
        TimelineStepEvent arrEv;
        arrEv.timeSec = v.arrSec;
        arrEv.halfBeforeSec = v.isPassThrough ? std::max(D, double(v.protectedArrivalSec)) : D;
        arrEv.halfAfterSec = M;
        arrEv.isArrival = true;
        arrEv.visitIndex = i;
        arrEv.trainName = v.trainName;
        arrEv.trackIdx = v.assignedTrack;
        arrEv.corridor = v.effectiveArrCorridor();
        arrEv.physicalSegmentId = v.arrPhysicalSegmentId;
        arrEv.routeRank = v.arrRouteRank;
        arrEv.isDetour = v.arrIsDetour;
        events.push_back(arrEv);

        // Departure occupies [depSec - M, depSec + D] for stopping trains, or [depSec - M, depSec + DpassDep]
        // for high-speed pass-through trains clearing the exit throat at full speed.
        TimelineStepEvent depEv;
        depEv.timeSec = v.depSec;
        depEv.halfBeforeSec = M;
        depEv.halfAfterSec = v.isPassThrough ? DpassDep : D;
        depEv.isArrival = false;
        depEv.visitIndex = i;
        depEv.trainName = v.trainName;
        depEv.trackIdx = v.assignedTrack;
        depEv.corridor = v.effectiveDepCorridor();
        depEv.physicalSegmentId = v.depPhysicalSegmentId;
        depEv.routeRank = v.depRouteRank;
        depEv.isDetour = v.depIsDetour;
        events.push_back(depEv);
    }

    std::sort(events.begin(), events.end(),
              [](const TimelineStepEvent& a, const TimelineStepEvent& b) {
                  if (a.timeSec != b.timeSec) return a.timeSec < b.timeSec;
                  return (!a.isArrival && b.isArrival);
              });

    // Compute actual physical route for each event so conflict tags reflect real track/switch overlap
    QVector<ThroatRouteResult> eventRoutes(events.size());
    if (!layout.nodes.isEmpty() && !tracks.isEmpty()) {
        QHash<QString, ThroatRouteResult> cache;
        for (int i = 0; i < events.size(); ++i) {
            const auto& ev = events[i];
            const QString key = QStringLiteral("%1|%2|%3|%4|%5")
                                    .arg(ev.trackIdx)
                                    .arg(ev.corridor)
                                    .arg(ev.isArrival ? 1 : 0)
                                    .arg(ev.routeRank)
                                    .arg(ev.physicalSegmentId);
            auto it = cache.constFind(key);
            if (it == cache.constEnd()) {
                it = cache.insert(key, computeThroatRoute(layout, tracks, ev.trackIdx, ev.corridor,
                                                          ev.isArrival, ev.routeRank, leftHandRunning, trajectoryHints,
                                                          ev.physicalSegmentId));
            }
            eventRoutes[i] = it.value();
        }
    }

    for (int i = 0; i < events.size(); ++i) {
        auto& ev = events[i];
        QVector<QPair<double, int>> overlapWithStartDelta;
        QStringList notes;

        const double startI = static_cast<double>(ev.timeSec) - ev.halfBeforeSec;
        for (int j = 0; j < events.size(); ++j) {
            if (i == j || events[j].visitIndex == ev.visitIndex) continue;
            if (!eventsMotionOverlapStrict(ev, events[j])) continue;

            const double dt = static_cast<double>(signedCyclicDelta(ev.timeSec, events[j].timeSec));
            const double startJ = static_cast<double>(ev.timeSec) + dt - events[j].halfBeforeSec;
            overlapWithStartDelta.push_back({startJ - startI, j});

            const bool sameCorridorSameDir =
                (events[j].corridor == ev.corridor && events[j].physicalSegmentId == ev.physicalSegmentId &&
                 events[j].isArrival == ev.isArrival);
            const bool physConflict =
                throatRoutesPhysicallyConflict(eventRoutes[i], eventRoutes[j]);

            if (sameCorridorSameDir) {
                ev.hasTimetableExitConflict = true;
                ev.pairedEventIndices.push_back(j);
                notes.push_back(tpft::i18n::tr("%1 %2(%3道)同口冲突!", "%1 %2 (track %3): same-exit conflict!")
                                    .arg(events[j].trainName,
                                         events[j].isArrival ? tpft::i18n::tr("进", "arr.") : tpft::i18n::tr("出", "dep."))
                                    .arg(events[j].trackIdx));
            } else if (physConflict) {
                ev.hasCrossingConflict = true;
                ev.pairedEventIndices.push_back(j);
                notes.push_back(tpft::i18n::tr("%1 %2(%3道)进路冲突!", "%1 %2 (track %3): route conflict!")
                                    .arg(events[j].trainName,
                                         events[j].isArrival ? tpft::i18n::tr("进", "arr.") : tpft::i18n::tr("出", "dep."))
                                    .arg(events[j].trackIdx));
            } else {
                notes.push_back(tpft::i18n::tr("%1 %2(%3道)平行✓", "%1 %2 (track %3): parallel route ✓")
                                    .arg(events[j].trainName,
                                         events[j].isArrival ? tpft::i18n::tr("进", "arr.") : tpft::i18n::tr("出", "dep."))
                                    .arg(events[j].trackIdx));
            }
        }

        std::sort(overlapWithStartDelta.begin(), overlapWithStartDelta.end(),
                  [](const auto& a, const auto& b) {
                      if (std::abs(a.first - b.first) > 1e-6) return a.first < b.first;
                      return a.second < b.second;
                  });
        for (const auto& pair : overlapWithStartDelta) {
            ev.overlappingEventIndices.push_back(pair.second);
        }
        ev.throatStatus = notes.isEmpty() ? tpft::i18n::tr("咽喉空闲", "Station throat clear") : notes.join(QStringLiteral(" | "));
    }
    return events;
}

QVector<EventCluster> buildEventClusters(const QVector<TimelineStepEvent>& events) {
    QVector<EventCluster> clusters;
    const int n = events.size();
    if (n == 0) return clusters;

    // 1. Connected components over circular interval overlap/touch
    QVector<bool> vis(n, false);
    for (int i = 0; i < n; ++i) {
        if (vis[i]) continue;
        QVector<int> comp;
        QQueue<int> q;
        vis[i] = true;
        q.enqueue(i);
        while (!q.isEmpty()) {
            const int u = q.dequeue();
            comp.push_back(u);
            for (int v = 0; v < n; ++v) {
                if (!vis[v] && eventsMotionTouchOrOverlap(events[u], events[v])) {
                    vis[v] = true;
                    q.enqueue(v);
                }
            }
        }

        // 2. Sort component members by their physical motion start time in [0, 3600)
        auto modStart = [&](int idx) -> double {
            double s = std::fmod(static_cast<double>(events[idx].timeSec) - events[idx].halfBeforeSec, 3600.0);
            if (s < 0.0) s += 3600.0;
            return s;
        };
        std::sort(comp.begin(), comp.end(), [&](int a, int b) {
            const double sa = modStart(a);
            const double sb = modStart(b);
            if (std::abs(sa - sb) > 1e-6) return sa < sb;
            return a < b;
        });

        // 3. Cut open at largest circular gap between motion start times inside this component
        int startPos = 0;
        if (comp.size() > 1) {
            double maxGap = -1.0;
            int cutAfter = comp.size() - 1;
            for (int k = 0; k < comp.size(); ++k) {
                const double sCur = modStart(comp[k]);
                const double sNxt = modStart(comp[(k + 1) % comp.size()]);
                double gap = sNxt - sCur;
                if (gap < 0.0) gap += 3600.0;
                if (gap > maxGap) {
                    maxGap = gap;
                    cutAfter = k;
                }
            }
            startPos = (cutAfter + 1) % comp.size();
        }

        EventCluster cl;
        double prevStart = modStart(comp[startPos]);
        double minStart = 1e18;
        double maxEnd = -1e18;

        for (int k = 0; k < comp.size(); ++k) {
            const int evIdx = comp[(startPos + k) % comp.size()];
            const auto& ev = events[evIdx];
            double uStart = modStart(evIdx);
            if (k > 0) {
                while (uStart < prevStart - 1e-6) uStart += 3600.0;
            }
            prevStart = uStart;

            ScheduledMotionItem item;
            item.eventIndex = evIdx;
            item.startSec = uStart;
            item.nominalSec = uStart + ev.halfBeforeSec;
            item.endSec = item.nominalSec + ev.halfAfterSec;
            minStart = std::min(minStart, item.startSec);
            maxEnd = std::max(maxEnd, item.endSec);
            if (ev.hasCrossingConflict || ev.hasTimetableExitConflict) cl.hasCrossingConflict = true;
            cl.items.push_back(item);
        }

        double shift = 0.0;
        while (minStart + shift < 0.0) shift += 3600.0;
        while (minStart + shift >= 3600.0) shift -= 3600.0;

        cl.startSec = minStart + shift;
        cl.endSec = maxEnd + shift;
        for (auto& item : cl.items) {
            item.startSec += shift;
            item.nominalSec += shift;
            item.endSec += shift;
        }

        std::sort(cl.items.begin(), cl.items.end(),
                  [](const ScheduledMotionItem& a, const ScheduledMotionItem& b) {
                      if (std::abs(a.startSec - b.startSec) > 1e-6) return a.startSec < b.startSec;
                      if (std::abs(a.nominalSec - b.nominalSec) > 1e-6) return a.nominalSec < b.nominalSec;
                      return a.eventIndex < b.eventIndex;
                  });

        clusters.push_back(cl);
    }

    std::sort(clusters.begin(), clusters.end(),
              [](const EventCluster& a, const EventCluster& b) {
                  return a.startSec < b.startSec;
              });
    for (int i = 0; i < clusters.size(); ++i) {
        clusters[i].clusterIndex = i;
    }
    return clusters;
}

PlaybackSlice buildClusterSlice(const EventCluster& cluster) {
    PlaybackSlice slice;
    slice.isFocusedEvent = false;
    slice.clusterIndex = cluster.clusterIndex;
    slice.focusedEventIndex = -1;
    slice.startSec = cluster.startSec;
    slice.endSec = cluster.endSec;
    slice.items = cluster.items;
    slice.hasCrossingConflict = cluster.hasCrossingConflict;
    return slice;
}

PlaybackSlice buildFocusedEventSlice(const QVector<TimelineStepEvent>& events,
                                     int eventIndex,
                                     int parentClusterIndex) {
    PlaybackSlice slice;
    if (eventIndex < 0 || eventIndex >= events.size()) return slice;

    const auto& focusEv = events[eventIndex];
    slice.isFocusedEvent = true;
    slice.clusterIndex = parentClusterIndex;
    slice.focusedEventIndex = eventIndex;

    QVector<int> involved;
    QSet<int> involvedSet;
    auto addInvolved = [&](int idx) {
        if (idx >= 0 && idx < events.size() && !involvedSet.contains(idx)) {
            involvedSet.insert(idx);
            involved.push_back(idx);
        }
    };

    // Detect paired pass-through partner (same visitIndex & same nominal timestamp, opposite direction)
    int partnerIdx = -1;
    for (int i = 0; i < events.size(); ++i) {
        if (i == eventIndex) continue;
        if (events[i].visitIndex == focusEv.visitIndex &&
            events[i].timeSec == focusEv.timeSec &&
            events[i].isArrival != focusEv.isArrival) {
            partnerIdx = i;
            break;
        }
    }

    addInvolved(eventIndex);
    if (partnerIdx >= 0) addInvolved(partnerIdx);
    for (int j : focusEv.overlappingEventIndices) {
        addInvolved(j);
    }
    if (partnerIdx >= 0) {
        for (int j : events[partnerIdx].overlappingEventIndices) {
            addInvolved(j);
        }
    }

    double focusL = static_cast<double>(focusEv.timeSec) - focusEv.halfBeforeSec;
    double focusR = static_cast<double>(focusEv.timeSec) + focusEv.halfAfterSec;
    if (partnerIdx >= 0) {
        const auto& pEv = events[partnerIdx];
        focusL = std::min(focusL, static_cast<double>(pEv.timeSec) - pEv.halfBeforeSec);
        focusR = std::max(focusR, static_cast<double>(pEv.timeSec) + pEv.halfAfterSec);
    }

    double minStart = 1e18;
    double maxEnd = -1e18;
    for (int idx : involved) {
        const auto& ev = events[idx];
        // Pick the shift in {-3600, 0, 3600} that actually overlaps [focusL, focusR]
        double bestNom = static_cast<double>(ev.timeSec);
        if (idx != eventIndex && idx != partnerIdx) {
            double bestOv = -1e18;
            for (int sh : {-3600, 0, 3600}) {
                const double candNom = static_cast<double>(ev.timeSec + sh);
                const double ov = std::min(focusR, candNom + ev.halfAfterSec) -
                                  std::max(focusL, candNom - ev.halfBeforeSec);
                if (ov > bestOv) {
                    bestOv = ov;
                    bestNom = candNom;
                }
            }
        }
        ScheduledMotionItem item;
        item.eventIndex = idx;
        item.nominalSec = bestNom;
        item.startSec = bestNom - ev.halfBeforeSec;
        item.endSec = bestNom + ev.halfAfterSec;
        minStart = std::min(minStart, item.startSec);
        maxEnd = std::max(maxEnd, item.endSec);
        if (ev.hasCrossingConflict || ev.hasTimetableExitConflict) slice.hasCrossingConflict = true;
        slice.items.push_back(item);
    }

    double shift = 0.0;
    while (minStart + shift < 0.0) shift += 3600.0;
    while (minStart + shift >= 3600.0) shift -= 3600.0;

    slice.startSec = minStart + shift;
    slice.endSec = maxEnd + shift;
    for (auto& item : slice.items) {
        item.startSec += shift;
        item.nominalSec += shift;
        item.endSec += shift;
    }

    std::sort(slice.items.begin(), slice.items.end(),
              [](const ScheduledMotionItem& a, const ScheduledMotionItem& b) {
                  if (std::abs(a.startSec - b.startSec) > 1e-6) return a.startSec < b.startSec;
                  if (std::abs(a.nominalSec - b.nominalSec) > 1e-6) return a.nominalSec < b.nominalSec;
                  return a.eventIndex < b.eventIndex;
              });
    return slice;
}

QStringList sortedUniqueTrainNames(const QVector<TimetableTrainVisit>& visits) {
    QSet<QString> uniqueSet;
    for (const auto& v : visits) {
        if (!v.trainName.isEmpty()) uniqueSet.insert(v.trainName);
    }
    QStringList names(uniqueSet.begin(), uniqueSet.end());
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), [&](const QString& a, const QString& b) {
        const int cmp = collator.compare(a, b);
        if (cmp != 0) return cmp < 0;
        return a < b;
    });
    return names;
}

QHash<QString, QColor> buildTrainColorMap(const QVector<TimetableTrainVisit>& visits,
                                          int throatOccSec) {
    QHash<QString, QColor> colorMap;
    const QStringList names = sortedUniqueTrainNames(visits);
    if (names.isEmpty()) return colorMap;

    static const QVector<QColor> kBasePalette = {
        QColor(QStringLiteral("#2563eb")),  // Vivid Blue
        QColor(QStringLiteral("#ea580c")),  // Burnt Orange
        QColor(QStringLiteral("#059669")),  // Emerald
        QColor(QStringLiteral("#dc2626")),  // Crimson
        QColor(QStringLiteral("#7c3aed")),  // Violet
        QColor(QStringLiteral("#0891b2")),  // Cyan
        QColor(QStringLiteral("#b45309")),  // Deep Amber
        QColor(QStringLiteral("#db2777")),  // Magenta
        QColor(QStringLiteral("#15803d")),  // Forest Green
        QColor(QStringLiteral("#4f46e5")),  // Indigo
        QColor(QStringLiteral("#be123c")),  // Ruby
        QColor(QStringLiteral("#0284c7")),  // Sky Blue
        QColor(QStringLiteral("#9333ea")),  // Purple
        QColor(QStringLiteral("#65a30d")),  // Olive Green
        QColor(QStringLiteral("#0f766e")),  // Dark Teal
        QColor(QStringLiteral("#c2410c")),  // Rust Orange
        QColor(QStringLiteral("#1d4ed8")),  // Royal Blue
        QColor(QStringLiteral("#a21caf")),  // Fuchsia
        QColor(QStringLiteral("#92400e")),  // Saddle Brown
        QColor(QStringLiteral("#0d9488")),  // Teal
        QColor(QStringLiteral("#e11d48")),  // Rose
        QColor(QStringLiteral("#3730a3")),  // Deep Indigo
        QColor(QStringLiteral("#166534")),  // Pine Green
        QColor(QStringLiteral("#0369a1")),  // Deep Sky
    };

    QVector<QColor> palette = kBasePalette;
    while (palette.size() < names.size()) {
        const int idx = palette.size();
        const float hue = static_cast<float>(std::fmod(idx * 0.61803398875, 1.0));
        const float light = (idx % 2 == 0) ? 0.40f : 0.48f;
        palette.push_back(QColor::fromHslF(hue, 0.78f, light));
    }

    QHash<QString, QSet<QString>> coOccur;
    for (int i = 0; i < visits.size(); ++i) {
        for (int j = i + 1; j < visits.size(); ++j) {
            if (visits[i].trainName == visits[j].trainName) continue;
            // Two trains co-occur on screen if their [arr-D, dep+D] spans overlap
            const double s1 = static_cast<double>(visits[i].arrSec) - throatOccSec;
            const double e1 = static_cast<double>(visits[i].arrSec + visits[i].durSec) + throatOccSec;
            const double s2 = static_cast<double>(visits[j].arrSec) - throatOccSec;
            const double e2 = static_cast<double>(visits[j].arrSec + visits[j].durSec) + throatOccSec;
            if (cyclicIntervalsOverlapStrict(s1, e1, s2, e2)) {
                coOccur[visits[i].trainName].insert(visits[j].trainName);
                coOccur[visits[j].trainName].insert(visits[i].trainName);
            }
        }
    }

    QVector<bool> used(palette.size(), false);
    for (int ni = 0; ni < names.size(); ++ni) {
        const QString& name = names[ni];
        const auto& neighbors = coOccur[name];

        int bestIdx = -1;
        double bestScore = -1.0;
        for (int pi = 0; pi < palette.size(); ++pi) {
            if (used[pi]) continue;
            double minDistSq = 1e18;
            bool hasColoredNeighbor = false;
            for (const QString& nb : neighbors) {
                const auto it = colorMap.constFind(nb);
                if (it != colorMap.constEnd()) {
                    hasColoredNeighbor = true;
                    minDistSq = std::min(minDistSq, colorPerceptualDistSq(palette[pi], it.value()));
                }
            }
            const double score = hasColoredNeighbor ? minDistSq : (1e12 - static_cast<double>(pi));
            if (score > bestScore) {
                bestScore = score;
                bestIdx = pi;
            }
        }
        if (bestIdx < 0) bestIdx = ni % palette.size();
        used[bestIdx] = true;
        colorMap.insert(name, palette[bestIdx]);
    }
    return colorMap;
}

MultiLineScheduleLoadResult loadScheduleLinesFromImportConfig(
    GameVersion gameVersion,
    const TimetableImportConfig& cfg,
    const ProfilerModel* profilerModel) {
    MultiLineScheduleLoadResult res;
    res.listFilePath = listFilePath(gameVersion, cfg);

    if (cfg.workDir.trimmed().isEmpty() || !QFileInfo(cfg.workDir).isDir()) {
        res.errorMessage = tpft::i18n::tr("尚未在「时刻表导入」中设置有效的时刻表工作目录。",
                                          "No valid timetable working directory has been set in Timetable Import.");
        return res;
    }
    if (res.listFilePath.isEmpty() || !QFileInfo::exists(res.listFilePath)) {
        res.errorMessage = tpft::i18n::tr("未找到线路列表文件：%1\n请先在「时刻表导入」中配置 *_list.xlsx。",
                                          "Line list file not found: %1\nConfigure *_list.xlsx in Timetable Import first.")
                               .arg(QDir::toNativeSeparators(res.listFilePath));
        return res;
    }

    QXlsx::Document listDoc(res.listFilePath);
    if (!listDoc.load()) {
        res.errorMessage = tpft::i18n::tr("无法打开线路列表文件：%1", "Cannot open line list file: %1")
                               .arg(QDir::toNativeSeparators(res.listFilePath));
        return res;
    }

    QSet<QString> validCorridorNames;
    if (profilerModel != nullptr) {
        for (const NamedCorridor& corridor : profilerModel->corridors) {
            const QString name = corridor.name.trimmed();
            if (!name.isEmpty()) validCorridorNames.insert(name);
        }
    }

    QStringList corridorValidationErrors;
    QHash<QString, int> lineIndexByName;
    QHash<QString, std::shared_ptr<QXlsx::Document>> docCache;

    auto getXlsxDoc = [&](const QString& fullPath) -> QXlsx::Document* {
        auto it = docCache.find(fullPath);
        if (it != docCache.end()) return it.value().get();
        auto doc = std::make_shared<QXlsx::Document>(fullPath);
        if (!doc->load()) {
            docCache.insert(fullPath, nullptr);
            return nullptr;
        }
        docCache.insert(fullPath, doc);
        return doc.get();
    };

    struct RawStopRow {
        QString st;
        int arr = 0;
        int dep = 0;
        bool hasArr = false;
        bool hasDep = false;
        QString col6Corridor;
        int sourceRow = 0;
    };

    auto appendGroupVisits = [&](LoadedScheduleLine& lineObj,
                                 const QString& groupLabel,
                                 const QString& path, const QString& sheet,
                                 const QVector<RawStopRow>& rows) {
        if (rows.size() < 2) return;
        const bool isClosedLoop = (rows.front().st == rows.back().st && rows.size() >= 3);
        const int effCount = isClosedLoop ? (rows.size() - 1) : rows.size();
        if (effCount < 2) return;

        bool addedAny = false;
        for (int i = 0; i < effCount; ++i) {
            const auto& cur = rows[i];
            if (!cur.hasArr && !cur.hasDep) continue;

            int arrSec = cur.hasArr ? cur.arr : cur.dep;
            int depSec = cur.hasDep ? cur.dep : cur.arr;
            if (isClosedLoop && i == 0 && !cur.hasArr && rows.back().hasArr) {
                arrSec = rows.back().arr;
            }
            if (isClosedLoop && i == 0 && !cur.hasDep && rows.back().hasDep) {
                depSec = rows.back().dep;
            }

            const QString prevSt = (i > 0)
                ? rows[i - 1].st
                : (isClosedLoop ? rows[effCount - 1].st : rows[1].st);
            const QString nextSt = (i + 1 < effCount)
                ? rows[i + 1].st
                : (isClosedLoop ? rows[0].st : rows[effCount - 2].st);

            if (prevSt == cur.st || nextSt == cur.st) continue;

            int dur = (depSec - arrSec + 3600) % 3600;
            const bool isZeroStop = (cur.hasArr && cur.hasDep && dur == 0);
            if (isZeroStop && prevSt == nextSt) {
                // Closed-loop terminal repeat row inside a stacked sheet (not a real pass-through)
                continue;
            }
            if (dur > 2400) continue;

            TimetableTrainVisit v;
            v.trainName = groupLabel;
            v.lineName = lineObj.lineName;
            v.sourceFile = QFileInfo(path).canonicalFilePath();
            v.sourceSheet = sheet;
            v.sourceRow = cur.sourceRow;
            v.closingRow = isClosedLoop && i == 0 ? rows.back().sourceRow : 0;
            v.stopPosition = i + 1;
            v.arrSec = arrSec;
            v.depSec = depSec;
            v.durSec = isZeroStop ? 0 : dur;
            v.isPassThrough = isZeroStop;
            v.arrCorridor = prevSt;
            v.depCorridor = nextSt;
            if (i > 0) {
                v.arrNamedCorridor = cur.col6Corridor;
            } else if (isClosedLoop && effCount >= 2) {
                v.arrNamedCorridor = rows[effCount].col6Corridor;
            }
            if (i + 1 < effCount) {
                v.depNamedCorridor = rows[i + 1].col6Corridor;
            } else if (isClosedLoop && effCount >= 2) {
                // Closing leg (effCount - 1 -> 0): its arrival row is rows[effCount], not rows[1].
                v.depNamedCorridor = rows[effCount].col6Corridor;
            }
            v.corridor = (prevSt == nextSt) ? prevSt : prevSt;
            v.rawRoute = QStringLiteral("%1 → %2 → %3").arg(prevSt, cur.st, nextSt);
            v.assignedTrack = isZeroStop ? 0 : 1;

            lineObj.visitsByStation[cur.st].push_back(v);
            if (!lineObj.stationNames.contains(cur.st)) {
                lineObj.stationNames.push_back(cur.st);
            }
            addedAny = true;
        }
        if (addedAny) {
            lineObj.trainGroupCount += 1;
            lineObj.stopCount = std::max(lineObj.stopCount, effCount);
        }
    };

    QHash<QString, QSet<QString>> seenLineSheets;

    for (int r = 2;; ++r) {
        const QVariant lineVar = listDoc.read(r, 1);
        if (lineVar.isNull() || lineVar.toString().trimmed().isEmpty()) break;
        const QString lineName = lineVar.toString().trimmed();

        LoadedScheduleLine tmpLine;
        tmpLine.lineName = lineName;
        QStringList sourceTags;

        for (int col = 2;; col += 2) {
            const QVariant fileVar = listDoc.read(r, col);
            if (fileVar.isNull() || fileVar.toString().trimmed().isEmpty()) break;
            const QString relFile = fileVar.toString().trimmed();
            const QString fullPath = QDir(cfg.workDir).filePath(relFile);
            if (!QFileInfo::exists(fullPath)) {
                res.warnings.push_back(
                    tpft::i18n::tr("线路「%1」指向的文件不存在：%2", "File for line “%1” not found: %2").arg(lineName, relFile));
                continue;
            }
            if (QFileInfo(fullPath).suffix().compare(QStringLiteral("xlsx"), Qt::CaseInsensitive) != 0) {
                continue;
            }

            QXlsx::Document* doc = getXlsxDoc(fullPath);
            if (!doc) {
                res.warnings.push_back(
                    tpft::i18n::tr("线路「%1」指向的 Excel 无法打开：%2", "Cannot open Excel file for line “%1”: %2").arg(lineName, relFile));
                continue;
            }

            const QString reqSheetRaw = listDoc.read(r, col + 1).toString().trimmed();
            const QStringList allSheetNames = doc->sheetNames();
            if (allSheetNames.isEmpty()) {
                res.warnings.push_back(
                    tpft::i18n::tr("线路「%1」指向的工作簿「%2」内无工作表",
                                   "Workbook “%2” for line “%1” contains no worksheets").arg(lineName, relFile));
                continue;
            }

            QHash<QString, QString> trimmedToActual;
            for (const QString& sn : allSheetNames) {
                const QString trimmed = sn.trimmed();
                if (!trimmedToActual.contains(trimmed)) {
                    trimmedToActual.insert(trimmed, sn);
                }
            }

            QStringList targetSheets;
            if (reqSheetRaw.isEmpty()) {
                // Blank sheet name expands all worksheets in the workbook (aligned with Timetable Import).
                targetSheets = allSheetNames;
            } else {
                // Split space-separated sheet names and tolerate leading/trailing whitespace on both sides.
                const QStringList requestedTokens = reqSheetRaw.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (const QString& rawTok : requestedTokens) {
                    const QString tok = rawTok.trimmed();
                    if (trimmedToActual.contains(tok)) {
                        targetSheets.push_back(trimmedToActual.value(tok));
                    } else {
                        res.warnings.push_back(
                            tpft::i18n::tr("线路「%1」工作表「%2」不存在于 %3",
                                           "Line “%1”: worksheet “%2” not found in %3").arg(lineName, tok, relFile));
                    }
                }
            }

            for (const QString& targetSheet : targetSheets) {
                const QString dedupKey = fullPath + QLatin1Char('\x1F') + targetSheet;
                if (seenLineSheets[lineName].contains(dedupKey)) {
                    continue;
                }
                seenLineSheets[lineName].insert(dedupKey);

                if (!doc->selectSheet(targetSheet)) {
                    res.warnings.push_back(
                        tpft::i18n::tr("线路「%1」工作表「%2」不存在于 %3",
                                       "Line “%1”: worksheet “%2” not found in %3").arg(lineName, targetSheet.trimmed(), relFile));
                    continue;
                }

                const QXlsx::CellRange dim = doc->dimension();
                if (!dim.isValid()) continue;

                auto readCachedCell = [&](int rr, int cc) -> QVariant {
                    auto cell = doc->cellAt(rr, cc);
                    return cell ? cell->value() : QVariant();
                };

                auto validateGroupCol6 = [&](const QVector<RawStopRow>& grp) {
                    if (profilerModel == nullptr) return;
                    const int validationCount = grp.size();
                    for (int i = 0; i < validationCount; ++i) {
                        const RawStopRow& stopRow = grp[i];
                        if (i == 0 && stopRow.col6Corridor.isEmpty()) continue;
                        const QString context = tpft::i18n::tr("工作表「%1」第 %2 行（%3「%4」）",
                                                              "Worksheet “%1”, row %2 (%3 “%4”): ")
                                                    .arg(targetSheet)
                                                    .arg(stopRow.sourceRow)
                                                    .arg(i == 0 ? tpft::i18n::tr("始发", "departure from") : tpft::i18n::tr("到达", "arrival at"))
                                                    .arg(stopRow.st);
                        if (stopRow.col6Corridor.isEmpty()) {
                            corridorValidationErrors.push_back(
                                context + tpft::i18n::tr("缺少第 6 列全局线路名", "Missing global corridor name in column 6"));
                        } else if (!validCorridorNames.contains(stopRow.col6Corridor)) {
                            corridorValidationErrors.push_back(
                                context + tpft::i18n::tr("第 6 列线路「%1」在「标尺测算」全局线路中不存在",
                                                         "Corridor “%1” in column 6 is missing from the global corridors in Running Time Profiler")
                                    .arg(stopRow.col6Corridor));
                        }
                    }
                };

                // Stop scanning on the first blank cell in Column B (aligned with Timetable Import).
                QVector<RawStopRow> curGroup;
                const int maxRow = std::min(dim.lastRow(), 500);
                for (int row = 1; row <= maxRow; ++row) {
                    const QString st = readCachedCell(row, 2).toString().trimmed();
                    if (st.isEmpty()) {
                        break;
                    }
                    int arr = 0, dep = 0;
                    const bool ha = parseExcelCyclicSec(readCachedCell(row, 3), &arr);
                    const bool hd = parseExcelCyclicSec(readCachedCell(row, 4), &dep);
                    if (!ha && !hd) {
                        // Header row (e.g., "车站" / "到达" / "出发")
                        continue;
                    }
                    const QString col6Corridor = readCachedCell(row, 6).toString().trimmed();
                    curGroup.push_back(RawStopRow{st, arr, dep, ha, hd, col6Corridor, row});
                }
                if (!curGroup.isEmpty()) {
                    const QString sheetDisplay = targetSheet.trimmed();
                    const QString grpLbl = sheetDisplay.isEmpty() ? lineName : sheetDisplay;
                    validateGroupCol6(curGroup);
                    appendGroupVisits(tmpLine, grpLbl, fullPath, targetSheet, curGroup);
                    sourceTags.push_back(sheetDisplay.isEmpty()
                                             ? relFile
                                             : QStringLiteral("%1[%2]").arg(relFile, sheetDisplay));
                }
            }
        }

        if (tmpLine.trainGroupCount == 0 || tmpLine.visitsByStation.isEmpty()) {
            continue;
        }
        tmpLine.sourceSummary = sourceTags.join(QStringLiteral(", "));

        if (lineIndexByName.contains(lineName)) {
            auto& dst = res.lines[lineIndexByName[lineName]];
            dst.trainGroupCount += tmpLine.trainGroupCount;
            dst.stopCount = std::max(dst.stopCount, tmpLine.stopCount);
            if (!tmpLine.sourceSummary.isEmpty()) {
                dst.sourceSummary = dst.sourceSummary.isEmpty()
                    ? tmpLine.sourceSummary
                    : (dst.sourceSummary + QStringLiteral(", ") + tmpLine.sourceSummary);
            }
            for (const QString& sn : tmpLine.stationNames) {
                if (!dst.stationNames.contains(sn)) dst.stationNames.push_back(sn);
            }
            for (auto it = tmpLine.visitsByStation.constBegin(); it != tmpLine.visitsByStation.constEnd(); ++it) {
                dst.visitsByStation[it.key()].append(it.value());
            }
        } else {
            lineIndexByName.insert(lineName, res.lines.size());
            res.lines.push_back(std::move(tmpLine));
        }
    }

    if (!corridorValidationErrors.isEmpty()) {
        const qsizetype displayedCount = std::min<qsizetype>(15, corridorValidationErrors.size());
        QStringList displayedErrors = corridorValidationErrors.mid(0, displayedCount);
        if (corridorValidationErrors.size() > displayedCount) {
            displayedErrors.push_back(tpft::i18n::tr("...等共 %1 处错误", "... %1 errors in total")
                                          .arg(corridorValidationErrors.size()));
        }
        res.errorMessage = tpft::i18n::tr("第 6 列全局线路名校验失败：\n%1",
                                          "Global corridor name validation failed in column 6:\n%1")
                               .arg(displayedErrors.join(QLatin1Char('\n')));
        res.ok = false;
        return res;
    }

    res.ok = true;
    return res;
}

QStringList resolveExitCorridorsViaNetwork(const StationLayoutLibrary& layoutLib,
                                           const QString& currentStationId,
                                           const QString& targetStationName) {
    QStringList orderedExits;
    if (!layoutLib.stations.contains(currentStationId)) return orderedExits;
    const QString trimmedTarget = targetStationName.trimmed();
    if (trimmedTarget.isEmpty()) return orderedExits;

    auto normName = [](QString s) -> QString {
        s = s.trimmed();
        if (s.endsWith(QStringLiteral("站")) && s.size() > 1) s.chop(1);
        return s;
    };
    const QString normTarget = normName(trimmedTarget);

    const StationLayout& curLayout = layoutLib.stations.value(currentStationId);

    // 1. Direct exit hit on current station comes first (exact, then suffix-normalized)
    QSet<QString> seenExits;
    for (const auto& ex : curLayout.exits) {
        if (!ex.enabled) continue;
        const QString exName = ex.toStationName.trimmed();
        if (exName == trimmedTarget && !seenExits.contains(exName)) {
            seenExits.insert(exName);
            orderedExits.push_back(exName);
        }
    }
    for (const auto& ex : curLayout.exits) {
        if (!ex.enabled) continue;
        const QString exName = ex.toStationName.trimmed();
        if (!exName.isEmpty() && normName(exName) == normTarget && !seenExits.contains(exName)) {
            seenExits.insert(exName);
            orderedExits.push_back(exName);
        }
    }

    // 2. Resolve target station IDs + co-located modular hub siblings <= 120m
    //    (also match source names/IDs of merged hubs like "练塘 + 练塘货场" or "南浔 + 南浔货场").
    auto collectLayoutNames = [&](const StationLayout& sl) -> QStringList {
        QStringList names;
        const QString mainName = sl.name.trimmed();
        if (!mainName.isEmpty()) names.push_back(mainName);
        for (const QString& sn : sl.mergedSourceNames) {
            const QString t = sn.trimmed();
            if (!t.isEmpty() && !names.contains(t)) names.push_back(t);
        }
        if (mainName.contains(QLatin1Char('+'))) {
            for (const QString& part : mainName.split(QLatin1Char('+'), Qt::SkipEmptyParts)) {
                const QString t = part.trimmed();
                if (!t.isEmpty() && !names.contains(t)) names.push_back(t);
            }
        }
        return names;
    };

    QSet<QString> targetIds;
    for (auto it = layoutLib.stations.constBegin(); it != layoutLib.stations.constEnd(); ++it) {
        for (const QString& candName : collectLayoutNames(it.value())) {
            if (candName == trimmedTarget || normName(candName) == normTarget) {
                targetIds.insert(it.key());
                break;
            }
        }
    }
    if (targetIds.isEmpty()) return orderedExits;

    constexpr double kHubSiblingDistM = 120.0;
    const QSet<QString> baseTargetIds = targetIds;
    for (const QString& tid : baseTargetIds) {
        const StationLayout& tsl = layoutLib.stations.value(tid);
        for (auto it = layoutLib.stations.constBegin(); it != layoutLib.stations.constEnd(); ++it) {
            if (it.key() == tid || it.key() == currentStationId) continue;
            if (std::hypot(it.value().x - tsl.x, it.value().y - tsl.y) <= kHubSiblingDistM) {
                targetIds.insert(it.key());
            }
        }
    }

    QHash<QString, QString> idByExactName;
    QHash<QString, QString> idByNormName;
    QHash<QString, QString> mergedIdBySourceId;
    for (auto it = layoutLib.stations.constBegin(); it != layoutLib.stations.constEnd(); ++it) {
        for (const QString& candName : collectLayoutNames(it.value())) {
            if (!idByExactName.contains(candName)) idByExactName.insert(candName, it.key());
            const QString nn = normName(candName);
            if (!idByNormName.contains(nn)) idByNormName.insert(nn, it.key());
        }
        for (const QString& srcId : it.value().mergedSourceIds) {
            if (!srcId.isEmpty()) mergedIdBySourceId.insert(srcId, it.key());
        }
    }
    auto resolveExitTargetId = [&](const YardExit& ex) -> QString {
        if (ex.toStationId > 0) {
            const QString idStr = QString::number(ex.toStationId);
            if (layoutLib.stations.contains(idStr)) return idStr;
            if (mergedIdBySourceId.contains(idStr)) return mergedIdBySourceId.value(idStr);
        }
        const QString en = ex.toStationName.trimmed();
        if (en.isEmpty()) return {};
        if (idByExactName.contains(en)) return idByExactName.value(en);
        const QString nn = normName(en);
        if (idByNormName.contains(nn)) return idByNormName.value(nn);
        return {};
    };

    // Direct exit to a co-located sibling of target comes right after direct name hit
    for (const auto& ex : curLayout.exits) {
        const QString nid = resolveExitTargetId(ex);
        const QString exName = ex.toStationName.trimmed();
        if (!nid.isEmpty() && targetIds.contains(nid) && !exName.isEmpty() && !seenExits.contains(exName)) {
            seenExits.insert(exName);
            orderedExits.push_back(exName);
        }
    }

    // 3. Build directed station graph
    struct GraphEdge {
        QString toId;
        double weightM = 0.0;
    };
    QHash<QString, QVector<GraphEdge>> adj;
    const QStringList allIds = layoutLib.stations.keys();
    for (const QString& sid : allIds) {
        const StationLayout& sl = layoutLib.stations.value(sid);
        QHash<QString, double> bestEdgeWeight;
        for (const auto& ex : sl.exits) {
            const QString dstId = resolveExitTargetId(ex);
            if (dstId.isEmpty() || dstId == sid) continue;
            const StationLayout& dstSl = layoutLib.stations.value(dstId);
            const double w = std::max(50.0, std::hypot(dstSl.x - sl.x, dstSl.y - sl.y));
            if (!bestEdgeWeight.contains(dstId) || w < bestEdgeWeight[dstId]) {
                bestEdgeWeight.insert(dstId, w);
            }
        }
        for (const QString& otherId : allIds) {
            if (otherId == sid) continue;
            const StationLayout& osl = layoutLib.stations.value(otherId);
            if (std::hypot(osl.x - sl.x, osl.y - sl.y) <= kHubSiblingDistM) {
                bestEdgeWeight.insert(otherId, 1.0);
            }
        }
        auto& vec = adj[sid];
        vec.reserve(bestEdgeWeight.size());
        for (auto it = bestEdgeWeight.constBegin(); it != bestEdgeWeight.constEnd(); ++it) {
            vec.push_back(GraphEdge{it.key(), it.value()});
        }
    }

    // 4. Shortest path per distinct physical exit on currentStationId
    QHash<QString, QVector<QPair<QString, double>>> exitsByName;
    for (const auto& ex : curLayout.exits) {
        const QString exName = ex.toStationName.trimmed();
        if (exName.isEmpty() || seenExits.contains(exName)) continue;
        const QString dstId = resolveExitTargetId(ex);
        if (dstId.isEmpty() || dstId == currentStationId) continue;
        const StationLayout& dstSl = layoutLib.stations.value(dstId);
        const double w = std::max(50.0, std::hypot(dstSl.x - curLayout.x, dstSl.y - curLayout.y));
        exitsByName[exName].push_back({dstId, w});
    }

    struct State {
        double dist = 0.0;
        QString nodeId;
        bool operator>(const State& o) const { return dist > o.dist; }
    };
    QVector<QPair<double, QString>> ranked;
    for (auto it = exitsByName.constBegin(); it != exitsByName.constEnd(); ++it) {
        std::priority_queue<State, std::vector<State>, std::greater<State>> pq;
        QHash<QString, double> bestDist;
        bestDist.insert(currentStationId, 0.0);
        for (const auto& hop : it.value()) {
            if (!bestDist.contains(hop.first) || hop.second < bestDist[hop.first]) {
                bestDist.insert(hop.first, hop.second);
                pq.push(State{hop.second, hop.first});
            }
        }
        double foundDist = 1e18;
        while (!pq.empty()) {
            const State cur = pq.top();
            pq.pop();
            if (cur.dist > bestDist.value(cur.nodeId, 1e18) + 1e-6) continue;
            if (targetIds.contains(cur.nodeId)) {
                foundDist = cur.dist;
                break;
            }
            for (const auto& e : adj.value(cur.nodeId)) {
                const double nd = cur.dist + e.weightM;
                if (nd < bestDist.value(e.toId, 1e18) - 1e-6) {
                    bestDist.insert(e.toId, nd);
                    pq.push(State{nd, e.toId});
                }
            }
        }
        if (foundDist < 1e17) {
            ranked.push_back({foundDist, it.key()});
        }
    }
    std::sort(ranked.begin(), ranked.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& r : ranked) {
        if (!seenExits.contains(r.second)) {
            seenExits.insert(r.second);
            orderedExits.push_back(r.second);
        }
    }
    return orderedExits;
}

QString resolveExitCorridorViaNetwork(const StationLayoutLibrary& layoutLib,
                                      const QString& currentStationId,
                                      const QString& targetStationName) {
    const QStringList all = resolveExitCorridorsViaNetwork(layoutLib, currentStationId, targetStationName);
    return all.isEmpty() ? QString() : all.first();
}

void resolveVisitCorridorsViaNetwork(const StationLayoutLibrary& layoutLib,
                                     const QString& currentStationId,
                                     const QVector<StationTrackInfo>& tracks,
                                     QVector<TimetableTrainVisit>* visits,
                                     bool leftHandRunning,
                                     const ProfilerModel* profilerModel,
                                     QStringList* outErrors) {
    if (!visits || visits->isEmpty() || !layoutLib.stations.contains(currentStationId)) return;
    const StationLayout& layout = layoutLib.stations.value(currentStationId);

    auto normalizeStationName = [](const QString& name) {
        QString normalized = name.trimmed();
        if (normalized.endsWith(QStringLiteral("站"))) normalized.chop(1);
        return normalized;
    };
    auto resolveFromNamedCorridor = [&](const QString& namedCorr,
                                        const QString& curName,
                                        const QString& peerName,
                                        QString* outSegId,
                                        QString* outFirstHopName,
                                        QString* outErr) -> bool {
        if (outSegId) outSegId->clear();
        if (outFirstHopName) outFirstHopName->clear();
        if (outErr) outErr->clear();

        const QString requestedName = namedCorr.trimmed();
        const NamedCorridor* corridor = nullptr;
        for (const auto& candidate : profilerModel->corridors) {
            if (candidate.name.trimmed() == requestedName) {
                corridor = &candidate;
                break;
            }
        }
        if (!corridor) {
            if (outErr) *outErr = i18n::tr("未找到全局线路「%1」", "Global Corridor \"%1\" not found").arg(requestedName);
            return false;
        }

        if (corridor->segmentIds.size() + 1 != corridor->nodeIds.size()) {
            if (outErr) *outErr = i18n::tr("全局线路「%1」的站点与物理路段数量不匹配", "Global Corridor \"%1\" station and segment count mismatch").arg(requestedName);
            return false;
        }

        QSet<QString> normalizedCurSet;
        normalizedCurSet.insert(normalizeStationName(curName));
        for (const QString& sn : layout.mergedSourceNames) {
            if (!sn.trimmed().isEmpty()) normalizedCurSet.insert(normalizeStationName(sn));
        }
        if (curName.contains(QLatin1Char('+'))) {
            for (const QString& part : curName.split(QLatin1Char('+'), Qt::SkipEmptyParts)) {
                if (!part.trimmed().isEmpty()) normalizedCurSet.insert(normalizeStationName(part));
            }
        }
        // Also expand peerName across merged hub sibling names (e.g. "南浔货场" <-> "南浔",
        // "苏州西货场" <-> "苏州西") so re-running resolveVisitCorridorsViaNetwork on visits
        // whose corridors were already resolved to physical exit names is 100% idempotent.
        QSet<QString> normalizedPeerSet;
        const QString normalizedPeer = normalizeStationName(peerName);
        normalizedPeerSet.insert(normalizedPeer);
        for (auto it = layoutLib.stations.constBegin(); it != layoutLib.stations.constEnd(); ++it) {
            const auto& sl = it.value();
            QStringList slNames;
            if (!sl.name.trimmed().isEmpty()) slNames.push_back(sl.name.trimmed());
            for (const QString& sn : sl.mergedSourceNames) {
                if (!sn.trimmed().isEmpty()) slNames.push_back(sn.trimmed());
            }
            if (sl.name.contains(QLatin1Char('+'))) {
                for (const QString& part : sl.name.split(QLatin1Char('+'), Qt::SkipEmptyParts)) {
                    if (!part.trimmed().isEmpty()) slNames.push_back(part.trimmed());
                }
            }
            bool matchedPeer = false;
            for (const QString& nm : slNames) {
                if (normalizeStationName(nm) == normalizedPeer) {
                    matchedPeer = true;
                    break;
                }
            }
            if (matchedPeer) {
                for (const QString& nm : slNames) {
                    normalizedPeerSet.insert(normalizeStationName(nm));
                }
            }
        }
        if (normalizedPeer.endsWith(QStringLiteral("货场")) && normalizedPeer.size() > 2) {
            normalizedPeerSet.insert(normalizedPeer.left(normalizedPeer.size() - 2));
        }
        QVector<int> curIndices;
        QVector<int> peerIndices;
        for (int i = 0; i < corridor->nodeIds.size(); ++i) {
            const QString nodeName = profilerModel->nodes.value(corridor->nodeIds[i]).name;
            const QString normalizedNode = normalizeStationName(nodeName);
            if (normalizedCurSet.contains(normalizedNode)) curIndices.push_back(i);
            if (normalizedPeerSet.contains(normalizedNode)) peerIndices.push_back(i);
        }

        int idxCur = -1;
        int idxPeer = -1;
        int bestDistance = std::numeric_limits<int>::max();
        for (int curIndex : curIndices) {
            for (int peerIndex : peerIndices) {
                if (curIndex == peerIndex) continue;
                const int distance = std::abs(peerIndex - curIndex);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    idxCur = curIndex;
                    idxPeer = peerIndex;
                }
            }
        }
        if (idxCur < 0 || idxPeer < 0) {
            if (outErr) {
                *outErr = i18n::tr("全局线路「%1」中找不到相邻站「%2」与「%3」",
                                   "Adjacent stations \"%2\" and \"%3\" not found on Global Corridor \"%1\"")
                              .arg(requestedName, curName, peerName);
            }
            return false;
        }

        const int step = (idxPeer < idxCur) ? -1 : 1;
        const int segIdx = (step < 0) ? idxCur - 1 : idxCur;
        const auto& segmentId = corridor->segmentIds[segIdx];
        if (!profilerModel->segments.contains(segmentId)) {
            if (outErr) *outErr = i18n::tr("线路「%1」缺少物理路段 %2", "Corridor \"%1\" is missing physical segment %2").arg(requestedName, segmentId);
            return false;
        }
        if (outSegId) *outSegId = segmentId;
        if (outFirstHopName) {
            // Walk past any intermediate # waypoint (e.g. 常淮线路所) to find the next real station
            // along this corridor so station-exit resolution can map to the physical exit name.
            QString hopStationName;
            for (int idx = idxCur + step; idx >= 0 && idx < corridor->nodeIds.size(); idx += step) {
                const auto& nd = profilerModel->nodes.value(corridor->nodeIds[idx]);
                if (!nd.isWaypoint && !nd.name.trimmed().isEmpty()) {
                    hopStationName = nd.name.trimmed();
                    break;
                }
            }
            if (hopStationName.isEmpty()) {
                hopStationName = profilerModel->nodes.value(corridor->nodeIds[idxCur + step]).name.trimmed();
            }
            *outFirstHopName = hopStationName;
        }
        return true;
    };

    QStringList connections;
    if (profilerModel) for (const auto& line : profilerModel->corridors) {
        if (line.nodeIds.size() != line.segmentIds.size()+1) continue;
        for (int i=0; i<line.nodeIds.size(); ++i) {
            if (line.nodeIds[i] != currentStationId && !layout.mergedSourceIds.contains(line.nodeIds[i])) continue;
            const auto a = line.segmentIds.value(i-1), b = line.segmentIds.value(i);
            if (!a.isEmpty()) connections.append(a + "|" + b + "|" + line.name);
            if (!b.isEmpty()) connections.append(b + "|" + a + "|" + line.name);
        }
    }
    connections.sort();
    for (auto& v : *visits) {
        v.lineConnections = connections;
        if (v.originalArrStation.isNull()) v.originalArrStation = v.effectiveArrCorridor();
        if (v.originalDepStation.isNull()) v.originalDepStation = v.effectiveDepCorridor();
        v.arrCorridor = v.originalArrStation;
        v.depCorridor = v.originalDepStation;
        if (!v.arrNamedCorridor.isEmpty()) v.arrPhysicalSegmentId.clear();
        if (!v.depNamedCorridor.isEmpty()) v.depPhysicalSegmentId.clear();
    }
    QVector<QString> namedArrHopStation(visits->size());
    QVector<QString> namedDepHopStation(visits->size());
    if (profilerModel) {
        for (int vi = 0; vi < visits->size(); ++vi) {
            auto& v = (*visits)[vi];
            const QString rawArr = v.effectiveArrCorridor().trimmed();
            const QString rawDep = v.effectiveDepCorridor().trimmed();
            QString segId;
            QString hopName;
            QString error;
            if (!v.arrNamedCorridor.isEmpty() && !rawArr.isEmpty()) {
                if (resolveFromNamedCorridor(v.arrNamedCorridor, layout.name, rawArr,
                                             &segId, &hopName, &error)) {
                    v.arrPhysicalSegmentId = segId;
                    namedArrHopStation[vi] = hopName;
                } else if (outErrors) {
                    outErrors->push_back(i18n::tr("车次 %1 在「%2」的进站线路「%3」：%4",
                                                  "Train %1 arrival corridor \"%3\" at \"%2\": %4")
                                             .arg(v.trainName, layout.name,
                                                  v.arrNamedCorridor, error));
                }
            }
            if (!v.depNamedCorridor.isEmpty() && !rawDep.isEmpty()) {
                if (resolveFromNamedCorridor(v.depNamedCorridor, layout.name, rawDep,
                                             &segId, &hopName, &error)) {
                    v.depPhysicalSegmentId = segId;
                    namedDepHopStation[vi] = hopName;
                } else if (outErrors) {
                    outErrors->push_back(i18n::tr("车次 %1 在「%2」的出站线路「%3」：%4",
                                                  "Train %1 departure corridor \"%3\" at \"%2\": %4")
                                             .arg(v.trainName, layout.name,
                                                  v.depNamedCorridor, error));
                }
            }
        }
    }

    QVector<StationTrackInfo> allTracks = tracks;
    allTracks.append(extractPassThroughMainlines(layout));

    QHash<QString, QStringList> candCache;
    auto getCands = [&](const QString& target) -> QStringList {
        const QString k = target.trimmed();
        auto it = candCache.constFind(k);
        if (it != candCache.constEnd()) return it.value();
        QStringList res = resolveExitCorridorsViaNetwork(layoutLib, currentStationId, k);
        candCache.insert(k, res);
        return res;
    };

    const auto hints = profilerModel ? buildSegmentExitHints(layout, profilerModel->segments, leftHandRunning)
                                     : QHash<QString, TrajectoryExitHint>{};
    QHash<QString, QSet<int>> reachCache;
    auto getReachableTracks = [&](const QString& exitName, bool isArr, const TimetableTrainVisit& visit) -> QSet<int> {
        const bool allowMainline = visit.isPassThrough;
        const auto& segment = isArr ? visit.arrPhysicalSegmentId : visit.depPhysicalSegmentId;
        const QString key = QStringLiteral("%1|%2|%3").arg(exitName).arg(isArr ? 1 : 0).arg(allowMainline ? 1 : 0) + "|" + segment + "|" + visit.targetStationId;
        auto it = reachCache.constFind(key);
        if (it != reachCache.constEnd()) return it.value();
        QSet<int> okSet;
        for (int t = 0; t < allTracks.size(); ++t) {
            if (!allowMainline && (allTracks[t].isPassThroughMainline ||
                (layout.isMerged() && visit.targetStationId != allTracks[t].ownerStationId))) continue;
            if (!computeCandidateThroatRoutes(layout, allTracks, allTracks[t].trackIdx1Based, exitName, isArr, 1, leftHandRunning, &hints, segment).isEmpty()) {
                okSet.insert(t);
            }
        }
        reachCache.insert(key, okSet);
        return okSet;
    };

    for (int vi = 0; vi < visits->size(); ++vi) {
        auto& v = (*visits)[vi];
        const QString origArr = v.effectiveArrCorridor().trimmed();
        const QString origDep = v.effectiveDepCorridor().trimmed();
        const bool wantDistinctExits = (!origArr.isEmpty() && !origDep.isEmpty() && origArr != origDep);
        QStringList arrCands = getCands(origArr);
        if (arrCands.isEmpty() && !namedArrHopStation[vi].isEmpty()) {
            arrCands = getCands(namedArrHopStation[vi]);
        }
        QStringList depCands = getCands(origDep);
        if (depCands.isEmpty() && !namedDepHopStation[vi].isEmpty()) {
            depCands = getCands(namedDepHopStation[vi]);
        }
        QString bestArr = arrCands.isEmpty() ? QString() : arrCands.first();
        QString bestDep = depCands.isEmpty() ? QString() : depCands.first();

        auto findPair = [&](bool requireDistinct) -> bool {
            for (int ai = 0; ai < arrCands.size(); ++ai) {
                const QSet<int> rA = getReachableTracks(arrCands[ai], true, v);
                if (rA.isEmpty()) continue;
                for (int di = 0; di < depCands.size(); ++di) {
                    if (requireDistinct && arrCands[ai] == depCands[di]) continue;
                    const QSet<int> rD = getReachableTracks(depCands[di], false, v);
                    for (int t : rA) {
                        if (rD.contains(t)) {
                            bestArr = arrCands[ai];
                            bestDep = depCands[di];
                            return true;
                        }
                    }
                }
            }
            return false;
        };

        if (!(wantDistinctExits && findPair(true))) {
            findPair(false);
        }
        if (!bestArr.isEmpty()) v.arrCorridor = bestArr;
        if (!bestDep.isEmpty()) v.depCorridor = bestDep;
        if (!v.arrCorridor.isEmpty() && v.arrCorridor == v.depCorridor) {
            v.corridor = v.arrCorridor;
        }
    }
}

static bool solvePlatformsImpl(const StationLayout& layout,
                           const QVector<StationTrackInfo>& tracks,
                           QVector<TimetableTrainVisit>* visits,
                           int headwaySec,
                           int throatOccSec,
                           int throatMarginSec,
                           PlatformSolveStats* outStats,
                           QString* errorMessage,
                           bool leftHandRunning,
                           const QHash<QString, TrajectoryExitHint>* trajectoryHints,
                           const StationScheduleRules* stationRules,
                           int passDepOccSec, bool fixedTracks) {
    if (outStats) *outStats = PlatformSolveStats{};
    if (!visits || visits->isEmpty()) return false;
    if (layout.nodes.isEmpty() || tracks.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("车站「%1」缺少有效的站场扫描拓扑数据，无法执行排站台求解。")
                                .arg(layout.name);
        }
        return false;
    }

    // Append non-platform pass-through mainlines (only eligible for isPassThrough visits)
    QVector<StationTrackInfo> allTracks = tracks;
    allTracks.append(extractPassThroughMainlines(layout));

    const int n = visits->size();
    const int trackCount = allTracks.size();
    constexpr int kMaxCand = 6;

    // 1. Collect unique (corridor, physical segment) entries appearing in visits.
    struct CorridorEntry {
        QString corridor;
        QString physicalSegmentId;
    };
    QVector<CorridorEntry> corrEntries;
    QHash<QString, int> corrIdxMap;
    auto corridorEntryKey = [](const QString& corridor, const QString& physicalSegmentId) {
        return physicalSegmentId.isEmpty()
                   ? corridor.trimmed()
                   : corridor.trimmed() + QLatin1Char('|') + physicalSegmentId;
    };
    auto internCorr = [&](const QString& corridor, const QString& physicalSegmentId) -> int {
        const QString key = corridorEntryKey(corridor, physicalSegmentId);
        auto it = corrIdxMap.constFind(key);
        if (it != corrIdxMap.constEnd()) return it.value();
        const int idx = corrEntries.size();
        corrEntries.push_back({corridor.trimmed(), physicalSegmentId});
        corrIdxMap.insert(key, idx);
        return idx;
    };

    QVector<int> visitArrCorr(n, 0);
    QVector<int> visitDepCorr(n, 0);
    for (int i = 0; i < n; ++i) {
        visitArrCorr[i] = internCorr((*visits)[i].effectiveArrCorridor(),
                                     (*visits)[i].arrPhysicalSegmentId);
        visitDepCorr[i] = internCorr((*visits)[i].effectiveDepCorridor(),
                                     (*visits)[i].depPhysicalSegmentId);
    }
    const int corrCount = corrEntries.size();

    // 2. Precompute ranked physical candidate routes for all (corrEntry, isArr, trackSlot).
    auto rtIndex = [&](int ci, int arr, int t) -> int {
        return ((ci * 2 + arr) * trackCount + t);
    };
    QVector<QVector<ThroatRouteResult>> routeTable(corrCount * 2 * trackCount);
    for (int ci = 0; ci < corrCount; ++ci) {
        for (int arr = 0; arr < 2; ++arr) {
            for (int t = 0; t < trackCount; ++t) {
                const CorridorEntry& entry = corrEntries[ci];
                routeTable[rtIndex(ci, arr, t)] = computeCandidateThroatRoutes(
                    layout, allTracks, allTracks[t].trackIdx1Based, entry.corridor, arr == 1,
                    kMaxCand, leftHandRunning, trajectoryHints, entry.physicalSegmentId);
            }
        }
    }

    // 2b. Trace straight-through mainline skeletons for every double-track corridor so we can:
    //   (a) heavily penalize cutting across the opposing mainline (double-track rule);
    //   (b) identify mainline platforms (avoid parking stopping trains on through mainlines when sidings exist).
    const QPointF axis = layout.principalAxis();
    const double ax = axis.x();
    const double ay = axis.y();
    QHash<qint64, YardNode> nodeMap;
    QHash<qint64, QPointF> nodeUV;
    for (const auto& nd : layout.nodes) {
        nodeMap.insert(nd.id, nd);
        const double dx = nd.x - layout.x;
        const double dy = nd.y - layout.y;
        nodeUV.insert(nd.id, QPointF(dx * ax + dy * ay, -(-dx * ay + dy * ax)));
    }
    QHash<qint64, QVector<int>> fullAdj;
    for (int ei = 0; ei < layout.edges.size(); ++ei) {
        fullAdj[layout.edges[ei].n0].push_back(ei);
        fullAdj[layout.edges[ei].n1].push_back(ei);
    }
    auto fullEdgeDir = [&](int ei, qint64 atNode) -> QPointF {
        const auto& e = layout.edges[ei];
        double tx = 0.0, ty = 0.0;
        if (e.n0 == atNode) {
            tx = e.t0x;
            ty = e.t0y;
            if (std::hypot(tx, ty) < 1e-3) {
                tx = nodeMap.value(e.n1).x - nodeMap.value(e.n0).x;
                ty = nodeMap.value(e.n1).y - nodeMap.value(e.n0).y;
            }
        } else {
            tx = -e.t1x;
            ty = -e.t1y;
            if (std::hypot(tx, ty) < 1e-3) {
                tx = nodeMap.value(e.n0).x - nodeMap.value(e.n1).x;
                ty = nodeMap.value(e.n0).y - nodeMap.value(e.n1).y;
            }
        }
        const double len = std::hypot(tx, ty);
        return (len > 1e-5) ? QPointF(tx / len, ty / len) : QPointF(1.0, 0.0);
    };

    auto fullChordDir = [&](qint64 nA, qint64 nB) -> QPointF {
        const auto pA = nodeMap.value(nA);
        const auto pB = nodeMap.value(nB);
        const double dx = pB.x - pA.x;
        const double dy = pB.y - pA.y;
        const double len = std::hypot(dx, dy);
        return (len > 1e-5) ? QPointF(dx / len, dy / len) : QPointF(1.0, 0.0);
    };

    // Keep several alternatives at a turnout. TPF2 branches can have identical
    // tangents, so use tangents for direction and chord loss for ranking.
    struct MainlinePath {
        ThroatRouteResult route;
        qint64 node = 0;
        qint64 previous = 0;
        int incoming = -1;
        double loss = 0.0;
        bool through = false;
        bool reversible = false;
        QSet<int> tracks;
    };
    QHash<qint64, int> edgeTrack;
    for (int t = 0; t < trackCount; ++t) {
        for (qint64 id : allTracks[t].edgeIds) edgeTrack.insert(id, t);
    }
    QSet<qint64> boundaries;
    for (const auto& exit : layout.exits) {
        if (exit.enabled) boundaries.insert(exit.nodeId);
    }
    const auto byLoss = [&](const MainlinePath& a, const MainlinePath& b) {
        if (a.loss != b.loss) return a.loss < b.loss;
        return layout.edges[a.incoming].id < layout.edges[b.incoming].id;
    };
    auto traceFromExit = [&](qint64 start) {
        constexpr int beamWidth = 8;
        QVector<MainlinePath> active(1), finished;
        active[0].node = start;
        active[0].route.nodeIds.insert(start);
        active[0].route.chordNodeUV.append(nodeUV.value(start));
        active[0].route.elevations.append(nodeMap.value(start).z);
        for (int step = 0; step < 240 && !active.isEmpty(); ++step) {
            QVector<MainlinePath> next;
            for (const auto& path : std::as_const(active)) {
                const auto cur = path.node;
                const bool first = path.incoming < 0;
                const auto inTan = first ? QPointF() : -fullEdgeDir(path.incoming, cur);
                const auto inChord = first ? QPointF() : fullChordDir(path.previous, cur);
                const auto before = next.size();
                for (int ei : fullAdj.value(cur)) {
                    const auto& edge = layout.edges[ei];
                    const auto target = edge.n0 == cur ? edge.n1 : edge.n0;
                    if (path.route.nodeIds.contains(target) || !nodeMap.contains(target)) continue;
                    if (!first && QPointF::dotProduct(inTan, fullEdgeDir(ei, cur)) < 0.5) continue;
                    const double align = first ? 1.0 : QPointF::dotProduct(inChord, fullChordDir(cur, target));
                    if (align < 0.85) continue;
                    MainlinePath branch = path;
                    branch.previous = cur;
                    branch.node = target;
                    branch.incoming = ei;
                    branch.loss += std::max(0.0, 1.0 - align);
                    branch.route.edgeIds.insert(edge.id);
                    branch.route.nodeIds.insert(target);
                    branch.route.chordNodeUV.append(nodeUV.value(target));
                    branch.route.elevations.append(nodeMap.value(target).z);
                    const int track = edgeTrack.value(edge.id, -1);
                    if (track >= 0) branch.tracks.insert(track);
                    next.append(std::move(branch));
                }
                if (!first && (next.size() == before || step == 239)) finished.append(path);
            }
            std::stable_sort(next.begin(), next.end(), byLoss);
            active.clear();
            for (auto& path : next) {
                if (boundaries.contains(path.node)) {
                    path.through = !path.tracks.isEmpty() &&
                        nodeUV.value(start).x() * nodeUV.value(path.node).x() < 0;
                    finished.append(std::move(path));
                } else if (active.size() < beamWidth) {
                    active.append(std::move(path));
                }
            }
        }
        std::stable_sort(finished.begin(), finished.end(), byLoss);
        return finished;
    };

    // Validate a through path from the far end independently. A truncated
    // trace can protect throat geometry but cannot confirm a shared single line.
    QHash<qint64, QVector<MainlinePath>> traces;
    for (qint64 id : std::as_const(boundaries)) traces.insert(id, traceFromExit(id));
    for (auto it = traces.begin(); it != traces.end(); ++it) {
        for (auto& path : it.value()) {
            if (!path.through) continue;
            const auto& reversePaths = traces.constFind(path.node).value();
            path.reversible = std::any_of(reversePaths.cbegin(), reversePaths.cend(), [&](const MainlinePath& other) {
                return other.node == it.key() && other.route.edgeIds == path.route.edgeIds;
            });
        }
        std::stable_sort(it->begin(), it->end(), [](const MainlinePath& a, const MainlinePath& b) {
            if (a.reversible != b.reversible) return a.reversible;
            return a.through > b.through;
        });
    }
    QVector<QVector<ThroatRouteResult>> corrArrMainlines(corrCount);
    QVector<QVector<ThroatRouteResult>> corrDepMainlines(corrCount);
    QVector<bool> corrIsDoubleTrack(corrCount, false);
    for (int ci = 0; ci < corrCount; ++ci) {
        const auto& entry = corrEntries[ci];
        auto targets = [&](bool arrival) {
            auto sel = selectCorridorTargetExits(layout, nodeMap, nodeUV, axis, entry.corridor,
                                                  arrival, leftHandRunning, trajectoryHints,
                                                  entry.physicalSegmentId);
            return sel.eastTargets + sel.westTargets;
        };
        // If the named line continues across the station, prefer traces ending at
        // the opposite physical leg in the correct travel direction.
        auto pathsFor = [&](qint64 id, bool arrival) {
            auto paths = traces.value(id);
            QSet<qint64> goals;
            for (const auto& pair : visits->first().lineConnections) {
                if (pair.section('|',0,0) != entry.physicalSegmentId) continue;
                const auto peer = pair.section('|',1,1);
                if (peer.isEmpty()) continue;
                if (trajectoryHints) {
                    const auto hint = trajectoryHints->value("seg:" + peer);
                    goals.unite(arrival ? hint.depExitNodeIds : hint.arrExitNodeIds);
                }
            }
            if (!goals.isEmpty()) {
                const auto matches = [&](const MainlinePath& p) { return p.reversible && goals.contains(p.node); };
                if (std::any_of(paths.cbegin(), paths.cend(), matches))
                    paths.removeIf([&](const MainlinePath& p){ return !matches(p); });
                else if (outStats) {
                    MainlineView direction;
                    direction.arrival = arrival;
                    direction.corridor = entry.corridor;
                    direction.segment = entry.physicalSegmentId;
                    if (!stationRules || !stationRules->noThroughMainline.contains(direction.key()))
                        outStats->review.append(entry.corridor + i18n::tr(" 未验证贯通出口", " unverified through exit"));
                }
            }
            return paths;
        };
        const auto arrivals = targets(true);
        const auto departures = targets(false);
        if (arrivals.size() == 1 && arrivals == departures) {
            const auto paths = pathsFor(*arrivals.cbegin(), true);
            if (paths.isEmpty() || !paths.first().reversible || paths.first().tracks.size() != 1) continue;
            const bool ambiguous = std::any_of(paths.cbegin() + 1, paths.cend(), [&](const MainlinePath& path) {
                return path.reversible && path.tracks != paths.first().tracks &&
                       std::abs(path.loss - paths.first().loss) < 1e-6;
            });
            if (!ambiguous) {
                corrArrMainlines[ci].append(paths.first().route);
                corrDepMainlines[ci].append(paths.first().route);
            }
            continue;
        }
        const auto onlyArr = arrivals - departures;
        const auto onlyDep = departures - arrivals;
        if (onlyArr.isEmpty() || onlyDep.isEmpty()) continue;
        corrIsDoubleTrack[ci] = true;
        // Only pair an unambiguous pair of exits. Never infer adjacent pairs
        // across parallel physical segments (including outer running lines).
        if (onlyArr.size() == 1 && onlyDep.size() == 1) {
            const auto a = pathsFor(*onlyArr.cbegin(), true);
            const auto d = pathsFor(*onlyDep.cbegin(), false);
            double best = std::numeric_limits<double>::infinity();
            for (const auto& x : a) {
                if (!x.reversible || x.tracks.size() != 1) continue;
                for (const auto& y : d) {
                    if (!y.reversible || y.tracks.size() != 1 || x.tracks.intersects(y.tracks) ||
                        throatRoutesPhysicallyConflict(x.route, y.route)) continue;
                    if (x.loss + y.loss >= best) continue;
                    best = x.loss + y.loss;
                    corrArrMainlines[ci] = {x.route};
                    corrDepMainlines[ci] = {y.route};
                }
            }
            if (std::isfinite(best)) continue;
        }
        auto collect = [&](const QSet<qint64>& ids, QVector<ThroatRouteResult>& lines) {
            for (auto id : ids) {
                const auto paths = traces.value(id);
                if (!paths.isEmpty()) lines.append(paths.first().route);
            }
        };
        collect(onlyArr, corrArrMainlines[ci]);
        collect(onlyDep, corrDepMainlines[ci]);
    }

    // A curved turnout may follow a slow platform while the adjacent fast
    // pair continues through. Require evidence from both ends of the same line.
    QHash<qint64, double> edgeSpeed;
    for (const auto& edge : layout.edges) edgeSpeed.insert(edge.id, edge.speedKmh);
    QVector<double> speed(trackCount, 0.0);
    for (int t = 0; t < trackCount; ++t) {
        if (allTracks[t].edgeIds.isEmpty()) continue;
        speed[t] = std::numeric_limits<double>::infinity();
        for (auto id : allTracks[t].edgeIds) speed[t] = std::min(speed[t], edgeSpeed.value(id));
    }
    for (int ac = 0; ac < corrCount; ++ac) for (int dc = 0; dc < corrCount; ++dc) {
        if (ac == dc || !corrIsDoubleTrack[ac] || !corrIsDoubleTrack[dc]) continue;
        const QString pair = corrEntries[ac].physicalSegmentId + "|" + corrEntries[dc].physicalSegmentId + "|";
        const auto& links = visits->first().lineConnections;
        if (!std::any_of(links.cbegin(), links.cend(), [&](const auto& link){ return link.startsWith(pair); })) continue;
        auto& in = corrArrMainlines[ac];
        auto& out = corrDepMainlines[dc];
        if (in.size()!=1 || out.size()!=1) continue;
        int old = -1;
        for (int t=0; t<trackCount; ++t) if (in.first().edgeIds.intersects(allTracks[t].edgeIds) &&
            out.first().edgeIds.intersects(allTracks[t].edgeIds)) {
            if (old >= 0) { old = -1; break; }
            old = t;
        }
        if (old < 0 || speed[old] <= 0 || allTracks[old].isPassThroughMainline) continue;
        const auto& oldIn = routeTable[rtIndex(ac,1,old)];
        const auto& oldOut = routeTable[rtIndex(dc,0,old)];
        if (oldIn.isEmpty() || oldOut.isEmpty()) continue;
        int candidate = -1;
        for (int t=0; t<trackCount; ++t) {
            const auto& tk = allTracks[t];
            if (!tk.isPassThroughMainline || speed[t] < 1.5 * speed[old]) continue;
            const auto usedByOpposite = [&](const auto& routes) {
                return std::any_of(routes.cbegin(), routes.cend(), [&](const auto& r){ return r.edgeIds.intersects(tk.edgeIds); });
            };
            if (usedByOpposite(corrDepMainlines[ac]) || usedByOpposite(corrArrMainlines[dc])) continue;
            const auto& a = routeTable[rtIndex(ac,1,t)];
            const auto& d = routeTable[rtIndex(dc,0,t)];
            if (a.isEmpty() || d.isEmpty() || a.first().east == d.first().east ||
                a.first().edgeIds.intersects(d.first().edgeIds)) continue;
            if (a.first().divergingSwitchCount + d.first().divergingSwitchCount >=
                oldIn.first().divergingSwitchCount + oldOut.first().divergingSwitchCount ||
                a.first().zigzagM + d.first().zigzagM > oldIn.first().zigzagM + oldOut.first().zigzagM ||
                a.first().lengthM + d.first().lengthM > oldIn.first().lengthM + oldOut.first().lengthM) continue;
            if (candidate >= 0) { candidate = -1; break; }
            candidate = t;
        }
        if (candidate < 0) continue;
        auto throat = [&](int ci, int arr) {
            auto route = routeTable[rtIndex(ci,arr,candidate)].first();
            route.edgeIds.unite(allTracks[candidate].edgeIds);
            if (!arr) std::reverse(route.orderedScenePath.begin(), route.orderedScenePath.end());
            return route;
        };
        in = {throat(ac,1)};
        out = {throat(dc,0)};
    }
    QVector<bool> trackIsMainline(trackCount, false);
    QVector<QSet<int>> corrArrMainlineTracks(corrCount);
    QVector<QSet<int>> corrDepMainlineTracks(corrCount);
    for (int t = 0; t < trackCount; ++t) {
        if (allTracks[t].isPassThroughMainline) {
            trackIsMainline[t] = true;
        }
    }
    for (int ci = 0; ci < corrCount; ++ci) {
        auto skelsHitTrack = [&](const QVector<ThroatRouteResult>& skels, int t) -> bool {
            for (const auto& ml : skels) {
                for (qint64 eid : allTracks[t].edgeIds) {
                    if (ml.edgeIds.contains(eid)) return true;
                }
            }
            return false;
        };
        QSet<int> arrHits;
        QSet<int> depHits;
        for (int t = 0; t < trackCount; ++t) {
            if (skelsHitTrack(corrArrMainlines[ci], t)) arrHits.insert(t);
            if (skelsHitTrack(corrDepMainlines[ci], t)) depHits.insert(t);
        }
        // Anti-curve-drift guard: a double-track corridor's arrival and departure mainlines
        // cannot both go straight through the exact same single platform (happens on curved
        // throats like Tongxiang west / Wuxi Nanxun where tangent-straight branches drift onto
        // one siding). Keep throat skeletons for slotCutsOppMain, but discard the ambiguous
        // platform mainline tags so sidings are not falsely penalized.
        const bool sameSinglePlatform = (corrIsDoubleTrack[ci] && arrHits.size() == 1 && arrHits == depHits &&
                                         !allTracks[*arrHits.cbegin()].isPassThroughMainline);
        if (sameSinglePlatform) { arrHits.clear(); depHits.clear(); }

        corrArrMainlineTracks[ci] = arrHits;
        corrDepMainlineTracks[ci] = depHits;
        for (int arr : {0, 1}) {
            auto& hits = arr ? corrArrMainlineTracks[ci] : corrDepMainlineTracks[ci];
            auto& skeletons = arr ? corrArrMainlines[ci] : corrDepMainlines[ci];
            MainlineView view;
            view.arrival = arr != 0;
            view.corridor = corrEntries[ci].corridor;
            view.segment = corrEntries[ci].physicalSegmentId;
            for (int t = 0; t < trackCount; ++t) {
                if (!routeTable[rtIndex(ci, arr, t)].isEmpty()) view.reachable.append(allTracks[t].trackIdx1Based);
            }
            const int manual = stationRules ? stationRules->mainlineTracks.value(view.key()) : 0;
            view.manual = manual != 0;
            if (stationRules && stationRules->noThroughMainline.contains(view.key())) {
                // Remove only this direction's preference and static cut penalty.
                // Keep reachable tracks, physical conflicts and through locks intact.
                hits.clear();
                skeletons.clear();
            } else if (manual) {
                int slot = -1;
                for (int t = 0; t < trackCount; ++t) if (allTracks[t].trackIdx1Based == manual) slot = t;
                if (slot < 0 || !view.reachable.contains(manual)) {
                    if (errorMessage) *errorMessage = i18n::tr("%1 %2 指定正线 %3 不可达，请重设正线",
                                                               "%1 %2 assigned mainline %3 is unreachable; please reconfigure.")
                        .arg(layout.name, view.corridor).arg(trackDisplayNumber(manual));
                    return false;
                }
                hits = {slot};
                skeletons = {routeTable[rtIndex(ci, arr, slot)].first()};
            }
            for (int t : hits) {
                trackIsMainline[t] = true;
                view.selected.append(allTracks[t].trackIdx1Based);
            }
            std::sort(view.selected.begin(), view.selected.end());
            for (const auto& route : std::as_const(skeletons)) {
                view.lines.append(!route.orderedScenePath.isEmpty() ? route.orderedScenePath : route.chordNodeUV);
            }
            if (outStats) outStats->mainlines.append(view);
        }
        if (corrIsDoubleTrack[ci] && stationRules && !stationRules->mainlineTracks.isEmpty() &&
            corrArrMainlineTracks[ci].intersects(corrDepMainlineTracks[ci])) {
            MainlineView key;
            key.corridor = corrEntries[ci].corridor;
            key.segment = corrEntries[ci].physicalSegmentId;
            const bool customDep = stationRules->mainlineTracks.contains(key.key());
            key.arrival = true;
            if (customDep || stationRules->mainlineTracks.contains(key.key())) {
                if (errorMessage) *errorMessage = i18n::tr("%1 双线进出正线不能指定同一股道",
                                                           "%1 double-track arrival and departure mainlines cannot share the same track").arg(key.corridor);
                return false;
            }
        }
    }

    // Precompute whether each candidate route cuts across its corridor's opposing mainline
    const int totalSlots = corrCount * 2 * trackCount * kMaxCand;
    auto slotOf = [&](int ci, int arr, int t, int rank) -> int {
        return rtIndex(ci, arr, t) * kMaxCand + rank;
    };
    QVector<bool> slotCutsOppMain(totalSlots, false);
    for (int ci = 0; ci < corrCount; ++ci) {
        if (!corrIsDoubleTrack[ci]) continue;
        for (int arr = 0; arr < 2; ++arr) {
            const auto& oppMain = (arr == 1) ? corrDepMainlines[ci] : corrArrMainlines[ci];
            for (int t = 0; t < trackCount; ++t) {
                const auto& cands = routeTable[rtIndex(ci, arr, t)];
                for (int r = 0; r < cands.size(); ++r) {
                    bool cuts = false;
                    for (const auto& ml : oppMain) {
                        if (throatRoutesPhysicallyConflict(cands[r], ml)) {
                            cuts = true;
                            break;
                        }
                    }
                    slotCutsOppMain[slotOf(ci, arr, t, r)] = cuts;
                }
            }
        }
    }

    // Precompute each (ci, arr, t)'s natural preferred rank (prefer non-cutting route with minimal diverging switches)
    // so routes that simply avoid cutting the opposing mainline are NOT falsely labeled as "detour".
    QVector<int> naturalRankTable(corrCount * 2 * trackCount, 0);
    for (int ci = 0; ci < corrCount; ++ci) {
        for (int arr = 0; arr < 2; ++arr) {
            for (int t = 0; t < trackCount; ++t) {
                const int rti = rtIndex(ci, arr, t);
                const auto& cands = routeTable[rti];
                if (cands.isEmpty()) continue;
                int bestR = 0;
                double bestNatCost = 1e18;
                for (int r = 0; r < cands.size(); ++r) {
                    const double nc = (slotCutsOppMain[slotOf(ci, arr, t, r)] ? 5000.0 : 0.0)
                                    + 20.0 * cands[r].divergingSwitchCount
                                    + 0.01 * cands[r].routeScore;
                    if (nc < bestNatCost) {
                        bestNatCost = nc;
                        bestR = r;
                    }
                }
                naturalRankTable[rti] = bestR;
            }
        }
    }

    // Verify every visit has at least one reachable track for both arrival & departure.
    // Stopping trains are strictly restricted to official platforms (!isPassThroughMainline);
    // non-stop pass-through trains (isPassThrough) may use pass-through mainlines or platforms.
    QVector<QVector<int>> allowedTracks(n);
    for (int i = 0; i < n; ++i) {
        const bool isPass = (*visits)[i].isPassThrough;
        const QString& targetStationId = (*visits)[i].targetStationId;
        if (!isPass && (!layout.hasPlatformIndices() || (layout.isMerged() && targetStationId.isEmpty()))) {
            if (errorMessage) *errorMessage = i18n::tr("%1 %2 缺少真实站台编号或合并站来源",
                                                       "%1 %2 is missing real platform indices or merged-station source").arg(layout.name, visits->at(i).trainName);
            return false;
        }
        for (int t = 0; t < trackCount; ++t) {
            if (fixedTracks && !isPass && allTracks[t].trackIdx1Based != visits->at(i).assignedTrack) continue;
            if (!isPass && allTracks[t].isPassThroughMainline) continue;
            // Stopping trains use their source station's platform pool. All
            // sources share the same route table and physical conflict matrix.
            if (!isPass && layout.isMerged() && !targetStationId.isEmpty() &&
                allTracks[t].ownerStationId != targetStationId) {
                continue;
            }
            if (!routeTable[rtIndex(visitArrCorr[i], 1, t)].isEmpty() &&
                !routeTable[rtIndex(visitDepCorr[i], 0, t)].isEmpty()) {
                allowedTracks[i].push_back(t);
            }
        }
        if (allowedTracks[i].isEmpty()) {
            if (errorMessage) {
                *errorMessage = i18n::tr("车站「%1」车次 %2（%3 → %4）找不到同时可达进/出站方向的站台进路，请检查站场扫描出口名称。",
                                         "Station \"%1\" train %2 (%3 → %4) has no track reachable from both arrival and departure exits. Check station yard exits.")
                                    .arg(layout.name, (*visits)[i].trainName,
                                         corrEntries[visitArrCorr[i]].corridor,
                                         corrEntries[visitDepCorr[i]].corridor);
            }
            return false;
        }
    }

    // Reserve a continuous pair of routes before considering timetable congestion.
    QVector<int> lockedAr(n, -1), lockedDr(n, -1);
    QVector<QSet<int>> yieldTracks(n);
    QMap<QString, ThroughMovement> movements;
    QStringList review;
    QStringList exitEvidence;
    if (trajectoryHints) for (auto it = trajectoryHints->cbegin(); it != trajectoryHints->cend(); ++it) {
        for (auto id : it->arrExitNodeIds) exitEvidence.append(it.key()+"/A/"+QString::number(id));
        for (auto id : it->depExitNodeIds) exitEvidence.append(it.key()+"/D/"+QString::number(id));
    }
    exitEvidence.sort();
    const auto signature = QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(layout.toJson()).toJson(QJsonDocument::Compact) + QByteArray::number(leftHandRunning) +
        visits->first().lineConnections.join("\n").toUtf8() + exitEvidence.join("\n").toUtf8(), QCryptographicHash::Sha256).toHex());
    QStringList movementsToCheck;
    for (const auto& v : std::as_const(*visits)) if (v.isPassThrough) {
        movementsToCheck.append(v.arrPhysicalSegmentId + "|" + v.depPhysicalSegmentId + "|" +
                                v.effectiveArrCorridor() + "|" + v.effectiveDepCorridor());
    }
    movementsToCheck.removeDuplicates();
    movementsToCheck.sort();
    if (outStats) outStats->signature = signature + "/" + QString::fromLatin1(QCryptographicHash::hash(
        movementsToCheck.join("\n").toUtf8(), QCryptographicHash::Sha256).toHex());
    const auto mode = stationRules ? stationRules->throughMode : ThroughMode::Automatic;
    if (mode != ThroughMode::Automatic && !stationRules->trackSignature.isEmpty() && stationRules->trackSignature != signature &&
        !stationRules->throughTracks.isEmpty()) {
        if (errorMessage) *errorMessage = i18n::tr("%1 配线或行车侧已变化，请重新核对通过股道",
                                                   "%1 yard layout or running side changed; please review pass-through tracks").arg(layout.name);
        return false;
    }
    for (int i = 0; i < n; ++i) {
        const auto& v = visits->at(i);
        if (!v.isPassThrough) continue;
        const int ac = visitArrCorr[i], dc = visitDepCorr[i];
        const auto& a = corrEntries[ac];
        const auto& d = corrEntries[dc];
        const auto key = (a.physicalSegmentId.isEmpty() ? a.corridor : a.physicalSegmentId) + "|" +
                         (d.physicalSegmentId.isEmpty() ? d.corridor : d.physicalSegmentId);
        auto& info = movements[key];
        info.key = key;
        info.label = a.corridor + QStringLiteral(" → ") + d.corridor;
        info.line = v.arrNamedCorridor == v.depNamedCorridor ? v.arrNamedCorridor :
                    v.arrNamedCorridor + QStringLiteral(" → ") + v.depNamedCorridor;
        struct Option { int t, ar, dr; std::tuple<int,int,int,double> score; };
        QVector<Option> options;
        for (int t : allowedTracks[i]) {
            const auto& arrivals = routeTable[rtIndex(ac,1,t)];
            const auto& departures = routeTable[rtIndex(dc,0,t)];
            const int hits = int(corrArrMainlineTracks[ac].contains(t)) + int(corrDepMainlineTracks[dc].contains(t));
            const bool bare = allTracks[t].isPassThroughMainline;
            for (int ar=0; ar<arrivals.size(); ++ar) for (int dr=0; dr<departures.size(); ++dr) {
                const auto& x = arrivals[ar];
                const auto& y = departures[dr];
                if (x.east == y.east || x.edgeIds.intersects(y.edgeIds)) continue;
                const auto side = x.east ? QStringLiteral("RL") : QStringLiteral("LR");
                if (info.side.isEmpty()) info.side = side;
                if (info.side != side) info.side = QStringLiteral("mixed");
                const int id = allTracks[t].trackIdx1Based;
                if (!info.reachable.contains(id)) info.reachable.append(id);
                const int div = x.divergingSwitchCount + y.divergingSwitchCount;
                const int cuts = int(slotCutsOppMain[slotOf(ac,1,t,ar)]) + int(slotCutsOppMain[slotOf(dc,0,t,dr)]);
                // Compare direction before any numeric costs. A bare siding must
                // never displace a confirmed platform mainline just to free a berth.
                options.append({t, ar, dr, {2 - hits, div, cuts, x.routeScore + y.routeScore + (bare ? 0.0 : 100.0)}});
            }
        }
        int requested = 0;
        if (mode == ThroughMode::StationWide) {
            requested = stationRules->throughTracks.value(info.side);
            if (info.side == "mixed" || !requested) {
                if (errorMessage) *errorMessage = i18n::tr("%1 · %2 全站指定需要明确所有通过方向，请补齐股道或改用按方向指定。",
                                                           "%1 · %2 station-wide mode requires all pass-through directions to be specified. Fill all tracks or switch to per-movement mode.")
                    .arg(layout.name, info.label);
                return false;
            }
        } else if (mode == ThroughMode::PerMovement) {
            requested = stationRules->throughTracks.value(key);
        }
        const int lock = stationRules ? stationRules->lockedVisitTracks.value(makeVisitLockKey(v)) : 0;
        const int forced = requested ? requested : lock;
        const Option* best = nullptr;
        for (const auto& option : std::as_const(options)) {
            const int id = allTracks[option.t].trackIdx1Based;
            if ((forced && id != forced) || (lock && id != lock)) continue;
            if (fixedTracks && id != v.assignedTrack) continue;
            if (!best || option.score < best->score) best = &option;
        }
        if (!best) {
            if (errorMessage) *errorMessage = i18n::tr("%1 %2（%3）无贯通路径，指定股道 %4、单车锁 %5。请核对方向与站细。",
                                                       "%1 %2 (%3) has no through path (assigned track %4, train lock %5). Check direction and station rules.")
                .arg(layout.name, v.trainName, info.label).arg(trackDisplayNumber(requested)).arg(trackDisplayNumber(lock));
            if (outStats) outStats->movements = movements.values();
            return false;
        }
        const int t = best->t;
        info.selected = allTracks[t].trackIdx1Based;
        if (!forced && (!corrArrMainlineTracks[ac].contains(t) || !corrDepMainlineTracks[dc].contains(t))) {
            review.append(i18n::tr("%1 · %2 道，需确认直通条件", "%1 · Track %2 (confirm pass-through)").arg(info.label).arg(trackDisplayNumber(info.selected)));
        }
        allowedTracks[i] = {t};
        lockedAr[i] = best->ar;
        lockedDr[i] = best->dr;
    }
    if (outStats) {
        outStats->movements = movements.values();
        outStats->review.append(review);
        outStats->review.removeDuplicates();
        if (stationRules && !stationRules->confirmedSignature.isEmpty()) {
            if (stationRules->confirmedSignature == outStats->signature) outStats->review.clear();
            else outStats->review.append(i18n::tr("配线或通过方向已变化，请重新确认", "Yard layout or pass-through movements changed; please re-confirm"));
        }
    }
    for (int i=0; i<n; ++i) {
        const auto& v = visits->at(i);
        if (v.isPassThrough) continue;
        for (int j=0; j<n; ++j) if (lockedAr[j] >= 0 &&
            cyclicPlatformMinGapSec(v.arrSec, v.durSec, visits->at(j).arrSec, 0) < headwaySec + throatOccSec)
            yieldTracks[i].insert(allowedTracks[j].first());
    }

    // 2c. Apply per-station custom rules ("站细") and per-visit manual track locks.
    QVector<QSet<int>> preferredTrackSlots(n);
    if (stationRules && !stationRules->isEmpty()) {
        auto normDir = [](QString s) -> QString {
            s = s.trimmed();
            if (s.endsWith(QStringLiteral("站")) && s.size() > 1) s.chop(1);
            if (s.endsWith(QStringLiteral("货场")) && s.size() > 2) s.chop(2);
            return s;
        };
        QHash<int, int> trackIdToSlot;
        for (int t = 0; t < trackCount; ++t) {
            trackIdToSlot.insert(allTracks[t].trackIdx1Based, t);
        }

        for (int i = 0; i < n; ++i) {
            const auto& v = (*visits)[i];
            const QString lockKey = makeVisitLockKey(v);
            if (stationRules->lockedVisitTracks.contains(lockKey)) {
                const int lockedTrackId = stationRules->lockedVisitTracks.value(lockKey);
                const int lockedSlot = trackIdToSlot.value(lockedTrackId, -1);
                if (lockedSlot < 0 || !allowedTracks[i].contains(lockedSlot)) {
                    if (errorMessage) {
                        const QString tkLabel = lockedTrackId > 0
                                                    ? i18n::tr("%1站台", "Platform %1").arg(lockedTrackId)
                                                    : i18n::tr("%1道", "Track %1").arg(trackDisplayNumber(lockedTrackId));
                        *errorMessage = i18n::tr("车站「%1」车次 %2（%3 → %4）手动锁定的 %5 无法连通进/出站方向，请解除锁定或更换股道。",
                                                 "Station \"%1\" train %2 (%3 → %4): manually locked %5 cannot connect arrival/departure exits. Unlock or pick another track.")
                                            .arg(layout.name, v.trainName,
                                                 corrEntries[visitArrCorr[i]].corridor,
                                                 corrEntries[visitDepCorr[i]].corridor,
                                                 tkLabel);
                    }
                    return false;
                }
                allowedTracks[i] = QVector<int>{lockedSlot};
            }

            const QString vArrNorm = normDir(v.effectiveArrCorridor());
            const QString vDepNorm = normDir(v.effectiveDepCorridor());
            for (const auto& rule : stationRules->rules) {
                if (rule.trackIndices.isEmpty()) continue;
                if (rule.trainFilter == 1 && !v.isPassThrough) continue;
                if (rule.trainFilter == 2 && v.isPassThrough) continue;
                if (!rule.arrCorridor.trimmed().isEmpty() && normDir(rule.arrCorridor) != vArrNorm) {
                    continue;
                }
                if (!rule.depCorridor.trimmed().isEmpty() && normDir(rule.depCorridor) != vDepNorm) {
                    continue;
                }

                QSet<int> ruleSlots;
                for (int tkId : rule.trackIndices) {
                    if (trackIdToSlot.contains(tkId)) {
                        ruleSlots.insert(trackIdToSlot.value(tkId));
                    }
                }
                if (rule.action == 0) {
                    // Prefer
                    preferredTrackSlots[i].unite(ruleSlots);
                } else if (rule.action == 1) {
                    // Restrict (only)
                    QVector<int> filtered;
                    for (int t : allowedTracks[i]) {
                        if (ruleSlots.contains(t)) filtered.push_back(t);
                    }
                    allowedTracks[i] = std::move(filtered);
                } else if (rule.action == 2) {
                    // Forbid
                    QVector<int> filtered;
                    for (int t : allowedTracks[i]) {
                        if (!ruleSlots.contains(t)) filtered.push_back(t);
                    }
                    allowedTracks[i] = std::move(filtered);
                }

                if (allowedTracks[i].isEmpty()) {
                    if (errorMessage) {
                        *errorMessage = QStringLiteral("车站「%1」站细规则导致车次 %2（%3 → %4）没有可用股道，请检查「仅限/禁止」规则。")
                                            .arg(layout.name, v.trainName,
                                                 corrEntries[visitArrCorr[i]].corridor,
                                                 corrEntries[visitDepCorr[i]].corridor);
                    }
                    return false;
                }
            }
        }
    }

    // 3. Precompute physical conflict matrix across all candidate route slots
    QVector<bool> conflictMat(totalSlots * totalSlots, false);
    for (int ci1 = 0; ci1 < corrCount; ++ci1) {
        for (int arr1 = 0; arr1 < 2; ++arr1) {
            for (int t1 = 0; t1 < trackCount; ++t1) {
                const auto& l1 = routeTable[rtIndex(ci1, arr1, t1)];
                for (int r1 = 0; r1 < l1.size(); ++r1) {
                    const int s1 = slotOf(ci1, arr1, t1, r1);
                    for (int ci2 = 0; ci2 < corrCount; ++ci2) {
                        for (int arr2 = 0; arr2 < 2; ++arr2) {
                            for (int t2 = 0; t2 < trackCount; ++t2) {
                                const auto& l2 = routeTable[rtIndex(ci2, arr2, t2)];
                                for (int r2 = 0; r2 < l2.size(); ++r2) {
                                    const int s2 = slotOf(ci2, arr2, t2, r2);
                                    if (s2 < s1) continue;
                                    const bool c = throatRoutesPhysicallyConflict(l1[r1], l2[r2]);
                                    conflictMat[s1 * totalSlots + s2] = c;
                                    conflictMat[s2 * totalSlots + s1] = c;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    auto routesConflict = [&](int ci1, int arr1, int t1, int r1,
                              int ci2, int arr2, int t2, int r2) -> bool {
        if (r1 >= routeTable[rtIndex(ci1, arr1, t1)].size() ||
            r2 >= routeTable[rtIndex(ci2, arr2, t2)].size()) {
            return true;
        }
        return conflictMat[slotOf(ci1, arr1, t1, r1) * totalSlots + slotOf(ci2, arr2, t2, r2)];
    };

    // 4. Plan B Elastic Compression & Multi-Vehicle Conflict-Cluster Solver:
    //    - Priority 1: Locally compress same-platform headway down to hardMinHeadway (15s) ONLY for
    //      specific train pairs when doing so eliminates a throat conflict (penalty 2e4 < throat 1e5).
    //    - Priority 2: If throat conflicts still remain after multi-start + conflict-cluster LNS,
    //      drop throat margin M -> 0, then step down throat occupancy D (-5s steps to >= 20s).
    //    - Every platform/throat compression is explicitly recorded in outStats->compressionNotes.
    const int hardMinHeadway = std::max(0, std::min(headwaySec, 15));

    auto samePhysicalTrack = [&](int a,int b) {
        if (a==b) return true;
        if (a<0 || b<0 || a>=allTracks.size() || b>=allTracks.size()) return false;
        return allTracks[a].edgeIds.intersects(allTracks[b].edgeIds);
    };
    QVector<QVector<bool>> sameTrackHardForb(n, QVector<bool>(n, false));
    QVector<QVector<int>> sameTrackSoftGap(n, QVector<int>(n, -1));  // >=0 means compressed [hardMinHeadway, headwaySec)
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            const int gap = cyclicPlatformMinGapSec((*visits)[i].arrSec, (*visits)[i].durSec,
                                                    (*visits)[j].arrSec, (*visits)[j].durSec);
            if (gap < hardMinHeadway) {
                sameTrackHardForb[i][j] = true;
                sameTrackHardForb[j][i] = true;
            } else if (gap < headwaySec) {
                sameTrackSoftGap[i][j] = gap;
                sameTrackSoftGap[j][i] = gap;
            }
        }
    }

    struct OverlapLink {
        int myArr = 0;
        int otherIdx = -1;
        int otherArr = 0;
    };

    struct SolvePassOutput {
        QVector<int> trackSol;
        QVector<int> arrSol;
        QVector<int> depSol;
        QVector<QVector<OverlapLink>> links;
        int hard = 0;
        int physConflicts = 0;
        int timetableExitConflicts = 0;
        QStringList timetableExitNotes;
        int usedThroatOccSec = 40;
        int usedThroatMarginSec = 5;
        double totalScore = 1e18;
    };

    auto arrivalProtection = [&](int i, double current) {
        const auto& v = visits->at(i);
        if (!v.isPassThrough) return current;
        return std::max(current, double(fixedTracks ? std::max(throatOccSec, v.protectedArrivalSec) : throatOccSec));
    };
    auto solveWithThroatParams = [&](int curThroatOcc, int curThroatMargin) -> SolvePassOutput {
        SolvePassOutput out;
        out.usedThroatOccSec = curThroatOcc;
        out.usedThroatMarginSec = curThroatMargin;
        out.links.resize(n);

        const double D = static_cast<double>(std::max(10, curThroatOcc));
        const double DpassDep = (passDepOccSec > 0) ? std::min(D, static_cast<double>(passDepOccSec)) : D;
        const double M = static_cast<double>(std::max(0, curThroatMargin));
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                for (int a1 = 0; a1 < 2; ++a1) {
                    const double t1 = static_cast<double>(a1 ? (*visits)[i].arrSec : (*visits)[i].depSec);
                    const double depD1 = (*visits)[i].isPassThrough ? DpassDep : D;
                    const double s1 = t1 - (a1 ? arrivalProtection(i, D) : M);
                    const double e1 = t1 + (a1 ? M : depD1);
                    const int c1 = a1 ? visitArrCorr[i] : visitDepCorr[i];
                    for (int a2 = 0; a2 < 2; ++a2) {
                        const double t2 = static_cast<double>(a2 ? (*visits)[j].arrSec : (*visits)[j].depSec);
                        const double depD2 = (*visits)[j].isPassThrough ? DpassDep : D;
                        const double s2 = t2 - (a2 ? arrivalProtection(j, D) : M);
                        const double e2 = t2 + (a2 ? M : depD2);
                        const int c2 = a2 ? visitArrCorr[j] : visitDepCorr[j];
                        if (!cyclicIntervalsOverlapStrict(s1, e1, s2, e2)) continue;
                        if (c1 == c2 && a1 == a2) {
                            ++out.timetableExitConflicts;
                            out.timetableExitNotes.push_back(
                                i18n::tr("%1(%2) 与 %3(%4) 同方向(%5)时刻表间隔不足 %6s",
                     "%1(%2) & %3(%4) same-direction (%5) headway < %6s")
                                    .arg((*visits)[i].trainName, formatCyclicSec(static_cast<int>(t1)),
                                         (*visits)[j].trainName, formatCyclicSec(static_cast<int>(t2)),
                                         corrEntries[c1].corridor)
                                    .arg(curThroatOcc));
                        } else {
                            out.links[i].push_back(OverlapLink{a1, j, a2});
                            out.links[j].push_back(OverlapLink{a2, i, a1});
                        }
                    }
                }
            }
        }

        const auto& solvableLinks = out.links;

        QVector<int> order(n);
        for (int i = 0; i < n; ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            if (allowedTracks[a].size() != allowedTracks[b].size()) {
                return allowedTracks[a].size() < allowedTracks[b].size();
            }
            if (solvableLinks[a].size() != solvableLinks[b].size()) {
                return solvableLinks[a].size() > solvableLinks[b].size();
            }
            return (*visits)[a].durSec > (*visits)[b].durSec;
        });

        QVector<int> assignTrack(n, -1);
        QVector<int> assignArrR(n, 0);
        QVector<int> assignDepR(n, 0);
        QVector<int> trackUsage(trackCount, 0);

        auto computeMainlinePen = [&](int vi, int t) -> double {
            const int ac = visitArrCorr[vi];
            const int dc = visitDepCorr[vi];
            const bool hitArrMain = corrArrMainlineTracks[ac].contains(t);
            const bool hitDepMain = corrDepMainlineTracks[dc].contains(t);
            if ((*visits)[vi].isPassThrough) {
                // Core principle: non-stop pass-through trains MUST use their own directional
                // straight-through mainline (e.g. Zhenjiang platform 6 one way, platform 7 the other).
                if (hitArrMain && hitDepMain) {
                    return allTracks[t].isPassThroughMainline ? 0.0 : 50.0;
                }
                if (hitArrMain || hitDepMain) {
                    return allTracks[t].isPassThroughMainline ? 150.0 : 300.0;
                }
                if (allTracks[t].isPassThroughMainline) {
                    return 500.0;
                }
                if (trackIsMainline[t]) {
                    // Wrong-direction or other-corridor mainline
                    return 12000.0;
                }
                // Pass-through train pushed onto a siding: heavily penalized (> stopping mainline 1200
                // and > single/double opposing cut 5000..10000) so stopping trains yield the mainline.
                return 15000.0;
            }
            // Stopping train: strongly prefer same-side sidings over occupying through mainlines.
            if (!trackIsMainline[t]) return 0.0;
            return yieldTracks[vi].contains(t) ? 1200.0 : 0.0;
        };

        auto computeRulePrefPen = [&](int vi, int t) -> double {
            if (preferredTrackSlots[vi].isEmpty()) return 0.0;
            // Stronger than pass-through mainline (15000) & opposing cut (10000) so station rules
            // take effect cleanly when conflict-free, yet weaker than platform compression (20000)
            // and physical throat conflict (1e5) so conflicts can still be avoided safely.
            return preferredTrackSlots[vi].contains(t) ? 0.0 : 16000.0;
        };

        auto evalChoice = [&](int vi, int t, int ar, int dr) -> double {
            if (lockedAr[vi] >= 0 && (ar != lockedAr[vi] || dr != lockedDr[vi])) return 1e30;
            int platHardConf = 0;
            double platSoftPen = 0.0;
            for (int j = 0; j < n; ++j) {
                if (j == vi || !samePhysicalTrack(assignTrack[j],t)) continue;
                if (sameTrackHardForb[vi][j]) {
                    ++platHardConf;
                } else if (sameTrackSoftGap[vi][j] >= 0) {
                    platSoftPen += 20000.0 + static_cast<double>(headwaySec - sameTrackSoftGap[vi][j]) * 100.0;
                }
            }
            int throatConf = 0;
            for (const auto& lk : solvableLinks[vi]) {
                if (assignTrack[lk.otherIdx] < 0) continue;
                const int myC = lk.myArr ? visitArrCorr[vi] : visitDepCorr[vi];
                const int myR = lk.myArr ? ar : dr;
                const int otC = lk.otherArr ? visitArrCorr[lk.otherIdx] : visitDepCorr[lk.otherIdx];
                const int otR = lk.otherArr ? assignArrR[lk.otherIdx] : assignDepR[lk.otherIdx];
                if (routesConflict(myC, lk.myArr, t, myR, otC, lk.otherArr, assignTrack[lk.otherIdx], otR)) {
                    ++throatConf;
                }
            }
            const int arrRti = rtIndex(visitArrCorr[vi], 1, t);
            const int depRti = rtIndex(visitDepCorr[vi], 0, t);
            const auto& arrRoute = routeTable[arrRti][ar];
            const auto& depRoute = routeTable[depRti][dr];
            const int oppCuts = (slotCutsOppMain[slotOf(visitArrCorr[vi], 1, t, ar)] ? 1 : 0)
                              + (slotCutsOppMain[slotOf(visitDepCorr[vi], 0, t, dr)] ? 1 : 0);
            const double oppCutPen = oppCuts * 5000.0;
            const double mainlinePen = computeMainlinePen(vi, t);
            const double rulePrefPen = computeRulePrefPen(vi, t);
            const double divPen = 20.0 * (arrRoute.divergingSwitchCount + depRoute.divergingSwitchCount);
            const bool arrDet = (ar != naturalRankTable[arrRti]);
            const bool depDet = (dr != naturalRankTable[depRti]);
            const double detourPen = 30.0 * ((arrDet ? 1 : 0) + (depDet ? 1 : 0));
            const double newTrackPen = (trackUsage[t] == 0) ? 5.0 : 0.0;
            return platHardConf * 1e7 + throatConf * 1e5 + platSoftPen + rulePrefPen + oppCutPen + mainlinePen
                   + divPen + detourPen + newTrackPen
                   + 0.01 * (arrRoute.routeScore + depRoute.routeScore);
        };

        auto localSearchSubset = [&](const QVector<int>& subset, int maxPasses) {
            for (int pass = 0; pass < maxPasses; ++pass) {
                bool improved = false;
                for (int vi : subset) {
                    const int curT = assignTrack[vi];
                    const int curAr = assignArrR[vi];
                    const int curDr = assignDepR[vi];
                    if (curT < 0) continue;
                    trackUsage[curT]--;
                    const double curCost = evalChoice(vi, curT, curAr, curDr);
                    double bestCost = curCost;
                    int bestT = curT, bestAr = curAr, bestDr = curDr;

                    for (int t : allowedTracks[vi]) {
                        const int nAr = routeTable[rtIndex(visitArrCorr[vi], 1, t)].size();
                        const int nDr = routeTable[rtIndex(visitDepCorr[vi], 0, t)].size();
                        for (int ar = 0; ar < nAr; ++ar) {
                            for (int dr = 0; dr < nDr; ++dr) {
                                const double c = evalChoice(vi, t, ar, dr);
                                if (c < bestCost - 1e-6) {
                                    bestCost = c;
                                    bestT = t;
                                    bestAr = ar;
                                    bestDr = dr;
                                }
                            }
                        }
                    }
                    assignTrack[vi] = bestT;
                    assignArrR[vi] = bestAr;
                    assignDepR[vi] = bestDr;
                    trackUsage[bestT]++;
                    if (bestT != curT || bestAr != curAr || bestDr != curDr) {
                        improved = true;
                    }
                }

                for (int i : subset) {
                    if (assignTrack[i] < 0) continue;
                    bool iNeedsHelp = false;
                    for (const auto& lk : solvableLinks[i]) {
                        if (assignTrack[lk.otherIdx] < 0) continue;
                        const int myC = lk.myArr ? visitArrCorr[i] : visitDepCorr[i];
                        const int myR = lk.myArr ? assignArrR[i] : assignDepR[i];
                        const int otC = lk.otherArr ? visitArrCorr[lk.otherIdx] : visitDepCorr[lk.otherIdx];
                        const int otR = lk.otherArr ? assignArrR[lk.otherIdx] : assignDepR[lk.otherIdx];
                        if (routesConflict(myC, lk.myArr, assignTrack[i], myR,
                                           otC, lk.otherArr, assignTrack[lk.otherIdx], otR)) {
                            iNeedsHelp = true;
                            break;
                        }
                    }
                    if (!iNeedsHelp) {
                        if (slotCutsOppMain[slotOf(visitArrCorr[i], 1, assignTrack[i], assignArrR[i])] ||
                            slotCutsOppMain[slotOf(visitDepCorr[i], 0, assignTrack[i], assignDepR[i])] ||
                            computeRulePrefPen(i, assignTrack[i]) > 0.0 ||
                            ((*visits)[i].isPassThrough && computeMainlinePen(i, assignTrack[i]) >= 1000.0)) {
                            iNeedsHelp = true;
                        }
                    }
                    if (!iNeedsHelp) continue;

                    for (int j = 0; j < n; ++j) {
                        if (j == i || assignTrack[j] < 0 || samePhysicalTrack(assignTrack[i],assignTrack[j])) continue;
                        const int ti = assignTrack[i], ari = assignArrR[i], dri = assignDepR[i];
                        const int tj = assignTrack[j], arj = assignArrR[j], drj = assignDepR[j];
                        if (!allowedTracks[i].contains(tj) || !allowedTracks[j].contains(ti)) continue;

                        trackUsage[ti]--;
                        const double oldCi = evalChoice(i, ti, ari, dri);
                        assignTrack[i] = -1;
                        trackUsage[tj]--;
                        const double oldCj = evalChoice(j, tj, arj, drj);
                        const double oldSum = oldCi + oldCj;

                        double bestNi = 1e18;
                        int bAri = 0, bDri = 0;
                        const int nAri = routeTable[rtIndex(visitArrCorr[i], 1, tj)].size();
                        const int nDri = routeTable[rtIndex(visitDepCorr[i], 0, tj)].size();
                        assignTrack[j] = -1;
                        for (int ar = 0; ar < nAri; ++ar) {
                            for (int dr = 0; dr < nDri; ++dr) {
                                const double c = evalChoice(i, tj, ar, dr);
                                if (c < bestNi) {
                                    bestNi = c;
                                    bAri = ar;
                                    bDri = dr;
                                }
                            }
                        }
                        assignTrack[i] = tj;
                        assignArrR[i] = bAri;
                        assignDepR[i] = bDri;
                        trackUsage[tj]++;

                        double bestNj = 1e18;
                        int bArj = 0, bDrj = 0;
                        const int nArj = routeTable[rtIndex(visitArrCorr[j], 1, ti)].size();
                        const int nDrj = routeTable[rtIndex(visitDepCorr[j], 0, ti)].size();
                        for (int ar = 0; ar < nArj; ++ar) {
                            for (int dr = 0; dr < nDrj; ++dr) {
                                const double c = evalChoice(j, ti, ar, dr);
                                if (c < bestNj) {
                                    bestNj = c;
                                    bArj = ar;
                                    bDrj = dr;
                                }
                            }
                        }
                        const double newSum = bestNi + bestNj;
                        if (newSum < oldSum - 1e-4) {
                            assignTrack[j] = ti;
                            assignArrR[j] = bArj;
                            assignDepR[j] = bDrj;
                            trackUsage[ti]++;
                            improved = true;
                            break;
                        } else {
                            trackUsage[tj]--;
                            assignTrack[i] = ti;
                            assignArrR[i] = ari;
                            assignDepR[i] = dri;
                            trackUsage[ti]++;
                            assignTrack[j] = tj;
                            assignArrR[j] = arj;
                            assignDepR[j] = drj;
                            trackUsage[tj]++;
                        }
                    }

                    // Single-blocker ejection (relocate blocker b from tWant to any free track,
                    // including a mainline track, so conflicting visit i can take tWant).
                    bool stillConf = false;
                    for (const auto& lk : solvableLinks[i]) {
                        if (assignTrack[lk.otherIdx] < 0) continue;
                        const int myC = lk.myArr ? visitArrCorr[i] : visitDepCorr[i];
                        const int myR = lk.myArr ? assignArrR[i] : assignDepR[i];
                        const int otC = lk.otherArr ? visitArrCorr[lk.otherIdx] : visitDepCorr[lk.otherIdx];
                        const int otR = lk.otherArr ? assignArrR[lk.otherIdx] : assignDepR[lk.otherIdx];
                        if (routesConflict(myC, lk.myArr, assignTrack[i], myR,
                                           otC, lk.otherArr, assignTrack[lk.otherIdx], otR)) {
                            stillConf = true;
                            break;
                        }
                    }
                    if (stillConf) {
                        const int ti = assignTrack[i], ari = assignArrR[i], dri = assignDepR[i];
                        bool ejected = false;
                        for (int tWant : allowedTracks[i]) {
                            if (tWant == ti) continue;
                            int blocker = -1;
                            int blockerCnt = 0;
                            for (int j = 0; j < n; ++j) {
                                if (j == i || !samePhysicalTrack(assignTrack[j],tWant)) continue;
                                if (sameTrackHardForb[i][j] || sameTrackSoftGap[i][j] >= 0) {
                                    blocker = j;
                                    ++blockerCnt;
                                    if (blockerCnt > 1) break;
                                }
                            }
                            if (blockerCnt != 1 || blocker < 0) continue;

                            const int tbOld = assignTrack[blocker];
                            const int arbOld = assignArrR[blocker];
                            const int drbOld = assignDepR[blocker];

                            trackUsage[ti]--;
                            const double oldCi = evalChoice(i, ti, ari, dri);
                            assignTrack[i] = -1;
                            trackUsage[tbOld]--;
                            const double oldCb = evalChoice(blocker, tbOld, arbOld, drbOld);
                            assignTrack[blocker] = -1;
                            const double oldSum = oldCi + oldCb;

                            double bestNi = 1e18;
                            int bAri = 0, bDri = 0;
                            const int nAri = routeTable[rtIndex(visitArrCorr[i], 1, tWant)].size();
                            const int nDri = routeTable[rtIndex(visitDepCorr[i], 0, tWant)].size();
                            for (int ar = 0; ar < nAri; ++ar) {
                                for (int dr = 0; dr < nDri; ++dr) {
                                    const double c = evalChoice(i, tWant, ar, dr);
                                    if (c < bestNi) {
                                        bestNi = c;
                                        bAri = ar;
                                        bDri = dr;
                                    }
                                }
                            }
                            assignTrack[i] = tWant;
                            assignArrR[i] = bAri;
                            assignDepR[i] = bDri;
                            trackUsage[tWant]++;

                            double bestNb = 1e18;
                            int bestTb = -1, bArb = 0, bDrb = 0;
                            for (int tb : allowedTracks[blocker]) {
                                if (tb == tWant) continue;
                                const int nArb = routeTable[rtIndex(visitArrCorr[blocker], 1, tb)].size();
                                const int nDrb = routeTable[rtIndex(visitDepCorr[blocker], 0, tb)].size();
                                for (int ar = 0; ar < nArb; ++ar) {
                                    for (int dr = 0; dr < nDrb; ++dr) {
                                        const double c = evalChoice(blocker, tb, ar, dr);
                                        if (c < bestNb) {
                                            bestNb = c;
                                            bestTb = tb;
                                            bArb = ar;
                                            bDrb = dr;
                                        }
                                    }
                                }
                            }

                            if (bestTb >= 0 && (bestNi + bestNb) < oldSum - 1e-4) {
                                assignTrack[blocker] = bestTb;
                                assignArrR[blocker] = bArb;
                                assignDepR[blocker] = bDrb;
                                trackUsage[bestTb]++;
                                improved = true;
                                ejected = true;
                                break;
                            } else {
                                trackUsage[tWant]--;
                                assignTrack[i] = ti;
                                assignArrR[i] = ari;
                                assignDepR[i] = dri;
                                trackUsage[ti]++;
                                assignTrack[blocker] = tbOld;
                                assignArrR[blocker] = arbOld;
                                assignDepR[blocker] = drbOld;
                                trackUsage[tbOld]++;
                            }
                        }
                        if (ejected) continue;
                    }
                }
                if (!improved) break;
            }
        };

        auto runSingleAttempt = [&](const QVector<int>& attemptOrder) {
            std::fill(assignTrack.begin(), assignTrack.end(), -1);
            std::fill(assignArrR.begin(), assignArrR.end(), 0);
            std::fill(assignDepR.begin(), assignDepR.end(), 0);
            std::fill(trackUsage.begin(), trackUsage.end(), 0);

            for (int vi : attemptOrder) {
                double bestCost = 1e18;
                int bestT = allowedTracks[vi].front();
                int bestAr = 0, bestDr = 0;
                for (int t : allowedTracks[vi]) {
                    const int nAr = routeTable[rtIndex(visitArrCorr[vi], 1, t)].size();
                    const int nDr = routeTable[rtIndex(visitDepCorr[vi], 0, t)].size();
                    for (int ar = 0; ar < nAr; ++ar) {
                        for (int dr = 0; dr < nDr; ++dr) {
                            const double c = evalChoice(vi, t, ar, dr);
                            if (c < bestCost) {
                                bestCost = c;
                                bestT = t;
                                bestAr = ar;
                                bestDr = dr;
                            }
                        }
                    }
                }
                assignTrack[vi] = bestT;
                assignArrR[vi] = bestAr;
                assignDepR[vi] = bestDr;
                trackUsage[bestT]++;
            }
            localSearchSubset(order, 10);
        };

        // Replay incremental scoring once in index order. Every pair and opening
        // is counted exactly once, using the same route and preference costs.
        auto evaluate = [&]() {
            int hard = 0, pc = 0;
            double cost = 0;
            auto solution = assignTrack;
            assignTrack.fill(-1);
            trackUsage.fill(0);
            for (int i = 0; i < n; ++i) {
                const int t = solution[i];
                cost += evalChoice(i, t, assignArrR[i], assignDepR[i]);
                for (int j = 0; j < i; ++j) hard += samePhysicalTrack(assignTrack[j],t) && sameTrackHardForb[i][j];
                for (const auto& lk : solvableLinks[i]) {
                    const int j = lk.otherIdx;
                    if (j >= i) continue;
                    pc += routesConflict(lk.myArr ? visitArrCorr[i] : visitDepCorr[i], lk.myArr, t,
                                         lk.myArr ? assignArrR[i] : assignDepR[i],
                                         lk.otherArr ? visitArrCorr[j] : visitDepCorr[j], lk.otherArr, solution[j],
                                         lk.otherArr ? assignArrR[j] : assignDepR[j]);
                }
                assignTrack[i] = t;
                ++trackUsage[t];
            }
            if (out.trackSol.isEmpty() || std::tie(hard, pc, cost) < std::tie(out.hard, out.physConflicts, out.totalScore)) {
                out.hard = hard;
                out.physConflicts = pc;
                out.totalScore = cost;
                out.trackSol = solution;
                out.arrSol = assignArrR;
                out.depSol = assignDepR;
            }
        };

        runSingleAttempt(order);
        evaluate();

        uint32_t rng = 0x9E3779B9u ^ static_cast<uint32_t>(n * 2654435761u) ^ static_cast<uint32_t>(curThroatOcc * 97);
        auto nextRand = [&]() -> uint32_t {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            return rng;
        };
        auto shuffleVec = [&](QVector<int>& vec) {
            for (int k = vec.size() - 1; k > 0; --k) {
                const int sw = static_cast<int>(nextRand() % static_cast<uint32_t>(k + 1));
                std::swap(vec[k], vec[sw]);
            }
        };

        // Multi-start restarts prioritizing conflicting visits
        if ((out.hard || out.physConflicts) && n > 2) {
            for (int restart = 0; restart < 16 && (out.hard || out.physConflicts); ++restart) {
                QVector<int> confFirst;
                QVector<int> rest;
                for (int vi : order) {
                    bool inConf = false;
                    for (const auto& lk : solvableLinks[vi]) {
                        const int myC = lk.myArr ? visitArrCorr[vi] : visitDepCorr[vi];
                        const int myR = lk.myArr ? out.arrSol[vi] : out.depSol[vi];
                        const int otC = lk.otherArr ? visitArrCorr[lk.otherIdx] : visitDepCorr[lk.otherIdx];
                        const int otR = lk.otherArr ? out.arrSol[lk.otherIdx] : out.depSol[lk.otherIdx];
                        if (routesConflict(myC, lk.myArr, out.trackSol[vi], myR,
                                           otC, lk.otherArr, out.trackSol[lk.otherIdx], otR)) {
                            inConf = true;
                            break;
                        }
                    }
                    if (inConf) confFirst.push_back(vi);
                    else rest.push_back(vi);
                }
                shuffleVec(confFirst);
                shuffleVec(rest);
                QVector<int> tryOrder = confFirst;
                tryOrder.append(rest);

                runSingleAttempt(tryOrder);
                evaluate();
            }
        }

        // Conflict-cluster multi-train LNS (destroys & jointly rebuilds 3~8 interlocked trains,
        // e.g. Hangzhou K23 / T63 / T61 / T35 4-train chain)
        if ((out.hard || out.physConflicts) && n > 2) {
            for (int iter = 0; iter < 48 && (out.hard || out.physConflicts); ++iter) {
                assignTrack = out.trackSol;
                assignArrR = out.arrSol;
                assignDepR = out.depSol;
                std::fill(trackUsage.begin(), trackUsage.end(), 0);
                for (int i = 0; i < n; ++i) trackUsage[assignTrack[i]]++;

                QSet<int> clusterSet;
                for (int i = 0; i < n; ++i) {
                    for (const auto& lk : solvableLinks[i]) {
                        const int myC = lk.myArr ? visitArrCorr[i] : visitDepCorr[i];
                        const int myR = lk.myArr ? assignArrR[i] : assignDepR[i];
                        const int otC = lk.otherArr ? visitArrCorr[lk.otherIdx] : visitDepCorr[lk.otherIdx];
                        const int otR = lk.otherArr ? assignArrR[lk.otherIdx] : assignDepR[lk.otherIdx];
                        if (routesConflict(myC, lk.myArr, assignTrack[i], myR,
                                           otC, lk.otherArr, assignTrack[lk.otherIdx], otR)) {
                            clusterSet.insert(i);
                            clusterSet.insert(lk.otherIdx);
                        }
                    }
                }
                // Expand by 1-2 hops along solvableLinks to capture interlocked neighbors
                const int hops = (iter % 2 == 0) ? 1 : 2;
                for (int h = 0; h < hops; ++h) {
                    const QList<int> frontier = clusterSet.values();
                    for (int u : frontier) {
                        for (const auto& lk : solvableLinks[u]) {
                            clusterSet.insert(lk.otherIdx);
                            if (clusterSet.size() >= 10) break;
                        }
                        if (clusterSet.size() >= 10) break;
                    }
                }
                QVector<int> cluster(clusterSet.begin(), clusterSet.end());
                shuffleVec(cluster);

                // Unassign entire cluster simultaneously
                for (int vi : cluster) {
                    trackUsage[assignTrack[vi]]--;
                    assignTrack[vi] = -1;
                }

                // Rebuild cluster with slight randomized track preference on the first train to escape local optima
                for (int idx = 0; idx < cluster.size(); ++idx) {
                    const int vi = cluster[idx];
                    struct CandChoice {
                        double cost;
                        int t, ar, dr;
                    };
                    QVector<CandChoice> choices;
                    for (int t : allowedTracks[vi]) {
                        const int nAr = routeTable[rtIndex(visitArrCorr[vi], 1, t)].size();
                        const int nDr = routeTable[rtIndex(visitDepCorr[vi], 0, t)].size();
                        for (int ar = 0; ar < nAr; ++ar) {
                            for (int dr = 0; dr < nDr; ++dr) {
                                if (lockedAr[vi] < 0 || (ar == lockedAr[vi] && dr == lockedDr[vi]))
                                    choices.push_back({evalChoice(vi, t, ar, dr), t, ar, dr});
                            }
                        }
                    }
                    std::sort(choices.begin(), choices.end(),
                              [](const CandChoice& a, const CandChoice& b) { return a.cost < b.cost; });
                    int pick = 0;
                    if (idx < 2 && choices.size() > 1) {
                        const int topK = std::min(static_cast<int>(choices.size()), 4);
                        pick = static_cast<int>(nextRand() % static_cast<uint32_t>(topK));
                    }
                    assignTrack[vi] = choices[pick].t;
                    assignArrR[vi] = choices[pick].ar;
                    assignDepR[vi] = choices[pick].dr;
                    trackUsage[choices[pick].t]++;
                }

                localSearchSubset(cluster, 6);
                evaluate();
            }
        }

        // Solve connected temporal components independently. Within the budget
        // recurse through any number of blockers, pruning unsupported choices.
        if (out.hard || out.physConflicts) {
            struct Choice { int t, ar, dr; };
            using Domain = QVector<Choice>;
            auto incompatible = [&](int i, Choice x, int j, Choice y) {
                if (x.t == y.t && sameTrackHardForb[i][j]) return true;
                for (const auto& lk : solvableLinks[i]) {
                    if (lk.otherIdx != j) continue;
                    if (routesConflict(lk.myArr ? visitArrCorr[i] : visitDepCorr[i], lk.myArr, x.t,
                                       lk.myArr ? x.ar : x.dr, lk.otherArr ? visitArrCorr[j] : visitDepCorr[j],
                                       lk.otherArr, y.t, lk.otherArr ? y.ar : y.dr)) return true;
                }
                return false;
            };
            QVector<bool> visited(n, false);
            for (int seed = 0; seed < n; ++seed) {
                if (visited[seed]) continue;
                QVector<int> group{seed};
                visited[seed] = true;
                bool conflict = false;
                auto current = [&](int i) { return Choice{out.trackSol[i], out.arrSol[i], out.depSol[i]}; };
                for (int k = 0; k < group.size(); ++k) {
                    const int i = group[k];
                    auto link = [&](int j) {
                        if (!visited[j]) { visited[j] = true; group.append(j); }
                        if (incompatible(i, current(i), j, current(j))) conflict = true;
                    };
                    for (int j = 0; j < n; ++j) if (sameTrackHardForb[i][j]) link(j);
                    for (const auto& lk : solvableLinks[i]) link(lk.otherIdx);
                }
                if (!conflict || group.size() > 80) continue;
                QVector<Domain> domains(n);
                for (int i : group) {
                    const auto old = current(i);
                    domains[i].append(old);
                    if (lockedAr[i] >= 0) continue;
                    for (int t : allowedTracks[i]) {
                        const auto& arr = routeTable[rtIndex(visitArrCorr[i], 1, t)];
                        const auto& dep = routeTable[rtIndex(visitDepCorr[i], 0, t)];
                        for (int a = 0; a < arr.size(); ++a) for (int d = 0; d < dep.size(); ++d) {
                            if (t != old.t || a != old.ar || d != old.dr) domains[i].append({t, a, d});
                        }
                    }
                }
                QVector<Choice> found(n);
                int budget = 20000;
                auto search = [&](auto&& self, QVector<Domain> remaining) -> bool {
                    int i = -1;
                    for (int j : group) if (!remaining[j].isEmpty() &&
                        (i < 0 || remaining[j].size() < remaining[i].size())) i = j;
                    if (i < 0) return true;
                    const auto options = remaining[i];
                    remaining[i].clear();
                    for (auto x : options) {
                        if (--budget < 0) return false;
                        auto next = remaining;
                        bool ok = true;
                        for (int j : group) {
                            if (remaining[j].isEmpty()) continue;
                            next[j].removeIf([&](Choice y) { return incompatible(i, x, j, y); });
                            if (next[j].isEmpty()) { ok = false; break; }
                        }
                        found[i] = x;
                        if (ok && self(self, std::move(next))) return true;
                    }
                    return false;
                };
                if (!search(search, domains)) continue;
                assignTrack = out.trackSol;
                assignArrR = out.arrSol;
                assignDepR = out.depSol;
                for (int i : group) {
                    assignTrack[i] = found[i].t;
                    assignArrR[i] = found[i].ar;
                    assignDepR[i] = found[i].dr;
                }
                evaluate();
                localSearchSubset(group, 4);
                evaluate();
            }
        }

        return out;
    };

    // Priority 1: Solve at user's exact throat occupancy & margin (allowing local platform compression >= 15s)
    SolvePassOutput bestOut = solveWithThroatParams(throatOccSec, throatMarginSec);

    // Priority 2: Only if throat conflicts STILL remain, drop throat margin -> 0, then step down throatOccSec
    if (!fixedTracks && bestOut.physConflicts > 0) {
        if (throatMarginSec > 0) {
            SolvePassOutput noMarginOut = solveWithThroatParams(throatOccSec, 0);
            if (std::tie(noMarginOut.hard, noMarginOut.physConflicts) < std::tie(bestOut.hard, bestOut.physConflicts)) {
                bestOut = std::move(noMarginOut);
            }
        }
        const int minThroatOcc = std::max(20, std::min(throatOccSec, 25));
        for (int candD = throatOccSec - 5; candD >= minThroatOcc && bestOut.physConflicts > 0; candD -= 5) {
            SolvePassOutput compOut = solveWithThroatParams(candD, 0);
            if (std::tie(compOut.hard, compOut.physConflicts) < std::tie(bestOut.hard, bestOut.physConflicts)) {
                bestOut = std::move(compOut);
            }
        }
    }

    for (int i=0; i<n; ++i) {
        if (lockedAr[i] >= 0 && (bestOut.trackSol[i] != allowedTracks[i].first() ||
            bestOut.arrSol[i] != lockedAr[i] || bestOut.depSol[i] != lockedDr[i])) {
            if (errorMessage) *errorMessage = i18n::tr("%1 %2 通过路径保护校验失败",
                                                       "%1 %2 pass-through route protection check failed").arg(layout.name, visits->at(i).trainName);
            return false;
        }
    }
    const auto& assignTrack = bestOut.trackSol;
    const auto& assignArrR = bestOut.arrSol;
    const auto& assignDepR = bestOut.depSol;
    const auto& solvableLinks = bestOut.links;

    // 6. Write back assignments & gather stats (including explicit Plan B compression notes)
    QSet<int> usedTracks;
    int totalDiv = 0;
    int detourCnt = 0;
    int physConflicts = 0;
    int compressedPlatPairs = 0;
    int minCompressedGap = 0;
    QStringList confNotes = bestOut.timetableExitNotes;
    QStringList compNotes;

    if (bestOut.usedThroatOccSec < throatOccSec || bestOut.usedThroatMarginSec < throatMarginSec) {
        compNotes.push_back(i18n::tr("咽喉弹性压缩：%1s + 冗余%2s（原设 %3s + 冗余%4s）",
                                     "Throat compressed: %1s + %2s margin (target %3s + %4s)")
                                .arg(bestOut.usedThroatOccSec)
                                .arg(bestOut.usedThroatMarginSec)
                                .arg(throatOccSec)
                                .arg(throatMarginSec));
    }

    auto fmtTrack = [](int tid) -> QString {
        return (tid > 0) ? i18n::tr("%1站台", "Platform %1").arg(tid) : i18n::tr("%1道", "Track %1").arg(trackDisplayNumber(tid));
    };

    for (int i = 0; i < n; ++i) {
        const int assignedId = allTracks[assignTrack[i]].trackIdx1Based;
        const int arrRti = rtIndex(visitArrCorr[i], 1, assignTrack[i]);
        const int depRti = rtIndex(visitDepCorr[i], 0, assignTrack[i]);
        const bool arrDet = (assignArrR[i] != naturalRankTable[arrRti]);
        const bool depDet = (assignDepR[i] != naturalRankTable[depRti]);

        if (outStats) for (int arr : {0, 1}) {
            const int ci = arr ? visitArrCorr[i] : visitDepCorr[i];
            const int rank = arr ? assignArrR[i] : assignDepR[i];
            if (!slotCutsOppMain[slotOf(ci, arr, assignTrack[i], rank)]) continue;
            const auto& path = routeTable[arr ? arrRti : depRti][rank];
            const auto& opposite = arr ? corrDepMainlines[ci] : corrArrMainlines[ci];
            auto& points = outStats->mainlines[ci * 2 + arr].cuts;
            for (const auto& line : opposite) {
                for (auto node : path.nodeIds) if (line.nodeIds.contains(node)) {
                    const auto pt = nodeUV.value(node);
                    if (!points.contains(pt)) points.append(pt);
                }
                for (int x = 1; x < path.chordNodeUV.size(); ++x) {
                    const QLineF a(path.chordNodeUV[x-1], path.chordNodeUV[x]);
                    for (int y = 1; y < line.chordNodeUV.size(); ++y) {
                        const QLineF b(line.chordNodeUV[y-1], line.chordNodeUV[y]);
                        QPointF pt;
                        if (crossingAtGrade(path, x - 1, line, y - 1) &&
                            a.intersects(b, &pt) == QLineF::BoundedIntersection && !points.contains(pt)) points.append(pt);
                    }
                }
            }
        }
        (*visits)[i].protectedArrivalSec = (*visits)[i].isPassThrough ? std::max(throatOccSec, fixedTracks ? (*visits)[i].protectedArrivalSec : 0) : 0;
        (*visits)[i].assignedTrack = assignedId;
        (*visits)[i].arrRouteRank = assignArrR[i];
        (*visits)[i].depRouteRank = assignDepR[i];
        (*visits)[i].arrIsDetour = arrDet;
        (*visits)[i].depIsDetour = depDet;
        if (assignedId > 0) {
            usedTracks.insert(assignedId);
        }

        const auto& ar = routeTable[arrRti][assignArrR[i]];
        const auto& dr = routeTable[depRti][assignDepR[i]];
        totalDiv += ar.divergingSwitchCount + dr.divergingSwitchCount;
        if (arrDet) ++detourCnt;
        if (depDet) ++detourCnt;

        for (int j = i + 1; j < n; ++j) {
            if (!samePhysicalTrack(assignTrack[j],assignTrack[i])) continue;
            if (sameTrackHardForb[i][j]) {
                ++physConflicts;
                confNotes.push_back(i18n::tr("%1 与 %2 在 %3 同股道占用重叠或间隔不足 %4s",
                                             "%1 & %2 overlap or headway < %4s on %3")
                                        .arg((*visits)[i].trainName, (*visits)[j].trainName,
                                             fmtTrack(assignedId)).arg(hardMinHeadway));
            } else if (sameTrackSoftGap[i][j] >= 0) {
                ++compressedPlatPairs;
                const int g = sameTrackSoftGap[i][j];
                if (minCompressedGap == 0 || g < minCompressedGap) minCompressedGap = g;
                compNotes.push_back(i18n::tr("%1 与 %2 在 %3 站台间隔压缩至 %4s（原设 %5s）",
                                             "%1 & %2 headway compressed to %4s on %3 (target %5s)")
                                        .arg((*visits)[i].trainName,
                                             (*visits)[j].trainName,
                                             fmtTrack(assignedId))
                                        .arg(g)
                                        .arg(headwaySec));
            }
        }

        for (const auto& lk : solvableLinks[i]) {
            if (lk.otherIdx <= i) continue;
            const int myC = lk.myArr ? visitArrCorr[i] : visitDepCorr[i];
            const int myR = lk.myArr ? assignArrR[i] : assignDepR[i];
            const int otC = lk.otherArr ? visitArrCorr[lk.otherIdx] : visitDepCorr[lk.otherIdx];
            const int otR = lk.otherArr ? assignArrR[lk.otherIdx] : assignDepR[lk.otherIdx];
            if (routesConflict(myC, lk.myArr, assignTrack[i], myR,
                               otC, lk.otherArr, assignTrack[lk.otherIdx], otR)) {
                ++physConflicts;
                confNotes.push_back(i18n::tr("%1(%2) 与 %3(%4) 咽喉进路冲突",
                                             "%1(%2) & %3(%4) throat route conflict")
                                        .arg((*visits)[i].trainName,
                                             fmtTrack(allTracks[assignTrack[i]].trackIdx1Based),
                                             (*visits)[lk.otherIdx].trainName,
                                             fmtTrack(allTracks[assignTrack[lk.otherIdx]].trackIdx1Based)));
            }
        }
    }

    if (outStats) {
        outStats->usedTrackCount = usedTracks.size();
        outStats->throatConflictCount = physConflicts;
        outStats->timetableExitConflictCount = bestOut.timetableExitConflicts;
        outStats->totalDivergingSwitches = totalDiv;
        outStats->detourRouteCount = detourCnt;
        outStats->effectiveThroatOccSec = bestOut.usedThroatOccSec;
        outStats->effectiveThroatMarginSec = bestOut.usedThroatMarginSec;
        outStats->compressedPlatformPairCount = compressedPlatPairs;
        outStats->minCompressedPlatformGapSec = minCompressedGap;
        outStats->conflictDetails = confNotes;
        outStats->compressionNotes = compNotes;
    }
    return true;
}

QString makeVisitLockKey(const TimetableTrainVisit& v) {
    return QStringLiteral("%1|%2|%3").arg(v.trainName.trimmed()).arg(v.arrSec).arg(v.depSec);
}

QJsonObject StationScheduleRules::toJson() const {
    QJsonObject obj;
    QJsonArray ruleArr;
    for (const auto& r : rules) {
        QJsonObject ro;
        ro.insert(QStringLiteral("arrCorridor"), r.arrCorridor.trimmed());
        ro.insert(QStringLiteral("depCorridor"), r.depCorridor.trimmed());
        ro.insert(QStringLiteral("trainFilter"), r.trainFilter);
        ro.insert(QStringLiteral("action"), r.action);
        QJsonArray tkArr;
        for (int tk : r.trackIndices) tkArr.append(tk);
        ro.insert(QStringLiteral("trackIndices"), tkArr);
        ruleArr.append(ro);
    }
    obj.insert(QStringLiteral("rules"), ruleArr);

    QJsonObject lockObj;
    for (auto it = lockedVisitTracks.constBegin(); it != lockedVisitTracks.constEnd(); ++it) {
        lockObj.insert(it.key(), it.value());
    }
    obj.insert(QStringLiteral("lockedVisitTracks"), lockObj);
    obj.insert("throughMode", int(throughMode));
    QJsonObject through;
    for (auto it = throughTracks.cbegin(); it != throughTracks.cend(); ++it) through.insert(it.key(), it.value());
    if (!through.isEmpty()) obj.insert("throughTracks", through);
    if (!confirmedSignature.isEmpty()) obj.insert("confirmedSignature", confirmedSignature);
    if (!trackSignature.isEmpty()) obj.insert("trackSignature", trackSignature);
    if (!noThroughMainline.isEmpty()) {
        auto keys = noThroughMainline.values();
        keys.sort();
        obj.insert("noThroughMainline", QJsonArray::fromStringList(keys));
    }
    QJsonObject mainlines;
    for (auto it = mainlineTracks.cbegin(); it != mainlineTracks.cend(); ++it) mainlines.insert(it.key(), it.value());
    if (!mainlines.isEmpty()) obj.insert(QStringLiteral("mainlineTracks"), mainlines);
    return obj;
}

StationScheduleRules StationScheduleRules::fromJson(const QJsonObject& obj) {
    StationScheduleRules out;
    const QJsonArray ruleArr = obj.value(QStringLiteral("rules")).toArray();
    for (const QJsonValue& rv : ruleArr) {
        if (!rv.isObject()) continue;
        const QJsonObject ro = rv.toObject();
        StationTrackRule r;
        r.arrCorridor = ro.value(QStringLiteral("arrCorridor")).toString().trimmed();
        r.depCorridor = ro.value(QStringLiteral("depCorridor")).toString().trimmed();
        r.trainFilter = std::clamp(ro.value(QStringLiteral("trainFilter")).toInt(0), 0, 2);
        r.action = std::clamp(ro.value(QStringLiteral("action")).toInt(0), 0, 2);
        for (const QJsonValue& tv : ro.value(QStringLiteral("trackIndices")).toArray()) {
            const int tk = tv.toInt(0);
            if (tk != 0 && !r.trackIndices.contains(tk)) {
                r.trackIndices.push_back(tk);
            }
        }
        if (!r.trackIndices.isEmpty()) {
            out.rules.push_back(std::move(r));
        }
    }
    const auto through = obj.value("throughTracks").toObject();
    for (auto it = through.begin(); it != through.end(); ++it) if (it.value().toInt()) out.throughTracks.insert(it.key(), it.value().toInt());
    // Older files stored only overrides. Retain their active station-wide intent.
    const auto legacy = through.contains("LR") || through.contains("RL") ? ThroughMode::StationWide :
                        through.isEmpty() ? ThroughMode::Automatic : ThroughMode::PerMovement;
    out.throughMode = ThroughMode(std::clamp(obj.value("throughMode").toInt(int(legacy)), 0, 2));
    out.confirmedSignature = obj.value("confirmedSignature").toString();
    out.trackSignature = obj.value("trackSignature").toString();
    for (auto key : obj.value("noThroughMainline").toArray()) {
        if (key.isString() && !key.toString().isEmpty()) out.noThroughMainline.insert(key.toString());
    }
    const auto mainlines = obj.value(QStringLiteral("mainlineTracks")).toObject();
    for (auto it = mainlines.begin(); it != mainlines.end(); ++it) {
        if (it.value().toInt() && !out.noThroughMainline.contains(it.key())) out.mainlineTracks.insert(it.key(), it.value().toInt());
    }
    const QJsonObject lockObj = obj.value(QStringLiteral("lockedVisitTracks")).toObject();
    for (auto it = lockObj.constBegin(); it != lockObj.constEnd(); ++it) {
        const int tk = it.value().toInt(0);
        if (!it.key().isEmpty() && tk != 0) {
            out.lockedVisitTracks.insert(it.key(), tk);
        }
    }
    return out;
}

QMap<QString, StationScheduleRules> loadStationScheduleRulesFromJson(const QJsonObject& root) {
    QMap<QString, StationScheduleRules> out;
    const QJsonObject rulesObj = root.value(QStringLiteral("stationScheduleRules")).toObject();
    for (auto it = rulesObj.constBegin(); it != rulesObj.constEnd(); ++it) {
        if (!it.value().isObject()) continue;
        StationScheduleRules sr = StationScheduleRules::fromJson(it.value().toObject());
        if (!sr.isEmpty()) {
            out.insert(it.key(), std::move(sr));
        }
    }
    return out;
}

bool saveStationScheduleRulesToProjectFile(const QString& projectFilePath,
                                           const QMap<QString, StationScheduleRules>& rulesByStation,
                                           QString* errorMessage) {
    QFile rf(projectFilePath);
    if (!rf.open(QIODevice::ReadOnly)) {
        if (errorMessage) *errorMessage = i18n::tr("无法读取项目文件：%1", "Unable to read project file: %1").arg(rf.errorString());
        return false;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(rf.readAll(), &err);
    rf.close();
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) *errorMessage = i18n::tr("项目文件 JSON 损坏：%1", "Corrupted project JSON: %1").arg(err.errorString());
        return false;
    }

    QJsonObject rulesObj;
    for (auto it = rulesByStation.constBegin(); it != rulesByStation.constEnd(); ++it) {
        if (!it.value().isEmpty()) {
            rulesObj.insert(it.key(), it.value().toJson());
        }
    }

    QJsonObject root = doc.object();
    root.insert(QStringLiteral("stationScheduleRules"), rulesObj);

    if (!createProjectSnapshot(projectFilePath, i18n::tr("保存站细规则前自动备份", "BeforeSaveStationRules"),
                               20, nullptr, errorMessage)) {
        return false;
    }
    QSaveFile sf(projectFilePath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorMessage) *errorMessage = i18n::tr("无法写入项目文件：%1", "Unable to write project file: %1").arg(sf.errorString());
        return false;
    }
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (sf.write(payload) != payload.size() || !sf.commit()) {
        if (errorMessage) *errorMessage = i18n::tr("保存项目文件失败：%1", "Failed to save project file: %1").arg(sf.errorString());
        return false;
    }
    return true;
}

bool solveStationPlatforms(const StationLayout& layout, const QVector<StationTrackInfo>& tracks,
                           QVector<TimetableTrainVisit>* visits, int headwaySec, int throatOccSec,
                           int throatMarginSec, PlatformSolveStats* stats, QString* error,
                           bool left, const QHash<QString, TrajectoryExitHint>* hints,
                           const StationScheduleRules* rules, int passDepOccSec) {
    return solvePlatformsImpl(layout, tracks, visits, headwaySec, throatOccSec, throatMarginSec,
                              stats, error, left, hints, rules, passDepOccSec, false);
}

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
                                   int passDepOccSec, const StationScheduleRules* rules) {
    if (outEvents) outEvents->clear();
    if (outStats) *outStats = PlatformSolveStats{};
    if (!visits || visits->isEmpty()) return;

    QString error;
    if (!solvePlatformsImpl(layout, tracks, visits, headwaySec, throatOccSec, throatMarginSec,
                            outStats, &error, leftHandRunning, trajectoryHints, rules, passDepOccSec, true)) {
        if (outStats) {
            outStats->throatConflictCount = 1;
            outStats->conflictDetails.append(error);
        }
        return;
    }
    if (outEvents) *outEvents = buildChronologicalEvents(layout, tracks, *visits, throatOccSec,
                                                        throatMarginSec, leftHandRunning, trajectoryHints, passDepOccSec);
}

}  // namespace tpft
