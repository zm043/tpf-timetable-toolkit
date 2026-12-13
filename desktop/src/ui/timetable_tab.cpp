#include "ui/timetable_tab.h"
#include "core/i18n.h"

#include <QApplication>
#include <QSignalBlocker>
#include <functional>
#include <QTabWidget>
#include <QTabBar>
#include <QRadioButton>
#include <QButtonGroup>
#include <QScrollArea>
#include <QClipboard>
#include <QDialog>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QSizePolicy>
#include <QVBoxLayout>

#include "ui/map_canvas.h"
#include "ui/theme.h"

#include <QKeySequence>
#include <QShortcut>
#include <QTime>
#include <QVector>

#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QFormLayout>
#include <QFrame>
#include <QGraphicsScene>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPolygonF>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QSaveFile>
#include <QShowEvent>
#include <QSizePolicy>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolTip>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace tpft {

namespace {

double normalizeMod3600(double sec) {
    double r = std::fmod(sec, 3600.0);
    if (r < 0.0) r += 3600.0;
    return r;
}

bool tryUnwrapIntoRange(double cyclicSec, double startSec, double endSec, double* outUnwrapped) {
    const double tMod = normalizeMod3600(cyclicSec);
    if (tMod >= startSec - 1e-6 && tMod <= endSec + 1e-6) {
        if (outUnwrapped) *outUnwrapped = std::clamp(tMod, startSec, endSec);
        return true;
    }
    const double tShift = tMod + 3600.0;
    if (tShift >= startSec - 1e-6 && tShift <= endSec + 1e-6) {
        if (outUnwrapped) *outUnwrapped = std::clamp(tShift, startSec, endSec);
        return true;
    }
    return false;
}

QColor tintTowardWhite(const QColor& c, double whiteFrac, int alpha = 255) {
    const double f = std::clamp(whiteFrac, 0.0, 1.0);
    const int r = static_cast<int>(std::lround(c.red() * (1.0 - f) + 255.0 * f));
    const int g = static_cast<int>(std::lround(c.green() * (1.0 - f) + 255.0 * f));
    const int b = static_cast<int>(std::lround(c.blue() * (1.0 - f) + 255.0 * f));
    return QColor(r, g, b, alpha);
}

QString htmlColorDot(const QColor& c) {
    return QStringLiteral("<span style=\"color:%1; font-weight:bold;\">●</span>").arg(c.name());
}

QString formatVisitSpan(const TimetableTrainVisit& v) {
    return QStringLiteral("%1-%2").arg(formatCyclicSec(v.arrSec), formatCyclicSec(v.depSec));
}

QIcon makeColorSwatchIcon(const QColor& c, int sizePx = 12, bool hollow = false) {
    QPixmap pm(sizePx, sizePx);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (hollow) {
        p.setBrush(tintTowardWhite(c, 0.72));
        p.setPen(QPen(c, 1.8));
    } else {
        p.setBrush(c);
        p.setPen(QPen(c.darker(125), 1.0));
    }
    p.drawEllipse(QRectF(1.5, 1.5, sizePx - 3.0, sizePx - 3.0));
    return QIcon(pm);
}

void drawScreenBadge(QPainter* p,
                     const QPointF& screenPos,
                     const QString& text,
                     const QColor& bg,
                     const QColor& border,
                     const QColor& fg,
                     double fontPt = 8.0,
                     double borderWidth = 1.2) {
    QFont f = p->font();
    f.setPointSizeF(fontPt);
    f.setBold(true);
    p->setFont(f);
    const QFontMetricsF fm(f);
    const double tw = fm.horizontalAdvance(text);
    const double th = fm.height();
    const double padX = 5.0;
    const double padY = 2.0;
    const QRectF box(screenPos.x() - tw * 0.5 - padX,
                     screenPos.y() - th * 0.5 - padY,
                     tw + padX * 2.0,
                     th + padY * 2.0);
    p->setPen(QPen(border, borderWidth));
    p->setBrush(bg);
    p->drawRect(box);
    p->setPen(fg);
    p->drawText(box, Qt::AlignCenter, text);
}

struct MovingTrainGeometry {
    QPainterPath bodyPath;
    QPointF headPos;
    QPointF prevHeadPos;
    QPointF labelPos;
    bool hasBody = false;
    bool showHeadArrow = false;
};

// Extract the moving train body along a pre-cached display-space polyline + arc-length table
MovingTrainGeometry extractMovingTrainGeometry(const QVector<QPointF>& pts,
                                               const QVector<double>& cum,
                                               double totalLen,
                                               bool isArrival,
                                               double progress01,
                                               double trainLenDisp,
                                               bool isPassThrough = false,
                                               double passSplitS = -1.0) {
    MovingTrainGeometry g;
    if (pts.size() < 2 || cum.size() != pts.size() || totalLen < 1.0) return g;

    auto sampleAt = [&](double s) -> QPointF {
        s = std::clamp(s, 0.0, totalLen);
        auto it = std::lower_bound(cum.begin(), cum.end(), s);
        const int idx = static_cast<int>(it - cum.begin());
        if (idx <= 0) return pts.front();
        if (idx >= pts.size()) return pts.back();
        const double segL = cum[idx] - cum[idx - 1];
        const double t = (segL > 1e-5) ? ((s - cum[idx - 1]) / segL) : 0.0;
        return pts[idx - 1] + (pts[idx] - pts[idx - 1]) * t;
    };

    const double p = std::clamp(progress01, 0.0, 1.0);
    const double len = std::clamp(trainLenDisp, 20.0, totalLen * 0.85);

    double tailS = 0.0;
    double headS = 0.0;
    if (isPassThrough && passSplitS > 0.0) {
        // Continuous non-stop pass-through:
        // p in [0, 0.5] -> arrival throat into platform (head reaches passSplitS)
        // p in (0.5, 1] -> platform through departure throat (tail clears totalLen)
        const double splitS = std::clamp(passSplitS, 1.0, totalLen);
        if (p <= 0.5) {
            const double u = p * 2.0;
            headS = u * splitS;
            tailS = std::max(0.0, headS - len);
            g.showHeadArrow = (headS > 2.5);
        } else {
            const double u = (p - 0.5) * 2.0;
            const double tailStart = std::max(0.0, splitS - len);
            tailS = tailStart + u * (totalLen - tailStart);
            headS = std::min(totalLen, tailS + len);
            g.showHeadArrow = (headS < totalLen - 1.0);
        }
    } else if (isArrival) {
        headS = p * totalLen;
        tailS = std::max(0.0, headS - len);
        g.showHeadArrow = (headS > 2.5);
    } else {
        tailS = p * totalLen;
        headS = std::min(totalLen, tailS + len);
        g.showHeadArrow = (headS < totalLen - 1.0);
    }

    if (headS - tailS < 0.8) {
        if (isArrival && p < 0.05) {
            g.headPos = sampleAt(0.0);
            g.prevHeadPos = g.headPos;
            g.labelPos = g.headPos;
        }
        return g;
    }

    g.hasBody = true;
    g.headPos = sampleAt(headS);
    g.prevHeadPos = sampleAt(std::max(0.0, headS - 4.0));
    g.labelPos = g.showHeadArrow ? g.headPos : sampleAt(0.5 * (tailS + headS));

    constexpr int kSamples = 18;
    g.bodyPath.moveTo(sampleAt(tailS));
    for (int k = 1; k <= kSamples; ++k) {
        const double s = tailS + (headS - tailS) * (static_cast<double>(k) / kSamples);
        g.bodyPath.lineTo(sampleAt(s));
    }
    return g;
}

}  // namespace

// ================= EventTimelineBar =================

EventTimelineBar::EventTimelineBar(QWidget* parent) : QWidget(parent) {
    setFixedHeight(78);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
}

void EventTimelineBar::setTimelineData(const QVector<TimelineStepEvent>& events,
                                       const QVector<EventCluster>& clusters,
                                       const QHash<QString, QColor>& trainColors) {
    m_events = events;
    m_clusters = clusters;
    m_trainColors = trainColors;
    m_hoverClusterIdx = -1;
    m_bgCacheDirty = true;
    update();
}

void EventTimelineBar::setActiveSlice(const PlaybackSlice& slice) {
    m_activeSlice = slice;
    m_bgCacheDirty = true;
    update();
}

void EventTimelineBar::setCurrentSimTime(double simTimeSec) {
    m_simTimeSec = simTimeSec;
    update();
}

void EventTimelineBar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    m_bgCacheDirty = true;
}

QRectF EventTimelineBar::trackRect() const {
    const double padL = 16.0;
    const double padR = 16.0;
    return QRectF(padL, 26.0, std::max(40.0, width() - padL - padR), 30.0);
}

double EventTimelineBar::secToX(double sec) const {
    const QRectF tr = trackRect();
    const double clamped = std::clamp(sec, 0.0, 3600.0);
    return tr.left() + (clamped / 3600.0) * tr.width();
}

double EventTimelineBar::xToSec(double x) const {
    const QRectF tr = trackRect();
    if (tr.width() <= 1.0) return 0.0;
    const double frac = std::clamp((x - tr.left()) / tr.width(), 0.0, 1.0);
    return frac * 3600.0;
}

int EventTimelineBar::hitTestCluster(const QPointF& pos) const {
    const QRectF tr = trackRect();
    if (pos.y() < tr.top() - 8.0 || pos.y() > tr.bottom() + 8.0) return -1;
    if (pos.x() < tr.left() - 6.0 || pos.x() > tr.right() + 6.0) return -1;

    constexpr double kTolPx = 3.5;
    int bestCluster = -1;
    double bestDistPx = 1e9;

    for (int ci = 0; ci < m_clusters.size(); ++ci) {
        const auto& cl = m_clusters[ci];
        auto checkSeg = [&](double s0, double s1) {
            const double x0 = secToX(s0);
            const double x1 = secToX(s1);
            if (pos.x() >= x0 - kTolPx && pos.x() <= x1 + kTolPx) {
                const double cx = 0.5 * (x0 + x1);
                const double dist = std::abs(pos.x() - cx);
                if (dist < bestDistPx) {
                    bestDistPx = dist;
                    bestCluster = ci;
                }
            }
        };
        if (cl.endSec <= 3600.0) {
            checkSeg(cl.startSec, cl.endSec);
        } else {
            checkSeg(cl.startSec, 3600.0);
            checkSeg(0.0, cl.endSec - 3600.0);
        }
    }
    return bestCluster;
}

namespace {

struct TimelineVisualLane {
    int primaryItemIndex = -1;
    int departureItemIndex = -1;
    bool hasConflict = false;

    bool isPassThrough() const {
        return departureItemIndex >= 0;
    }
};

// Share pairing and ordering between the cached timeline and its tooltip.
// Keep the original cluster items intact for playback and hit testing.
template <typename Items, typename Events>
QVector<TimelineVisualLane> buildTimelineVisualLanes(const Items& items, const Events& events) {
    const int count = static_cast<int>(items.size());
    QVector<TimelineVisualLane> lanes;
    lanes.reserve(count);
    QVector<bool> consumed(count, false);

    for (int i = 0; i < count; ++i) {
        if (consumed.at(i)) continue;

        const auto& item = items.at(i);
        if (item.eventIndex < 0 || item.eventIndex >= events.size()) continue;
        const auto& ev = events.at(item.eventIndex);

        TimelineVisualLane lane;
        lane.primaryItemIndex = i;
        lane.hasConflict = ev.hasCrossingConflict || ev.hasTimetableExitConflict;
        consumed[i] = true;

        // Match either ordering, including non-adjacent arrival/departure items.
        for (int j = i + 1; j < count; ++j) {
            if (consumed.at(j)) continue;

            const auto& otherItem = items.at(j);
            if (otherItem.eventIndex < 0 || otherItem.eventIndex >= events.size()) continue;
            const auto& other = events.at(otherItem.eventIndex);
            if (ev.isArrival == other.isArrival ||
                ev.visitIndex != other.visitIndex ||
                ev.timeSec != other.timeSec) {
                continue;
            }

            lane.primaryItemIndex = ev.isArrival ? i : j;
            lane.departureItemIndex = ev.isArrival ? j : i;
            lane.hasConflict = lane.hasConflict ||
                               other.hasCrossingConflict ||
                               other.hasTimetableExitConflict;
            consumed[j] = true;
            break;
        }

        lanes.push_back(lane);
    }

    return lanes;
}

}  // namespace

QString EventTimelineBar::buildClusterTooltip(int clusterIdx) const {
    if (clusterIdx < 0 || clusterIdx >= m_clusters.size()) return {};
    const auto& cl = m_clusters[clusterIdx];
    const auto lanes = buildTimelineVisualLanes(cl.items, m_events);
    QStringList lines;
    lines.push_back(tpft::i18n::tr("事件块 #%1  (%2 ~ %3 · 共 %4 个事件%5)",
                                   "Event Block #%1  (%2 ~ %3 · Events: %4%5)")
                        .arg(clusterIdx + 1)
                        .arg(formatCyclicDoubleSec(cl.startSec), formatCyclicDoubleSec(cl.endSec))
                        .arg(lanes.size())
                        .arg(cl.hasCrossingConflict
                                 ? tpft::i18n::tr(" · ⚠含交叉", " · ⚠ Crossing Conflict")
                                 : QString()));
    for (const auto& lane : lanes) {
        const auto& item = cl.items.at(lane.primaryItemIndex);
        const auto& ev = m_events.at(item.eventIndex);
        if (lane.isPassThrough()) {
            const QString stamp = QTime(0, 0, 0)
                                      .addSecs(static_cast<int>(ev.timeSec))
                                      .toString(QStringLiteral("HH:mm:ss"));
            lines.push_back(tpft::i18n::tr("  ⇄ 通过 %1  %2 (进→出)",
                                           "  ⇄ Pass-through %1  %2 (Arrival → Departure)")
                                .arg(stamp, ev.trainName));
            continue;
        }
        lines.push_back(tpft::i18n::tr("  %1  %2 %3 (%4道 · %5)",
                                       "  %1  %2 %3 (Track %4 · %5)")
                            .arg(formatCyclicSec(ev.timeSec),
                                 ev.isArrival ? tpft::i18n::tr("◀ 进站", "◀ Arrival")
                                              : tpft::i18n::tr("出站 ▶", "Departure ▶"),
                                 ev.trainName)
                            .arg(trackDisplayNumber(ev.trackIdx))
                            .arg(ev.corridor));
    }
    lines.push_back(tpft::i18n::tr("单击从头播放该事件块；按住拖动可自由定位时间",
                                   "Click to play this event block from the beginning. Drag to seek."));
    return lines.join(QLatin1Char('\n'));
}

void EventTimelineBar::ensureBgCache() {
    const QSize sz = size();
    const qreal dpr = devicePixelRatioF();
    if (!m_bgCacheDirty && m_bgCacheSize == sz && std::abs(m_bgCacheDpr - dpr) < 1e-3 && !m_bgCache.isNull()) {
        return;
    }
    m_bgCacheSize = sz;
    m_bgCacheDpr = dpr;
    m_bgCacheDirty = false;

    const int pw = std::max(1, static_cast<int>(std::ceil(sz.width() * dpr)));
    const int ph = std::max(1, static_cast<int>(std::ceil(sz.height() * dpr)));
    m_bgCache = QPixmap(pw, ph);
    m_bgCache.setDevicePixelRatio(dpr);
    m_bgCache.fill(Qt::transparent);

    QPainter p(&m_bgCache);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Card background
    p.setPen(QPen(QColor(QStringLiteral("#cbd5e1")), 1.0));
    p.setBrush(QColor(QStringLiteral("#ffffff")));
    p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 6, 6);

    const QRectF tr = trackRect();

    // 1. Time scale ruler (00:00..60:00, major ticks every 5 min, minor every 1 min)
    QFont scaleFont = font();
    scaleFont.setPointSizeF(8.0);
    p.setFont(scaleFont);
    for (int min = 0; min <= 60; ++min) {
        const double x = secToX(min * 60.0);
        const bool isMajor = (min % 5 == 0);
        p.setPen(QPen(isMajor ? QColor(QStringLiteral("#94a3b8")) : QColor(QStringLiteral("#cbd5e1")),
                      isMajor ? 1.1 : 0.8));
        p.drawLine(QPointF(x, isMajor ? 18.0 : 21.5), QPointF(x, tr.top()));
        if (isMajor) {
            const QString lbl = QStringLiteral("%1:00").arg(min, 2, 10, QLatin1Char('0'));
            const QRectF textRect(x - 18.0, 4.0, 36.0, 14.0);
            p.setPen(QColor(QStringLiteral("#475569")));
            p.drawText(textRect, Qt::AlignCenter, lbl);
        }
    }

    // 2. Base recessed timeline track
    p.setPen(QPen(QColor(QStringLiteral("#cbd5e1")), 1.0));
    p.setBrush(QColor(QStringLiteral("#f1f5f9")));
    p.drawRoundedRect(tr, 5.0, 5.0);

    // 3. Draw each merged event cluster block
    auto drawWrappedRange = [&](double s0, double s1, auto&& fn) {
        if (s1 <= s0) return;
        if (s1 <= 3600.0) {
            fn(std::max(0.0, s0), s1);
        } else if (s0 >= 3600.0) {
            fn(s0 - 3600.0, std::min(3600.0, s1 - 3600.0));
        } else {
            fn(std::max(0.0, s0), 3600.0);
            fn(0.0, std::min(3600.0, s1 - 3600.0));
        }
    };
    auto drawSpanRect = [&](double s0, double s1, auto&& fn) {
        drawWrappedRange(s0, s1, [&](double a, double b) {
            const double x0 = secToX(a);
            const double x1 = secToX(b);
            fn(QRectF(x0, tr.top(), std::max(3.0, x1 - x0), tr.height()));
        });
    };

    for (int ci = 0; ci < m_clusters.size(); ++ci) {
        const auto& cl = m_clusters[ci];
        const bool isHover = (ci == m_hoverClusterIdx);
        const bool isActiveCluster = (ci == m_activeSlice.clusterIndex && !m_activeSlice.items.isEmpty());

        const auto lanes = buildTimelineVisualLanes(cl.items, m_events);
        const int laneCount = static_cast<int>(lanes.size());

        QColor fillCol(theme::kSurface);
        QColor borderCol(theme::kBorder);
        qreal borderWidth = 1.1;

        if (cl.hasCrossingConflict) {
            fillCol = QColor(QStringLiteral("#fee2e2"));
            borderCol = QColor(theme::data::kConflict);
            if (isActiveCluster || isHover) borderWidth = 1.8;
        } else if (isActiveCluster || isHover) {
            borderCol = QColor(isActiveCluster ? theme::kTextPrimary : theme::kAccent);
            borderWidth = 1.8;
        }

        // All non-conflict blocks (single-event or multi-event) retain a clean white surface.
        drawSpanRect(cl.startSec, cl.endSec, [&](const QRectF& r) {
            p.setPen(QPen(borderCol, borderWidth));
            p.setBrush(fillCol);
            p.drawRoundedRect(r.adjusted(0.0, 2.0, 0.0, -2.0), 4.0, 4.0);
        });

        const double innerTop = tr.top() + 5.0;
        const double innerH = std::max(6.0, tr.height() - 10.0);
        const double laneH = std::min(6.0, innerH / std::max(1, laneCount));
        const double totalUsedH = laneH * laneCount;
        const double yStart = innerTop + (innerH - totalUsedH) * 0.5;

        for (int k = 0; k < laneCount; ++k) {
            const auto& lane = lanes.at(k);
            const auto& item = cl.items.at(lane.primaryItemIndex);
            const auto& ev = m_events.at(item.eventIndex);
            const double y0 = yStart + k * laneH;
            const double barH = std::max(2.6, laneH - 1.0);
            const QColor mainCol = lane.hasConflict
                                       ? QColor(theme::data::kConflict)
                                       : (lane.isPassThrough()
                                              ? QColor(theme::data::kPass)
                                              : QColor(ev.isArrival ? theme::data::kArrival
                                                                    : theme::data::kDeparture));
            const QColor marginCol = lane.hasConflict
                                         ? QColor(QStringLiteral("#fca5a5"))
                                         : (ev.isArrival ? QColor(QStringLiteral("#93c5fd"))
                                                         : QColor(QStringLiteral("#fdba74")));

            auto drawSegment = [&](double segStart, double segEnd, const QColor& col) {
                if (segEnd <= segStart + 1e-6) return;
                drawWrappedRange(segStart, segEnd, [&](double a, double b) {
                    const double bx0 = secToX(a);
                    const double bx1 = secToX(b);
                    p.setPen(Qt::NoPen);
                    p.setBrush(col);
                    p.drawRoundedRect(QRectF(bx0, y0, std::max(2.0, bx1 - bx0), barH), 1.3, 1.3);
                });
            };
            if (lane.isPassThrough()) {
                // A pass-through has no visual break or margin at its nominal time.
                const auto& depItem = cl.items.at(lane.departureItemIndex);
                double depEnd = depItem.endSec;
                if (depEnd < item.startSec) depEnd += 3600.0;
                drawSegment(item.startSec, depEnd, mainCol);
            } else if (ev.isArrival) {
                drawSegment(item.startSec, item.nominalSec, mainCol);
                drawSegment(item.nominalSec, item.endSec, marginCol);
            } else {
                drawSegment(item.startSec, item.nominalSec, marginCol);
                drawSegment(item.nominalSec, item.endSec, mainCol);
            }
        }
    }

    // 4. Highlight active focused sub-slice range when user clicked a single train event on the right
    if (m_activeSlice.isFocusedEvent && !m_activeSlice.items.isEmpty()) {
        drawSpanRect(m_activeSlice.startSec, m_activeSlice.endSec, [&](const QRectF& r) {
            p.setPen(QPen(QColor(QStringLiteral("#0284c7")), 2.2));
            p.setBrush(QColor(14, 165, 233, 32));
            p.drawRoundedRect(r.adjusted(-0.5, 0.5, 0.5, -0.5), 4.5, 4.5);
        });
    }
}

void EventTimelineBar::paintEvent(QPaintEvent* /*event*/) {
    ensureBgCache();
    QPainter p(this);
    p.drawPixmap(0, 0, m_bgCache);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF tr = trackRect();

    // 5. Playhead vertical cursor + MM:SS pill underneath (only dynamic layer painted at 30 FPS)
    const double tMod = normalizeMod3600(m_simTimeSec);
    const double px = secToX(tMod);
    p.setPen(QPen(QColor(QStringLiteral("#0f172a")), 2.0));
    p.drawLine(QPointF(px, tr.top() - 3.0), QPointF(px, tr.bottom() + 3.0));

    QPolygonF tri;
    tri << QPointF(px, tr.top() + 1.0) << QPointF(px - 4.5, tr.top() - 5.5) << QPointF(px + 4.5, tr.top() - 5.5);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(QStringLiteral("#0f172a")));
    p.drawPolygon(tri);

    const QString timeStr = formatCyclicDoubleSec(tMod);
    QFont pillFont = font();
    pillFont.setPointSizeF(8.2);
    pillFont.setBold(true);
    p.setFont(pillFont);
    const QFontMetricsF fm(pillFont);
    const double pillW = fm.horizontalAdvance(timeStr) + 12.0;
    const double pillH = 16.0;
    const double pillX = std::clamp(px - pillW * 0.5, 4.0, std::max(4.0, width() - pillW - 4.0));
    const QRectF pillRect(pillX, tr.bottom() + 4.0, pillW, pillH);
    p.setPen(QPen(QColor(QStringLiteral("#334155")), 1.0));
    p.setBrush(QColor(QStringLiteral("#0f172a")));
    p.drawRoundedRect(pillRect, 3.5, 3.5);
    p.setPen(Qt::white);
    p.drawText(pillRect, Qt::AlignCenter, timeStr);
}

void EventTimelineBar::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        m_mouseDown = true;
        m_isScrubbing = false;
        m_pressPos = event->position();
        m_pressedClusterIdx = hitTestCluster(m_pressPos);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void EventTimelineBar::mouseMoveEvent(QMouseEvent* event) {
    const QPointF pos = event->position();
    if (m_mouseDown) {
        if (!m_isScrubbing && std::hypot(pos.x() - m_pressPos.x(), pos.y() - m_pressPos.y()) >= 4.0) {
            m_isScrubbing = true;
        }
        if (m_isScrubbing) {
            emit timeScrubbed(xToSec(pos.x()));
        }
        event->accept();
        return;
    }

    const int hit = hitTestCluster(pos);
    if (hit != m_hoverClusterIdx) {
        m_hoverClusterIdx = hit;
        m_bgCacheDirty = true;
        update();
    }
    if (hit >= 0) {
        QToolTip::showText(event->globalPosition().toPoint(), buildClusterTooltip(hit), this);
    } else {
        const QString emptyTip = tpft::i18n::tr(
                                     "时刻 %1（咽喉空闲，点击或拖动可查看此刻在站列车）",
                                     "Time %1 (Station throat clear. Click or drag to view trains at the station.)")
                                     .arg(formatCyclicDoubleSec(xToSec(pos.x())));
        QToolTip::showText(event->globalPosition().toPoint(), emptyTip, this);
    }
    QWidget::mouseMoveEvent(event);
}

void EventTimelineBar::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_mouseDown) {
        const bool wasScrub = m_isScrubbing;
        const int pressedCl = m_pressedClusterIdx;
        m_mouseDown = false;
        m_isScrubbing = false;
        m_pressedClusterIdx = -1;

        if (!wasScrub) {
            if (pressedCl >= 0) {
                emit clusterClicked(pressedCl);
            } else {
                emit timeScrubbed(xToSec(event->position().x()));
            }
        }
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void EventTimelineBar::leaveEvent(QEvent* event) {
    if (m_hoverClusterIdx != -1) {
        m_hoverClusterIdx = -1;
        m_bgCacheDirty = true;
        update();
    }
    QWidget::leaveEvent(event);
}

// ================= NanjingPlaybackCanvas =================

NanjingPlaybackCanvas::NanjingPlaybackCanvas(QWidget* parent) : YardGraphicsView(parent) {
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
}

void NanjingPlaybackCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (m_pickTracks && event->button() == Qt::LeftButton) {
        const auto pos = mapToScene(event->pos());
        double best = 10.0;
        int track = 0;
        for (auto it=m_trackDisplayY.cbegin(); it!=m_trackDisplayY.cend(); ++it) {
            const auto span = m_trackParkSpanX.value(it.key());
            const auto distance = std::abs(pos.y() - it.value()) * std::abs(viewportTransform().m22());
            if (pos.x() >= span.first && pos.x() <= span.second && distance < best) {
                track = it.key();
                best = distance;
            }
        }
        if (track) { emit trackPicked(track); event->accept(); return; }
    }
    YardGraphicsView::mouseDoubleClickEvent(event);
}

void NanjingPlaybackCanvas::focusTracks() {
    QRectF area;
    for (auto it=m_trackDisplayY.cbegin(); it!=m_trackDisplayY.cend(); ++it) {
        const auto span = m_trackParkSpanX.value(it.key());
        area |= QRectF(span.first, it.value()-1, span.second-span.first, 2);
    }
    if (!area.isEmpty()) fitInView(area.adjusted(-160,-24,160,24), Qt::KeepAspectRatio);
}

void NanjingPlaybackCanvas::highlightTrack(int id) {
    const auto all = m_tracks + extractPassThroughMainlines(m_layout);
    for (const auto& track : all) if (track.trackIdx1Based == id) {
        MainlineView highlight;
        highlight.lines.append({QPointF(track.westU, track.vMean), QPointF(track.eastU, track.vMean)});
        highlight.fullTrack = true;
        showSkeletons({highlight});
        return;
    }
}

void NanjingPlaybackCanvas::setStationLayout(const StationLayout& layout) {
    m_layout = layout;
    m_hasLayout = !layout.nodes.isEmpty();
    m_tracks = extractStationTracks(layout);
    m_routeCache.clear();
    m_dispRouteCache.clear();
    rebuildBaseYardScene();
    viewport()->update();
    markNeedsFit();
}

void NanjingPlaybackCanvas::setTrajectoryExitHints(const QHash<QString, TrajectoryExitHint>& hints) {
    m_trajectoryHints = hints;
    m_routeCache.clear();
    m_dispRouteCache.clear();
    viewport()->update();
}

ThroatRouteResult NanjingPlaybackCanvas::routeInfo(int trackIdx,
                                                   const QString& corridor,
                                                   bool isArrival,
                                                   int routeRank,
                                                   const QString& physicalSegmentId) {
    const QString key =
        QStringLiteral("%1|%2|%3|%4|%5|%6")
            .arg(trackIdx)
            .arg(corridor)
            .arg(isArrival ? 1 : 0)
            .arg(routeRank)
            .arg(m_leftHandRunning ? 1 : 0)
            .arg(physicalSegmentId);
    const auto it = m_routeCache.constFind(key);
    if (it != m_routeCache.constEnd()) return it.value();
    const QHash<QString, TrajectoryExitHint>* hintsPtr = m_trajectoryHints.isEmpty() ? nullptr : &m_trajectoryHints;
    const ThroatRouteResult res =
        computeThroatRoute(m_layout, m_tracks, trackIdx, corridor, isArrival, routeRank,
                           m_leftHandRunning, hintsPtr, physicalSegmentId);
    m_routeCache.insert(key, res);
    return res;
}

const NanjingPlaybackCanvas::CachedDisplayRoute& NanjingPlaybackCanvas::cachedDisplayRoute(int trackIdx,
                                                                                           const QString& corridor,
                                                                                           bool isArrival,
                                                                                           int routeRank,
                                                                                           const QString& physicalSegmentId) {
    const QString key =
        QStringLiteral("%1|%2|%3|%4|%5")
            .arg(trackIdx)
            .arg(corridor)
            .arg(isArrival ? 1 : 0)
            .arg(routeRank)
            .arg(physicalSegmentId);
    const auto it = m_dispRouteCache.constFind(key);
    if (it != m_dispRouteCache.constEnd()) return it.value();

    const ThroatRouteResult route = routeInfo(trackIdx, corridor, isArrival, routeRank, physicalSegmentId);
    CachedDisplayRoute cdr;
    cdr.pts.reserve(route.orderedScenePath.size());
    for (const QPointF& p : route.orderedScenePath) {
        cdr.pts.push_back(mapAlignedToDisplay(p));
    }
    if (cdr.pts.size() >= 2) {
        cdr.cumLen.resize(cdr.pts.size());
        cdr.cumLen[0] = 0.0;
        cdr.fullPath.moveTo(cdr.pts[0]);
        for (int i = 1; i < cdr.pts.size(); ++i) {
            cdr.cumLen[i] = cdr.cumLen[i - 1] +
                            std::hypot(cdr.pts[i].x() - cdr.pts[i - 1].x(),
                                       cdr.pts[i].y() - cdr.pts[i - 1].y());
            cdr.fullPath.lineTo(cdr.pts[i]);
        }
        cdr.totalLen = cdr.cumLen.back();
    }
    return *m_dispRouteCache.insert(key, std::move(cdr));
}

void NanjingPlaybackCanvas::setTimetableData(const QVector<TimetableTrainVisit>& visits,
                                             const QVector<TimelineStepEvent>& events,
                                             const QHash<QString, QColor>& trainColors) {
    m_visits = visits;
    m_events = events;
    m_trainColors = trainColors;
    viewport()->update();
}

void NanjingPlaybackCanvas::setPlaybackSlice(const PlaybackSlice& slice, double initialSimTimeSec) {
    m_activeSlice = slice;
    m_simTimeSec = initialSimTimeSec;
    viewport()->update();
}

void NanjingPlaybackCanvas::setSimTime(double simTimeSec) {
    m_simTimeSec = simTimeSec;
    viewport()->update();
}

void NanjingPlaybackCanvas::setVisualScale(double yStretch, double stationCompress) {
    m_yStretch = std::clamp(yStretch, 1.0, 5.0);
    m_stationCompress = std::clamp(stationCompress, 0.2, 1.0);
    m_dispRouteCache.clear();
    if (m_hasLayout) {
        rebuildBaseYardScene();
        viewport()->update();
        markNeedsFit();
    }
}

void NanjingPlaybackCanvas::setLeftHandRunning(bool leftHand) {
    if (m_leftHandRunning == leftHand) return;
    m_leftHandRunning = leftHand;
    m_routeCache.clear();
    m_dispRouteCache.clear();
    viewport()->update();
}

QPointF NanjingPlaybackCanvas::mapAlignedToDisplay(const QPointF& uvPt) const {
    const double u = uvPt.x();
    const double y = uvPt.y();
    double uOut = u;
    if (m_stUMax > m_stUMin + 10.0) {
        const double stMid = 0.5 * (m_stUMin + m_stUMax);
        const double compHalf = 0.5 * (m_stUMax - m_stUMin) * m_stationCompress;
        if (u < m_stUMin) {
            uOut = (stMid - compHalf) - (m_stUMin - u);
        } else if (u > m_stUMax) {
            uOut = (stMid + compHalf) + (u - m_stUMax);
        } else {
            uOut = stMid + (u - stMid) * m_stationCompress;
        }
    }
    return QPointF(uOut, y * m_yStretch);
}

