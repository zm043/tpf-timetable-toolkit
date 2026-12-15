#include "data/project_model.h"
#include "core/i18n.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace tpft {

namespace {

void trimEndpointOvershoot(QVector<QPointF>& poly) {
    auto trimSide = [](QVector<QPointF>& p, bool atEnd) {
        if (p.size() < 4) return;
        const QPointF anchor = atEnd ? p.back() : p.front();
        QPointF ref = atEnd ? p[p.size() - 2] : p[1];
        if (atEnd) {
            for (int i = p.size() - 2; i >= 1; --i) {
                ref = p[i];
                if (std::hypot(ref.x() - anchor.x(), ref.y() - anchor.y()) >= 220.0) break;
            }
        } else {
            for (int i = 1; i <= p.size() - 2; ++i) {
                ref = p[i];
                if (std::hypot(ref.x() - anchor.x(), ref.y() - anchor.y()) >= 220.0) break;
            }
        }
        const double dx = ref.x() - anchor.x();
        const double dy = ref.y() - anchor.y();
        if (dx * dx + dy * dy < 1.0) return;

        if (atEnd) {
            while (p.size() > 3) {
                const QPointF& pt = p[p.size() - 2];
                if (std::hypot(pt.x() - anchor.x(), pt.y() - anchor.y()) > 260.0) break;
                if ((pt.x() - anchor.x()) * dx + (pt.y() - anchor.y()) * dy <= 0.0) {
                    p.remove(p.size() - 2);
                } else {
                    break;
                }
            }
        } else {
            while (p.size() > 3) {
                const QPointF& pt = p[1];
                if (std::hypot(pt.x() - anchor.x(), pt.y() - anchor.y()) > 260.0) break;
                if ((pt.x() - anchor.x()) * dx + (pt.y() - anchor.y()) * dy <= 0.0) {
                    p.remove(1);
                } else {
                    break;
                }
            }
        }
    };
    trimSide(poly, false);
    trimSide(poly, true);
}

QJsonArray pairVecToJson(const QVector<QPair<double, double>>& vec) {
    QJsonArray arr;
    for (const auto& p : vec) {
        QJsonArray pair;
        pair.append(p.first);
        pair.append(p.second);
        arr.append(pair);
    }
    return arr;
}

QVector<QPair<double, double>> pairVecFromJson(const QJsonArray& arr) {
    QVector<QPair<double, double>> out;
    out.reserve(arr.size());
    for (const QJsonValue& v : arr) {
        const QJsonArray pair = v.toArray();
        if (pair.size() >= 2) {
            out.push_back({pair[0].toDouble(), pair[1].toDouble()});
        }
    }
    return out;
}

QJsonObject depBoxToJson(const StoredDepartureBox& b) {
    QJsonObject o;
    o.insert(QStringLiteral("valid"), b.valid);
    o.insert(QStringLiteral("exitDistAfterStationM"), b.exitDistAfterStationM);
    o.insert(QStringLiteral("exitSpeedMs"), b.exitSpeedMs);
    o.insert(QStringLiteral("internalTimeSec"), b.internalTimeSec);
    o.insert(QStringLiteral("doorAnimTimeSec"), b.doorAnimTimeSec);
    return o;
}

StoredDepartureBox depBoxFromJson(const QJsonObject& o) {
    StoredDepartureBox b;
    b.valid = o.value(QStringLiteral("valid")).toBool(false);
    b.exitDistAfterStationM = o.value(QStringLiteral("exitDistAfterStationM")).toDouble(0.0);
    b.exitSpeedMs = o.value(QStringLiteral("exitSpeedMs")).toDouble(0.0);
    b.internalTimeSec = o.value(QStringLiteral("internalTimeSec")).toDouble(0.0);
    b.doorAnimTimeSec = o.value(QStringLiteral("doorAnimTimeSec")).toDouble(0.0);
    return b;
}

QJsonObject arrBoxToJson(const StoredArrivalBox& b) {
    QJsonObject o;
    o.insert(QStringLiteral("valid"), b.valid);
    o.insert(QStringLiteral("entryDistBeforeStationM"), b.entryDistBeforeStationM);
    o.insert(QStringLiteral("entrySpeedMs"), b.entrySpeedMs);
    o.insert(QStringLiteral("internalTimeSec"), b.internalTimeSec);
    return o;
}

StoredArrivalBox arrBoxFromJson(const QJsonObject& o) {
    StoredArrivalBox b;
    b.valid = o.value(QStringLiteral("valid")).toBool(false);
    b.entryDistBeforeStationM = o.value(QStringLiteral("entryDistBeforeStationM")).toDouble(0.0);
    b.entrySpeedMs = o.value(QStringLiteral("entrySpeedMs")).toDouble(0.0);
    b.internalTimeSec = o.value(QStringLiteral("internalTimeSec")).toDouble(0.0);
    return b;
}

QJsonObject dynamicsToJson(const StoredTrainDynamics& dyn) {
    QJsonObject o;
    o.insert(QStringLiteral("valid"), dyn.valid);
    o.insert(QStringLiteral("trainLengthM"), dyn.trainLengthM);
    o.insert(QStringLiteral("maxSpeedMs"), dyn.maxSpeedMs);
    o.insert(QStringLiteral("decelMs2"), dyn.decelMs2);
    o.insert(QStringLiteral("slopeCoeff"), dyn.slopeCoeff);
    o.insert(QStringLiteral("accelCurve"), pairVecToJson(dyn.accelCurve));
    return o;
}

StoredTrainDynamics dynamicsFromJson(const QJsonObject& o) {
    StoredTrainDynamics dyn;
    dyn.valid = o.value(QStringLiteral("valid")).toBool(false);
    dyn.trainLengthM = o.value(QStringLiteral("trainLengthM")).toDouble(500.0);
    dyn.maxSpeedMs = o.value(QStringLiteral("maxSpeedMs")).toDouble(0.0);
    dyn.decelMs2 = o.value(QStringLiteral("decelMs2")).toDouble(0.0);
    dyn.slopeCoeff = o.value(QStringLiteral("slopeCoeff")).toDouble(3.0);
    dyn.accelCurve = pairVecFromJson(o.value(QStringLiteral("accelCurve")).toArray());
    return dyn;
}

}  // namespace

