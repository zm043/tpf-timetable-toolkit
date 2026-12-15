#include "ui/station_layout_views.h"

#include "core/i18n.h"
#include "data/platform_scheduler.h"

#include <QBrush>
#include <QColor>
#include <QEvent>
#include <QFont>
#include <QGraphicsEllipseItem>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QHBoxLayout>
#include <QHash>
#include <QHelpEvent>
#include <QHideEvent>
#include <QKeyEvent>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QQueue>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSet>
#include <QShowEvent>
#include <QTimer>
#include <QToolTip>
#include <QWheelEvent>
#ifdef Q_OS_WIN
#include <QOpenGLWidget>
#endif
#include <algorithm>
#include <cmath>

namespace tpft {

namespace {

QColor colorForSpeed(double speedKmh) {
    // Aligned with MapCanvas 4-bin OpenRailwayMap speed palette, plus <80 km/h slate for low-speed switches
    if (speedKmh >= 300.0) return QColor(0xFFDC2626);  // >= 300: Red
    if (speedKmh >= 200.0) return QColor(0xFF0284C7);  // 200-300: Blue
    if (speedKmh >= 120.0) return QColor(0xFFFF8F00);  // 120-200: Orange
    if (speedKmh >= 80.0)  return QColor(0xFFB8B200);  // 80-120: Olive Yellow
    return QColor(0xFF64748B);                         // < 80: Slate (low-speed turnouts)
}

void addCosmeticBadge(QGraphicsScene* scene,
                      const QPointF& worldPos,
                      const QPointF& pixelOffset,
                      const QString& text,
                      const QColor& bg,
                      const QColor& border,
                      const QColor& fg,
                      double fontPt = 7.8,
                      double zValue = 30.0) {
    auto* container = new QGraphicsRectItem();
    container->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
    container->setPos(worldPos);
    container->setZValue(zValue);

    auto* txt = new QGraphicsSimpleTextItem(text, container);
    QFont f = txt->font();
    f.setPointSizeF(fontPt);
    f.setBold(true);
    txt->setFont(f);
    txt->setBrush(QBrush(fg));

    const QRectF br = txt->boundingRect();
    const double padX = 4.5;
    const double padY = 1.5;
    const QRectF boxRect(pixelOffset.x() - br.width() * 0.5 - padX,
                         pixelOffset.y() - br.height() * 0.5 - padY,
                         br.width() + padX * 2.0,
                         br.height() + padY * 2.0);
    container->setRect(boxRect);
    container->setPen(QPen(border, 1.0));
    container->setBrush(QBrush(bg));
    txt->setPos(pixelOffset.x() - br.width() * 0.5, pixelOffset.y() - br.height() * 0.5);

    scene->addItem(container);
}

void addTinySwitchMarker(QGraphicsScene* scene,
                         const QPointF& pt,
                         bool isDoubleSlip,
                         const QString& tooltip,
                         double zValue = 20.0) {
    const double r = isDoubleSlip ? 2.6 : 2.0;
    QPolygonF diamond;
    diamond << QPointF(0.0, -r)
            << QPointF(r, 0.0)
            << QPointF(0.0, r)
            << QPointF(-r, 0.0);
    const QColor fill = isDoubleSlip ? QColor(220, 38, 38) : QColor(245, 158, 11);
    const QColor stroke = isDoubleSlip ? QColor(127, 29, 29) : QColor(146, 64, 14);
    auto* item = new QGraphicsPolygonItem(diamond);
    item->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
    item->setPos(pt);
    item->setPen(QPen(stroke, isDoubleSlip ? 0.75 : 0.65));
    item->setBrush(QBrush(fill));
    item->setZValue(zValue);
    item->setToolTip(tooltip);
    scene->addItem(item);
}

void addTinySignalMarker(QGraphicsScene* scene,
                         const QPointF& pt,
                         int signalMask,
                         double zValue = 18.0) {
    constexpr double r = 2.0;
    const QColor c = (signalMask == 3) ? QColor(16, 185, 129) : QColor(239, 68, 68);
    auto* dot = new QGraphicsEllipseItem(-r, -r, r * 2.0, r * 2.0);
    dot->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
    dot->setPos(pt);
    dot->setPen(QPen(QColor(255, 255, 255), 0.7));
    dot->setBrush(QBrush(c));
    dot->setZValue(zValue);
    dot->setToolTip(signalMask == 3 ? tpft::i18n::tr("双向信号机", "Two-way Signal")
                                    : tpft::i18n::tr("单向信号机", "One-way Signal"));
    scene->addItem(dot);
}

double pointToSegDistSq(const QPointF& p, const QPointF& a, const QPointF& b) {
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

// Append a Hermite edge to a batched QPainterPath with adaptive tessellation (1 seg if straight!)
QPointF appendHermiteAdaptive(QPainterPath& target,
                              const QPointF& p0,
                              const QPointF& p1,
                              const QPointF& t0,
                              const QPointF& t1) {
    const QPointF midPt = StationLayout::evalHermite(p0, p1, t0, t1, 0.5);
    const QPointF chordMid = 0.5 * (p0 + p1);
    const double dev = std::hypot(midPt.x() - chordMid.x(), midPt.y() - chordMid.y());
    const double chordLen = std::hypot(p1.x() - p0.x(), p1.y() - p0.y());

    target.moveTo(p0);
    if (dev < 0.08 && chordLen < 250.0) {
        target.lineTo(p1);
        return midPt;
    }
    const int steps = (dev > 1.5 || chordLen > 90.0) ? 12 : 6;
    for (int s = 1; s <= steps; ++s) {
        const double t = static_cast<double>(s) / static_cast<double>(steps);
        target.lineTo(StationLayout::evalHermite(p0, p1, t0, t1, t));
    }
    return midPt;
}

}  // namespace

// ================= YardGraphicsView =================

YardGraphicsView::YardGraphicsView(QWidget* parent)
    : QGraphicsView(parent), m_scene(new QGraphicsScene(this)) {
    m_scene->setItemIndexMethod(QGraphicsScene::NoIndex);
#ifdef Q_OS_WIN
    setViewport(new QOpenGLWidget(this));
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
#else
    setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
#endif
    setScene(m_scene);
    setRenderHint(QPainter::Antialiasing, true);
    setRenderHint(QPainter::TextAntialiasing, true);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setDragMode(QGraphicsView::NoDrag);
    setBackgroundBrush(QColor(248, 250, 252));
    setFrameShape(QFrame::StyledPanel);

    m_zoomOverlay = new QWidget(this);
    m_zoomOverlay->setStyleSheet(
        QStringLiteral("QWidget { background: rgba(255, 255, 255, 225); "
                       "border: 1px solid #cbd5e1; border-radius: 6px; }"
                       "QPushButton { background: transparent; border: none; color: #1e293b; "
                       "font-weight: bold; font-size: 13px; padding: 3px 8px; }"
                       "QPushButton:hover { background: #e2e8f0; border-radius: 4px; }"));
    auto* lay = new QHBoxLayout(m_zoomOverlay);
    lay->setContentsMargins(4, 3, 4, 3);
    lay->setSpacing(2);

    auto* zoomInBtn = new QPushButton(QStringLiteral("+"), m_zoomOverlay);
    zoomInBtn->setToolTip(tpft::i18n::tr("放大", "Zoom In"));
    zoomInBtn->setFixedSize(26, 24);

    auto* zoomOutBtn = new QPushButton(QStringLiteral("−"), m_zoomOverlay);
    zoomOutBtn->setToolTip(tpft::i18n::tr("缩小", "Zoom Out"));
    zoomOutBtn->setFixedSize(26, 24);

    auto* fitBtn = new QPushButton(tpft::i18n::tr("适应", "Fit"), m_zoomOverlay);
    fitBtn->setToolTip(tpft::i18n::tr("适应全图", "Fit to View"));
    fitBtn->setStyleSheet(QStringLiteral("QPushButton { font-size: 11px; padding: 2px 6px; }"));
    fitBtn->setFixedHeight(24);

    lay->addWidget(zoomInBtn);
    lay->addWidget(zoomOutBtn);
    lay->addWidget(fitBtn);
    m_zoomOverlay->adjustSize();

    connect(zoomInBtn, &QPushButton::clicked, this, [this]() { zoomByFactor(1.30); });
    connect(zoomOutBtn, &QPushButton::clicked, this, [this]() { zoomByFactor(1.0 / 1.30); });
    connect(fitBtn, &QPushButton::clicked, this, &YardGraphicsView::fitYardToView);
}

void YardGraphicsView::markNeedsFit() {
    m_hasFittedOnce = false;
    m_pendingFit = true;
    if (viewport()->width() >= 120 && viewport()->height() >= 120) {
        fitYardToView();
    } else {
        QTimer::singleShot(0, this, [this]() {
            if (m_pendingFit && viewport()->width() >= 120 && viewport()->height() >= 120) {
                fitYardToView();
            }
        });
    }
}

void YardGraphicsView::fitYardToView() {
    if (!m_scene) return;
    QRectF br = m_scene->itemsBoundingRect();
    if (br.isEmpty()) return;
    const double padX = std::max(28.0, br.width() * 0.06);
    const double padY = std::max(28.0, br.height() * 0.08);
    br.adjust(-padX, -padY, padX, padY);
    m_scene->setSceneRect(br.adjusted(-br.width() * 0.4, -br.height() * 0.4,
                                      br.width() * 0.4, br.height() * 0.4));
    resetTransform();
    fitInView(br, Qt::KeepAspectRatio);
    if (viewport()->width() >= 120 && viewport()->height() >= 120) {
        m_hasFittedOnce = true;
        m_pendingFit = false;
    }
}

void YardGraphicsView::zoomByFactor(double factor) {
    const double curScale = std::abs(transform().m11());
    const double nextScale = curScale * factor;
    if (nextScale < 0.04 || nextScale > 60.0) return;
    scale(factor, factor);
}

void YardGraphicsView::wheelEvent(QWheelEvent* event) {
    const double delta = event->angleDelta().y();
    if (delta == 0.0) {
        QGraphicsView::wheelEvent(event);
        return;
    }
    const double steps = delta / 120.0;
    const double factor = std::pow(1.22, steps);
    zoomByFactor(factor);
    event->accept();
}

void YardGraphicsView::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) {
        m_isPanning = true;
        m_lastPanPos = event->pos();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void YardGraphicsView::mouseMoveEvent(QMouseEvent* event) {
    if (m_isPanning) {
        const QPoint delta = event->pos() - m_lastPanPos;
        m_lastPanPos = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void YardGraphicsView::mouseReleaseEvent(QMouseEvent* event) {
    if (m_isPanning && (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton)) {
        m_isPanning = false;
        setCursor(Qt::ArrowCursor);
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void YardGraphicsView::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    repositionOverlayControls();
    if ((m_pendingFit || !m_hasFittedOnce) &&
        viewport()->width() >= 120 && viewport()->height() >= 120) {
        fitYardToView();
    }
}

void YardGraphicsView::showEvent(QShowEvent* event) {
    QGraphicsView::showEvent(event);
    repositionOverlayControls();
    if (m_pendingFit || !m_hasFittedOnce) {
        QTimer::singleShot(0, this, [this]() {
            if ((m_pendingFit || !m_hasFittedOnce) &&
                viewport()->width() >= 120 && viewport()->height() >= 120) {
                fitYardToView();
            }
        });
    }
}

void YardGraphicsView::repositionOverlayControls() {
    if (!m_zoomOverlay) return;
    m_zoomOverlay->adjustSize();
    const QRect vpGeo = viewport()->geometry();
    const int x = vpGeo.left() + 12;
    const int y = std::max(vpGeo.top() + 8, vpGeo.bottom() - m_zoomOverlay->height() - 12);
    m_zoomOverlay->move(x, y);
    m_zoomOverlay->raise();
}

// ================= StationGeoCanvas =================

StationGeoCanvas::StationGeoCanvas(QWidget* parent)
    : YardGraphicsView(parent), m_blinkTimer(new QTimer(this)) {
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
    m_blinkTimer->setInterval(110);
    connect(m_blinkTimer, &QTimer::timeout, this, &StationGeoCanvas::onBlinkTick);
}

void StationGeoCanvas::setLayoutData(const StationLayout& layout, bool refitView) {
    m_layout = layout;
    m_hasData = true;
    clearPendingErase();
    rebuildScene();
    if (refitView) {
        markNeedsFit();
    }
}

void StationGeoCanvas::setAlignHorizontal(bool align) {
    if (m_alignHorizontal == align) return;
    m_alignHorizontal = align;
    clearPendingErase();
    if (m_hasData) {
        rebuildScene();
        markNeedsFit();
    }
}

void StationGeoCanvas::setShowSignals(bool show) {
    if (m_showSignals == show) return;
    m_showSignals = show;
    if (m_hasData) {
        rebuildScene();
        updateLassoVisuals();
    }
}

void StationGeoCanvas::setShowExits(bool show) {
    if (m_showExits == show) return;
    m_showExits = show;
    if (m_hasData) {
        rebuildScene();
        updateLassoVisuals();
    }
}

void StationGeoCanvas::setYStretch(double stretch) {
    const double clamped = std::clamp(stretch, 1.0, 5.0);
    if (std::abs(m_yStretch - clamped) < 1e-3) return;
    m_yStretch = clamped;
    clearPendingErase();
    if (m_hasData) {
        rebuildScene();
        markNeedsFit();
    }
}

void StationGeoCanvas::setStationCompress(double compress) {
    const double clamped = std::clamp(compress, 0.2, 1.0);
    if (std::abs(m_stationCompress - clamped) < 1e-3) return;
    m_stationCompress = clamped;
    clearPendingErase();
    if (m_hasData) {
        rebuildScene();
        markNeedsFit();
    }
}

void StationGeoCanvas::setCropMode(bool enabled) {
    if (m_cropMode == enabled) return;
    m_cropMode = enabled;
    m_isDrawingLasso = false;
    m_isRightPanning = false;
    clearPendingErase();
    setCursor(m_cropMode ? Qt::CrossCursor : Qt::ArrowCursor);
    if (m_cropMode) {
        setFocus();
    }
    emit cropModeChanged(m_cropMode);
}

void StationGeoCanvas::clearPendingErase() {
    const bool hadPending = m_hasPendingSelection || !m_lassoPolyScene.isEmpty();
    m_isDrawingLasso = false;
    m_hasPendingSelection = false;
    m_lassoPolyScene.clear();
    m_pendingPlans.clear();
    m_pendingErasedSwitchPts.clear();
    m_pendingDirectEdges = 0;
    m_pendingCascadeEdges = 0;
    m_pendingErasedSwitches = 0;
    if (m_blinkTimer) m_blinkTimer->stop();
    clearOverlayItems();
    if (hadPending) {
        emit pendingEraseChanged(false, 0, 0, 0, false);
    }
}

void StationGeoCanvas::cancelCropMode() {
    clearPendingErase();
    m_isRightPanning = false;
    if (m_cropMode) {
        m_cropMode = false;
        setCursor(Qt::ArrowCursor);
        emit cropModeChanged(false);
    }
}

void StationGeoCanvas::clearOverlayItems() {
    if (m_lassoOutlineItem) {
        m_scene->removeItem(m_lassoOutlineItem);
        delete m_lassoOutlineItem;
        m_lassoOutlineItem = nullptr;
    }
    if (m_lassoStartDotItem) {
        m_scene->removeItem(m_lassoStartDotItem);
        delete m_lassoStartDotItem;
        m_lassoStartDotItem = nullptr;
    }
    if (m_previewBaseItem) {
        m_scene->removeItem(m_previewBaseItem);
        delete m_previewBaseItem;
        m_previewBaseItem = nullptr;
    }
    if (m_previewDashItem) {
        m_scene->removeItem(m_previewDashItem);
        delete m_previewDashItem;
        m_previewDashItem = nullptr;
    }
    if (m_previewCascadeDashItem) {
        m_scene->removeItem(m_previewCascadeDashItem);
        delete m_previewCascadeDashItem;
        m_previewCascadeDashItem = nullptr;
    }
    for (QGraphicsItem* it : m_previewNodeItems) {
        m_scene->removeItem(it);
        delete it;
    }
    m_previewNodeItems.clear();
}

void StationGeoCanvas::computeLassoPlans(const QPolygonF& polyScene,
                                         QVector<EdgeCutPlan>* outPlans,
                                         QVector<QPointF>* outErasedSwitchPts,
                                         int* outDirectEdgeCount,
                                         int* outCascadeEdgeCount,
                                         int* outErasedSwitchCount) const {
    if (outPlans) outPlans->clear();
    if (outErasedSwitchPts) outErasedSwitchPts->clear();
    if (outDirectEdgeCount) *outDirectEdgeCount = 0;
    if (outCascadeEdgeCount) *outCascadeEdgeCount = 0;
    if (outErasedSwitchCount) *outErasedSwitchCount = 0;
    if (!m_hasData || polyScene.size() < 3) return;

    QHash<qint64, YardNode> nodeMap;
    nodeMap.reserve(m_layout.nodes.size());
    for (const auto& n : m_layout.nodes) {
        nodeMap.insert(n.id, n);
    }

    auto appendSpan = [](QVector<QPair<double, double>>& vec, double a, double b) {
        if (b - a <= 1e-6) return;
        if (!vec.isEmpty() && std::abs(vec.back().second - a) <= 1e-5) {
            vec.back().second = b;
        } else {
            vec.push_back({a, b});
        }
    };

    const QRectF polyBounds = polyScene.boundingRect();
    QHash<qint64, int> origLocalDeg;
    QHash<qint64, QVector<int>> fullAdjEdges;
    QSet<qint64> stationSeedNodes;

    for (int ei = 0; ei < m_layout.edges.size(); ++ei) {
        const auto& e = m_layout.edges[ei];
        if (!nodeMap.contains(e.n0) || !nodeMap.contains(e.n1)) continue;
        origLocalDeg[e.n0]++;
        origLocalDeg[e.n1]++;
        fullAdjEdges[e.n0].push_back(ei);
        fullAdjEdges[e.n1].push_back(ei);
        if (e.isStation) {
            stationSeedNodes.insert(e.n0);
            stationSeedNodes.insert(e.n1);
        }
    }

    // Stage 1: Exact direct lasso hit spans per non-station edge
    QHash<int, EdgeCutPlan> planByEdge;
    for (int ei = 0; ei < m_layout.edges.size(); ++ei) {
        const auto& e = m_layout.edges[ei];
        if (e.isStation || !nodeMap.contains(e.n0) || !nodeMap.contains(e.n1)) continue;

        const auto& n0 = nodeMap.value(e.n0);
        const auto& n1 = nodeMap.value(e.n1);
        const QPointF wP0(n0.x, n0.y);
        const QPointF wP1(n1.x, n1.y);
        const QPointF wT0(e.t0x, e.t0y);
        const QPointF wT1(e.t1x, e.t1y);

        // Quick 5-point bounding box rejection in display space
        double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
        for (int k = 0; k <= 4; ++k) {
            const QPointF wp = StationLayout::evalHermite(wP0, wP1, wT0, wT1, 0.25 * k);
            const QPointF dp = worldToDisplay(wp.x(), wp.y());
            minX = std::min(minX, dp.x());
            maxX = std::max(maxX, dp.x());
            minY = std::min(minY, dp.y());
            maxY = std::max(maxY, dp.y());
        }
        const QRectF edgeRect(minX, minY, maxX - minX, maxY - minY);
        if (!edgeRect.adjusted(-2.0, -2.0, 2.0, 2.0).intersects(polyBounds)) {
            continue;
        }

        // Estimate world & display arc length for adaptive sampling
        double worldLen = 0.0;
        double dispLen = 0.0;
        QPointF prevW = wP0;
        QPointF prevD = worldToDisplay(wP0.x(), wP0.y());
        for (int k = 1; k <= 8; ++k) {
            const double t = static_cast<double>(k) / 8.0;
            const QPointF curW = StationLayout::evalHermite(wP0, wP1, wT0, wT1, t);
            const QPointF curD = worldToDisplay(curW.x(), curW.y());
            worldLen += std::hypot(curW.x() - prevW.x(), curW.y() - prevW.y());
            dispLen += std::hypot(curD.x() - prevD.x(), curD.y() - prevD.y());
            prevW = curW;
            prevD = curD;
        }
        const int steps = std::clamp(
            static_cast<int>(std::ceil(std::max(worldLen / 2.5, dispLen / 4.0))), 16, 80);

        auto isInsideAt = [&](double t) -> bool {
            const QPointF wp = StationLayout::evalHermite(wP0, wP1, wT0, wT1, t);
            return polyScene.containsPoint(worldToDisplay(wp.x(), wp.y()), Qt::OddEvenFill);
        };

        QVector<QPair<double, double>> rawKeep;
        QVector<QPair<double, double>> rawErase;
        bool prevIn = isInsideAt(0.0);
        double prevT = 0.0;

        for (int k = 1; k <= steps; ++k) {
            const double curT = static_cast<double>(k) / static_cast<double>(steps);
            const bool curIn = isInsideAt(curT);
            if (curIn == prevIn) {
                appendSpan(curIn ? rawErase : rawKeep, prevT, curT);
            } else {
                // Binary search boundary crossing to ~1 cm precision
                double lo = prevT;
                double hi = curT;
                for (int iter = 0; iter < 8; ++iter) {
                    const double mid = 0.5 * (lo + hi);
                    if (isInsideAt(mid) == prevIn) {
                        lo = mid;
                    } else {
                        hi = mid;
                    }
                }
                const double splitT = 0.5 * (lo + hi);
                appendSpan(prevIn ? rawErase : rawKeep, prevT, splitT);
                appendSpan(curIn ? rawErase : rawKeep, splitT, curT);
            }
            prevT = curT;
            prevIn = curIn;
        }

        if (rawErase.isEmpty()) continue;

        // Clean tiny floating micro-fragments (< 1.5m) so cuts stay crisp with no invisible stubs
        QVector<QPair<double, double>> cleanKeep;
        double totalKeepLenM = 0.0;
        for (const auto& sp : rawKeep) {
            const double segLenM = (sp.second - sp.first) * worldLen;
            const bool isTinyFloating = (sp.first > 1e-5 && sp.second < 1.0 - 1e-5 && segLenM < 2.0);
            const bool isTinyStub = (segLenM < 1.2 && worldLen > 2.5);
            if (!isTinyFloating && !isTinyStub) {
                cleanKeep.push_back(sp);
                totalKeepLenM += segLenM;
            }
        }
        if (worldLen > 2.0 && totalKeepLenM < 1.5) {
            cleanKeep.clear();
        }

        QVector<QPair<double, double>> cleanErase;
        double cursor = 0.0;
        for (const auto& sp : cleanKeep) {
            if (sp.first > cursor + 1e-5) {
                cleanErase.push_back({cursor, sp.first});
            }
            cursor = sp.second;
        }
        if (1.0 - cursor > 1e-5) {
            cleanErase.push_back({cursor, 1.0});
        }
        if (cleanErase.isEmpty()) continue;

        EdgeCutPlan plan;
        plan.edgeIndex = ei;
        plan.eraseSpans = cleanErase;
        plan.directEraseSpans = cleanErase;
        plan.keepSpans = cleanKeep;
        plan.isPureCascade = false;
        planByEdge.insert(ei, std::move(plan));
    }

    if (planByEdge.isEmpty()) return;

    // Stage 2: Cascade-prune ONLY newly detached tails (nodes connected to station tracks BEFORE this cut,
    //          but disconnected AFTER this cut). Pre-existing independent/grade-separated lines are NEVER touched!
    if (!stationSeedNodes.isEmpty()) {
        auto bfsFromStation = [&](bool skipDirectCutEdges) -> QSet<qint64> {
            QSet<qint64> vis = stationSeedNodes;
            QQueue<qint64> q;
            for (qint64 sid : stationSeedNodes) q.enqueue(sid);
            while (!q.isEmpty()) {
                const qint64 cur = q.dequeue();
                for (int ei : fullAdjEdges.value(cur)) {
                    if (skipDirectCutEdges && planByEdge.contains(ei)) continue;
                    const auto& e = m_layout.edges[ei];
                    const qint64 nxt = (e.n0 == cur) ? e.n1 : e.n0;
                    if (!vis.contains(nxt)) {
                        vis.insert(nxt);
                        q.enqueue(nxt);
                    }
                }
            }
            return vis;
        };

        const QSet<qint64> connBefore = bfsFromStation(false);
        const QSet<qint64> connAfter = bfsFromStation(true);

        QSet<qint64> detachedOrigNodes;
        for (qint64 nid : connBefore) {
            if (!connAfter.contains(nid)) {
                detachedOrigNodes.insert(nid);
            }
        }

        for (int ei = 0; ei < m_layout.edges.size(); ++ei) {
            const auto& e = m_layout.edges[ei];
            if (e.isStation || !nodeMap.contains(e.n0) || !nodeMap.contains(e.n1)) continue;

            auto it = planByEdge.find(ei);
            if (it == planByEdge.end()) {
                // Untouched edge whose endpoints became newly detached from the station
                if (detachedOrigNodes.contains(e.n0) || detachedOrigNodes.contains(e.n1)) {
                    EdgeCutPlan cPlan;
                    cPlan.edgeIndex = ei;
                    cPlan.eraseSpans.push_back({0.0, 1.0});
                    cPlan.cascadeEraseSpans.push_back({0.0, 1.0});
                    cPlan.isPureCascade = true;
                    planByEdge.insert(ei, std::move(cPlan));
                }
            } else {
                // Directly cut edge: also drop any remaining keepSpan anchored on a detached node or floating in mid-edge
                auto& pl = it.value();
                const bool edgeWasConnected = (connBefore.contains(e.n0) || connBefore.contains(e.n1));
                QVector<QPair<double, double>> finalKeep;
                bool removedAny = false;
                for (const auto& sp : pl.keepSpans) {
                    const bool touchesN0 = (sp.first <= 1e-5);
                    const bool touchesN1 = (sp.second >= 1.0 - 1e-5);
                    const bool dropSpan =
                        (touchesN0 && detachedOrigNodes.contains(e.n0)) ||
                        (touchesN1 && detachedOrigNodes.contains(e.n1)) ||
                        (!touchesN0 && !touchesN1 && edgeWasConnected);
                    if (dropSpan) {
                        appendSpan(pl.cascadeEraseSpans, sp.first, sp.second);
                        removedAny = true;
                    } else {
                        finalKeep.push_back(sp);
                    }
                }
                if (removedAny) {
                    pl.keepSpans = std::move(finalKeep);
                    pl.eraseSpans.clear();
                    double cursor = 0.0;
                    for (const auto& sp : pl.keepSpans) {
                        if (sp.first > cursor + 1e-5) {
                            pl.eraseSpans.push_back({cursor, sp.first});
                        }
                        cursor = sp.second;
                    }
                    if (1.0 - cursor > 1e-5) {
                        pl.eraseSpans.push_back({cursor, 1.0});
                    }
                }
            }
        }
    }

    // Finalize surviving endpoint degrees & output plan counts
    QHash<qint64, int> survivingLocalDeg;
    int directCnt = 0;
    int cascadeCnt = 0;

    for (int ei = 0; ei < m_layout.edges.size(); ++ei) {
        const auto& e = m_layout.edges[ei];
        if (!nodeMap.contains(e.n0) || !nodeMap.contains(e.n1)) continue;
        const auto it = planByEdge.constFind(ei);
        if (it == planByEdge.constEnd()) {
            survivingLocalDeg[e.n0]++;
            survivingLocalDeg[e.n1]++;
        } else {
            const auto& pl = it.value();
            if (pl.isPureCascade) {
                ++cascadeCnt;
            } else {
                ++directCnt;
                if (!pl.cascadeEraseSpans.isEmpty()) ++cascadeCnt;
            }
            if (!pl.keepSpans.isEmpty() && pl.keepSpans.front().first <= 1e-5) {
                survivingLocalDeg[e.n0]++;
            }
            if (!pl.keepSpans.isEmpty() && pl.keepSpans.back().second >= 1.0 - 1e-5) {
                survivingLocalDeg[e.n1]++;
            }
            if (outPlans) {
                outPlans->push_back(pl);
            }
        }
    }

    int erasedSw = 0;
    for (const auto& n : m_layout.nodes) {
        if (n.degree < 3 && !n.doubleSlip) continue;
        const int origD = origLocalDeg.value(n.id, 0);
        const int survD = survivingLocalDeg.value(n.id, 0);
        const int nextDeg = (origD > survD) ? std::max(survD, n.degree - (origD - survD)) : n.degree;
        if (survD == 0 || nextDeg < 3) {
            ++erasedSw;
            if (outErasedSwitchPts) {
                outErasedSwitchPts->push_back(worldToDisplay(n.x, n.y));
            }
        }
    }
    if (outDirectEdgeCount) *outDirectEdgeCount = directCnt;
    if (outCascadeEdgeCount) *outCascadeEdgeCount = cascadeCnt;
    if (outErasedSwitchCount) *outErasedSwitchCount = erasedSw;
}

StationLayout StationGeoCanvas::buildErasedLayout(const QPolygonF& polyScene,
                                                  int* outAffectedEdges,
                                                  int* outErasedSwitches) const {
    QVector<EdgeCutPlan> plans;
    int directCnt = 0;
    int cascadeCnt = 0;
    int erasedSw = 0;
    computeLassoPlans(polyScene, &plans, nullptr, &directCnt, &cascadeCnt, &erasedSw);
    if (outAffectedEdges) *outAffectedEdges = plans.size();
    if (outErasedSwitches) *outErasedSwitches = erasedSw;
    if (plans.isEmpty()) return m_layout;

    QHash<int, EdgeCutPlan> planByEdgeIdx;
    planByEdgeIdx.reserve(plans.size());
    for (const auto& pl : plans) {
        planByEdgeIdx.insert(pl.edgeIndex, pl);
    }

    QHash<qint64, YardNode> origNodeMap;
    QHash<qint64, QVector<qint64>> origAdj;
    QHash<qint64, int> origLocalDeg;
    qint64 minNodeId = 0;
    for (const auto& n : m_layout.nodes) {
        origNodeMap.insert(n.id, n);
        minNodeId = std::min(minNodeId, n.id);
    }
    qint64 minEdgeId = 0;
    for (const auto& e : m_layout.edges) {
        minEdgeId = std::min(minEdgeId, e.id);
        origAdj[e.n0].push_back(e.n1);
        origAdj[e.n1].push_back(e.n0);
        origLocalDeg[e.n0]++;
        origLocalDeg[e.n1]++;
    }
    QHash<qint64, QVector<YardExit>> origExitMap;
    for (const auto& ex : m_layout.exits) {
        origExitMap[ex.nodeId].push_back(ex);
    }

    qint64 nextNewNodeId = minNodeId - 1;
    qint64 nextNewEdgeId = minEdgeId - 1;

    StationLayout next = m_layout;
    next.nodes.clear();
    next.edges.clear();
    next.exits.clear();

    QHash<qint64, int> newLocalDeg;
    QVector<YardNode> newCutNodes;
    // cutNodeId -> (droppedOrigSideNodeId, keptOrigSideNodeId)
    QHash<qint64, QPair<qint64, qint64>> cutDownstreamSeed;
    // origNodeId -> list of neighbor origNodeIds whose connecting edge/end was cut away
    QHash<qint64, QVector<qint64>> origDroppedDirs;

    for (int ei = 0; ei < m_layout.edges.size(); ++ei) {
        const auto& e = m_layout.edges[ei];
        if (!origNodeMap.contains(e.n0) || !origNodeMap.contains(e.n1)) continue;

        const auto plIt = planByEdgeIdx.constFind(ei);
        if (plIt == planByEdgeIdx.constEnd()) {
            next.edges.push_back(e);
            newLocalDeg[e.n0]++;
            newLocalDeg[e.n1]++;
            continue;
        }

        const auto& plan = plIt.value();
        if (plan.keepSpans.isEmpty()) {
            // Entire edge erased
            origDroppedDirs[e.n0].push_back(e.n1);
            origDroppedDirs[e.n1].push_back(e.n0);
            continue;
        }

        const auto& n0 = origNodeMap.value(e.n0);
        const auto& n1 = origNodeMap.value(e.n1);
        const QPointF wP0(n0.x, n0.y);
        const QPointF wP1(n1.x, n1.y);
        const QPointF wT0(e.t0x, e.t0y);
        const QPointF wT1(e.t1x, e.t1y);

        if (plan.keepSpans.front().first > 1e-5) {
            origDroppedDirs[e.n0].push_back(e.n1);
        }
        if (plan.keepSpans.back().second < 1.0 - 1e-5) {
            origDroppedDirs[e.n1].push_back(e.n0);
        }

        for (const auto& sp : plan.keepSpans) {
            const double a = sp.first;
            const double b = sp.second;
            const double span = b - a;
            if (span <= 1e-6) continue;

            qint64 subN0 = e.n0;
            if (a > 1e-5) {
                subN0 = nextNewNodeId--;
                const QPointF posA = StationLayout::evalHermite(wP0, wP1, wT0, wT1, a);
                YardNode cn;
                cn.id = subN0;
                cn.x = posA.x();
                cn.y = posA.y();
                cn.z = n0.z + (n1.z - n0.z) * a;
                cn.degree = 1;
                cn.doubleSlip = false;
                newCutNodes.push_back(cn);
                cutDownstreamSeed.insert(subN0, {e.n0, e.n1});
            }

            qint64 subN1 = e.n1;
            if (b < 1.0 - 1e-5) {
                subN1 = nextNewNodeId--;
                const QPointF posB = StationLayout::evalHermite(wP0, wP1, wT0, wT1, b);
                YardNode cn;
                cn.id = subN1;
                cn.x = posB.x();
                cn.y = posB.y();
                cn.z = n0.z + (n1.z - n0.z) * b;
                cn.degree = 1;
                cn.doubleSlip = false;
                newCutNodes.push_back(cn);
                cutDownstreamSeed.insert(subN1, {e.n1, e.n0});
            }

            // Exact cubic Hermite reparameterization on [a, b]
            const QPointF tanA = StationLayout::evalHermiteTangent(wP0, wP1, wT0, wT1, a) * span;
            const QPointF tanB = StationLayout::evalHermiteTangent(wP0, wP1, wT0, wT1, b) * span;

            YardEdge sub = e;
            sub.id = nextNewEdgeId--;
            sub.n0 = subN0;
            sub.n1 = subN1;
            sub.t0x = tanA.x();
            sub.t0y = tanA.y();
            sub.t1x = tanB.x();
            sub.t1y = tanB.y();
            if (!(a <= 0.5 && 0.5 <= b)) {
                sub.signalMask = 0;
                sub.hasWaypoint = false;
            }
            next.edges.push_back(sub);
            newLocalDeg[subN0]++;
            newLocalDeg[subN1]++;
        }
    }

    QSet<qint64> keptOrigNodes;
    int swCount = 0;
    for (const auto& n : m_layout.nodes) {
        const int survD = newLocalDeg.value(n.id, 0);
        if (survD <= 0) continue;
        keptOrigNodes.insert(n.id);
        YardNode cn = n;
        const int origD = origLocalDeg.value(n.id, 0);
        if (origD > survD) {
            cn.degree = std::max(survD, n.degree - (origD - survD));
            if (cn.degree < 4) cn.doubleSlip = false;
        }
        if (cn.degree >= 3) ++swCount;
        next.nodes.push_back(cn);
    }
    for (const auto& cn : newCutNodes) {
        next.nodes.push_back(cn);
    }
    next.switchCount = swCount;

    // Helper: BFS outward along dropped region from startDropped to inherit all distinct downstream YardExits
    auto findDownstreamExits = [&](qint64 startDropped, qint64 forbiddenNode) -> QVector<YardExit> {
        QVector<YardExit> found;
        QSet<qint64> seenDestIds;
        auto collectNodeExits = [&](qint64 nid) {
            for (const auto& ex : origExitMap.value(nid)) {
                if (!seenDestIds.contains(ex.toStationId)) {
                    seenDestIds.insert(ex.toStationId);
                    found.push_back(ex);
                }
            }
        };
        if (origExitMap.contains(startDropped)) {
            collectNodeExits(startDropped);
        }
        if (keptOrigNodes.contains(startDropped)) {
            return found;
        }
        QQueue<qint64> q;
        QSet<qint64> vis;
        vis.insert(forbiddenNode);
        vis.insert(startDropped);
        q.enqueue(startDropped);
        while (!q.isEmpty()) {
            const qint64 cur = q.dequeue();
            if (origExitMap.contains(cur)) {
                collectNodeExits(cur);
            }
            for (qint64 nb : origAdj.value(cur)) {
                if (vis.contains(nb)) continue;
                if (keptOrigNodes.contains(nb)) continue;
                vis.insert(nb);
                q.enqueue(nb);
            }
        }
        return found;
    };

    QSet<QPair<qint64, qint64>> seenExits;
    auto pushExit = [&](qint64 nodeId, YardExit ex) {
        ex.nodeId = nodeId;
        const QPair<qint64, qint64> key(nodeId, ex.toStationId);
        if (!seenExits.contains(key)) {
            seenExits.insert(key);
            next.exits.push_back(ex);
        }
    };

    for (qint64 nid : keptOrigNodes) {
        if (origExitMap.contains(nid)) {
            for (const auto& ex : origExitMap.value(nid)) {
                pushExit(nid, ex);
            }
        } else if (origDroppedDirs.contains(nid)) {
            for (qint64 droppedNb : origDroppedDirs.value(nid)) {
                for (const auto& ex : findDownstreamExits(droppedNb, nid)) {
                    pushExit(nid, ex);
                }
            }
        }
    }
    for (const auto& cn : newCutNodes) {
        const auto seed = cutDownstreamSeed.value(cn.id);
        for (const auto& ex : findDownstreamExits(seed.first, seed.second)) {
            pushExit(cn.id, ex);
        }
    }

    return next;
}

void StationGeoCanvas::confirmPendingErase() {
    if (!m_cropMode || !m_hasData || !m_hasPendingSelection || m_lassoPolyScene.size() < 3) {
        return;
    }
    const QPolygonF poly(m_lassoPolyScene);
    int affectedEdges = 0;
    int erasedSw = 0;
    const StationLayout erased = buildErasedLayout(poly, &affectedEdges, &erasedSw);
    if (affectedEdges <= 0) {
        clearPendingErase();
        return;
    }

    m_layout = erased;
    clearPendingErase();
    rebuildScene();  // Keep current zoom & pan unchanged!
    emit layoutCropped(erased);
}

void StationGeoCanvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_hasData) {
        const QPointF vp = event->pos();
        if (m_legendToggleRect.contains(vp)) {
            m_legendCollapsed = !m_legendCollapsed;
            viewport()->update();
            event->accept();
            return;
        }
        if (m_legendRect.contains(vp)) {
            m_draggingLegend = true;
            m_legendDragStart = event->pos();
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
    }
    if (m_cropMode) {
        if (event->button() == Qt::LeftButton) {
            setFocus();
            clearPendingErase();
            m_isDrawingLasso = true;
            m_lastLassoScreenPos = event->pos();
            m_lassoPolyScene.push_back(mapToScene(event->pos()));
            updateLassoVisuals();
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton) {
            m_isRightPanning = true;
            m_lastRightPanPos = event->pos();
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
    }
    YardGraphicsView::mousePressEvent(event);
}

void StationGeoCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (m_draggingLegend) {
        const QPoint delta = event->pos() - m_legendDragStart;
        m_legendDragStart = event->pos();
        m_legendOffset += delta;
        viewport()->update();
        event->accept();
        return;
    }
    if (m_cropMode) {
        if (m_isRightPanning) {
            const QPoint delta = event->pos() - m_lastRightPanPos;
            m_lastRightPanPos = event->pos();
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
            verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
            event->accept();
            return;
        }
        if (m_isDrawingLasso) {
            const QPoint delta = event->pos() - m_lastLassoScreenPos;
            if (delta.x() * delta.x() + delta.y() * delta.y() >= 9) {  // >= 3px spacing
                m_lastLassoScreenPos = event->pos();
                m_lassoPolyScene.push_back(mapToScene(event->pos()));
                updateLassoVisuals();
            }
            event->accept();
            return;
        }
    }
    YardGraphicsView::mouseMoveEvent(event);
}

void StationGeoCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (m_draggingLegend && event->button() == Qt::LeftButton) {
        m_draggingLegend = false;
        setCursor(m_cropMode ? Qt::CrossCursor : Qt::ArrowCursor);
        event->accept();
        return;
    }
    if (m_cropMode) {
        if (m_isRightPanning && event->button() == Qt::RightButton) {
            m_isRightPanning = false;
            setCursor(Qt::CrossCursor);
            event->accept();
            return;
        }
        if (m_isDrawingLasso && event->button() == Qt::LeftButton) {
            m_isDrawingLasso = false;
            const QPointF endScene = mapToScene(event->pos());
            if (m_lassoPolyScene.isEmpty() ||
                std::hypot(endScene.x() - m_lassoPolyScene.back().x(),
                           endScene.y() - m_lassoPolyScene.back().y()) > 1e-4) {
                m_lassoPolyScene.push_back(endScene);
            }

            // Compute exact screen-pixel bounding box (never use QRectF(pt, 0x0).united()!)
            int minVx = 1000000, maxVx = -1000000;
            int minVy = 1000000, maxVy = -1000000;
            for (const QPointF& sp : m_lassoPolyScene) {
                const QPoint vp = mapFromScene(sp);
                minVx = std::min(minVx, vp.x());
                maxVx = std::max(maxVx, vp.x());
                minVy = std::min(minVy, vp.y());
                maxVy = std::max(maxVy, vp.y());
            }
            const int spanPx = std::max(maxVx - minVx, maxVy - minVy);
            if (m_lassoPolyScene.size() < 3 || spanPx < 8) {
                clearPendingErase();
                event->accept();
                return;
            }

            // Auto-close open freehand stroke with a straight line from end -> start
            const QPolygonF poly(m_lassoPolyScene);
            computeLassoPlans(poly, &m_pendingPlans, &m_pendingErasedSwitchPts,
                              &m_pendingDirectEdges, &m_pendingCascadeEdges, &m_pendingErasedSwitches);

            if (m_pendingPlans.isEmpty()) {
                m_isDrawingLasso = false;
                m_hasPendingSelection = false;
                m_lassoPolyScene.clear();
                m_pendingPlans.clear();
                m_pendingErasedSwitchPts.clear();
                m_pendingDirectEdges = 0;
                m_pendingCascadeEdges = 0;
                m_pendingErasedSwitches = 0;
                if (m_blinkTimer) m_blinkTimer->stop();
                clearOverlayItems();
                emit pendingEraseChanged(false, 0, 0, 0, true);
            } else {
                m_hasPendingSelection = true;
                m_blinkPhase = 0;
                updateLassoVisuals();
                m_blinkTimer->start();
                emit pendingEraseChanged(true, m_pendingDirectEdges, m_pendingCascadeEdges,
                                         m_pendingErasedSwitches, false);
            }
            event->accept();
            return;
        }
    }
    YardGraphicsView::mouseReleaseEvent(event);
}

void StationGeoCanvas::keyPressEvent(QKeyEvent* event) {
    if (m_cropMode) {
        if (event->key() == Qt::Key_Escape) {
            if (m_hasPendingSelection || m_isDrawingLasso) {
                clearPendingErase();
            } else {
                cancelCropMode();
            }
            event->accept();
            return;
        }
        if (m_hasPendingSelection &&
            (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter ||
             event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace)) {
            confirmPendingErase();
            event->accept();
            return;
        }
    }
    YardGraphicsView::keyPressEvent(event);
}

void StationGeoCanvas::hideEvent(QHideEvent* event) {
    if (m_blinkTimer && m_blinkTimer->isActive()) {
        m_blinkTimer->stop();
    }
    YardGraphicsView::hideEvent(event);
}

void StationGeoCanvas::showEvent(QShowEvent* event) {
    YardGraphicsView::showEvent(event);
    if (m_hasPendingSelection && m_blinkTimer && !m_blinkTimer->isActive()) {
        m_blinkTimer->start();
    }
}

bool StationGeoCanvas::viewportEvent(QEvent* event) {
    if (event->type() == QEvent::ToolTip && m_hasData && !m_cropMode) {
        auto* he = static_cast<QHelpEvent*>(event);
        if (m_legendRect.contains(he->pos())) {
            QToolTip::hideText();
            return true;
        }
        // Let switch/signal items show their own tooltips first
        QGraphicsItem* topItem = itemAt(he->pos());
        if (topItem && !topItem->toolTip().isEmpty()) {
            return YardGraphicsView::viewportEvent(event);
        }
        const QString edgeTip = findEdgeTooltipAt(mapToScene(he->pos()));
        if (!edgeTip.isEmpty()) {
            QToolTip::showText(he->globalPos(), edgeTip, viewport());
            return true;
        }
        QToolTip::hideText();
        return true;
    }
    return YardGraphicsView::viewportEvent(event);
}

QString StationGeoCanvas::findEdgeTooltipAt(const QPointF& scenePos) const {
    if (m_edgeTips.isEmpty()) return {};
    const double scale = std::max(1e-4, std::abs(transform().m11()));
    const double tol = std::max(7.0 / scale, 2.5);
    const double tolSq = tol * tol;

    QString bestTip;
    double bestDistSq = tolSq;
    for (const auto& et : m_edgeTips) {
        if (!et.bounds.adjusted(-tol, -tol, tol, tol).contains(scenePos)) continue;
        const double d1 = pointToSegDistSq(scenePos, et.p0, et.mid);
        const double d2 = pointToSegDistSq(scenePos, et.mid, et.p1);
        const double dSq = std::min(d1, d2);
        if (dSq < bestDistSq) {
            bestDistSq = dSq;
            bestTip = et.tooltip;
        }
    }
    return bestTip;
}

void StationGeoCanvas::updateLassoVisuals() {
    if (!m_cropMode || m_lassoPolyScene.isEmpty()) {
        clearOverlayItems();
        return;
    }

    // 1. Freehand stroke while drawing: ONLY open mouse trail (no interior shading!), plus small start dot.
    //    Once released & auto-closed (m_hasPendingSelection): closed shaded region + blinking dashed border.
    QPainterPath lassoPath;
    lassoPath.moveTo(m_lassoPolyScene.front());
    for (int i = 1; i < m_lassoPolyScene.size(); ++i) {
        lassoPath.lineTo(m_lassoPolyScene[i]);
    }

    if (m_isDrawingLasso) {
        QPen trailPen(QColor(220, 38, 38, 225), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        trailPen.setCosmetic(true);
        if (!m_lassoOutlineItem) {
            m_lassoOutlineItem = m_scene->addPath(lassoPath, trailPen, Qt::NoBrush);
            m_lassoOutlineItem->setZValue(90.0);
        } else {
            m_lassoOutlineItem->setPath(lassoPath);
            m_lassoOutlineItem->setPen(trailPen);
            m_lassoOutlineItem->setBrush(Qt::NoBrush);
        }
        if (!m_lassoStartDotItem) {
            auto* dot = new QGraphicsEllipseItem(-3.2, -3.2, 6.4, 6.4);
            dot->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
            dot->setPos(m_lassoPolyScene.front());
            dot->setPen(QPen(Qt::white, 1.0));
            dot->setBrush(QBrush(QColor(220, 38, 38)));
            dot->setZValue(95.0);
            m_scene->addItem(dot);
            m_lassoStartDotItem = dot;
        }
    } else {
        if (m_lassoStartDotItem) {
            m_scene->removeItem(m_lassoStartDotItem);
            delete m_lassoStartDotItem;
            m_lassoStartDotItem = nullptr;
        }
        if (m_lassoPolyScene.size() >= 3) {
            lassoPath.closeSubpath();
        }
        QPen outlinePen(QColor(220, 38, 38, 245), 2.3, Qt::CustomDashLine);
        outlinePen.setDashPattern({6.0, 4.0});
        outlinePen.setDashOffset(static_cast<qreal>(m_blinkPhase * 1.4));
        outlinePen.setCosmetic(true);
        const QBrush fillBrush(QColor(239, 68, 68, 30));

        if (!m_lassoOutlineItem) {
            m_lassoOutlineItem = m_scene->addPath(lassoPath, outlinePen, fillBrush);
            m_lassoOutlineItem->setZValue(90.0);
        } else {
            m_lassoOutlineItem->setPath(lassoPath);
            m_lassoOutlineItem->setPen(outlinePen);
            m_lassoOutlineItem->setBrush(fillBrush);
        }
    }

    // 2. Exact preview of the erased track sub-segments & switches (blinking dashed overlay)
    if (!m_hasPendingSelection || m_pendingPlans.isEmpty()) {
        if (m_previewBaseItem) {
            m_scene->removeItem(m_previewBaseItem);
            delete m_previewBaseItem;
            m_previewBaseItem = nullptr;
        }
        if (m_previewDashItem) {
            m_scene->removeItem(m_previewDashItem);
            delete m_previewDashItem;
            m_previewDashItem = nullptr;
        }
        if (m_previewCascadeDashItem) {
            m_scene->removeItem(m_previewCascadeDashItem);
            delete m_previewCascadeDashItem;
            m_previewCascadeDashItem = nullptr;
        }
        for (QGraphicsItem* it : m_previewNodeItems) {
            m_scene->removeItem(it);
            delete it;
        }
        m_previewNodeItems.clear();
        return;
    }

    QHash<qint64, YardNode> nodeMap;
    nodeMap.reserve(m_layout.nodes.size());
    for (const auto& n : m_layout.nodes) {
        nodeMap.insert(n.id, n);
    }

    QPainterPath allErasePath;
    QPainterPath directErasePath;
    QPainterPath cascadeErasePath;
    auto appendSpansToPath = [&](const QPointF& wP0, const QPointF& wP1,
                                 const QPointF& wT0, const QPointF& wT1,
                                 const QVector<QPair<double, double>>& spans,
                                 QPainterPath& dstPath) {
        for (const auto& sp : spans) {
            constexpr int kSubSteps = 10;
            const QPointF firstW = StationLayout::evalHermite(wP0, wP1, wT0, wT1, sp.first);
            const QPointF firstD = worldToDisplay(firstW.x(), firstW.y());
            dstPath.moveTo(firstD);
            allErasePath.moveTo(firstD);
            for (int s = 1; s <= kSubSteps; ++s) {
                const double t = sp.first + (sp.second - sp.first) * (static_cast<double>(s) / kSubSteps);
                const QPointF curW = StationLayout::evalHermite(wP0, wP1, wT0, wT1, t);
                const QPointF curD = worldToDisplay(curW.x(), curW.y());
                dstPath.lineTo(curD);
                allErasePath.lineTo(curD);
            }
        }
    };

    for (const auto& plan : m_pendingPlans) {
        if (plan.edgeIndex < 0 || plan.edgeIndex >= m_layout.edges.size()) continue;
        const auto& e = m_layout.edges[plan.edgeIndex];
        if (!nodeMap.contains(e.n0) || !nodeMap.contains(e.n1)) continue;
        const auto& n0 = nodeMap.value(e.n0);
        const auto& n1 = nodeMap.value(e.n1);
        const QPointF wP0(n0.x, n0.y);
        const QPointF wP1(n1.x, n1.y);
        const QPointF wT0(e.t0x, e.t0y);
        const QPointF wT1(e.t1x, e.t1y);

        appendSpansToPath(wP0, wP1, wT0, wT1, plan.directEraseSpans, directErasePath);
        appendSpansToPath(wP0, wP1, wT0, wT1, plan.cascadeEraseSpans, cascadeErasePath);
    }

    QPen basePen(QColor(255, 255, 255, 235), 6.2, Qt::SolidLine, Qt::RoundCap);
    basePen.setCosmetic(true);
    if (!m_previewBaseItem) {
        m_previewBaseItem = m_scene->addPath(allErasePath, basePen);
        m_previewBaseItem->setZValue(92.0);
    } else {
        m_previewBaseItem->setPath(allErasePath);
    }

    QPen dashPen(QColor(239, 68, 68), 4.2, Qt::CustomDashLine, Qt::FlatCap);
    dashPen.setDashPattern({6.0, 4.5});
    dashPen.setDashOffset(static_cast<qreal>(m_blinkPhase));
    dashPen.setCosmetic(true);
    if (!m_previewDashItem) {
        m_previewDashItem = m_scene->addPath(directErasePath, dashPen);
        m_previewDashItem->setZValue(94.0);
    } else {
        m_previewDashItem->setPath(directErasePath);
        m_previewDashItem->setPen(dashPen);
    }

    if (!cascadeErasePath.isEmpty()) {
        QPen cascPen(QColor(245, 158, 11), 4.0, Qt::CustomDashLine, Qt::FlatCap);
        cascPen.setDashPattern({5.5, 4.5});
        cascPen.setDashOffset(static_cast<qreal>(m_blinkPhase));
        cascPen.setCosmetic(true);
        if (!m_previewCascadeDashItem) {
            m_previewCascadeDashItem = m_scene->addPath(cascadeErasePath, cascPen);
            m_previewCascadeDashItem->setZValue(93.5);
        } else {
            m_previewCascadeDashItem->setPath(cascadeErasePath);
            m_previewCascadeDashItem->setPen(cascPen);
        }
    } else if (m_previewCascadeDashItem) {
        m_scene->removeItem(m_previewCascadeDashItem);
        delete m_previewCascadeDashItem;
        m_previewCascadeDashItem = nullptr;
    }

    for (QGraphicsItem* it : m_previewNodeItems) {
        m_scene->removeItem(it);
        delete it;
    }
    m_previewNodeItems.clear();
    for (const QPointF& pt : m_pendingErasedSwitchPts) {
        auto* ring = new QGraphicsEllipseItem(-4.5, -4.5, 9.0, 9.0);
        ring->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        ring->setPos(pt);
        ring->setPen(QPen(QColor(220, 38, 38), 1.8, Qt::DashLine));
        ring->setBrush(QBrush(QColor(254, 226, 226, 175)));
        ring->setZValue(96.0);
        m_scene->addItem(ring);
        m_previewNodeItems.push_back(ring);
    }
}

void StationGeoCanvas::onBlinkTick() {
    if (!m_hasPendingSelection) {
        m_blinkTimer->stop();
        return;
    }
    ++m_blinkPhase;
    // Crisp flashing feel on the closed boundary dashed border + marching ants on erased tracks
    const bool flashOn = ((m_blinkPhase / 3) % 2 == 0);

    if (m_lassoOutlineItem) {
        QPen outlinePen(flashOn ? QColor(220, 38, 38, 250) : QColor(239, 68, 68, 65),
                        flashOn ? 2.5 : 1.8, Qt::CustomDashLine);
        outlinePen.setDashPattern({6.0, 4.0});
        outlinePen.setDashOffset(static_cast<qreal>(m_blinkPhase * 1.4));
        outlinePen.setCosmetic(true);
        m_lassoOutlineItem->setPen(outlinePen);
        m_lassoOutlineItem->setBrush(QBrush(flashOn ? QColor(239, 68, 68, 34) : QColor(239, 68, 68, 16)));
    }
    if (m_previewDashItem) {
        QPen dashPen(flashOn ? QColor(239, 68, 68, 255) : QColor(251, 146, 60, 175),
                     4.2, Qt::CustomDashLine, Qt::FlatCap);
        dashPen.setDashPattern({6.0, 4.5});
        dashPen.setDashOffset(static_cast<qreal>(m_blinkPhase * 1.6));
        dashPen.setCosmetic(true);
        m_previewDashItem->setPen(dashPen);
    }
    if (m_previewCascadeDashItem) {
        QPen cascPen(flashOn ? QColor(245, 158, 11, 250) : QColor(217, 119, 6, 120),
                     4.0, Qt::CustomDashLine, Qt::FlatCap);
        cascPen.setDashPattern({5.5, 4.5});
        cascPen.setDashOffset(static_cast<qreal>(m_blinkPhase * 1.6));
        cascPen.setCosmetic(true);
        m_previewCascadeDashItem->setPen(cascPen);
    }
    for (QGraphicsItem* it : m_previewNodeItems) {
        if (auto* ring = dynamic_cast<QGraphicsEllipseItem*>(it)) {
            ring->setPen(QPen(flashOn ? QColor(220, 38, 38, 255) : QColor(249, 115, 22, 110), 1.8, Qt::DashLine));
            ring->setBrush(QBrush(flashOn ? QColor(254, 202, 202, 210) : QColor(255, 237, 213, 110)));
        }
    }
}

void StationGeoCanvas::drawForeground(QPainter* painter, const QRectF&) {
    if (!m_hasData) return;

    painter->save();
    painter->resetTransform();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const int vw = viewport()->width();
    const int vh = viewport()->height();

    QFont f = painter->font();
    f.setPointSizeF(7.6);
    f.setBold(false);
    painter->setFont(f);

    // Compact, draggable & collapsible bottom-right Speed & Switch Legend (matches MapCanvas)
    const int legW = m_legendCollapsed ? 72 : 164;
    const int legH = m_legendCollapsed ? 22 : 124;
    const int defLegX = vw - legW - 12;
    const int defLegY = vh - legH - 12;
    const int legX = std::clamp(defLegX + m_legendOffset.x(), 6, std::max(6, vw - legW - 6));
    const int legY = std::clamp(defLegY + m_legendOffset.y(), 6, std::max(6, vh - legH - 6));

    m_legendRect = QRectF(legX, legY, legW, legH);
    m_legendToggleRect = QRectF(legX + legW - 20, legY + 2, 18, 18);

    painter->setPen(QPen(QColor(148, 163, 184, 190), 1.0));
    painter->setBrush(QColor(255, 255, 255, 234));
    painter->drawRoundedRect(m_legendRect, 5.0, 5.0);

    painter->setPen(QColor(100, 116, 139));
    painter->drawText(m_legendToggleRect, Qt::AlignCenter,
                      m_legendCollapsed ? QStringLiteral("+") : QStringLiteral("−"));

    if (m_legendCollapsed) {
        painter->setPen(QColor(15, 23, 42));
        painter->drawText(QRectF(legX + 8, legY, legW - 26, legH),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          tpft::i18n::tr("图例", "Legend"));
    } else {
        QFont titleF = f;
        titleF.setBold(true);
        painter->setFont(titleF);
        painter->setPen(QColor(15, 23, 42));
        painter->drawText(legX + 8, legY + 14, tpft::i18n::tr("图例 · 轨道限速", "Speed Legend"));

        painter->setFont(f);
        auto drawSpeedRow = [&](int row, const QColor& col, const QString& label) {
            const int y = legY + 28 + row * 14;
            painter->setPen(QPen(col, 3.2, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(legX + 9, y - 3, legX + 27, y - 3);
            painter->setPen(QColor(51, 65, 85));
            painter->drawText(legX + 34, y + 1, label);
        };

        drawSpeedRow(0, colorForSpeed(300.0), QStringLiteral("≥ 300 km/h"));
        drawSpeedRow(1, colorForSpeed(200.0), QStringLiteral("200–299 km/h"));
        drawSpeedRow(2, colorForSpeed(120.0), QStringLiteral("120–199 km/h"));
        drawSpeedRow(3, colorForSpeed(80.0), QStringLiteral("80–119 km/h"));
        drawSpeedRow(4, colorForSpeed(40.0), tpft::i18n::tr("< 80 km/h (低速道岔)", "< 80 km/h (switches)"));

        // Row 5: station tracks (platform blue + station teal)
        {
            const int y = legY + 28 + 5 * 14;
            painter->setPen(QPen(QColor(29, 78, 216), 3.6, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(legX + 9, y - 3, legX + 17, y - 3);
            painter->setPen(QPen(QColor(15, 118, 110), 3.4, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(legX + 20, y - 3, legX + 28, y - 3);
            painter->setPen(QColor(51, 65, 85));
            painter->drawText(legX + 34, y + 1, tpft::i18n::tr("站台 / 站内股道", "Platform / Station Track"));
        }

        // Row 6: single switch (orange) & double-slip/crossing (red)
        {
            const int y = legY + 28 + 6 * 14;
            auto drawDiamond = [&](double cx, double cy, double r, const QColor& fill, const QColor& stroke) {
                QPolygonF d;
                d << QPointF(cx, cy - r) << QPointF(cx + r, cy)
                  << QPointF(cx, cy + r) << QPointF(cx - r, cy);
                painter->setPen(QPen(stroke, 0.8));
                painter->setBrush(fill);
                painter->drawPolygon(d);
            };
            drawDiamond(legX + 13.0, y - 3.0, 2.8, QColor(245, 158, 11), QColor(146, 64, 14));
            drawDiamond(legX + 24.0, y - 3.0, 3.2, QColor(220, 38, 38), QColor(127, 29, 29));
            painter->setPen(QColor(51, 65, 85));
            painter->drawText(legX + 34, y + 1, tpft::i18n::tr("单开 / 复式道岔", "Switch / Double Slip"));
        }
    }

    painter->restore();
}

QPointF StationGeoCanvas::worldToDisplay(double wx, double wy) const {
    const double dx = wx - m_layout.x;
    const double dy = wy - m_layout.y;
    const double u = dx * m_axis.x() + dy * m_axis.y();
    const double v = -dx * m_axis.y() + dy * m_axis.x();

    double uOut = u;
    if (m_alignHorizontal && m_stUMax > m_stUMin + 10.0) {
        const double stMid = 0.5 * (m_stUMin + m_stUMax);
        const double halfSpan = 0.5 * (m_stUMax - m_stUMin);
        const double compHalf = halfSpan * m_stationCompress;
        if (u < m_stUMin) {
            uOut = (stMid - compHalf) - (m_stUMin - u);
        } else if (u > m_stUMax) {
            uOut = (stMid + compHalf) + (u - m_stUMax);
        } else {
            uOut = stMid + (u - stMid) * m_stationCompress;
        }
    }
    const double yOut = -v * (m_alignHorizontal ? m_yStretch : 1.0);
    return QPointF(uOut, yOut);
}

QPointF StationGeoCanvas::vecToDisplay(double vx, double vy, double uMid) const {
    const double tu = vx * m_axis.x() + vy * m_axis.y();
    const double tv = -vx * m_axis.y() + vy * m_axis.x();
    const double xScale = (m_alignHorizontal && uMid >= m_stUMin && uMid <= m_stUMax)
                              ? m_stationCompress
                              : 1.0;
    const double yScale = m_alignHorizontal ? m_yStretch : 1.0;
    return QPointF(tu * xScale, -tv * yScale);
}

void StationGeoCanvas::rebuildScene() {
    m_lassoOutlineItem = nullptr;
    m_lassoStartDotItem = nullptr;
    m_previewBaseItem = nullptr;
    m_previewDashItem = nullptr;
    m_previewCascadeDashItem = nullptr;
    m_previewNodeItems.clear();
    m_edgeTips.clear();
    m_scene->clear();
    if (!m_hasData || m_layout.nodes.isEmpty()) return;

    m_axis = m_alignHorizontal ? m_layout.principalAxis() : QPointF(1.0, 0.0);

    // Compute station platform longitudinal bounds [m_stUMin, m_stUMax]
    QHash<qint64, double> rawU;
    rawU.reserve(m_layout.nodes.size());
    for (const auto& n : m_layout.nodes) {
        const double dx = n.x - m_layout.x;
        const double dy = n.y - m_layout.y;
        rawU.insert(n.id, dx * m_axis.x() + dy * m_axis.y());
    }
    m_stUMin = 1e9;
    m_stUMax = -1e9;
    for (const auto& e : m_layout.edges) {
        if (!e.isStation) continue;
        m_stUMin = std::min(m_stUMin, std::min(rawU.value(e.n0), rawU.value(e.n1)));
        m_stUMax = std::max(m_stUMax, std::max(rawU.value(e.n0), rawU.value(e.n1)));
    }
    if (m_stUMin >= m_stUMax) {
        m_stUMin = -80.0;
        m_stUMax = 80.0;
    }

    QHash<qint64, QPointF> nodePt;
    nodePt.reserve(m_layout.nodes.size());
    for (const auto& n : m_layout.nodes) {
        nodePt.insert(n.id, worldToDisplay(n.x, n.y));
    }

    QHash<QString, QString> ownerIdToName;
    if (m_layout.isMerged()) {
        const int n = std::min(m_layout.mergedSourceIds.size(), m_layout.mergedSourceNames.size());
        for (int i = 0; i < n; ++i) {
            ownerIdToName.insert(m_layout.mergedSourceIds[i], m_layout.mergedSourceNames[i]);
        }
    }

    QMap<QPair<QString, int>, QVector<QPointF>> platformMidPoints;

    // Batch edges by visual style so even 1,300+ edge yards render in ~10 QGraphicsPathItems instead of 3,000+
    struct StyleBucket {
        QColor color;
        double widthPx = 2.0;
        double zVal = 5.0;
        QPainterPath path;
    };
    QPainterPath haloBatch;
    QMap<int, QPainterPath> casingBatches;  // key = round(widthPx * 10)
    QMap<int, StyleBucket> mainBatches;

    m_edgeTips.reserve(m_layout.edges.size());
    for (const auto& e : m_layout.edges) {
        if (!nodePt.contains(e.n0) || !nodePt.contains(e.n1)) continue;
        const QPointF p0 = nodePt.value(e.n0);
        const QPointF p1 = nodePt.value(e.n1);
        const double uMid = 0.5 * (rawU.value(e.n0) + rawU.value(e.n1));
        const QPointF t0 = vecToDisplay(e.t0x, e.t0y, uMid);
        const QPointF t1 = vecToDisplay(e.t1x, e.t1y, uMid);

        QColor trackColor;
        double widthPx = 2.0;
        double zVal = 5.0;
        int bucketKey = 0;
        QString roleText;
        if (e.isStation && e.platformIdx > 0) {
            appendHermiteAdaptive(haloBatch, p0, p1, t0, t1);
            trackColor = QColor(29, 78, 216);
            widthPx = 3.8;
            zVal = 8.0;
            bucketKey = 100;
            const QString ownerName = m_layout.isMerged()
                ? ownerIdToName.value(e.ownerStationId.isEmpty() ? m_layout.stationId : e.ownerStationId)
                : QString();
            roleText = ownerName.isEmpty()
                ? tpft::i18n::tr("站台 %1 股道", "Platform %1 Track").arg(e.platformIdx)
                : tpft::i18n::tr("%1 站台 %2 股道", "%1 Platform %2 Track").arg(ownerName).arg(e.platformIdx);
        } else if (e.isStation) {
            trackColor = QColor(15, 118, 110);
            widthPx = 3.5;
            zVal = 7.0;
            bucketKey = 90;
            roleText = tpft::i18n::tr("站内股道", "Station Track");
        } else {
            trackColor = colorForSpeed(e.speedKmh);
            widthPx = 3.2;
            zVal = 5.0;
            if (e.speedKmh >= 300.0) bucketKey = 5;
            else if (e.speedKmh >= 200.0) bucketKey = 4;
            else if (e.speedKmh >= 140.0) bucketKey = 3;
            else if (e.speedKmh >= 80.0) bucketKey = 2;
            else bucketKey = 1;
            roleText = tpft::i18n::tr("咽喉/区段股道", "Station Throat / Line Track");
        }

        auto& bucket = mainBatches[bucketKey];
        if (bucket.path.isEmpty()) {
            bucket.color = trackColor;
            bucket.widthPx = widthPx;
            bucket.zVal = zVal;
        }
        const QPointF midPt = appendHermiteAdaptive(bucket.path, p0, p1, t0, t1);
        appendHermiteAdaptive(casingBatches[static_cast<int>(std::lround(widthPx * 10.0))], p0, p1, t0, t1);

        if (e.isStation && e.platformIdx > 0) {
            const QString ownerKey = m_layout.isMerged()
                ? (e.ownerStationId.isEmpty() ? m_layout.stationId : e.ownerStationId)
                : QString();
            platformMidPoints[{ownerKey, e.platformIdx}].push_back(midPt);
        }

        CachedEdgeTip tip;
        const double minX = std::min({p0.x(), midPt.x(), p1.x()});
        const double maxX = std::max({p0.x(), midPt.x(), p1.x()});
        const double minY = std::min({p0.y(), midPt.y(), p1.y()});
        const double maxY = std::max({p0.y(), midPt.y(), p1.y()});
        tip.bounds = QRectF(minX, minY, maxX - minX, maxY - minY);
        tip.p0 = p0;
        tip.mid = midPt;
        tip.p1 = p1;
        tip.tooltip = tpft::i18n::tr("%1\nEdge ID: %2\n限速: %3 km/h | 电气化: %4",
                                     "%1\nEdge ID: %2\nSpeed Limit: %3 km/h | Electrified: %4")
                          .arg(roleText)
                          .arg(e.id)
                          .arg(e.speedKmh, 0, 'f', 0)
                          .arg(e.catenary ? tpft::i18n::tr("是", "Yes") : tpft::i18n::tr("否", "No"));
        m_edgeTips.push_back(std::move(tip));

        if (m_showSignals && e.signalMask != 0) {
            addTinySignalMarker(m_scene, midPt, e.signalMask, 18.0);
        }
    }

    if (!haloBatch.isEmpty()) {
        QPen haloPen(QColor(59, 130, 246, 48), 9.5, Qt::SolidLine, Qt::FlatCap);
        haloPen.setCosmetic(true);
        auto* halo = m_scene->addPath(haloBatch, haloPen);
        halo->setZValue(2.0);
    }
    for (auto it = casingBatches.constBegin(); it != casingBatches.constEnd(); ++it) {
        const double baseW = static_cast<double>(it.key()) / 10.0;
        QPen casingPen(QColor(15, 23, 42, 72), baseW + 1.4, Qt::SolidLine, Qt::RoundCap);
        casingPen.setCosmetic(true);
        auto* casing = m_scene->addPath(it.value(), casingPen);
        casing->setZValue(4.5);
    }
    for (auto it = mainBatches.constBegin(); it != mainBatches.constEnd(); ++it) {
        const auto& b = it.value();
        QPen mainPen(b.color, b.widthPx, Qt::SolidLine, Qt::RoundCap);
        mainPen.setCosmetic(true);
        auto* item = m_scene->addPath(b.path, mainPen);
        item->setZValue(b.zVal);
    }

    for (const auto& n : m_layout.nodes) {
        if (n.degree < 3 && !n.doubleSlip) continue;
        const QPointF pt = nodePt.value(n.id);
        const bool isSlip = n.doubleSlip || n.degree >= 4;
        const QString tip = isSlip
            ? tpft::i18n::tr("复式交分/交叉道岔 (Node %1, 分支数 %2)",
                             "Double Slip / Crossing (Node %1, Branches: %2)").arg(n.id).arg(n.degree)
            : tpft::i18n::tr("单开道岔 (Node %1, 分支数 %2)",
                             "Single Switch (Node %1, Branches: %2)").arg(n.id).arg(n.degree);
        addTinySwitchMarker(m_scene, pt, isSlip, tip, 20.0);
    }

    // 1. Official in-game platform indices (only show platform numbers when available;
    //    never show duplicate auto-assigned geometric track numbers alongside them).
    if (!platformMidPoints.isEmpty()) {
        for (auto it = platformMidPoints.constBegin(); it != platformMidPoints.constEnd(); ++it) {
            const auto& pts = it.value();
            if (pts.isEmpty()) continue;
            QPointF avg(0.0, 0.0);
            for (const auto& p : pts) avg += p;
            avg /= static_cast<double>(pts.size());

            const QString& ownerId = it.key().first;
            const int platIdx = it.key().second;
            const QString ownerName = m_layout.isMerged() ? ownerIdToName.value(ownerId) : QString();
            const QString label = ownerName.isEmpty()
                ? tpft::i18n::tr("%1站台", "Platform %1").arg(platIdx)
                : tpft::i18n::tr("%1 %2站台", "%1 Platform %2").arg(ownerName).arg(platIdx);
            const bool isFreightOwner = ownerName.contains(QStringLiteral("货场"))
                || ownerName.contains(QStringLiteral("货运"));
            const QColor bgCol = isFreightOwner ? QColor(254, 243, 199, 238) : QColor(239, 246, 255, 235);
            const QColor bdCol = isFreightOwner ? QColor(217, 119, 6) : QColor(37, 99, 235);
            const QColor fgCol = isFreightOwner ? QColor(146, 64, 14) : QColor(30, 58, 138);

            addCosmeticBadge(m_scene, avg, QPointF(0.0, 0.0),
                             label, bgCol, bdCol, fgCol, 7.5, 28.0);
        }
    } else {
        // Fallback only for legacy scans that predate in-game platform index export
        const QVector<StationTrackInfo> geomTracks = extractStationTracks(m_layout);
        if (!geomTracks.isEmpty()) {
            QHash<qint64, int> edgeToGeomTrack;
            for (const auto& tk : geomTracks) {
                for (qint64 eid : tk.edgeIds) edgeToGeomTrack.insert(eid, tk.trackIdx1Based);
            }
            QMap<int, QVector<QPointF>> trackAnchorPts;
            for (const auto& e : m_layout.edges) {
                const int tkIdx = edgeToGeomTrack.value(e.id, 0);
                if (tkIdx <= 0 || !nodePt.contains(e.n0) || !nodePt.contains(e.n1)) continue;
                trackAnchorPts[tkIdx].push_back(nodePt.value(e.n0));
                trackAnchorPts[tkIdx].push_back(nodePt.value(e.n1));
            }
            for (auto it = trackAnchorPts.constBegin(); it != trackAnchorPts.constEnd(); ++it) {
                const auto& pts = it.value();
                if (pts.isEmpty()) continue;
                QPointF avg(0.0, 0.0);
                for (const auto& p : pts) avg += p;
                avg /= static_cast<double>(pts.size());
                addCosmeticBadge(m_scene, avg, QPointF(0.0, 0.0),
                                 tpft::i18n::tr("%1站台", "Platform %1").arg(it.key()),
                                 QColor(241, 245, 249, 238),
                                 QColor(100, 116, 139),
                                 QColor(30, 41, 59),
                                 7.4, 26.0);
            }
        }
    }

    if (m_showExits) {
        // Group spatially close exit nodes so parallel double-tracks share one clean badge
        // while distinct destination names are NEVER dropped!
        struct ExitBadgeCluster {
            QPointF sumPt;
            int count = 0;
            int enabledCount = 0;
            QStringList names;
            QSet<QString> seenNames;
            bool hasUnnamed = false;
        };
        QVector<ExitBadgeCluster> clusters;
        auto formatExitTag = [](const YardExit& ex) -> QString {
            QString s = ex.toStationName.isEmpty() ? tpft::i18n::tr("区间", "Line Section") : ex.toStationName;
            if (!ex.enabled) s += tpft::i18n::tr("[禁]", " [Disabled]");
            else if (ex.directionOverride == 1) s += tpft::i18n::tr("[进]", " [Inbound]");
            else if (ex.directionOverride == 2) s += tpft::i18n::tr("[出]", " [Outbound]");
            return s;
        };
        for (const auto& ex : m_layout.exits) {
            if (!nodePt.contains(ex.nodeId)) continue;
            const QPointF pt = nodePt.value(ex.nodeId);
            const QString tag = formatExitTag(ex);
            int targetIdx = -1;
            for (int ci = 0; ci < clusters.size(); ++ci) {
                const QPointF center = clusters[ci].sumPt / static_cast<double>(clusters[ci].count);
                if (std::hypot(pt.x() - center.x(), pt.y() - center.y()) < 26.0) {
                    targetIdx = ci;
                    break;
                }
            }
            if (targetIdx < 0) {
                ExitBadgeCluster cl;
                cl.sumPt = pt;
                cl.count = 1;
                cl.enabledCount = ex.enabled ? 1 : 0;
                if (ex.toStationName.isEmpty() && ex.enabled && ex.directionOverride == 0) {
                    cl.hasUnnamed = true;
                } else {
                    cl.names.push_back(tag);
                    cl.seenNames.insert(tag);
                }
                clusters.push_back(std::move(cl));
            } else {
                auto& cl = clusters[targetIdx];
                cl.sumPt += pt;
                ++cl.count;
                if (ex.enabled) ++cl.enabledCount;
                if (ex.toStationName.isEmpty() && ex.enabled && ex.directionOverride == 0) {
                    cl.hasUnnamed = true;
                } else if (!cl.seenNames.contains(tag)) {
                    cl.names.push_back(tag);
                    cl.seenNames.insert(tag);
                }
            }
        }
        for (const auto& cl : clusters) {
            const QPointF pt = cl.sumPt / static_cast<double>(cl.count);
            const bool isRight = (pt.x() >= 0.0);
            const QString combined = cl.names.isEmpty()
                                         ? tpft::i18n::tr("区间", "Line Section")
                                         : cl.names.join(QStringLiteral(" / "));
            const QString label = isRight
                                      ? QStringLiteral("%1 →").arg(combined)
                                      : QStringLiteral("← %1").arg(combined);
            const bool allDisabled = (cl.enabledCount == 0);
            addCosmeticBadge(m_scene, pt, QPointF(isRight ? 36.0 : -36.0, 0.0), label,
                             allDisabled ? QColor(241, 245, 249, 220) : QColor(254, 243, 199, 235),
                             allDisabled ? QColor(148, 163, 184) : QColor(217, 119, 6),
                             allDisabled ? QColor(100, 116, 139) : QColor(120, 53, 15),
                             7.8, 32.0);
        }
    }
}

}  // namespace tpft
