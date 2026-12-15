#include "ui/map_canvas.h"
#include "ui/theme.h"
#include "core/i18n.h"

#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyleOptionGraphicsItem>
#include <QWheelEvent>
#ifdef Q_OS_WIN
#include <QOpenGLWidget>
#endif
#include <algorithm>
#include <cmath>

namespace tpft {

namespace {

constexpr int kItemRoleKind = 1;       // "station" or "segment"
constexpr int kItemRoleStationId = 2;  // QString
constexpr int kItemRoleSegmentId = 3;  // QString
constexpr int kItemRoleGrouped = 4;    // bool, station display group marker

// Iterative Douglas-Peucker simplification for display/hit-test polylines (never mutates model data)
QVector<QPointF> simplifyPolylineDP(const QVector<QPointF>& pts, double tol) {
    const int n = pts.size();
    if (n <= 3 || tol <= 0.0) return pts;
    const double tolSq = tol * tol;

    QVector<bool> keep(n, false);
    keep[0] = true;
    keep[n - 1] = true;

    QVector<QPair<int, int>> stack;
    stack.reserve(64);
    stack.push_back({0, n - 1});

    while (!stack.isEmpty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        if (b <= a + 1) continue;

        const double ax = pts[a].x();
        const double ay = pts[a].y();
        const double dx = pts[b].x() - ax;
        const double dy = pts[b].y() - ay;
        const double lenSq = dx * dx + dy * dy;

        int maxIdx = -1;
        double maxDistSq = tolSq;
        for (int i = a + 1; i < b; ++i) {
            double distSq = 0.0;
            if (lenSq < 1e-9) {
                const double ex = pts[i].x() - ax;
                const double ey = pts[i].y() - ay;
                distSq = ex * ex + ey * ey;
            } else {
                const double t = std::clamp(((pts[i].x() - ax) * dx + (pts[i].y() - ay) * dy) / lenSq, 0.0, 1.0);
                const double px = ax + t * dx;
                const double py = ay + t * dy;
                const double ex = pts[i].x() - px;
                const double ey = pts[i].y() - py;
                distSq = ex * ex + ey * ey;
            }
            if (distSq > maxDistSq) {
                maxDistSq = distSq;
                maxIdx = i;
            }
        }
        if (maxIdx > a) {
            keep[maxIdx] = true;
            stack.push_back({a, maxIdx});
            stack.push_back({maxIdx, b});
        }
    }

    QVector<QPointF> out;
    out.reserve(n / 4 + 4);
    for (int i = 0; i < n; ++i) {
        if (keep[i]) out.push_back(pts[i]);
    }
    return out;
}

double pointToSegmentDistSq(const QPointF& p, const QPointF& a, const QPointF& b) {
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double lenSq = dx * dx + dy * dy;
    if (lenSq < 1e-9) {
        const double ex = p.x() - a.x();
        const double ey = p.y() - a.y();
        return ex * ex + ey * ey;
    }
    const double t = std::clamp(((p.x() - a.x()) * dx + (p.y() - a.y()) * dy) / lenSq, 0.0, 1.0);
    const double px = a.x() + t * dx;
    const double py = a.y() + t * dy;
    const double ex = p.x() - px;
    const double ey = p.y() - py;
    return ex * ex + ey * ey;
}

// Extract a sub-polyline of target length starting from either the front (fromStart=true) or back
QVector<QPointF> slicePolylineEnd(const QVector<QPointF>& poly, double targetLenM, bool fromStart) {
    QVector<QPointF> out;
    if (poly.size() < 2 || targetLenM <= 0.0) return out;

    if (fromStart) {
        out.push_back(poly.front());
        double acc = 0.0;
        for (int i = 1; i < poly.size(); ++i) {
            const double d = std::hypot(poly[i].x() - poly[i - 1].x(), poly[i].y() - poly[i - 1].y());
            if (acc + d >= targetLenM) {
                const double t = (d > 1e-6) ? ((targetLenM - acc) / d) : 0.0;
                out.push_back(QPointF(
                    poly[i - 1].x() + t * (poly[i].x() - poly[i - 1].x()),
                    poly[i - 1].y() + t * (poly[i].y() - poly[i - 1].y())));
                break;
            }
            out.push_back(poly[i]);
            acc += d;
        }
    } else {
        out.push_back(poly.back());
        double acc = 0.0;
        for (int i = poly.size() - 2; i >= 0; --i) {
            const double d = std::hypot(poly[i].x() - poly[i + 1].x(), poly[i].y() - poly[i + 1].y());
            if (acc + d >= targetLenM) {
                const double t = (d > 1e-6) ? ((targetLenM - acc) / d) : 0.0;
                out.push_back(QPointF(
                    poly[i + 1].x() + t * (poly[i].x() - poly[i + 1].x()),
                    poly[i + 1].y() + t * (poly[i].y() - poly[i + 1].y())));
                break;
            }
            out.push_back(poly[i]);
            acc += d;
        }
    }
    return out;
}

QPainterPath polylineToScenePath(const QVector<QPointF>& poly) {
    QPainterPath path;
    if (poly.size() < 2) return path;
    path.moveTo(poly[0].x(), -poly[0].y());
    for (int i = 1; i < poly.size(); ++i) {
        path.lineTo(poly[i].x(), -poly[i].y());
    }
    return path;
}

// First-come-first-served visual offset for parallel segments (#1 exact, #2/+26m, #3/-26m, #4/+52m...),
// smoothly tapered to 0 at both station endpoints so lines stay anchored to stations.
QVector<QPointF> applyParallelVisualOffset(const QVector<QPointF>& poly, int parallelIndex) {
    if (parallelIndex <= 1 || poly.size() < 2) return poly;

    const int rank = parallelIndex - 1;  // 1, 2, 3, ...
    const int side = (rank % 2 == 1) ? 1 : -1;
    const int tier = (rank + 1) / 2;     // 1, 1, 2, 2, ...
    const double maxOffsetM = side * tier * 26.0;

    QVector<double> cum(poly.size(), 0.0);
    for (int i = 1; i < poly.size(); ++i) {
        cum[i] = cum[i - 1] + std::hypot(poly[i].x() - poly[i - 1].x(), poly[i].y() - poly[i - 1].y());
    }
    const double totalLen = cum.back();
    if (totalLen < 1.0) return poly;

    const double taperLen = std::min(220.0, totalLen * 0.25);

    QVector<QPointF> out;
    out.reserve(poly.size());
    for (int i = 0; i < poly.size(); ++i) {
        const double distFromEnd = std::min(cum[i], totalLen - cum[i]);
        const double w = (taperLen > 1e-3) ? std::min(1.0, distFromEnd / taperLen) : 1.0;
        // Smoothstep taper
        const double smoothW = w * w * (3.0 - 2.0 * w);

        const QPointF& pPrev = (i > 0) ? poly[i - 1] : poly[i];
        const QPointF& pNext = (i + 1 < poly.size()) ? poly[i + 1] : poly[i];
        double tx = pNext.x() - pPrev.x();
        double ty = pNext.y() - pPrev.y();
        const double tLen = std::hypot(tx, ty);
        if (tLen > 1e-6) {
            tx /= tLen;
            ty /= tLen;
        }
        // Perpendicular normal (-ty, tx)
        const double nx = -ty;
        const double ny = tx;
        const double off = maxOffsetM * smoothW;
        out.push_back(QPointF(poly[i].x() + nx * off, poly[i].y() + ny * off));
    }
    return out;
}

QVector<QPointF> smoothChaikin(const QVector<QPointF>& pts, int passes) {
    if (pts.size() <= 2 || passes <= 0) return pts;
    QVector<QPointF> cur = pts;
    for (int p = 0; p < passes; ++p) {
        QVector<QPointF> next;
        next.reserve(cur.size() * 2);
        next.push_back(cur.front());
        for (int i = 0; i + 1 < cur.size(); ++i) {
            const QPointF& a = cur[i];
            const QPointF& b = cur[i + 1];
            next.push_back(QPointF(0.75 * a.x() + 0.25 * b.x(), 0.75 * a.y() + 0.25 * b.y()));
            next.push_back(QPointF(0.25 * a.x() + 0.75 * b.x(), 0.25 * a.y() + 0.75 * b.y()));
        }
        next.push_back(cur.back());
        cur = std::move(next);
    }
    return cur;
}

double dist2DPt(const QPointF& a, const QPointF& b) {
    return std::hypot(b.x() - a.x(), b.y() - a.y());
}

QPointF normalize2D(double x, double y, bool* ok = nullptr) {
    const double len = std::hypot(x, y);
    if (len < 1e-6) {
        if (ok) *ok = false;
        return QPointF(1.0, 0.0);
    }
    if (ok) *ok = true;
    return QPointF(x / len, y / len);
}

QPointF evalCubicHermite(const QPointF& p0, const QPointF& p1,
                         const QPointF& m0, const QPointF& m1, double t) {
    const double t2 = t * t;
    const double t3 = t2 * t;
    const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
    const double h10 = t3 - 2.0 * t2 + t;
    const double h01 = -2.0 * t3 + 3.0 * t2;
    const double h11 = t3 - t2;
    return QPointF(
        h00 * p0.x() + h10 * m0.x() + h01 * p1.x() + h11 * m1.x(),
        h00 * p0.y() + h10 * m0.y() + h01 * p1.y() + h11 * m1.y());
}

struct SchematicStationAnchor {
    QPointF pos;
    QPointF axis{1.0, 0.0};
    bool hasAxis = false;
};

// Compute clean display-only station anchors & track axes from incident corridors.
// Never mutates m_model->nodes or m_model->segments (exact GPS/throat data stays intact).
QMap<QString, SchematicStationAnchor> computeBaseSchematicStationAnchors(const ProfilerModel& model) {
    QMap<QString, SchematicStationAnchor> anchors;
    for (auto it = model.nodes.constBegin(); it != model.nodes.constEnd(); ++it) {
        SchematicStationAnchor a;
        a.pos = QPointF(it->x, it->y);
        anchors.insert(it.key(), a);
    }

    struct IncidentCorridor {
        QPointF nearPt;
        QPointF outDir;
    };
    QMap<QString, QVector<IncidentCorridor>> incidents;

    auto collectEnd = [&](const QString& nodeId, const QVector<QPointF>& poly, bool fromStart) {
        if (!anchors.contains(nodeId) || poly.size() < 2) return;
        const QPointF s0 = anchors[nodeId].pos;
        const QPointF farPt = fromStart ? poly.back() : poly.front();
        const double chord = dist2DPt(s0, farPt);
        if (chord < 30.0) return;

        const double targetDist = std::min(0.35 * chord, 360.0);
        const double dirDist = std::min(0.45 * chord, 520.0);
        QPointF nearPt = farPt;
        QPointF dirPt = farPt;
        bool gotNear = false;
        bool gotDir = false;

        if (fromStart) {
            for (int i = 1; i < poly.size(); ++i) {
                const double d = dist2DPt(poly[i], s0);
                if (!gotNear && d >= targetDist) {
                    nearPt = poly[i];
                    gotNear = true;
                }
                if (!gotDir && d >= dirDist) {
                    dirPt = poly[i];
                    gotDir = true;
                    break;
                }
            }
        } else {
            for (int i = poly.size() - 2; i >= 0; --i) {
                const double d = dist2DPt(poly[i], s0);
                if (!gotNear && d >= targetDist) {
                    nearPt = poly[i];
                    gotNear = true;
                }
                if (!gotDir && d >= dirDist) {
                    dirPt = poly[i];
                    gotDir = true;
                    break;
                }
            }
        }

        bool okDir = false;
        const QPointF dir = normalize2D(dirPt.x() - s0.x(), dirPt.y() - s0.y(), &okDir);
        if (!okDir) return;
        incidents[nodeId].push_back({nearPt, dir});
    };

    for (auto it = model.segments.constBegin(); it != model.segments.constEnd(); ++it) {
        const PhysicalSegment& seg = it.value();
        collectEnd(seg.fromNodeId, seg.polyline, true);
        collectEnd(seg.toNodeId, seg.polyline, false);
    }

    for (auto it = incidents.constBegin(); it != incidents.constEnd(); ++it) {
        const QVector<IncidentCorridor>& list = it.value();
        if (list.isEmpty()) continue;

        SchematicStationAnchor& anchor = anchors[it.key()];
        // Double-angle orientation average so opposite directions (+dir and -dir) reinforce each other
        double sumCos2 = 0.0;
        double sumSin2 = 0.0;
        for (const auto& inc : list) {
            const double ang = std::atan2(inc.outDir.y(), inc.outDir.x());
            sumCos2 += std::cos(2.0 * ang);
            sumSin2 += std::sin(2.0 * ang);
        }
        if (std::hypot(sumCos2, sumSin2) > 1e-3) {
            const double axisAng = 0.5 * std::atan2(sumSin2, sumCos2);
            anchor.axis = QPointF(std::cos(axisAng), std::sin(axisAng));
            anchor.hasAxis = true;
        } else {
            anchor.axis = list.front().outDir;
            anchor.hasAxis = true;
        }

        // Shift visual dot laterally onto the median rail corridor spine (removes /\ tents and dog-legs)
        const QPointF normal(-anchor.axis.y(), anchor.axis.x());
        std::vector<double> lats;
        lats.reserve(static_cast<size_t>(list.size()));
        for (const auto& inc : list) {
            const double dx = inc.nearPt.x() - anchor.pos.x();
            const double dy = inc.nearPt.y() - anchor.pos.y();
            // Only let corridors roughly aligned with the station axis pull the station laterally
            const double align = std::abs(inc.outDir.x() * anchor.axis.x() + inc.outDir.y() * anchor.axis.y());
            if (align >= 0.55) {
                lats.push_back(dx * normal.x() + dy * normal.y());
            }
        }
        if (!lats.empty()) {
            std::sort(lats.begin(), lats.end());
            double medLat = 0.0;
            const size_t n = lats.size();
            if (n % 2 == 1) {
                medLat = lats[n / 2];
            } else {
                medLat = 0.5 * (lats[n / 2 - 1] + lats[n / 2]);
            }
            medLat = std::clamp(medLat, -220.0, 220.0);
            anchor.pos = QPointF(anchor.pos.x() + normal.x() * medLat,
                                 anchor.pos.y() + normal.y() * medLat);
        }
    }

    return anchors;
}

QPointF blendStationExitTangent(const SchematicStationAnchor& anchor, const QPointF& uChord) {
    if (!anchor.hasAxis) return uChord;
    QPointF ax = anchor.axis;
    double dot = ax.x() * uChord.x() + ax.y() * uChord.y();
    if (dot < 0.0) {
        ax = QPointF(-ax.x(), -ax.y());
        dot = -dot;
    }
    // Smoothly align with station axis for normal/branch exits; relax for near-perpendicular spurs
    const double wAxis = (dot >= 0.45) ? 0.88 : std::clamp(dot / 0.45, 0.0, 1.0) * 0.65;
    return normalize2D(wAxis * ax.x() + (1.0 - wAxis) * uChord.x(),
                       wAxis * ax.y() + (1.0 - wAxis) * uChord.y());
}

// Build a smooth schematic display polyline for MapCanvas:
// - Replaces intra-yard zigzags, platform-overshoot hooks, and outer-wrapping ("外包") throat bulges
//   with tangent-continuous Cubic Hermite transitions into the visual station anchors.
// - Smooths open-line sections cleanly while preserving exact model data untouched.
QVector<QPointF> buildSchematicSegmentPolyline(const PhysicalSegment& seg,
                                               const QMap<QString, SchematicStationAnchor>& anchors) {
    const QVector<QPointF>& raw = seg.polyline;
    const SchematicStationAnchor aFrom = anchors.value(
        seg.fromNodeId,
        SchematicStationAnchor{raw.isEmpty() ? QPointF() : raw.front(), QPointF(1.0, 0.0), false});
    const SchematicStationAnchor aTo = anchors.value(
        seg.toNodeId,
        SchematicStationAnchor{raw.isEmpty() ? QPointF() : raw.back(), QPointF(1.0, 0.0), false});

    const QPointF A = aFrom.pos;
    const QPointF B = aTo.pos;
    const double chordLen = dist2DPt(A, B);
    if (chordLen < 1.0) {
        return {A, B};
    }

    auto makeDirectHermite = [&](const QPointF& p0, const QPointF& p1,
                                 const SchematicStationAnchor& anc0,
                                 const SchematicStationAnchor& anc1,
                                 int steps) -> QVector<QPointF> {
        const double d = dist2DPt(p0, p1);
        const QPointF u = normalize2D(p1.x() - p0.x(), p1.y() - p0.y());
        const QPointF t0 = blendStationExitTangent(anc0, u);
        const QPointF t1In = blendStationExitTangent(anc1, QPointF(-u.x(), -u.y()));
        const QPointF t1(-t1In.x(), -t1In.y());
        const double h = 0.36 * d;
        const QPointF m0(t0.x() * h, t0.y() * h);
        const QPointF m1(t1.x() * h, t1.y() * h);
        QVector<QPointF> out;
        out.reserve(steps + 1);
        for (int s = 0; s <= steps; ++s) {
            out.push_back(evalCubicHermite(p0, p1, m0, m1, static_cast<double>(s) / steps));
        }
        return out;
    };

    // Short / intra-yard link (e.g. 南京西站 <-> 南京 0.26km): bypass chaotic yard GPS zigzag completely
    if (raw.size() < 4 || chordLen < 450.0) {
        return makeDirectHermite(A, B, aFrom, aTo, 16);
    }

    const double baseR = std::min(0.26 * chordLen, 460.0);
    const double maxOuterR = std::min(0.42 * chordLen, 900.0);

    // 1. Find trim index from start (A), skipping platform overshoots and outer-wrapping ("外包") bulges
    int iStart = 1;
    for (int i = 1; i + 1 < raw.size(); ++i) {
        const double dA = dist2DPt(raw[i], A);
        const double dB = dist2DPt(raw[i], B);
        if (dA <= baseR && dB > 0.35 * chordLen) {
            iStart = i + 1;
        } else if (dA > maxOuterR) {
            break;
        }
    }
    int idxOuterStart = iStart;
    for (int i = iStart; i + 1 < raw.size(); ++i) {
        if (dist2DPt(raw[i], A) >= maxOuterR) {
            idxOuterStart = i;
            break;
        }
    }
    if (idxOuterStart > iStart + 1 && idxOuterStart + 1 < raw.size()) {
        // Open-line reference direction just beyond the outer throat zone
        int refNext = idxOuterStart;
        for (int i = idxOuterStart + 1; i < raw.size(); ++i) {
            refNext = i;
            if (dist2DPt(raw[i], raw[idxOuterStart]) >= 140.0) break;
        }
        bool okRef = false;
        const QPointF openDir = normalize2D(
            raw[refNext].x() - raw[idxOuterStart].x(),
            raw[refNext].y() - raw[idxOuterStart].y(), &okRef);
        if (okRef) {
            for (int k = idxOuterStart; k > iStart; --k) {
                bool okSeg = false;
                const QPointF segDir = normalize2D(
                    raw[k].x() - raw[k - 1].x(),
                    raw[k].y() - raw[k - 1].y(), &okSeg);
                if (okSeg && (segDir.x() * openDir.x() + segDir.y() * openDir.y()) < 0.88) {
                    iStart = k;
                    break;
                }
            }
        }
    }

    // 2. Symmetrically find trim index from end (B)
    int iEnd = raw.size() - 2;
    for (int i = raw.size() - 2; i >= 1; --i) {
        const double dB = dist2DPt(raw[i], B);
        const double dA = dist2DPt(raw[i], A);
        if (dB <= baseR && dA > 0.35 * chordLen) {
            iEnd = i - 1;
        } else if (dB > maxOuterR) {
            break;
        }
    }
    int idxOuterEnd = iEnd;
    for (int i = iEnd; i >= 1; --i) {
        if (dist2DPt(raw[i], B) >= maxOuterR) {
            idxOuterEnd = i;
            break;
        }
    }
    if (idxOuterEnd + 1 < iEnd && idxOuterEnd >= 1) {
        int refPrev = idxOuterEnd;
        for (int i = idxOuterEnd - 1; i >= 0; --i) {
            refPrev = i;
            if (dist2DPt(raw[i], raw[idxOuterEnd]) >= 140.0) break;
        }
        bool okRef = false;
        const QPointF openDir = normalize2D(
            raw[idxOuterEnd].x() - raw[refPrev].x(),
            raw[idxOuterEnd].y() - raw[refPrev].y(), &okRef);
        if (okRef) {
            for (int k = idxOuterEnd; k < iEnd; ++k) {
                bool okSeg = false;
                const QPointF segDir = normalize2D(
                    raw[k + 1].x() - raw[k].x(),
                    raw[k + 1].y() - raw[k].y(), &okSeg);
                if (okSeg && (segDir.x() * openDir.x() + segDir.y() * openDir.y()) < 0.88) {
                    iEnd = k;
                    break;
                }
            }
        }
    }

    if (iStart >= iEnd) {
        return makeDirectHermite(A, B, aFrom, aTo, 18);
    }

    // 3. Build tangent-continuous start transition (A -> raw[iStart])
    QVector<QPointF> result;
    result.reserve(raw.size() + 32);

    const QPointF pStart = raw[iStart];
    const double dStart = dist2DPt(A, pStart);
    const QPointF uStart = normalize2D(pStart.x() - A.x(), pStart.y() - A.y());
    const QPointF tA = blendStationExitTangent(aFrom, uStart);
    int fwdIdx = iStart;
    for (int i = iStart + 1; i <= iEnd; ++i) {
        fwdIdx = i;
        if (dist2DPt(raw[i], pStart) >= 160.0) break;
    }
    QPointF tStart = (fwdIdx > iStart)
        ? normalize2D(raw[fwdIdx].x() - pStart.x(), raw[fwdIdx].y() - pStart.y())
        : uStart;
    if (tStart.x() * uStart.x() + tStart.y() * uStart.y() < 0.25) {
        tStart = normalize2D(0.5 * tStart.x() + 0.5 * uStart.x(),
                             0.5 * tStart.y() + 0.5 * uStart.y());
    }
    const double hStart = 0.38 * dStart;
    constexpr int kBlendSteps = 12;
    for (int s = 0; s <= kBlendSteps; ++s) {
        result.push_back(evalCubicHermite(
            A, pStart,
            QPointF(tA.x() * hStart, tA.y() * hStart),
            QPointF(tStart.x() * hStart, tStart.y() * hStart),
            static_cast<double>(s) / kBlendSteps));
    }

    // 4. Open-line middle section: DP simplify + gentle Chaikin smoothing
    QVector<QPointF> middle;
    middle.reserve(iEnd - iStart + 1);
    for (int i = iStart; i <= iEnd; ++i) {
        middle.push_back(raw[i]);
    }
    middle = simplifyPolylineDP(middle, 6.0);
    middle = smoothChaikin(middle, 2);
    for (int i = 1; i < middle.size(); ++i) {
        result.push_back(middle[i]);
    }

    // 5. Build tangent-continuous end transition (raw[iEnd] -> B)
    const QPointF pEnd = raw[iEnd];
    const double dEnd = dist2DPt(pEnd, B);
    const QPointF uEnd = normalize2D(B.x() - pEnd.x(), B.y() - pEnd.y());
    const QPointF tBOut = blendStationExitTangent(aTo, QPointF(-uEnd.x(), -uEnd.y()));
    const QPointF tB(-tBOut.x(), -tBOut.y());
    int backIdx = iEnd;
    for (int i = iEnd - 1; i >= iStart; --i) {
        backIdx = i;
        if (dist2DPt(raw[i], pEnd) >= 160.0) break;
    }
    QPointF tEnd = (backIdx < iEnd)
        ? normalize2D(pEnd.x() - raw[backIdx].x(), pEnd.y() - raw[backIdx].y())
        : uEnd;
    if (tEnd.x() * uEnd.x() + tEnd.y() * uEnd.y() < 0.25) {
        tEnd = normalize2D(0.5 * tEnd.x() + 0.5 * uEnd.x(),
                           0.5 * tEnd.y() + 0.5 * uEnd.y());
    }
    const double hEnd = 0.38 * dEnd;
    for (int s = 1; s <= kBlendSteps; ++s) {
        result.push_back(evalCubicHermite(
            pEnd, B,
            QPointF(tEnd.x() * hEnd, tEnd.y() * hEnd),
            QPointF(tB.x() * hEnd, tB.y() * hEnd),
            static_cast<double>(s) / kBlendSteps));
    }

    return result;
}

enum class EndStubKind {
    None = 0,
    StopOnly = 1,  // Solid blue: stop only
    PassOnly = 2,  // Dashed violet: pass-through only
};

// Measure the displayed polyline so all three paths share the same distance scale.
double displayPolylineLength(const QVector<QPointF>& poly) {
    double length = 0.0;
    for (auto it = poly.cbegin(); it != poly.cend(); ++it) {
        if (it != poly.cbegin()) {
            length += dist2DPt(*(it - 1), *it);
        }
    }
    return length;
}

// Preserve intermediate vertices and interpolate the two trim boundaries.
QVector<QPointF> slicePolylineMiddle(const QVector<QPointF>& poly,
                                    double trimStartM,
                                    double trimEndM) {
    if (poly.size() < 2) return {};
    if (trimStartM <= 0.0 && trimEndM <= 0.0) return poly;

    const double totalM = displayPolylineLength(poly);
    const double startM = std::max(0.0, trimStartM);
    const double endM = totalM - std::max(0.0, trimEndM);
    if (endM <= startM) return {};

    QVector<QPointF> result;
    result.reserve(poly.size());
    double traversedM = 0.0;

    for (auto it = poly.cbegin() + 1; it != poly.cend(); ++it) {
        const QPointF& a = *(it - 1);
        const QPointF& b = *it;
        const double lengthM = dist2DPt(a, b);
        if (lengthM <= 0.0) continue;

        const double nextM = traversedM + lengthM;
        if (nextM > startM && traversedM < endM) {
            if (result.isEmpty()) {
                const double t = std::clamp((startM - traversedM) / lengthM, 0.0, 1.0);
                result.push_back(a + (b - a) * t);
            }

            if (nextM >= endM) {
                const double t = std::clamp((endM - traversedM) / lengthM, 0.0, 1.0);
                result.push_back(a + (b - a) * t);
                break;
            }
            result.push_back(b);
        }
        traversedM = nextM;
    }
    return result;
}

// Physical segment item with themed speed, ruler-status and delete-mode rendering.
class SegmentMapItem : public QGraphicsItem {
public:
    SegmentMapItem(const PhysicalSegment& seg,
                   const QVector<QPointF>& schematicPoly,
                   MapDisplayMode mode,
                   const RulerSegmentData* rulerData,
                   bool isSelected,
                   bool isHovered,
                   bool isHighlighted,
                   bool isDeleteMode,
                   bool fromIsWaypoint = false,
                   bool toIsWaypoint = false)
        : m_maxSpeedKmh(seg.maxSpeedKmh),
          m_mode(mode),
          m_hasRulerData(rulerData != nullptr && rulerData->hasBodyData),
          m_isSelected(isSelected),
          m_isHovered(isHovered),
          m_isHighlighted(isHighlighted),
          m_isDeleteMode(isDeleteMode) {
        if (rulerData) m_rulerData = *rulerData;
        const QVector<QPointF>& basePoly = schematicPoly.size() >= 2 ? schematicPoly : seg.polyline;
        const QVector<QPointF> offsetPoly = applyParallelVisualOffset(basePoly, seg.parallelIndex);
        const QVector<QPointF> displayPoly = simplifyPolylineDP(offsetPoly, 1.8);
        m_fullPath = polylineToScenePath(displayPoly);
        m_bounds = m_fullPath.boundingRect().adjusted(-20.0, -20.0, 20.0, 20.0);

        m_scenePoly.reserve(displayPoly.size());
        for (const QPointF& pt : displayPoly) {
            m_scenePoly.push_back(QPointF(pt.x(), -pt.y()));
        }

        // Split the displayed geometry once. No background masking is needed.
        m_middlePath = m_fullPath;
        if (m_mode == MapDisplayMode::RulerStatus && m_hasRulerData && seg.lengthM > 20.0) {
            const auto stubKind = [](bool isWaypoint, bool hasStop, bool hasPass) {
                if (isWaypoint || hasStop == hasPass) return EndStubKind::None;
                return hasStop ? EndStubKind::StopOnly : EndStubKind::PassOnly;
            };

            m_fromStubKind = stubKind(fromIsWaypoint,
                                      m_rulerData.fromHasStop,
                                      m_rulerData.fromHasPassThrough);
            m_toStubKind = stubKind(toIsWaypoint,
                                    m_rulerData.toHasStop,
                                    m_rulerData.toHasPassThrough);

            if (m_fromStubKind != EndStubKind::None || m_toStubKind != EndStubKind::None) {
                const double displayLengthM = displayPolylineLength(displayPoly);
                const double stubLenM = std::min({
                    0.32 * seg.lengthM,
                    0.32 * displayLengthM,
                    std::clamp(0.18 * seg.lengthM, 180.0, 900.0)
                });
                if (stubLenM > 0.0) {
                    const double trimStartM = m_fromStubKind != EndStubKind::None ? stubLenM : 0.0;
                    const double trimEndM = m_toStubKind != EndStubKind::None ? stubLenM : 0.0;

                    if (trimStartM > 0.0) {
                        m_fromStubPath = polylineToScenePath(
                            slicePolylineEnd(displayPoly, trimStartM, true));
                    }
                    if (trimEndM > 0.0) {
                        m_toStubPath = polylineToScenePath(
                            slicePolylineEnd(displayPoly, trimEndM, false));
                    }
                    m_middlePath = polylineToScenePath(
                        slicePolylineMiddle(displayPoly, trimStartM, trimEndM));
                }
            }
        }

        setData(kItemRoleKind, QStringLiteral("segment"));
        setData(kItemRoleSegmentId, seg.id);
        refreshZ();
    }

