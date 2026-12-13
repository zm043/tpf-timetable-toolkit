#ifndef TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_VIEWS_H
#define TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_VIEWS_H

#include "data/station_layout.h"

#include <QGraphicsView>
#include <QPair>
#include <QPoint>
#include <QPolygonF>
#include <QRectF>
#include <QString>
#include <QVector>

class QEvent;
class QGraphicsItem;
class QGraphicsPathItem;
class QGraphicsScene;
class QHideEvent;
class QTimer;
class QWidget;

namespace tpft {

// Base pan/zoom QGraphicsView with bottom-left +/-/fit controls and reliable initial fit.
class YardGraphicsView : public QGraphicsView {
    Q_OBJECT

public:
    explicit YardGraphicsView(QWidget* parent = nullptr);
    void fitYardToView();
    void zoomByFactor(double factor);

protected:
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

    void markNeedsFit();
    QGraphicsScene* m_scene = nullptr;

private:
    void repositionOverlayControls();

    bool m_isPanning = false;
    bool m_hasFittedOnce = false;
    bool m_pendingFit = false;
    QPoint m_lastPanPos;
    QWidget* m_zoomOverlay = nullptr;
};

// Geographic (Hermite curve) station platform & throat view with:
// - cosmetic screen-pixel strokes & tiny switch markers
// - optional platform-core horizontal compression & vertical Y-stretch
// - freehand lasso throat erase tool with animated blinking dashed preview & exact Hermite cutting
class StationGeoCanvas : public YardGraphicsView {
    Q_OBJECT

public:
    explicit StationGeoCanvas(QWidget* parent = nullptr);

    void setLayoutData(const StationLayout& layout, bool refitView = true);
    void setAlignHorizontal(bool align);
    void setShowSignals(bool show);
    void setShowExits(bool show);
    void setYStretch(double stretch);          // 1.0 = true aspect, 2.5 = expanded vertically
    void setStationCompress(double compress);  // 1.0 = true length, 0.45 = compact platforms

    // Freehand lasso erase mode:
    // - Hold left mouse button and drag a free closed loop around the throat area to erase
    // - Releasing shows blinking dashed red preview of exact tracks/switches to be deleted
    // - Confirming deletes ONLY the previewed region (preserving current zoom/pan)
    void setCropMode(bool enabled);
    bool isCropMode() const { return m_cropMode; }
    bool hasPendingErase() const { return m_hasPendingSelection; }
    void confirmPendingErase();
    void clearPendingErase();
    void cancelCropMode();

    // Pure geometry helper (also useful for verification): compute erased layout for a scene-space polygon
    StationLayout buildErasedLayout(const QPolygonF& polyScene,
                                    int* outAffectedEdges = nullptr,
                                    int* outErasedSwitches = nullptr) const;

signals:
    void layoutCropped(const StationLayout& croppedLayout);
    void cropModeChanged(bool active);
    void pendingEraseChanged(bool hasPending,
                             int directEdges,
                             int cascadeEdges,
                             int erasedSwitches,
                             bool emptyHit = false);

protected:
    bool viewportEvent(QEvent* event) override;
    void drawForeground(QPainter* painter, const QRectF& rect) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    struct CachedEdgeTip {
        QRectF bounds;
        QPointF p0;
        QPointF mid;
        QPointF p1;
        QString tooltip;
    };
    struct EdgeCutPlan {
        int edgeIndex = -1;
        QVector<QPair<double, double>> eraseSpans;
        QVector<QPair<double, double>> directEraseSpans;
        QVector<QPair<double, double>> cascadeEraseSpans;
        QVector<QPair<double, double>> keepSpans;
        bool isPureCascade = false;
    };

    void rebuildScene();
    void computeLassoPlans(const QPolygonF& polyScene,
                           QVector<EdgeCutPlan>* outPlans,
                           QVector<QPointF>* outErasedSwitchPts,
                           int* outDirectEdgeCount,
                           int* outCascadeEdgeCount,
                           int* outErasedSwitchCount) const;
    void updateLassoVisuals();
    void onBlinkTick();
    void clearOverlayItems();
    QString findEdgeTooltipAt(const QPointF& scenePos) const;
    QPointF worldToDisplay(double wx, double wy) const;
    QPointF vecToDisplay(double vx, double vy, double uMid) const;

    StationLayout m_layout;
    bool m_hasData = false;
    bool m_alignHorizontal = true;
    bool m_showSignals = true;
    bool m_showExits = true;
    double m_yStretch = 2.4;
    double m_stationCompress = 0.48;

    // Cached transform parameters for worldToDisplay
    QPointF m_axis{1.0, 0.0};
    double m_stUMin = -100.0;
    double m_stUMax = 100.0;

    // Interactive freehand lasso erase state
    bool m_cropMode = false;
    bool m_isDrawingLasso = false;
    bool m_hasPendingSelection = false;
    bool m_isRightPanning = false;
    QPoint m_lastRightPanPos;
    QPoint m_lastLassoScreenPos;
    QVector<QPointF> m_lassoPolyScene;
    QVector<EdgeCutPlan> m_pendingPlans;
    int m_pendingDirectEdges = 0;
    int m_pendingCascadeEdges = 0;
    int m_pendingErasedSwitches = 0;
    QVector<QPointF> m_pendingErasedSwitchPts;

    QGraphicsPathItem* m_lassoOutlineItem = nullptr;
    QGraphicsItem* m_lassoStartDotItem = nullptr;
    QGraphicsPathItem* m_previewBaseItem = nullptr;
    QGraphicsPathItem* m_previewDashItem = nullptr;
    QGraphicsPathItem* m_previewCascadeDashItem = nullptr;
    QVector<QGraphicsItem*> m_previewNodeItems;
    QTimer* m_blinkTimer = nullptr;
    int m_blinkPhase = 0;

    // Collapsible & draggable bottom-right speed/switch legend (matches MapCanvas style)
    bool m_legendCollapsed = false;
    QPoint m_legendOffset;
    QRectF m_legendRect;
    QRectF m_legendToggleRect;
    bool m_draggingLegend = false;
    QPoint m_legendDragStart;

    QVector<CachedEdgeTip> m_edgeTips;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_STATION_LAYOUT_VIEWS_H
