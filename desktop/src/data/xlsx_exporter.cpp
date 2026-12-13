#include "data/xlsx_exporter.h"

#include "core/estimator.h"
#include "core/i18n.h"
#include "core/types.h"

#include "xlsxdocument.h"
#include "xlsxformat.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace tpft {

namespace {

QString nodeDisplayName(const ProfilerModel& model, const QString& nodeId) {
    const auto it = model.nodes.constFind(nodeId);
    return (it != model.nodes.constEnd()) ? it->name : nodeId;
}

QString formatMmSs(double sec) {
    const int total = std::max(0, static_cast<int>(std::llround(sec)));
    const int mins = total / 60;
    const int rem = total % 60;
    return QStringLiteral("%1:%2").arg(mins, 2, 10, QLatin1Char('0')).arg(rem, 2, 10, QLatin1Char('0'));
}

QString formatHhMmSs(double sec) {
    const int total = std::max(0, static_cast<int>(std::llround(sec)));
    const int hrs = total / 3600;
    const int mins = (total % 3600) / 60;
    const int rem = total % 60;
    return QStringLiteral("%1:%2:%3")
        .arg(hrs, 2, 10, QLatin1Char('0'))
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(rem, 2, 10, QLatin1Char('0'));
}

std::vector<std::pair<double, double>> mirrorProfile(
    const QVector<QPair<double, double>>& src,
    double totalLenM) {
    std::vector<std::pair<double, double>> out;
    out.reserve(static_cast<size_t>(src.size()));
    for (int i = src.size() - 1; i >= 0; --i) {
        const double d = std::max(0.0, totalLenM - src[i].first);
        out.emplace_back(d, src[i].second);
    }
    return out;
}

tpf2::NetworkGraph buildEstimationGraph(const ProfilerModel& model,
                                        const RulerProfile& ruler,
                                        const ExportRoutePlan& plan) {
    tpf2::NetworkGraph graph;
    const std::string trainType = ruler.id.toStdString();

    for (auto it = model.nodes.constBegin(); it != model.nodes.constEnd(); ++it) {
        tpf2::NodeInfo ni;
        ni.id = it->id.toStdString();
        ni.name = it->name.toStdString();
        ni.pos = {it->x, it->y, it->z};
        ni.isWaypoint = it->isWaypoint;
        graph.nodes.emplace(ni.id, std::move(ni));
    }

    if (ruler.dynamics.valid && !ruler.dynamics.accelCurve.isEmpty() && ruler.dynamics.decelMs2 > 0.0) {
        tpf2::TrainDynamics dyn;
        dyn.trainType = trainType;
        dyn.trainLengthM = ruler.dynamics.trainLengthM;
        dyn.maxSpeedMs = ruler.dynamics.maxSpeedMs;
        dyn.decelMs2 = ruler.dynamics.decelMs2;
        dyn.slopeCoeff = ruler.dynamics.slopeCoeff;
        for (const auto& b : ruler.dynamics.accelCurve) {
            dyn.accelCurve.push_back({b.first, b.second});
        }
        graph.trainDynamics[trainType] = std::move(dyn);
    }

    for (int i = 0; i < plan.segmentIds.size(); ++i) {
        const QString& segId = plan.segmentIds[i];
        const QString& nodeA = plan.fullNodeIds[i];
        const QString& nodeB = plan.fullNodeIds[i + 1];

        const auto segIt = model.segments.constFind(segId);
        const auto rIt = ruler.segments.constFind(segId);
        if (segIt == model.segments.constEnd() || rIt == ruler.segments.constEnd()) continue;

        const PhysicalSegment& ps = segIt.value();
        const RulerSegmentData& rsd = rIt.value();
        const bool isFwd = (ps.fromNodeId == nodeA);
        const std::string dirSegId = segId.toStdString() + (isFwd ? "|fwd" : "|rev");

        const double lenM = isFwd
            ? (ps.lengthFwdM > 1.0 ? ps.lengthFwdM : ps.lengthM)
            : (ps.lengthRevM > 1.0 ? ps.lengthRevM : ps.lengthM);

        tpf2::SegmentData sd;
        sd.segmentId = dirSegId;
        sd.fromId = nodeA.toStdString();
        sd.toId = nodeB.toStdString();
        sd.lengthM = lenM;

        const auto& primaryZ = isFwd ? ps.zProfileFwd : ps.zProfileRev;
        const auto& oppositeZ = isFwd ? ps.zProfileRev : ps.zProfileFwd;
        if (!primaryZ.isEmpty()) {
            for (const auto& p : primaryZ) sd.zProfile.emplace_back(p.first, p.second);
        } else if (!oppositeZ.isEmpty()) {
            sd.zProfile = mirrorProfile(oppositeZ, lenM);
        }

        const auto& primarySL = isFwd ? ps.speedLimitFwd : ps.speedLimitRev;
        const auto& oppositeSL = isFwd ? ps.speedLimitRev : ps.speedLimitFwd;
        if (!primarySL.isEmpty()) {
            for (const auto& p : primarySL) sd.speedLimitEnvelope.emplace_back(p.first, p.second);
        } else if (!oppositeSL.isEmpty()) {
            sd.speedLimitEnvelope = mirrorProfile(oppositeSL, lenM);
        }

        graph.segments[dirSegId] = std::move(sd);

        const StoredDepartureBox& dep = isFwd ? rsd.depFwd : rsd.depRev;
        if (dep.valid) {
            tpf2::DepartureBlackBox dbox;
            dbox.segmentId = dirSegId;
            dbox.stationId = nodeA.toStdString();
            dbox.trainType = trainType;
            dbox.exitDistAfterStationM = dep.exitDistAfterStationM;
            dbox.exitSpeedMs = dep.exitSpeedMs;
            // Priority: per-train override > ruler effective door-closing animation > raw box doorAnim
            const double effectiveClose = (plan.overrideDoorCloseSec >= 0.0)
                ? plan.overrideDoorCloseSec
                : ((ruler.effectiveDoorCloseSec() > 0.0) ? ruler.effectiveDoorCloseSec() : dep.doorAnimTimeSec);
            dbox.internalTimeSec = std::max(0.0, dep.internalTimeSec - dep.doorAnimTimeSec + effectiveClose);
            dbox.doorAnimTimeSec = effectiveClose;
            graph.departureBoxes[tpf2::NetworkGraph::typedKey(dirSegId, trainType)] = dbox;
        }

        const StoredArrivalBox& arr = isFwd ? rsd.arrFwd : rsd.arrRev;
        if (arr.valid) {
            tpf2::ArrivalBlackBox abox;
            abox.segmentId = dirSegId;
            abox.stationId = nodeB.toStdString();
            abox.trainType = trainType;
            abox.entryDistBeforeStationM = arr.entryDistBeforeStationM;
            abox.entrySpeedMs = arr.entrySpeedMs;
            abox.internalTimeSec = arr.internalTimeSec;
            graph.arrivalBoxes[tpf2::NetworkGraph::typedKey(dirSegId, trainType)] = abox;
        }
    }

    for (auto it = ruler.passThroughBoxes.constBegin(); it != ruler.passThroughBoxes.constEnd(); ++it) {
        const StoredPassThroughBox& box = it.value();
        if (!box.valid || box.throatSpeedProfile.isEmpty()) continue;
        const QStringList parts = it.key().split(QStringLiteral("->"));
        if (parts.size() != 2) continue;

        tpf2::PassThroughBlackBox ptbox;
        ptbox.inSegmentId = parts[0].toStdString();
        ptbox.outSegmentId = parts[1].toStdString();
        ptbox.trainType = trainType;
        ptbox.preDistM = box.preDistM;
        ptbox.postDistM = box.postDistM;
        for (const auto& sample : box.throatSpeedProfile) {
            ptbox.throatSpeedProfile.push_back({sample.first, sample.second});
        }
        const auto key = tpf2::NetworkGraph::passThroughKey(ptbox.inSegmentId, ptbox.outSegmentId, trainType);
        graph.passThroughBoxes[key] = std::move(ptbox);
    }

    return graph;
}

}  // namespace

