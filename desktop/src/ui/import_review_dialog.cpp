#include "ui/import_review_dialog.h"
#include "core/analyzer.h"
#include "core/i18n.h"

#include <QCheckBox>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <limits>

namespace tpft {

namespace {

struct ReviewPassEvent {
    QString nodeId;
    int sampleIdx = 0;
    double timeSec = 0.0;
    bool isStop = false;
};

double dist2D(double x1, double y1, double x2, double y2) {
    return std::hypot(x2 - x1, y2 - y1);
}

// Exact perpendicular distance from point (px, py) to segment (ax, ay)-(bx, by)
double pointToSegmentDist2D(double px, double py, double ax, double ay, double bx, double by) {
    const double dx = bx - ax;
    const double dy = by - ay;
    const double len2 = dx * dx + dy * dy;
    if (len2 < 1e-6) return dist2D(px, py, ax, ay);
    const double t = std::clamp(((px - ax) * dx + (py - ay) * dy) / len2, 0.0, 1.0);
    return dist2D(px, py, ax + t * dx, ay + t * dy);
}

QVector<ReviewPassEvent> detectPassesForReview(const RecordedTrack& track,
                                               const QMap<QString, StationNode>& nodes) {
    QVector<ReviewPassEvent> events;
    const auto& pts = track.points;
    if (pts.size() < 2) return events;

    // Delegate to core tpf2::detectPassEvents so review pages stay 100% consistent
    // with mergeSaveDataIntoModel (including distance-inflection fallback when
    // inStationGroupId == 0).
    tpf2::TripRecord trip;
    trip.tripId = track.vehicleId.toStdString();
    trip.lineName = track.lineName.toStdString();
    trip.samples.reserve(static_cast<size_t>(pts.size()));
    for (const TrajectoryPoint& pt : pts) {
        tpf2::TelemetrySample s;
        s.timeSec = pt.timeSec;
        s.pos = {pt.x, pt.y, pt.z};
        s.speedMs = pt.speedMs;
        s.state = (pt.state == 2) ? tpf2::VehicleState::AT_TERMINAL : tpf2::VehicleState::EN_ROUTE;
        s.doorsOpen = pt.doorsOpen;
        s.stopIndex = pt.stopIndex;
        s.lineId = pt.lineId;
        s.inStationGroupId = pt.inStationGroupId;
        s.edgeEntityId = pt.edgeEntityId;
        trip.samples.push_back(s);
    }

    std::map<std::string, tpf2::NodeInfo> coreNodes;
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
        coreNodes.emplace(ni.id, std::move(ni));
    }

    const std::vector<tpf2::PassEvent> coreEvents = tpf2::detectPassEvents(trip, coreNodes, nullptr);
    events.reserve(static_cast<int>(coreEvents.size()));
    for (const tpf2::PassEvent& ce : coreEvents) {
        const QString nodeId = QString::fromStdString(ce.nodeId);
        if (!nodes.contains(nodeId)) continue;
        ReviewPassEvent ev;
        ev.nodeId = nodeId;
        ev.isStop = ce.isStop;
        ev.sampleIdx = static_cast<int>(ce.arrivalSampleIdx);
        ev.timeSec = ce.arrivalTimeSec;
        if (events.isEmpty() || events.back().nodeId != ev.nodeId) {
            events.push_back(ev);
        } else {
            events.back().isStop = events.back().isStop || ev.isStop;
        }
    }
    return events;
}

}  // namespace

class SpeedProfileChart : public QWidget {
public:
    explicit SpeedProfileChart(QWidget* parent = nullptr)
        : QWidget(parent) {
        setMinimumSize(780, 380);
        setMouseTracking(true);
    }

    void setPageData(const TrainReviewPageData& pageData) {
        m_data = pageData;
        m_hasHover = false;
        update();
    }

protected:
    void mouseMoveEvent(QMouseEvent* event) override {
        m_hoverPos = event->pos();
        m_hasHover = true;
        update();
    }