namespace {

bool projectError(QString* errorOut, const QString& message) {
    if (errorOut) *errorOut = message;
    return false;
}

bool readProjectBytes(const QString& path, QByteArray& bytes, QString* errorOut) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return projectError(errorOut, i18n::tr("无法读取 %1：%2", "Unable to read %1: %2").arg(path, file.errorString()));
    }
    bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        return projectError(errorOut, i18n::tr("读取 %1 失败：%2", "Failed to read %1: %2").arg(path, file.errorString()));
    }
    return true;
}

bool writeProjectBytes(const QString& path, const QByteArray& bytes, QString* errorOut) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        return projectError(errorOut, i18n::tr("无法保存 %1：%2", "Unable to save %1: %2").arg(path, file.errorString()));
    }
    return true;
}

QString snapshotTimeFormat() {
    return QStringLiteral("yyyyMMdd_HHmmss_zzz");
}

QFileInfoList snapshotFiles(const QDir& dir) {
    return dir.entryInfoList(QStringList{QStringLiteral("*.tpft")},
                             QDir::Files | QDir::Hidden | QDir::NoSymLinks,
                             QDir::Name | QDir::Reversed);
}

}  // namespace

QString projectSnapshotDir(const QString& projectFilePath) {
    const QFileInfo project(projectFilePath);
    return project.absoluteDir().filePath(QStringLiteral(".tpft_backups/") + project.completeBaseName());
}

bool createProjectSnapshot(const QString& projectFilePath, const QString& reason, int maxKeep,
                           QString* outSnapshotPath, QString* errorOut) {
    if (outSnapshotPath) outSnapshotPath->clear();
    if (projectFilePath.isEmpty() || !QFileInfo::exists(projectFilePath)) return true;

    const QDir dir(projectSnapshotDir(projectFilePath));
    if (!QDir().mkpath(dir.absolutePath())) {
        return projectError(errorOut, i18n::tr("无法创建快照目录：%1", "Unable to create snapshot directory: %1").arg(dir.absolutePath()));
    }

    static const QRegularExpression illegal(QStringLiteral(R"([\\/:*?"<>|\p{Cc}])"));
    QString label = reason;
    label.replace(illegal, QStringLiteral("_"));
    label = label.trimmed().left(40).trimmed();
    if (!label.isEmpty() && label.at(label.size() - 1).isHighSurrogate()) label.chop(1);
    if (label.isEmpty()) label = i18n::tr("自动备份", "AutoBackup");

    QByteArray bytes;
    if (!readProjectBytes(projectFilePath, bytes, errorOut)) return false;

    QDateTime time = QDateTime::currentDateTime();
    QString path;
    do {
        path = dir.filePath(time.toString(snapshotTimeFormat()) + QStringLiteral("__")
                            + label + QStringLiteral(".tpft"));
        time = time.addMSecs(1);
    } while (QFileInfo::exists(path));

    if (!writeProjectBytes(path, bytes, errorOut)) return false;
    if (outSnapshotPath) *outSnapshotPath = path;
    if (maxKeep > 0) {
        const QFileInfoList files = snapshotFiles(dir);
        for (auto i = files.size(); i > maxKeep; --i) {
            QFile expired(files.at(i - 1).absoluteFilePath());
            if (!expired.remove()) {
                return projectError(errorOut, i18n::tr("无法删除旧快照 %1：%2", "Unable to delete old snapshot %1: %2")
                                    .arg(expired.fileName(), expired.errorString()));
            }
        }
    }
    return true;
}

QList<ProjectSnapshotInfo> listProjectSnapshots(const QString& projectFilePath) {
    QList<ProjectSnapshotInfo> result;
    if (projectFilePath.isEmpty()) return result;
    const QFileInfoList files = snapshotFiles(QDir(projectSnapshotDir(projectFilePath)));
    for (const QFileInfo& file : files) {
        ProjectSnapshotInfo info;
        info.filePath = file.absoluteFilePath();
        info.fileName = file.fileName();
        info.sizeBytes = file.size();
        const QString base = file.completeBaseName();
        const QString prefix = base.left(19);
        info.timestamp = QDateTime::fromString(prefix, snapshotTimeFormat());
        if (info.timestamp.isValid() && info.timestamp.toString(snapshotTimeFormat()) == prefix
            && base.mid(19, 2) == QStringLiteral("__") && base.size() > 21) {
            info.reason = base.mid(21);
        } else {
            info.timestamp = file.lastModified();
            info.reason = base;
        }
        result.append(info);
    }
    std::stable_sort(result.begin(), result.end(),
                     [](const ProjectSnapshotInfo& a, const ProjectSnapshotInfo& b) {
                         return a.timestamp > b.timestamp;
                     });
    return result;
}