    const QVector<QPointF>& scenePoly() const { return m_scenePoly; }
    QRectF scenePolyBounds() const { return m_fullPath.boundingRect(); }

    void setDeleteMode(bool enabled) {
        if (m_isDeleteMode == enabled) return;
        m_isDeleteMode = enabled;
        refreshZ();
        update();
    }

    void setSelectedState(bool selected) {
        if (m_isSelected == selected) return;
        m_isSelected = selected;
        refreshZ();
        update();
    }

    void setHoveredState(bool hovered) {
        if (m_isHovered == hovered) return;
        m_isHovered = hovered;
        refreshZ();
        update();
    }

    QRectF boundingRect() const override {
        return m_bounds;
    }

    void paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) override {
        if (m_fullPath.isEmpty()) return;
        painter->setRenderHint(QPainter::Antialiasing, true);

        painter->setBrush(Qt::NoBrush);

        // Dash lengths are expressed in pen-width units. Scale the casing
        // pattern to keep its dashes aligned with the colored stroke.
        const auto drawStroke = [&](const QPainterPath& path,
                                    const QColor& color,
                                    qreal penWidth,
                                    qreal dashLength = 0.0,
                                    qreal gapLength = 0.0,
                                    bool withCasing = true) {
            if (path.isEmpty()) return;

            const auto stroke = [&](const QColor& strokeColor, qreal strokeWidth) {
                QPen pen(strokeColor, strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                pen.setCosmetic(true);
                if (dashLength > 0.0 && gapLength > 0.0) {
                    const qreal ratio = penWidth / strokeWidth;
                    pen.setDashPattern({dashLength * ratio, gapLength * ratio});
                }
                painter->setPen(pen);
                painter->drawPath(path);
            };

            if (withCasing) {
                stroke(QColor(255, 255, 255, 225), penWidth + 2.4);
            }
            stroke(color, penWidth);
        };

        // Delete targets take priority over all normal map encodings.
        if (m_isDeleteMode) {
            if (m_isHovered || m_isSelected) {
                drawStroke(m_fullPath, QColor(theme::kDanger), 5.2);
            } else {
                drawStroke(m_fullPath, QColor(theme::data::kMissing), 2.2, 0.0, 0.0, false);
            }
            return;
        }

        // Keep interaction feedback visible outside the white casing.
        if (m_isSelected || m_isHighlighted || m_isHovered) {
            QColor glowColor = m_isSelected
                ? QColor(theme::kAccentHover)
                : (m_isHighlighted ? QColor(theme::data::kPass) : QColor(theme::kTextPrimary));
            glowColor.setAlpha(m_isSelected ? 120 : (m_isHighlighted ? 135 : 65));

            const qreal baseWidth = m_mode == MapDisplayMode::Speed
                ? theme::speedBinForKmh(m_maxSpeedKmh).width
                : (m_hasRulerData ? 4.0 : 3.2);
            QPen glowPen(glowColor, baseWidth + (m_isSelected ? 6.4 : 4.8),
                         Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            glowPen.setCosmetic(true);
            painter->setPen(glowPen);
            painter->drawPath(m_fullPath);
        }

        if (m_mode == MapDisplayMode::Speed) {
            const theme::SpeedBin& bin = theme::speedBinForKmh(m_maxSpeedKmh);
            const qreal penWidth = bin.width + (m_isSelected ? 1.2 : 0.0);
            drawStroke(m_fullPath, QColor(bin.color), penWidth);
            return;
        }

        if (!m_hasRulerData) {
            drawStroke(m_fullPath, QColor(theme::data::kMissing),
                       m_isSelected ? 4.2 : 3.2, 5.0, 4.0);
            return;
        }

        drawStroke(m_middlePath, QColor(theme::data::kComplete),
                   m_isSelected ? 4.8 : 3.8);

        const auto drawStub = [&](const QPainterPath& path, EndStubKind kind) {
            if (path.isEmpty() || kind == EndStubKind::None) return;
            const qreal penWidth = m_isSelected ? 5.0 : 4.0;
            if (kind == EndStubKind::StopOnly) {
                drawStroke(path, QColor(theme::data::kStop), penWidth);
            } else {
                drawStroke(path, QColor(theme::data::kPass), penWidth, 4.5, 3.5);
            }
        };

        drawStub(m_fromStubPath, m_fromStubKind);
        drawStub(m_toStubPath, m_toStubKind);
    }

private:
    void refreshZ() {
        if (m_isDeleteMode) {
            setZValue(m_isHovered ? 15.0 : (m_isSelected ? 14.0 : 10.0));
            return;
        }
        setZValue(m_isSelected ? 14.0 : (m_isHighlighted ? 13.0 : (m_isHovered ? 12.0 : 10.0)));
    }

    double m_maxSpeedKmh;
    MapDisplayMode m_mode;
    bool m_hasRulerData = false;
    RulerSegmentData m_rulerData;
    bool m_isSelected = false;
    bool m_isHovered = false;
    bool m_isHighlighted = false;
    bool m_isDeleteMode = false;

    QPainterPath m_fullPath;
    QPainterPath m_middlePath;
    QRectF m_bounds;
    QVector<QPointF> m_scenePoly;
    QPainterPath m_fromStubPath;
    QPainterPath m_toStubPath;
    EndStubKind m_fromStubKind = EndStubKind::None;
    EndStubKind m_toStubKind = EndStubKind::None;
};

// Screen-size-invariant station markers: solid blue stops and hollow violet pass-through rings.
class StationMapItem : public QGraphicsItem {
public:
    explicit StationMapItem(const StationNode& node,
                            bool isSelected,
                            bool isHovered,
                            bool isHighlightedStop,
                            bool isHighlightedPass,
                            const QColor& statusColor = QColor())
        : m_node(node),
          m_isSelected(isSelected),
          m_isHovered(isHovered),
          m_isHighlightedStop(isHighlightedStop),
          m_isHighlightedPass(isHighlightedPass),
          m_statusColor(statusColor) {
        setPos(node.x, -node.y);
        setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        refreshZ();
        setData(kItemRoleKind, QStringLiteral("station"));
        setData(kItemRoleStationId, node.id);
    }

    void setSelectedState(bool selected) {
        if (m_isSelected == selected) return;
        m_isSelected = selected;
        refreshZ();
        update();
    }

    void setHoveredState(bool hovered) {
        if (m_isHovered == hovered) return;
        m_isHovered = hovered;
        refreshZ();
        update();
    }

    QRectF boundingRect() const override {
        return QRectF(-12.0, -12.0, 24.0, 24.0);
    }

    QPainterPath shape() const override {
        QPainterPath p;
        p.addEllipse(QPointF(0.0, 0.0), 8.0, 8.0);
        return p;
    }

    void paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) override {
        painter->setRenderHint(QPainter::Antialiasing, true);

        if (data(kItemRoleGrouped).toBool()) {
            painter->setPen(QPen(QColor(37, 99, 160), 1.6));
            painter->setBrush(Qt::NoBrush);
            painter->drawEllipse(QPointF(), 10, 10);
        }
        if (m_isHighlightedStop) {
            // Stop station: solid blue core with a soft blue halo.
            QColor halo(theme::data::kStop);
            halo.setAlpha(95);
            painter->setPen(Qt::NoPen);
            painter->setBrush(halo);
            painter->drawEllipse(QPointF(0.0, 0.0), 9.0, 9.0);
            painter->setPen(QPen(Qt::white, 2.0));
            painter->setBrush(QColor(theme::data::kStop));
            painter->drawEllipse(QPointF(0.0, 0.0), 5.6, 5.6);
            return;
        }

        if (m_isHighlightedPass) {
            // Pass-through station: white center with a crisp violet ring.
            QColor halo(theme::data::kPass);
            halo.setAlpha(70);
            painter->setPen(Qt::NoPen);
            painter->setBrush(halo);
            painter->drawEllipse(QPointF(0.0, 0.0), 7.5, 7.5);
            painter->setPen(QPen(QColor(theme::data::kPass), 2.2));
            painter->setBrush(Qt::white);
            painter->drawEllipse(QPointF(0.0, 0.0), 4.4, 4.4);
            return;
        }

        if (m_statusColor.isValid()) {
            const qreal coreR = m_isSelected ? 6.8 : (m_isHovered ? 6.2 : 5.4);
            const qreal haloR = coreR + 3.4;
            QColor halo = m_statusColor;
            halo.setAlpha(m_isHovered || m_isSelected ? 115 : 80);
            painter->setPen(Qt::NoPen);
            painter->setBrush(halo);
            painter->drawEllipse(QPointF(0.0, 0.0), haloR, haloR);
            painter->setPen(QPen(Qt::white, m_isSelected ? 2.2 : 1.8));
            painter->setBrush(m_statusColor);
            painter->drawEllipse(QPointF(0.0, 0.0), coreR, coreR);
            return;
        }

        if (m_node.isWaypoint) {
            const qreal r = m_isSelected ? 5.0 : (m_isHovered ? 4.4 : 3.6);
            QColor fillColor(15, 118, 110);  // Distinct slate-teal for junction/waypoint
            if (m_isSelected) {
                fillColor = QColor(37, 99, 235);
            } else if (m_isHovered) {
                fillColor = QColor(2, 132, 199);
            }
            QPolygonF diamond;
            diamond << QPointF(0.0, -r) << QPointF(r, 0.0) << QPointF(0.0, r) << QPointF(-r, 0.0);
            painter->setPen(QPen(Qt::white, m_isSelected ? 1.8 : 1.3));
            painter->setBrush(fillColor);
            painter->drawPolygon(diamond);
            return;
        }

        const qreal radius = m_isSelected ? 5.5 : (m_isHovered ? 4.8 : 3.8);
        QColor fillColor(30, 41, 59);
        if (m_isSelected) {
            fillColor = QColor(37, 99, 235);
        } else if (m_isHovered) {
            fillColor = QColor(59, 130, 246);
        }

        painter->setPen(QPen(Qt::white, m_isSelected ? 2.0 : 1.4));
        painter->setBrush(fillColor);
        painter->drawEllipse(QPointF(0.0, 0.0), radius, radius);
    }

private:
    void refreshZ() {
        setZValue((m_isHighlightedStop || m_isHighlightedPass || m_isSelected || m_statusColor.isValid())
                      ? 24.0
                      : (m_node.isWaypoint ? 18.0 : 22.0));
    }

    StationNode m_node;
    bool m_isSelected = false;
    bool m_isHovered = false;
    bool m_isHighlightedStop = false;
    bool m_isHighlightedPass = false;
    QColor m_statusColor;
};

double chooseNiceGridStep(double pixelsPerMeter) {
    const double targetMeters = 110.0 / std::max(1e-6, pixelsPerMeter);
    const double candidates[] = {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0};
    for (double step : candidates) {
        if (step >= targetMeters) return step;
    }
    return 10000.0;
}

double chooseNiceScaleBarMeters(double pixelsPerMeter) {
    const double targetMeters = 130.0 / std::max(1e-6, pixelsPerMeter);
    const double candidates[] = {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0};
    double best = candidates[0];
    for (double c : candidates) {
        if (c <= targetMeters) best = c;
        else break;
    }
    return best;
}

QString formatDistanceLabel(double meters) {
    if (meters >= 1000.0) {
        const double km = meters / 1000.0;
        if (std::abs(km - std::round(km)) < 1e-3) {
            return QStringLiteral("%1 km").arg(static_cast<int>(std::round(km)));
        }
        return QStringLiteral("%1 km").arg(km, 0, 'f', 1);
    }
    return QStringLiteral("%1 m").arg(static_cast<int>(std::round(meters)));
}

}  // namespace

MapCanvas::MapCanvas(QWidget* parent)
    : QGraphicsView(parent), m_scene(new QGraphicsScene(this)) {
    m_scene->setItemIndexMethod(QGraphicsScene::NoIndex);
#ifdef Q_OS_WIN
    setViewport(new QOpenGLWidget(this));
#endif
    setScene(m_scene);
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMouseTracking(true);
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::OpenHandCursor);
    m_hudUpdateTimer.start();
}