void NanjingPlaybackCanvas::rebuildBaseYardScene() {
    m_scene->clear();
    m_trackDisplayY.clear();
    m_trackParkSpanX.clear();
    m_otherTracksPath = QPainterPath();
    m_mainTracksPath = QPainterPath();
    m_leaderLinesPath = QPainterPath();
    m_staticBadges.clear();

    if (!m_hasLayout) return;

    const QPointF axis = m_layout.principalAxis();
    const double ax = axis.x();
    const double ay = axis.y();
    const double cx = m_layout.x;
    const double cy = m_layout.y;

    auto toScene = [&](double wx, double wy) -> QPointF {
        const double dx = wx - cx;
        const double dy = wy - cy;
        return QPointF(dx * ax + dy * ay, -(-dx * ay + dy * ax));
    };
    auto vecToScene = [&](double vx, double vy) -> QPointF {
        return QPointF(vx * ax + vy * ay, -(-vx * ay + vy * ax));
    };

    QHash<qint64, QPointF> rawUV;
    rawUV.reserve(m_layout.nodes.size());
    for (const auto& n : m_layout.nodes) {
        rawUV.insert(n.id, toScene(n.x, n.y));
    }
    m_stUMin = 1e9;
    m_stUMax = -1e9;
    for (const auto& e : m_layout.edges) {
        if (!e.isStation) continue;
        m_stUMin = std::min(m_stUMin, std::min(rawUV.value(e.n0).x(), rawUV.value(e.n1).x()));
        m_stUMax = std::max(m_stUMax, std::max(rawUV.value(e.n0).x(), rawUV.value(e.n1).x()));
    }
    if (m_stUMin >= m_stUMax) {
        m_stUMin = -273.0;
        m_stUMax = 273.0;
    }

    QHash<qint64, QPointF> nodePt;
    nodePt.reserve(m_layout.nodes.size());
    for (const auto& n : m_layout.nodes) {
        nodePt.insert(n.id, mapAlignedToDisplay(rawUV.value(n.id)));
    }

    QHash<qint64, int> edgeToTrack;
    for (const auto& tk : m_tracks) {
        for (qint64 eid : tk.edgeIds) edgeToTrack.insert(eid, tk.trackIdx1Based);
        const double platformLen = std::max(20.0, tk.eastU - tk.westU);
        const double margin = platformLen * 0.12;
        const double pWestX = mapAlignedToDisplay(QPointF(tk.westU + margin, tk.vMean)).x();
        const double pEastX = mapAlignedToDisplay(QPointF(tk.eastU - margin, tk.vMean)).x();
        m_trackDisplayY.insert(tk.trackIdx1Based, tk.vMean * m_yStretch);
        m_trackParkSpanX.insert(tk.trackIdx1Based, {pWestX, pEastX});
    }
    for (const auto& ml : extractPassThroughMainlines(m_layout)) {
        const double platformLen = std::max(20.0, ml.eastU - ml.westU);
        const double margin = platformLen * 0.12;
        const double pWestX = mapAlignedToDisplay(QPointF(ml.westU + margin, ml.vMean)).x();
        const double pEastX = mapAlignedToDisplay(QPointF(ml.eastU - margin, ml.vMean)).x();
        m_trackDisplayY.insert(ml.trackIdx1Based, ml.vMean * m_yStretch);
        m_trackParkSpanX.insert(ml.trackIdx1Based, {pWestX, pEastX});
    }

    // 1. Batched base track geometry (full station + both east & west throats)
    QMap<int, QVector<QPointF>> trackPoints;
    for (const auto& e : m_layout.edges) {
        if (!nodePt.contains(e.n0) || !nodePt.contains(e.n1)) continue;
        const QPointF p0 = nodePt.value(e.n0);
        const QPointF p1 = nodePt.value(e.n1);
        const double u0 = rawUV.value(e.n0).x();
        const double u1 = rawUV.value(e.n1).x();

        const double xScale = (0.5 * (u0 + u1) >= m_stUMin && 0.5 * (u0 + u1) <= m_stUMax) ? m_stationCompress : 1.0;
        const QPointF rawT0 = vecToScene(e.t0x, e.t0y);
        const QPointF rawT1 = vecToScene(e.t1x, e.t1y);
        const QPointF t0(rawT0.x() * xScale, rawT0.y() * m_yStretch);
        const QPointF t1(rawT1.x() * xScale, rawT1.y() * m_yStretch);

        const int tkIdx = edgeToTrack.value(e.id, 0);
        if (tkIdx > 0) {
            trackPoints[tkIdx].push_back(0.5 * (p0 + p1));
        }

        QPainterPath& dst = (tkIdx > 0) ? m_mainTracksPath : m_otherTracksPath;
        const QPointF mid = StationLayout::evalHermite(p0, p1, t0, t1, 0.5);
        const QPointF chordMid = 0.5 * (p0 + p1);
        const double dev = std::hypot(mid.x() - chordMid.x(), mid.y() - chordMid.y());
        dst.moveTo(p0);
        if (dev < 0.08) {
            dst.lineTo(p1);
        } else {
            constexpr int kSteps = 10;
            for (int s = 1; s <= kSteps; ++s) {
                const double t = static_cast<double>(s) / static_cast<double>(kSteps);
                dst.lineTo(StationLayout::evalHermite(p0, p1, t0, t1, t));
            }
        }
    }

    // 2. Platform number badges centered on each official platform track
    QHash<int, const StationTrackInfo*> trackInfoById;
    for (const auto& tki : m_tracks) trackInfoById.insert(tki.trackIdx1Based, &tki);
    QHash<QString, QString> mergedOwnerNames;
    if (m_layout.isMerged()) {
        const int n = std::min(m_layout.mergedSourceIds.size(), m_layout.mergedSourceNames.size());
        for (int i = 0; i < n; ++i) mergedOwnerNames.insert(m_layout.mergedSourceIds[i], m_layout.mergedSourceNames[i]);
    }
    for (auto it = trackPoints.constBegin(); it != trackPoints.constEnd(); ++it) {
        const int tk = it.key();
        const auto& pts = it.value();
        if (pts.isEmpty()) continue;
        double xSum = 0.0;
        double ySum = 0.0;
        for (const auto& p : pts) {
            xSum += p.x();
            ySum += p.y();
        }
        const QPointF avg(xSum / pts.size(), ySum / pts.size());

        QString badgeText = tpft::i18n::tr("%1站台", "Platform %1").arg(tk);
        QColor bgCol(239, 246, 255, 240);
        QColor bdCol(37, 99, 235);
        QColor fgCol(30, 58, 138);
        if (m_layout.isMerged()) {
            if (const StationTrackInfo* tki = trackInfoById.value(tk, nullptr)) {
                const QString ownerName = mergedOwnerNames.value(tki->ownerStationId);
                const int rawPlat = (tki->rawPlatformIdx1Based > 0) ? tki->rawPlatformIdx1Based : tk;
                if (!ownerName.isEmpty()) {
                    badgeText = tpft::i18n::tr("%1 %2站台", "%1 Platform %2").arg(ownerName).arg(rawPlat);
                    if (ownerName.contains(QStringLiteral("货场")) || ownerName.contains(QStringLiteral("货运"))) {
                        bgCol = QColor(254, 243, 199, 240);
                        bdCol = QColor(217, 119, 6);
                        fgCol = QColor(146, 64, 14);
                    }
                }
            }
        }
        m_staticBadges.push_back({avg, QPointF(m_pickTracks ? -60.0 * (tk % 3) : 0.0, 0.0),
                                  badgeText, bgCol, bdCol, fgCol, 7.8});
    }

    if (m_pickTracks) for (const auto& ml : extractPassThroughMainlines(m_layout)) {
        m_staticBadges.append({mapAlignedToDisplay(QPointF((ml.westU+ml.eastU)/2,ml.vMean)),
                               QPointF(65,0), tpft::i18n::tr("%1道", "Mainline %1").arg(trackDisplayNumber(ml.trackIdx1Based)), QColor("#e0f2fe"),
                               QColor("#0369a1"), QColor("#075985"), 7.8});
    }
    // 3. Corridor exit labels (both east & west throats)
    struct ExitBadgeSpec {
        QPointF nodePos;
        QString text;
        QColor bg;
        QColor border;
        QColor fg;
    };
    QVector<ExitBadgeSpec> eastSpecs;
    QVector<ExitBadgeSpec> westSpecs;
    QMap<QString, QVector<QPair<double, QPointF>>> eastExits;
    QMap<QString, QVector<QPair<double, QPointF>>> westExits;
    for (const auto& ex : m_layout.exits) {
        if (!ex.enabled) continue;
        if (!nodePt.contains(ex.nodeId)) continue;
        const QString name = ex.toStationName.trimmed();
        if (name.isEmpty()) continue;
        const QPointF pt = nodePt.value(ex.nodeId);
        if (rawUV.value(ex.nodeId).x() >= 0.0) {
            eastExits[name].push_back({pt.y(), pt});
        } else {
            westExits[name].push_back({pt.y(), pt});
        }
    }
    for (auto it = eastExits.begin(); it != eastExits.end(); ++it) {
        auto& list = it.value();
        std::sort(list.begin(), list.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        const QPointF midPt = list[list.size() / 2].second;
        eastSpecs.push_back({midPt,
                             QStringLiteral("→ %1").arg(it.key()),
                             QColor(239, 246, 255, 240), QColor(37, 99, 235), QColor(30, 58, 138)});
    }
    for (auto it = westExits.begin(); it != westExits.end(); ++it) {
        auto& list = it.value();
        std::sort(list.begin(), list.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        const QPointF midPt = list[list.size() / 2].second;
        westSpecs.push_back({midPt,
                             QStringLiteral("%1 ←").arg(it.key()),
                             QColor(239, 246, 255, 240), QColor(37, 99, 235), QColor(30, 58, 138)});
    }

    auto layoutExitSide = [&](QVector<ExitBadgeSpec>& specs, bool isEast) {
        if (specs.isEmpty()) return;
        std::sort(specs.begin(), specs.end(),
                  [](const ExitBadgeSpec& a, const ExitBadgeSpec& b) { return a.nodePos.y() < b.nodePos.y(); });
        double extremeX = specs.front().nodePos.x();
        for (const auto& sp : specs) {
            extremeX = isEast ? std::max(extremeX, sp.nodePos.x()) : std::min(extremeX, sp.nodePos.x());
        }
        const int nSide = specs.size();
        for (int i = 0; i < nSide; ++i) {
            const auto& sp = specs[i];
            const QPointF anchor(isEast ? (extremeX + 12.0) : (extremeX - 12.0), sp.nodePos.y());
            if (std::abs(anchor.x() - sp.nodePos.x()) > 2.0) {
                m_leaderLinesPath.moveTo(sp.nodePos);
                m_leaderLinesPath.lineTo(anchor);
            }
            const double spreadPx = (static_cast<double>(i) - 0.5 * (nSide - 1)) * 14.0;
            m_staticBadges.push_back({anchor, QPointF(isEast ? 44.0 : -44.0, spreadPx),
                                      sp.text, sp.bg, sp.border, sp.fg, 7.5});
        }
    };
    layoutExitSide(eastSpecs, true);
    layoutExitSide(westSpecs, false);

    // Add one invisible bounds anchor to QGraphicsScene so YardGraphicsView fit/pan/zoom work identically
    QRectF bounds;
    if (!m_otherTracksPath.isEmpty()) bounds = m_otherTracksPath.boundingRect();
    if (!m_mainTracksPath.isEmpty()) {
        bounds = bounds.isEmpty() ? m_mainTracksPath.boundingRect()
                                  : bounds.united(m_mainTracksPath.boundingRect());
    }
    if (!m_leaderLinesPath.isEmpty()) {
        bounds = bounds.isEmpty() ? m_leaderLinesPath.boundingRect()
                                  : bounds.united(m_leaderLinesPath.boundingRect());
    }
    if (!bounds.isEmpty()) {
        // Reserve symmetric margin for both west and east exit badges
        m_scene->addRect(bounds.adjusted(-56.0, -12.0, 56.0, 12.0), Qt::NoPen, Qt::NoBrush);
    }
}

void NanjingPlaybackCanvas::drawBackground(QPainter* painter, const QRectF& rect) {
    painter->fillRect(rect, QColor(248, 250, 252));
    if (!m_hasLayout) return;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setBrush(Qt::NoBrush);

    if (!m_otherTracksPath.isEmpty()) {
        QPen p(QColor(203, 213, 225), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setCosmetic(true);
        painter->setPen(p);
        painter->drawPath(m_otherTracksPath);
    }
    if (!m_mainTracksPath.isEmpty()) {
        QPen p(QColor(148, 163, 184), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setCosmetic(true);
        painter->setPen(p);
        painter->drawPath(m_mainTracksPath);
    }
    if (!m_leaderLinesPath.isEmpty()) {
        QPen p(QColor(148, 163, 184, 180), 1.1, Qt::DashLine);
        p.setCosmetic(true);
        painter->setPen(p);
        painter->drawPath(m_leaderLinesPath);
    }
    painter->restore();
}

void NanjingPlaybackCanvas::drawForeground(QPainter* painter, const QRectF&) {
    if (!m_hasLayout) return;

    const QTransform vt = viewportTransform();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    painter->save();
    for (const auto& view : m_overlays) {
        const QColor color = view.selected.isEmpty() ? QColor("#eb940e") :
            (view.arrival ? QColor("#00a876") : QColor("#2775ed"));
        QPen pen(color, 4.0, view.arrival ? Qt::SolidLine : Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
        pen.setCosmetic(true);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        for (const auto& points : view.lines) {
            QPolygonF path;
            if (points.size() < 2) continue;
            // Automatic traces start at the named exit and may run across the
            // entire yard. The opposite half has its own independent direction.
            // Manual paths already end in the platform and use travel order.
            const bool startsAtExit = !view.manual || view.arrival;
            const double startU = startsAtExit ? points.first().x() : points.last().x();
            const bool crossesCentre = !view.fullTrack && points.first().x() * points.last().x() < 0.0;
            for (qsizetype i = 0; i < points.size(); ++i) {
                const auto& pt = points[startsAtExit ? i : points.size() - 1 - i];
                if (i > 0 && crossesCentre && pt.x() * startU <= 0.0) {
                    const auto& prev = points[startsAtExit ? i - 1 : points.size() - i];
                    const double fraction = prev.x() / (prev.x() - pt.x());
                    path.append(mapAlignedToDisplay(prev + (pt - prev) * fraction));
                    break;
                }
                path.append(mapAlignedToDisplay(pt));
            }
            painter->drawPolyline(path);
        }
    }
    painter->setPen(QPen(Qt::white, 1));
    painter->setBrush(QColor("#dc3545"));
    for (const auto& view : m_overlays) for (const auto& pt : view.cuts) {
        const double r = 5.0 / std::max(0.001, std::abs(vt.m11()));
        painter->drawEllipse(mapAlignedToDisplay(pt), r, r);
    }
    painter->restore();

    struct ParkedDraw {
        QPointF pWest;
        QPointF pEast;
        QColor color;
        QString label;
    };
    struct ActiveMoverDraw {
        int eventIndex = -1;
        bool isArrival = true;
        bool isPassThrough = false;
        double passSplitS = -1.0;
        bool isFocused = false;
        bool isMarginPhase = false;
        double progress01 = 0.0;
        QColor color;
        QString label;
        const CachedDisplayRoute* dispRoute = nullptr;
        double trainLenDisp = 175.0;
        QPointF parkedMidPos;
        bool hasParkedMidPos = false;
    };
    QVector<ParkedDraw> parkedList;
    QVector<ActiveMoverDraw> movers;
    QVector<MovingTrainGeometry> moverGeoms;
    QVector<CachedDisplayRoute> ownedCombinedRoutes;

    if (!m_visits.isEmpty()) {
        QHash<int, const ScheduledMotionItem*> activeArrItem;
        QHash<int, const ScheduledMotionItem*> activeDepItem;
        for (const auto& item : m_activeSlice.items) {
            if (item.eventIndex < 0 || item.eventIndex >= m_events.size()) continue;
            const auto& ev = m_events[item.eventIndex];
            if (ev.isArrival) {
                activeArrItem.insert(ev.visitIndex, &item);
            } else {
                activeDepItem.insert(ev.visitIndex, &item);
            }
        }

        parkedList.reserve(12);
        movers.reserve(8);
        // At most one combined route per visit. Keep mover route pointers stable.
        ownedCombinedRoutes.reserve(m_visits.size());
        const double tMod = normalizeMod3600(m_simTimeSec);

        for (int vi = 0; vi < m_visits.size(); ++vi) {
            const auto& v = m_visits[vi];
            const QColor col = m_trainColors.value(v.trainName, QColor(QStringLiteral("#2563eb")));
            const ScheduledMotionItem* arrItem = activeArrItem.value(vi, nullptr);
            const ScheduledMotionItem* depItem = activeDepItem.value(vi, nullptr);

            // A pass-through visit traverses both routes as one continuous train.
            if (v.isPassThrough && arrItem && depItem) {
                if (m_simTimeSec < arrItem->startSec - 1e-6 ||
                    m_simTimeSec > depItem->endSec + 1e-6) {
                    continue;
                }

                // Copy the arrival route before the second cache lookup, which
                // may insert a new entry and invalidate references into the cache.
                const CachedDisplayRoute arrCdr = cachedDisplayRoute(
                    v.assignedTrack, v.effectiveArrCorridor(), true,
                    v.arrRouteRank, v.arrPhysicalSegmentId);
                const CachedDisplayRoute& depCdr = cachedDisplayRoute(
                    v.assignedTrack, v.effectiveDepCorridor(), false,
                    v.depRouteRank, v.depPhysicalSegmentId);

                if (arrCdr.pts.size() >= 2 && depCdr.pts.size() >= 2) {
                    CachedDisplayRoute combined{};
                    combined.pts.reserve(arrCdr.pts.size() + depCdr.pts.size());
                    for (const auto& pt : arrCdr.pts) {
                        combined.pts.push_back(pt);
                    }

                    // Both arrCdr and depCdr include the full platform span:
                    // arrCdr ends at the far platform end, while depCdr starts at the near platform end.
                    // Stitch depCdr starting AFTER the point closest to arrCdr.pts.back() to prevent
                    // doubling back across the platform!
                    const QPointF arrEnd = arrCdr.pts.back();
                    int bestDepJoinIdx = 0;
                    double bestDepJoinDist = 1e18;
                    for (int k = 0; k < depCdr.pts.size(); ++k) {
                        const QPointF d = depCdr.pts[k] - arrEnd;
                        const double dist = std::hypot(d.x(), d.y());
                        if (dist < bestDepJoinDist) {
                            bestDepJoinDist = dist;
                            bestDepJoinIdx = k;
                        }
                    }
                    const int depStartIdx = (bestDepJoinDist <= 1.0)
                                                ? (bestDepJoinIdx + 1)
                                                : std::min(bestDepJoinIdx + 1, static_cast<int>(depCdr.pts.size()) - 1);
                    for (int k = depStartIdx; k < depCdr.pts.size(); ++k) {
                        combined.pts.push_back(depCdr.pts[k]);
                    }

                    combined.cumLen.reserve(combined.pts.size());
                    combined.totalLen = 0.0;
                    combined.cumLen.push_back(0.0);
                    combined.fullPath.moveTo(combined.pts.front());
                    for (auto it = combined.pts.cbegin() + 1; it != combined.pts.cend(); ++it) {
                        const QPointF delta = *it - *(it - 1);
                        combined.totalLen += std::hypot(delta.x(), delta.y());
                        combined.cumLen.push_back(combined.totalLen);
                        combined.fullPath.lineTo(*it);
                    }

                    // Encode [arrStart..nominal] into [0..0.5] and [nominal..depEnd] into [0.5..1.0]
                    double prog = 0.0;
                    if (m_simTimeSec <= arrItem->nominalSec) {
                        const double motionSpan = std::max(1e-3, arrItem->nominalSec - arrItem->startSec);
                        const double u = std::clamp((m_simTimeSec - arrItem->startSec) / motionSpan,
                                                    0.0, 1.0);
                        prog = u * 0.5;
                    } else {
                        const double motionSpan = std::max(1e-3, depItem->endSec - depItem->nominalSec);
                        const double u = std::clamp((m_simTimeSec - depItem->nominalSec) / motionSpan,
                                                    0.0, 1.0);
                        prog = 0.5 + u * 0.5;
                    }

                    ownedCombinedRoutes.push_back(std::move(combined));

                    ActiveMoverDraw md;
                    md.eventIndex = arrItem->eventIndex;
                    md.isArrival = true;
                    md.isPassThrough = true;
                    md.passSplitS = arrCdr.totalLen;
                    md.isFocused = m_activeSlice.isFocusedEvent &&
                                   (m_activeSlice.focusedEventIndex == arrItem->eventIndex ||
                                    m_activeSlice.focusedEventIndex == depItem->eventIndex);
                    md.isMarginPhase = false;
                    md.progress01 = std::clamp(prog, 0.0, 1.0);
                    md.color = col;
                    const QString prefix = md.isFocused ? QStringLiteral("★ ") : QString();
                    const QString trackText = v.assignedTrack > 0
                                                  ? tpft::i18n::tr("%1道", "Platform %1").arg(trackDisplayNumber(v.assignedTrack))
                                                  : tpft::i18n::tr("%1道", "Mainline %1").arg(trackDisplayNumber(v.assignedTrack));
                    const QString detourTag = (v.arrIsDetour || v.depIsDetour)
                                                  ? tpft::i18n::tr(" 避让", " · Detour")
                                                  : QString();
                    md.label = tpft::i18n::tr("%1⇄ 过 %2 (%3%4)", "%1⇄ Pass-through %2 (%3%4)")
                                   .arg(prefix, v.trainName, trackText, detourTag);
                    md.dispRoute = &ownedCombinedRoutes.back();
                    const auto spanX = m_trackParkSpanX.value(v.assignedTrack, {-85.0, 85.0});
                    md.trainLenDisp = std::max(24.0, spanX.second - spanX.first);
                    movers.push_back(std::move(md));
                    continue;
                }
            }

            auto queueMover = [&](const ScheduledMotionItem* item, bool isArr) {
                const bool inMargin = isArr
                                          ? (m_simTimeSec > item->nominalSec + 1e-6)
                                          : (m_simTimeSec < item->nominalSec - 1e-6);
                double prog = 0.0;
                if (isArr) {
                    const double motionSpan = std::max(1e-3, item->nominalSec - item->startSec);
                    prog = inMargin ? 1.0 : std::clamp((m_simTimeSec - item->startSec) / motionSpan, 0.0, 1.0);
                } else {
                    const double motionSpan = std::max(1e-3, item->endSec - item->nominalSec);
                    prog = inMargin ? 0.0 : std::clamp((m_simTimeSec - item->nominalSec) / motionSpan, 0.0, 1.0);
                }
                const int routeRank = isArr ? v.arrRouteRank : v.depRouteRank;
                const QString corr = isArr ? v.effectiveArrCorridor() : v.effectiveDepCorridor();
                const QString segId = isArr ? v.arrPhysicalSegmentId : v.depPhysicalSegmentId;
                const CachedDisplayRoute& cdr = cachedDisplayRoute(v.assignedTrack, corr, isArr, routeRank, segId);
                if (cdr.pts.size() < 2) return;

                ActiveMoverDraw md;
                md.eventIndex = item->eventIndex;
                md.isArrival = isArr;
                md.isFocused = (m_activeSlice.isFocusedEvent && item->eventIndex == m_activeSlice.focusedEventIndex);
                md.isMarginPhase = inMargin;
                md.progress01 = prog;
                md.color = col;
                const QString prefix = md.isFocused ? QStringLiteral("★ ") : QString();
                const QString spanStr = formatVisitSpan(v);
                const QString detourTag = (isArr ? v.arrIsDetour : v.depIsDetour)
                                              ? tpft::i18n::tr(" 避让", " · Detour")
                                              : QString();
                const QString marginTag = inMargin
                                              ? (isArr ? tpft::i18n::tr(" · 余量", " · Buffer")
                                                       : tpft::i18n::tr(" · 预锁", " · Pre-lock"))
                                              : QString();
                md.label = isArr
                               ? tpft::i18n::tr("%1◀ 进 %2 %3 (%4道%5%6)",
                                                "%1◀ Arrival %2 %3 (Track %4%5%6)")
                                     .arg(prefix, v.trainName, spanStr)
                                     .arg(trackDisplayNumber(v.assignedTrack))
                                     .arg(detourTag, marginTag)
                               : tpft::i18n::tr("%1出 %2 ▶ %3 (%4道%5%6)",
                                                "%1Departure %2 ▶ %3 (Track %4%5%6)")
                                     .arg(prefix, v.trainName, spanStr)
                                     .arg(trackDisplayNumber(v.assignedTrack))
                                     .arg(detourTag, marginTag);
                md.dispRoute = &cdr;
                const auto spanX = m_trackParkSpanX.value(v.assignedTrack, {-85.0, 85.0});
                md.trainLenDisp = std::max(24.0, spanX.second - spanX.first);
                if (m_trackDisplayY.contains(v.assignedTrack)) {
                    md.parkedMidPos = QPointF(0.5 * (spanX.first + spanX.second),
                                              m_trackDisplayY.value(v.assignedTrack));
                    md.hasParkedMidPos = true;
                }
                movers.push_back(std::move(md));
            };

            const bool inDepMotion = depItem && (m_simTimeSec >= depItem->nominalSec - 1e-6 &&
                                                 m_simTimeSec <= depItem->endSec + 1e-6);
            const bool inArrSpan = arrItem && (m_simTimeSec >= arrItem->startSec - 1e-6 &&
                                               m_simTimeSec <= arrItem->endSec + 1e-6);
            const bool inDepSpan = depItem && (m_simTimeSec >= depItem->startSec - 1e-6 &&
                                               m_simTimeSec <= depItem->endSec + 1e-6);
            if (inDepMotion) {
                queueMover(depItem, false);
                continue;
            }
            if (inArrSpan) {
                queueMover(arrItem, true);
                continue;
            }
            if (inDepSpan) {
                queueMover(depItem, false);
                continue;
            }

            bool isParked = false;
            if (arrItem && depItem) {
                isParked = (m_simTimeSec > arrItem->endSec + 1e-6 && m_simTimeSec < depItem->startSec - 1e-6);
            } else if (arrItem) {
                isParked = (m_simTimeSec > arrItem->endSec + 1e-6 &&
                            m_simTimeSec < arrItem->nominalSec + static_cast<double>(v.durSec));
            } else if (depItem) {
                isParked = (m_simTimeSec < depItem->startSec - 1e-6 &&
                            m_simTimeSec > depItem->nominalSec - static_cast<double>(v.durSec));
            } else {
                const double dSinceArr = normalizeMod3600(tMod - static_cast<double>(v.arrSec));
                isParked = (dSinceArr > 0.0 && dSinceArr < static_cast<double>(v.durSec));
            }

            if (isParked && m_trackDisplayY.contains(v.assignedTrack) && m_trackParkSpanX.contains(v.assignedTrack)) {
                const double y = m_trackDisplayY.value(v.assignedTrack);
                const auto spanX = m_trackParkSpanX.value(v.assignedTrack);
                parkedList.push_back({QPointF(spanX.first, y), QPointF(spanX.second, y), col,
                                      QStringLiteral("%1 (%2)").arg(v.trainName, formatVisitSpan(v))});
            }
        }

        std::sort(movers.begin(), movers.end(), [](const ActiveMoverDraw& a, const ActiveMoverDraw& b) {
            if (a.isFocused != b.isFocused) return !a.isFocused;
            return a.eventIndex < b.eventIndex;
        });

        // Draw world-space guide routes, parked bars, and moving train bodies (painter is in scene coords!)
        painter->save();
        painter->setBrush(Qt::NoBrush);

        for (const auto& md : movers) {
            QColor guideCol = md.color;
            if (md.isMarginPhase) {
                guideCol.setAlpha(md.isFocused ? 150 : 115);
                QPen guidePen(guideCol, md.isFocused ? 4.8 : 3.8, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
                guidePen.setCosmetic(true);
                painter->setPen(guidePen);
                painter->drawPath(md.dispRoute->fullPath);
            } else {
                guideCol.setAlpha(md.isFocused ? 135 : 95);
                QPen guidePen(guideCol, md.isFocused ? 5.2 : 4.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                guidePen.setCosmetic(true);
                painter->setPen(guidePen);
                painter->drawPath(md.dispRoute->fullPath);
            }
        }

        for (const auto& pk : parkedList) {
            QPen outPen(QColor(15, 23, 42, 130), 8.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            outPen.setCosmetic(true);
            painter->setPen(outPen);
            painter->drawLine(pk.pWest, pk.pEast);

            QPen bodyPen(pk.color, 5.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            bodyPen.setCosmetic(true);
            painter->setPen(bodyPen);
            painter->drawLine(pk.pWest, pk.pEast);
        }

        moverGeoms.reserve(movers.size());
        for (const auto& md : movers) {
            const MovingTrainGeometry geom = extractMovingTrainGeometry(
                md.dispRoute->pts, md.dispRoute->cumLen, md.dispRoute->totalLen,
                md.isArrival, md.progress01, md.trainLenDisp,
                md.isPassThrough, md.passSplitS);
            moverGeoms.push_back(geom);
            if (!geom.hasBody) continue;

            if (md.isFocused) {
                QColor haloCol = md.color;
                haloCol.setAlpha(75);
                QPen haloPen(haloCol, 14.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                haloPen.setCosmetic(true);
                painter->setPen(haloPen);
                painter->drawPath(geom.bodyPath);
            }

            QPen outlinePen(QColor(15, 23, 42, 200), 9.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            outlinePen.setCosmetic(true);
            painter->setPen(outlinePen);
            painter->drawPath(geom.bodyPath);

            QPen bodyPen(md.color, 6.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            bodyPen.setCosmetic(true);
            painter->setPen(bodyPen);
            painter->drawPath(geom.bodyPath);
        }
        painter->restore();
    }

    // Switch to logical viewport pixel space for crisp badges & directional nose arrows
    painter->save();
    painter->resetTransform();

    for (const auto& b : m_staticBadges) {
        const QPointF sp = vt.map(b.worldPos) + b.pxOffset;
        drawScreenBadge(painter, sp, b.text, b.bg, b.border, b.fg, b.fontPt, 1.2);
    }

    for (const auto& pk : parkedList) {
        const QPointF midScreen = vt.map(0.5 * (pk.pWest + pk.pEast));
        drawScreenBadge(painter, midScreen, pk.label,
                        tintTowardWhite(pk.color, 0.86, 242), pk.color, QColor(15, 23, 42), 7.6, 1.3);
    }

    for (int i = 0; i < movers.size(); ++i) {
        const auto& md = movers[i];
        const auto& geom = moverGeoms[i];
        if (!geom.hasBody) continue;

        if (geom.showHeadArrow && !(md.isMarginPhase && md.isArrival)) {
            const QPointF hScr = vt.map(geom.headPos);
            const QPointF pScr = vt.map(geom.prevHeadPos);
            double dx = hScr.x() - pScr.x();
            double dy = hScr.y() - pScr.y();
            const double dLen = std::hypot(dx, dy);
            if (dLen > 1e-4) {
                dx /= dLen;
                dy /= dLen;
            } else {
                dx = md.isArrival ? -1.0 : 1.0;
                dy = 0.0;
            }
            const double px = -dy;
            const double py = dx;
            QPolygonF arrow;
            arrow << QPointF(hScr.x() + dx * 7.5, hScr.y() + dy * 7.5)
                  << QPointF(hScr.x() - dx * 4.5 + px * 5.0, hScr.y() - dy * 4.5 + py * 5.0)
                  << QPointF(hScr.x() - dx * 4.5 - px * 5.0, hScr.y() - dy * 4.5 - py * 5.0);
            painter->setPen(QPen(Qt::white, 1.4));
            painter->setBrush(md.color);
            painter->drawPolygon(arrow);
        }

        const double labelYOffset = md.isArrival ? 17.5 : -17.5;
        const QPointF labelAnchor =
            (md.isMarginPhase && md.isArrival && md.hasParkedMidPos) ? md.parkedMidPos : geom.labelPos;
        const QPointF lScr = vt.map(labelAnchor) + QPointF(0.0, labelYOffset);
        drawScreenBadge(painter, lScr, md.label,
                        QColor(255, 255, 255, 248), md.color, QColor(15, 23, 42),
                        md.isFocused ? 8.5 : 8.0, md.isFocused ? 2.1 : 1.6);
    }

    painter->restore();
}

// ================= TimetableTab =================

// ================= TimetableTab (Two-Level: Overview Map -> Single-Station Playback Detail) =================

TimetableTab::TimetableTab(const ProjectConfig& config,
                           const QJsonObject* preloadedRoot,
                           QWidget* parent)
    : QWidget(parent), m_config(config), m_animTimer(new QTimer(this)) {
    m_animTimer->setTimerType(Qt::PreciseTimer);
    m_animTimer->setInterval(8);  // ~120 FPS high-refresh smooth playback

    auto* outerLay = new QVBoxLayout(this);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    m_stack = new QStackedWidget(this);
    outerLay->addWidget(m_stack, 1);

    // =========================================================================
    // Page 0: Level-1 Overview (Full Map + Configured Lines + Global Options)
    // =========================================================================
    auto* overviewPage = new QWidget(m_stack);
    auto* ovRoot = new QHBoxLayout(overviewPage);
    ovRoot->setContentsMargins(10, 10, 10, 10);
    ovRoot->setSpacing(10);

    // Left: Map toolbar + MapCanvas
    auto* ovLeft = new QWidget(overviewPage);
    auto* ovLeftLay = new QVBoxLayout(ovLeft);
    ovLeftLay->setContentsMargins(0, 0, 0, 0);
    ovLeftLay->setSpacing(6);

    auto* mapBar = new QHBoxLayout();
    mapBar->setSpacing(8);
    auto* fitBtn = new QPushButton(tpft::i18n::tr("自适应视图", "Fit to View"), ovLeft);
    auto* reloadMapBtn = new QPushButton(tpft::i18n::tr("刷新地图与站场", "Refresh Map and Station Layouts"), ovLeft);

    auto* legendLbl = new QLabel(
        tpft::i18n::tr(
            "<span style='color:#16a34a;font-weight:bold;'>●</span> 零冲突  "
            "<span style='color:#d97706;font-weight:bold;'>●</span> 固有间隔冲突/借道  "
            "<span style='color:#dc2626;font-weight:bold;'>●</span> 咽喉冲突/缺站场  "
            "<span style='color:#64748b;font-weight:bold;'>●</span> 未排/无车次（点击站点进入详情）",
            "<span style='color:#16a34a;font-weight:bold;'>●</span> No Conflicts  "
            "<span style='color:#d97706;font-weight:bold;'>●</span> Inherent Headway Conflict / Detour  "
            "<span style='color:#dc2626;font-weight:bold;'>●</span> Throat Conflict / Missing Station Layout  "
            "<span style='color:#64748b;font-weight:bold;'>●</span> Unscheduled / No Trains (Click a station for details)"),
        ovLeft);
    legendLbl->setTextFormat(Qt::RichText);
    legendLbl->setStyleSheet(QStringLiteral("color: #334155; font-size: 12px;"));

    mapBar->addWidget(fitBtn);
    mapBar->addWidget(reloadMapBtn);
    mapBar->addSpacing(8);
    mapBar->addWidget(legendLbl, 1);
    ovLeftLay->addLayout(mapBar);

    m_overviewMap = new MapCanvas(ovLeft);
    m_overviewMap->setMinimumWidth(460);
    ovLeftLay->addWidget(m_overviewMap, 1);
    ovRoot->addWidget(ovLeft, 3);

    // Right: Guide + Line List + Global Parameters + Solve All Button
    auto* ovRight = new QWidget(overviewPage);
    ovRight->setMinimumWidth(360);
    ovRight->setMaximumWidth(440);
    auto* ovRightLay = new QVBoxLayout(ovRight);
    ovRightLay->setContentsMargins(0, 0, 0, 0);
    ovRightLay->setSpacing(8);

    // Card 1: Guide & line source status
    auto* guideCard = new QFrame(ovRight);
    guideCard->setStyleSheet(QStringLiteral(
        "QFrame { background: #F0F9FF; border: 1px solid #BAE6FD; border-radius: 6px; }"));
    auto* guideLay = new QVBoxLayout(guideCard);
    guideLay->setContentsMargins(10, 8, 10, 8);
    guideLay->setSpacing(4);

    auto* guideTitle = new QLabel(tpft::i18n::tr("待排站台线路配置说明", "Line Setup for Auto Platform Assignment"), guideCard);
    guideTitle->setStyleSheet(QStringLiteral(
        "color: #0369A1; font-weight: bold; font-size: 13px; border: none; background: transparent;"));
    auto* guideBody = new QLabel(
        tpft::i18n::tr(
            "请先在「时刻表导入」工作目录的线路列表 (*_list.xlsx / line) 中配置好所有需要排站台的线路及其时刻表文件。\n"
            "读取成功后，下方将列出全部有数据的线路；点击「排站台」后，左侧地图站点将按求解结果变色，点击任意站点进入该站详细股道与进路视图。",
            "First, configure all lines that need platform assignments and their timetable files in the line list (*_list.xlsx / line) in the Timetable Import working directory.\n"
            "All lines with available data will appear below. Click \"Solve All Stations\" to color-code stations on the map by assignment results. Click any station to view its tracks and routes in detail."),
        guideCard);
    guideBody->setWordWrap(true);
    guideBody->setStyleSheet(QStringLiteral(
        "color: #334155; font-size: 12px; border: none; background: transparent;"));

    auto* srcRow = new QHBoxLayout();
    srcRow->setSpacing(6);
    m_lineSourceLabel = new QLabel(tpft::i18n::tr("列表来源：待读取", "Line List Source: Not Loaded"), guideCard);
    m_lineSourceLabel->setStyleSheet(QStringLiteral(
        "color: #475569; font-size: 11.5px; border: none; background: transparent;"));
    m_lineSourceLabel->setWordWrap(true);
    auto* refreshLinesBtn = new QPushButton(tpft::i18n::tr("刷新读取线路", "Reload Lines"), guideCard);
    refreshLinesBtn->setFixedHeight(26);
    srcRow->addWidget(m_lineSourceLabel, 1);
    srcRow->addWidget(refreshLinesBtn);

    guideLay->addWidget(guideTitle);
    guideLay->addWidget(guideBody);
    guideLay->addLayout(srcRow);
    ovRightLay->addWidget(guideCard);

    // Card 2: Loaded Lines List
    auto* lineHeaderRow = new QHBoxLayout();
    lineHeaderRow->setSpacing(6);
    m_lineCountLabel = new QLabel(tpft::i18n::tr("已读取到数据的线路（0 条）：", "Lines with Data (0):"), ovRight);
    m_lineCountLabel->setStyleSheet(QStringLiteral("color: #0F172A; font-weight: bold; font-size: 12.5px;"));
    auto* selAllLinesBtn = new QPushButton(tpft::i18n::tr("全选", "Select All"), ovRight);
    selAllLinesBtn->setFixedHeight(24);
    auto* selNoneLinesBtn = new QPushButton(tpft::i18n::tr("全不选", "Deselect All"), ovRight);
    selNoneLinesBtn->setFixedHeight(24);
    lineHeaderRow->addWidget(m_lineCountLabel, 1);
    lineHeaderRow->addWidget(selAllLinesBtn);
    lineHeaderRow->addWidget(selNoneLinesBtn);
    ovRightLay->addLayout(lineHeaderRow);

    m_lineList = new QListWidget(ovRight);
    m_lineList->setAlternatingRowColors(true);
    m_lineList->setSelectionMode(QAbstractItemView::SingleSelection);
    ovRightLay->addWidget(m_lineList, 1);

    // Card 3: Global Solver Parameters (1m, 5s, headway) + Solve Button
    auto* paramCard = new QFrame(ovRight);
    paramCard->setStyleSheet(QStringLiteral(
        "QFrame { background: #F8FAFC; border: 1px solid #CBD5E1; border-radius: 6px; }"));
    auto* paramLay = new QVBoxLayout(paramCard);
    paramLay->setContentsMargins(10, 8, 10, 8);
    paramLay->setSpacing(8);

    auto* form = new QFormLayout();
    form->setContentsMargins(0, 0, 0, 0);
    form->setSpacing(6);

    m_ovThroatOccCombo = new QComboBox(paramCard);
    m_ovThroatOccCombo->addItem(tpft::i18n::tr("30 秒", "30 s"), 30);
    m_ovThroatOccCombo->addItem(tpft::i18n::tr("40 秒", "40 s"), 40);
    m_ovThroatOccCombo->addItem(tpft::i18n::tr("45 秒", "45 s"), 45);
    m_ovThroatOccCombo->addItem(tpft::i18n::tr("1 分钟", "1 min"), 60);
    m_ovThroatOccCombo->addItem(tpft::i18n::tr("90 秒", "90 s"), 90);
    m_ovThroatOccCombo->addItem(tpft::i18n::tr("2 分钟", "2 min"), 120);
    m_ovThroatOccCombo->setCurrentIndex(1);  // Default: 40s
    m_ovThroatOccCombo->setToolTip(
        tpft::i18n::tr(
            "每列车进出咽喉的基础占用时长 D：进站占 [到达-D, 到达]，停站车出站占 [出发, 出发+D]",
            "Base throat occupancy duration D for each train. Arriving trains occupy the throat during [arrival - D, arrival]. "
            "Stopping trains occupy it during [departure, departure + D] on departure."));

    m_ovPassDepOccCombo = new QComboBox(paramCard);
    m_ovPassDepOccCombo->addItem(tpft::i18n::tr("20 秒", "20 s"), 20);
    m_ovPassDepOccCombo->addItem(tpft::i18n::tr("25 秒", "25 s"), 25);
    m_ovPassDepOccCombo->addItem(tpft::i18n::tr("30 秒", "30 s"), 30);
    m_ovPassDepOccCombo->addItem(tpft::i18n::tr("同咽喉占用", "Same as Throat Occupancy"), -1);
    m_ovPassDepOccCombo->setCurrentIndex(1);  // Default: 25s (+5s margin = 30s)
    m_ovPassDepOccCombo->setToolTip(
        tpft::i18n::tr(
            "过路车高速出站咽喉占用时长（仅缩短过路车出站占用；过路车进站始终保持完整咽喉占用防减速）",
            "Throat occupancy duration for pass-through trains departing at high speed. "
            "Only departure occupancy is reduced. Full arrival occupancy is always maintained to prevent trains from slowing down."));

    m_ovHeadwayCombo = new QComboBox(paramCard);
    m_ovHeadwayCombo->addItem(tpft::i18n::tr("20 秒", "20 s"), 20);
    m_ovHeadwayCombo->addItem(tpft::i18n::tr("30 秒", "30 s"), 30);
    m_ovHeadwayCombo->addItem(tpft::i18n::tr("40 秒", "40 s"), 40);
    m_ovHeadwayCombo->addItem(tpft::i18n::tr("45 秒", "45 s"), 45);
    m_ovHeadwayCombo->addItem(tpft::i18n::tr("1 分钟", "1 min"), 60);
    m_ovHeadwayCombo->addItem(tpft::i18n::tr("90 秒", "90 s"), 90);
    m_ovHeadwayCombo->setCurrentIndex(2);  // Default: 40s
    m_ovHeadwayCombo->setToolTip(
        tpft::i18n::tr(
            "同一站台前车发车到后车到达的最小站台清出/等待间隔",
            "Minimum clearance time between one train's departure and the next train's arrival at the same platform."));

    auto* marginRow = new QHBoxLayout();
    marginRow->setContentsMargins(0, 0, 0, 0);
    marginRow->setSpacing(6);
    m_ovThroatMarginCheck = new QCheckBox(tpft::i18n::tr("启用", "Enable"), paramCard);
    m_ovThroatMarginCheck->setChecked(true);
    m_ovThroatMarginCombo = new QComboBox(paramCard);
    m_ovThroatMarginCombo->addItem(tpft::i18n::tr("5 秒", "5 s"), 5);
    m_ovThroatMarginCombo->addItem(tpft::i18n::tr("10 秒", "10 s"), 10);
    m_ovThroatMarginCombo->addItem(tpft::i18n::tr("15 秒", "15 s"), 15);
    m_ovThroatMarginCombo->setCurrentIndex(0);  // Default: 5s
    marginRow->addWidget(m_ovThroatMarginCheck);
    marginRow->addWidget(m_ovThroatMarginCombo, 1);

    m_ovRunningSideCombo = new QComboBox(paramCard);
    m_ovRunningSideCombo->addItem(tpft::i18n::tr("靠左行车（国铁）", "Left-Hand Running (China)"), true);
    m_ovRunningSideCombo->addItem(tpft::i18n::tr("靠右行车（欧陆/美式）", "Right-Hand Running (Europe/US)"), false);
    m_ovRunningSideCombo->setCurrentIndex(m_config.leftHandRunning ? 0 : 1);
    m_ovRunningSideCombo->setToolTip(
        tpft::i18n::tr(
            "双线区间行车制式：中国铁路采用靠左行车，欧陆/美式路线可切换为靠右行车",
            "Running side on double-track sections. Chinese railways use left-hand running. "
            "For continental European or US-style routes, you can switch to right-hand running."));

    auto* wpRow = new QHBoxLayout();
    wpRow->setContentsMargins(0, 0, 0, 0);
    wpRow->setSpacing(6);
    m_waypointPrefixEdit = new QLineEdit(paramCard);
    m_waypointPrefixEdit->setText(QStringLiteral("#"));
    m_waypointPrefixEdit->setReadOnly(true);
    m_waypointPrefixEdit->setMaximumWidth(44);
    m_waypointPrefixEdit->setAlignment(Qt::AlignCenter);
    m_waypointPrefixEdit->setStyleSheet(QStringLiteral(
        "QLineEdit { background: #f1f5f9; color: #0f766e; font-weight: bold; border: 1px solid #cbd5e1; border-radius: 4px; }"));
    m_waypointPrefixEdit->setToolTip(
        tpft::i18n::tr(
            "固定路径点前缀为 #：仅识别 # 开头的线路所/路径点，去掉前缀后重名且距离 ≤ 15m 的上下行路径点自动合并为 1 个节点，其余普通路径点自动排除",
            "The waypoint prefix is fixed at #. Only junctions and waypoints starting with # are recognized. "
            "Waypoints for opposite directions are automatically merged into one node if their names match after removing the prefix "
            "and they are no more than 15 m apart. All other regular waypoints are excluded."));
    m_checkWaypointsBtn = new QPushButton(tpft::i18n::tr("检查路径点", "Check Waypoints"), paramCard);
    m_checkWaypointsBtn->setFixedHeight(26);
    m_checkWaypointsBtn->setToolTip(
        tpft::i18n::tr(
            "扫描存档与时刻表中的路径点/线路所，验证前缀匹配与 ≤15m 上下行合并情况",
            "Scan waypoints and junctions in the savegame and timetables to verify prefix matching "
            "and the merging of opposite-direction waypoints no more than 15 m apart."));
    wpRow->addWidget(m_waypointPrefixEdit);
    wpRow->addWidget(m_checkWaypointsBtn, 1);

    form->addRow(tpft::i18n::tr("行车制式：", "Running Side:"), m_ovRunningSideCombo);
    form->addRow(tpft::i18n::tr("咽喉占用时长：", "Throat Occupancy:"), m_ovThroatOccCombo);
    form->addRow(tpft::i18n::tr("过路出站占用：", "Pass-Through Departure:"), m_ovPassDepOccCombo);
    form->addRow(tpft::i18n::tr("同站台间隔：", "Platform Headway:"), m_ovHeadwayCombo);
    form->addRow(tpft::i18n::tr("进出咽喉冗余：", "Throat Margin:"), marginRow);
    form->addRow(tpft::i18n::tr("路径点前缀：", "Waypoint Prefix:"), wpRow);
    paramLay->addLayout(form);

    m_solveAllBtn = new QPushButton(tpft::i18n::tr("开始排站台（全图车站）", "Solve All Stations"), paramCard);
    m_solveAllBtn->setMinimumHeight(34);
    m_solveAllBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: #2563EB; color: white; font-weight: bold; font-size: 13px; "
        "padding: 6px 14px; border-radius: 5px; }"
        "QPushButton:hover { background-color: #1D4ED8; }"));
    paramLay->addWidget(m_solveAllBtn);
    auto* writeBack = new QPushButton(tpft::i18n::tr("回写站台到原时刻表", "Write Platforms to Timetables"), paramCard);
    writeBack->setMinimumHeight(32);
    writeBack->setToolTip(tpft::i18n::tr("排站台后请勿修改原表。备份后按原行号更新第 5 列，跳过通过站。", "Keep timetables unchanged after scheduling. Back up and update column E by original row, excluding pass-throughs."));
    paramLay->addWidget(writeBack);
    connect(writeBack, &QPushButton::clicked, this, &TimetableTab::writePlatformsToTimetables);

    m_ovSummaryLabel = new QLabel(
        tpft::i18n::tr(
            "就绪：读取线路后点击「开始排站台」，左侧地图站点将自动着色。",
            "Ready. Load the lines and click \"Solve All Stations\" to automatically color-code stations on the map."),
        paramCard);
    m_ovSummaryLabel->setWordWrap(true);
    m_ovSummaryLabel->setStyleSheet(QStringLiteral(
        "color: #475569; font-size: 12px; border: none; background: transparent;"));
    paramLay->addWidget(m_ovSummaryLabel);
    auto* reviewButton = new QPushButton(tpft::i18n::tr("查看待处理车站", "Review Pending Stations"), paramCard);
    paramLay->addWidget(reviewButton);
    connect(reviewButton, &QPushButton::clicked, this, [this] {
        QDialog dlg(this);
        dlg.setWindowTitle(tpft::i18n::tr("运行冲突与配线复核", "Operational Conflicts and Track Layout Review"));
        auto* box = new QVBoxLayout(&dlg);
        auto* list = new QListWidget(&dlg);
        box->addWidget(list);
        for (auto it = m_stationResults.cbegin(); it != m_stationResults.cend(); ++it) {
            const auto& c = it.value();
            if (c.stationId != it.key()) continue;
            auto reasons = c.stats.review;
            if (c.stats.throatConflictCount) {
                reasons.prepend(tpft::i18n::tr("物理冲突 %1 对", "Physical Conflict Pairs: %1")
                                    .arg(c.stats.throatConflictCount));
            }
            if (!c.errorMessage.isEmpty()) reasons.prepend(c.errorMessage);
            if (reasons.isEmpty()) continue;
            auto* item = new QListWidgetItem(c.stationName + "  ·  " + reasons.join(" / "),list);
            item->setData(Qt::UserRole,it.key());
            item->setToolTip((reasons + c.stats.conflictDetails).join("\n"));
        }
        box->insertWidget(0, new QLabel(
            tpft::i18n::tr(
                "%1 站待处理，双击进入详情。确认配线不隐藏运行冲突。",
                "Pending stations: %1. Double-click a station for details. Confirming the track layout does not hide operational conflicts.")
                .arg(list->count())));
        connect(list,&QListWidget::itemActivated,&dlg,[&](QListWidgetItem*) { dlg.accept(); });
        dlg.resize(820,420);
        if (dlg.exec()==QDialog::Accepted && list->currentItem()) openStationDetail(list->currentItem()->data(Qt::UserRole).toString());
    });

    ovRightLay->addWidget(paramCard);
    ovRoot->addWidget(ovRight, 0);

    m_stack->addWidget(overviewPage);

    // =========================================================================
    // Page 1: Level-2 Single-Station Playback & Throat Detail (Existing UI)
    // =========================================================================
    auto* detailPage = new QWidget(m_stack);
    auto* root = new QVBoxLayout(detailPage);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // Top toolbar
    auto* topBar = new QHBoxLayout();
    topBar->setSpacing(8);

    auto* backToMapBtn = new QPushButton(tpft::i18n::tr("← 返回全图总览", "← Back to Map Overview"), detailPage);
    backToMapBtn->setMinimumHeight(28);
    backToMapBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: #334155; color: white; font-weight: bold; "
        "padding: 4px 10px; border-radius: 4px; }"
        "QPushButton:hover { background-color: #1E293B; }"));

    m_detailStationLabel = new QLabel(tpft::i18n::tr("【未选择车站】", "[No Station Selected]"), detailPage);
    m_detailStationLabel->setStyleSheet(QStringLiteral(
        "color: #0F172A; font-size: 13.5px; font-weight: bold; padding: 0 4px;"));

    auto* loadXlsxBtn = new QPushButton(tpft::i18n::tr("单选时刻表(.xlsx)", "Select Timetable (.xlsx)"), detailPage);
    loadXlsxBtn->setMinimumHeight(28);
    loadXlsxBtn->setToolTip(
        tpft::i18n::tr(
            "可选：临时手动选择一个 .xlsx 文件单独测算本站",
            "Optional: Manually select a single .xlsx file for a temporary platform assignment calculation at this station only."));

    m_runningSideCombo = new QComboBox(detailPage);
    m_runningSideCombo->addItem(tpft::i18n::tr("左行", "Left-Hand Running"), true);
    m_runningSideCombo->addItem(tpft::i18n::tr("右行", "Right-Hand Running"), false);
    m_runningSideCombo->setCurrentIndex(m_config.leftHandRunning ? 0 : 1);
    m_runningSideCombo->setToolTip(
        tpft::i18n::tr(
            "切换双线行车制式：靠左行车 / 靠右行车",
            "Switch between Left-Hand Running and Right-Hand Running on double-track sections."));

    m_throatOccCombo = new QComboBox(detailPage);
    m_throatOccCombo->addItem(tpft::i18n::tr("30 秒", "30 s"), 30);
    m_throatOccCombo->addItem(tpft::i18n::tr("40 秒", "40 s"), 40);
    m_throatOccCombo->addItem(tpft::i18n::tr("45 秒", "45 s"), 45);
    m_throatOccCombo->addItem(tpft::i18n::tr("1 分钟", "1 min"), 60);
    m_throatOccCombo->addItem(tpft::i18n::tr("90 秒", "90 s"), 90);
    m_throatOccCombo->addItem(tpft::i18n::tr("2 分钟", "2 min"), 120);
    m_throatOccCombo->setCurrentIndex(1);  // Default: 40s
    m_throatOccCombo->setToolTip(
        tpft::i18n::tr(
            "每列车进出咽喉的基础占用时长 D：进站占 [到达-D, 到达]，停站车出站占 [出发, 出发+D]",
            "Base Throat Occupancy duration D for each train: [Arrival-D, Arrival] for arrivals "
            "and [Departure, Departure+D] for departures of stopping trains."));

    m_passDepOccCombo = new QComboBox(detailPage);
    m_passDepOccCombo->addItem(tpft::i18n::tr("20 秒", "20 s"), 20);
    m_passDepOccCombo->addItem(tpft::i18n::tr("25 秒", "25 s"), 25);
    m_passDepOccCombo->addItem(tpft::i18n::tr("30 秒", "30 s"), 30);
    m_passDepOccCombo->addItem(tpft::i18n::tr("同停站", "Same as Stopping Trains"), -1);
    m_passDepOccCombo->setCurrentIndex(1);  // Default: 25s
    m_passDepOccCombo->setToolTip(
        tpft::i18n::tr(
            "过路车高速出站咽喉占用时长（仅缩短过路车出站占用；过路车进站始终保持完整咽喉占用防减速）",
            "Throat Occupancy duration for high-speed Pass-Through Departure. "
            "Only departure occupancy is shortened. Pass-through trains retain the full "
            "arrival occupancy to avoid slowing down."));

    m_headwayCombo = new QComboBox(detailPage);
    m_headwayCombo->addItem(tpft::i18n::tr("20 秒", "20 s"), 20);
    m_headwayCombo->addItem(tpft::i18n::tr("30 秒", "30 s"), 30);
    m_headwayCombo->addItem(tpft::i18n::tr("40 秒", "40 s"), 40);
    m_headwayCombo->addItem(tpft::i18n::tr("45 秒", "45 s"), 45);
    m_headwayCombo->addItem(tpft::i18n::tr("1 分钟", "1 min"), 60);
    m_headwayCombo->addItem(tpft::i18n::tr("90 秒", "90 s"), 90);
    m_headwayCombo->setCurrentIndex(2);  // Default: 40s
    m_headwayCombo->setToolTip(
        tpft::i18n::tr(
            "同一站台前车发车到后车到达的最小站台清出/等待间隔",
            "Minimum Platform Headway between one train's departure and the next train's "
            "arrival at the same platform."));

    m_throatMarginCheck = new QCheckBox(tpft::i18n::tr("咽喉冗余:", "Throat Margin:"), detailPage);
    m_throatMarginCheck->setChecked(true);
    const QString marginTip = tpft::i18n::tr(
        "开启进出站咽喉冗余 R：进站把 [到达, 到达+R] 计入锁定周期（停稳后进路保持锁定 R 秒）；\n"
        "出站把 [出发-R, 出发] 计入锁定周期（发车前提前预锁进路 R 秒）。取消勾选则关闭冗余（R=0）。",
        "Enable Throat Margin R for arrivals and departures. "
        "For arrivals, include [Arrival, Arrival+R] in the locking period, keeping the route "
        "locked for R seconds after the train stops.\n"
        "For departures, include [Departure-R, Departure] in the locking period, locking the "
        "route R seconds before departure. Uncheck to disable the margin (R=0).");
    m_throatMarginCheck->setToolTip(marginTip);

    m_throatMarginCombo = new QComboBox(detailPage);
    m_throatMarginCombo->addItem(tpft::i18n::tr("5 秒", "5 s"), 5);
    m_throatMarginCombo->addItem(tpft::i18n::tr("10 秒", "10 s"), 10);
    m_throatMarginCombo->addItem(tpft::i18n::tr("15 秒", "15 s"), 15);
    m_throatMarginCombo->setCurrentIndex(0);  // Default: 5s
    m_throatMarginCombo->setToolTip(marginTip);

    auto* resolveBtn = new QPushButton(tpft::i18n::tr("重新排本站", "Re-Solve"), detailPage);
    resolveBtn->setMinimumHeight(28);
    resolveBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: #2563EB; color: white; font-weight: bold; "
        "padding: 4px 10px; border-radius: 4px; }"
        "QPushButton:hover { background-color: #1D4ED8; }"));

    m_stationRulesBtn = new QPushButton(tpft::i18n::tr("⚙ 站细规则", "⚙ Station Rules"), detailPage);
    m_stationRulesBtn->setMinimumHeight(28);
    m_stationRulesBtn->setToolTip(
        tpft::i18n::tr(
            "为当前站配置「站细」方向股道规则（优先使用 / 仅限使用 / 禁止使用），自动保存至项目文件",
            "Configure Station Rules for track use by direction at the current station "
            "(Preferred / Exclusive / Prohibited). Changes are saved automatically to the project file."));

    m_clearLocksBtn = new QPushButton(tpft::i18n::tr("🔓 清空锁定", "🔓 Clear Locks"), detailPage);
    m_clearLocksBtn->setMinimumHeight(28);
    m_clearLocksBtn->setEnabled(false);
    m_clearLocksBtn->setToolTip(
        tpft::i18n::tr(
            "解除当前站所有手动锁定的单车股道并重新排图（右键或双击右侧车次列表的股道列可手动改股道并锁定）",
            "Clear all manually locked track assignments at the current station and re-solve. "
            "Right-click or double-click the Track column in the train list on the right "
            "to manually change and lock a train's track."));

    m_summaryLabel = new QLabel(
        tpft::i18n::tr("请选择车站查看排站台结果。", "Select a station to view platform assignments."),
        detailPage);
    m_summaryLabel->setStyleSheet(QStringLiteral("color: #334155; font-size: 12px; font-weight: bold;"));
    m_summaryLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    topBar->addWidget(backToMapBtn);
    topBar->addWidget(m_detailStationLabel);
    topBar->addWidget(loadXlsxBtn);
    topBar->addWidget(m_runningSideCombo);
    topBar->addWidget(new QLabel(tpft::i18n::tr("咽喉占用:", "Throat Occupancy:"), detailPage));
    topBar->addWidget(m_throatOccCombo);
    topBar->addWidget(new QLabel(tpft::i18n::tr("过路出站:", "Pass-Through Departure:"), detailPage));
    topBar->addWidget(m_passDepOccCombo);
    topBar->addWidget(new QLabel(tpft::i18n::tr("站台间隔:", "Platform Headway:"), detailPage));
    topBar->addWidget(m_headwayCombo);
    topBar->addWidget(m_throatMarginCheck);
    topBar->addWidget(m_throatMarginCombo);
    topBar->addWidget(resolveBtn);
    m_skeletonBtn = new QPushButton(tpft::i18n::tr("正线检查", "Mainline Inspection"), detailPage);
    m_skeletonBtn->setToolTip(
        tpft::i18n::tr(
            "按方向显示正线与切割点，或指定正线股道",
            "Show mainlines and crossing points by direction, or specify mainline tracks."));
    connect(m_skeletonBtn, &QPushButton::clicked, this, &TimetableTab::editThroughSettings);
    topBar->addWidget(m_skeletonBtn);
    topBar->addWidget(m_stationRulesBtn);
    topBar->addWidget(m_clearLocksBtn);
    m_summaryLabel->setTextFormat(Qt::PlainText);
    m_summaryLabel->setWordWrap(false);
    m_summaryLabel->setMinimumWidth(0);
    m_summaryLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    topBar->addWidget(m_summaryLabel, 1);

    m_errorDetailBtn = new QPushButton(tpft::i18n::tr("查看报错详情", "View Error Details"), detailPage);
    m_errorDetailBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_errorDetailBtn->setMinimumHeight(26);
    m_errorDetailBtn->setStyleSheet(QStringLiteral(
        "QPushButton { color: #dc2626; background-color: #ffffff; "
        "border: 1px solid #dc2626; border-radius: 4px; "
        "padding: 3px 8px; font-weight: bold; }"
        "QPushButton:hover { background-color: #fef2f2; }"
        "QPushButton:pressed { background-color: #fee2e2; }"));
    m_errorDetailBtn->hide();
    topBar->addWidget(m_errorDetailBtn);
    connect(m_errorDetailBtn, &QPushButton::clicked,
            this, &TimetableTab::showErrorDetailsDialog);
    root->addLayout(topBar);

    // Main horizontal splitter
    auto* splitter = new QSplitter(Qt::Horizontal, detailPage);

    // ================= Left: HUD + Animated Yard Canvas + 60-min Event Progress Bar + Video Controls =================
    auto* leftBox = new QWidget(splitter);
    auto* leftLay = new QVBoxLayout(leftBox);
    leftLay->setContentsMargins(0, 0, 0, 0);
    leftLay->setSpacing(6);

    m_hudLabel = new QLabel(
        tpft::i18n::tr(
            "全局车次统一配色 · 点击下方进度条事件块从头播放该连续区段，或点击右侧车次行查看单次进出重合画面",
            "Consistent train colors throughout · Click a timeline block below to play the entire "
            "sequence, or a train row on the right to view overlapping arrivals and departures."),
        leftBox);
    m_hudLabel->setStyleSheet(
        QStringLiteral("QLabel { background-color: #F8FAFC; color: #334155; "
                       "border: 1px solid #CBD5E1; padding: 6px 12px; "
                       "border-radius: 5px; font-size: 12.5px; font-weight: bold; }"));
    m_hudLabel->setTextFormat(Qt::RichText);
    m_hudLabel->setWordWrap(false);
    m_hudLabel->setFixedHeight(34);
    m_hudLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    leftLay->addWidget(m_hudLabel);

    m_canvas = new NanjingPlaybackCanvas(leftBox);
    m_canvas->setMinimumWidth(480);
    leftLay->addWidget(m_canvas, 1);

    // 60-minute cyclic event progress bar directly underneath the canvas
    m_timelineBar = new EventTimelineBar(leftBox);
    leftLay->addWidget(m_timelineBar);

    // Compact video playback & visual geometry control strip
    auto* ctrlRow = new QHBoxLayout();
    ctrlRow->setSpacing(6);

    auto* prevBtn = new QPushButton(theme::makeIcon(theme::IconKind::SkipBack),
                                    tpft::i18n::tr("上一段", "Previous"), leftBox);
    m_playBtn = new QPushButton(theme::makeIcon(theme::IconKind::Play, QColor(Qt::white)),
                                tpft::i18n::tr("播放", "Play"), leftBox);
    m_playBtn->setToolTip(
        tpft::i18n::tr("播放 / 暂停当前事件块（快捷键：空格）",
                       "Play or pause the current event block (Shortcut: Space)."));
    m_playBtn->setStyleSheet(
        QStringLiteral("QPushButton { background-color: #059669; color: white; font-weight: bold; "
                       "padding: 4px 10px; border-radius: 4px; }"
                       "QPushButton:hover { background-color: #047857; }"));
    m_autoPlayBtn = new QPushButton(tpft::i18n::tr("自动播放: 关", "Autoplay: Off"), leftBox);
    m_autoPlayBtn->setCheckable(true);
    m_autoPlayBtn->setCursor(Qt::PointingHandCursor);
    m_autoPlayBtn->setToolTip(
        tpft::i18n::tr(
            "开关连续自动播放：开启后播完当前事件块将自动播放下一段",
            "Toggle autoplay. When enabled, the next event block plays automatically "
            "after the current block ends."));
    m_autoPlayBtn->setStyleSheet(
        QStringLiteral("QPushButton { background-color: #ffffff; color: #334155; font-weight: 600; "
                       "border: 1.5px solid #94a3b8; padding: 4px 11px; border-radius: 5px; }"
                       "QPushButton:hover { background-color: #f1f5f9; border-color: #64748b; }"
                       "QPushButton:checked { background-color: #0284c7; color: #ffffff; font-weight: bold; "
                       "border: 1.5px solid #0369a1; }"
                       "QPushButton:checked:hover { background-color: #0369a1; }"));
    auto* replayBtn = new QPushButton(tpft::i18n::tr("↻ 重播", "↻ Replay"), leftBox);
    replayBtn->setToolTip(
        tpft::i18n::tr("从头重新播放当前事件块 / 当前聚焦车次",
                       "Replay the current event block or selected train from the beginning."));
    auto* nextBtn = new QPushButton(theme::makeIcon(theme::IconKind::SkipForward),
                                    tpft::i18n::tr("下一段", "Next"), leftBox);

    // Scope shortcuts to the playback page, including both splitter panes.
    // Resolve the page after layout construction has established widget ownership.
    QTimer::singleShot(0, leftBox, [leftBox, prevBtn, nextBtn, playBtn = m_playBtn]() {
        QWidget* playbackPage = leftBox;
        for (QWidget* ancestor = leftBox->parentWidget(); ancestor;
             ancestor = ancestor->parentWidget()) {
            if (qobject_cast<QSplitter*>(ancestor) != nullptr) {
                playbackPage = ancestor;
                break;
            }
        }

        const auto addPlaybackShortcut = [playbackPage](Qt::Key key, QPushButton* button) {
            auto* shortcut = new QShortcut(QKeySequence(static_cast<int>(key)), playbackPage);
            shortcut->setContext(Qt::WidgetWithChildrenShortcut);
            shortcut->setAutoRepeat(false);
            QObject::connect(shortcut, &QShortcut::activated, button, &QPushButton::click);
        };
        addPlaybackShortcut(Qt::Key_Left, prevBtn);
        addPlaybackShortcut(Qt::Key_Right, nextBtn);
        addPlaybackShortcut(Qt::Key_Space, playBtn);
    });

    m_speedCombo = new QComboBox(leftBox);
    m_speedCombo->addItem(tpft::i18n::tr("1.6秒/事件", "1.6 s/event"), 1600);
    m_speedCombo->addItem(tpft::i18n::tr("2.4秒/事件", "2.4 s/event"), 2400);
    m_speedCombo->addItem(tpft::i18n::tr("3.6秒/事件", "3.6 s/event"), 3600);
    m_speedCombo->addItem(tpft::i18n::tr("5.0秒/事件", "5.0 s/event"), 5000);
    m_speedCombo->setCurrentIndex(1);

    m_yStretchSpin = new QDoubleSpinBox(leftBox);
    m_yStretchSpin->setRange(1.0, 5.0);
    m_yStretchSpin->setSingleStep(0.2);
    m_yStretchSpin->setDecimals(1);
    m_yStretchSpin->setValue(2.6);
    m_yStretchSpin->setSuffix(QStringLiteral("x"));
    m_yStretchSpin->setToolTip(
        tpft::i18n::tr("纵向展开股道间距倍数", "Vertical track spacing multiplier."));

    m_compressSpin = new QDoubleSpinBox(leftBox);
    m_compressSpin->setRange(0.2, 1.0);
    m_compressSpin->setSingleStep(0.05);
    m_compressSpin->setDecimals(2);
    m_compressSpin->setValue(0.42);
    m_compressSpin->setSuffix(QStringLiteral("x"));
    m_compressSpin->setToolTip(
        tpft::i18n::tr("站台区横向压缩比例", "Horizontal compression ratio for the platform area."));

    ctrlRow->addWidget(prevBtn);
    ctrlRow->addWidget(m_playBtn);
    ctrlRow->addWidget(m_autoPlayBtn);
    ctrlRow->addWidget(replayBtn);
    ctrlRow->addWidget(nextBtn);
    ctrlRow->addWidget(m_speedCombo);
    ctrlRow->addStretch(1);
    ctrlRow->addWidget(new QLabel(tpft::i18n::tr("纵向:", "Vertical:"), leftBox));
    ctrlRow->addWidget(m_yStretchSpin);
    ctrlRow->addWidget(new QLabel(tpft::i18n::tr("站台:", "Platform:"), leftBox));
    ctrlRow->addWidget(m_compressSpin);
    leftLay->addLayout(ctrlRow);

    splitter->addWidget(leftBox);

    // ================= Right: Detail Card + Pure Alphabetical Train List (2 or 4 rows per train) =================
    auto* rightBox = new QWidget(splitter);
    rightBox->setMinimumWidth(410);
    auto* rightLay = new QVBoxLayout(rightBox);
    rightLay->setContentsMargins(0, 0, 0, 0);
    rightLay->setSpacing(6);

    auto* detailFrame = new QFrame(rightBox);
    detailFrame->setFrameShape(QFrame::StyledPanel);
    detailFrame->setStyleSheet(
        QStringLiteral("QFrame { background-color: #f8fafc; border: 1px solid #cbd5e1; border-radius: 5px; }"));
    auto* detailLay = new QVBoxLayout(detailFrame);
    detailLay->setContentsMargins(10, 8, 10, 8);
    detailLay->setSpacing(4);

    m_detailLabel = new QLabel(
        tpft::i18n::tr(
            "点击下方任意车次的「到达」或「出发」行，将仅按先后顺序播放与该次进/出有时间重合的所有事件；"
            "点击左侧进度条上的事件块，则从头播放整组连续进出事件。",
            "Click a train's Arrival or Departure row below to play only the events that overlap "
            "with that movement, in chronological order. Click an event block on the timeline "
            "to the left to play the entire sequence of arrivals and departures from the beginning."),
        detailFrame);
    m_detailLabel->setStyleSheet(QStringLiteral("border: none; color: #1e293b; font-size: 12px;"));
    m_detailLabel->setTextFormat(Qt::RichText);
    m_detailLabel->setWordWrap(true);
    detailLay->addWidget(m_detailLabel);
    rightLay->addWidget(detailFrame);

    m_trainTree = new QTreeWidget(rightBox);
    m_trainTree->setColumnCount(5);
    m_trainTree->setHeaderLabels({tpft::i18n::tr("车次 / 动作", "Train / Action"),
                                  tpft::i18n::tr("时刻", "Time"),
                                  tpft::i18n::tr("股道", "Track"),
                                  tpft::i18n::tr("方向", "Direction"),
                                  tpft::i18n::tr("时间重合事件", "Overlapping Events")});
    m_trainTree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_trainTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_trainTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_trainTree->setRootIsDecorated(true);
    m_trainTree->setIndentation(14);
    m_trainTree->setUniformRowHeights(true);
    m_trainTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_trainTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_trainTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_trainTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_trainTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_trainTree->header()->setSectionResizeMode(4, QHeaderView::Stretch);
    rightLay->addWidget(m_trainTree, 1);

    splitter->addWidget(rightBox);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    root->addWidget(splitter, 1);

    m_stack->addWidget(detailPage);
    m_stack->setCurrentIndex(0);

    // Level 1 connections
    connect(fitBtn, &QPushButton::clicked, m_overviewMap, &MapCanvas::fitMapToView);
    connect(reloadMapBtn, &QPushButton::clicked, this, [this]() {
        reloadProjectDataFromFile();
        refreshConfiguredLines(false);
        m_overviewMap->fitMapToView();
    });
    connect(refreshLinesBtn, &QPushButton::clicked, this, &TimetableTab::onRefreshLinesClicked);
    connect(selAllLinesBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_lineList->count(); ++i) {
            m_lineList->item(i)->setCheckState(Qt::Checked);
        }
    });
    connect(selNoneLinesBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_lineList->count(); ++i) {
            m_lineList->item(i)->setCheckState(Qt::Unchecked);
        }
    });
    connect(m_solveAllBtn, &QPushButton::clicked, this, &TimetableTab::onSolveAllStationsClicked);
    connect(m_overviewMap, &MapCanvas::stationClicked, this, &TimetableTab::onOverviewStationClicked);

    // Bidirectional parameter sync between Level 1 & Level 2
    connect(m_ovThroatOccCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromOverviewToDetail();
    });
    connect(m_ovPassDepOccCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromOverviewToDetail();
    });
    connect(m_ovThroatMarginCheck, &QCheckBox::toggled, this, [this](bool checked) {
        m_ovThroatMarginCombo->setEnabled(checked);
        syncParamsFromOverviewToDetail();
    });
    connect(m_ovThroatMarginCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromOverviewToDetail();
    });
    connect(m_ovHeadwayCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromOverviewToDetail();
    });
    connect(m_ovRunningSideCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromOverviewToDetail();
        persistSchedulerPrefs();
        if (!m_syncingParams && !m_stationResults.isEmpty()) {
            m_stationResults.clear();
            updateOverviewMapColors();
            m_ovSummaryLabel->setText(
                tpft::i18n::tr("行车制式已切换，请点击「开始排站台（全图车站）」重新分配。",
                               "Running side changed. Click \"Assign Platforms (All Stations)\" to reassign platforms."));
            m_ovSummaryLabel->setStyleSheet(QStringLiteral(
                "color: #B45309; font-size: 12px; border: none; background: transparent;"));
        }
    });
    connect(m_waypointPrefixEdit, &QLineEdit::editingFinished, this, [this]() {
        persistSchedulerPrefs();
    });
    connect(m_checkWaypointsBtn, &QPushButton::clicked, this, &TimetableTab::onCheckWaypointsClicked);

    // Level 2 connections
    connect(backToMapBtn, &QPushButton::clicked, this, &TimetableTab::onBackToOverviewClicked);
    connect(loadXlsxBtn, &QPushButton::clicked, this, &TimetableTab::onSelectXlsxClicked);
    connect(resolveBtn, &QPushButton::clicked, this, &TimetableTab::onResolveClicked);
    connect(m_stationRulesBtn, &QPushButton::clicked, this, &TimetableTab::onStationRulesClicked);
    connect(m_clearLocksBtn, &QPushButton::clicked, this, &TimetableTab::onClearStationLocksClicked);
    connect(m_runningSideCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromDetailToOverview();
        persistSchedulerPrefs();
        if (m_canvas) m_canvas->setLeftHandRunning(isLeftHandRunning());
        if (!m_syncingParams && m_stack->currentIndex() == 1 && !m_visits.isEmpty()) onResolveClicked();
    });
    connect(m_throatOccCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromDetailToOverview();
        if (!m_syncingParams && m_stack->currentIndex() == 1 && !m_visits.isEmpty()) onResolveClicked();
    });
    connect(m_passDepOccCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromDetailToOverview();
        if (!m_syncingParams && m_stack->currentIndex() == 1 && !m_visits.isEmpty()) onResolveClicked();
    });
    connect(m_headwayCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromDetailToOverview();
        if (!m_syncingParams && m_stack->currentIndex() == 1 && !m_visits.isEmpty()) onResolveClicked();
    });
    connect(m_throatMarginCheck, &QCheckBox::toggled, this, [this](bool checked) {
        m_throatMarginCombo->setEnabled(checked);
        syncParamsFromDetailToOverview();
        if (!m_syncingParams && m_stack->currentIndex() == 1 && !m_visits.isEmpty()) onResolveClicked();
    });
    connect(m_throatMarginCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        syncParamsFromDetailToOverview();
        if (!m_syncingParams && m_stack->currentIndex() == 1 && m_throatMarginCheck->isChecked() && !m_visits.isEmpty()) {
            onResolveClicked();
        }
    });
    connect(prevBtn, &QPushButton::clicked, this, &TimetableTab::onPrevClusterClicked);
    connect(nextBtn, &QPushButton::clicked, this, &TimetableTab::onNextClusterClicked);
    connect(replayBtn, &QPushButton::clicked, this, &TimetableTab::onReplaySliceClicked);
    connect(m_playBtn, &QPushButton::clicked, this, &TimetableTab::onPlayPauseClicked);
    connect(m_autoPlayBtn, &QPushButton::toggled, this, &TimetableTab::onAutoPlayToggled);
    connect(m_timelineBar, &EventTimelineBar::clusterClicked, this, &TimetableTab::onTimelineClusterClicked);
    connect(m_timelineBar, &EventTimelineBar::timeScrubbed, this, &TimetableTab::onTimelineTimeScrubbed);
    connect(m_trainTree, &QTreeWidget::itemClicked, this, &TimetableTab::onTrainTreeItemClicked);
    connect(m_trainTree, &QTreeWidget::itemDoubleClicked, this, &TimetableTab::onTrainTreeItemDoubleClicked);
    connect(m_trainTree, &QTreeWidget::customContextMenuRequested, this, &TimetableTab::onTrainTreeContextMenu);
    connect(m_yStretchSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &TimetableTab::onVisualScaleChanged);
    connect(m_compressSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &TimetableTab::onVisualScaleChanged);
    connect(m_animTimer, &QTimer::timeout, this, &TimetableTab::onAnimTick);

    if (preloadedRoot && !preloadedRoot->isEmpty()) {
        loadProjectDataFromJson(*preloadedRoot);
        const QFileInfo fi(m_config.projectFilePath);
        m_lastProjectFileStamp = QStringLiteral("%1|%2")
                                     .arg(fi.size())
                                     .arg(fi.lastModified().toMSecsSinceEpoch());
    }
}