ExportResult validateExportRoute(const ProfilerModel& model, const ExportRoutePlan& plan) {
    ExportResult res;

    if (plan.fullNodeIds.size() < 2 || plan.segmentIds.size() != plan.fullNodeIds.size() - 1) {
        res.errorSummary = tpft::i18n::tr("所选交路不完整（至少需要 2 座车站与 1 条连通路段）。", "The selected route is incomplete (at least 2 stations and 1 connecting segment are required).");
        return res;
    }

    const RulerProfile* ruler = model.findRuler(plan.rulerId);
    if (!ruler) {
        res.errorSummary = tpft::i18n::tr("未找到当前锁定的标尺数据。", "The currently locked timing profile could not be found.");
        return res;
    }

    if (!ruler->dynamics.valid || ruler->dynamics.accelCurve.isEmpty() || ruler->dynamics.decelMs2 <= 0.0) {
        res.missingItems.push_back(
            tpft::i18n::tr("标尺「%1」缺少真实动力学标定数据（请点击顶部「导入/核验存档」重新标定存档数据）", "Timing profile \"%1\" lacks calibrated train dynamics data (click \"Import/Verify Save\" at the top to recalibrate from the savegame).")
                .arg(ruler->name));
    }

    QSet<QString> effectiveStops = plan.stopNodeIds;
    effectiveStops.insert(plan.fullNodeIds.first());
    effectiveStops.insert(plan.fullNodeIds.last());

    for (int i = 0; i < plan.segmentIds.size(); ++i) {
        const QString& segId = plan.segmentIds[i];
        const QString& nodeA = plan.fullNodeIds[i];
        const QString& nodeB = plan.fullNodeIds[i + 1];
        const QString nameA = nodeDisplayName(model, nodeA);
        const QString nameB = nodeDisplayName(model, nodeB);

        const auto segIt = model.segments.constFind(segId);
        if (segIt == model.segments.constEnd()) {
            res.missingItems.push_back(
                tpft::i18n::tr("区间「%1 → %2」的物理路段已被删除或不存在", "The physical segment for section \"%1 → %2\" has been deleted or does not exist.").arg(nameA, nameB));
            continue;
        }
        const PhysicalSegment& seg = segIt.value();
        const QString segLabel = QStringLiteral("%1 ↔ %2 (#%3)").arg(nameA, nameB).arg(seg.parallelIndex);

        const auto rIt = ruler->segments.constFind(segId);
        if (rIt == ruler->segments.constEnd() || !rIt->hasBodyData) {
            res.missingItems.push_back(
                tpft::i18n::tr("区间「%1」在标尺「%2」下完全未采集运行数据", "No running data has been recorded for section \"%1\" in timing profile \"%2\".").arg(segLabel, ruler->name));
            continue;
        }

        const RulerSegmentData& rsd = rIt.value();
        const bool aIsCanonFrom = (seg.fromNodeId == nodeA);
        const bool aHasStop = aIsCanonFrom ? rsd.fromHasStop : rsd.toHasStop;
        const bool aHasPass = aIsCanonFrom ? rsd.fromHasPassThrough : rsd.toHasPassThrough;
        const bool bHasStop = aIsCanonFrom ? rsd.toHasStop : rsd.fromHasStop;
        const bool bHasPass = aIsCanonFrom ? rsd.toHasPassThrough : rsd.fromHasPassThrough;

        const bool aNeedsStop = (i == 0)
            || ((plan.stopFlags.size() == plan.fullNodeIds.size())
                    ? plan.stopFlags[i]
                    : effectiveStops.contains(nodeA));
        const bool bNeedsStop = (i + 1 == plan.fullNodeIds.size() - 1)
            || ((plan.stopFlags.size() == plan.fullNodeIds.size())
                    ? plan.stopFlags[i + 1]
                    : effectiveStops.contains(nodeB));
        const bool aIsWp = model.nodes.value(nodeA).isWaypoint;
        const bool bIsWp = model.nodes.value(nodeB).isWaypoint;

        if (aIsWp && aNeedsStop) {
            res.missingItems.push_back(
                tpft::i18n::tr("区间「%1」中的路径点「%2」仅允许通过，不能作为停站、始发站或终到站。", "Waypoint \"%2\" in section \"%1\" is pass-through only and cannot be a stop, origin, or destination.").arg(segLabel, nameA));
        } else if (aNeedsStop && !aHasStop) {
            res.missingItems.push_back(
                tpft::i18n::tr("区间「%1」在「%2」缺少停站/发车数据", "Section \"%1\" lacks stop/departure data at \"%2\".").arg(segLabel, nameA));
        } else if (aNeedsStop) {
            const StoredDepartureBox& dep = aIsCanonFrom ? rsd.depFwd : rsd.depRev;
            if (!dep.valid) {
                res.missingItems.push_back(
                    tpft::i18n::tr("区间「%1」缺少「%2 → %3」方向的发车咽喉标定数据", "Section \"%1\" lacks departure throat calibration data for the \"%2 → %3\" direction.").arg(segLabel, nameA, nameB));
            }
        } else if (!aNeedsStop && !aHasPass) {
            res.missingItems.push_back(
                tpft::i18n::tr("区间「%1」在「%2」缺少跨站通过数据", "Section \"%1\" lacks pass-through data at \"%2\".").arg(segLabel, nameA));
        }

        if (bIsWp && bNeedsStop) {
            res.missingItems.push_back(
                tpft::i18n::tr("区间「%1」中的路径点「%2」仅允许通过，不能作为停站、始发站或终到站。", "Waypoint \"%2\" in section \"%1\" is pass-through only and cannot be a stop, origin, or destination.").arg(segLabel, nameB));
        } else if (bNeedsStop && !bHasStop) {
            res.missingItems.push_back(
                tpft::i18n::tr("区间「%1」在「%2」缺少停站/到站数据", "Section \"%1\" lacks stop/arrival data at \"%2\".").arg(segLabel, nameB));
        } else if (bNeedsStop) {
            const StoredArrivalBox& arr = aIsCanonFrom ? rsd.arrFwd : rsd.arrRev;
            if (!arr.valid) {
                res.missingItems.push_back(
                    tpft::i18n::tr("区间「%1」缺少「%2 → %3」方向的到站咽喉标定数据", "Section \"%1\" lacks arrival throat calibration data for the \"%2 → %3\" direction.").arg(segLabel, nameA, nameB));
            }
        } else if (!bNeedsStop && !bHasPass) {
            res.missingItems.push_back(
                tpft::i18n::tr("区间「%1」在「%2」缺少跨站通过数据", "Section \"%1\" lacks pass-through data at \"%2\".").arg(segLabel, nameB));
        }

        // Strict junction pass-through independence check:
        // Passing non-stop through intermediate station B from seg(i-1) into seg(i) requires
        // an actual recorded direct transition (seg(i-1) | seg(i)) at B under this ruler!
        if (i >= 1 && !aNeedsStop) {
            const QString& prevSegId = plan.segmentIds[i - 1];
            if (!ruler->hasPassThroughTransition(prevSegId, segId)) {
                const QString prevNodeName = nodeDisplayName(model, plan.fullNodeIds[i - 1]);
                res.missingItems.push_back(
                    tpft::i18n::tr("交汇站「%1」缺少从「%2↔%1」直通「%1↔%3」的跨站通过数据（不同交汇径路不可混用；若在该站停站则不受限制）", "Junction station \"%1\" lacks pass-through data from \"%2↔%1\" to \"%1↔%3\" (data from different junction routes cannot be mixed; this restriction does not apply if the train stops here).")
                        .arg(nameA, prevNodeName, nameB));
            }
        }
    }

    if (!res.missingItems.isEmpty()) {
        res.errorSummary = tpft::i18n::tr("当前标尺「%1」数据不足，无法生成该车次时刻表，缺少以下 %2 项数据：", "Timing profile \"%1\" has insufficient data to generate this train's timetable. Missing items: %2")
            .arg(ruler->name)
            .arg(res.missingItems.size());
        return res;
    }

    res.ok = true;
    return res;
}