void MapCanvas::setRelations(const StationRelations& relations, bool manager) {
    m_relations = relations;
    m_manager = manager;
}

void MapCanvas::locateStation(const QString& id) {
    if (!m_model || !m_model->nodes.contains(id)) return;
    const auto n = m_model->nodes.value(id);
    if (currentPixelsPerMeter() < 0.4) setTransform(QTransform::fromScale(0.4,0.4));
    m_selectedStationId = id;
    m_highlightedStations.insert(id);
    rebuildScene();
    const auto item = m_stationItemsById.value(id);
    centerOn(item ? item->scenePos() : QPointF(n.x,-n.y));
}

void MapCanvas::setModel(const ProfilerModel* model) {
    m_model = model;
    m_hasFittedOnce = false;
    m_selectedSegmentId.clear();
    m_selectedStationId.clear();
    m_hoveredSegmentId.clear();
    m_hoveredStationId.clear();
    rebuildScene();
    if (m_model && m_model->hasValidMap()) {
        fitMapToView();
    }
}

void MapCanvas::refreshVisuals() {
    if (m_model && !m_model->segments.contains(m_selectedSegmentId)) {
        m_selectedSegmentId.clear();
    }
    rebuildScene();
}

void MapCanvas::clearMap() {
    m_model = nullptr;
    m_hasFittedOnce = false;
    m_selectedSegmentId.clear();
    m_selectedStationId.clear();
    m_hoveredSegmentId.clear();
    m_hoveredStationId.clear();
    m_highlightedSegments.clear();
    m_stationItems.clear();
    m_stationItemsById.clear();
    m_segmentItemsById.clear();
    m_segmentHits.clear();
    m_visibleStations.clear();
    m_labelStations.clear();
    m_cachedLabelFontPt = -1.0;
    m_baseLabelWidths.clear();
    m_focusLabelWidths.clear();
    m_scene->clear();
    viewport()->update();
}