void TimetableTab::syncParamsFromOverviewToDetail() {
    if (m_syncingParams) return;
    m_syncingParams = true;
    m_throatOccCombo->setCurrentIndex(m_ovThroatOccCombo->currentIndex());
    m_passDepOccCombo->setCurrentIndex(m_ovPassDepOccCombo->currentIndex());
    m_headwayCombo->setCurrentIndex(m_ovHeadwayCombo->currentIndex());
    m_throatMarginCheck->setChecked(m_ovThroatMarginCheck->isChecked());
    m_throatMarginCombo->setEnabled(m_ovThroatMarginCheck->isChecked());
    m_throatMarginCombo->setCurrentIndex(m_ovThroatMarginCombo->currentIndex());
    m_runningSideCombo->setCurrentIndex(m_ovRunningSideCombo->currentIndex());
    if (m_canvas) m_canvas->setLeftHandRunning(isLeftHandRunning());
    m_syncingParams = false;
}

void TimetableTab::syncParamsFromDetailToOverview() {
    if (m_syncingParams) return;
    m_syncingParams = true;
    m_ovThroatOccCombo->setCurrentIndex(m_throatOccCombo->currentIndex());
    m_ovPassDepOccCombo->setCurrentIndex(m_passDepOccCombo->currentIndex());
    m_ovHeadwayCombo->setCurrentIndex(m_headwayCombo->currentIndex());
    m_ovThroatMarginCheck->setChecked(m_throatMarginCheck->isChecked());
    m_ovThroatMarginCombo->setEnabled(m_throatMarginCheck->isChecked());
    m_ovThroatMarginCombo->setCurrentIndex(m_throatMarginCombo->currentIndex());
    m_ovRunningSideCombo->setCurrentIndex(m_runningSideCombo->currentIndex());
    if (m_canvas) m_canvas->setLeftHandRunning(isLeftHandRunning());
    m_syncingParams = false;
}