    void leaveEvent(QEvent*) override {
        m_hasHover = false;
        update();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        painter.fillRect(rect(), QColor(QStringLiteral("#FFFFFF")));

        const int marginLeft = 58;
        const int marginRight = 28;
        const int marginTop = 26;
        const int marginBottom = 78;

        const QRectF plotRect(marginLeft, marginTop,
                              std::max(100, width() - marginLeft - marginRight),
                              std::max(100, height() - marginTop - marginBottom));

        painter.setPen(QPen(QColor(QStringLiteral("#CBD5E1")), 1.0));
        painter.setBrush(QColor(QStringLiteral("#F8FAFC")));
        painter.drawRect(plotRect);

        if (m_data.totalMileageM <= 1.0 || m_data.curves.isEmpty()) {
            painter.setPen(QColor(QStringLiteral("#64748B")));
            painter.drawText(plotRect, Qt::AlignCenter, tpft::i18n::tr(
                "该列车未检测到完整的站间运行曲线。",
                "No complete speed profile between stations was detected for this train."));
            return;
        }

        // Tight Y-axis upper bound matching the train's actual maximum speed (legend is outside above the chart)
        const double maxY = std::max(80.0, std::ceil((m_data.maxSpeedKmh + 2.0) / 20.0) * 20.0);
        const double yStep = (maxY <= 160.0) ? 20.0 : ((maxY <= 360.0) ? 40.0 : 50.0);

        auto xToPx = [&](double mileM) -> qreal {
            return plotRect.left() + (mileM / m_data.totalMileageM) * plotRect.width();
        };
        auto yToPx = [&](double spdKmh) -> qreal {
            return plotRect.bottom() - (spdKmh / maxY) * plotRect.height();
        };

        QFont axisFont = painter.font();
        axisFont.setPointSize(9);
        painter.setFont(axisFont);

        // Horizontal speed grid lines & Y-axis labels
        for (double v = 0.0; v <= maxY + 0.1; v += yStep) {
            const qreal py = yToPx(v);
            painter.setPen(QPen(QColor(203, 213, 225, 160), 1.0, Qt::DotLine));
            painter.drawLine(QPointF(plotRect.left(), py), QPointF(plotRect.right(), py));

            painter.setPen(QColor(QStringLiteral("#475569")));
            painter.drawText(QRectF(4, py - 8, marginLeft - 10, 16),
                             Qt::AlignRight | Qt::AlignVCenter,
                             QString::number(static_cast<int>(std::round(v))));
        }

        // Y-axis unit title
        painter.setPen(QColor(QStringLiteral("#334155")));
        painter.drawText(QRectF(6, 4, 80, 18), Qt::AlignLeft | Qt::AlignVCenter,
                         tpft::i18n::tr("速度 (km/h)", "Speed (km/h)"));

        // Vertical station guide lines & bottom station labels
        const QFontMetricsF fm(axisFont);
        qreal lastLabelRight = -1e9;
        for (int i = 0; i < m_data.stations.size(); ++i) {
            const ChartStationTick& st = m_data.stations[i];
            const qreal px = xToPx(st.mileageM);

            painter.setPen(QPen(QColor(148, 163, 184, 175), 1.0, Qt::DashLine));
            painter.drawLine(QPointF(px, plotRect.top()), QPointF(px, plotRect.bottom()));

            // Station dot on axis
            painter.setPen(QPen(Qt::white, 1.2));
            painter.setBrush(QColor(QStringLiteral("#1E293B")));
            painter.drawEllipse(QPointF(px, plotRect.bottom()), 3.5, 3.5);

            // Stagger vertically if close horizontally so station names stay readable
            const qreal tw = fm.horizontalAdvance(st.name);
            const bool stagger = (px - tw * 0.5) < (lastLabelRight + 6.0);
            const qreal nameY = plotRect.bottom() + (stagger ? 34.0 : 18.0);
            const qreal kmY = plotRect.bottom() + (stagger ? 48.0 : 58.0);

            painter.setPen(QColor(QStringLiteral("#0F172A")));
            painter.drawText(QRectF(px - 60.0, nameY - 8.0, 120.0, 16.0), Qt::AlignCenter, st.name);

            QFont kmFont = axisFont;
            kmFont.setPointSize(8);
            painter.setFont(kmFont);
            painter.setPen(QColor(QStringLiteral("#64748B")));
            painter.drawText(QRectF(px - 40.0, kmY - 7.0, 80.0, 14.0),
                             Qt::AlignCenter,
                             QStringLiteral("%1 km").arg(st.mileageM / 1000.0, 0, 'f', 1));
            painter.setFont(axisFont);

            if (!stagger) {
                lastLabelRight = px + tw * 0.5;
            }
        }

        // Draw Up & Down speed curves:
        //   Left->Right: #2563EB (Royal Blue), Right->Left: #0891B2 (Cyan-Blue, close cool family)
        //   When spacing warning triggers, BOTH directions turn Red (#EF4444) or Amber (#F59E0B) together
        painter.save();
        painter.setClipRect(plotRect);

        const QPen outboundPen(QColor(QStringLiteral("#2563EB")), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        const QPen returnPen(QColor(QStringLiteral("#0891B2")), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        const QPen widePen(QColor(QStringLiteral("#EF4444")), 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        const QPen overlapPen(QColor(QStringLiteral("#F59E0B")), 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);

        for (const auto& curve : m_data.curves) {
            const auto& pts = curve.points;
            if (pts.size() < 2) continue;
            const QPen& basePen = curve.isOutbound ? outboundPen : returnPen;
            for (int k = 1; k < pts.size(); ++k) {
                const auto& p0 = pts[k - 1];
                const auto& p1 = pts[k];
                if (std::abs(p1.mileageM - p0.mileageM) > std::max(500.0, m_data.totalMileageM * 0.15)) {
                    continue;
                }
                if (p0.spacingStatus == TrackSpacingStatus::TooWide ||
                    p1.spacingStatus == TrackSpacingStatus::TooWide) {
                    painter.setPen(widePen);
                } else if (p0.spacingStatus == TrackSpacingStatus::Overlapping ||
                           p1.spacingStatus == TrackSpacingStatus::Overlapping) {
                    painter.setPen(overlapPen);
                } else {
                    painter.setPen(basePen);
                }
                painter.drawLine(QPointF(xToPx(p0.mileageM), yToPx(p0.speedKmh)),
                                 QPointF(xToPx(p1.mileageM), yToPx(p1.speedKmh)));
            }
        }

        // Interactive hover crosshair
        if (m_hasHover && plotRect.contains(m_hoverPos)) {
            const double hoverMile = ((m_hoverPos.x() - plotRect.left()) / plotRect.width()) * m_data.totalMileageM;
            painter.setPen(QPen(QColor(15, 23, 42, 110), 1.0, Qt::DashLine));
            painter.drawLine(QPointF(m_hoverPos.x(), plotRect.top()),
                             QPointF(m_hoverPos.x(), plotRect.bottom()));

            QStringList speedTags;
            for (const auto& curve : m_data.curves) {
                double bestDiff = 1e9;
                double bestSpd = -1.0;
                TrackSpacingStatus bestSt = TrackSpacingStatus::Normal;
                for (const auto& pt : curve.points) {
                    const double d = std::abs(pt.mileageM - hoverMile);
                    if (d < bestDiff) {
                        bestDiff = d;
                        bestSpd = pt.speedKmh;
                        bestSt = pt.spacingStatus;
                    }
                }
                if (bestDiff < std::max(120.0, m_data.totalMileageM * 0.02) && bestSpd >= 0.0) {
                    const QString dir = curve.isOutbound
                        ? tpft::i18n::tr("去", "Outbound")
                        : tpft::i18n::tr("返", "Return");
                    QString tag;
                    if (bestSt == TrackSpacingStatus::TooWide) tag = tpft::i18n::tr(" [偏宽]", " [Wide Spacing]");
                    else if (bestSt == TrackSpacingStatus::Overlapping) tag = tpft::i18n::tr(" [重合]", " [Overlapping]");
                    speedTags.push_back(QStringLiteral("%1 %2 km/h%3").arg(dir).arg(bestSpd, 0, 'f', 1).arg(tag));
                }
            }

            const QString readout = tpft::i18n::tr("里程 %1 km%2", "Distance: %1 km%2")
                .arg(hoverMile / 1000.0, 0, 'f', 2)
                .arg(speedTags.isEmpty() ? QString() : (QStringLiteral("  |  ") + speedTags.join(QStringLiteral(" / "))));

            const qreal rw = fm.horizontalAdvance(readout) + 16.0;
            qreal rx = m_hoverPos.x() + 10.0;
            if (rx + rw > plotRect.right() - 4) rx = m_hoverPos.x() - rw - 10.0;
            const qreal ry = plotRect.top() + 8.0;

            painter.setPen(QPen(QColor(QStringLiteral("#94A3B8")), 1.0));
            painter.setBrush(QColor(255, 255, 255, 238));
            painter.drawRoundedRect(QRectF(rx, ry, rw, 22.0), 4.0, 4.0);
            painter.setPen(QColor(QStringLiteral("#0F172A")));
            painter.drawText(QPointF(rx + 8.0, ry + 15.0), readout);
        }

        painter.restore();
    }

private:
    TrainReviewPageData m_data;
    QPoint m_hoverPos;
    bool m_hasHover = false;
};

ImportReviewDialog::ImportReviewDialog(const SaveMapData& saveData, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tpft::i18n::tr(
        "标杆车数据核验 — 逐列车速度与路径检查",
        "Benchmark Review — Train Speed and Route Checks"));
    resize(980, 620);
    setMinimumSize(840, 540);
    setModal(true);

    buildPages(saveData);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(20, 16, 20, 16);
    mainLayout->setSpacing(12);

    m_previewBanner = new QWidget(this);
    m_previewBanner->setObjectName(QStringLiteral("importPreviewBanner"));
    m_previewBanner->setStyleSheet(QStringLiteral(
        "QWidget#importPreviewBanner { background: #F1F5F9; border: 1px solid #CBD5E1; "
        "border-radius: 5px; }"));
    auto* previewLayout = new QVBoxLayout(m_previewBanner);
    previewLayout->setContentsMargins(10, 5, 10, 5);
    previewLayout->setSpacing(3);

    m_previewSummaryLabel = new QLabel(m_previewBanner);
    m_previewSummaryLabel->setTextFormat(Qt::PlainText);
    m_previewSummaryLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_previewSummaryLabel->hide();
    previewLayout->addWidget(m_previewSummaryLabel);

    auto* obsoleteRow = new QHBoxLayout();
    m_obsoleteDirectHintLabel = new QLabel(m_previewBanner);
    m_obsoleteDirectHintLabel->setTextFormat(Qt::PlainText);
    m_obsoleteDirectHintLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_obsoleteDirectHintLabel->setStyleSheet(QStringLiteral(
        "background: #FEF3C7; color: #92400E; border-radius: 3px; padding: 2px 5px;"));
    m_obsoleteDirectHintLabel->hide();
    obsoleteRow->addWidget(m_obsoleteDirectHintLabel, 1);
    m_cleanObsoleteDirectCheck = new QCheckBox(m_previewBanner);
    m_cleanObsoleteDirectCheck->setChecked(true);
    m_cleanObsoleteDirectCheck->hide();
    obsoleteRow->addWidget(m_cleanObsoleteDirectCheck);
    previewLayout->addLayout(obsoleteRow);

    m_overwriteCheck = new QCheckBox(tpft::i18n::tr(
        "重测覆写模式：清除本轮命中路段的旧限速/坡度/黑盒后重新写入（改线或降速重录时勾选）",
        "Retest Overwrite Mode: Replace speed limits, gradients and black box data on matched segments "
        "(use after rerouting or reducing speed limits)"),
        m_previewBanner);
    m_overwriteCheck->setChecked(false);
    m_overwriteCheck->setToolTip(tpft::i18n::tr(
        "普通增量导入会保留旧高速包络与高程；若地图刚做过局部改线或降速（如 160→120），"
        "勾选此项可彻底防止命中路段的旧数据残留。",
        "Standard incremental imports retain the previous maximum speed envelope and elevation data. "
        "If you have rerouted a section or reduced its speed limit (e.g. 160 → 120 km/h), "
        "enable this option to remove all previous data from matched segments before importing."));
    previewLayout->addWidget(m_overwriteCheck);
    mainLayout->addWidget(m_previewBanner);

    // Header row
    auto* headerRow = new QHBoxLayout();
    m_trainTitleLabel = new QLabel(this);
    QFont tf = m_trainTitleLabel->font();
    tf.setPointSize(15);
    tf.setBold(true);
    m_trainTitleLabel->setFont(tf);

    m_pageCounterLabel = new QLabel(this);
    m_pageCounterLabel->setStyleSheet(QStringLiteral("color: #475569; font-size: 13px; font-weight: bold;"));

    headerRow->addWidget(m_trainTitleLabel, 1);
    headerRow->addWidget(m_pageCounterLabel);
    mainLayout->addLayout(headerRow);

    // Divergence / anomaly banner
    m_statusBannerLabel = new QLabel(this);
    m_statusBannerLabel->setWordWrap(true);
    m_statusBannerLabel->setContentsMargins(10, 8, 10, 8);
    mainLayout->addWidget(m_statusBannerLabel);

    // Standalone horizontal legend bar above the chart (never overlaps curves)
    auto* legendBar = new QWidget(this);
    legendBar->setStyleSheet(
        QStringLiteral("QWidget { background: #F8FAFC; border: 1px solid #E2E8F0; border-radius: 4px; }"));
    auto* legendRow = new QHBoxLayout(legendBar);
    legendRow->setContentsMargins(10, 5, 10, 5);
    legendRow->setSpacing(16);

    auto addLegendItem = [&](const QString& colorHex, const QString& text) {
        auto* item = new QWidget(legendBar);
        item->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
        auto* hl = new QHBoxLayout(item);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(6);
        auto* swatch = new QLabel(item);
        swatch->setFixedSize(20, 3);
        swatch->setStyleSheet(QStringLiteral("background-color: %1; border-radius: 1px;").arg(colorHex));
        auto* lbl = new QLabel(text, item);
        lbl->setStyleSheet(QStringLiteral("color: #334155; font-size: 11px;"));
        hl->addWidget(swatch);
        hl->addWidget(lbl);
        legendRow->addWidget(item);
    };

    addLegendItem(QStringLiteral("#2563EB"), tpft::i18n::tr("去程速度（左 → 右）", "Outbound Speed (Left → Right)"));
    addLegendItem(QStringLiteral("#0891B2"), tpft::i18n::tr("返程速度（右 → 左）", "Return Speed (Right → Left)"));
    addLegendItem(QStringLiteral("#EF4444"), tpft::i18n::tr("间距偏宽 (>8.5m 疑似走偏)", "Wide Spacing (>8.5m)"));
    addLegendItem(QStringLiteral("#F59E0B"), tpft::i18n::tr("上下行重合 (<1.5m 单线/共轨)", "Overlapping (<1.5m)"));
    legendRow->addStretch(1);
    mainLayout->addWidget(legendBar);

    // Main Speed-vs-Mileage chart
    m_chart = new SpeedProfileChart(this);
    mainLayout->addWidget(m_chart, 1);

    // Footer tip
    auto* tipLabel = new QLabel(
        tpft::i18n::tr(
            "说明：横轴为该车次往返折叠后的沿线里程，纵轴为速度。若发现意料之外的限速点或红色走偏路段，"
            "可取消导入或导入后使用主界面的删除模式仅清理错误路段，并在游戏内 Mod 中清空缓存后重录。",
            "The horizontal axis shows distance along the route, with outbound and return trips aligned. "
            "The vertical axis shows speed. If you spot unexpected speed limits or red sections indicating "
            "a possible route deviation, cancel the import or use Delete Mode in the main window after importing "
            "to remove only the affected segments. Then clear the cache in the in-game mod and record again."),
        this);
    tipLabel->setWordWrap(true);
    tipLabel->setStyleSheet(QStringLiteral("color: #64748B; font-size: 12px;"));
    mainLayout->addWidget(tipLabel);

    // Navigation & Confirm buttons
    auto* btnRow = new QHBoxLayout();
    m_prevBtn = new QPushButton(tpft::i18n::tr("← 上一页", "← Previous"), this);
    m_nextBtn = new QPushButton(tpft::i18n::tr("下一页 →", "Next →"), this);
    m_prevBtn->setMinimumWidth(100);
    m_nextBtn->setMinimumWidth(100);

    auto* cancelBtn = new QPushButton(tpft::i18n::tr("取消导入", "Cancel Import"), this);
    m_confirmBtn = new QPushButton(tpft::i18n::tr("确认导入全部数据", "Confirm Import"), this);
    m_confirmBtn->setMinimumWidth(140);
    m_confirmBtn->setDefault(true);

    btnRow->addWidget(m_prevBtn);
    btnRow->addWidget(m_nextBtn);
    btnRow->addStretch();
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(m_confirmBtn);
    mainLayout->addLayout(btnRow);

    connect(m_prevBtn, &QPushButton::clicked, this, &ImportReviewDialog::onPrevPage);
    connect(m_nextBtn, &QPushButton::clicked, this, &ImportReviewDialog::onNextPage);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_confirmBtn, &QPushButton::clicked, this, &QDialog::accept);

    if (!m_pages.isEmpty()) {
        showPage(0);
    }
}

void ImportReviewDialog::setImportPreview(const SaveImportPreview& preview) {
    m_preview = preview;

    QStringList summary;
    QStringList details;
    auto addDetails = [&details](const QString& title, const QStringList& entries) {
        if (!entries.isEmpty()) {
            details.push_back(title + tpft::i18n::tr("：\n", ":\n") + entries.join(QStringLiteral("\n")));
        }
    };
    if (preview.removedNodeCount > 0 || preview.stitchedSegmentCount > 0 ||
        preview.removedSegmentCount > 0) {
        QString names;
        if (!preview.removedNodeNames.isEmpty()) {
            names = tpft::i18n::tr("（%1）", " (%1)").arg(QFontMetricsF(m_previewSummaryLabel->font())
                .elidedText(preview.removedNodeNames.join(tpft::i18n::tr("、", ", ")), Qt::ElideRight, 140));
        }
        summary.push_back(tpft::i18n::tr(
            "清理已删站 %1 个%2、自动缝合 %3 段、移除旧段 %4 段",
            "Deleted stations removed: %1%2, segments automatically joined: %3, old segments removed: %4")
            .arg(preview.removedNodeCount).arg(names)
            .arg(preview.stitchedSegmentCount).arg(preview.removedSegmentCount));
    }
    if (preview.splitSegmentCount > 0) {
        summary.push_back(tpft::i18n::tr(
            "路径点无损切分 %1 段（保留全部标尺）",
            "Segments split at waypoints: %1 (all ruler data preserved)").arg(preview.splitSegmentCount));
    }
    summary.push_back(tpft::i18n::tr(
        "本轮预计：新增路段 %1 条、更新已有路段 %2 条",
        "Import preview: %1 new segments, %2 existing segments to update")
        .arg(preview.predictedNewSegments).arg(preview.predictedUpdatedSegments));
    addDetails(tpft::i18n::tr("已删站", "Deleted Stations"), preview.removedNodeNames);
    addDetails(tpft::i18n::tr("路径点无损切分", "Lossless Waypoint Splits"), preview.splitSegmentDescriptions);
    addDetails(tpft::i18n::tr("新增路段", "New Segments"), preview.predictedNewSegmentDescriptions);
    addDetails(tpft::i18n::tr("更新已有路段", "Existing Segments to Update"), preview.predictedUpdatedSegmentDescriptions);
    addDetails(tpft::i18n::tr("移除旧段", "Old Segments to Remove"), preview.removedSegmentDescriptions);
    m_previewSummaryLabel->setText(summary.join(QStringLiteral(" | ")));
    m_previewSummaryLabel->setToolTip(details.join(QStringLiteral("\n\n")));
    m_previewSummaryLabel->show();

    QStringList routes;
    for (const auto& candidate : preview.obsoleteDirectCandidates) {
        routes.push_back(tpft::i18n::tr("%1 ↔ %2（新经由 %3）", "%1 ↔ %2 (now via %3)")
            .arg(candidate.nodeAName, candidate.nodeBName, candidate.viaStationName));
    }
    const bool hasCandidates = !routes.isEmpty();
    const QString hint = hasCandidates
        ? tpft::i18n::tr(
              "⚠ 检测到中间插站，以下旧直连段可能已过时：",
              "⚠ New intermediate stations detected. These direct segments may be obsolete: ")
              + routes.join(tpft::i18n::tr("；", "; "))
        : QString();
    m_obsoleteDirectHintLabel->setText(hint);
    m_obsoleteDirectHintLabel->setToolTip(routes.join(QStringLiteral("\n")));
    m_cleanObsoleteDirectCheck->setText(
        tpft::i18n::tr(
            "确认导入时顺手清理上述旧直连路段（共 %1 条）",
            "Remove obsolete direct segments on import (%1)").arg(routes.size()));
    m_cleanObsoleteDirectCheck->setChecked(true);
    m_obsoleteDirectHintLabel->setVisible(hasCandidates);
    m_cleanObsoleteDirectCheck->setVisible(hasCandidates);
}

bool ImportReviewDialog::overwriteMatchedSegments() const {
    return m_overwriteCheck && m_overwriteCheck->isChecked();
}

QStringList ImportReviewDialog::selectedObsoleteDirectSegmentIds() const {
    QStringList ids;
    if (m_cleanObsoleteDirectCheck && m_cleanObsoleteDirectCheck->isChecked()) {
        for (const auto& candidate : m_preview.obsoleteDirectCandidates) {
            ids.push_back(candidate.segmentId);
        }
    }
    return ids;
}

void ImportReviewDialog::buildPages(const SaveMapData& saveData) {
    m_pages.clear();

    for (const RecordedTrack& track : saveData.tracks) {
        const QVector<ReviewPassEvent> rawEvents = detectPassesForReview(track, saveData.nodes);
        if (rawEvents.size() < 2) continue;

        // Discard pre-first-stop depot pull-out events (e.g., passing 临港/上海 before reaching first actual STOP)
        int firstStopIdx = 0;
        for (int i = 0; i < rawEvents.size(); ++i) {
            if (rawEvents[i].isStop) {
                firstStopIdx = i;
                break;
            }
        }
        QVector<ReviewPassEvent> events;
        events.reserve(rawEvents.size() - firstStopIdx);
        for (int i = firstStopIdx; i < rawEvents.size(); ++i) {
            events.push_back(rawEvents[i]);
        }
        if (events.size() < 2) continue;

        // 1. Find the LONGEST simple (no-repeat) station chain across the entire recorded run!
        //    (Fixes mid-line recording starts like 1461 starting at 苏州 missing 上海,
        //     and depot-pullout repeats like 昆山-上海-杭州 truncating at 昆山-上海!)
        QVector<QString> chain;
        for (int start = 0; start < events.size(); ++start) {
            QVector<QString> cand;
            QSet<QString> seen;
            for (int j = start; j < events.size(); ++j) {
                if (seen.contains(events[j].nodeId)) break;
                seen.insert(events[j].nodeId);
                cand.push_back(events[j].nodeId);
            }
            if (cand.size() > chain.size()) {
                chain = std::move(cand);
            }
        }
        if (chain.size() < 2) continue;

        QMap<QString, int> chainIdx;
        for (int idx = 0; idx < chain.size(); ++idx) {
            chainIdx.insert(chain[idx], idx);
        }

        // Orient chain so the game line's FIRST stop (stopNodeIds[0]) is ALWAYS on the left!
        if (saveData.lines.contains(track.lineId)) {
            const auto& stops = saveData.lines[track.lineId].stopNodeIds;
            if (!stops.isEmpty()) {
                const QString& firstStopId = stops.first();
                const int posInChain = chain.indexOf(firstStopId);
                if (posInChain > chain.size() / 2) {
                    std::reverse(chain.begin(), chain.end());
                    chainIdx.clear();
                    for (int idx = 0; idx < chain.size(); ++idx) {
                        chainIdx.insert(chain[idx], idx);
                    }
                }
            }
        }

        // 2. Measure mileage between consecutive stations in chain
        QVector<double> segLens(chain.size() - 1, 0.0);
        for (int e = 0; e + 1 < events.size(); ++e) {
            const auto& evA = events[e];
            const auto& evB = events[e + 1];
            if (!chainIdx.contains(evA.nodeId) || !chainIdx.contains(evB.nodeId)) continue;
            const int iA = chainIdx[evA.nodeId];
            const int iB = chainIdx[evB.nodeId];
            if (std::abs(iB - iA) != 1) continue;
            const int slot = std::min(iA, iB);
            if (segLens[slot] > 1.0) continue;

            double len = 0.0;
            const int lo = std::min(evA.sampleIdx, evB.sampleIdx);
            const int hi = std::max(evA.sampleIdx, evB.sampleIdx);
            for (int k = lo; k < hi; ++k) {
                const auto& p0 = track.points[k];
                const auto& p1 = track.points[k + 1];
                if (p0.state == 2 || p1.state == 2) continue;
                const double dt = std::max(0.0, p1.timeSec - p0.timeSec);
                const double dp = dist2D(p0.x, p0.y, p1.x, p1.y);
                const double maxR = std::max(30.0, (p0.speedMs + p1.speedMs) * dt * 1.5 + 5.0);
                len += (dp > maxR) ? (0.5 * (p0.speedMs + p1.speedMs) * dt) : dp;
            }
            segLens[slot] = std::max(len, 100.0);
        }

        // Fill any missing consecutive distance with Euclidean fallback
        for (int s = 0; s < segLens.size(); ++s) {
            if (segLens[s] <= 1.0) {
                const auto& n0 = saveData.nodes[chain[s]];
                const auto& n1 = saveData.nodes[chain[s + 1]];
                segLens[s] = std::max(100.0, dist2D(n0.x, n0.y, n1.x, n1.y));
            }
        }

        TrainReviewPageData page;
        const QString coachSuffix = !track.firstCoachName.isEmpty()
            ? QStringLiteral(" · %1").arg(track.firstCoachName)
            : QString();
        page.trainTitle = tpft::i18n::tr("%1（%2%3 · %4）", "%1 (%2%3 · %4)")
            .arg(track.lineName, track.vehicleName, coachSuffix, track.sessionLabel);

        double accM = 0.0;
        for (int s = 0; s < chain.size(); ++s) {
            ChartStationTick tk;
            tk.nodeId = chain[s];
            tk.name = saveData.nodes.contains(tk.nodeId) ? saveData.nodes[tk.nodeId].name : tk.nodeId;
            tk.mileageM = accM;
            page.stations.push_back(tk);
            if (s < segLens.size()) accM += segLens[s];
        }
        page.totalMileageM = accM;

        // 3. Fold all outbound & return legs onto [0, totalMileageM]
        QVector<int> outboundCurveIndices;
        QVector<int> returnCurveIndices;

        for (int e = 0; e + 1 < events.size(); ++e) {
            const auto& evA = events[e];
            const auto& evB = events[e + 1];
            if (!chainIdx.contains(evA.nodeId) || !chainIdx.contains(evB.nodeId)) continue;
            const int iA = chainIdx[evA.nodeId];
            const int iB = chainIdx[evB.nodeId];
            if (iA == iB) continue;

            const bool isOutbound = (iB > iA);
            const double startMile = page.stations[iA].mileageM;
            const double endMile = page.stations[iB].mileageM;

            const int lo = std::min(evA.sampleIdx, evB.sampleIdx);
            const int hi = std::max(evA.sampleIdx, evB.sampleIdx);
            if (hi <= lo) continue;

            QVector<double> legCum(hi - lo + 1, 0.0);
            for (int k = lo + 1; k <= hi; ++k) {
                const auto& p0 = track.points[k - 1];
                const auto& p1 = track.points[k];
                double step = 0.0;
                if (p0.state != 2 && p1.state != 2) {
                    const double dt = std::max(0.0, p1.timeSec - p0.timeSec);
                    const double dp = dist2D(p0.x, p0.y, p1.x, p1.y);
                    const double maxR = std::max(30.0, (p0.speedMs + p1.speedMs) * dt * 1.5 + 5.0);
                    step = (dp > maxR) ? (0.5 * (p0.speedMs + p1.speedMs) * dt) : dp;
                }
                legCum[k - lo] = legCum[k - lo - 1] + step;
            }
            const double totalLegLen = std::max(1.0, legCum.back());

            ChartCurve legCurve;
            legCurve.isOutbound = isOutbound;
            legCurve.points.reserve(hi - lo + 1);
            for (int k = lo; k <= hi; ++k) {
                const auto& pt = track.points[k];
                const double frac = legCum[k - lo] / totalLegLen;
                ChartCurvePoint cp;
                cp.mileageM = startMile + frac * (endMile - startMile);
                cp.speedKmh = pt.speedMs * 3.6;
                cp.worldX = pt.x;
                cp.worldY = pt.y;
                page.maxSpeedKmh = std::max(page.maxSpeedKmh, cp.speedKmh);
                legCurve.points.push_back(cp);
            }
            const int idx = page.curves.size();
            page.curves.push_back(std::move(legCurve));
            if (isOutbound) outboundCurveIndices.push_back(idx);
            else returnCurveIndices.push_back(idx);
        }

        // 4. Exact point-to-segment perpendicular spacing check between Up & Down legs
        //    Only exclude the two terminus turnaround zones (~550m for a 500m train reversing end-to-end);
        //    intermediate stations (like 镇江 with an island platform) are NOT masked so their real spacing shows!
        if (!outboundCurveIndices.isEmpty() && !returnCurveIndices.isEmpty()) {
            const double termMarginM = std::min(550.0, page.totalMileageM * 0.15);
            auto isNearTerminus = [&](double mileM) -> bool {
                return (mileM < termMarginM) || (page.totalMileageM - mileM < termMarginM);
            };

            // Compute overall opposite-direction mileage coverage so we only skip genuinely unrecorded ends
            auto checkDirection = [&](const QVector<int>& srcIndices, const QVector<int>& oppIndices) {
                double oppGlobalMin = 1e9;
                double oppGlobalMax = -1e9;
                for (int oi : oppIndices) {
                    const auto& opp = page.curves[oi].points;
                    if (opp.size() < 2) continue;
                    oppGlobalMin = std::min({oppGlobalMin, opp.front().mileageM, opp.back().mileageM});
                    oppGlobalMax = std::max({oppGlobalMax, opp.front().mileageM, opp.back().mileageM});
                }

                for (int si : srcIndices) {
                    auto& curvePts = page.curves[si].points;
                    QVector<double> perpDists(curvePts.size(), -1.0);
                    for (int pi = 0; pi < curvePts.size(); ++pi) {
                        const auto& pt = curvePts[pi];
                        if (isNearTerminus(pt.mileageM)) continue;
                        if (pt.mileageM < oppGlobalMin + 30.0 || pt.mileageM > oppGlobalMax - 30.0) continue;

                        double bestPerpDist = std::numeric_limits<double>::max();
                        for (int oi : oppIndices) {
                            const auto& opp = page.curves[oi].points;
                            if (opp.size() < 2) continue;
                            const double oppMin = std::min(opp.front().mileageM, opp.back().mileageM);
                            const double oppMax = std::max(opp.front().mileageM, opp.back().mileageM);
                            // Allow 600m overlap across station boundaries so adjacent legs stay seamlessly continuous
                            if (pt.mileageM < oppMin - 600.0 || pt.mileageM > oppMax + 600.0) continue;

                            for (int k = 1; k < opp.size(); ++k) {
                                const auto& a = opp[k - 1];
                                const auto& b = opp[k];
                                if (dist2D(a.worldX, a.worldY, b.worldX, b.worldY) > 80.0) continue;
                                const double d = pointToSegmentDist2D(
                                    pt.worldX, pt.worldY, a.worldX, a.worldY, b.worldX, b.worldY);
                                if (d < bestPerpDist) bestPerpDist = d;
                            }
                        }
                        if (bestPerpDist < 1e8) {
                            perpDists[pi] = bestPerpDist;
                        }
                    }

                    // Require >= 3 consecutive samples to flag TooWide (> 8.5m) or Overlapping (< 1.5m)
                    int pi = 0;
                    while (pi < curvePts.size()) {
                        if (perpDists[pi] > 8.5) {
                            int pj = pi;
                            while (pj < curvePts.size() && perpDists[pj] > 8.5) ++pj;
                            if (pj - pi >= 3) {
                                for (int k = pi; k < pj; ++k) {
                                    curvePts[k].spacingStatus = TrackSpacingStatus::TooWide;
                                    page.maxDivergenceM = std::max(page.maxDivergenceM, perpDists[k]);
                                    ++page.wideWarningCount;
                                }
                            }
                            pi = pj;
                        } else if (perpDists[pi] >= 0.0 && perpDists[pi] < 1.5) {
                            int pj = pi;
                            while (pj < curvePts.size() && perpDists[pj] >= 0.0 && perpDists[pj] < 1.5) ++pj;
                            if (pj - pi >= 3) {
                                for (int k = pi; k < pj; ++k) {
                                    curvePts[k].spacingStatus = TrackSpacingStatus::Overlapping;
                                    ++page.overlapWarningCount;
                                }
                            }
                            pi = pj;
                        } else {
                            ++pi;
                        }
                    }
                }
            };

            checkDirection(outboundCurveIndices, returnCurveIndices);
            checkDirection(returnCurveIndices, outboundCurveIndices);

            // Propagate warning status symmetrically by mileage so BOTH Up & Down curves
            // always highlight Red/Amber together at the same flagged section!
            QVector<QPair<double, double>> wideSpans;
            QVector<QPair<double, double>> overlapSpans;
            for (const auto& curve : page.curves) {
                const auto& pts = curve.points;
                int i = 0;
                while (i < pts.size()) {
                    const TrackSpacingStatus st = pts[i].spacingStatus;
                    if (st == TrackSpacingStatus::Normal) {
                        ++i;
                        continue;
                    }
                    int j = i;
                    double lo = pts[i].mileageM;
                    double hi = pts[i].mileageM;
                    while (j < pts.size() && pts[j].spacingStatus == st) {
                        lo = std::min(lo, pts[j].mileageM);
                        hi = std::max(hi, pts[j].mileageM);
                        ++j;
                    }
                    if (st == TrackSpacingStatus::TooWide) wideSpans.push_back({lo, hi});
                    else if (st == TrackSpacingStatus::Overlapping) overlapSpans.push_back({lo, hi});
                    i = j;
                }
            }
            if (!wideSpans.isEmpty() || !overlapSpans.isEmpty()) {
                for (auto& curve : page.curves) {
                    for (auto& pt : curve.points) {
                        if (pt.spacingStatus == TrackSpacingStatus::TooWide) continue;
                        bool inWide = false;
                        for (const auto& sp : wideSpans) {
                            if (pt.mileageM >= sp.first - 15.0 && pt.mileageM <= sp.second + 15.0) {
                                inWide = true;
                                break;
                            }
                        }
                        if (inWide) {
                            pt.spacingStatus = TrackSpacingStatus::TooWide;
                            continue;
                        }
                        if (pt.spacingStatus == TrackSpacingStatus::Normal) {
                            for (const auto& sp : overlapSpans) {
                                if (pt.mileageM >= sp.first - 15.0 && pt.mileageM <= sp.second + 15.0) {
                                    pt.spacingStatus = TrackSpacingStatus::Overlapping;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }

        m_pages.push_back(std::move(page));
    }
}

void ImportReviewDialog::showPage(int index) {
    if (index < 0 || index >= m_pages.size()) return;
    m_currentIndex = index;

    const TrainReviewPageData& page = m_pages[index];
    m_trainTitleLabel->setText(page.trainTitle);
    m_pageCounterLabel->setText(
        tpft::i18n::tr("第 %1 / %2 页", "Page %1 / %2").arg(index + 1).arg(m_pages.size()));

    if (page.wideWarningCount > 0 || page.overlapWarningCount > 0) {
        QStringList notes;
        if (page.wideWarningCount > 0) {
            notes.push_back(tpft::i18n::tr(
                                "红色段：上下行间距 >8.5m（最大 %1 m，疑似走错股道或分线绕行）",
                                "Red: Wide Spacing (>8.5m), maximum %1 m (possible wrong track or detour)")
                                .arg(page.maxDivergenceM, 0, 'f', 1));
        }
        if (page.overlapWarningCount > 0) {
            notes.push_back(tpft::i18n::tr(
                "琥珀黄段：上下行重合 <1.5m（单线或上下行共轨）",
                "Amber: Overlapping (<1.5m), indicating a single track or shared track in both directions"));
        }
        m_statusBannerLabel->setStyleSheet(
            QStringLiteral("background: #FFFBEB; border: 1px solid #FCD34D; border-radius: 5px; "
                           "color: #92400E; font-weight: bold;"));
        m_statusBannerLabel->setText(
            tpft::i18n::tr(
                "⚠ 路径提醒（非报错，仅提示核查）：%1。如确认线路设计如此、没有问题，直接放行导入即可。",
                "⚠ Route advisory: %1. This is a warning only. If the track layout is intentional, "
                "you can proceed with the import.")
                .arg(notes.join(tpft::i18n::tr("；", "; "))));
    } else {
        m_statusBannerLabel->setStyleSheet(
            QStringLiteral("background: #F0FDF4; border: 1px solid #86EFAC; border-radius: 5px; "
                           "color: #166534;"));
        m_statusBannerLabel->setText(
            tpft::i18n::tr(
                "✓ 上下行复线间距正常（1.5–7.5 m，里程 %1 km，峰值速度 %2 km/h），可结合曲线检查是否存在意外限速点。",
                "✓ Normal double-track spacing (1.5–7.5 m, distance: %1 km, peak speed: %2 km/h). "
                "Check the speed curves for unexpected speed limits.")
                .arg(page.totalMileageM / 1000.0, 0, 'f', 2)
                .arg(page.maxSpeedKmh, 0, 'f', 1));
    }

    m_chart->setPageData(page);
    m_prevBtn->setEnabled(index > 0);
    m_nextBtn->setEnabled(index + 1 < m_pages.size());
}

void ImportReviewDialog::onPrevPage() {
    if (m_currentIndex > 0) showPage(m_currentIndex - 1);
}

void ImportReviewDialog::onNextPage() {
    if (m_currentIndex + 1 < m_pages.size()) showPage(m_currentIndex + 1);
}

}  // namespace tpft