bool restoreProjectSnapshot(const QString& projectFilePath, const QString& snapshotPath,
                            QString* errorOut) {
    if (!QFileInfo(snapshotPath).isFile()) {
        return projectError(errorOut, i18n::tr("找不到快照文件：%1", "Snapshot file not found: %1").arg(snapshotPath));
    }
    ProfilerModel validated;
    if (!ProfilerModel::loadFromProjectFile(snapshotPath, &validated, errorOut)) return false;

    // Rotation may delete the selected snapshot, so retain its bytes before backing up.
    QByteArray bytes;
    if (!readProjectBytes(snapshotPath, bytes, errorOut)) return false;
    if (!QJsonDocument::fromJson(bytes).isObject()) {
        return projectError(errorOut, i18n::tr("快照 JSON 损坏：%1", "Corrupted snapshot JSON: %1").arg(snapshotPath));
    }
    if (!createProjectSnapshot(projectFilePath, i18n::tr("恢复快照前自动备份", "PreRestoreBackup"),
                               20, nullptr, errorOut)) return false;
    return writeProjectBytes(projectFilePath, bytes, errorOut);
}

const RulerProfile* ProfilerModel::findRuler(const QString& rulerId) const {
    for (const auto& r : rulers) {
        if (r.id == rulerId) return &r;
    }
    return nullptr;
}

RulerProfile* ProfilerModel::findRuler(const QString& rulerId) {
    for (auto& r : rulers) {
        if (r.id == rulerId) return &r;
    }
    return nullptr;
}

QStringList ProfilerModel::corridorNamesForSegment(const QString& segmentId) const {
    QStringList out;
    for (const auto& c : corridors) {
        if (c.segmentIds.contains(segmentId)) {
            out.push_back(c.name);
        }
    }
    return out;
}

int ProfilerModel::pruneEmptyRulers() {
    int removed = 0;
    QVector<RulerProfile> kept;
    kept.reserve(rulers.size());
    for (const auto& r : rulers) {
        if (r.segments.isEmpty()) {
            ++removed;
        } else {
            kept.push_back(r);
        }
    }
    if (removed > 0) {
        rulers = std::move(kept);
        if (!findRuler(activeRulerId)) {
            activeRulerId = rulers.isEmpty() ? QString() : rulers.first().id;
        }
    }
    return removed;
}