bool TimetableTab::isLeftHandRunning() const {
    if (m_ovRunningSideCombo) {
        return m_ovRunningSideCombo->currentData().toBool();
    }
    return m_config.leftHandRunning;
}

void TimetableTab::persistSchedulerPrefs() {
    const bool newLeft = isLeftHandRunning();
    const QString newPrefix = m_waypointPrefixEdit ? m_waypointPrefixEdit->text().trimmed() : m_config.waypointPrefix;
    if (newLeft == m_config.leftHandRunning && newPrefix == m_config.waypointPrefix) {
        return;
    }
    m_config.leftHandRunning = newLeft;
    m_config.waypointPrefix = newPrefix;
    if (!m_config.projectFilePath.isEmpty()) {
        m_config.saveToFile();
        const QFileInfo fi(m_config.projectFilePath);
        m_lastProjectFileStamp = QStringLiteral("%1|%2")
                                     .arg(fi.size())
                                     .arg(fi.lastModified().toMSecsSinceEpoch());
    }
}

void TimetableTab::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    const QFileInfo fi(m_config.projectFilePath);
    const QString stamp = QStringLiteral("%1|%2")
                              .arg(fi.size())
                              .arg(fi.lastModified().toMSecsSinceEpoch());
    if (stamp != m_lastProjectFileStamp) {
        reloadProjectDataFromFile();
        m_lastProjectFileStamp = stamp;
    }
    if (!m_hasLoadedInitialLines) {
        m_hasLoadedInitialLines = true;
        refreshConfiguredLines(true);
        if (!m_loadedLines.isEmpty() && !m_layoutLib.stations.isEmpty()) {
            const bool hadCache = !m_cachedScheduleJson.isEmpty();
            if (!tryRestoreGlobalScheduleCache(&m_cachedScheduleJson) && hadCache) {
                m_ovSummaryLabel->setText(
                    tpft::i18n::tr("检测到时刻表、站场或参数已变动，请点击「开始排站台（全图车站）」重新分配。",
                                   "The timetable, station yards or settings have changed. Click \"Assign Platforms (All Stations)\" to reassign platforms."));
                m_ovSummaryLabel->setStyleSheet(QStringLiteral(
                    "color: #B45309; font-size: 12px; border: none; background: transparent;"));
            }
        }
    } else if (m_resumeAnimOnShow && m_stack->currentIndex() == 1) {
        m_resumeAnimOnShow = false;
        m_tickClock.restart();
        m_animTimer->start();
        updatePlayPauseBtnUi();
    }
}

void TimetableTab::hideEvent(QHideEvent* event) {
    if (m_animTimer && m_animTimer->isActive()) {
        m_resumeAnimOnShow = true;
        m_animTimer->stop();
        updatePlayPauseBtnUi();
    }
    QWidget::hideEvent(event);
}

void TimetableTab::loadProjectDataFromJson(const QJsonObject& root) {
    if (root.contains(QStringLiteral("profiler")) &&
        root.value(QStringLiteral("profiler")).isObject()) {
        m_projectModel = ProfilerModel::fromJson(root.value(QStringLiteral("profiler")).toObject());
    } else {
        m_projectModel = ProfilerModel();
    }

    if (root.contains(QStringLiteral("stationLayouts")) &&
        root.value(QStringLiteral("stationLayouts")).isObject()) {
        m_layoutLib = StationLayoutLibrary::fromJson(root.value(QStringLiteral("stationLayouts")).toObject());
    } else {
        m_layoutLib = StationLayoutLibrary();
    }

    m_importCfg = TimetableImportConfig::fromJson(
        root.value(QStringLiteral("timetableImport")).toObject(), m_config);

    m_stationRules = loadStationScheduleRulesFromJson(root);
    m_cachedScheduleJson = root.value(QStringLiteral("timetableScheduleCache")).toObject();

    rebuildOverviewMapModel();
    updateOverviewMapColors();
    refreshStationRulesUiState();
}

void TimetableTab::reloadProjectDataFromFile() {
    QFile f(m_config.projectFilePath);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        if (doc.isObject()) {
            loadProjectDataFromJson(doc.object());
        }
    }
}

void TimetableTab::rebuildOverviewMapModel() {
    m_overviewDisplayModel = m_projectModel;

    // Collapse stations already merged in Tab 4 into a single overview map node so
    // co-located passenger/freight siblings (e.g. 苏州西 + 苏州西货场) never triple-render or offset.
    QHash<QString, QString> absorbedToMergedId;
    QSet<QString> freightNodeIds;
    for (auto nit = m_projectModel.nodes.constBegin(); nit != m_projectModel.nodes.constEnd(); ++nit) {
        const QString& n = nit.value().name;
        if (n.contains(QStringLiteral("货场")) || n.contains(QStringLiteral("货运")) ||
            n.contains(QStringLiteral("车辆段")) || n.contains(QStringLiteral("动车所")) ||
            n.contains(QStringLiteral("机务段")) || n.contains(QStringLiteral("编组"))) {
            freightNodeIds.insert(nit.key());
        }
    }

    double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        const StationLayout& sl = it.value();
        double nodeX = sl.x;
        double nodeY = sl.y;
        double nodeZ = sl.z;

        if (sl.isMerged()) {
            // Prefer the passenger source node's exact spine coordinates when available.
            bool pickedCoord = false;
            for (const QString& srcId : sl.mergedSourceIds) {
                if (srcId != sl.stationId) {
                    absorbedToMergedId.insert(srcId, sl.stationId);
                }
                if (!pickedCoord && m_projectModel.nodes.contains(srcId) && !freightNodeIds.contains(srcId)) {
                    const auto& pn = m_projectModel.nodes.value(srcId);
                    nodeX = pn.x;
                    nodeY = pn.y;
                    nodeZ = pn.z;
                    pickedCoord = true;
                }
            }
        }

        if (!m_overviewDisplayModel.nodes.contains(sl.stationId)) {
            StationNode node;
            node.id = sl.stationId;
            node.name = sl.name;
            node.x = nodeX;
            node.y = nodeY;
            node.z = nodeZ;
            node.isWaypoint = false;
            m_overviewDisplayModel.nodes.insert(node.id, node);
        }
        minX = std::min(minX, nodeX);
        maxX = std::max(maxX, nodeX);
        minY = std::min(minY, nodeY);
        maxY = std::max(maxY, nodeY);
    }

    if (!absorbedToMergedId.isEmpty()) {
        for (auto ait = absorbedToMergedId.constBegin(); ait != absorbedToMergedId.constEnd(); ++ait) {
            m_overviewDisplayModel.nodes.remove(ait.key());
        }

        // Remap segment endpoints to the merged station ID and drop duplicate freight parallel lines.
        QMap<QString, PhysicalSegment> remappedSegs;
        QHash<QString, QString> pairToBestSegId;
        QHash<QString, bool> pairIsFreight;
        for (auto sit = m_overviewDisplayModel.segments.constBegin();
             sit != m_overviewDisplayModel.segments.constEnd(); ++sit) {
            PhysicalSegment seg = sit.value();
            const bool origTouchesFreight =
                freightNodeIds.contains(seg.fromNodeId) || freightNodeIds.contains(seg.toNodeId);
            const QString newFrom = absorbedToMergedId.value(seg.fromNodeId, seg.fromNodeId);
            const QString newTo = absorbedToMergedId.value(seg.toNodeId, seg.toNodeId);
            if (newFrom == newTo) continue;

            seg.fromNodeId = newFrom;
            seg.toNodeId = newTo;
            const QString a = (newFrom < newTo) ? newFrom : newTo;
            const QString b = (newFrom < newTo) ? newTo : newFrom;
            const QString pairKey = a + QLatin1Char('|') + b;

            const bool remapped = (newFrom != sit.value().fromNodeId) || (newTo != sit.value().toNodeId);
            if (remapped && pairToBestSegId.contains(pairKey)) {
                if (pairIsFreight.value(pairKey) && !origTouchesFreight) {
                    remappedSegs.remove(pairToBestSegId.value(pairKey));
                    remappedSegs.insert(seg.id, seg);
                    pairToBestSegId.insert(pairKey, seg.id);
                    pairIsFreight.insert(pairKey, false);
                }
                continue;
            }
            remappedSegs.insert(seg.id, seg);
            if (!pairToBestSegId.contains(pairKey) || (pairIsFreight.value(pairKey) && !origTouchesFreight)) {
                pairToBestSegId.insert(pairKey, seg.id);
                pairIsFreight.insert(pairKey, origTouchesFreight);
            }
        }
        m_overviewDisplayModel.segments = std::move(remappedSegs);
    }

    if (!m_overviewDisplayModel.mapInfo.isValid() && !m_layoutLib.stations.isEmpty()) {
        const double pad = 1200.0;
        m_overviewDisplayModel.mapInfo.minX = minX - pad;
        m_overviewDisplayModel.mapInfo.maxX = maxX + pad;
        m_overviewDisplayModel.mapInfo.minY = minY - pad;
        m_overviewDisplayModel.mapInfo.maxY = maxY + pad;
        m_overviewDisplayModel.mapInfo.widthM =
            std::max(2000.0, m_overviewDisplayModel.mapInfo.maxX - m_overviewDisplayModel.mapInfo.minX);
        m_overviewDisplayModel.mapInfo.heightM =
            std::max(2000.0, m_overviewDisplayModel.mapInfo.maxY - m_overviewDisplayModel.mapInfo.minY);
    }

    m_overviewMap->setModel(&m_overviewDisplayModel);
}

QString TimetableTab::findStationIdByName(const QString& stName) const {
    auto norm = [](QString s) -> QString {
        s = s.trimmed();
        if (s.endsWith(QStringLiteral("站")) && s.size() > 1) s.chop(1);
        return s;
    };
    const QString trimmed = stName.trimmed();
    const QString normed = norm(trimmed);

    // 1. Exact match in scanned station layouts
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        if (it.value().name.trimmed() == trimmed) return it.key();
    }
    // 2. Exact match in merged layout source names (preserves source rawId for passenger/freight pooling)
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        const StationLayout& sl = it.value();
        if (!sl.isMerged()) continue;
        const int n = std::min(sl.mergedSourceIds.size(), sl.mergedSourceNames.size());
        for (int i = 0; i < n; ++i) {
            if (sl.mergedSourceNames[i].trimmed() == trimmed) return sl.mergedSourceIds[i];
        }
    }
    // 3. Normalized match in scanned station layouts and merged source names
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        if (norm(it.value().name) == normed) return it.key();
    }
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        const StationLayout& sl = it.value();
        if (!sl.isMerged()) continue;
        const int n = std::min(sl.mergedSourceIds.size(), sl.mergedSourceNames.size());
        for (int i = 0; i < n; ++i) {
            if (norm(sl.mergedSourceNames[i]) == normed) return sl.mergedSourceIds[i];
        }
    }
    // 4. Exact / normalized match in original project map nodes
    for (auto it = m_projectModel.nodes.constBegin(); it != m_projectModel.nodes.constEnd(); ++it) {
        if (it.value().name.trimmed() == trimmed) return it.key();
    }
    for (auto it = m_projectModel.nodes.constBegin(); it != m_projectModel.nodes.constEnd(); ++it) {
        if (norm(it.value().name) == normed) return it.key();
    }
    return {};
}

void TimetableTab::updateOverviewMapColors() {
    QHash<QString, QColor> colors;
    for (auto it = m_overviewDisplayModel.nodes.constBegin(); it != m_overviewDisplayModel.nodes.constEnd(); ++it) {
        if (it.value().isWaypoint) continue;
        colors.insert(it.key(), QColor(QStringLiteral("#64748B")));  // Default slate gray
    }
    for (auto it = m_stationResults.constBegin(); it != m_stationResults.constEnd(); ++it) {
        if (!m_overviewDisplayModel.nodes.contains(it.key())) continue;
        const StationScheduleCache& c = it.value();
        switch (c.status) {
            case StationScheduleStatus::SolvedClean:
                colors.insert(it.key(), QColor(QStringLiteral("#16A34A")));  // Green
                break;
            case StationScheduleStatus::SolvedWarning:
                colors.insert(it.key(), QColor(QStringLiteral("#D97706")));  // Amber
                break;
            case StationScheduleStatus::ConflictOrMissing:
                colors.insert(it.key(), QColor(QStringLiteral("#DC2626")));  // Red
                break;
            case StationScheduleStatus::Untouched:
            default:
                colors.insert(it.key(), QColor(QStringLiteral("#64748B")));  // Gray
                break;
        }
    }
    m_overviewMap->setStationStatusColors(colors);
}

void TimetableTab::onRefreshLinesClicked() {
    reloadProjectDataFromFile();
    refreshConfiguredLines(false);
}

void TimetableTab::refreshConfiguredLines(bool silentIfMissing) {
    m_lineList->clear();
    m_loadedLines.clear();

    const MultiLineScheduleLoadResult res =
        loadScheduleLinesFromImportConfig(m_config.gameVersion, m_importCfg, &m_projectModel);

    if (!res.listFilePath.isEmpty()) {
        m_lineSourceLabel->setText(
            tpft::i18n::tr("列表文件：%1", "List file: %1").arg(QFileInfo(res.listFilePath).fileName()));
        m_lineSourceLabel->setToolTip(QDir::toNativeSeparators(res.listFilePath));
    } else {
        m_lineSourceLabel->setText(
            tpft::i18n::tr("列表文件：未配置（请先在「时刻表导入」设置工作目录与 *_list.xlsx）",
                           "List file: Not configured (set the working directory and *_list.xlsx in Timetable Import first)"));
    }

    if (!res.ok) {
        m_lineCountLabel->setText(tpft::i18n::tr("已读取到数据的线路（0 条）：", "Loaded lines (0):"));
        m_ovSummaryLabel->setText(res.errorMessage);
        m_ovSummaryLabel->setStyleSheet(QStringLiteral(
            "color: #B45309; font-size: 12px; border: none; background: transparent;"));
        if (!silentIfMissing) {
            QMessageBox::information(this, tpft::i18n::tr("未读取到线路列表", "Could Not Load Line List"), res.errorMessage);
        }
        return;
    }

    m_loadedLines = res.lines;
    QSet<QString> uniqueStations;
    int totalGroups = 0;
    for (int i = 0; i < m_loadedLines.size(); ++i) {
        const auto& ln = m_loadedLines[i];
        totalGroups += ln.trainGroupCount;
        for (const QString& sn : ln.stationNames) uniqueStations.insert(sn);

        auto* item = new QListWidgetItem(
            tpft::i18n::tr("%1   (%2 站 · %3 班次)", "%1   (%2 stations · %3 services)")
                .arg(ln.lineName).arg(ln.stopCount).arg(ln.trainGroupCount),
            m_lineList);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        item->setData(Qt::UserRole, i);
        if (!ln.sourceSummary.isEmpty()) {
            item->setToolTip(tpft::i18n::tr("来源：%1\n经由车站：%2", "Source: %1\nStations: %2")
                                 .arg(ln.sourceSummary, ln.stationNames.join(tpft::i18n::tr("、", ", "))));
        }
    }

    m_lineCountLabel->setText(
        tpft::i18n::tr("已读取到数据的线路（%1 条 · %2 班次 · 涉及 %3 站）：",
                       "Loaded lines (%1 lines · %2 services · %3 stations):")
            .arg(m_loadedLines.size())
            .arg(totalGroups)
            .arg(uniqueStations.size()));

    if (m_loadedLines.isEmpty()) {
        m_ovSummaryLabel->setText(
            tpft::i18n::tr("已读取列表文件，但未解析到包含有效时刻表的线路数据。请检查 *_list.xlsx 指向的文件与工作表。",
                           "The list file was loaded, but no lines with valid timetable data were found. Check the files and worksheets referenced by *_list.xlsx."));
        m_ovSummaryLabel->setStyleSheet(QStringLiteral(
            "color: #B45309; font-size: 12px; border: none; background: transparent;"));
    } else {
        m_ovSummaryLabel->setText(
            tpft::i18n::tr("已就绪：勾选要排站台的线路后，点击「开始排站台（全图车站）」。",
                           "Ready. Select the lines to schedule, then click \"Assign Platforms (All Stations)\"."));
        m_ovSummaryLabel->setStyleSheet(QStringLiteral(
            "color: #334155; font-size: 12px; border: none; background: transparent;"));
    }
}

