#ifndef TPF_TIMETABLE_TOOLKIT_MAP_CANVAS_H
#define TPF_TIMETABLE_TOOLKIT_MAP_CANVAS_H

#include "data/project_model.h"
#include "data/station_relations.h"

#include <QColor>
#include <QElapsedTimer>
#include <QGraphicsView>
#include <QHash>
#include <QPoint>
#include <QRectF>
#include <QSet>
#include <QSizeF>
#include <QString>
#include <QVector>

class QGraphicsItem;
class QGraphicsScene;

namespace tpft {

enum class MapDisplayMode {
    Speed = 0,
    RulerStatus = 1,
};

class MapCanvas : public QGraphicsView {
    Q_OBJECT

public:
    explicit MapCanvas(QWidget* parent = nullptr);

    void setRelations(const StationRelations& relations, bool manager = true);
    void locateStation(const QString& id);
    void setModel(const ProfilerModel* model);
    void refreshVisuals();
    void clearMap();
    void fitMapToView();

    void setDisplayMode(MapDisplayMode mode);
    void setDeleteMode(bool enabled);
    void setActiveRulerId(const QString& rulerId);
    void setHighlightedSegments(const QSet<QString>& segmentIds);
    void setHighlightedStations(const QSet<QString>& stationIds);
    void setHighlightedPassStations(const QSet<QString>& stationIds);
    void setStationStatusColors(const QHash<QString, QColor>& stationColors);
    void setSelectedSegmentId(const QString& segmentId);
    void clearTransientSelection();
    QString selectedSegmentId() const { return m_selectedSegmentId; }

    void setShowGrid(bool visible);
    void setShowStations(bool visible);
    void setShowStationLabels(bool visible);

signals:
    void manageStationRequested(const QString& id);
    void stationClicked(const QString& stationId);
    void segmentClicked(const QString& segmentId);
    void segmentDeleteRequested(const QString& segmentId);
    void emptyClicked();

protected:
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void drawBackground(QPainter* painter, const QRectF& rect) override;
    void drawForeground(QPainter* painter, const QRectF& rect) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    struct CachedSegmentHit {
        QString id;
        QRectF sceneBounds;
        QVector<QPointF> scenePoly;
    };
    struct CachedStationEntry {
        QString id;
        QString name;
        QPointF scenePos;
        bool isWaypoint = false;
    };

    void rebuildScene();
    void updateItemHoverState(const QString& newHoverSt, const QString& newHoverSeg);
    void updateItemSelectionState(const QString& newSelSt, const QString& newSelSeg);
    void ensureLabelCache(qreal basePt, const QFont& baseFont, const QFont& focusFont) const;
    double currentPixelsPerMeter() const;
    QString pickStationAt(const QPoint& viewPos) const;
    QString pickSegmentAt(const QPoint& viewPos) const;

    QGraphicsScene* m_scene = nullptr;
    const ProfilerModel* m_model = nullptr;
    StationRelations m_relations;
    bool m_manager = false;
    bool m_hasGroups = false;
    QSet<QString> m_connected;
    QHash<QString, QStringList> m_members;
    bool m_hasFittedOnce = false;

    MapDisplayMode m_mode = MapDisplayMode::Speed;
    bool m_deleteMode = false;
    QString m_activeRulerId;

    bool m_showGrid = true;
    bool m_showStations = true;
    bool m_showStationLabels = true;

    bool m_isPanning = false;
    QPoint m_lastPanPos;
    QPoint m_pressPos;
    bool m_didDrag = false;

    QPoint m_lastCursorViewPos;
    QPointF m_lastWorldPos;
    bool m_cursorInsideMap = false;

    QString m_selectedStationId;
    QString m_hoveredStationId;
    QString m_selectedSegmentId;
    QString m_hoveredSegmentId;
    QSet<QString> m_highlightedSegments;
    QSet<QString> m_highlightedStations;      // Solid blue stop stations
    QSet<QString> m_highlightedPassStations;  // Hollow violet-ring pass-through stations
    QHash<QString, QColor> m_stationStatusColors;  // Optional per-station status override colors

    // Compact draggable & collapsible HUD / Legend overlays
    bool m_hudCollapsed = false;
    bool m_legendCollapsed = false;
    QPoint m_hudOffset;
    QPoint m_legendOffset;
    QRectF m_hudRect;
    QRectF m_hudToggleRect;
    QRectF m_legendRect;
    QRectF m_legendToggleRect;
    int m_draggingOverlay = 0;  // 0=none, 1=HUD, 2=Legend
    QPoint m_overlayDragStart;

    QVector<QGraphicsItem*> m_stationItems;
    QHash<QString, QGraphicsItem*> m_stationItemsById;
    QHash<QString, QGraphicsItem*> m_segmentItemsById;
    QVector<CachedSegmentHit> m_segmentHits;
    QVector<CachedStationEntry> m_visibleStations;
    QVector<CachedStationEntry> m_labelStations;
    mutable qreal m_cachedLabelFontPt = -1.0;
    mutable qreal m_cachedBaseHeight = 0.0;
    mutable qreal m_cachedBaseAscent = 0.0;
    mutable qreal m_cachedFocusHeight = 0.0;
    mutable qreal m_cachedFocusAscent = 0.0;
    mutable QHash<QString, qreal> m_baseLabelWidths;
    mutable QHash<QString, qreal> m_focusLabelWidths;
    QElapsedTimer m_hudUpdateTimer;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_MAP_CANVAS_H
