#ifndef TPF_TIMETABLE_TOOLKIT_TIMETABLE_TAB_H
#define TPF_TIMETABLE_TOOLKIT_TIMETABLE_TAB_H

#include "data/platform_scheduler.h"
#include "data/project_model.h"
#include "data/station_layout.h"
#include "data/timetable_importer.h"
#include "project/project_config.h"
#include "ui/station_layout_views.h"

#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QPainterPath>
#include <QPixmap>
#include <QPoint>
#include <QRectF>
#include <QSet>
#include <QSize>
#include <QString>
#include <QVector>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QHideEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QMouseEvent;
class QPaintEvent;
class QPushButton;
class QResizeEvent;
class QStackedWidget;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

namespace tpft {

class MapCanvas;

// 60-minute cyclic timeline bar placed beneath the yard canvas:
// - Displays merged blocks for overlapping/chained events
// - Clicking any block plays that block from start to end
// - Dragging scrubs the simulation clock continuously
class EventTimelineBar : public QWidget {
    Q_OBJECT

public:
    explicit EventTimelineBar(QWidget* parent = nullptr);

    void setTimelineData(const QVector<TimelineStepEvent>& events,
                         const QVector<EventCluster>& clusters,
                         const QHash<QString, QColor>& trainColors);
    void setActiveSlice(const PlaybackSlice& slice);
    void setCurrentSimTime(double simTimeSec);

signals:
    void clusterClicked(int clusterIndex);
    void timeScrubbed(double cyclicSec);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void ensureBgCache();
    QRectF trackRect() const;
    double xToSec(double x) const;
    double secToX(double sec) const;
    int hitTestCluster(const QPointF& pos) const;
    QString buildClusterTooltip(int clusterIdx) const;

    QVector<TimelineStepEvent> m_events;
    QVector<EventCluster> m_clusters;
    QHash<QString, QColor> m_trainColors;
    PlaybackSlice m_activeSlice;
    double m_simTimeSec = 0.0;

    int m_hoverClusterIdx = -1;
    bool m_mouseDown = false;
    bool m_isScrubbing = false;
    int m_pressedClusterIdx = -1;
    QPointF m_pressPos;

    QPixmap m_bgCache;
    QSize m_bgCacheSize;
    qreal m_bgCacheDpr = 0.0;
    bool m_bgCacheDirty = true;
};

// Continuous-time animated Nanjing Station playback canvas:
// - Uses HiDPI offscreen QPixmap caching for static yard geometry + zero-allocation direct QPainter dynamic frames
// - Smoothly animates any number of intertwined/overlapping trains along exact Hermite switch curves
class NanjingPlaybackCanvas : public YardGraphicsView {
    Q_OBJECT

public:
    explicit NanjingPlaybackCanvas(QWidget* parent = nullptr);

    void setStationLayout(const StationLayout& layout);
    void focusTracks();
    void highlightTrack(int id);
    void enableTrackPicking() { m_pickTracks = true; }
    Q_SIGNAL void trackPicked(int id);
    void showSkeletons(const QVector<MainlineView>& views) { m_overlays = views; viewport()->update(); }
    void setTimetableData(const QVector<TimetableTrainVisit>& visits,
                          const QVector<TimelineStepEvent>& events,
                          const QHash<QString, QColor>& trainColors);
    void setPlaybackSlice(const PlaybackSlice& slice, double initialSimTimeSec);
    void setSimTime(double simTimeSec);
    void setVisualScale(double yStretch, double stationCompress);
    void setLeftHandRunning(bool leftHand);
    void setTrajectoryExitHints(const QHash<QString, TrajectoryExitHint>& hints);

    ThroatRouteResult routeInfo(int trackIdx,
                                const QString& corridor,
                                bool isArrival,
                                int routeRank = 0,
                                const QString& physicalSegmentId = QString());

protected:
    void drawBackground(QPainter* painter, const QRectF& rect) override;
    void drawForeground(QPainter* painter, const QRectF& rect) override;

private:
    struct StaticBadge {
        QPointF worldPos;
        QPointF pxOffset;
        QString text;
        QColor bg;
        QColor border;
        QColor fg;
        double fontPt = 8.0;
    };
    struct CachedDisplayRoute {
        QVector<QPointF> pts;
        QVector<double> cumLen;
        QPainterPath fullPath;
        double totalLen = 0.0;
    };

    void rebuildBaseYardScene();
    const CachedDisplayRoute& cachedDisplayRoute(int trackIdx,
                                                 const QString& corridor,
                                                 bool isArrival,
                                                 int routeRank,
                                                 const QString& physicalSegmentId = QString());
    QPointF mapAlignedToDisplay(const QPointF& uvPt) const;