void TimetableTab::onSolveAllStationsClicked() {
    if (m_loadedLines.isEmpty()) {
        refreshConfiguredLines(false);
        if (m_loadedLines.isEmpty()) return;
    }

    // 1. Collect all visits grouped by station name from checked lines
    QHash<QString, QVector<TimetableTrainVisit>> visitsByStationName;
    int selectedLineCount = 0;
    for (int i = 0; i < m_lineList->count(); ++i) {
        auto* it = m_lineList->item(i);
        if (!it || it->checkState() != Qt::Checked) continue;
        const int idx = it->data(Qt::UserRole).toInt();
        if (idx < 0 || idx >= m_loadedLines.size()) continue;
        ++selectedLineCount;
        const auto& ln = m_loadedLines[idx];
        for (auto vit = ln.visitsByStation.constBegin(); vit != ln.visitsByStation.constEnd(); ++vit) {
            visitsByStationName[vit.key()].append(vit.value());
        }
    }

    if (selectedLineCount == 0 || visitsByStationName.isEmpty()) {
        QMessageBox::information(this, tpft::i18n::tr("未勾选线路", "No Lines Selected"),
                                 tpft::i18n::tr("请先在右侧列表中勾选至少 1 条有数据的线路。",
                                                "Select at least one line with timetable data from the list on the right."));
        return;
    }

    const int throatOccSec = m_ovThroatOccCombo->currentData().toInt();
    const int passDepOccSec = m_ovPassDepOccCombo->currentData().toInt();
    const int throatMarginSec = m_ovThroatMarginCheck->isChecked()
        ? m_ovThroatMarginCombo->currentData().toInt()
        : 0;
    const int headwaySec = m_ovHeadwayCombo->currentData().toInt();
    const bool leftHand = isLeftHandRunning();

    m_stationResults.clear();

    int cleanCount = 0;
    int warnCount = 0;
    int conflictCount = 0;
    QStringList unmatchedNames;

    // Each absorbed station retains its timetable identity while sharing the
    // merged layout's platform solver, throat conflict matrix and playback.
    QMap<QString, QString> absorbedToMergedId;
    for (auto layoutIt = m_layoutLib.stations.constBegin();
         layoutIt != m_layoutLib.stations.constEnd(); ++layoutIt) {
        const StationLayout& st = layoutIt.value();
        if (!st.isMerged()) continue;
        for (const QString& srcId : st.mergedSourceIds) {
            absorbedToMergedId.insert(srcId, st.stationId);
        }
    }

    QSet<QString> waypointNames;
    for (auto nit = m_projectModel.nodes.constBegin(); nit != m_projectModel.nodes.constEnd(); ++nit) {
        if (nit.value().isWaypoint && !nit.value().name.trimmed().isEmpty()) {
            waypointNames.insert(nit.value().name.trimmed());
        }
    }

    QMap<QString, QVector<TimetableTrainVisit>> visitsByLayoutId;
    QMap<QString, QString> stationNamesByLayoutId;
    for (auto it = visitsByStationName.constBegin(); it != visitsByStationName.constEnd(); ++it) {
        const QString& stName = it.key();
        // Skip # waypoint nodes (e.g. 常淮线路所): waypoints have no platforms to schedule.
        if (waypointNames.contains(stName.trimmed())) {
            continue;
        }
        const QString rawId = findStationIdByName(stName);
        if (rawId.isEmpty()) {
            unmatchedNames.push_back(stName);
            continue;
        }

        const auto mergedIt = absorbedToMergedId.constFind(rawId);
        const bool absorbed = mergedIt != absorbedToMergedId.constEnd();
        const QString targetLayoutId = absorbed ? mergedIt.value() : rawId;
        stationNamesByLayoutId.insert(targetLayoutId, stName);

        auto& groupedVisits = visitsByLayoutId[targetLayoutId];
        if (absorbed) {
            groupedVisits.reserve(groupedVisits.size() + it.value().size());
            for (const TimetableTrainVisit& sourceVisit : it.value()) {
                TimetableTrainVisit visit = sourceVisit;
                visit.targetStationId = rawId;
                groupedVisits.push_back(std::move(visit));
            }
        } else {
            groupedVisits += it.value();
        }
    }

    // Solve each active layout exactly once, including all absorbed sources.
    for (auto it = visitsByLayoutId.constBegin(); it != visitsByLayoutId.constEnd(); ++it) {
        const QString& stationId = it.key();

        StationScheduleCache cache;
        cache.stationId = stationId;
        cache.stationName = m_layoutLib.stations.contains(stationId)
            ? m_layoutLib.stations.value(stationId).name
            : stationNamesByLayoutId.value(stationId);
        cache.visits = it.value();

        if (!m_layoutLib.stations.contains(stationId)) {
            cache.hasLayout = false;
            cache.status = StationScheduleStatus::ConflictOrMissing;
            cache.errorMessage = tpft::i18n::tr("项目尚未导入「%1」的站场扫描结构（请先在「站场结构」页导入）。",
                                                "Missing Station Yard: The scanned yard layout for \"%1\" has not been imported. Import it in the Station Yard tab first.")
                                     .arg(cache.stationName);
            ++conflictCount;
            m_stationResults.insert(stationId, std::move(cache));
            continue;
        }

        cache.hasLayout = true;
        cache.layout = m_layoutLib.stations.value(stationId);
        cache.tracks = extractStationTracks(cache.layout);

        // Map timetable prev/next station names (including skipped non-stop stations, modular hub
        // siblings, and multi-yard hubs like Zhenjiang) to physically connected exits via Col-6 NamedCorridor.
        QStringList corrErrs;
        resolveVisitCorridorsViaNetwork(m_layoutLib, stationId, cache.tracks, &cache.visits,
                                        leftHand, &m_projectModel, &corrErrs);
        if (!corrErrs.isEmpty()) {
            cache.status = StationScheduleStatus::ConflictOrMissing;
            cache.errorMessage = corrErrs.join(QStringLiteral("\n"));
            ++conflictCount;
            m_stationResults.insert(stationId, cache);
            continue;
        }

        const auto trajHints = buildSegmentExitHints(cache.layout, m_projectModel.segments, leftHand);
        const auto* trajHintsPtr = trajHints.isEmpty() ? nullptr : &trajHints;
        const auto rulesIt = m_stationRules.constFind(stationId);
        const StationScheduleRules* rulesPtr = (rulesIt != m_stationRules.constEnd()) ? &rulesIt.value() : nullptr;

        QString solveErr;
        if (!solveStationPlatforms(cache.layout, cache.tracks, &cache.visits,
                                   headwaySec, throatOccSec, throatMarginSec,
                                   &cache.stats, &solveErr, leftHand, trajHintsPtr, rulesPtr, passDepOccSec)) {
            cache.status = StationScheduleStatus::ConflictOrMissing;
            cache.errorMessage = solveErr;
            ++conflictCount;
        } else {
            cache.events = buildChronologicalEvents(cache.layout, cache.tracks, cache.visits,
                                                    cache.stats.effectiveThroatOccSec,
                                                    cache.stats.effectiveThroatMarginSec,
                                                    leftHand, trajHintsPtr, passDepOccSec);
            cache.clusters = buildEventClusters(cache.events);
            cache.trainColors = buildTrainColorMap(cache.visits, cache.stats.effectiveThroatOccSec);

            const bool hasCompression = !cache.stats.compressionNotes.isEmpty();
            if (cache.stats.throatConflictCount > 0) {
                cache.status = StationScheduleStatus::ConflictOrMissing;
                ++conflictCount;
            } else if (cache.stats.timetableExitConflictCount > 0 || hasCompression) {
                cache.status = StationScheduleStatus::SolvedWarning;
                ++warnCount;
            } else {
                cache.status = StationScheduleStatus::SolvedClean;
                ++cleanCount;
            }
        }
        m_stationResults.insert(stationId, std::move(cache));
    }

    // Mirror solved and failed hub results onto the original overview nodes.
    // Count each joint solve once, independently of the number of map aliases.
    const qsizetype solvedLayoutCount = m_stationResults.size();
    for (auto aliasIt = absorbedToMergedId.constBegin();
         aliasIt != absorbedToMergedId.constEnd(); ++aliasIt) {
        const QString& srcId = aliasIt.key();
        const QString& mergedId = aliasIt.value();
        if (srcId == mergedId || !m_stationResults.contains(mergedId)) continue;
        const StationScheduleCache mergedCache = m_stationResults.value(mergedId);
        m_stationResults.insert(srcId, mergedCache);
    }

    updateOverviewMapColors();

    QString summary = tpft::i18n::tr(
        "排站台完成（共 %1 座车站）：● 零冲突 %2 站 | ● 警告/借道 %3 站 | ● 冲突/缺站场 %4 站。\n"
        "请点击左侧地图上的站点进入单站详细股道与进路动态视图。",
        "Platform assignment complete (%1 stations): ● Conflict-free: %2 | ● Warnings/Detours: %3 | ● Conflicts/Missing Station Yard: %4.\n"
        "Click a station on the map on the left to view its tracks and animated train routes.")
        .arg(solvedLayoutCount)
        .arg(cleanCount)
        .arg(warnCount)
        .arg(conflictCount);
    if (!unmatchedNames.isEmpty()) {
        summary += tpft::i18n::tr("\n（未在地图匹配到车站：%1）", "\n(Stations not found on the map: %1)")
                       .arg(unmatchedNames.join(tpft::i18n::tr("、", ", ")));
    }
    m_ovSummaryLabel->setText(summary);
    m_ovSummaryLabel->setStyleSheet(
        conflictCount == 0
            ? QStringLiteral("color: #047857; font-size: 12px; font-weight: bold; border: none; background: transparent;")
            : QStringLiteral("color: #B91C1C; font-size: 12px; font-weight: bold; border: none; background: transparent;"));
    persistGlobalScheduleCache();
}

void TimetableTab::onCheckWaypointsClicked() {
    persistSchedulerPrefs();
    const QString prefix = QStringLiteral("#");
    const double mergeRadiusM = (m_config.waypointMergeRadiusM > 0.5) ? m_config.waypointMergeRadiusM : 15.0;

    QString sourceDesc;
    SaveMapData mapData;
    const QString savPath = !m_importCfg.tpf2SavePath.isEmpty() ? m_importCfg.tpf2SavePath : m_config.saveFilePath;
    if (!savPath.isEmpty() && QFileInfo::exists(savPath)) {
        mapData = loadSaveMapData(savPath);
        if (mapData.ok) {
            sourceDesc = tpft::i18n::tr("关联存档：%1", "Linked save game: %1").arg(QFileInfo(savPath).fileName());
        }
    }
    if (!mapData.ok) {
        mapData.ok = true;
        mapData.nodes = m_projectModel.nodes;
        sourceDesc = tpft::i18n::tr("当前项目已导入路网节点（未读取到外部存档）",
                                    "Network nodes imported into the current project (no external save game loaded)");
    }

    const WaypointFilterReport rep = filterAndMergeSaveWaypoints(&mapData, prefix, mergeRadiusM);

    // Collect non-station names appearing in configured timetable lines (e.g. "常淮线路所")
    QSet<QString> timetableExtraNames;
    for (const auto& ln : m_loadedLines) {
        for (const QString& sn : ln.stationNames) {
            if (findStationIdByName(sn).isEmpty()) {
                timetableExtraNames.insert(sn.trimmed());
            }
        }
    }

    QSet<QString> mergedWpNames;
    for (const auto& g : rep.mergedGroups) {
        mergedWpNames.insert(g.displayName.trimmed());
    }

    QStringList lines;
    lines << tpft::i18n::tr("【路径点前缀识别与合并检查报告】",
                            "[Waypoint Prefix Detection and Merge Report]");
    lines << tpft::i18n::tr("数据来源：%1", "Data source: %1").arg(sourceDesc);
    lines << tpft::i18n::tr("识别前缀：%1  |  同名上下行合并阈值：%2 m",
                            "Prefix: %1  |  Merge distance for same-name waypoints in opposite directions: %2 m")
                 .arg(prefix.isEmpty() ? tpft::i18n::tr("（空，识别全部路径点）", "(empty, detect all waypoints)")
                                       : tpft::i18n::tr("「%1」", "\"%1\"").arg(prefix))
                 .arg(mergeRadiusM, 0, 'f', 1);
    lines << tpft::i18n::tr("原始路径点总数：%1  |  已识别合并为：%2 个逻辑路径点  |  忽略无前缀：%3 个",
                            "Original waypoints: %1  |  Logical waypoints after merging: %2  |  Ignored without prefix: %3")
                 .arg(rep.totalRawWaypoints)
                 .arg(rep.mergedGroups.size())
                 .arg(rep.ignoredNoPrefixCount);
    lines << QString();

    lines << tpft::i18n::tr("一、已识别路径点（去掉前缀后）：", "1. Detected waypoints (prefix removed):");
    if (rep.mergedGroups.isEmpty()) {
        lines << tpft::i18n::tr("  （未找到以当前前缀开头的路径点；请确认游戏内路径点命名是否以「%1」开头）",
                                "  (No waypoints found with the current prefix. Check that waypoint names in the game start with \"%1\".)")
                     .arg(prefix);
    } else {
        for (const auto& g : rep.mergedGroups) {
            if (g.rawNodeIds.size() >= 2) {
                lines << tpft::i18n::tr("  ✓ %1  [已合并 %2 个上下行点，间距 %3 m]  原始ID: %4",
                                        "  ✓ %1  [Merged %2 waypoints for both directions, %3 m apart]  Original IDs: %4")
                             .arg(g.displayName)
                             .arg(g.rawNodeIds.size())
                             .arg(g.maxPairDistM, 0, 'f', 1)
                             .arg(g.rawNodeIds.join(QStringLiteral(", ")));
            } else {
                lines << tpft::i18n::tr("  • %1  [单侧独立路径点]  原始ID: %2",
                                        "  • %1  [Single-direction waypoint]  Original ID: %2")
                             .arg(g.displayName, g.rawNodeIds.join(QStringLiteral(", ")));
            }
        }
    }

    if (!rep.ignoredSampleNames.isEmpty()) {
        lines << QString();
        lines << tpft::i18n::tr("二、已自动忽略的无前缀路径点示例（共 %1 个）：",
                                "2. Examples of automatically ignored waypoints without the prefix (%1 total):")
                     .arg(rep.ignoredNoPrefixCount);
        lines << QStringLiteral("  %1").arg(rep.ignoredSampleNames.join(tpft::i18n::tr("、", ", ")));
    }

    if (!timetableExtraNames.isEmpty()) {
        lines << QString();
        lines << tpft::i18n::tr("三、时刻表中的非站场控制点/线路所核对：",
                                "3. Timetable check for control points and junctions outside station yards:");
        QStringList sortedExtra = timetableExtraNames.values();
        std::sort(sortedExtra.begin(), sortedExtra.end());
        for (const QString& nm : sortedExtra) {
            if (mergedWpNames.contains(nm)) {
                lines << tpft::i18n::tr("  ✓ %1：已在路径点中匹配到对应合并节点",
                                        "  ✓ %1: Matching merged waypoint found").arg(nm);
            } else {
                lines << tpft::i18n::tr("  ✗ %1：未在带前缀「%2」的路径点中找到（请在游戏内将该线路所上下行路径点命名为「%2%1」）",
                                        "  ✗ %1: No matching waypoint with the prefix \"%2\". Name the waypoints for both directions at this junction \"%2%1\" in the game.")
                             .arg(nm, prefix);
            }
        }
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tpft::i18n::tr("路径点识别与合并检查", "Waypoint Detection and Merge Check"));
    dlg.resize(640, 440);
    auto* lay = new QVBoxLayout(&dlg);
    auto* txt = new QPlainTextEdit(&dlg);
    txt->setReadOnly(true);
    txt->setPlainText(lines.join(QLatin1Char('\n')));
    lay->addWidget(txt, 1);
    auto* closeBtn = new QPushButton(tpft::i18n::tr("关闭", "Close"), &dlg);
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    lay->addWidget(closeBtn, 0, Qt::AlignRight);
    dlg.exec();
}

void TimetableTab::onOverviewStationClicked(const QString& stationId) {
    openStationDetail(stationId);
}

void TimetableTab::openStationDetail(const QString& requestedStationId) {
    stopAutoPlay();
    m_animTimer->stop();
    updatePlayPauseBtnUi();

    // Overview nodes retain absorbed source IDs. Resolve them to the active
    // merged layout so every source opens the same joint scheduling playback.
    QString effectiveStationId = requestedStationId;
    if (!m_layoutLib.stations.contains(effectiveStationId)) {
        for (auto layoutIt = m_layoutLib.stations.constBegin();
             layoutIt != m_layoutLib.stations.constEnd(); ++layoutIt) {
            const StationLayout& st = layoutIt.value();
            if (st.isMerged() && st.mergedSourceIds.contains(requestedStationId)) {
                effectiveStationId = st.stationId;
                break;
            }
        }
    }
    const QString& stationId = effectiveStationId;

    const QString nodeName = m_overviewDisplayModel.nodes.contains(requestedStationId)
        ? m_overviewDisplayModel.nodes.value(requestedStationId).name
        : requestedStationId;

    if (!m_layoutLib.stations.contains(stationId)) {
        QMessageBox::information(
            this, tpft::i18n::tr("缺少站场结构", "Missing Station Yard"),
            tpft::i18n::tr("车站「%1」尚未导入站场结构，无法进入单站股道与咽喉动态视图。\n"
                           "请先在「站场结构」页签导入该站数据。",
                           "The yard layout for \"%1\" has not been imported. The animated track and station throat view is unavailable.\n"
                           "Import this station's data in the Station Yard tab first.")
                .arg(nodeName));
        return;
    }

    m_activeStationId = stationId;
    m_activeLayout = m_layoutLib.stations.value(stationId);
    m_activeStationName = m_activeLayout.name;
    m_activeTracks = extractStationTracks(m_activeLayout);
    m_hasActiveLayout = true;

    m_detailStationLabel->setText(tpft::i18n::tr("【%1】", "[%1]").arg(m_activeStationName));
    m_lastSolveStats = {};
    m_canvas->showSkeletons({});
    m_canvas->setStationLayout(m_activeLayout);
    m_canvas->setTrajectoryExitHints(buildSegmentExitHints(m_activeLayout, m_projectModel.segments, isLeftHandRunning()));
    syncParamsFromOverviewToDetail();
    refreshStationRulesUiState();

    if (m_stationResults.contains(stationId)) {
        StationScheduleCache& c = m_stationResults[stationId];
        ensureStationCachePlaybackData(c);
        m_visits = c.visits;
        m_events = c.events;
        m_clusters = c.clusters;
        m_trainColors = c.trainColors;
        m_lastSolveStats = c.stats;
        m_canvas->showSkeletons({});

        if (!c.errorMessage.isEmpty() && m_events.isEmpty()) {
            const QString errorSummary = c.errorMessage.contains(QLatin1Char('\n'))
                ? tpft::i18n::tr("本站排站台异常：\n%1", "Solve Failed:\n%1").arg(c.errorMessage)
                : tpft::i18n::tr("本站排站台异常：%1", "Solve Failed: %1").arg(c.errorMessage);
            setSummaryStatus(errorSummary, true, c.errorMessage);
            m_canvas->setTimetableData({}, {}, {});
            m_timelineBar->setTimelineData({}, {}, {});
            m_trainTree->clear();
        } else {
            const int throatMarginSec = currentThroatMarginSec();
            const QString marginBrief = (throatMarginSec > 0)
                ? tpft::i18n::tr("余量%1s", "%1 s margin").arg(throatMarginSec)
                : tpft::i18n::tr("无余量", "No margin");
            QString summary =
                tpft::i18n::tr("%1(%2) | %3车次(%4班·%5块) | 占%6股道 | 侧向过岔:%7 | 咽喉冲突:%8",
                               "%1 (%2) | %3 trains (%4 services · %5 clusters) | Tracks used: %6 | Diverging switches: %7 | Throat conflicts: %8")
                    .arg(m_activeStationName, marginBrief)
                    .arg(m_trainColors.size())
                    .arg(m_visits.size())
                    .arg(m_clusters.size())
                    .arg(c.stats.usedTrackCount)
                    .arg(c.stats.totalDivergingSwitches)
                    .arg(c.stats.throatConflictCount);
            if (c.stats.detourRouteCount > 0) {
                summary += tpft::i18n::tr(" | 平行避让:%1", " | Parallel detours: %1").arg(c.stats.detourRouteCount);
            }
            if (!c.stats.compressionNotes.isEmpty()) {
                summary += tpft::i18n::tr(" | 弹性压缩:%1项", " | Compression Notes: %1").arg(c.stats.compressionNotes.size());
            }
            if (c.stats.timetableExitConflictCount > 0) {
                summary += tpft::i18n::tr(" | ⚠同口冲突:%1", " | ⚠ Same-exit conflicts: %1").arg(c.stats.timetableExitConflictCount);
            }
            QStringList tips = c.stats.conflictDetails;
            tips.append(c.stats.compressionNotes);
            const bool hasConflict = c.stats.throatConflictCount > 0
                                     || c.stats.timetableExitConflictCount > 0;
            setSummaryStatus(summary, hasConflict, tips.join(QLatin1Char('\n')));
            if (!hasConflict) {
                const QString tooltip = c.stats.compressionNotes.isEmpty()
                    ? tpft::i18n::tr("全部进出站进路零物理冲突。", "All arrival and departure routes are free of physical conflicts.")
                    : c.stats.compressionNotes.join(QLatin1Char('\n'));
                m_summaryLabel->setToolTip(
                    QStringLiteral("%1\n%2").arg(summary, tooltip).toHtmlEscaped());
            }

            m_canvas->setTimetableData(m_visits, m_events, m_trainColors);
            m_timelineBar->setTimelineData(m_events, m_clusters, m_trainColors);
            rebuildTrainTree();
            if (!m_clusters.isEmpty()) {
                startClusterPlayback(0, true);
            }
        }
    } else {
        m_visits.clear();
        m_events.clear();
        m_clusters.clear();
        m_trainColors.clear();
        m_lastSolveStats = PlatformSolveStats{};
        m_canvas->setTimetableData({}, {}, {});
        m_timelineBar->setTimelineData({}, {}, {});
        m_trainTree->clear();
        setSummaryStatus(
            tpft::i18n::tr("「%1」当前暂无排站台车次（可返回全图排站台，或点左侧「单选时刻表(.xlsx)」单独测试）。",
                           "No trains have been assigned platforms at \"%1\". Return to the map to assign platforms for all stations, or click \"Select Timetable (.xlsx)\" on the left to test this station.")
                .arg(m_activeStationName));
    }

    m_stack->setCurrentIndex(1);
}

void TimetableTab::setSummaryStatus(const QString& text, bool isError,
                                    const QString& fullDetails) {
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    normalized.replace(QChar(0x2028), QLatin1Char('\n'));
    normalized.replace(QChar(0x2029), QLatin1Char('\n'));

    const bool multiLine = normalized.contains(QLatin1Char('\n'));
    m_lastErrorDetails.clear();
    if (isError || multiLine) {
        m_lastErrorDetails = fullDetails.isEmpty() ? text : fullDetails;
    }

    const bool showDetails = !m_lastErrorDetails.isEmpty() && (isError || multiLine);
    m_errorDetailBtn->setVisible(showDetails);

    m_summaryLabel->setTextFormat(Qt::PlainText);
    m_summaryLabel->setWordWrap(false);
    m_summaryLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_summaryLabel->setStyleSheet(
        isError
            ? QStringLiteral("color: #dc2626; font-size: 12px; font-weight: bold;")
            : QStringLiteral("color: #475569; font-size: 12px; font-weight: bold;"));

    QString summary = normalized;
    if (multiLine) {
        const QStringList lines = normalized.split(QLatin1Char('\n'));
        QString firstLine = lines.first().trimmed();
        if (firstLine.isEmpty()) {
            firstLine = tpft::i18n::tr("排站台异常", "Solve Failed");
        }

        qsizetype errorCount = 0;
        for (qsizetype i = 1; i < lines.size(); ++i) {
            if (!lines.at(i).trimmed().isEmpty()) {
                ++errorCount;
            }
        }
        if (errorCount == 0) {
            errorCount = 1;
        }

        summary = firstLine
                  + tpft::i18n::tr("（共 %1 条异常，点击右侧「查看报错详情」）",
                                   " (Errors: %1. Click \"Conflict Details\" on the right.)")
                        .arg(errorCount);
    }

    // Keep both the label and its tooltip independent of the full error list.
    const int availableWidth = m_summaryLabel->contentsRect().width();
    const int elideWidth = availableWidth > 0 ? availableWidth : 640;
    m_summaryLabel->setText(
        m_summaryLabel->fontMetrics().elidedText(summary, Qt::ElideRight, elideWidth));
    m_summaryLabel->setToolTip(summary.toHtmlEscaped());
}

void TimetableTab::showErrorDetailsDialog() {
    if (m_lastErrorDetails.isEmpty()) {
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tpft::i18n::tr("排站台报错详情", "Conflict Details"));
    dialog.setModal(true);
    dialog.resize(680, 420);

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    auto* detailsEdit = new QPlainTextEdit(&dialog);
    detailsEdit->setReadOnly(true);
    detailsEdit->setUndoRedoEnabled(false);
    detailsEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
    detailsEdit->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    detailsEdit->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    detailsEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    detailsEdit->setPlainText(m_lastErrorDetails);
    layout->addWidget(detailsEdit, 1);

    auto* buttonRow = new QHBoxLayout();
    auto* copyBtn = new QPushButton(tpft::i18n::tr("复制全部", "Copy All"), &dialog);
    auto* closeBtn = new QPushButton(tpft::i18n::tr("关闭", "Close"), &dialog);
    copyBtn->setMinimumHeight(28);
    closeBtn->setMinimumHeight(28);
    closeBtn->setDefault(true);
    buttonRow->addWidget(copyBtn);
    buttonRow->addStretch(1);
    buttonRow->addWidget(closeBtn);
    layout->addLayout(buttonRow);

    connect(copyBtn, &QPushButton::clicked, &dialog, [detailsEdit]() {
        QApplication::clipboard()->setText(detailsEdit->toPlainText());
    });
    connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);

    dialog.exec();
}

void TimetableTab::onBackToOverviewClicked() {
    stopAutoPlay();
    m_animTimer->stop();
    updateOverviewMapColors();
    m_stack->setCurrentIndex(0);
}

void TimetableTab::onSelectXlsxClicked() {
    const QString initialDir =
        !m_xlsxPath.isEmpty()
            ? QFileInfo(m_xlsxPath).absolutePath()
            : (!m_importCfg.workDir.isEmpty() ? m_importCfg.workDir
                                              : (!m_config.projectFilePath.isEmpty()
                                                     ? QFileInfo(m_config.projectFilePath).absolutePath()
                                                     : QDir::currentPath()));
    const QString path = QFileDialog::getOpenFileName(
        this, tpft::i18n::tr("选择时刻表 Excel 文件", "Select Timetable Excel File"), initialDir,
        tpft::i18n::tr("Excel 时刻表 (*.xlsx)", "Excel Timetables (*.xlsx)"));
    if (path.isEmpty()) return;
    loadXlsxAndSolve(path, false);
}

void TimetableTab::loadXlsxAndSolve(const QString& path, bool silentIfMissing) {
    stopAutoPlay();
    QVector<TimetableTrainVisit> visits;
    QString err;
    if (!loadNanjingTimetableFromXlsx(path, &visits, &err)) {
        if (!silentIfMissing) {
            QMessageBox::warning(this, tpft::i18n::tr("读取时刻表失败", "Failed to Load Timetable"), err);
        }
        return;
    }
    m_xlsxPath = path;
    m_visits = std::move(visits);
    onResolveClicked();
}

void TimetableTab::onResolveClicked() {
    stopAutoPlay();
    m_animTimer->stop();
    if (!m_hasActiveLayout) {
        QMessageBox::information(this, tpft::i18n::tr("提示", "Notice"),
                                 tpft::i18n::tr("请先从全图选择一座已导入站场结构的车站。", "Please select a station with an imported yard layout from the map first."));
        return;
    }
    if (m_visits.isEmpty()) {
        QMessageBox::information(this, tpft::i18n::tr("提示", "Notice"),
                                 tpft::i18n::tr("当前车站暂无待排车次（可返回全图执行排站台，或点「单选时刻表(.xlsx)」测试）。", "No trains to schedule at this station (return to map to solve all stations, or click Single Timetable (.xlsx))."));
        return;
    }

    const bool leftHand = isLeftHandRunning();
    if (m_canvas) m_canvas->setLeftHandRunning(leftHand);
    if (!m_activeStationId.isEmpty() && m_layoutLib.stations.contains(m_activeStationId)) {
        QStringList corrErrs;
        resolveVisitCorridorsViaNetwork(m_layoutLib, m_activeStationId, m_activeTracks, &m_visits,
                                        leftHand, &m_projectModel, &corrErrs);
        if (!corrErrs.isEmpty()) {
            const QString errText = tpft::i18n::tr("排站台失败（第6列线路匹配异常）：\n%1", "Platform solve failed (Column 6 corridor mismatch):\n%1")
                                        .arg(corrErrs.join(QLatin1Char('\n')));
            setSummaryStatus(errText, true, errText);
            return;
        }
    }

    const auto trajHints = buildSegmentExitHints(m_activeLayout, m_projectModel.segments, leftHand);
    const auto* trajHintsPtr = trajHints.isEmpty() ? nullptr : &trajHints;
    if (m_canvas) m_canvas->setTrajectoryExitHints(trajHints);
    const auto rulesIt = m_stationRules.constFind(m_activeStationId);
    const StationScheduleRules* rulesPtr = (rulesIt != m_stationRules.constEnd()) ? &rulesIt.value() : nullptr;

    const int throatOccSec = m_throatOccCombo->currentData().toInt();
    const int passDepOccSec = m_passDepOccCombo->currentData().toInt();
    const int throatMarginSec = currentThroatMarginSec();
    const int headwaySec = m_headwayCombo->currentData().toInt();
    PlatformSolveStats stats;
    QString solveErr;
    if (!solveStationPlatforms(m_activeLayout, m_activeTracks, &m_visits,
                               headwaySec, throatOccSec, throatMarginSec, &stats, &solveErr,
                               leftHand, trajHintsPtr, rulesPtr, passDepOccSec)) {
        const QString errorSummary = solveErr.contains(QLatin1Char('\n'))
            ? tpft::i18n::tr("排站台失败：\n%1", "Platform solve failed:\n%1").arg(solveErr)
            : tpft::i18n::tr("排站台失败：%1", "Platform solve failed: %1").arg(solveErr);
        setSummaryStatus(errorSummary, true, solveErr);
        if (!m_activeStationId.isEmpty()) {
            StationScheduleCache c;
            c.stationId = m_activeStationId;
            c.stationName = m_activeStationName;
            c.hasLayout = true;
            c.layout = m_activeLayout;
            c.tracks = m_activeTracks;
            c.visits = m_visits;
            c.status = StationScheduleStatus::ConflictOrMissing;
            c.errorMessage = solveErr;
            for (const auto& id : m_activeLayout.mergedSourceIds) m_stationResults.insert(id, c);
        m_stationResults.insert(m_activeStationId, std::move(c));
            updateOverviewMapColors();
        }
        if (solveErr.count(QLatin1Char('\n')) >= 8) {
            showErrorDetailsDialog();
        } else {
            QMessageBox::warning(this, tpft::i18n::tr("排站台失败", "Platform Solve Failed"), solveErr);
        }
        return;
    }
    m_lastSolveStats = stats;
    m_canvas->showSkeletons({});
    m_events = buildChronologicalEvents(m_activeLayout, m_activeTracks, m_visits,
                                        stats.effectiveThroatOccSec, stats.effectiveThroatMarginSec,
                                        leftHand, trajHintsPtr, passDepOccSec);
    m_clusters = buildEventClusters(m_events);
    m_trainColors = buildTrainColorMap(m_visits, stats.effectiveThroatOccSec);

    if (!m_activeStationId.isEmpty()) {
        StationScheduleCache c;
        c.stationId = m_activeStationId;
        c.stationName = m_activeStationName;
        c.hasLayout = true;
        c.layout = m_activeLayout;
        c.tracks = m_activeTracks;
        c.visits = m_visits;
        c.events = m_events;
        c.clusters = m_clusters;
        c.trainColors = m_trainColors;
        c.stats = stats;
        if (stats.throatConflictCount > 0) {
            c.status = StationScheduleStatus::ConflictOrMissing;
        } else if (stats.timetableExitConflictCount > 0 || !stats.compressionNotes.isEmpty()) {
            c.status = StationScheduleStatus::SolvedWarning;
        } else {
            c.status = StationScheduleStatus::SolvedClean;
        }
        for (const auto& id : m_activeLayout.mergedSourceIds) m_stationResults.insert(id, c);
        m_stationResults.insert(m_activeStationId, std::move(c));
        updateOverviewMapColors();
        persistGlobalScheduleCache();
    }

    const int uniqueTrains = m_trainColors.size();
    const QString marginBrief = (stats.effectiveThroatMarginSec > 0)
                                    ? tpft::i18n::tr("余量%1s", "%1 s margin").arg(stats.effectiveThroatMarginSec)
                                    : tpft::i18n::tr("无余量", "No margin");
    QString summary =
        tpft::i18n::tr("%1(%2) | %3车次(%4班·%5块) | 占%6股道 | 侧向过岔:%7 | 咽喉冲突:%8", "%1 (%2) | %3 trains (%4 services · %5 blocks) | %6 tracks | Diverging: %7 | Throat conflicts: %8")
            .arg(m_activeStationName, marginBrief)
            .arg(uniqueTrains)
            .arg(m_visits.size())
            .arg(m_clusters.size())
            .arg(stats.usedTrackCount)
            .arg(stats.totalDivergingSwitches)
            .arg(stats.throatConflictCount);
    if (stats.detourRouteCount > 0) {
        summary += tpft::i18n::tr(" | 平行避让:%1", " | Detours: %1").arg(stats.detourRouteCount);
    }
    if (!stats.compressionNotes.isEmpty()) {
        summary += tpft::i18n::tr(" | 弹性压缩:%1项", " | Compression: %1").arg(stats.compressionNotes.size());
    }
    if (stats.timetableExitConflictCount > 0) {
        summary += tpft::i18n::tr(" | ⚠时刻表同口冲突:%1", " | ⚠ Same-exit conflicts: %1").arg(stats.timetableExitConflictCount);
    }
    QStringList tips = stats.conflictDetails;
    tips.append(stats.compressionNotes);
    const bool hasConflict = stats.throatConflictCount > 0
                             || stats.timetableExitConflictCount > 0;
    setSummaryStatus(summary, hasConflict, tips.join(QLatin1Char('\n')));
    if (!hasConflict) {
        const QString tooltip = stats.compressionNotes.isEmpty()
            ? tpft::i18n::tr("全部进出站进路零物理冲突，均采用顺直低道岔路径。", "All arrival and departure routes have zero physical conflicts.")
            : stats.compressionNotes.join(QLatin1Char('\n'));
        m_summaryLabel->setToolTip(
            QStringLiteral("%1\n%2").arg(summary, tooltip).toHtmlEscaped());
    }

    m_canvas->setTimetableData(m_visits, m_events, m_trainColors);
    m_timelineBar->setTimelineData(m_events, m_clusters, m_trainColors);
    rebuildTrainTree();

    if (!m_clusters.isEmpty()) {
        startClusterPlayback(0, true);
    }
}