void MapCanvas::setDisplayMode(MapDisplayMode mode) {
    if (m_mode == mode) return;
    m_mode = mode;
    rebuildScene();
}

void MapCanvas::setActiveRulerId(const QString& rulerId) {
    if (m_activeRulerId == rulerId) return;
    m_activeRulerId = rulerId;
    rebuildScene();
}

void MapCanvas::setHighlightedSegments(const QSet<QString>& segmentIds) {
    m_highlightedSegments = segmentIds;
    rebuildScene();
}

void MapCanvas::setHighlightedStations(const QSet<QString>& stationIds) {
    m_highlightedStations = stationIds;
    rebuildScene();
}

void MapCanvas::setHighlightedPassStations(const QSet<QString>& stationIds) {
    m_highlightedPassStations = stationIds;
    rebuildScene();
}

void MapCanvas::setStationStatusColors(const QHash<QString, QColor>& stationColors) {
    m_stationStatusColors = stationColors;
    rebuildScene();
}

void MapCanvas::setSelectedSegmentId(const QString& segmentId) {
    updateItemSelectionState(QString(), segmentId);
}

void MapCanvas::clearTransientSelection() {
    updateItemHoverState(QString(), QString());
    updateItemSelectionState(QString(), QString());
}

void MapCanvas::updateItemHoverState(const QString& newHoverSt, const QString& newHoverSeg) {
    if (newHoverSt == m_hoveredStationId && newHoverSeg == m_hoveredSegmentId) return;
    if (!m_hoveredStationId.isEmpty()) {
        if (auto* it = static_cast<StationMapItem*>(m_stationItemsById.value(m_hoveredStationId, nullptr))) {
            it->setHoveredState(false);
        }
    }
    if (!m_hoveredSegmentId.isEmpty()) {
        if (auto* it = static_cast<SegmentMapItem*>(m_segmentItemsById.value(m_hoveredSegmentId, nullptr))) {
            it->setHoveredState(false);
        }
    }
    m_hoveredStationId = newHoverSt;
    m_hoveredSegmentId = newHoverSeg;
    if (!m_hoveredStationId.isEmpty()) {
        if (auto* it = static_cast<StationMapItem*>(m_stationItemsById.value(m_hoveredStationId, nullptr))) {
            it->setHoveredState(true);
        }
    }
    if (!m_hoveredSegmentId.isEmpty()) {
        if (auto* it = static_cast<SegmentMapItem*>(m_segmentItemsById.value(m_hoveredSegmentId, nullptr))) {
            it->setHoveredState(true);
        }
    }
    viewport()->update();
}