QVector<double> estimatePlanLegTimesSec(const ProfilerModel& model, const ExportRoutePlan& plan) {
    QVector<double> out(plan.fullNodeIds.size(), -1.0);
    if (plan.fullNodeIds.size() < 2 || plan.segmentIds.size() != plan.fullNodeIds.size() - 1) {
        return out;
    }
    const RulerProfile* ruler = model.findRuler(plan.rulerId);
    if (!ruler) return out;

    const ExportResult chk = validateExportRoute(model, plan);
    if (!chk.ok) return out;

    QSet<QString> effectiveStops = plan.stopNodeIds;
    effectiveStops.insert(plan.fullNodeIds.first());
    effectiveStops.insert(plan.fullNodeIds.last());
    const bool useFlags = (plan.stopFlags.size() == plan.fullNodeIds.size());

    const tpf2::NetworkGraph graph = buildEstimationGraph(model, *ruler, plan);
    std::vector<tpf2::RouteStopSpec> route;
    route.reserve(static_cast<size_t>(plan.fullNodeIds.size()));
    for (int i = 0; i < plan.fullNodeIds.size(); ++i) {
        tpf2::RouteStopSpec spec;
        spec.nodeId = plan.fullNodeIds[i].toStdString();
        spec.isStop = (i == 0 || i == plan.fullNodeIds.size() - 1)
            ? true
            : (useFlags ? plan.stopFlags[i] : effectiveStops.contains(plan.fullNodeIds[i]));
        if (i < plan.segmentIds.size()) {
            const QString& segId = plan.segmentIds[i];
            const PhysicalSegment& ps = model.segments[segId];
            const bool isFwd = (ps.fromNodeId == plan.fullNodeIds[i]);
            spec.segmentId = segId.toStdString() + (isFwd ? "|fwd" : "|rev");
        }
        route.push_back(std::move(spec));
    }

    const tpf2::EstimationResult est = tpf2::estimateRoute(
        graph, "preview", ruler->id.toStdString(), route);
    if (!est.ok || est.stops.size() != static_cast<size_t>(plan.fullNodeIds.size())) {
        return out;
    }
    out[0] = 0.0;
    for (int i = 1; i < plan.fullNodeIds.size(); ++i) {
        out[i] = std::max(0.0, est.stops[i].cumRunTimeSec - est.stops[i - 1].cumRunTimeSec);
    }
    return out;
}