void TimetableTab::rebuildTrainTree() {
    m_trainTree->blockSignals(true);
    m_trainTree->clear();
    m_eventToTreeItem.clear();

    // Map visitIndex -> (arrEventIndex, depEventIndex)
    QHash<int, int> visitArrEv;
    QHash<int, int> visitDepEv;
    for (int ei = 0; ei < m_events.size(); ++ei) {
        if (m_events[ei].isArrival) {
            visitArrEv.insert(m_events[ei].visitIndex, ei);
        } else {
            visitDepEv.insert(m_events[ei].visitIndex, ei);
        }
    }

    // Group visit indices by trainName
    QHash<QString, QVector<int>> visitsByTrain;
    for (int vi = 0; vi < m_visits.size(); ++vi) {
        visitsByTrain[m_visits[vi].trainName].push_back(vi);
    }

    const QStringList sortedNames = sortedUniqueTrainNames(m_visits);
    QFont headerFont = m_trainTree->font();
    headerFont.setBold(true);

    const StationScheduleRules activeRules = m_stationRules.value(m_activeStationId);
    for (const QString& trainName : sortedNames) {
        QVector<int> visitIndices = visitsByTrain.value(trainName);
        std::sort(visitIndices.begin(), visitIndices.end(), [&](int a, int b) {
            return m_visits[a].arrSec < m_visits[b].arrSec;
        });

        const QColor col = m_trainColors.value(trainName, QColor(QStringLiteral("#2563eb")));
        QStringList tracksList;
        QSet<int> trackSeen;
        bool anyLocked = false;
        QString corridorStr;
        QString routeStr;
        for (int vi : visitIndices) {
            const auto& v = m_visits[vi];
            const bool isLocked = activeRules.lockedVisitTracks.contains(makeVisitLockKey(v));
            if (isLocked) anyLocked = true;
            if (!trackSeen.contains(v.assignedTrack)) {
                trackSeen.insert(v.assignedTrack);
                QString tkLbl = v.assignedTrack > 0
                                    ? (v.isPassThrough ? tpft::i18n::tr("%1站台(通过)", "Platform %1 (Pass)").arg(trackDisplayNumber(v.assignedTrack))
                                                       : tpft::i18n::tr("%1站台", "Platform %1").arg(trackDisplayNumber(v.assignedTrack)))
                                    : tpft::i18n::tr("%1道通过", "Track %1 (Pass)").arg(trackDisplayNumber(v.assignedTrack));
                if (isLocked) tkLbl = QStringLiteral("🔒 ") + tkLbl;
                tracksList.push_back(tkLbl);
            }
            if (corridorStr.isEmpty()) {
                const QString ac = v.effectiveArrCorridor();
                const QString dc = v.effectiveDepCorridor();
                corridorStr = (ac == dc || dc.isEmpty()) ? ac : QStringLiteral("%1→%2").arg(ac, dc);
            }
            if (routeStr.isEmpty()) routeStr = v.rawRoute;
        }
        Q_UNUSED(anyLocked);

        auto* parentItem = new QTreeWidgetItem(m_trainTree);
        parentItem->setFlags(Qt::ItemIsEnabled);  // Group header: visible & expandable, not selectable
        parentItem->setIcon(0, makeColorSwatchIcon(col, 12, false));
        parentItem->setText(0, trainName);
        parentItem->setFont(0, headerFont);

        if (visitIndices.size() == 1) {
            const auto& v0 = m_visits[visitIndices.front()];
            if (v0.isPassThrough) {
                parentItem->setText(1, tpft::i18n::tr("正线通过", "Pass-through"));
            } else {
                const int dur = v0.durSec;
                parentItem->setText(1, tpft::i18n::tr("停%1:%2", "Dwell %1:%2")
                                           .arg(dur / 60)
                                           .arg(dur % 60, 2, 10, QLatin1Char('0')));
            }
        } else {
            parentItem->setText(1, tpft::i18n::tr("%1次折返", "%1 turns")
                                       .arg(visitIndices.size()));
        }
        parentItem->setText(2, tracksList.join(QLatin1Char('/')));
        parentItem->setText(3, corridorStr);
        parentItem->setText(4, routeStr);
        parentItem->setToolTip(4, routeStr);

        const QColor headerBg = tintTowardWhite(col, 0.90);
        for (int c = 0; c < 5; ++c) {
            parentItem->setBackground(c, QBrush(headerBg));
            if (c > 0) parentItem->setForeground(c, QColor(71, 85, 105));
        }

        const bool multiVisit = (visitIndices.size() > 1);
        for (int vOrd = 0; vOrd < visitIndices.size(); ++vOrd) {
            const int vi = visitIndices[vOrd];
            const int arrEvIdx = visitArrEv.value(vi, -1);
            const int depEvIdx = visitDepEv.value(vi, -1);
            const bool mergePassThrough = m_visits[vi].isPassThrough &&
                                          arrEvIdx >= 0 && arrEvIdx < m_events.size() &&
                                          depEvIdx >= 0 && depEvIdx < m_events.size();
            const int pairEvents[2] = {arrEvIdx, depEvIdx};
            const int rowCount = mergePassThrough ? 1 : 2;
            for (int kind = 0; kind < rowCount; ++kind) {
                const int evIdx = pairEvents[kind];
                if (evIdx < 0 || evIdx >= m_events.size()) continue;
                const auto& ev = m_events[evIdx];

                auto* child = new QTreeWidgetItem(parentItem);
                child->setData(0, Qt::UserRole, evIdx);
                child->setIcon(0, makeColorSwatchIcon(col, 10, true));

                QString actionLbl = mergePassThrough
                                        ? tpft::i18n::tr("⇄ 通过", "⇄ Pass")
                                        : (ev.isArrival ? tpft::i18n::tr("◀ 到达", "◀ Arr") : tpft::i18n::tr("出发 ▶", "Dep ▶"));
                if (multiVisit) {
                    actionLbl += QStringLiteral(" (%1)").arg(vOrd + 1);
                }
                child->setText(0, actionLbl);
                QFont af = child->font(0);
                af.setBold(true);
                child->setFont(0, af);
                child->setForeground(0, col.darker(115));

                child->setText(1, formatCyclicSec(ev.timeSec));
                child->setFont(1, theme::tabularFont());
                const bool vLocked = activeRules.lockedVisitTracks.contains(makeVisitLockKey(m_visits[vi]));
                const QString tkStr = ev.trackIdx > 0 ? tpft::i18n::tr("%1站台", "Platform %1").arg(trackDisplayNumber(ev.trackIdx))
                                                      : tpft::i18n::tr("%1道通过", "Track %1 (Pass)").arg(trackDisplayNumber(ev.trackIdx));
                child->setText(2, vLocked ? (QStringLiteral("🔒 ") + tkStr) : tkStr);
                if (vLocked) {
                    QFont lf = child->font(2);
                    lf.setBold(true);
                    child->setFont(2, lf);
                    child->setForeground(2, QColor(37, 99, 235));
                }
                child->setToolTip(2, tpft::i18n::tr("双击或右键可手动更改股道并锁定（实时复检冲突）", "Double-click or right-click to change and lock track (live conflict re-check)"));

                QString corridorText = ev.corridor;
                bool hasCrossingConflict = ev.hasCrossingConflict;
                bool hasTimetableExitConflict = ev.hasTimetableExitConflict;
                QVector<int> overlapIndices;

                if (mergePassThrough) {
                    const auto& arrEv = m_events[arrEvIdx];
                    const auto& depEv = m_events[depEvIdx];
                    if (arrEv.corridor != depEv.corridor && !depEv.corridor.isEmpty()) {
                        corridorText = QStringLiteral("%1→%2").arg(arrEv.corridor, depEv.corridor);
                    }

                    hasCrossingConflict = arrEv.hasCrossingConflict || depEv.hasCrossingConflict;
                    hasTimetableExitConflict = arrEv.hasTimetableExitConflict ||
                                               depEv.hasTimetableExitConflict;

                    // Preserve arrival-first ordering and exclude both halves of this visit.
                    const auto appendOverlaps = [&](const auto& indices) {
                        for (int oj : indices) {
                            if (oj == arrEvIdx || oj == depEvIdx) continue;
                            if (oj < 0 || oj >= m_events.size()) continue;
                            if (!overlapIndices.contains(oj)) {
                                overlapIndices.push_back(oj);
                            }
                        }
                    };
                    appendOverlaps(arrEv.overlappingEventIndices);
                    appendOverlaps(depEv.overlappingEventIndices);
                } else {
                    for (int oj : ev.overlappingEventIndices) {
                        if (oj >= 0 && oj < m_events.size()) {
                            overlapIndices.push_back(oj);
                        }
                    }
                }
                child->setText(3, corridorText);

                // Preserve conflict indicators even when merging removes all self-overlaps.
                const bool hasConflict = hasCrossingConflict || hasTimetableExitConflict;
                if (overlapIndices.isEmpty() && !(mergePassThrough && hasConflict)) {
                    child->setText(4, tpft::i18n::tr("单独进出", "Isolated"));
                    child->setToolTip(4, tpft::i18n::tr("此时刻前后无其他重合进出事件", "No overlapping throat events around this timestamp"));
                    child->setForeground(4, QColor(100, 116, 139));
                } else {
                    QStringList ovList;
                    for (int oj : overlapIndices) {
                        const auto& oev = m_events[oj];
                        ovList.push_back(QStringLiteral("%1%2(%3)")
                                             .arg(oev.trainName,
                                                  oev.isArrival ? tpft::i18n::tr("进", " Arr ") : tpft::i18n::tr("出", " Dep "),
                                                  formatCyclicSec(oev.timeSec)));
                    }
                    QString text = ovList.join(QStringLiteral(" · "));
                    if (hasConflict) {
                        const QString conflictLabel = hasCrossingConflict
                                                          ? tpft::i18n::tr("⚠进路冲突", "⚠ Route conflict")
                                                          : tpft::i18n::tr("⚠同口冲突", "⚠ Exit conflict");
                        text = text.isEmpty() ? conflictLabel
                                              : conflictLabel + QStringLiteral(" | ") + text;
                        child->setForeground(4, QColor(theme::data::kConflict));
                    } else {
                        child->setForeground(4, QColor(180, 83, 9));
                    }
                    child->setText(4, text);
                    child->setToolTip(4, text);
                }

                m_eventToTreeItem.insert(evIdx, child);
                if (mergePassThrough) {
                    // Either playback event must select the same pass-through row.
                    m_eventToTreeItem.insert(depEvIdx, child);
                }
            }
        }
        parentItem->setExpanded(true);
    }

    m_trainTree->blockSignals(false);
}

int TimetableTab::findClusterForEvent(int eventIdx) const {
    for (int ci = 0; ci < m_clusters.size(); ++ci) {
        for (const auto& item : m_clusters[ci].items) {
            if (item.eventIndex == eventIdx) return ci;
        }
    }
    return -1;
}

int TimetableTab::currentThroatMarginSec() const {
    if (!m_throatMarginCheck || !m_throatMarginCombo || !m_throatMarginCheck->isChecked()) {
        return 0;
    }
    return std::max(0, m_throatMarginCombo->currentData().toInt());
}

void TimetableTab::syncTreeSelection(int focusedEventIdx) {
    m_trainTree->blockSignals(true);
    m_trainTree->clearSelection();
    if (focusedEventIdx >= 0) {
        if (QTreeWidgetItem* item = m_eventToTreeItem.value(focusedEventIdx, nullptr)) {
            item->setSelected(true);
            m_trainTree->setCurrentItem(item);
            m_trainTree->scrollToItem(item, QAbstractItemView::EnsureVisible);
        }
    }
    m_trainTree->blockSignals(false);
}

void TimetableTab::startClusterPlayback(int clusterIdx, bool startAnim) {
    if (clusterIdx < 0 || clusterIdx >= m_clusters.size()) return;
    syncTreeSelection(-1);
    activateSlice(buildClusterSlice(m_clusters[clusterIdx]), startAnim);
}

void TimetableTab::startFocusedEventPlayback(int eventIdx, bool startAnim) {
    if (eventIdx < 0 || eventIdx >= m_events.size()) return;
    stopAutoPlay();
    const int parentCl = findClusterForEvent(eventIdx);
    syncTreeSelection(eventIdx);
    activateSlice(buildFocusedEventSlice(m_events, eventIdx, parentCl), startAnim);
}

void TimetableTab::activateSlice(const PlaybackSlice& slice, bool startAnim) {
    m_activeSlice = slice;
    m_simTimeSec = slice.startSec;
    m_holdElapsedMs = 0.0;

    m_timelineBar->setActiveSlice(m_activeSlice);
    m_timelineBar->setCurrentSimTime(m_simTimeSec);
    m_canvas->setPlaybackSlice(m_activeSlice, m_simTimeSec);
    updateHud();
    updateDetailCard();

    if (startAnim || m_autoPlayActive) {
        m_tickClock.restart();
        if (!m_animTimer->isActive()) m_animTimer->start();
    } else {
        m_animTimer->stop();
    }
    updatePlayPauseBtnUi();
}

void TimetableTab::updateHud() {
    const QString clockStr = formatCyclicDoubleSec(m_simTimeSec);
    QString modeTag;
    if (m_activeSlice.items.isEmpty()) {
        modeTag = tpft::i18n::tr("空闲时刻浏览", "Idle Time Browse");
    } else if (m_activeSlice.isFocusedEvent && m_activeSlice.focusedEventIndex >= 0 &&
               m_activeSlice.focusedEventIndex < m_events.size()) {
        const auto& fev = m_events[m_activeSlice.focusedEventIndex];
        const QColor fc = m_trainColors.value(fev.trainName, QColor(QStringLiteral("#38bdf8")));
        modeTag = tpft::i18n::tr("聚焦重合回放: %1 %2 %3 (%4 ~ %5)", "Focused Playback: %1 %2 %3 (%4 ~ %5)")
                      .arg(htmlColorDot(fc), fev.trainName,
                           fev.isArrival ? tpft::i18n::tr("◀到达", "◀Arr") : tpft::i18n::tr("出发▶", "Dep▶"),
                           formatCyclicDoubleSec(m_activeSlice.startSec),
                           formatCyclicDoubleSec(m_activeSlice.endSec));
    } else {
        modeTag = tpft::i18n::tr("事件块 [%1/%2] %3 ~ %4 (%5 事件)", "Event Block [%1/%2] %3 ~ %4 (%5 events)")
                      .arg(m_activeSlice.clusterIndex + 1)
                      .arg(m_clusters.size())
                      .arg(formatCyclicDoubleSec(m_activeSlice.startSec),
                           formatCyclicDoubleSec(m_activeSlice.endSec))
                      .arg(m_activeSlice.items.size());
    }

    QStringList movingHtml;
    for (const auto& item : m_activeSlice.items) {
        if (m_simTimeSec >= item.startSec - 1e-6 && m_simTimeSec <= item.endSec + 1e-6 &&
            item.eventIndex >= 0 && item.eventIndex < m_events.size()) {
            const auto& ev = m_events[item.eventIndex];
            const QColor c = m_trainColors.value(ev.trainName, QColor(QStringLiteral("#38bdf8")));
            const bool inMargin = ev.isArrival
                                      ? (m_simTimeSec > item.nominalSec + 1e-6)
                                      : (m_simTimeSec < item.nominalSec - 1e-6);
            const QString stateTag = inMargin
                                         ? (ev.isArrival ? tpft::i18n::tr("·余量", "·margin") : tpft::i18n::tr("·预锁", "·prelock"))
                                         : QString();
            movingHtml.push_back(tpft::i18n::tr("%1 %2%3(%4道%5)", "%1 %2 %3 (Tk %4%5)")
                                     .arg(htmlColorDot(c), ev.trainName,
                                          ev.isArrival ? tpft::i18n::tr("进", "Arr") : tpft::i18n::tr("出", "Dep"))
                                     .arg(trackDisplayNumber(ev.trackIdx))
                                     .arg(stateTag));
        }
    }
    const QString movingStr =
        movingHtml.isEmpty() ? tpft::i18n::tr("咽喉空闲", "Throat idle") : movingHtml.join(QStringLiteral(" &nbsp; "));
    const QString conflictWarn =
        m_activeSlice.hasCrossingConflict ? tpft::i18n::tr(" &nbsp;|&nbsp; <span style=\"color:#fca5a5;\">⚠ 含咽喉交叉</span>", " &nbsp;|&nbsp; <span style=\"color:#fca5a5;\">⚠ Throat Crossing</span>")
                                          : QString();

    const QString hudHtml =
        tpft::i18n::tr("⏱ %1 &nbsp;|&nbsp; %2 &nbsp;|&nbsp; 咽喉动态: %3%4", "⏱ %1 &nbsp;|&nbsp; %2 &nbsp;|&nbsp; Throat: %3%4")
            .arg(clockStr, modeTag, movingStr, conflictWarn);
    if (hudHtml != m_lastHudText) {
        m_lastHudText = hudHtml;
        m_hudLabel->setText(hudHtml);
    }
}

void TimetableTab::updateDetailCard() {
    const QString clockStr = formatCyclicDoubleSec(m_simTimeSec);
    if (m_activeSlice.items.isEmpty()) {
        const double tMod = normalizeMod3600(m_simTimeSec);
        QStringList parkedHtml;
        for (const auto& v : m_visits) {
            const double d = normalizeMod3600(tMod - static_cast<double>(v.arrSec));
            if (d > 0.0 && d < static_cast<double>(v.durSec)) {
                const QColor c = m_trainColors.value(v.trainName, QColor(QStringLiteral("#2563eb")));
                parkedHtml.push_back(tpft::i18n::tr("%1 %2道:%3(%4)", "%1 Tk %2: %3 (%4)")
                                         .arg(htmlColorDot(c))
                                         .arg(trackDisplayNumber(v.assignedTrack))
                                         .arg(v.trainName, formatVisitSpan(v)));
            }
        }
        m_detailLabel->setText(
            tpft::i18n::tr("<b>时刻 %1（咽喉空闲）</b><br>当前在站列车：%2", "<b>Time %1 (Throat Idle)</b><br>Trains at station: %2")
                .arg(clockStr,
                     parkedHtml.isEmpty() ? tpft::i18n::tr("无在站列车", "None") : parkedHtml.join(QStringLiteral(" · "))));
        return;
    }

    QStringList seqLines;
    for (const auto& item : m_activeSlice.items) {
        if (item.eventIndex < 0 || item.eventIndex >= m_events.size()) continue;
        const auto& ev = m_events[item.eventIndex];
        const QColor c = m_trainColors.value(ev.trainName, QColor(QStringLiteral("#2563eb")));
        const bool isFocus = (m_activeSlice.isFocusedEvent && item.eventIndex == m_activeSlice.focusedEventIndex);
        const QString star = isFocus ? QStringLiteral("<b>★ ") : QString();
        const QString starEnd = isFocus ? QStringLiteral("</b>") : QString();
        seqLines.push_back(tpft::i18n::tr("%1%2 %3 %4 %5 (%6道 · %7)%8", "%1%2 %3 %4 %5 (Tk %6 · %7)%8")
                               .arg(star,
                                    htmlColorDot(c),
                                    formatCyclicSec(ev.timeSec),
                                    ev.isArrival ? tpft::i18n::tr("◀ 进站", "◀ Arr") : tpft::i18n::tr("出站 ▶", "Dep ▶"),
                                    ev.trainName)
                               .arg(trackDisplayNumber(ev.trackIdx))
                               .arg(ev.corridor, starEnd));
    }

    if (m_activeSlice.isFocusedEvent && m_activeSlice.focusedEventIndex >= 0 &&
        m_activeSlice.focusedEventIndex < m_events.size()) {
        const auto& fev = m_events[m_activeSlice.focusedEventIndex];
        const auto& v = m_visits[fev.visitIndex];
        const QColor fc = m_trainColors.value(v.trainName, QColor(QStringLiteral("#2563eb")));
        const ThroatRouteResult arrR = m_canvas->routeInfo(v.assignedTrack, v.effectiveArrCorridor(), true, v.arrRouteRank);
        const ThroatRouteResult depR = m_canvas->routeInfo(v.assignedTrack, v.effectiveDepCorridor(), false, v.depRouteRank);
        auto fmtSw = [](const ThroatRouteResult& r, bool isDet) -> QString {
            QString s = (r.divergingSwitchCount == 0)
                            ? tpft::i18n::tr("直通0岔", "Direct 0-sw")
                            : tpft::i18n::tr("侧向%1岔", "%1 div-sw").arg(r.divergingSwitchCount);
            if (isDet) s += tpft::i18n::tr("(避让)", "(Detour)");
            return s;
        };

        m_detailLabel->setText(
            tpft::i18n::tr("%1 <b>%2</b>（<b>%3道</b> · %4）<br>"
                           "本班次：到达 <b>%5</b> → 停靠 %6:%7 → 出发 <b>%8</b>（进:%9 / 出:%10）<br>"
                           "本段重合回放（%11 ~ %12，共 %13 个事件）：<br>%14",
                           "%1 <b>%2</b> (<b>Track %3</b> · %4)<br>"
                           "Service: Arr <b>%5</b> → Dwell %6:%7 → Dep <b>%8</b> (Arr:%9 / Dep:%10)<br>"
                           "Overlap window (%11 ~ %12, %13 events):<br>%14")
                .arg(htmlColorDot(fc), v.trainName)
                .arg(trackDisplayNumber(v.assignedTrack))
                .arg(v.rawRoute, formatCyclicSec(v.arrSec))
                .arg(v.durSec / 60)
                .arg(v.durSec % 60, 2, 10, QLatin1Char('0'))
                .arg(formatCyclicSec(v.depSec), fmtSw(arrR, v.arrIsDetour), fmtSw(depR, v.depIsDetour),
                     formatCyclicDoubleSec(m_activeSlice.startSec),
                     formatCyclicDoubleSec(m_activeSlice.endSec))
                .arg(m_activeSlice.items.size())
                .arg(seqLines.join(QStringLiteral("<br>"))));
    } else {
        m_detailLabel->setText(
            tpft::i18n::tr("<b>事件块 #%1</b> · %2~%3 · %4 事件 · %5<br>%6", "<b>Block #%1</b> · %2~%3 · %4 events · %5<br>%6")
                .arg(m_activeSlice.clusterIndex + 1)
                .arg(formatCyclicDoubleSec(m_activeSlice.startSec),
                     formatCyclicDoubleSec(m_activeSlice.endSec))
                .arg(m_activeSlice.items.size())
                .arg(m_activeSlice.hasCrossingConflict ? tpft::i18n::tr("<span style=\"color:#dc2626;\">⚠ 含交叉</span>", "<span style=\"color:#dc2626;\">⚠ Crossing</span>")
                                                       : tpft::i18n::tr("<span style=\"color:#059669;\">零交叉 ✓</span>", "<span style=\"color:#059669;\">0 Crossings ✓</span>"),
                     seqLines.join(QStringLiteral("<br>"))));
    }
}

void TimetableTab::onTimelineClusterClicked(int clusterIndex) {
    stopAutoPlay();
    startClusterPlayback(clusterIndex, true);
}

void TimetableTab::onTimelineTimeScrubbed(double cyclicSec) {
    stopAutoPlay();
    m_animTimer->stop();
    updatePlayPauseBtnUi();

    // 1. If scrubbing within the currently active slice (including a focused train slice), stay inside it
    double unwrapped = 0.0;
    if (!m_activeSlice.items.isEmpty() &&
        tryUnwrapIntoRange(cyclicSec, m_activeSlice.startSec, m_activeSlice.endSec, &unwrapped)) {
        m_simTimeSec = unwrapped;
        m_timelineBar->setCurrentSimTime(m_simTimeSec);
        m_canvas->setSimTime(m_simTimeSec);
        updateHud();
        return;
    }

    // 2. Otherwise check if cyclicSec lands inside any merged cluster block
    for (int ci = 0; ci < m_clusters.size(); ++ci) {
        if (tryUnwrapIntoRange(cyclicSec, m_clusters[ci].startSec, m_clusters[ci].endSec, &unwrapped)) {
            syncTreeSelection(-1);
            m_activeSlice = buildClusterSlice(m_clusters[ci]);
            m_simTimeSec = unwrapped;
            m_timelineBar->setActiveSlice(m_activeSlice);
            m_timelineBar->setCurrentSimTime(m_simTimeSec);
            m_canvas->setPlaybackSlice(m_activeSlice, m_simTimeSec);
            updateHud();
            updateDetailCard();
            return;
        }
    }

    // 3. Quiet empty gap: show static parked trains at this exact minute
    syncTreeSelection(-1);
    PlaybackSlice quiet;
    quiet.startSec = normalizeMod3600(cyclicSec);
    quiet.endSec = quiet.startSec;
    m_activeSlice = quiet;
    m_simTimeSec = quiet.startSec;
    m_timelineBar->setActiveSlice(m_activeSlice);
    m_timelineBar->setCurrentSimTime(m_simTimeSec);
    m_canvas->setPlaybackSlice(m_activeSlice, m_simTimeSec);
    updateHud();
    updateDetailCard();
}

void TimetableTab::onTrainTreeItemClicked(QTreeWidgetItem* item, int /*column*/) {
    if (!item || !item->parent()) return;  // Only child arrival/departure rows trigger focused playback
    const QVariant eventIdVar = item->data(0, Qt::UserRole);
    if (!eventIdVar.isValid()) return;
    startFocusedEventPlayback(eventIdVar.toInt(), true);
}

void TimetableTab::onVisualScaleChanged() {
    m_canvas->setVisualScale(m_yStretchSpin->value(), m_compressSpin->value());
}

void TimetableTab::onPrevClusterClicked() {
    if (m_clusters.isEmpty()) return;
    const int cur = (m_activeSlice.clusterIndex >= 0) ? m_activeSlice.clusterIndex : 0;
    const int prev = (cur <= 0) ? (m_clusters.size() - 1) : (cur - 1);
    startClusterPlayback(prev, true);
}

void TimetableTab::onNextClusterClicked() {
    if (m_clusters.isEmpty()) return;
    const int cur = (m_activeSlice.clusterIndex >= 0) ? m_activeSlice.clusterIndex : -1;
    const int next = (cur + 1) % m_clusters.size();
    startClusterPlayback(next, true);
}

void TimetableTab::onReplaySliceClicked() {
    if (m_activeSlice.items.isEmpty()) {
        if (!m_clusters.isEmpty()) startClusterPlayback(0, true);
        return;
    }
    m_simTimeSec = m_activeSlice.startSec;
    m_holdElapsedMs = 0.0;
    m_timelineBar->setCurrentSimTime(m_simTimeSec);
    m_canvas->setSimTime(m_simTimeSec);
    updateHud();
    m_tickClock.restart();
    if (!m_animTimer->isActive()) m_animTimer->start();
    updatePlayPauseBtnUi();
}

void TimetableTab::updatePlayPauseBtnUi() {
    if (!m_playBtn) return;
    const bool playing = m_animTimer && m_animTimer->isActive();
    if (playing) {
        m_playBtn->setIcon(theme::makeIcon(theme::IconKind::Pause, QColor(Qt::white)));
        m_playBtn->setText(tpft::i18n::tr("暂停", "Pause"));
        m_playBtn->setStyleSheet(
            QStringLiteral("QPushButton { background-color: #d97706; color: white; font-weight: bold; "
                           "padding: 4px 10px; border-radius: 4px; }"
                           "QPushButton:hover { background-color: #b45309; }"));
    } else {
        m_playBtn->setIcon(theme::makeIcon(theme::IconKind::Play, QColor(Qt::white)));
        m_playBtn->setText(tpft::i18n::tr("播放", "Play"));
        m_playBtn->setStyleSheet(
            QStringLiteral("QPushButton { background-color: #059669; color: white; font-weight: bold; "
                           "padding: 4px 10px; border-radius: 4px; }"
                           "QPushButton:hover { background-color: #047857; }"));
    }
}

void TimetableTab::onPlayPauseClicked() {
    if (m_clusters.isEmpty()) return;
    if (m_animTimer && m_animTimer->isActive()) {
        m_animTimer->stop();
        updatePlayPauseBtnUi();
        return;
    }

    if (m_activeSlice.items.isEmpty()) {
        startClusterPlayback(0, true);
        return;
    }
    if (m_simTimeSec >= m_activeSlice.endSec - 1e-3) {
        if (m_autoPlayActive) {
            onNextClusterClicked();
        } else {
            onReplaySliceClicked();
        }
        return;
    }
    m_tickClock.restart();
    m_animTimer->start();
    updatePlayPauseBtnUi();
}

void TimetableTab::onAutoPlayToggled(bool checked) {
    m_autoPlayActive = checked;
    if (m_autoPlayBtn) {
        m_autoPlayBtn->setText(checked ? tpft::i18n::tr("● 自动播放: 开", "● Auto-Play: On")
                                       : tpft::i18n::tr("自动播放: 关", "Auto-Play: Off"));
    }
    if (checked && !m_clusters.isEmpty() && (!m_animTimer || !m_animTimer->isActive())) {
        if (m_activeSlice.items.isEmpty()) {
            startClusterPlayback(0, true);
        } else if (m_simTimeSec >= m_activeSlice.endSec - 1e-3) {
            onNextClusterClicked();
        } else {
            m_tickClock.restart();
            m_animTimer->start();
            updatePlayPauseBtnUi();
        }
    }
}

void TimetableTab::stopAutoPlay() {
    m_autoPlayActive = false;
    if (m_autoPlayBtn) {
        QSignalBlocker blk(m_autoPlayBtn);
        m_autoPlayBtn->setChecked(false);
        m_autoPlayBtn->setText(tpft::i18n::tr("自动播放: 关", "Auto-Play: Off"));
    }
}

void TimetableTab::onAnimTick() {
    if (m_activeSlice.items.isEmpty()) {
        m_animTimer->stop();
        updatePlayPauseBtnUi();
        return;
    }

    // Constant simulation speed calibrated using real elapsed dt so one event plays in m_speedCombo ms
    const double dtMs = m_tickClock.isValid()
                            ? static_cast<double>(std::clamp<qint64>(m_tickClock.restart(), 1, 100))
                            : 8.0;
    const double msPerSingleEvent = static_cast<double>(std::max(500, m_speedCombo->currentData().toInt()));
    const double baseEventSimSec = static_cast<double>(std::max(15, m_throatOccCombo->currentData().toInt()));
    const double simStepSec = baseEventSimSec * (dtMs / msPerSingleEvent);

    if (m_simTimeSec < m_activeSlice.endSec - 1e-6) {
        m_simTimeSec = std::min(m_activeSlice.endSec, m_simTimeSec + simStepSec);
        m_timelineBar->setCurrentSimTime(m_simTimeSec);
        m_canvas->setSimTime(m_simTimeSec);
        updateHud();
    } else if (m_autoPlayActive) {
        // Brief ~0.45s hold at end of each block before jumping to the next cluster block
        m_holdElapsedMs += dtMs;
        if (m_holdElapsedMs >= 450.0) {
            onNextClusterClicked();
        }
    } else {
        m_animTimer->stop();
        updatePlayPauseBtnUi();
    }
}