void MapCanvas::updateItemSelectionState(const QString& newSelSt, const QString& newSelSeg) {
    if (newSelSt == m_selectedStationId && newSelSeg == m_selectedSegmentId) return;
    if (!m_selectedStationId.isEmpty()) {
        if (auto* it = static_cast<StationMapItem*>(m_stationItemsById.value(m_selectedStationId, nullptr))) {
            it->setSelectedState(false);
        }
    }
    if (!m_selectedSegmentId.isEmpty()) {
        if (auto* it = static_cast<SegmentMapItem*>(m_segmentItemsById.value(m_selectedSegmentId, nullptr))) {
            it->setSelectedState(false);
        }
    }
    m_selectedStationId = newSelSt;
    m_selectedSegmentId = newSelSeg;
    if (!m_selectedStationId.isEmpty()) {
        if (auto* it = static_cast<StationMapItem*>(m_stationItemsById.value(m_selectedStationId, nullptr))) {
            it->setSelectedState(true);
        }
    }
    if (!m_selectedSegmentId.isEmpty()) {
        if (auto* it = static_cast<SegmentMapItem*>(m_segmentItemsById.value(m_selectedSegmentId, nullptr))) {
            it->setSelectedState(true);
        }
    }
    viewport()->update();
}

void MapCanvas::setDeleteMode(bool enabled) {
    if (m_deleteMode == enabled) return;
    m_deleteMode = enabled;

    // Preserve cached geometry, hit tests, selection and the current view transform.
    for (auto it = m_segmentItemsById.constBegin(); it != m_segmentItemsById.constEnd(); ++it) {
        static_cast<SegmentMapItem*>(it.value())->setDeleteMode(enabled);
    }
    viewport()->update();
}

void MapCanvas::rebuildScene() {
    m_stationItems.clear();
    m_stationItemsById.clear();
    m_segmentItemsById.clear();
    m_segmentHits.clear();
    m_visibleStations.clear();
    m_labelStations.clear();
    m_cachedLabelFontPt = -1.0;
    m_baseLabelWidths.clear();
    m_focusLabelWidths.clear();
    m_scene->clear();

    if (!m_model || !m_model->hasValidMap()) {
        viewport()->update();
        return;
    }

    const MapInfo& mi = m_model->mapInfo;
    const double pad = std::max(mi.widthM, mi.heightM) * 0.6;
    m_scene->setSceneRect(mi.minX - pad, -mi.maxY - pad, mi.widthM + 2.0 * pad, mi.heightM + 2.0 * pad);

    const RulerProfile* activeRuler = m_model->findRuler(m_activeRulerId);
    auto schematicAnchors = computeBaseSchematicStationAnchors(*m_model);
    m_connected.clear();
    m_members.clear();
    m_hasGroups = false;
    for (const auto& seg : m_model->segments) {
        m_connected.insert(seg.fromNodeId);
        m_connected.insert(seg.toNodeId);
    }
    QSet<QString> shown = m_connected;
    for (const auto& n : m_model->nodes) {
        if (m_connected.isEmpty() || m_stationStatusColors.contains(n.id)
            || m_highlightedStations.contains(n.id) || n.id == m_selectedStationId)
            shown.insert(n.id);
    }
    QMap<QString,QString> captions;
    QSet<QString> collapsed, handled;
    const double ppm = std::max(0.001,currentPixelsPerMeter());
    auto arrange = [&](QStringList ids, const QString& mode, const QString& name) {
        ids.removeDuplicates();
        if (ids.size() < 2) return;
        m_hasGroups = true;
        std::sort(ids.begin(),ids.end(),[&](const QString& a,const QString& b){
            const bool fa = freightNode(m_model->nodes[a]), fb = freightNode(m_model->nodes[b]);
            return fa != fb ? !fa : a < b;
        });
        const auto primary = ids.first();
        const auto base = schematicAnchors.value(primary);
        double span = 0;
        for (const auto& id : ids) {
            handled.insert(id);
            shown.insert(id);
            span = std::max(span,dist2DPt(base.pos,schematicAnchors.value(id).pos));
        }
        const bool fold = mode == "together" || (mode != "apart" && span*ppm < 26);
        if (fold) {
            m_members[primary] = ids;
            captions[primary] = name.isEmpty() ? m_model->nodes[primary].name : name;
            for (const auto& id : ids.mid(1)) {
                schematicAnchors[id].pos = base.pos;
                collapsed.insert(id);
            }
        } else {
            // Keep real separation where possible. Fan out coincident symbols only.
            const QPointF normal = base.hasAxis ? QPointF(-base.axis.y(),base.axis.x()) : QPointF(0,1);
            QList<QPointF> placed;
            for (const auto& id : ids) {
                auto& pos = schematicAnchors[id].pos;
                int slot = 0;
                while (std::any_of(placed.begin(),placed.end(),[&](QPointF q){return dist2DPt(pos,q)*ppm < 21;})) {
                    ++slot;
                    pos = base.pos + normal * (double((slot+1)/2)*(slot%2 ? 1 : -1)*25.0/ppm);
                }
                placed.append(pos);
            }
        }
    };
    for (const auto& g : m_relations.groups) {
        QStringList ids;
        for (const auto& id : g.members)
            if (m_model->nodes.contains(id) && !m_model->nodes[id].isWaypoint) ids.append(id);
        arrange(ids,g.display,g.name);
    }
    // 1. Physical station-to-station segments (schematic display only; exact model data untouched)
    m_segmentHits.reserve(m_model->segments.size());
    for (auto it = m_model->segments.constBegin(); it != m_model->segments.constEnd(); ++it) {
        const PhysicalSegment& seg = it.value();
        const RulerSegmentData* rsd = nullptr;
        if (activeRuler) {
            const auto rit = activeRuler->segments.constFind(seg.id);
            if (rit != activeRuler->segments.constEnd()) {
                rsd = &rit.value();
            }
        }
        const QVector<QPointF> schematicPoly = buildSchematicSegmentPolyline(seg, schematicAnchors);
        auto* item = new SegmentMapItem(
            seg, schematicPoly, m_mode, rsd,
            seg.id == m_selectedSegmentId,
            seg.id == m_hoveredSegmentId,
            m_highlightedSegments.contains(seg.id),
            m_deleteMode,
            m_model->nodes.value(seg.fromNodeId).isWaypoint,
            m_model->nodes.value(seg.toNodeId).isWaypoint);
        m_scene->addItem(item);
        m_segmentItemsById.insert(seg.id, item);

        CachedSegmentHit hit;
        hit.id = seg.id;
        hit.sceneBounds = item->scenePolyBounds();
        hit.scenePoly = item->scenePoly();
        m_segmentHits.push_back(std::move(hit));
    }

    // 2. Rail stations & waypoints (when segments exist, only show stations actually connected to rail segments
    //    so legacy saves containing unrelated bus/tram stops never clutter the map)
    m_visibleStations.reserve(shown.size());
    for (const auto& n : m_model->nodes) {
        if (!shown.contains(n.id) || collapsed.contains(n.id)) continue;
        StationNode visualNode = n;
        const auto pos = schematicAnchors.value(n.id).pos;
        visualNode.x = pos.x();
        visualNode.y = pos.y();
        const auto ids = m_members.value(n.id,QStringList{n.id});
        bool stop = false, pass = false;
        QColor status;
        for (const auto& id : ids) {
            stop |= m_highlightedStations.contains(id);
            pass |= m_highlightedPassStations.contains(id);
            if (m_stationStatusColors.contains(id)) status = m_stationStatusColors[id];
        }
        auto* item = new StationMapItem(visualNode, ids.contains(m_selectedStationId),
            ids.contains(m_hoveredStationId),stop,pass,status);
        item->setData(kItemRoleGrouped,ids.size()>1);
        item->setVisible(m_showStations);
        m_scene->addItem(item);
        m_stationItems.push_back(item);
        for (const auto& id : ids) {
            m_stationItemsById.insert(id,item);
            const auto& node = m_model->nodes[id];
            m_visibleStations.append({id,node.name,item->scenePos(),node.isWaypoint});
        }
        m_labelStations.append({n.id,captions.value(n.id,n.name),item->scenePos(),n.isWaypoint});
    }

    viewport()->update();
}