namespace {

void removePassThroughBoxesForSegment(RulerProfile& ruler, const QString& segmentId) {
    const auto referencesSegment = [&segmentId](const QString& key) {
        const QStringList parts = key.split(QStringLiteral("->"));
        return parts.size() == 2
            && (parts[0].section(QLatin1Char('|'), 0, 0) == segmentId
                || parts[1].section(QLatin1Char('|'), 0, 0) == segmentId);
    };
    for (auto it = ruler.passThroughBoxes.begin(); it != ruler.passThroughBoxes.end(); ) {
        if (referencesSegment(it.key())) {
            it = ruler.passThroughBoxes.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace

bool ProfilerModel::deleteSegmentCascade(const QString& segmentId) {
    if (!segments.contains(segmentId)) return false;
    segments.remove(segmentId);

    for (auto& r : rulers) {
        r.segments.remove(segmentId);
        removePassThroughBoxesForSegment(r, segmentId);
        // Also purge any junction pass-through transitions involving this deleted segment
        for (auto it = r.passThroughPairs.begin(); it != r.passThroughPairs.end(); ) {
            const QStringList parts = it->split(QLatin1Char('|'));
            if (parts.contains(segmentId)) {
                it = r.passThroughPairs.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& c : corridors) {
        c.segmentIds.removeAll(segmentId);
    }
    pruneEmptyRulers();
    return true;
}

bool ProfilerModel::deleteRulerSegmentData(const QString& rulerId, const QString& segmentId) {
    RulerProfile* r = findRuler(rulerId);
    if (!r) return false;
    for (auto it = r->passThroughPairs.begin(); it != r->passThroughPairs.end(); ) {
        const QStringList parts = it->split(QLatin1Char('|'));
        if (parts.contains(segmentId)) {
            it = r->passThroughPairs.erase(it);
        } else {
            ++it;
        }
    }
    removePassThroughBoxesForSegment(*r, segmentId);
    const bool removed = (r->segments.remove(segmentId) > 0);
    if (removed) {
        pruneEmptyRulers();
    }
    return removed;
}

bool ProfilerModel::mergeRulers(const QStringList& orderedRulerIds, const QString& mergedName) {
    if (orderedRulerIds.size() < 2) return false;

    // Resolve all rulers in strict priority order (index 0 = highest priority)
    QVector<RulerProfile> ordered;
    QSet<QString> seen;
    for (const QString& rid : orderedRulerIds) {
        if (seen.contains(rid)) continue;
        const RulerProfile* rp = findRuler(rid);
        if (!rp) return false;
        ordered.push_back(*rp);
        seen.insert(rid);
    }
    if (ordered.size() < 2) return false;

    RulerProfile merged = ordered.first();
    if (!mergedName.trimmed().isEmpty()) {
        merged.name = mergedName.trimmed();
        merged.isAutoNamed = false;
    }

    // Absorb lower-priority rulers: higher priority ALWAYS wins on conflicts; lower fills gaps
    for (int i = 1; i < ordered.size(); ++i) {
        const RulerProfile& low = ordered[i];
        if (!merged.dynamics.valid && low.dynamics.valid) {
            merged.dynamics = low.dynamics;
        }
        if (merged.measuredDoorOpenSec <= 0.05 && low.measuredDoorOpenSec > 0.05) {
            merged.measuredDoorOpenSec = low.measuredDoorOpenSec;
        }
        if (merged.measuredDoorCloseSec <= 0.05 && low.measuredDoorCloseSec > 0.05) {
            merged.measuredDoorCloseSec = low.measuredDoorCloseSec;
        }
        for (const QString& ptKey : low.passThroughPairs) {
            merged.passThroughPairs.insert(ptKey);
        }
        for (auto it = low.passThroughBoxes.constBegin(); it != low.passThroughBoxes.constEnd(); ++it) {
            if (!merged.passThroughBoxes.contains(it.key())) {
                merged.passThroughBoxes.insert(it.key(), it.value());
            }
        }
        for (auto sit = low.segments.constBegin(); sit != low.segments.constEnd(); ++sit) {
            const QString& segId = sit.key();
            const RulerSegmentData& src = sit.value();
            if (!merged.segments.contains(segId) || !merged.segments[segId].hasBodyData) {
                merged.segments.insert(segId, src);
            } else {
                RulerSegmentData& dst = merged.segments[segId];
                dst.fromHasStop = dst.fromHasStop || src.fromHasStop;
                dst.fromHasPassThrough = dst.fromHasPassThrough || src.fromHasPassThrough;
                dst.toHasStop = dst.toHasStop || src.toHasStop;
                dst.toHasPassThrough = dst.toHasPassThrough || src.toHasPassThrough;
                if (dst.minRunTimeSec <= 0.5 && src.minRunTimeSec > 0.5) {
                    dst.minRunTimeSec = src.minRunTimeSec;
                }
                if (dst.stopToStopTimeSec <= 0.5 && src.stopToStopTimeSec > 0.5) {
                    dst.stopToStopTimeSec = src.stopToStopTimeSec;
                }
                if (dst.maxObservedSpeedKmh <= 0.5) {
                    dst.maxObservedSpeedKmh = src.maxObservedSpeedKmh;
                }
                if (!dst.depFwd.valid && src.depFwd.valid) dst.depFwd = src.depFwd;
                if (!dst.arrFwd.valid && src.arrFwd.valid) dst.arrFwd = src.arrFwd;
                if (!dst.depRev.valid && src.depRev.valid) dst.depRev = src.depRev;
                if (!dst.arrRev.valid && src.arrRev.valid) dst.arrRev = src.arrRev;
            }
        }
    }

    // Replace the primary ruler in-place and remove absorbed lower-priority rulers
    QSet<QString> absorbedIds;
    for (int i = 1; i < ordered.size(); ++i) {
        absorbedIds.insert(ordered[i].id);
    }
    QVector<RulerProfile> nextRulers;
    nextRulers.reserve(rulers.size() - absorbedIds.size());
    for (const RulerProfile& r : rulers) {
        if (r.id == merged.id) {
            nextRulers.push_back(merged);
        } else if (!absorbedIds.contains(r.id)) {
            nextRulers.push_back(r);
        }
    }
    rulers = std::move(nextRulers);
    if (absorbedIds.contains(activeRulerId) || activeRulerId.isEmpty()) {
        activeRulerId = merged.id;
    }
    return true;
}

QJsonObject ProfilerModel::toJson() const {
    QJsonObject root;

    if (mapInfo.isValid()) {
        QJsonObject mi;
        mi.insert(QStringLiteral("minX"), mapInfo.minX);
        mi.insert(QStringLiteral("maxX"), mapInfo.maxX);
        mi.insert(QStringLiteral("minY"), mapInfo.minY);
        mi.insert(QStringLiteral("maxY"), mapInfo.maxY);
        mi.insert(QStringLiteral("widthM"), mapInfo.widthM);
        mi.insert(QStringLiteral("heightM"), mapInfo.heightM);
        mi.insert(QStringLiteral("aspectRatio"), mapInfo.aspectRatio);
        root.insert(QStringLiteral("mapInfo"), mi);
    }

    QJsonObject nodesObj;
    for (auto it = nodes.constBegin(); it != nodes.constEnd(); ++it) {
        QJsonObject n;
        n.insert(QStringLiteral("id"), it->id);
        n.insert(QStringLiteral("name"), it->name);
        n.insert(QStringLiteral("x"), it->x);
        n.insert(QStringLiteral("y"), it->y);
        n.insert(QStringLiteral("z"), it->z);
        n.insert(QStringLiteral("isWaypoint"), it->isWaypoint);
        if (!it->constructionId.isEmpty()) n["constructionId"] = it->constructionId;
        if (!it->railKind.isEmpty()) n["railKind"] = it->railKind;
        if (!it->mergedAnchors.isEmpty()) {
            QJsonArray ancArr;
            for (const auto& anc : it->mergedAnchors) {
                QJsonObject ao;
                ao.insert(QStringLiteral("sourceId"), anc.sourceId);
                ao.insert(QStringLiteral("sourceName"), anc.sourceName);
                ao.insert(QStringLiteral("x"), anc.x);
                ao.insert(QStringLiteral("y"), anc.y);
                ao.insert(QStringLiteral("z"), anc.z);
                ancArr.append(ao);
            }
            n.insert(QStringLiteral("mergedAnchors"), ancArr);
        }
        nodesObj.insert(it.key(), n);
    }
    root.insert(QStringLiteral("nodes"), nodesObj);

    QJsonArray segsArr;
    for (auto it = segments.constBegin(); it != segments.constEnd(); ++it) {
        const PhysicalSegment& s = it.value();
        QJsonObject so;
        so.insert(QStringLiteral("id"), s.id);
        so.insert(QStringLiteral("fromNodeId"), s.fromNodeId);
        so.insert(QStringLiteral("toNodeId"), s.toNodeId);
        so.insert(QStringLiteral("parallelIndex"), s.parallelIndex);
        so.insert(QStringLiteral("lengthM"), s.lengthM);
        so.insert(QStringLiteral("lengthFwdM"), s.lengthFwdM);
        so.insert(QStringLiteral("lengthRevM"), s.lengthRevM);
        so.insert(QStringLiteral("maxSpeedKmh"), s.maxSpeedKmh);

        QJsonArray polyArr;
        for (const QPointF& pt : s.polyline) {
            QJsonArray pair;
            pair.append(pt.x());
            pair.append(pt.y());
            polyArr.append(pair);
        }
        so.insert(QStringLiteral("polyline"), polyArr);

        if (!s.polylineFwd.isEmpty()) {
            QJsonArray fwdPolyArr;
            for (const QPointF& pt : s.polylineFwd) {
                QJsonArray pair;
                pair.append(pt.x());
                pair.append(pt.y());
                fwdPolyArr.append(pair);
            }
            so.insert(QStringLiteral("polylineFwd"), fwdPolyArr);
        }

        if (!s.polylineRev.isEmpty()) {
            QJsonArray revPolyArr;
            for (const QPointF& pt : s.polylineRev) {
                QJsonArray pair;
                pair.append(pt.x());
                pair.append(pt.y());
                revPolyArr.append(pair);
            }
            so.insert(QStringLiteral("polylineRev"), revPolyArr);
        }

        if (!s.returnPolyline.isEmpty()) {
            QJsonArray retPolyArr;
            for (const QPointF& pt : s.returnPolyline) {
                QJsonArray pair;
                pair.append(pt.x());
                pair.append(pt.y());
                retPolyArr.append(pair);
            }
            so.insert(QStringLiteral("returnPolyline"), retPolyArr);
        }

        QJsonArray edgeArr;
        for (int eid : s.midEdgeIds) {
            edgeArr.append(eid);
        }
        so.insert(QStringLiteral("midEdgeIds"), edgeArr);
        if (!s.zProfileFwd.isEmpty()) so.insert(QStringLiteral("zProfileFwd"), pairVecToJson(s.zProfileFwd));
        if (!s.zProfileRev.isEmpty()) so.insert(QStringLiteral("zProfileRev"), pairVecToJson(s.zProfileRev));
        if (!s.speedLimitFwd.isEmpty()) so.insert(QStringLiteral("speedLimitFwd"), pairVecToJson(s.speedLimitFwd));
        if (!s.speedLimitRev.isEmpty()) so.insert(QStringLiteral("speedLimitRev"), pairVecToJson(s.speedLimitRev));
        segsArr.append(so);
    }
    root.insert(QStringLiteral("segments"), segsArr);

    QJsonArray rulersArr;
    for (const RulerProfile& r : rulers) {
        QJsonObject ro;
        ro.insert(QStringLiteral("id"), r.id);
        ro.insert(QStringLiteral("key"), r.key);
        ro.insert(QStringLiteral("name"), r.name);
        ro.insert(QStringLiteral("isAutoNamed"), r.isAutoNamed);
        ro.insert(QStringLiteral("speedTierKmh"), r.speedTierKmh);
        ro.insert(QStringLiteral("coachHint"), r.coachHint);
        ro.insert(QStringLiteral("measuredDoorOpenSec"), r.measuredDoorOpenSec);
        ro.insert(QStringLiteral("measuredDoorCloseSec"), r.measuredDoorCloseSec);
        ro.insert(QStringLiteral("customDoorOpenSec"), r.customDoorOpenSec);
        ro.insert(QStringLiteral("customDoorCloseSec"), r.customDoorCloseSec);
        if (r.dynamics.valid) {
            ro.insert(QStringLiteral("dynamics"), dynamicsToJson(r.dynamics));
        }

        QJsonObject rsegsObj;
        for (auto sit = r.segments.constBegin(); sit != r.segments.constEnd(); ++sit) {
            QJsonObject d;
            d.insert(QStringLiteral("hasBodyData"), sit->hasBodyData);
            d.insert(QStringLiteral("fromHasStop"), sit->fromHasStop);
            d.insert(QStringLiteral("fromHasPassThrough"), sit->fromHasPassThrough);
            d.insert(QStringLiteral("toHasStop"), sit->toHasStop);
            d.insert(QStringLiteral("toHasPassThrough"), sit->toHasPassThrough);
            d.insert(QStringLiteral("minRunTimeSec"), sit->minRunTimeSec);
            d.insert(QStringLiteral("stopToStopTimeSec"), sit->stopToStopTimeSec);
            d.insert(QStringLiteral("maxObservedSpeedKmh"), sit->maxObservedSpeedKmh);
            if (sit->depFwd.valid) d.insert(QStringLiteral("depFwd"), depBoxToJson(sit->depFwd));
            if (sit->arrFwd.valid) d.insert(QStringLiteral("arrFwd"), arrBoxToJson(sit->arrFwd));
            if (sit->depRev.valid) d.insert(QStringLiteral("depRev"), depBoxToJson(sit->depRev));
            if (sit->arrRev.valid) d.insert(QStringLiteral("arrRev"), arrBoxToJson(sit->arrRev));
            rsegsObj.insert(sit.key(), d);
        }
        ro.insert(QStringLiteral("segments"), rsegsObj);

        QJsonArray ptArr;
        for (const QString& pairKey : r.passThroughPairs) {
            ptArr.append(pairKey);
        }
        ro.insert(QStringLiteral("passThroughPairs"), ptArr);

        QJsonObject ptBoxes;
        for (auto it = r.passThroughBoxes.constBegin(); it != r.passThroughBoxes.constEnd(); ++it) {
            const StoredPassThroughBox& box = it.value();
            if (!box.valid || box.throatSpeedProfile.isEmpty()) continue;
            QJsonObject data;
            data.insert(QStringLiteral("preDistM"), box.preDistM);
            data.insert(QStringLiteral("postDistM"), box.postDistM);
            data.insert(QStringLiteral("throatSpeedProfile"), pairVecToJson(box.throatSpeedProfile));
            ptBoxes.insert(it.key(), data);
        }
        ro.insert(QStringLiteral("passThroughBoxes"), ptBoxes);
        rulersArr.append(ro);
    }
    root.insert(QStringLiteral("rulers"), rulersArr);

    QJsonArray corridorsArr;
    for (const NamedCorridor& c : corridors) {
        QJsonObject co;
        co.insert(QStringLiteral("id"), c.id);
        co.insert(QStringLiteral("name"), c.name);
        co.insert(QStringLiteral("nodeIds"), QJsonArray::fromStringList(c.nodeIds));
        co.insert(QStringLiteral("segmentIds"), QJsonArray::fromStringList(c.segmentIds));
        corridorsArr.append(co);
    }
    root.insert(QStringLiteral("corridors"), corridorsArr);

    QJsonArray importedArr;
    for (const QString& tk : importedTrackKeys) {
        importedArr.append(tk);
    }
    root.insert(QStringLiteral("importedTrackKeys"), importedArr);
    root.insert(QStringLiteral("throatIgnoreM"), throatIgnoreM);
    root.insert(QStringLiteral("divergenceWarnMaxM"), divergenceWarnMaxM);
    root.insert(QStringLiteral("activeRulerId"), activeRulerId);

    return root;
}

ProfilerModel ProfilerModel::fromJson(const QJsonObject& obj) {
    ProfilerModel m;

    if (obj.contains(QStringLiteral("mapInfo")) && obj.value(QStringLiteral("mapInfo")).isObject()) {
        const QJsonObject mi = obj.value(QStringLiteral("mapInfo")).toObject();
        m.mapInfo.minX = mi.value(QStringLiteral("minX")).toDouble();
        m.mapInfo.maxX = mi.value(QStringLiteral("maxX")).toDouble();
        m.mapInfo.minY = mi.value(QStringLiteral("minY")).toDouble();
        m.mapInfo.maxY = mi.value(QStringLiteral("maxY")).toDouble();
        m.mapInfo.widthM = mi.value(QStringLiteral("widthM")).toDouble();
        m.mapInfo.heightM = mi.value(QStringLiteral("heightM")).toDouble();
        m.mapInfo.aspectRatio = mi.value(QStringLiteral("aspectRatio")).toDouble(1.0);
    }

    const QJsonObject nodesObj = obj.value(QStringLiteral("nodes")).toObject();
    for (auto it = nodesObj.constBegin(); it != nodesObj.constEnd(); ++it) {
        const QJsonObject n = it.value().toObject();
        StationNode sn;
        sn.id = n.value(QStringLiteral("id")).toString(it.key());
        sn.name = n.value(QStringLiteral("name")).toString(sn.id);
        sn.x = n.value(QStringLiteral("x")).toDouble();
        sn.y = n.value(QStringLiteral("y")).toDouble();
        sn.z = n.value(QStringLiteral("z")).toDouble();
        sn.isWaypoint = n.value(QStringLiteral("isWaypoint")).toBool(false);
        sn.constructionId = n["constructionId"].toString();
        sn.railKind = n["railKind"].toString();
        const QJsonArray ancArr = n.value(QStringLiteral("mergedAnchors")).toArray();
        for (const QJsonValue& av : ancArr) {
            const QJsonObject ao = av.toObject();
            WaypointAnchor anc;
            anc.sourceId = ao.value(QStringLiteral("sourceId")).toString();
            anc.sourceName = ao.value(QStringLiteral("sourceName")).toString();
            anc.x = ao.value(QStringLiteral("x")).toDouble();
            anc.y = ao.value(QStringLiteral("y")).toDouble();
            anc.z = ao.value(QStringLiteral("z")).toDouble();
            if (!anc.sourceId.isEmpty()) {
                sn.mergedAnchors.push_back(std::move(anc));
            }
        }
        m.nodes.insert(sn.id, sn);
    }

    const QJsonArray segsArr = obj.value(QStringLiteral("segments")).toArray();
    for (const QJsonValue& sv : segsArr) {
        const QJsonObject so = sv.toObject();
        PhysicalSegment s;
        s.id = so.value(QStringLiteral("id")).toString();
        if (s.id.isEmpty()) continue;
        s.fromNodeId = so.value(QStringLiteral("fromNodeId")).toString();
        s.toNodeId = so.value(QStringLiteral("toNodeId")).toString();
        s.parallelIndex = so.value(QStringLiteral("parallelIndex")).toInt(1);
        s.lengthM = so.value(QStringLiteral("lengthM")).toDouble();
        s.lengthFwdM = so.value(QStringLiteral("lengthFwdM")).toDouble(0.0);
        s.lengthRevM = so.value(QStringLiteral("lengthRevM")).toDouble(0.0);
        s.maxSpeedKmh = so.value(QStringLiteral("maxSpeedKmh")).toDouble();
        for (const QJsonValue& pv : so.value(QStringLiteral("polyline")).toArray()) {
            const QJsonArray pair = pv.toArray();
            if (pair.size() >= 2) {
                s.polyline.push_back(QPointF(pair[0].toDouble(), pair[1].toDouble()));
            }
        }
        trimEndpointOvershoot(s.polyline);
        for (const QJsonValue& pv : so.value(QStringLiteral("polylineFwd")).toArray()) {
            const QJsonArray pair = pv.toArray();
            if (pair.size() >= 2) {
                s.polylineFwd.push_back(QPointF(pair[0].toDouble(), pair[1].toDouble()));
            }
        }
        trimEndpointOvershoot(s.polylineFwd);
        for (const QJsonValue& pv : so.value(QStringLiteral("polylineRev")).toArray()) {
            const QJsonArray pair = pv.toArray();
            if (pair.size() >= 2) {
                s.polylineRev.push_back(QPointF(pair[0].toDouble(), pair[1].toDouble()));
            }
        }
        trimEndpointOvershoot(s.polylineRev);
        for (const QJsonValue& pv : so.value(QStringLiteral("returnPolyline")).toArray()) {
            const QJsonArray pair = pv.toArray();
            if (pair.size() >= 2) {
                s.returnPolyline.push_back(QPointF(pair[0].toDouble(), pair[1].toDouble()));
            }
        }
        trimEndpointOvershoot(s.returnPolyline);
        for (const QJsonValue& ev : so.value(QStringLiteral("midEdgeIds")).toArray()) {
            s.midEdgeIds.insert(ev.toInt());
        }
        s.zProfileFwd = pairVecFromJson(so.value(QStringLiteral("zProfileFwd")).toArray());
        s.zProfileRev = pairVecFromJson(so.value(QStringLiteral("zProfileRev")).toArray());
        s.speedLimitFwd = pairVecFromJson(so.value(QStringLiteral("speedLimitFwd")).toArray());
        s.speedLimitRev = pairVecFromJson(so.value(QStringLiteral("speedLimitRev")).toArray());
        m.segments.insert(s.id, s);
    }

    const QJsonArray rulersArr = obj.value(QStringLiteral("rulers")).toArray();
    for (const QJsonValue& rv : rulersArr) {
        const QJsonObject ro = rv.toObject();
        RulerProfile r;
        r.id = ro.value(QStringLiteral("id")).toString();
        if (r.id.isEmpty()) continue;
        r.key = ro.value(QStringLiteral("key")).toString();
        r.name = ro.value(QStringLiteral("name")).toString();
        r.isAutoNamed = ro.value(QStringLiteral("isAutoNamed")).toBool(true);
        r.speedTierKmh = ro.value(QStringLiteral("speedTierKmh")).toInt(120);
        r.coachHint = ro.value(QStringLiteral("coachHint")).toString();
        r.measuredDoorOpenSec = ro.value(QStringLiteral("measuredDoorOpenSec")).toDouble(0.0);
        r.measuredDoorCloseSec = ro.value(QStringLiteral("measuredDoorCloseSec")).toDouble(0.0);
        r.customDoorOpenSec = ro.value(QStringLiteral("customDoorOpenSec")).toDouble(-1.0);
        r.customDoorCloseSec = ro.value(QStringLiteral("customDoorCloseSec")).toDouble(-1.0);
        if (ro.contains(QStringLiteral("dynamics")) && ro.value(QStringLiteral("dynamics")).isObject()) {
            r.dynamics = dynamicsFromJson(ro.value(QStringLiteral("dynamics")).toObject());
        }

        const QJsonObject rsegs = ro.value(QStringLiteral("segments")).toObject();
        for (auto sit = rsegs.constBegin(); sit != rsegs.constEnd(); ++sit) {
            const QJsonObject d = sit.value().toObject();
            RulerSegmentData rsd;
            rsd.hasBodyData = d.value(QStringLiteral("hasBodyData")).toBool(false);
            rsd.fromHasStop = d.value(QStringLiteral("fromHasStop")).toBool(false);
            rsd.fromHasPassThrough = d.value(QStringLiteral("fromHasPassThrough")).toBool(false);
            rsd.toHasStop = d.value(QStringLiteral("toHasStop")).toBool(false);
            rsd.toHasPassThrough = d.value(QStringLiteral("toHasPassThrough")).toBool(false);
            rsd.minRunTimeSec = d.value(QStringLiteral("minRunTimeSec")).toDouble(0.0);
            rsd.stopToStopTimeSec = d.value(QStringLiteral("stopToStopTimeSec")).toDouble(0.0);
            rsd.maxObservedSpeedKmh = d.value(QStringLiteral("maxObservedSpeedKmh")).toDouble(0.0);
            if (d.contains(QStringLiteral("depFwd"))) rsd.depFwd = depBoxFromJson(d.value(QStringLiteral("depFwd")).toObject());
            if (d.contains(QStringLiteral("arrFwd"))) rsd.arrFwd = arrBoxFromJson(d.value(QStringLiteral("arrFwd")).toObject());
            if (d.contains(QStringLiteral("depRev"))) rsd.depRev = depBoxFromJson(d.value(QStringLiteral("depRev")).toObject());
            if (d.contains(QStringLiteral("arrRev"))) rsd.arrRev = arrBoxFromJson(d.value(QStringLiteral("arrRev")).toObject());
            r.segments.insert(sit.key(), rsd);
        }
        for (const QJsonValue& pv : ro.value(QStringLiteral("passThroughPairs")).toArray()) {
            r.passThroughPairs.insert(pv.toString());
        }
        const QJsonObject ptBoxes = ro.value(QStringLiteral("passThroughBoxes")).toObject();
        for (auto it = ptBoxes.constBegin(); it != ptBoxes.constEnd(); ++it) {
            const QJsonObject data = it.value().toObject();
            const QJsonValue preDist = data.value(QStringLiteral("preDistM"));
            const QJsonValue postDist = data.value(QStringLiteral("postDistM"));
            if (!preDist.isDouble() || !postDist.isDouble()) continue;
            StoredPassThroughBox box;
            box.throatSpeedProfile = pairVecFromJson(data.value(QStringLiteral("throatSpeedProfile")).toArray());
            if (box.throatSpeedProfile.isEmpty()) continue;
            box.valid = true;
            box.preDistM = preDist.toDouble();
            box.postDistM = postDist.toDouble();
            r.passThroughBoxes.insert(it.key(), box);
        }
        m.rulers.push_back(r);
    }

    const QJsonArray corridorsArr = obj.value(QStringLiteral("corridors")).toArray();
    for (const QJsonValue& cv : corridorsArr) {
        const QJsonObject co = cv.toObject();
        NamedCorridor c;
        c.id = co.value(QStringLiteral("id")).toString();
        if (c.id.isEmpty()) continue;
        c.name = co.value(QStringLiteral("name")).toString();
        for (const QJsonValue& nv : co.value(QStringLiteral("nodeIds")).toArray()) {
            c.nodeIds.push_back(nv.toString());
        }
        for (const QJsonValue& sv : co.value(QStringLiteral("segmentIds")).toArray()) {
            c.segmentIds.push_back(sv.toString());
        }
        m.corridors.push_back(c);
    }

    for (const QJsonValue& iv : obj.value(QStringLiteral("importedTrackKeys")).toArray()) {
        m.importedTrackKeys.insert(iv.toString());
    }
    m.throatIgnoreM = obj.value(QStringLiteral("throatIgnoreM")).toDouble(250.0);
    m.divergenceWarnMaxM = obj.value(QStringLiteral("divergenceWarnMaxM")).toDouble(500.0);
    m.activeRulerId = obj.value(QStringLiteral("activeRulerId")).toString();
    return m;
}

bool ProfilerModel::saveToProjectFile(const QString& projectFilePath,
                                      const ProfilerModel& model,
                                      QString* errorMessage) {
    QFile readFile(projectFilePath);
    if (!readFile.open(QIODevice::ReadOnly)) {
        if (errorMessage) *errorMessage = i18n::tr("无法读取项目文件：%1", "Unable to read project file: %1").arg(readFile.errorString());
        return false;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(readFile.readAll(), &err);
    readFile.close();
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) *errorMessage = i18n::tr("项目文件 JSON 损坏：%1", "Corrupted project JSON: %1").arg(err.errorString());
        return false;
    }

    QJsonObject root = doc.object();
    root.insert(QStringLiteral("profiler"), model.toJson());

    return writeProjectBytes(projectFilePath, QJsonDocument(root).toJson(QJsonDocument::Compact),
                             errorMessage);
}

bool ProfilerModel::loadFromProjectFile(const QString& projectFilePath,
                                        ProfilerModel* outModel,
                                        QString* errorMessage) {
    if (!outModel) return false;
    QFile readFile(projectFilePath);
    if (!readFile.open(QIODevice::ReadOnly)) {
        if (errorMessage) *errorMessage = i18n::tr("无法读取项目文件：%1", "Unable to read project file: %1").arg(readFile.errorString());
        return false;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(readFile.readAll(), &err);
    readFile.close();
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) *errorMessage = i18n::tr("项目文件 JSON 损坏：%1", "Corrupted project JSON: %1").arg(err.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("profiler")) && root.value(QStringLiteral("profiler")).isObject()) {
        *outModel = ProfilerModel::fromJson(root.value(QStringLiteral("profiler")).toObject());
    } else {
        *outModel = ProfilerModel();
    }
    return true;
}

QVector<DoorAnimEntry> ProfilerModel::loadDoorAnimLibrary(const QString& projectFilePath) {
    QVector<DoorAnimEntry> out;
    QFile rf(projectFilePath);
    if (!rf.open(QIODevice::ReadOnly)) return out;
    const QJsonDocument doc = QJsonDocument::fromJson(rf.readAll());
    rf.close();
    if (!doc.isObject()) return out;

    const QJsonArray arr = doc.object().value(QStringLiteral("doorAnimLibrary")).toArray();
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        DoorAnimEntry e;
        e.vehicleName = o.value(QStringLiteral("vehicleName")).toString();
        if (e.vehicleName.isEmpty()) continue;
        e.sourceVehicleName = o.value(QStringLiteral("sourceVehicleName")).toString().trimmed();
        e.peakSpeedKmh = o.value(QStringLiteral("peakSpeedKmh")).toDouble(0.0);
        e.doorOpenSec = o.value(QStringLiteral("doorOpenSec")).toDouble(0.0);
        e.doorCloseSec = o.value(QStringLiteral("doorCloseSec")).toDouble(0.0);
        e.isManual = o.value(QStringLiteral("isManual")).toBool(false);
        if (e.sourceVehicleName.isEmpty() && !e.isManual) {
            e.sourceVehicleName = e.vehicleName;
        }
        out.push_back(e);
    }
    return out;
}

bool ProfilerModel::saveDoorAnimLibrary(const QString& projectFilePath,
                                        const QVector<DoorAnimEntry>& entries,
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

    QJsonArray arr;
    for (const DoorAnimEntry& e : entries) {
        QJsonObject o;
        o.insert(QStringLiteral("vehicleName"), e.vehicleName);
        if (!e.sourceVehicleName.isEmpty()) {
            o.insert(QStringLiteral("sourceVehicleName"), e.sourceVehicleName);
        }
        o.insert(QStringLiteral("peakSpeedKmh"), e.peakSpeedKmh);
        o.insert(QStringLiteral("doorOpenSec"), e.doorOpenSec);
        o.insert(QStringLiteral("doorCloseSec"), e.doorCloseSec);
        o.insert(QStringLiteral("isManual"), e.isManual);
        arr.append(o);
    }

    QJsonObject root = doc.object();
    root.insert(QStringLiteral("doorAnimLibrary"), arr);

    return writeProjectBytes(projectFilePath, QJsonDocument(root).toJson(QJsonDocument::Compact),
                             errorMessage);
}

}  // namespace tpft