void TimetableTab::editThroughSettings() {
    if (!m_hasActiveLayout || m_visits.isEmpty()) return;
    stopAutoPlay();
    QDialog dlg(this);
    dlg.setWindowTitle(m_activeStationName + tpft::i18n::tr(" · 正线与通过设置", " · Mainline & Pass-Through Settings"));
    dlg.resize(1120, 760);
    auto* body = new QVBoxLayout(&dlg);
    auto* canvas = new NanjingPlaybackCanvas(&dlg);
    canvas->setViewport(new QWidget(canvas));
    canvas->setVisualScale(4.0, 0.52);
    canvas->enableTrackPicking();
    canvas->setStationLayout(m_activeLayout);
    canvas->setLeftHandRunning(isLeftHandRunning());
    const auto hints = buildSegmentExitHints(m_activeLayout, m_projectModel.segments, isLeftHandRunning());
    canvas->setTrajectoryExitHints(hints);
    body->addWidget(canvas, 3);
    auto* picker = new QHBoxLayout();
    auto* heading = new QLabel(&dlg);
    heading->setStyleSheet("font-weight:600;color:#175acb;");
    picker->addWidget(heading,1);
    auto* undo = new QPushButton(tpft::i18n::tr("还原打开时设置", "Revert to Opened"),&dlg);
    undo->setAutoDefault(false);
    auto* accept = new QPushButton(tpft::i18n::tr("确认更改", "Confirm Changes"),&dlg);
    accept->setDefault(true);
    accept->setStyleSheet("QPushButton:enabled{background:#175acb;color:white;padding:7px 16px;border-radius:5px;}");
    picker->addWidget(undo);
    picker->addWidget(accept);
    body->addLayout(picker);
    auto* tabs = new QTabWidget(&dlg);
    body->addWidget(tabs, 2);
    auto draft = m_stationRules.value(m_activeStationId);
    auto trial = m_visits;
    QStringList errors;
    resolveVisitCorridorsViaNetwork(m_layoutLib, m_activeStationId, m_activeTracks, &trial,
                                    isLeftHandRunning(), &m_projectModel, &errors);
    if (!errors.isEmpty()) { QMessageBox::warning(this, tpft::i18n::tr("线路异常", "Corridor Error"), errors.join("\n")); return; }
    auto run = [&](const StationScheduleRules& rules, PlatformSolveStats& stats, QString& err) {
        return solveStationPlatforms(m_activeLayout, m_activeTracks, &trial, m_headwayCombo->currentData().toInt(),
            m_throatOccCombo->currentData().toInt(), currentThroatMarginSec(), &stats, &err,
            isLeftHandRunning(), &hints, &rules, m_passDepOccCombo->currentData().toInt());
    };
    PlatformSolveStats automatic;
    QString err;
    if (!run({}, automatic, err)) { QMessageBox::warning(this,tpft::i18n::tr("自动识别失败", "Auto-Detection Failed"),err); return; }
    auto tracks = m_activeTracks + extractPassThroughMainlines(m_activeLayout);
    auto* status = new QLabel(&dlg);
    status->setWordWrap(true);
    body->addWidget(status);
    auto* confirm = new QCheckBox(tpft::i18n::tr("修改后默认标记为已核对 · 调整时刻保留，改建或新增走行后复核", "Mark as verified on edit · Kept on timetable edits; re-verify after yard or movement changes"), &dlg);
    confirm->setChecked(!automatic.signature.isEmpty() && draft.confirmedSignature == automatic.signature);
    body->addWidget(confirm);
    const auto original = draft;
    auto page = [&](const QString& title, const QString& tip) {
        auto* pane = new QWidget(tabs);
        auto* layout = new QVBoxLayout(pane);
        layout->addWidget(new QLabel(tip));
        auto* list = new QListWidget(pane);
        list->setStyleSheet("QListWidget::item:selected{background:#dcecff;color:#153f85;} QListWidget::item{padding-left:10px;}");
        layout->addWidget(list);
        tabs->addTab(pane,title);
        return list;
    };
    auto* main = page(tpft::i18n::tr("正线识别", "Mainline Detection"),tpft::i18n::tr("通常保留「自动」即可，支线或不贯通的方向也一样。贯通线认错时再指定股道，误认贯通时可选「无贯通正线」。", "Leave on Auto by default (including branches and non-through directions). Override only when a through mainline is misidentified, or pick No Through Mainline."));
    auto* guidance = main->parentWidget()->findChild<QLabel*>();
    guidance->setWordWrap(true);
    guidance->setText(guidance->text() + tpft::i18n::tr("\n这里只调整排台和避让偏好。固定通过股道请用「通过车设置」。", "\nThis tab adjusts mainline & crossing preferences only. Use Pass-Through Settings to fix pass-through tracks."));
    auto* directionBar = new QTabBar(tabs->widget(0));
    directionBar->setObjectName("directionBar");
    directionBar->setExpanding(false);
    directionBar->setUsesScrollButtons(true);
    static_cast<QVBoxLayout*>(tabs->widget(0)->layout())->insertWidget(0,directionBar);
    auto* special = page(tpft::i18n::tr("通过车设置", "Pass-Through Settings"),QString());
    auto* panel = tabs->widget(1);
    auto* throughLayout = static_cast<QVBoxLayout*>(panel->layout());
    auto* tip = panel->findChild<QLabel*>();
    tip->setWordWrap(true);
    auto* modes = new QButtonGroup(panel);
    auto* choices = new QHBoxLayout;
    const QStringList titles{tpft::i18n::tr("自动识别（推荐）", "Auto (Recommended)"), tpft::i18n::tr("全站指定通过股道", "Station-Wide"), tpft::i18n::tr("按走行方向分别指定", "By Movement")};
    for (int i=0; i<titles.size(); ++i) {
        auto* radio = new QRadioButton(titles[i],panel);
        modes->addButton(radio,i);
        choices->addWidget(radio);
    }
    throughLayout->insertLayout(0,choices);
    auto* global = new QListWidget(panel);
    global->setStyleSheet(special->styleSheet());
    throughLayout->addWidget(global);
    auto currentList = [&] {
        if (tabs->currentIndex()==0) return main;
        return draft.throughMode==ThroughMode::StationWide ? global : special;
    };
    const QList<QListWidget*> lists{main,global,special};
    QMap<QString,QComboBox*> edits;
    QMap<QString,QString> sides;
    bool updating = true;
    bool saved = false;
    bool valid = false;
    PlatformSolveStats preview;
    auto currentKey = [&]() {
        auto* item = currentList()->currentItem();
        return item ? item->data(Qt::UserRole).toString() : QString();
    };
    std::function<void()> refresh;
    std::function<bool()> save;
    bool loading = true;
    class RowCombo final : public QComboBox {
    public:
        std::function<void()> activate;
        void showPopup() override { activate(); QComboBox::showPopup(); }
        void focusInEvent(QFocusEvent* e) override { activate(); QComboBox::focusInEvent(e); }
    };
    auto row = [&](QListWidget* form, const QString& key, const QString& label, const QVector<int>& ids,
                   const QString& hint) {
        auto* item = new QListWidgetItem(label,form);
        item->setData(Qt::UserRole,key);
        auto* box = new RowCombo;
        box->activate = [form,item]{ form->setCurrentItem(item); };
        box->addItem(hint, 0);
        if (form == main) {
            box->addItem(tpft::i18n::tr("无贯通正线", "No Through Mainline"), QStringLiteral("none"));
            box->setItemData(1, tpft::i18n::tr("取消本方向的正线标记和额外避让，仍可接发车、换向和通过。", "Clears mainline tags and static crossing penalties for this direction while keeping normal routing, reversals, and pass-throughs."), Qt::ToolTipRole);
        }
        const int initial = (form == main ? draft.mainlineTracks : draft.throughTracks).value(key);
        for (int id : ids) {
            QString text = id > 0 ? tpft::i18n::tr("站台 %1", "Platform %1").arg(id) : tpft::i18n::tr("%1道", "Track %1").arg(trackDisplayNumber(id));
            if (id > 0 && m_activeLayout.isMerged()) for (const auto& t : tracks) if (t.trackIdx1Based == id)
                text += tpft::i18n::tr(" · %1 原 %2", " · %1 orig %2").arg(m_activeLayout.mergedSourceNames.value(
                    m_activeLayout.mergedSourceIds.indexOf(t.ownerStationId))).arg(t.rawPlatformIdx1Based);
            box->addItem(text, id);
        }
        if (box->findData(initial) < 0) box->addItem(tpft::i18n::tr("失效股道 %1 · 请重选", "Invalid Track %1 · Re-select").arg(initial), initial);
        box->setCurrentIndex(form == main && draft.noThroughMainline.contains(key) ? 1 : box->findData(initial));
        box->setProperty("label",label);
        box->setObjectName(key);
        box->setToolTip(key);
        edits.insert(key, box);
        auto* host = new QWidget;
        auto* line = new QHBoxLayout(host);
        line->setContentsMargins(0,3,8,3);
        auto* pick = new QPushButton(host);
        pick->setAutoDefault(false);
        pick->setAccessibleName(label);
        pick->setStyleSheet("background:transparent;border:0;");
        pick->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        connect(pick,&QPushButton::clicked,form,[form,item]{ form->setCurrentItem(item); });
        line->addWidget(pick,1);
        box->setMinimumWidth(250);
        line->addWidget(box);
        item->setSizeHint(QSize(0,std::max(40,box->sizeHint().height()+8)));
        form->setItemWidget(item,host);
        connect(box,&QComboBox::currentIndexChanged,&dlg,[&,box,key,form,item] {
            if (updating) return;
            form->setCurrentItem(item);
            auto& map = form == main ? draft.mainlineTracks : draft.throughTracks;
            if (form == main) {
                if (box->currentData().toString() == "none") draft.noThroughMainline.insert(key);
                else draft.noThroughMainline.remove(key);
            }
            const int t = box->currentData().toInt();
            if (t) map[key] = t; else map.remove(key);
            refresh();
        });
    };
    auto directions = automatic.mainlines;
    std::stable_sort(directions.begin(),directions.end(),[](const auto& a,const auto& b) {
        if (a.corridor != b.corridor) return a.corridor < b.corridor;
        if (a.segment != b.segment) return a.segment < b.segment;
        return a.arrival > b.arrival;
    });
    for (const auto& view : std::as_const(directions)) {
        QStringList ids;
        for (int t : view.selected) ids << trackDisplayNumber(t);
        QStringList lines;
        for (const auto& link : trial.first().lineConnections) if (link.section('|',0,0) == view.segment)
            lines << link.section('|',2) + (link.section('|',1,1).isEmpty() ? tpft::i18n::tr(" · 端点", " · Terminus") : tpft::i18n::tr(" · 途经本站", " · Through"));
        if (view.arrival) {
            const int idx = directionBar->addTab(view.corridor);
            directionBar->setTabData(idx,view.key().mid(2));
            directionBar->setTabToolTip(idx,view.segment);
        }
        row(main, view.key(), view.corridor + (view.arrival ? tpft::i18n::tr(" 进站  ", " Arr  ") : tpft::i18n::tr(" 出站  ", " Dep  ")) + lines.join(" / "),
            view.reachable, tpft::i18n::tr("自动（推荐） · %1", "Auto (Recommended) · %1").arg(ids.isEmpty() ? tpft::i18n::tr("未识别", "Unidentified") : ids.join(",")));
    }
    QVector<int> all;
    for (const auto& tk : tracks) all.append(tk.trackIdx1Based);
    for (const auto& side : {QStringLiteral("LR"),QStringLiteral("RL")}) {
        bool used = false;
        auto common = all;
        for (const auto& m : automatic.movements) if (m.side==side) {
            used = true;
            common.removeIf([&](int t){return !m.reachable.contains(t);});
        }
        if (used) row(global,side,side=="LR" ? tpft::i18n::tr("左 → 右", "Left → Right") : tpft::i18n::tr("右 → 左", "Right → Left"),common,tpft::i18n::tr("请选择通过股道（必选）", "Select pass-through track (required)"));
    }
    tabs->setTabVisible(1,!automatic.movements.isEmpty() || !draft.throughTracks.isEmpty());
    for (const auto& m : std::as_const(automatic.movements)) {
        sides.insert(m.key,m.side);
        row(special,m.key,m.label+"    "+m.line,m.reachable,tpft::i18n::tr("自动 · %1", "Auto · %1").arg(trackDisplayNumber(m.selected)));
    }
    auto changeDirection = [main,directionBar](int idx) {
        const auto group = directionBar->tabData(idx).toString();
        QListWidgetItem* first = nullptr;
        for (int i=0; i<main->count(); ++i) {
            auto* item = main->item(i);
            item->setHidden(item->data(Qt::UserRole).toString().mid(2) != group);
            if (!item->isHidden() && !first) first = item;
        }
        main->setCurrentItem(first);
    };
    connect(directionBar,&QTabBar::currentChanged,&dlg,changeDirection);
    auto showSelection = [&] {
        const auto key = currentKey();
        auto* box = edits.value(key);
        if (!box) { canvas->showSkeletons({}); heading->clear(); return; }
        heading->setText(box->property("label").toString()+"    ·    "+
            (currentList()==special && draft.throughMode==ThroughMode::Automatic ? box->itemText(0) : box->currentText()));
        QVector<MainlineView> lines;
        if (tabs->currentIndex()==0) {
            for (const auto& view : std::as_const(preview.mainlines))
                if (view.key().mid(2)==key.mid(2)) lines.append(view);
        } else if (valid) {
            QSet<QString> shown;
            for (const auto& v : std::as_const(trial)) {
                if (!v.isPassThrough) continue;
                const auto pair = (v.arrPhysicalSegmentId.isEmpty()?v.effectiveArrCorridor():v.arrPhysicalSegmentId)
                    + "|" + (v.depPhysicalSegmentId.isEmpty()?v.effectiveDepCorridor():v.depPhysicalSegmentId);
                if ((currentList()==global ? sides.value(pair) : pair)!=key) continue;
                const auto routeKey = pair+"|"+QString::number(v.assignedTrack);
                if (shown.contains(routeKey)) continue;
                shown.insert(routeKey);
                for (bool arrival : {true,false}) {
                    MainlineView line;
                    line.arrival=arrival;
                    line.manual=true;
                    line.selected.append(v.assignedTrack);
                    line.lines.append(canvas->routeInfo(v.assignedTrack,
                        arrival ? v.effectiveArrCorridor() : v.effectiveDepCorridor(), arrival,
                        arrival ? v.arrRouteRank : v.depRouteRank,
                        arrival ? v.arrPhysicalSegmentId : v.depPhysicalSegmentId).orderedScenePath);
                    lines.append(line);
                }
            }
        }
        if ((!valid || lines.isEmpty()) && box->currentData().toInt()) canvas->highlightTrack(box->currentData().toInt());
        else canvas->showSkeletons(lines);
    };
    refresh = [&] {
        updating = true;
        const bool station = draft.throughMode == ThroughMode::StationWide;
        const bool automaticMode = draft.throughMode == ThroughMode::Automatic;
        special->setVisible(!station);
        global->setVisible(station);
        tip->setText(automaticMode ? tpft::i18n::tr("无需额外配置。下方显示自动走行，点选查看实际路径。", "No setup needed. Automatic pass-through paths are listed below; click to inspect.") : station ?
            tpft::i18n::tr("请填齐当前所有通过方向。全站严格指定，未填齐前不保存。", "Fill all active pass-through sides before saving.") :
            tpft::i18n::tr("只指定需要干预的方向，其他方向自动安排。点选一行后双击图中股道。", "Override only specific movements; others stay automatic. Select a row then double-click a track."));
        for (auto it=sides.cbegin(); it!=sides.cend(); ++it) edits.value(it.key())->setVisible(!automaticMode);
        draft.trackSignature = draft.throughTracks.isEmpty() ? QString() : automatic.signature.section('/',0,0);
        draft.confirmedSignature = confirm->isChecked() ? automatic.signature : QString();
        QString error;
        preview = {};
        valid = run(draft,preview,error);
        for (int i=0; i<special->count(); ++i) {
            auto* item = special->item(i);
            const auto key = item->data(Qt::UserRole).toString();
            auto* box = edits.value(key);
            const auto label = box->property("label").toString();
            item->setText(label);
            if (automaticMode && valid) for (const auto& m : preview.movements) if (m.key == key) {
                box->setItemText(0,tpft::i18n::tr("自动 · %1", "Auto · %1").arg(trackDisplayNumber(m.selected)));
                item->setText(label + tpft::i18n::tr("     自动走行 · %1 道", "     Auto · Track %1").arg(trackDisplayNumber(m.selected)));
            }
        }
        accept->setEnabled(valid);
        status->setText(valid ? tpft::i18n::tr("试排结果    物理冲突 %1 对    同口 %2 对    待复核 %3 项    %4", "Trial: %1 physical conflicts · %2 exit conflicts · %3 review items · %4")
            .arg(preview.throatConflictCount).arg(preview.timetableExitConflictCount)
            .arg(preview.review.size()).arg(preview.conflictDetails.value(0)) : error);
        status->setToolTip((preview.review+preview.conflictDetails).join("\n"));
        updating=false;
        showSelection();
        if (!loading && valid) save();
        if (!valid) status->setText(tpft::i18n::tr("尚未保存 · ", "Not saved · ")+error);
    };
    for (auto* list : lists) {
        list->setCurrentRow(0);
        connect(list,&QListWidget::currentRowChanged,&dlg,[&] { if (!updating) showSelection(); });
    }
    connect(tabs,&QTabWidget::currentChanged,&dlg,[&] {
        if (!updating) { canvas->fitYardToView(); showSelection(); }
    });
    connect(modes,&QButtonGroup::idClicked,&dlg,[&](int id){
        if (updating || id==int(draft.throughMode)) return;
        draft.throughMode=ThroughMode(id);
        refresh();
    });
    connect(confirm,&QCheckBox::toggled,&dlg,[&] { if (!updating) refresh(); });
    connect(canvas,&NanjingPlaybackCanvas::trackPicked,&dlg,[&](int id) {
        if (currentList()==special && draft.throughMode==ThroughMode::Automatic) {
            status->setText(tpft::i18n::tr("自动模式仅供查看。请先选择全站指定或按走行方向指定。", "Auto mode is read-only. Switch to Station-Wide or By Movement first."));
            return;
        }
        auto* box=edits.value(currentKey());
        if (!box) return;
        const int idx=box->findData(id);
        if (idx<0) {status->setText(tpft::i18n::tr("所选方向不能使用该股道", "Selected direction cannot reach this track"));return;}
        box->setCurrentIndex(idx);
    });
    auto restore = [&](bool reset) {
        updating=true;
        draft=original;
        if (reset) {draft.throughMode=ThroughMode::Automatic;draft.mainlineTracks.clear();draft.noThroughMainline.clear();draft.throughTracks.clear();draft.confirmedSignature.clear();}
        modes->button(int(draft.throughMode))->setChecked(true);
        confirm->setChecked(loading || reset || draft.confirmedSignature==automatic.signature);
        for (auto it=edits.cbegin();it!=edits.cend();++it) {
            const auto& map=main->isAncestorOf(it.value()) ? draft.mainlineTracks : draft.throughTracks;
            const bool none = main->isAncestorOf(it.value()) && draft.noThroughMainline.contains(it.key());
            it.value()->setCurrentIndex(none ? it.value()->findData(QStringLiteral("none")) : it.value()->findData(map.value(it.key())));
        }
        refresh();
    };
    save = [&] {
        if (!valid) return false;
        auto rules=m_stationRules;
        if (draft.isEmpty()) rules.remove(m_activeStationId); else rules.insert(m_activeStationId,draft);
        if (draft.toJson()==m_stationRules.value(m_activeStationId).toJson()) return true;
        QString error;
        if (!saveStationScheduleRulesToProjectFile(m_config.projectFilePath,rules,&error)) {
            status->setText(error);return false;
        }
        m_stationRules=rules;
        saved=true;
        status->setText(tpft::i18n::tr("已自动保存，可继续修改。物理冲突 %1 对，同口 %2 对。", "Auto-saved. Physical conflicts: %1, Exit conflicts: %2.")
            .arg(preview.throatConflictCount).arg(preview.timetableExitConflictCount));
        return true;
    };
    connect(undo,&QPushButton::clicked,&dlg,[&] {restore(false);});
    connect(accept,&QPushButton::clicked,&dlg,[&] {save();});
    auto* bar=new QHBoxLayout();
    body->addLayout(bar);
    auto button = [&](const QString& name, auto fn) {
        auto* btn=new QPushButton(name,&dlg);
        btn->setAutoDefault(false);
        bar->addWidget(btn);
        connect(btn,&QPushButton::clicked,&dlg,fn);
    };
    button(tpft::i18n::tr("恢复全自动", "Reset All to Auto"),[&]{restore(true);});
    button(tpft::i18n::tr("聚焦股道", "Focus Tracks"),[&]{canvas->focusTracks();});
    bar->addStretch();
    button(tpft::i18n::tr("关闭", "Close"),[&]{dlg.reject();});
    changeDirection(0);
    restore(false);
    loading=false;
    if (!m_stationRules.value(m_activeStationId).trackSignature.isEmpty() &&
        m_stationRules.value(m_activeStationId).trackSignature != automatic.signature.section('/',0,0))
        status->setText(tpft::i18n::tr("配线已变化，请核对指定股道后再确认。", "Layout changed; verify assigned tracks before confirming."));
    QTimer::singleShot(80,canvas,&NanjingPlaybackCanvas::fitYardToView);
    dlg.exec();
    if (saved) onResolveClicked();
}


void TimetableTab::persistStationRules() {
    if (m_config.projectFilePath.isEmpty()) return;
    QString err;
    if (saveStationScheduleRulesToProjectFile(m_config.projectFilePath, m_stationRules, &err)) {
        const QFileInfo fi(m_config.projectFilePath);
        m_lastProjectFileStamp = QStringLiteral("%1|%2")
                                     .arg(fi.size())
                                     .arg(fi.lastModified().toMSecsSinceEpoch());
    } else if (!err.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("保存站细规则失败", "Failed to Save Station Rules"), err);
    }
}

void TimetableTab::refreshStationRulesUiState() {
    if (!m_stationRulesBtn || !m_clearLocksBtn) return;
    const StationScheduleRules sr = m_stationRules.value(m_activeStationId);
    const int ruleCnt = sr.rules.size();
    const int lockCnt = sr.lockedVisitTracks.size();

    if (ruleCnt > 0) {
        m_stationRulesBtn->setText(tpft::i18n::tr("⚙ 站细规则 (%1)", "⚙ Station Rules (%1)").arg(ruleCnt));
        m_stationRulesBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: #eff6ff; color: #1d4ed8; border: 1px solid #3b82f6; "
            "font-weight: bold; padding: 4px 10px; border-radius: 4px; }"
            "QPushButton:hover { background-color: #dbeafe; }"));
    } else {
        m_stationRulesBtn->setText(tpft::i18n::tr("⚙ 站细规则", "⚙ Station Rules"));
        m_stationRulesBtn->setStyleSheet(QString());
    }

    m_clearLocksBtn->setEnabled(lockCnt > 0);
    if (lockCnt > 0) {
        m_clearLocksBtn->setText(tpft::i18n::tr("🔓 清空锁定 (%1)", "🔓 Clear Locks (%1)").arg(lockCnt));
        m_clearLocksBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: #fffbeb; color: #b45309; border: 1px solid #f59e0b; "
            "font-weight: bold; padding: 4px 10px; border-radius: 4px; }"
            "QPushButton:hover { background-color: #fef3c7; }"));
    } else {
        m_clearLocksBtn->setText(tpft::i18n::tr("🔓 清空锁定", "🔓 Clear Locks"));
        m_clearLocksBtn->setStyleSheet(QString());
    }
}

void TimetableTab::onStationRulesClicked() {
    if (m_activeStationId.isEmpty() || !m_hasActiveLayout) return;

    // Collect available corridor names from station exits + active visits (excluding # waypoints)
    QSet<QString> wpNames;
    for (auto nit = m_projectModel.nodes.constBegin(); nit != m_projectModel.nodes.constEnd(); ++nit) {
        if (nit.value().isWaypoint && !nit.value().name.trimmed().isEmpty()) {
            wpNames.insert(nit.value().name.trimmed());
        }
    }
    const QString anyDirLabel = tpft::i18n::tr("（任意）", "(Any)");
    QStringList dirChoices;
    dirChoices.push_back(anyDirLabel);
    QSet<QString> seenDirs;
    auto addDir = [&](const QString& d) {
        const QString t = d.trimmed();
        if (!t.isEmpty() && !wpNames.contains(t) && !seenDirs.contains(t)) {
            seenDirs.insert(t);
            dirChoices.push_back(t);
        }
    };
    for (const auto& ex : m_activeLayout.exits) {
        if (ex.enabled) addDir(ex.toStationName);
    }
    for (const auto& v : m_visits) {
        addDir(v.effectiveArrCorridor());
        addDir(v.effectiveDepCorridor());
    }

    QStringList availTrackNums;
    for (const auto& tk : m_activeTracks) {
        availTrackNums.push_back(QString::number(tk.trackIdx1Based));
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tpft::i18n::tr("站细规则 — %1", "Station Rules — %1").arg(m_activeStationName));
    dlg.resize(740, 420);
    auto* lay = new QVBoxLayout(&dlg);
    lay->setSpacing(8);

    auto* hint = new QLabel(
        tpft::i18n::tr("为「%1」配置方向股道规则（本站可用站台：%2）。\n"
                       "• 优先使用：无冲突时优先排入指定股道，遇硬冲突时仍可自动退让避免撞车；\n"
                       "• 仅限使用 / 禁止使用：硬约束；股道号支持逗号/空格或范围写法（如 3,4 或 1-4）。",
                       "Configure directional track rules for \"%1\" (available platforms: %2).\n"
                       "• Prefer: prioritized when conflict-free; yields automatically on hard conflicts.\n"
                       "• Restrict To / Forbid: hard constraints; supports comma/space lists or ranges (e.g. 3,4 or 1-4).")
            .arg(m_activeStationName, availTrackNums.join(QStringLiteral(", "))),
        &dlg);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #334155; font-size: 12px;"));
    lay->addWidget(hint);

    auto* table = new QTableWidget(&dlg);
    table->setColumnCount(6);
    table->setHorizontalHeaderLabels({tpft::i18n::tr("进站方向", "Arrival Dir"), tpft::i18n::tr("出站方向", "Departure Dir"),
                                      tpft::i18n::tr("适用车种", "Train Filter"), tpft::i18n::tr("规则动作", "Action"),
                                      tpft::i18n::tr("股道号 (如 3,4)", "Tracks (e.g. 3,4)"), tpft::i18n::tr("操作", "Ops")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    table->verticalHeader()->setVisible(false);
    lay->addWidget(table, 1);

    auto formatTracks = [](const QVector<int>& tks) -> QString {
        QStringList parts;
        for (int t : tks) parts.push_back(QString::number(t));
        return parts.join(QStringLiteral(", "));
    };

    auto appendRuleRow = [&](const StationTrackRule& r) {
        const int row = table->rowCount();
        table->insertRow(row);

        auto* arrCb = new QComboBox(table);
        arrCb->setEditable(true);
        arrCb->addItems(dirChoices);
        if (!r.arrCorridor.isEmpty()) {
            const int idx = arrCb->findText(r.arrCorridor);
            if (idx >= 0) arrCb->setCurrentIndex(idx);
            else arrCb->setEditText(r.arrCorridor);
        }
        table->setCellWidget(row, 0, arrCb);

        auto* depCb = new QComboBox(table);
        depCb->setEditable(true);
        depCb->addItems(dirChoices);
        if (!r.depCorridor.isEmpty()) {
            const int idx = depCb->findText(r.depCorridor);
            if (idx >= 0) depCb->setCurrentIndex(idx);
            else depCb->setEditText(r.depCorridor);
        }
        table->setCellWidget(row, 1, depCb);

        auto* filterCb = new QComboBox(table);
        filterCb->addItem(tpft::i18n::tr("全部列车", "All Trains"), 0);
        filterCb->addItem(tpft::i18n::tr("仅过路车", "Pass-Through Only"), 1);
        filterCb->addItem(tpft::i18n::tr("仅停站车", "Stopping Only"), 2);
        filterCb->setCurrentIndex(std::clamp(r.trainFilter, 0, 2));
        table->setCellWidget(row, 2, filterCb);

        auto* actCb = new QComboBox(table);
        actCb->addItem(tpft::i18n::tr("优先使用", "Prefer"), 0);
        actCb->addItem(tpft::i18n::tr("仅限使用", "Restrict To"), 1);
        actCb->addItem(tpft::i18n::tr("禁止使用", "Forbid"), 2);
        actCb->setCurrentIndex(std::clamp(r.action, 0, 2));
        table->setCellWidget(row, 3, actCb);

        auto* tkEdit = new QLineEdit(formatTracks(r.trackIndices), table);
        tkEdit->setPlaceholderText(tpft::i18n::tr("例如: 3, 4 或 1-4", "e.g. 3, 4 or 1-4"));
        table->setCellWidget(row, 4, tkEdit);

        auto* delBtn = new QPushButton(tpft::i18n::tr("删除", "Delete"), table);
        connect(delBtn, &QPushButton::clicked, &dlg, [table, delBtn]() {
            for (int rr = 0; rr < table->rowCount(); ++rr) {
                if (table->cellWidget(rr, 5) == delBtn) {
                    table->removeRow(rr);
                    break;
                }
            }
        });
        table->setCellWidget(row, 5, delBtn);
        table->setRowHeight(row, 30);
    };

    const StationScheduleRules existing = m_stationRules.value(m_activeStationId);
    for (const auto& r : existing.rules) {
        appendRuleRow(r);
    }

    auto* btnRow = new QHBoxLayout();
    auto* addBtn = new QPushButton(tpft::i18n::tr("+ 新增规则", "+ Add Rule"), &dlg);
    auto* clearBtn = new QPushButton(tpft::i18n::tr("清空规则", "Clear Rules"), &dlg);
    auto* okBtn = new QPushButton(tpft::i18n::tr("保存并重新排本站", "Save & Re-Solve Station"), &dlg);
    okBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: #2563EB; color: white; font-weight: bold; "
        "padding: 5px 14px; border-radius: 4px; }"
        "QPushButton:hover { background-color: #1D4ED8; }"));
    auto* cancelBtn = new QPushButton(tpft::i18n::tr("取消", "Cancel"), &dlg);

    btnRow->addWidget(addBtn);
    btnRow->addWidget(clearBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(okBtn);
    lay->addLayout(btnRow);

    connect(addBtn, &QPushButton::clicked, &dlg, [&]() { appendRuleRow(StationTrackRule{}); });
    connect(clearBtn, &QPushButton::clicked, &dlg, [&]() { table->setRowCount(0); });
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);

    QVector<StationTrackRule> parsedRules;
    connect(okBtn, &QPushButton::clicked, &dlg, [&]() {
        parsedRules.clear();
        static const QRegularExpression sepRe(QStringLiteral("[,，\\s;；]+"));
        for (int r = 0; r < table->rowCount(); ++r) {
            auto* arrCb = qobject_cast<QComboBox*>(table->cellWidget(r, 0));
            auto* depCb = qobject_cast<QComboBox*>(table->cellWidget(r, 1));
            auto* filterCb = qobject_cast<QComboBox*>(table->cellWidget(r, 2));
            auto* actCb = qobject_cast<QComboBox*>(table->cellWidget(r, 3));
            auto* tkEdit = qobject_cast<QLineEdit*>(table->cellWidget(r, 4));
            if (!arrCb || !depCb || !filterCb || !actCb || !tkEdit) continue;

            const QString rawTk = tkEdit->text().trimmed();
            if (rawTk.isEmpty()) {
                QMessageBox::warning(&dlg, tpft::i18n::tr("股道号为空", "Empty Track Field"),
                                     tpft::i18n::tr("第 %1 行规则未填写股道号。", "Row %1 has no track numbers.").arg(r + 1));
                return;
            }
            QVector<int> tks;
            const QStringList tokens = rawTk.split(sepRe, Qt::SkipEmptyParts);
            for (const QString& tok : tokens) {
                const int dashPos = tok.indexOf(QLatin1Char('-'), 1);
                if (dashPos > 0) {
                    bool okA = false, okB = false;
                    const int a = tok.left(dashPos).toInt(&okA);
                    const int b = tok.mid(dashPos + 1).toInt(&okB);
                    if (!okA || !okB || a <= 0 || b < a || b - a > 100) {
                        QMessageBox::warning(&dlg, tpft::i18n::tr("股道号格式错误", "Invalid Track Format"),
                                             tpft::i18n::tr("第 %1 行股道范围「%2」无效。", "Row %1 track range %2 is invalid.").arg(r + 1).arg(tok));
                        return;
                    }
                    for (int k = a; k <= b; ++k) {
                        if (!tks.contains(k)) tks.push_back(k);
                    }
                } else {
                    bool okN = false;
                    const int n = tok.toInt(&okN);
                    if (!okN || n == 0) {
                        QMessageBox::warning(&dlg, tpft::i18n::tr("股道号格式错误", "Invalid Track Format"),
                                             tpft::i18n::tr("第 %1 行股道号「%2」不是有效数字。", "Row %1 track %2 is not a valid number.").arg(r + 1).arg(tok));
                        return;
                    }
                    if (!tks.contains(n)) tks.push_back(n);
                }
            }
            if (tks.isEmpty()) continue;

            StationTrackRule rule;
            const QString arrT = arrCb->currentText().trimmed();
            const QString depT = depCb->currentText().trimmed();
            rule.arrCorridor = (arrT == anyDirLabel || arrT == QStringLiteral("（任意）")) ? QString() : arrT;
            rule.depCorridor = (depT == anyDirLabel || depT == QStringLiteral("（任意）")) ? QString() : depT;
            rule.trainFilter = filterCb->currentData().toInt();
            rule.action = actCb->currentData().toInt();
            rule.trackIndices = std::move(tks);
            parsedRules.push_back(std::move(rule));
        }
        dlg.accept();
    });

    if (dlg.exec() != QDialog::Accepted) return;

    StationScheduleRules updated = m_stationRules.value(m_activeStationId);
    updated.rules = std::move(parsedRules);
    if (updated.isEmpty()) {
        m_stationRules.remove(m_activeStationId);
    } else {
        m_stationRules.insert(m_activeStationId, std::move(updated));
    }
    persistStationRules();
    refreshStationRulesUiState();
    onResolveClicked();
}