ExportResult exportRouteToXlsx(const ProfilerModel& model,
                               const ExportRoutePlan& plan,
                               const QString& outputXlsxPath) {
    ExportResult res = validateExportRoute(model, plan);
    if (!res.ok) return res;

    const RulerProfile* ruler = model.findRuler(plan.rulerId);
    QSet<QString> effectiveStops = plan.stopNodeIds;
    effectiveStops.insert(plan.fullNodeIds.first());
    effectiveStops.insert(plan.fullNodeIds.last());
    const bool useFlags = (plan.stopFlags.size() == plan.fullNodeIds.size());
    auto isStopAt = [&](int idx) -> bool {
        if (idx == 0 || idx == plan.fullNodeIds.size() - 1) return true;
        return useFlags ? plan.stopFlags[idx] : effectiveStops.contains(plan.fullNodeIds[idx]);
    };

    // Build directional NetworkGraph & run real physics-based timetable estimation
    const tpf2::NetworkGraph graph = buildEstimationGraph(model, *ruler, plan);
    std::vector<tpf2::RouteStopSpec> route;
    route.reserve(static_cast<size_t>(plan.fullNodeIds.size()));
    for (int i = 0; i < plan.fullNodeIds.size(); ++i) {
        tpf2::RouteStopSpec spec;
        spec.nodeId = plan.fullNodeIds[i].toStdString();
        spec.isStop = isStopAt(i);
        if (i < plan.segmentIds.size()) {
            const QString& segId = plan.segmentIds[i];
            const PhysicalSegment& ps = model.segments[segId];
            const bool isFwd = (ps.fromNodeId == plan.fullNodeIds[i]);
            spec.segmentId = segId.toStdString() + (isFwd ? "|fwd" : "|rev");
        }
        route.push_back(std::move(spec));
    }

    const tpf2::EstimationResult est = tpf2::estimateRoute(
        graph, plan.trainName.toStdString(), ruler->id.toStdString(), route);
    if (!est.ok || est.stops.size() != static_cast<size_t>(plan.fullNodeIds.size())) {
        res.ok = false;
        res.errorSummary = tpft::i18n::tr("动力学推演计算失败：%1", "Train dynamics simulation failed: %1")
            .arg(QString::fromStdString(est.errorMsg));
        return res;
    }

    QXlsx::Document xlsx;
    const QStringList sheets = xlsx.sheetNames();
    if (!sheets.isEmpty()) {
        xlsx.renameSheet(sheets.first(), tpft::i18n::tr("时刻表", "Timetable"));
    }

    QXlsx::Format titleFmt;
    titleFmt.setFontBold(true);
    titleFmt.setFontSize(13);

    QXlsx::Format metaFmt;
    metaFmt.setFontColor(QColor(QStringLiteral("#475569")));
    metaFmt.setFontSize(10);

    QXlsx::Format headerFmt;
    headerFmt.setFontBold(true);
    headerFmt.setPatternBackgroundColor(QColor(QStringLiteral("#DBEAFE")));
    headerFmt.setFontColor(QColor(QStringLiteral("#1E3A8A")));
    headerFmt.setHorizontalAlignment(QXlsx::Format::AlignHCenter);
    headerFmt.setBorderStyle(QXlsx::Format::BorderThin);

    QXlsx::Format cellFmt;
    cellFmt.setBorderStyle(QXlsx::Format::BorderThin);

    QXlsx::Format numFmt;
    numFmt.setBorderStyle(QXlsx::Format::BorderThin);
    numFmt.setHorizontalAlignment(QXlsx::Format::AlignRight);

    QXlsx::Format passFmt;
    passFmt.setBorderStyle(QXlsx::Format::BorderThin);
    passFmt.setFontColor(QColor(QStringLiteral("#64748B")));

    // Top metadata rows
    const double shownOpen = (plan.overrideDoorOpenSec >= 0.0)
        ? plan.overrideDoorOpenSec : ruler->effectiveDoorOpenSec();
    const double shownClose = (plan.overrideDoorCloseSec >= 0.0)
        ? plan.overrideDoorCloseSec : ruler->effectiveDoorCloseSec();
    const QString animTag = plan.vehicleAnimLabel.isEmpty()
        ? tpft::i18n::tr("标尺默认", "Profile Default")
        : plan.vehicleAnimLabel;
    xlsx.write(1, 1, tpft::i18n::tr("车次名称：%1", "Train Name: %1").arg(plan.trainName), titleFmt);
    xlsx.write(2, 1, tpft::i18n::tr("采用标尺：%1 | 车型动画：%2（开 %3s · 关 %4s）", "Timing Profile: %1 | Vehicle Animation: %2 (Open %3s · Close %4s)")
        .arg(ruler->name, animTag)
        .arg(shownOpen, 0, 'f', 1)
        .arg(shownClose, 0, 'f', 1), metaFmt);

    const int headerRow = 4;
    const QStringList headers = {
        tpft::i18n::tr("序号", "No."),
        tpft::i18n::tr("车站名称", "Station Name"),
        tpft::i18n::tr("办理业务", "Stop Type"),
        tpft::i18n::tr("区间纯运行(秒)", "Leg Run Time (s)"),
        tpft::i18n::tr("区间纯运行(分:秒)", "Leg Time (mm:ss)"),
        tpft::i18n::tr("区间纯运行(时:分:秒)", "Leg Time (hh:mm:ss)"),
        tpft::i18n::tr("所经线路", "Line(s)"),
    };
    for (int col = 0; col < headers.size(); ++col) {
        xlsx.write(headerRow, col + 1, headers[col], headerFmt);
    }

    for (int i = 0; i < plan.fullNodeIds.size(); ++i) {
        const int row = headerRow + 1 + i;
        const QString& nodeId = plan.fullNodeIds[i];
        const QString name = nodeDisplayName(model, nodeId);
        const bool isStop = isStopAt(i);

        QString actionStr;
        if (i == 0) actionStr = tpft::i18n::tr("始发", "Origin");
        else if (i == plan.fullNodeIds.size() - 1) actionStr = tpft::i18n::tr("终到", "Destination");
        else actionStr = isStop ? tpft::i18n::tr("停站", "Stop") : tpft::i18n::tr("通过", "Pass");

        double legSec = 0.0;
        QString corridorNameOnly;

        if (i > 0) {
            const QString& segId = plan.segmentIds[i - 1];
            legSec = std::max(0.0, est.stops[i].cumRunTimeSec - est.stops[i - 1].cumRunTimeSec);

            const QStringList corrNames = model.corridorNamesForSegment(segId);
            if (!corrNames.isEmpty()) {
                corridorNameOnly = corrNames.join(QStringLiteral(" / "));
            }
        }

        const QXlsx::Format& rowTextFmt = isStop ? cellFmt : passFmt;
        xlsx.write(row, 1, i + 1, numFmt);
        xlsx.write(row, 2, name, rowTextFmt);
        xlsx.write(row, 3, actionStr, rowTextFmt);
        if (i == 0) {
            xlsx.write(row, 4, QString(), numFmt);
            xlsx.write(row, 5, QString(), numFmt);
            xlsx.write(row, 6, QString(), numFmt);
            xlsx.write(row, 7, QString(), rowTextFmt);
        } else {
            xlsx.write(row, 4, std::round(legSec * 10.0) / 10.0, numFmt);
            xlsx.write(row, 5, formatMmSs(legSec), numFmt);
            xlsx.write(row, 6, formatHhMmSs(legSec), numFmt);
            xlsx.write(row, 7, corridorNameOnly, rowTextFmt);
        }
    }

    xlsx.write(2, 4, tpft::i18n::tr("总纯运行：%1", "Total Running Time: %1").arg(formatHhMmSs(est.totalRunTimeSec)), metaFmt);

    xlsx.setColumnWidth(1, 7);
    xlsx.setColumnWidth(2, 22);
    xlsx.setColumnWidth(3, 11);
    xlsx.setColumnWidth(4, 16);
    xlsx.setColumnWidth(5, 17);
    xlsx.setColumnWidth(6, 20);
    xlsx.setColumnWidth(7, 22);

    const QFileInfo fi(outputXlsxPath);
    QDir dir = fi.dir();
    if (!dir.exists()) dir.mkpath(QStringLiteral("."));

    if (!xlsx.saveAs(outputXlsxPath)) {
        res.ok = false;
        res.errorSummary = tpft::i18n::tr("写入 XLSX 文件失败：%1", "Failed to write XLSX file: %1").arg(QDir::toNativeSeparators(outputXlsxPath));
        return res;
    }

    res.ok = true;
    res.outputPath = QDir::toNativeSeparators(fi.absoluteFilePath());
    return res;
}

}  // namespace tpft