void MapCanvas::fitMapToView() {
    if (!m_model || !m_model->hasValidMap()) return;
    const MapInfo& mi = m_model->mapInfo;
    const double marginX = mi.widthM * 0.05;
    const double marginY = mi.heightM * 0.05;
    const QRectF mapRect(mi.minX - marginX, -mi.maxY - marginY,
                         mi.widthM + 2.0 * marginX, mi.heightM + 2.0 * marginY);
    resetTransform();
    fitInView(mapRect, Qt::KeepAspectRatio);
    if (m_hasGroups) rebuildScene();
    if (viewport()->width() >= 150 && viewport()->height() >= 150) {
        m_hasFittedOnce = true;
    }
    viewport()->update();
}

void MapCanvas::setShowGrid(bool visible) {
    m_showGrid = visible;
    viewport()->update();
}

void MapCanvas::setShowStations(bool visible) {
    m_showStations = visible;
    for (QGraphicsItem* item : m_stationItems) {
        item->setVisible(visible);
    }
    viewport()->update();
}

void MapCanvas::setShowStationLabels(bool visible) {
    m_showStationLabels = visible;
    viewport()->update();
}

double MapCanvas::currentPixelsPerMeter() const {
    return std::abs(transform().m11());
}

QString MapCanvas::pickStationAt(const QPoint& viewPos) const {
    if (!m_showStations || m_visibleStations.isEmpty()) return {};
    constexpr double kMaxDistSq = 9.0 * 9.0;
    QString bestId;
    double bestDistSq = kMaxDistSq;
    for (const auto& st : m_visibleStations) {
        const QPoint vp = mapFromScene(st.scenePos);
        const double dx = vp.x() - viewPos.x();
        const double dy = vp.y() - viewPos.y();
        const double dSq = dx * dx + dy * dy;
        if (dSq <= bestDistSq) {
            bestDistSq = dSq;
            bestId = st.id;
        }
    }
    return bestId;
}

QString MapCanvas::pickSegmentAt(const QPoint& viewPos) const {
    if (m_segmentHits.isEmpty()) return {};
    const QPointF scenePos = mapToScene(viewPos);
    const double ppm = std::max(1e-6, currentPixelsPerMeter());
    const double tolM = std::max(8.0 / ppm, 12.0);
    const double tolSq = tolM * tolM;

    QString bestId;
    double bestDistSq = tolSq;
    for (const auto& seg : m_segmentHits) {
        if (!seg.sceneBounds.adjusted(-tolM, -tolM, tolM, tolM).contains(scenePos)) continue;
        const auto& poly = seg.scenePoly;
        for (int i = 1; i < poly.size(); ++i) {
            const double dSq = pointToSegmentDistSq(scenePos, poly[i - 1], poly[i]);
            if (dSq < bestDistSq) {
                bestDistSq = dSq;
                bestId = seg.id;
            }
        }
    }
    return bestId;
}

void MapCanvas::wheelEvent(QWheelEvent* event) {
    if (!m_model || !m_model->hasValidMap()) {
        event->ignore();
        return;
    }

    const int delta = event->angleDelta().y();
    if (delta == 0) return;

    const double factor = std::pow(1.0015, delta);
    const double curScale = currentPixelsPerMeter();
    const double nextScale = curScale * factor;

    const double maxDim = std::max(m_model->mapInfo.widthM, m_model->mapInfo.heightM);
    const double minAllowed = std::min(0.015, 220.0 / std::max(1000.0, maxDim));
    const double maxAllowed = 8.0;

    if (nextScale < minAllowed || nextScale > maxAllowed) {
        event->accept();
        return;
    }

    scale(factor, factor);
    if (m_hasGroups) rebuildScene();
    viewport()->update();
    event->accept();
}

void MapCanvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_model && m_model->hasValidMap()) {
        const QPointF vp = event->pos();
        if (m_hudToggleRect.contains(vp)) {
            m_hudCollapsed = !m_hudCollapsed;
            viewport()->update();
            event->accept();
            return;
        }
        if (m_legendToggleRect.contains(vp)) {
            m_legendCollapsed = !m_legendCollapsed;
            viewport()->update();
            event->accept();
            return;
        }
        if (m_hudRect.contains(vp)) {
            m_draggingOverlay = 1;
            m_overlayDragStart = event->pos();
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
        if (m_legendRect.contains(vp)) {
            m_draggingOverlay = 2;
            m_overlayDragStart = event->pos();
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton) {
        m_pressPos = event->pos();
        m_lastPanPos = event->pos();
        m_didDrag = false;
        m_isPanning = true;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void MapCanvas::mouseMoveEvent(QMouseEvent* event) {
    m_lastCursorViewPos = event->pos();

    if (m_draggingOverlay != 0) {
        const QPoint delta = event->pos() - m_overlayDragStart;
        m_overlayDragStart = event->pos();
        if (m_draggingOverlay == 1) {
            m_hudOffset += delta;
        } else if (m_draggingOverlay == 2) {
            m_legendOffset += delta;
        }
        viewport()->update();
        event->accept();
        return;
    }

    if (m_model && m_model->hasValidMap()) {
        const QPointF scenePos = mapToScene(event->pos());
        const double wx = scenePos.x();
        const double wy = -scenePos.y();
        m_lastWorldPos = QPointF(wx, wy);
        const MapInfo& mi = m_model->mapInfo;
        m_cursorInsideMap = (wx >= mi.minX && wx <= mi.maxX && wy >= mi.minY && wy <= mi.maxY);

        if (!m_isPanning) {
            const QString newHoverSt = pickStationAt(event->pos());
            const QString newHoverSeg = newHoverSt.isEmpty() ? pickSegmentAt(event->pos()) : QString();
            if (newHoverSt != m_hoveredStationId || newHoverSeg != m_hoveredSegmentId) {
                updateItemHoverState(newHoverSt, newHoverSeg);
                m_hudUpdateTimer.restart();
            } else if ((!m_hoveredSegmentId.isEmpty() || !m_hudCollapsed) &&
                       m_hudUpdateTimer.elapsed() >= 20) {
                m_hudUpdateTimer.restart();
                viewport()->update();
            }
        }
    }

    if (m_isPanning) {
        const QPoint delta = event->pos() - m_lastPanPos;
        if ((event->pos() - m_pressPos).manhattanLength() > 4) {
            m_didDrag = true;
        }
        m_lastPanPos = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }

    QGraphicsView::mouseMoveEvent(event);
}

void MapCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (m_draggingOverlay != 0 && event->button() == Qt::LeftButton) {
        m_draggingOverlay = 0;
        setCursor(Qt::OpenHandCursor);
        event->accept();
        return;
    }
    if (m_isPanning && (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton)) {
        m_isPanning = false;
        setCursor(Qt::OpenHandCursor);

        if (!m_didDrag && event->button() == Qt::LeftButton && m_model && m_model->hasValidMap()) {
            struct StationCandidate {
                QString id;
                QString name;
                bool isWaypoint = false;
                bool isFreight = false;
                double distancePx = 0.0;
            };

            constexpr double kStationPickRadiusPx = 16.0;
            const QPoint clickPos = event->pos();
            QVector<StationCandidate> candidates;

            if (m_showStations) {
                for (const auto& st : m_visibleStations) {
                    const QPoint vp = mapFromScene(st.scenePos);
                    const double dx = static_cast<double>(vp.x()) - clickPos.x();
                    const double dy = static_cast<double>(vp.y()) - clickPos.y();
                    const double distancePx = std::hypot(dx, dy);
                    if (distancePx > kStationPickRadiusPx) continue;

                    candidates.push_back({
                        st.id,
                        st.name,
                        st.isWaypoint,
                        freightNode(m_model->nodes[st.id]),
                        distancePx
                    });
                }
            }

            if (candidates.isEmpty()) {
                const QString segId = pickSegmentAt(event->pos());
                if (!segId.isEmpty()) {
                    updateItemSelectionState(QString(), segId);
                    emit segmentClicked(segId);
                } else {
                    updateItemSelectionState(QString(), QString());
                    emit emptyClicked();
                }
            } else if (candidates.size() == 1) {
                const QString stId = candidates.front().id;
                updateItemSelectionState(stId, QString());
                emit stationClicked(stId);
            } else {
                std::sort(candidates.begin(), candidates.end(),
                          [](const StationCandidate& a, const StationCandidate& b) {
                    if (a.isWaypoint != b.isWaypoint) return !a.isWaypoint;
                    if (a.isFreight != b.isFreight) return !a.isFreight;
                    if (a.distancePx != b.distancePx) return a.distancePx < b.distancePx;
                    return a.id < b.id;
                });

                QMenu menu(this);
                menu.setTitle(tpft::i18n::tr("车站选择", "Station Picker"));
                for (const auto& candidate : candidates) {
                    QString label = candidate.isWaypoint
                        ? candidate.name + tpft::i18n::tr(" [路径点]", " [Waypoint]")
                        : candidate.name;
                    if (!candidate.isWaypoint && m_manager) {
                        label += QStringLiteral("  ·  ") + candidate.id;
                        if (!m_connected.contains(candidate.id))
                            label += tpft::i18n::tr("  [暂无路段]", "  [No segments]");
                    }
                    // Escape menu mnemonics so station names display literally.
                    label.replace(QStringLiteral("&"), QStringLiteral("&&"));
                    QAction* action = menu.addAction(label);
                    action->setData(candidate.id);
                }

                QAction* manage = nullptr;
                if (m_manager && !candidates.first().isWaypoint) {
                    menu.addSeparator();
                    manage = menu.addAction(tpft::i18n::tr("管理车站关联…", "Manage stations…"));
                }
                if (QAction* chosen = menu.exec(event->globalPosition().toPoint())) {
                    if (chosen == manage) {
                        emit manageStationRequested(candidates.first().id);
                        event->accept();
                        return;
                    }
                    const QString chosenId = chosen->data().toString();
                    updateItemSelectionState(chosenId, QString());
                    emit stationClicked(chosenId);
                }
            }
        }
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void MapCanvas::contextMenuEvent(QContextMenuEvent* event) {
    if (!m_model || !m_model->hasValidMap()) return;
    if (m_manager) {
        const auto id = pickStationAt(event->pos());
        if (!id.isEmpty() && !m_model->nodes.value(id).isWaypoint) {
            QMenu options(this);
            auto* action = options.addAction(tpft::i18n::tr("管理车站关联…", "Manage stations…"));
            if (options.exec(event->globalPos()) == action) emit manageStationRequested(id);
            return;
        }
    }
    const QString segId = pickSegmentAt(event->pos());
    if (segId.isEmpty()) return;

    updateItemSelectionState(QString(), segId);
    emit segmentClicked(segId);

    QMenu menu(this);
    QAction* delAct = menu.addAction(tpft::i18n::tr(
        "删除该路段（将清空经过此路段的全部标尺数据）...",
        "Delete Segment (clears all ruler data for this segment)..."));
    if (menu.exec(event->globalPos()) == delAct) {
        emit segmentDeleteRequested(segId);
    }
}

void MapCanvas::keyPressEvent(QKeyEvent* event) {
    if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) && !m_selectedSegmentId.isEmpty()) {
        emit segmentDeleteRequested(m_selectedSegmentId);
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void MapCanvas::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    if (m_model && m_model->hasValidMap() && !m_hasFittedOnce &&
        viewport()->width() >= 150 && viewport()->height() >= 150) {
        fitMapToView();
    }
}

void MapCanvas::showEvent(QShowEvent* event) {
    QGraphicsView::showEvent(event);
    if (m_model && m_model->hasValidMap() && !m_hasFittedOnce &&
        viewport()->width() >= 150 && viewport()->height() >= 150) {
        fitMapToView();
    }
}

void MapCanvas::drawBackground(QPainter* painter, const QRectF& rect) {
    // Low-saturation light cartographic canvas (OpenRailwayMap / Carto Positron style)
    painter->fillRect(rect, QColor(QStringLiteral("#E2E8F0")));

    if (!m_model || !m_model->hasValidMap()) return;

    const MapInfo& mi = m_model->mapInfo;
    const QRectF mapRect(mi.minX, -mi.maxY, mi.widthM, mi.heightM);

    // Clean off-white playable map surface
    painter->fillRect(mapRect, QColor(QStringLiteral("#F8FAFC")));

    // Adaptive kilometer grid clipped to playable map
    if (m_showGrid) {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        painter->setClipRect(mapRect);

        const double step = chooseNiceGridStep(currentPixelsPerMeter());
        QPen gridPen(QColor(203, 213, 225, 130), 1.0);
        gridPen.setCosmetic(true);
        QPen axisPen(QColor(148, 163, 184, 175), 1.2);
        axisPen.setCosmetic(true);

        QVector<QLineF> gridLines;
        QVector<QLineF> axisLines;

        const double startX = std::floor(std::max(rect.left(), mapRect.left()) / step) * step;
        const double endX = std::min(rect.right(), mapRect.right());
        for (double x = startX; x <= endX; x += step) {
            if (std::abs(x) < 1e-3) {
                axisLines.push_back(QLineF(x, mapRect.top(), x, mapRect.bottom()));
            } else {
                gridLines.push_back(QLineF(x, mapRect.top(), x, mapRect.bottom()));
            }
        }

        const double startY = std::floor(std::max(rect.top(), mapRect.top()) / step) * step;
        const double endY = std::min(rect.bottom(), mapRect.bottom());
        for (double y = startY; y <= endY; y += step) {
            if (std::abs(y) < 1e-3) {
                axisLines.push_back(QLineF(mapRect.left(), y, mapRect.right(), y));
            } else {
                gridLines.push_back(QLineF(mapRect.left(), y, mapRect.right(), y));
            }
        }
        if (!gridLines.isEmpty()) {
            painter->setPen(gridPen);
            painter->drawLines(gridLines);
        }
        if (!axisLines.isEmpty()) {
            painter->setPen(axisPen);
            painter->drawLines(axisLines);
        }
        painter->restore();
    }

    // Map boundary border
    QPen borderPen(QColor(QStringLiteral("#94A3B8")), 1.8);
    borderPen.setCosmetic(true);
    painter->setPen(borderPen);
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(mapRect);
}

void MapCanvas::ensureLabelCache(qreal basePt, const QFont& baseFont, const QFont& focusFont) const {
    if (std::abs(m_cachedLabelFontPt - basePt) < 1e-3 && !m_baseLabelWidths.isEmpty()) return;
    m_cachedLabelFontPt = basePt;
    m_baseLabelWidths.clear();
    m_focusLabelWidths.clear();
    const QFontMetricsF baseFm(baseFont);
    const QFontMetricsF focusFm(focusFont);
    m_cachedBaseHeight = baseFm.height();
    m_cachedBaseAscent = baseFm.ascent();
    m_cachedFocusHeight = focusFm.height();
    m_cachedFocusAscent = focusFm.ascent();
    m_baseLabelWidths.reserve(m_labelStations.size());
    m_focusLabelWidths.reserve(m_labelStations.size());
    for (const auto& st : m_labelStations) {
        m_baseLabelWidths.insert(st.id, baseFm.horizontalAdvance(st.name));
        m_focusLabelWidths.insert(st.id, focusFm.horizontalAdvance(st.name));
    }
}

void MapCanvas::drawForeground(QPainter* painter, const QRectF&) {
    if (!m_model || !m_model->hasValidMap()) return;

    painter->save();
    painter->resetTransform();

    const int vw = viewport()->width();
    const int vh = viewport()->height();
    const double ppm = currentPixelsPerMeter();

    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    // 1. Collision-avoiding compact station labels (using cached station list & cached font metrics)
    if (m_showStations && m_showStationLabels && !m_labelStations.isEmpty()) {
        const qreal basePt = (ppm < 0.08) ? 8.0 : ((ppm < 0.25) ? 8.5 : 9.0);
        QFont baseFont = painter->font();
        baseFont.setPointSizeF(basePt);
        baseFont.setBold(false);

        QFont focusFont = baseFont;
        focusFont.setPointSizeF(basePt + 0.8);
        focusFont.setBold(true);

        QFont wpFont = baseFont;
        wpFont.setPointSizeF(std::max(7.2, basePt - 0.8));
        wpFont.setBold(false);

        ensureLabelCache(basePt, baseFont, focusFont);

        QVector<QRectF> placedBoxes;
        placedBoxes.reserve(64);

        auto drawStationLabel = [&](const CachedStationEntry& st, bool isSelected, bool isHovered) {
            const bool isPriority = isSelected || isHovered;
            const QPoint vp = mapFromScene(st.scenePos);
            if (vp.x() < -60 || vp.x() > vw + 60 || vp.y() < -30 || vp.y() > vh + 30) return;

            const qreal tw = isPriority ? m_focusLabelWidths.value(st.id, 40.0) : m_baseLabelWidths.value(st.id, 40.0);
            const qreal th = isPriority ? m_cachedFocusHeight : m_cachedBaseHeight;
            const qreal asc = isPriority ? m_cachedFocusAscent : m_cachedBaseAscent;

            const qreal lx = vp.x() - tw * 0.5;
            const qreal ly = vp.y() + 7.5;
            const QRectF box(lx - 3.0, ly - 1.0, tw + 6.0, th + 2.0);

            if (!isPriority) {
                for (const QRectF& prev : placedBoxes) {
                    if (box.adjusted(-2.0, -1.0, 2.0, 1.0).intersects(prev)) {
                        return;
                    }
                }
            }
            placedBoxes.push_back(box);

            if (isPriority) {
                painter->setFont(focusFont);
                painter->setPen(QPen(isSelected ? QColor(37, 99, 235) : QColor(100, 116, 139), 1.0));
                painter->setBrush(QColor(255, 255, 255, 240));
                painter->drawRoundedRect(box, 3.0, 3.0);
                painter->setPen(QColor(15, 23, 42));
                painter->drawText(QPointF(lx, ly + asc), st.name);
            } else if (st.isWaypoint) {
                painter->setFont(wpFont);
                painter->setPen(QColor(255, 255, 255, 215));
                painter->drawText(QPointF(lx + 1.0, ly + asc + 1.0), st.name);
                painter->setPen(QColor(15, 118, 110, 225));
                painter->drawText(QPointF(lx, ly + asc), st.name);
            } else {
                painter->setFont(baseFont);
                painter->setPen(QColor(255, 255, 255, 220));
                painter->drawText(QPointF(lx + 1.0, ly + asc + 1.0), st.name);
                painter->setPen(QColor(30, 41, 59, 235));
                painter->drawText(QPointF(lx, ly + asc), st.name);
            }
        };

        // Priority pass: selected & hovered first
        if (!m_selectedStationId.isEmpty() || !m_hoveredStationId.isEmpty()) {
            for (const auto& st : m_labelStations) {
                if (st.id == m_selectedStationId) {
                    drawStationLabel(st, true, false);
                } else if (st.id == m_hoveredStationId) {
                    drawStationLabel(st, false, true);
                }
            }
        }
        // Regular pass 1: regular stations first (higher visual priority than waypoints)
        for (const auto& st : m_labelStations) {
            if (st.isWaypoint || st.id == m_selectedStationId || st.id == m_hoveredStationId) continue;
            drawStationLabel(st, false, false);
        }
        // Regular pass 2: recognized '#' waypoints / 线路所 (slightly subordinate to stations)
        for (const auto& st : m_labelStations) {
            if (!st.isWaypoint || st.id == m_selectedStationId || st.id == m_hoveredStationId) continue;
            drawStationLabel(st, false, false);
        }
    }

    // 2. Hover tooltip showing Global Corridor Name(s) when hovering any segment
    if (!m_hoveredSegmentId.isEmpty() && m_model->segments.contains(m_hoveredSegmentId)) {
        const PhysicalSegment& seg = m_model->segments[m_hoveredSegmentId];
        const QString fromName = m_model->nodes.contains(seg.fromNodeId)
            ? m_model->nodes[seg.fromNodeId].name : seg.fromNodeId;
        const QString toName = m_model->nodes.contains(seg.toNodeId)
            ? m_model->nodes[seg.toNodeId].name : seg.toNodeId;
        const QStringList corridors = m_model->corridorNamesForSegment(seg.id);

        QStringList lines;
        if (!corridors.isEmpty()) {
            lines.push_back(tpft::i18n::tr("线路：%1", "Line: %1").arg(corridors.join(QStringLiteral(" / "))));
        }
        lines.push_back(tpft::i18n::tr(
                            "%1 ↔ %2 (#%3)  ·  %4 km  ·  最高 %5 km/h",
                            "%1 ↔ %2 (#%3)  ·  %4 km  ·  Max. %5 km/h")
                            .arg(fromName, toName)
                            .arg(seg.parallelIndex)
                            .arg(seg.lengthM / 1000.0, 0, 'f', 2)
                            .arg(seg.maxSpeedKmh, 0, 'f', 0));

        QFont tipFont = painter->font();
        tipFont.setPointSize(9);
        painter->setFont(tipFont);
        const QFontMetricsF fm(tipFont);

        qreal maxW = 0.0;
        for (const QString& l : lines) maxW = std::max(maxW, fm.horizontalAdvance(l));
        const qreal lineH = fm.height() + 2.0;
        const qreal tipW = maxW + 18.0;
        const qreal tipH = lineH * lines.size() + 12.0;

        qreal tx = m_lastCursorViewPos.x() + 14.0;
        qreal ty = m_lastCursorViewPos.y() - tipH - 10.0;
        if (tx + tipW > vw - 10) tx = m_lastCursorViewPos.x() - tipW - 14.0;
        if (ty < 10) ty = m_lastCursorViewPos.y() + 16.0;

        painter->setPen(QPen(QColor(148, 163, 184, 200), 1.0));
        painter->setBrush(QColor(255, 255, 255, 242));
        painter->drawRoundedRect(QRectF(tx, ty, tipW, tipH), 5.0, 5.0);

        for (int i = 0; i < lines.size(); ++i) {
            QFont lf = tipFont;
            lf.setBold(i == 0 && !corridors.isEmpty());
            painter->setFont(lf);
            painter->setPen((i == 0 && !corridors.isEmpty()) ? QColor(15, 23, 42) : QColor(71, 85, 105));
            painter->drawText(QPointF(tx + 9.0, ty + 6.0 + i * lineH + fm.ascent()), lines[i]);
        }
    }

    // 3. Compact, draggable & collapsible Bottom-left HUD (Scale bar + Map size + Coords)
    QFont f = painter->font();
    f.setPointSizeF(7.6);
    f.setBold(false);
    painter->setFont(f);

    const double scaleMeters = chooseNiceScaleBarMeters(ppm);
    const int barPx = std::clamp(static_cast<int>(std::round(scaleMeters * ppm)), 22, 90);

    const int hudW = m_hudCollapsed ? 86 : std::max(barPx + 66, 204);
    const int hudH = m_hudCollapsed ? 22 : 46;
    const int hudX = std::clamp(10 + m_hudOffset.x(), 6, std::max(6, vw - hudW - 6));
    const int hudY = std::clamp(vh - hudH - 10 + m_hudOffset.y(), 6, std::max(6, vh - hudH - 6));

    m_hudRect = QRectF(hudX, hudY, hudW, hudH);
    m_hudToggleRect = QRectF(hudX + hudW - 20, hudY + 2, 18, 18);

    painter->setPen(QPen(QColor(148, 163, 184, 185), 1.0));
    painter->setBrush(QColor(255, 255, 255, 228));
    painter->drawRoundedRect(m_hudRect, 5.0, 5.0);

    // Toggle button [-] / [+]
    painter->setPen(QColor(100, 116, 139));
    painter->drawText(m_hudToggleRect, Qt::AlignCenter,
                      m_hudCollapsed ? QStringLiteral("+") : QStringLiteral("−"));

    if (m_hudCollapsed) {
        painter->setPen(QColor(30, 41, 59));
        painter->drawText(QRectF(hudX + 8, hudY, hudW - 26, hudH),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          tpft::i18n::tr("比例尺", "Scale"));
    } else {
        const int barX = hudX + 8;
        const int barY = hudY + 12;
        painter->setPen(QPen(QColor(30, 41, 59), 1.6));
        painter->drawLine(barX, barY, barX + barPx, barY);
        painter->drawLine(barX, barY - 3, barX, barY + 3);
        painter->drawLine(barX + barPx, barY - 3, barX + barPx, barY + 3);

        painter->setPen(QColor(30, 41, 59));
        painter->drawText(barX + barPx + 6, barY + 3, formatDistanceLabel(scaleMeters));

        const MapInfo& mi = m_model->mapInfo;
        const QString mapSummary = QStringLiteral("%1×%2km [%3]")
            .arg(mi.widthM / 1000.0, 0, 'f', 1)
            .arg(mi.heightM / 1000.0, 0, 'f', 1)
            .arg(mi.formatRatioText());
        painter->setPen(QColor(71, 85, 105));
        painter->drawText(barX, hudY + 27, mapSummary);

        const QString coordText = m_cursorInsideMap
            ? QStringLiteral("X=%1, Y=%2 m")
                  .arg(m_lastWorldPos.x(), 0, 'f', 0)
                  .arg(m_lastWorldPos.y(), 0, 'f', 0)
            : tpft::i18n::tr("坐标: 地图外", "Coordinates: Outside Map");
        painter->setPen(QColor(100, 116, 139));
        painter->drawText(barX, hudY + 40, coordText);
    }

    // 4. Draggable, collapsible legend measured against the active paint device.
    struct LegendRow {
        QColor color;
        Qt::PenStyle style;
        qreal width;
        QString label;
    };

    const QFont legendFont = theme::font(theme::TextRole::Micro);
    QFont legendTitleFont = legendFont;
    legendTitleFont.setBold(true);

    const QFontMetricsF legendMetrics(legendFont, painter->device());
    const QFontMetricsF legendTitleMetrics(legendTitleFont, painter->device());

    QString legendTitle;
    QVector<LegendRow> legendRows;
    legendRows.reserve(5);

    if (m_legendCollapsed) {
        legendTitle = tpft::i18n::tr("图例", "Legend");
    } else if (m_deleteMode) {
        legendTitle = tpft::i18n::tr("图例 · 删除模式", "Legend · Delete Mode");
        legendRows.push_back(LegendRow{
            QColor(theme::data::kMissing), Qt::SolidLine, 2.2, tpft::i18n::tr("普通区间", "Normal Segment")});
        legendRows.push_back(LegendRow{
            QColor(theme::kDanger), Qt::SolidLine, 5.2, tpft::i18n::tr("删除目标", "Deletion Target")});
    } else if (m_mode == MapDisplayMode::Speed) {
        legendTitle = tpft::i18n::tr("图例 · 速度图", "Speed Legend");
        for (const theme::SpeedBin& bin : theme::speedBins()) {
            legendRows.push_back(LegendRow{
                QColor(bin.color), Qt::SolidLine, bin.width, QString::fromUtf8(bin.label)});
        }
    } else {
        legendTitle = tpft::i18n::tr("图例 · 标尺状态", "Legend · Ruler Data Status");
        legendRows.push_back(LegendRow{
            QColor(theme::data::kMissing), Qt::DashLine, 3.2, tpft::i18n::tr("未录入 (虚线)", "Missing Data (Dashed)")});
        legendRows.push_back(LegendRow{
            QColor(theme::data::kStop), Qt::SolidLine, 4.0, tpft::i18n::tr("仅停站无跨站", "Stop Only")});
        legendRows.push_back(LegendRow{
            QColor(theme::data::kPass), Qt::DashLine, 4.0, tpft::i18n::tr("仅跨站无停站", "Pass-through Only")});
        legendRows.push_back(LegendRow{
            QColor(theme::data::kComplete), Qt::SolidLine, 3.8, tpft::i18n::tr("数据完整 (实线)", "Complete (Solid)")});
    }

    const auto measuredWidth = [](const QFontMetricsF& metrics, const QString& text) {
        const QRectF bounds = metrics.boundingRect(text);
        const qreal leftOverhang = std::max<qreal>(0.0, -bounds.left());
        return std::ceil(std::max(metrics.horizontalAdvance(text), bounds.right()) + leftOverhang);
    };

    const qreal legendPaddingX = std::ceil(legendMetrics.height() * 0.65);
    const qreal legendPaddingY = std::ceil(legendMetrics.height() * 0.32);
    const qreal legendGap = std::ceil(legendMetrics.height() * 0.5);
    const qreal legendSampleWidth = std::max<qreal>(24.0, std::ceil(legendMetrics.height() * 2.0));
    const qreal legendToggleSize = std::max<qreal>(18.0, std::ceil(legendMetrics.height() + 4.0));
    const qreal legendTitleHeight = std::max(legendToggleSize, std::ceil(legendTitleMetrics.height() + 2.0));

    qreal legendLabelWidth = 0.0;
    qreal legendRowHeight = std::ceil(legendMetrics.height() + 3.0);
    for (const LegendRow& row : legendRows) {
        legendLabelWidth = std::max(legendLabelWidth, measuredWidth(legendMetrics, row.label));
        legendRowHeight = std::max(legendRowHeight, std::ceil(row.width + 6.0));
    }

    const qreal legendHeaderWidth = measuredWidth(legendTitleMetrics, legendTitle)
        + legendGap + legendToggleSize;
    const qreal legendBodyWidth = legendRows.isEmpty()
        ? 0.0
        : legendSampleWidth + legendGap + legendLabelWidth;
    const qreal legendBodyHeight = legendRows.isEmpty()
        ? 0.0
        : legendPaddingY + legendRowHeight * static_cast<qreal>(legendRows.size());

    const int legW = static_cast<int>(std::ceil(
        2.0 * legendPaddingX + std::max(legendHeaderWidth, legendBodyWidth) + 2.0));
    const int legH = static_cast<int>(std::ceil(
        2.0 * legendPaddingY + legendTitleHeight + legendBodyHeight));
    const int defLegX = vw - legW - 10;
    const bool dockTopRight = (!m_legendCollapsed && defLegX <= hudX + hudW + 8 && m_legendOffset.isNull());
    const int defLegY = dockTopRight ? 10 : (vh - legH - 10);
    const int legX = std::clamp(defLegX + m_legendOffset.x(), 6, std::max(6, vw - legW - 6));
    const int legY = std::clamp(defLegY + m_legendOffset.y(), 6, std::max(6, vh - legH - 6));

    m_legendRect = QRectF(legX, legY, legW, legH);
    const qreal legendLeft = m_legendRect.left() + legendPaddingX;
    const qreal legendTop = m_legendRect.top() + legendPaddingY;
    m_legendToggleRect = QRectF(
        m_legendRect.right() - legendPaddingX - legendToggleSize,
        legendTop + (legendTitleHeight - legendToggleSize) * 0.5,
        legendToggleSize,
        legendToggleSize);

    QColor legendBorder(theme::kBorder);
    legendBorder.setAlpha(220);
    QColor legendSurface(theme::kSurface);
    legendSurface.setAlpha(240);
    painter->setPen(QPen(legendBorder, 1.0));
    painter->setBrush(legendSurface);
    painter->drawRoundedRect(m_legendRect, 5.0, 5.0);

    painter->setFont(legendFont);
    painter->setPen(QColor(theme::kTextMuted));
    painter->drawText(m_legendToggleRect, Qt::AlignCenter,
                      m_legendCollapsed ? QStringLiteral("+") : QStringLiteral("−"));

    painter->setFont(legendTitleFont);
    painter->setPen(QColor(theme::kTextPrimary));
    painter->drawText(
        QRectF(legendLeft, legendTop,
               m_legendToggleRect.left() - legendGap - legendLeft, legendTitleHeight),
        Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
        legendTitle);

    painter->setFont(legendFont);
    const qreal legendTextLeft = legendLeft + legendSampleWidth + legendGap;
    qreal legendRowTop = legendTop + legendTitleHeight + legendPaddingY;
    for (const LegendRow& row : legendRows) {
        const qreal centerY = legendRowTop + legendRowHeight * 0.5;
        QPen samplePen(row.color, row.width, row.style, Qt::RoundCap, Qt::RoundJoin);
        samplePen.setCosmetic(true);
        if (row.style == Qt::DashLine) {
            samplePen.setDashPattern({2.0, 1.6});
        }
        painter->setPen(samplePen);
        painter->drawLine(
            QPointF(legendLeft + row.width * 0.5, centerY),
            QPointF(legendLeft + legendSampleWidth - row.width * 0.5, centerY));

        painter->setPen(QColor(theme::kTextSecondary));
        painter->drawText(
            QRectF(legendTextLeft, legendRowTop,
                   m_legendRect.right() - legendPaddingX - legendTextLeft, legendRowHeight),
            Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
            row.label);
        legendRowTop += legendRowHeight;
    }

    painter->restore();
}

}  // namespace tpft