void TimetableTab::onClearStationLocksClicked() {
    if (m_activeStationId.isEmpty()) return;
    auto it = m_stationRules.find(m_activeStationId);
    if (it == m_stationRules.end() || it->lockedVisitTracks.isEmpty()) return;
    it->lockedVisitTracks.clear();
    if (it->isEmpty()) {
        m_stationRules.erase(it);
    }
    persistStationRules();
    refreshStationRulesUiState();
    onResolveClicked();
}

void TimetableTab::onTrainTreeItemDoubleClicked(QTreeWidgetItem* item, int column) {
    if (!item || column != 2) return;
    const QVariant v = item->data(0, Qt::UserRole);
    if (!v.isValid()) return;
    const int evIdx = v.toInt();
    if (evIdx < 0 || evIdx >= m_events.size()) return;
    const int vi = m_events[evIdx].visitIndex;
    if (vi < 0 || vi >= m_visits.size()) return;
    showVisitTrackMenu(vi, QCursor::pos());
}

void TimetableTab::onTrainTreeContextMenu(const QPoint& pos) {
    QTreeWidgetItem* item = m_trainTree->itemAt(pos);
    if (!item) return;
    const QVariant v = item->data(0, Qt::UserRole);
    if (!v.isValid()) return;
    const int evIdx = v.toInt();
    if (evIdx < 0 || evIdx >= m_events.size()) return;
    const int vi = m_events[evIdx].visitIndex;
    if (vi < 0 || vi >= m_visits.size()) return;
    showVisitTrackMenu(vi, m_trainTree->viewport()->mapToGlobal(pos));
}

void TimetableTab::showVisitTrackMenu(int visitIdx, const QPoint& globalPos) {
    if (visitIdx < 0 || visitIdx >= m_visits.size() || !m_hasActiveLayout) return;
    const auto& visit = m_visits[visitIdx];
    const bool leftHand = isLeftHandRunning();
    const auto trajHints = buildSegmentExitHints(m_activeLayout, m_projectModel.segments, leftHand);
    const auto* trajHintsPtr = trajHints.isEmpty() ? nullptr : &trajHints;

    QVector<StationTrackInfo> allTracks = m_activeTracks;
    if (visit.isPassThrough) {
        allTracks.append(extractPassThroughMainlines(m_activeLayout));
    }

    QMenu menu(this);
    const QString lockKey = makeVisitLockKey(visit);
    const bool isLocked = m_stationRules.value(m_activeStationId).lockedVisitTracks.contains(lockKey);

    QMenu* changeMenu = menu.addMenu(
        tpft::i18n::tr("更改股道并锁定（实时复检冲突） — %1", "Change & Lock Track (Live Re-Check) — %1").arg(visit.trainName));
    int reachableCount = 0;
    for (const auto& tk : allTracks) {
        if (!visit.isPassThrough && tk.isPassThroughMainline) continue;
        if (!visit.isPassThrough && m_activeLayout.isMerged() && !visit.targetStationId.isEmpty() &&
            !tk.ownerStationId.isEmpty() && tk.ownerStationId != visit.targetStationId) {
            continue;
        }
        const auto arrC = computeCandidateThroatRoutes(
            m_activeLayout, allTracks, tk.trackIdx1Based, visit.effectiveArrCorridor(),
            true, 1, leftHand, trajHintsPtr, visit.arrPhysicalSegmentId);
        const auto depC = computeCandidateThroatRoutes(
            m_activeLayout, allTracks, tk.trackIdx1Based, visit.effectiveDepCorridor(),
            false, 1, leftHand, trajHintsPtr, visit.depPhysicalSegmentId);
        if (arrC.isEmpty() || depC.isEmpty()) continue;

        ++reachableCount;
        QString label = tk.trackIdx1Based > 0
                            ? tpft::i18n::tr("%1站台", "Platform %1").arg(tk.trackIdx1Based)
                            : tpft::i18n::tr("%1道", "Track %1").arg(trackDisplayNumber(tk.trackIdx1Based));
        if (arrC.front().divergingSwitchCount == 0 && depC.front().divergingSwitchCount == 0) {
            label += tpft::i18n::tr(" [直通正线]", " [Through Mainline]");
        }
        QAction* act = changeMenu->addAction(label);
        act->setCheckable(true);
        act->setChecked(tk.trackIdx1Based == visit.assignedTrack);
        const int targetTk = tk.trackIdx1Based;
        connect(act, &QAction::triggered, this, [this, visitIdx, targetTk]() {
            applyManualTrackChange(visitIdx, targetTk, true);
        });
    }
    if (reachableCount == 0) {
        QAction* emptyAct = changeMenu->addAction(tpft::i18n::tr("（无物理可达股道）", "(No reachable tracks)"));
        emptyAct->setEnabled(false);
    }

    menu.addSeparator();
    if (isLocked) {
        QAction* unlockAct = menu.addAction(tpft::i18n::tr("🔓 解除此车次股道锁定", "🔓 Unlock This Train"));
        connect(unlockAct, &QAction::triggered, this, [this, visitIdx]() {
            toggleVisitTrackLock(visitIdx, false);
        });
    } else {
        QAction* lockAct = menu.addAction(tpft::i18n::tr("🔒 锁定当前股道", "🔒 Lock Current Track"));
        connect(lockAct, &QAction::triggered, this, [this, visitIdx]() {
            toggleVisitTrackLock(visitIdx, true);
        });
    }

    QAction* reSolveAct = menu.addAction(tpft::i18n::tr("🔄 按当前锁定重排本站其余车次", "🔄 Re-Solve Remaining Trains"));
    connect(reSolveAct, &QAction::triggered, this, &TimetableTab::onResolveClicked);

    menu.exec(globalPos);
}

void TimetableTab::applyManualTrackChange(int visitIdx, int newTrackId, bool lockTrack) {
    if (visitIdx < 0 || visitIdx >= m_visits.size() || !m_hasActiveLayout) return;
    stopAutoPlay();

    auto trial = m_visits;
    trial[visitIdx].assignedTrack = newTrackId;
    auto proposed = m_stationRules.value(m_activeStationId);
    if (lockTrack) proposed.lockedVisitTracks.insert(makeVisitLockKey(trial[visitIdx]), newTrackId);
    const bool leftHand = isLeftHandRunning();
    const auto trajHints = buildSegmentExitHints(m_activeLayout, m_projectModel.segments, leftHand);
    const auto* trajHintsPtr = trajHints.isEmpty() ? nullptr : &trajHints;
    const int throatOccSec = m_throatOccCombo->currentData().toInt();
    const int passDepOccSec = m_passDepOccCombo->currentData().toInt();
    const int throatMarginSec = currentThroatMarginSec();
    const int headwaySec = m_headwayCombo->currentData().toInt();

    PlatformSolveStats checked;
    QVector<TimelineStepEvent> events;
    evaluateManualStationSchedule(m_activeLayout, m_activeTracks, &trial,
                                  headwaySec, throatOccSec, throatMarginSec,
                                  leftHand, trajHintsPtr, &events, &checked, passDepOccSec, &proposed);
    if (events.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("无法改道", "Cannot Change Track"), checked.conflictDetails.join("\n"));
        return;
    }
    if (lockTrack && !m_activeStationId.isEmpty()) {
        auto rules = m_stationRules;
        rules.insert(m_activeStationId, proposed);
        QString error;
        if (!saveStationScheduleRulesToProjectFile(m_config.projectFilePath, rules, &error)) {
            QMessageBox::warning(this, tpft::i18n::tr("锁定保存失败", "Failed to Save Lock"), error);
            return;
        }
        m_stationRules = rules;
        refreshStationRulesUiState();
    }
    m_visits = trial;
    m_events = events;
    m_lastSolveStats = checked;
    m_canvas->showSkeletons({});
    refreshDetailAfterScheduleUpdate(visitIdx);
}

void TimetableTab::toggleVisitTrackLock(int visitIdx, bool locked) {
    if (visitIdx < 0 || visitIdx >= m_visits.size() || m_activeStationId.isEmpty()) return;
    const QString lockKey = makeVisitLockKey(m_visits[visitIdx]);
    auto& sr = m_stationRules[m_activeStationId];
    if (locked) {
        sr.lockedVisitTracks.insert(lockKey, m_visits[visitIdx].assignedTrack);
    } else {
        sr.lockedVisitTracks.remove(lockKey);
        if (sr.isEmpty()) {
            m_stationRules.remove(m_activeStationId);
        }
    }
    persistStationRules();
    refreshStationRulesUiState();
    rebuildTrainTree();
}

void TimetableTab::refreshDetailAfterScheduleUpdate(int focusVisitIdx) {
    const auto& stats = m_lastSolveStats;
    m_clusters = buildEventClusters(m_events);
    m_trainColors = buildTrainColorMap(m_visits, stats.effectiveThroatOccSec);

    if (!m_activeStationId.isEmpty()) {
        StationScheduleCache c;
        c.stationId = m_activeStationId;
        c.stationName = m_activeStationName;
        c.hasLayout = true;
        c.layout = m_activeLayout;
        c.tracks = m_activeTracks;
        c.visits = m_visits;
        c.events = m_events;
        c.clusters = m_clusters;
        c.trainColors = m_trainColors;
        c.stats = stats;
        if (stats.throatConflictCount > 0) {
            c.status = StationScheduleStatus::ConflictOrMissing;
        } else if (stats.timetableExitConflictCount > 0 || !stats.compressionNotes.isEmpty()) {
            c.status = StationScheduleStatus::SolvedWarning;
        } else {
            c.status = StationScheduleStatus::SolvedClean;
        }
        for (const auto& id : m_activeLayout.mergedSourceIds) m_stationResults.insert(id, c);
        m_stationResults.insert(m_activeStationId, std::move(c));
        updateOverviewMapColors();
        persistGlobalScheduleCache();
    }

    const int uniqueTrains = m_trainColors.size();
    const QString marginBrief = (stats.effectiveThroatMarginSec > 0)
                                    ? tpft::i18n::tr("余量%1s", "%1 s margin").arg(stats.effectiveThroatMarginSec)
                                    : tpft::i18n::tr("无余量", "No margin");
    QString summary =
        tpft::i18n::tr("%1(%2·手动复检) | %3车次(%4班·%5块) | 占%6股道 | 侧向过岔:%7 | 冲突:%8", "%1 (%2 · Manual Check) | %3 trains (%4 services · %5 blocks) | %6 tracks | Diverging: %7 | Conflicts: %8")
            .arg(m_activeStationName, marginBrief)
            .arg(uniqueTrains)
            .arg(m_visits.size())
            .arg(m_clusters.size())
            .arg(stats.usedTrackCount)
            .arg(stats.totalDivergingSwitches)
            .arg(stats.throatConflictCount);
    if (!stats.compressionNotes.isEmpty()) {
        summary += tpft::i18n::tr(" | 弹性压缩:%1项", " | Compression: %1").arg(stats.compressionNotes.size());
    }
    if (stats.timetableExitConflictCount > 0) {
        summary += tpft::i18n::tr(" | ⚠时刻表同口冲突:%1", " | ⚠ Same-exit conflicts: %1").arg(stats.timetableExitConflictCount);
    }
    QStringList tips = stats.conflictDetails;
    tips.append(stats.compressionNotes);
    const bool hasConflict = stats.throatConflictCount > 0
                             || stats.timetableExitConflictCount > 0;
    setSummaryStatus(summary, hasConflict, tips.join(QLatin1Char('\n')));
    if (!hasConflict) {
        const QString tooltip = stats.compressionNotes.isEmpty()
            ? tpft::i18n::tr("手动调整后全部进出站进路零物理冲突。", "Zero physical conflicts after manual adjustment.")
            : stats.compressionNotes.join(QLatin1Char('\n'));
        m_summaryLabel->setToolTip(
            QStringLiteral("%1\n%2").arg(summary, tooltip).toHtmlEscaped());
    }

    m_canvas->setTimetableData(m_visits, m_events, m_trainColors);
    m_timelineBar->setTimelineData(m_events, m_clusters, m_trainColors);
    rebuildTrainTree();

    if (focusVisitIdx >= 0) {
        for (int ei = 0; ei < m_events.size(); ++ei) {
            if (m_events[ei].visitIndex == focusVisitIdx) {
                startFocusedEventPlayback(ei, false);
                syncTreeSelection(ei);
                return;
            }
        }
    }
    if (!m_clusters.isEmpty()) {
        startClusterPlayback(0, false);
    }
}

QString TimetableTab::computeGlobalScheduleFingerprint(const QVector<LoadedScheduleLine>* fresh) const {
    const auto& lines = fresh ? *fresh : m_loadedLines;
    QCryptographicHash h(QCryptographicHash::Sha256);
    auto addStr = [&h](const QString& s) {
        const QByteArray b = s.toUtf8();
        h.addData(b);
        h.addData(QByteArrayView("\x1f", 1));
    };

    addStr(QStringLiteral("v1|%1|%2|%3|%4|%5")
               .arg(m_ovThroatOccCombo ? m_ovThroatOccCombo->currentData().toInt() : 40)
               .arg(m_ovPassDepOccCombo ? m_ovPassDepOccCombo->currentData().toInt() : 25)
               .arg((m_ovThroatMarginCheck && m_ovThroatMarginCheck->isChecked() && m_ovThroatMarginCombo)
                        ? m_ovThroatMarginCombo->currentData().toInt()
                        : 0)
               .arg(m_ovHeadwayCombo ? m_ovHeadwayCombo->currentData().toInt() : 40)
               .arg(isLeftHandRunning() ? 1 : 0));

    // Checked lines and all their station visits
    if (m_lineList) {
        for (int i = 0; i < m_lineList->count(); ++i) {
            const auto* it = m_lineList->item(i);
            if (!it || it->checkState() != Qt::Checked) continue;
            const int idx = it->data(Qt::UserRole).toInt();
            if (idx < 0 || idx >= lines.size()) return {};
            const auto& ln = lines[idx];
            addStr(QStringLiteral("L:%1").arg(ln.lineName));
            QStringList stKeys = ln.visitsByStation.keys();
            std::sort(stKeys.begin(), stKeys.end());
            for (const QString& sk : stKeys) {
                addStr(QStringLiteral("S:%1").arg(sk));
                for (const auto& v : ln.visitsByStation.value(sk)) {
                    addStr(v.sourceFile);
                    addStr(v.sourceSheet);
                    addStr(QStringLiteral("%1:%2:%3").arg(v.sourceRow).arg(v.closingRow).arg(v.stopPosition));
                    addStr(QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9")
                               .arg(v.trainName)
                               .arg(v.arrSec)
                               .arg(v.depSec)
                               .arg(v.durSec)
                               .arg(v.isPassThrough ? 1 : 0)
                               .arg(v.originalArrStation, v.originalDepStation,
                                    v.arrNamedCorridor, v.depNamedCorridor));
                }
            }
        }
    }

    // Active station layouts
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        addStr(QStringLiteral("Y:%1").arg(it.key()));
        h.addData(QJsonDocument(it.value().toJson()).toJson(QJsonDocument::Compact));
        h.addData(QByteArrayView("\x1e", 1));
    }

    // Per-station schedule rules & locks
    for (auto it = m_stationRules.constBegin(); it != m_stationRules.constEnd(); ++it) {
        if (it.value().isEmpty()) continue;
        addStr(QStringLiteral("R:%1").arg(it.key()));
        h.addData(QJsonDocument(it.value().toJson()).toJson(QJsonDocument::Compact));
        h.addData(QByteArrayView("\x1e", 1));
    }

    // Project segments & corridors that feed exit hints and Col-6 routing
    for (auto it = m_projectModel.segments.constBegin(); it != m_projectModel.segments.constEnd(); ++it) {
        const auto& seg = it.value();
        addStr(QStringLiteral("G:%1|%2|%3|%4|%5|%6")
                   .arg(seg.id, seg.fromNodeId, seg.toNodeId)
                   .arg(seg.lengthM, 0, 'f', 1)
                   .arg(seg.polylineFwd.size())
                   .arg(seg.polylineRev.size()));
    }
    for (const auto& cor : m_projectModel.corridors) {
        addStr(QStringLiteral("C:%1|%2|%3").arg(cor.id, cor.name, cor.nodeIds.join(QLatin1Char(','))));
    }

    return QString::fromLatin1(h.result().toHex().left(32));
}

void TimetableTab::persistGlobalScheduleCache() {
    m_solvedFingerprint = computeGlobalScheduleFingerprint();
    if (m_config.projectFilePath.isEmpty() || m_stationResults.isEmpty()) return;

    QFile rf(m_config.projectFilePath);
    if (!rf.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(rf.readAll());
    rf.close();
    if (!doc.isObject()) return;

    // Collect canonical (non-alias) station entries only
    QSet<QString> absorbedIds;
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        if (!it.value().isMerged()) continue;
        for (const QString& sid : it.value().mergedSourceIds) {
            if (sid != it.key()) absorbedIds.insert(sid);
        }
    }

    QJsonObject stationsObj;
    int cleanCount = 0;
    int warnCount = 0;
    int conflictCount = 0;
    for (auto it = m_stationResults.constBegin(); it != m_stationResults.constEnd(); ++it) {
        if (absorbedIds.contains(it.key())) continue;
        const StationScheduleCache& c = it.value();
        if (c.status == StationScheduleStatus::SolvedClean) ++cleanCount;
        else if (c.status == StationScheduleStatus::SolvedWarning) ++warnCount;
        else if (c.status == StationScheduleStatus::ConflictOrMissing) ++conflictCount;

        QJsonObject so;
        so.insert(QStringLiteral("stationName"), c.stationName);
        so.insert(QStringLiteral("status"), static_cast<int>(c.status));
        so.insert(QStringLiteral("hasLayout"), c.hasLayout);
        if (!c.errorMessage.isEmpty()) so.insert(QStringLiteral("errorMessage"), c.errorMessage);

        QJsonObject stObj;
        stObj.insert(QStringLiteral("usedTrackCount"), c.stats.usedTrackCount);
        stObj.insert(QStringLiteral("totalDivergingSwitches"), c.stats.totalDivergingSwitches);
        stObj.insert(QStringLiteral("throatConflictCount"), c.stats.throatConflictCount);
        stObj.insert(QStringLiteral("timetableExitConflictCount"), c.stats.timetableExitConflictCount);
        stObj.insert(QStringLiteral("detourRouteCount"), c.stats.detourRouteCount);
        stObj.insert(QStringLiteral("effectiveThroatOccSec"), c.stats.effectiveThroatOccSec);
        stObj.insert(QStringLiteral("effectiveThroatMarginSec"), c.stats.effectiveThroatMarginSec);
        QJsonArray compArr;
        for (const QString& s : c.stats.compressionNotes) compArr.append(s);
        stObj.insert(QStringLiteral("compressionNotes"), compArr);
        QJsonArray confArr;
        for (const QString& s : c.stats.conflictDetails) confArr.append(s);
        stObj.insert(QStringLiteral("conflictDetails"), confArr);
        so.insert(QStringLiteral("stats"), stObj);

        QJsonArray visArr;
        for (const auto& v : c.visits) {
            QJsonObject vo;
            vo.insert(QStringLiteral("assignedTrack"), v.assignedTrack);
            vo.insert(QStringLiteral("arrRouteRank"), v.arrRouteRank);
            vo.insert(QStringLiteral("depRouteRank"), v.depRouteRank);
            vo.insert(QStringLiteral("arrIsDetour"), v.arrIsDetour);
            vo.insert(QStringLiteral("depIsDetour"), v.depIsDetour);
            vo.insert(QStringLiteral("arrCorridor"), v.arrCorridor);
            vo.insert(QStringLiteral("depCorridor"), v.depCorridor);
            vo.insert(QStringLiteral("arrPhysicalSegmentId"), v.arrPhysicalSegmentId);
            vo.insert(QStringLiteral("depPhysicalSegmentId"), v.depPhysicalSegmentId);
            if (!v.targetStationId.isEmpty()) vo.insert(QStringLiteral("targetStationId"), v.targetStationId);
            visArr.append(vo);
        }
        so.insert(QStringLiteral("visits"), visArr);
        stationsObj.insert(it.key(), so);
    }

    QJsonObject cacheObj;
    cacheObj.insert(QStringLiteral("version"), 1);
    cacheObj.insert(QStringLiteral("fingerprint"), computeGlobalScheduleFingerprint());
    cacheObj.insert(QStringLiteral("cleanCount"), cleanCount);
    cacheObj.insert(QStringLiteral("warnCount"), warnCount);
    cacheObj.insert(QStringLiteral("conflictCount"), conflictCount);
    cacheObj.insert(QStringLiteral("stations"), stationsObj);

    QJsonObject root = doc.object();
    root.insert(QStringLiteral("timetableScheduleCache"), cacheObj);

    QSaveFile wf(m_config.projectFilePath);
    if (wf.open(QIODevice::WriteOnly)) {
        wf.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        if (wf.commit()) {
            m_cachedScheduleJson = cacheObj;
            const QFileInfo fi(m_config.projectFilePath);
            m_lastProjectFileStamp = QStringLiteral("%1|%2")
                                         .arg(fi.size())
                                         .arg(fi.lastModified().toMSecsSinceEpoch());
        }
    }
}

bool TimetableTab::tryRestoreGlobalScheduleCache(const QJsonObject* preloadedCache) {
    const QJsonObject cacheObj = (preloadedCache && !preloadedCache->isEmpty())
                                     ? *preloadedCache
                                     : m_cachedScheduleJson;
    if (cacheObj.isEmpty() || cacheObj.value(QStringLiteral("version")).toInt() != 1) {
        return false;
    }

    const QString savedFp = cacheObj.value(QStringLiteral("fingerprint")).toString();
    if (savedFp.isEmpty() || savedFp != computeGlobalScheduleFingerprint()) {
        return false;
    }

    // Reconstruct per-layout visits from current checked lines using the exact same grouping as onSolveAllStationsClicked
    QHash<QString, QVector<TimetableTrainVisit>> visitsByStationName;
    for (int i = 0; i < m_lineList->count(); ++i) {
        auto* it = m_lineList->item(i);
        if (!it || it->checkState() != Qt::Checked) continue;
        const int idx = it->data(Qt::UserRole).toInt();
        if (idx < 0 || idx >= m_loadedLines.size()) continue;
        const auto& ln = m_loadedLines[idx];
        for (auto vit = ln.visitsByStation.constBegin(); vit != ln.visitsByStation.constEnd(); ++vit) {
            visitsByStationName[vit.key()].append(vit.value());
        }
    }

    QMap<QString, QString> absorbedToMergedId;
    for (auto layoutIt = m_layoutLib.stations.constBegin();
         layoutIt != m_layoutLib.stations.constEnd(); ++layoutIt) {
        const StationLayout& st = layoutIt.value();
        if (!st.isMerged()) continue;
        for (const QString& srcId : st.mergedSourceIds) {
            absorbedToMergedId.insert(srcId, st.stationId);
        }
    }

    QSet<QString> waypointNames;
    for (auto nit = m_projectModel.nodes.constBegin(); nit != m_projectModel.nodes.constEnd(); ++nit) {
        if (nit.value().isWaypoint && !nit.value().name.trimmed().isEmpty()) {
            waypointNames.insert(nit.value().name.trimmed());
        }
    }

    QMap<QString, QVector<TimetableTrainVisit>> visitsByLayoutId;
    QStringList unmatchedNames;
    for (auto it = visitsByStationName.constBegin(); it != visitsByStationName.constEnd(); ++it) {
        const QString& stName = it.key();
        if (waypointNames.contains(stName.trimmed())) continue;
        const QString rawId = findStationIdByName(stName);
        if (rawId.isEmpty()) {
            unmatchedNames.push_back(stName);
            continue;
        }
        const auto mergedIt = absorbedToMergedId.constFind(rawId);
        const bool absorbed = mergedIt != absorbedToMergedId.constEnd();
        const QString targetLayoutId = absorbed ? mergedIt.value() : rawId;
        auto& groupedVisits = visitsByLayoutId[targetLayoutId];
        if (absorbed) {
            groupedVisits.reserve(groupedVisits.size() + it.value().size());
            for (const TimetableTrainVisit& sourceVisit : it.value()) {
                TimetableTrainVisit visit = sourceVisit;
                visit.targetStationId = rawId;
                groupedVisits.push_back(std::move(visit));
            }
        } else {
            groupedVisits += it.value();
        }
    }

    const QJsonObject stationsObj = cacheObj.value(QStringLiteral("stations")).toObject();
    if (stationsObj.size() != visitsByLayoutId.size()) return false;

    QHash<QString, StationScheduleCache> restored;
    int cleanCount = 0;
    int warnCount = 0;
    int conflictCount = 0;

    for (auto it = visitsByLayoutId.constBegin(); it != visitsByLayoutId.constEnd(); ++it) {
        const QString& stationId = it.key();
        if (!stationsObj.contains(stationId)) return false;
        const QJsonObject so = stationsObj.value(stationId).toObject();
        const QJsonArray visArr = so.value(QStringLiteral("visits")).toArray();
        if (visArr.size() != it.value().size()) return false;

        StationScheduleCache c;
        c.stationId = stationId;
        c.stationName = so.value(QStringLiteral("stationName")).toString();
        c.status = static_cast<StationScheduleStatus>(so.value(QStringLiteral("status")).toInt(0));
        c.hasLayout = so.value(QStringLiteral("hasLayout")).toBool(false);
        c.errorMessage = so.value(QStringLiteral("errorMessage")).toString();
        if (c.hasLayout && m_layoutLib.stations.contains(stationId)) {
            c.layout = m_layoutLib.stations.value(stationId);
            c.tracks = extractStationTracks(c.layout);
        }

        const QJsonObject stObj = so.value(QStringLiteral("stats")).toObject();
        c.stats.usedTrackCount = stObj.value(QStringLiteral("usedTrackCount")).toInt(0);
        c.stats.totalDivergingSwitches = stObj.value(QStringLiteral("totalDivergingSwitches")).toInt(0);
        c.stats.throatConflictCount = stObj.value(QStringLiteral("throatConflictCount")).toInt(0);
        c.stats.timetableExitConflictCount = stObj.value(QStringLiteral("timetableExitConflictCount")).toInt(0);
        c.stats.detourRouteCount = stObj.value(QStringLiteral("detourRouteCount")).toInt(0);
        c.stats.effectiveThroatOccSec = stObj.value(QStringLiteral("effectiveThroatOccSec")).toInt(
            m_ovThroatOccCombo ? m_ovThroatOccCombo->currentData().toInt() : 40);
        c.stats.effectiveThroatMarginSec = stObj.value(QStringLiteral("effectiveThroatMarginSec")).toInt(0);
        for (const QJsonValue& v : stObj.value(QStringLiteral("compressionNotes")).toArray()) {
            c.stats.compressionNotes.push_back(v.toString());
        }
        for (const QJsonValue& v : stObj.value(QStringLiteral("conflictDetails")).toArray()) {
            c.stats.conflictDetails.push_back(v.toString());
        }

        c.visits = it.value();
        for (int vi = 0; vi < c.visits.size(); ++vi) {
            const QJsonObject vo = visArr[vi].toObject();
            c.visits[vi].assignedTrack = vo.value(QStringLiteral("assignedTrack")).toInt(0);
            c.visits[vi].arrRouteRank = vo.value(QStringLiteral("arrRouteRank")).toInt(0);
            c.visits[vi].depRouteRank = vo.value(QStringLiteral("depRouteRank")).toInt(0);
            c.visits[vi].arrIsDetour = vo.value(QStringLiteral("arrIsDetour")).toBool(false);
            c.visits[vi].depIsDetour = vo.value(QStringLiteral("depIsDetour")).toBool(false);
            c.visits[vi].arrCorridor = vo.value(QStringLiteral("arrCorridor")).toString();
            c.visits[vi].depCorridor = vo.value(QStringLiteral("depCorridor")).toString();
            c.visits[vi].arrPhysicalSegmentId = vo.value(QStringLiteral("arrPhysicalSegmentId")).toString();
            c.visits[vi].depPhysicalSegmentId = vo.value(QStringLiteral("depPhysicalSegmentId")).toString();
            if (vo.contains(QStringLiteral("targetStationId"))) {
                c.visits[vi].targetStationId = vo.value(QStringLiteral("targetStationId")).toString();
            }
        }

        if (c.status == StationScheduleStatus::SolvedClean) ++cleanCount;
        else if (c.status == StationScheduleStatus::SolvedWarning) ++warnCount;
        else if (c.status == StationScheduleStatus::ConflictOrMissing) ++conflictCount;

        restored.insert(stationId, std::move(c));
    }

    const qsizetype solvedLayoutCount = restored.size();
    for (auto aliasIt = absorbedToMergedId.constBegin();
         aliasIt != absorbedToMergedId.constEnd(); ++aliasIt) {
        if (aliasIt.key() != aliasIt.value() && restored.contains(aliasIt.value())) {
            restored.insert(aliasIt.key(), restored.value(aliasIt.value()));
        }
    }

    m_stationResults = std::move(restored);
    m_solvedFingerprint = savedFp;
    updateOverviewMapColors();

    QString summary = tpft::i18n::tr(
        "已加载上次保存的排站台结果（共 %1 座车站，数据未变动）：● 零冲突 %2 站 | ● 警告/借道 %3 站 | ● 冲突/缺站场 %4 站。\n"
        "点击左侧地图站点可直接查看详情；如需重算请点击「开始排站台（全图车站）」。",
        "Loaded cached platform assignments (%1 stations, data unchanged): ● 0 Conflicts %2 | ● Warning/Detour %3 | ● Conflict/Missing Yard %4.\n"
        "Click any station on the map to inspect details, or click Solve All Stations to recalculate.")
        .arg(solvedLayoutCount)
        .arg(cleanCount)
        .arg(warnCount)
        .arg(conflictCount);
    if (!unmatchedNames.isEmpty()) {
        summary += tpft::i18n::tr("\n（未在地图匹配到车站：%1）", "\n(Unmatched on map: %1)").arg(unmatchedNames.join(QStringLiteral("、")));
    }
    m_ovSummaryLabel->setText(summary);
    m_ovSummaryLabel->setStyleSheet(
        conflictCount == 0
            ? QStringLiteral("color: #047857; font-size: 12px; font-weight: bold; border: none; background: transparent;")
            : QStringLiteral("color: #B91C1C; font-size: 12px; font-weight: bold; border: none; background: transparent;"));
    return true;
}

void TimetableTab::ensureStationCachePlaybackData(StationScheduleCache& cache) {
    if (!cache.hasLayout || !cache.events.isEmpty() || !cache.errorMessage.isEmpty() || cache.visits.isEmpty()) {
        return;
    }
    if (cache.tracks.isEmpty()) {
        cache.tracks = extractStationTracks(cache.layout);
    }
    const bool leftHand = isLeftHandRunning();
    const int passDepOccSec = m_ovPassDepOccCombo ? m_ovPassDepOccCombo->currentData().toInt() : 25;
    const auto trajHints = buildSegmentExitHints(cache.layout, m_projectModel.segments, leftHand);
    const auto* trajHintsPtr = trajHints.isEmpty() ? nullptr : &trajHints;
    cache.events = buildChronologicalEvents(cache.layout, cache.tracks, cache.visits,
                                            cache.stats.effectiveThroatOccSec,
                                            cache.stats.effectiveThroatMarginSec,
                                            leftHand, trajHintsPtr, passDepOccSec);
    cache.clusters = buildEventClusters(cache.events);
    cache.trainColors = buildTrainColorMap(cache.visits, cache.stats.effectiveThroatOccSec);
}

}  // namespace tpft