    bool m_pickTracks = false;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    QVector<MainlineView> m_overlays;
    StationLayout m_layout;
    bool m_hasLayout = false;
    bool m_leftHandRunning = true;
    double m_yStretch = 2.6;
    double m_stationCompress = 0.42;
    double m_stUMin = -273.0;
    double m_stUMax = 273.0;

    QVector<StationTrackInfo> m_tracks;
    QHash<int, double> m_trackDisplayY;
    QHash<int, QPair<double, double>> m_trackParkSpanX;  // trackIdx -> (parkWestX, parkEastX)

    // Precomputed static yard layers (batched for single-pass GPU rendering)
    QPainterPath m_otherTracksPath;
    QPainterPath m_mainTracksPath;
    QPainterPath m_leaderLinesPath;
    QVector<StaticBadge> m_staticBadges;

    QVector<TimetableTrainVisit> m_visits;
    QVector<TimelineStepEvent> m_events;
    QHash<QString, QColor> m_trainColors;
    PlaybackSlice m_activeSlice;
    double m_simTimeSec = 0.0;

    QHash<QString, ThroatRouteResult> m_routeCache;
    QHash<QString, CachedDisplayRoute> m_dispRouteCache;
    QHash<QString, TrajectoryExitHint> m_trajectoryHints;
};

enum class StationScheduleStatus {
    Untouched = 0,
    SolvedClean = 1,
    SolvedWarning = 2,
    ConflictOrMissing = 3,
};

struct StationScheduleCache {
    QString stationId;
    QString stationName;
    StationScheduleStatus status = StationScheduleStatus::Untouched;
    bool hasLayout = false;
    StationLayout layout;
    QVector<StationTrackInfo> tracks;
    QVector<TimetableTrainVisit> visits;
    QVector<TimelineStepEvent> events;
    QVector<EventCluster> clusters;
    QHash<QString, QColor> trainColors;
    PlatformSolveStats stats;
    QString errorMessage;
};

class TimetableTab : public QWidget {
    Q_OBJECT

public:
    explicit TimetableTab(const ProjectConfig& config,
                          const QJsonObject* preloadedRoot = nullptr,
                          QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private slots:
    // Level 1 (Overview map) slots
    void onRefreshLinesClicked();
    void onSolveAllStationsClicked();
    void onCheckWaypointsClicked();
    void onOverviewStationClicked(const QString& stationId);
    void onBackToOverviewClicked();

    // Level 2 (Single-station playback detail) slots
    void onSelectXlsxClicked();
    void onResolveClicked();
    void onStationRulesClicked();
    void onClearStationLocksClicked();
    void onPrevClusterClicked();
    void onNextClusterClicked();
    void onReplaySliceClicked();
    void onPlayPauseClicked();
    void onAutoPlayToggled(bool checked);
    void onTimelineClusterClicked(int clusterIndex);
    void onTimelineTimeScrubbed(double cyclicSec);
    void onTrainTreeItemClicked(QTreeWidgetItem* item, int column);
    void onTrainTreeItemDoubleClicked(QTreeWidgetItem* item, int column);
    void onTrainTreeContextMenu(const QPoint& pos);
    void onVisualScaleChanged();
    void onAnimTick();

private:
    void reloadProjectDataFromFile();
    void loadProjectDataFromJson(const QJsonObject& root);
    void rebuildOverviewMapModel();
    void updateOverviewMapColors();
    void refreshConfiguredLines(bool silentIfMissing);
    void openStationDetail(const QString& stationId);
    void syncParamsFromOverviewToDetail();
    void syncParamsFromDetailToOverview();
    QString findStationIdByName(const QString& stName) const;

    void loadXlsxAndSolve(const QString& path, bool silentIfMissing);
    void rebuildTrainTree();
    void startClusterPlayback(int clusterIdx, bool startAnim);
    void startFocusedEventPlayback(int eventIdx, bool startAnim);
    void activateSlice(const PlaybackSlice& slice, bool startAnim);
    void updateHud();
    void updateDetailCard();
    void setSummaryStatus(const QString& text, bool isError = false,
                          const QString& fullDetails = QString());
    void showErrorDetailsDialog();
    void stopAutoPlay();
    void updatePlayPauseBtnUi();
    void writePlatformsToTimetables();
    QString m_solvedFingerprint;
    QString computeGlobalScheduleFingerprint(const QVector<LoadedScheduleLine>* fresh = nullptr) const;
    void persistGlobalScheduleCache();
    bool tryRestoreGlobalScheduleCache(const QJsonObject* preloadedRoot = nullptr);
    void ensureStationCachePlaybackData(StationScheduleCache& cache);
    void syncTreeSelection(int focusedEventIdx);
    int findClusterForEvent(int eventIdx) const;
    int currentThroatMarginSec() const;
    bool isLeftHandRunning() const;
    void persistSchedulerPrefs();
    void persistStationRules();
    void refreshStationRulesUiState();
    void showVisitTrackMenu(int visitIdx, const QPoint& globalPos);
    void applyManualTrackChange(int visitIdx, int newTrackId, bool lockTrack);
    void toggleVisitTrackLock(int visitIdx, bool locked);
    void refreshDetailAfterScheduleUpdate(int focusVisitIdx = -1);

    ProjectConfig m_config;
    TimetableImportConfig m_importCfg;
    QString m_xlsxPath;
    QString m_lastProjectFileStamp;
    QString m_lastHudText;
    bool m_hasLoadedInitialLines = false;
    bool m_resumeAnimOnShow = false;
    bool m_syncingParams = false;
    QElapsedTimer m_tickClock;

    // Project-wide map + layouts + multi-line schedule cache (Level 1)
    ProfilerModel m_projectModel;
    ProfilerModel m_overviewDisplayModel;
    StationLayoutLibrary m_layoutLib;
    QVector<LoadedScheduleLine> m_loadedLines;
    QHash<QString, StationScheduleCache> m_stationResults;  // keyed by stationId
    QMap<QString, StationScheduleRules> m_stationRules;     // keyed by stationId (persisted in .tpft)
    QJsonObject m_cachedScheduleJson;                       // cached solve snapshot loaded from .tpft

    // Currently active station in Level 2 detail view
    QString m_activeStationId;
    QString m_activeStationName;
    StationLayout m_activeLayout;
    QVector<StationTrackInfo> m_activeTracks;
    bool m_hasActiveLayout = false;
    QVector<TimetableTrainVisit> m_visits;
    QVector<TimelineStepEvent> m_events;
    QVector<EventCluster> m_clusters;
    QHash<QString, QColor> m_trainColors;
    PlatformSolveStats m_lastSolveStats;

    PlaybackSlice m_activeSlice;
    double m_simTimeSec = 0.0;
    bool m_autoPlayActive = false;
    double m_holdElapsedMs = 0.0;

    // Two-level container
    QStackedWidget* m_stack = nullptr;

    // Level 1 widgets
    MapCanvas* m_overviewMap = nullptr;
    QLabel* m_lineSourceLabel = nullptr;
    QLabel* m_lineCountLabel = nullptr;
    QListWidget* m_lineList = nullptr;
    QComboBox* m_ovThroatOccCombo = nullptr;
    QComboBox* m_ovPassDepOccCombo = nullptr;
    QComboBox* m_ovHeadwayCombo = nullptr;
    QCheckBox* m_ovThroatMarginCheck = nullptr;
    QComboBox* m_ovThroatMarginCombo = nullptr;
    QComboBox* m_ovRunningSideCombo = nullptr;
    QLineEdit* m_waypointPrefixEdit = nullptr;
    QPushButton* m_checkWaypointsBtn = nullptr;
    QPushButton* m_solveAllBtn = nullptr;
    QLabel* m_ovSummaryLabel = nullptr;

    // Level 2 widgets
    QLabel* m_detailStationLabel = nullptr;
    NanjingPlaybackCanvas* m_canvas = nullptr;
    EventTimelineBar* m_timelineBar = nullptr;
    QLabel* m_hudLabel = nullptr;
    QComboBox* m_throatOccCombo = nullptr;
    QComboBox* m_passDepOccCombo = nullptr;
    QComboBox* m_headwayCombo = nullptr;
    QCheckBox* m_throatMarginCheck = nullptr;
    QComboBox* m_throatMarginCombo = nullptr;
    QComboBox* m_runningSideCombo = nullptr;
    QDoubleSpinBox* m_yStretchSpin = nullptr;
    QDoubleSpinBox* m_compressSpin = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QPushButton* m_errorDetailBtn = nullptr;
    QString m_lastErrorDetails;
    void editThroughSettings();
    QPushButton* m_skeletonBtn = nullptr;
    QPushButton* m_stationRulesBtn = nullptr;
    QPushButton* m_clearLocksBtn = nullptr;
    QPushButton* m_playBtn = nullptr;
    QPushButton* m_autoPlayBtn = nullptr;
    QComboBox* m_speedCombo = nullptr;
    QLabel* m_detailLabel = nullptr;
    QTreeWidget* m_trainTree = nullptr;
    QHash<int, QTreeWidgetItem*> m_eventToTreeItem;
    QTimer* m_animTimer = nullptr;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_TIMETABLE_TAB_H
