#include "data/station_relations.h"
#include "core/i18n.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>

namespace tpft {
bool freightNode(const StationNode& n) {
    if (n.railKind == "cargo" || n.railKind == "passenger") return n.railKind == "cargo";
    return n.name.contains(QStringLiteral("货场")) || n.name.contains(QStringLiteral("货运"))
        || n.name.contains(QStringLiteral("编组")) || n.name.contains(QStringLiteral("机务段"))
        || n.name.contains(QStringLiteral("车辆段")) || n.name.contains(QStringLiteral("动车所"))
        || n.name.contains("freight", Qt::CaseInsensitive) || n.name.contains("cargo", Qt::CaseInsensitive);
}

QString StationRelation::key() const {
    auto ids = members;
    ids.sort();
    return ids.join('_');
}

StationRelation StationRelations::find(const QString& id) const {
    for (const auto& g : groups) if (g.members.contains(id)) return g;
    return {};
}

void StationRelations::put(StationRelation g) {
    g.members.removeAll(QString());
    g.members.removeDuplicates();
    if (g.members.size() < 2) return;
    for (const auto& id : g.members) {
        const auto old = find(id);
        if (!old.members.isEmpty()) groups.remove(old.key());
    }
    if (!g.members.contains(g.through)) g.through.clear();
    separate.remove(g.key());
    groups.insert(g.key(), g);
}

StationRelations StationRelations::read(const QJsonObject& root) {
    StationRelations out;
    const auto obj = root["stationRelations"].toObject();
    for (const auto& v : obj["separate"].toArray()) out.separate.insert(v.toString());
    for (const auto& v : obj["groups"].toArray()) {
        const auto o = v.toObject();
        StationRelation g;
        for (const auto& id : o["members"].toArray()) g.members.append(id.toString());
        g.name = o["name"].toString();
        g.through = o["through"].toString();
        g.display = o["display"].toString("auto");
        g.joint = o["joint"].toBool();
        out.put(g);
    }
    // Recover existing manual merges in projects predating stationRelations.
    const auto active = root["stationLayouts"].toObject()["stations"].toObject();
    for (auto it = active.begin(); it != active.end(); ++it) {
        if (!it.key().startsWith("merged_")) continue;
        const auto yard = StationLayout::fromJson(it.value().toObject());
        if (!yard.isMerged()) continue;
        auto g = out.find(yard.mergedSourceIds.first());
        g.members = yard.mergedSourceIds;
        if (g.name.isEmpty()) g.name = yard.name;
        g.joint = true;
        out.put(g);
    }
    return out;
}

StationRelations StationRelations::load(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return read(QJsonDocument::fromJson(f.readAll()).object());
}

void StationRelations::discover(const QMap<QString, StationNode>& nodes, const StationLayoutLibrary* yards) {
    for (auto it = groups.begin(); it != groups.end(); ) {
        if (it->automatic) it = groups.erase(it);
        else ++it;
    }
    QMap<QString, QStringList> sets;
    for (const auto& n : nodes)
        if (!n.isWaypoint && !n.constructionId.isEmpty()) sets["c"+n.constructionId].append(n.id);
    // Legacy scans: only exact, nonempty building edge sets count. Never use throat overlap.
    if (yards) for (const auto& s : yards->stations) {
        if (s.isMerged() || !nodes.value(s.stationId).constructionId.isEmpty()) continue;
        QStringList edges;
        for (const auto& e : s.edges) if (e.isStation && e.id > 0) edges.append(QString::number(e.id));
        if (edges.isEmpty()) continue;
        edges.sort();
        sets["e"+edges.join(',')].append(s.stationId);
    }
    for (const auto& ids : sets) {
        if (ids.size() < 2) continue;
        StationRelation g;
        g.members = ids;
        if (separate.contains(g.key())) continue;
        bool taken = false;
        for (const auto& id : ids) if (!find(id).members.isEmpty()) taken = true;
        if (taken) continue;
        g.automatic = true;
        g.joint = true;
        for (const auto& id : ids) {
            const auto n = nodes.value(id);
            if (!freightNode(n) && !n.name.isEmpty()) { g.name = n.name; break; }
        }
        if (g.name.isEmpty() && yards) g.name = yards->stations.value(ids.first()).name;
        put(g);
    }
}

bool StationRelations::save(const QString& path, const StationLayoutLibrary* yards, QString* error) const {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = f.errorString(); return false; }
    auto root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    if (root.isEmpty()) {
        if (error) *error = i18n::tr("项目文件无法读取，已取消保存。","Invalid project. Changes were not saved.");
        return false;
    }
    QJsonArray list;
    for (const auto& g : groups) {
        if (g.automatic) continue; // Derived again from fresh construction metadata.
        list.append(QJsonObject{{"members", QJsonArray::fromStringList(g.members)}, {"name",g.name},
                    {"through",g.through},{"display",g.display},{"joint",g.joint}});
    }
    auto obj = root["stationRelations"].toObject();
    obj["groups"] = list;
    obj["separate"] = QJsonArray::fromStringList(separate.values());
    root["stationRelations"] = obj;
    if (yards) {
        root["stationLayouts"] = yards->toJson();
        root.remove("timetableScheduleCache");
    }
    QSaveFile out(path);
    const auto bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit()) return true;
    if (error) *error = out.errorString();
    return false;
}

bool joinYards(StationLayoutLibrary& lib, const StationRelation& g) {
    QStringList members = g.members;
    members.sort();
    const QString mergedId = QStringLiteral("merged_") + members.join(QStringLiteral("_"));
    if (lib.stations.contains(mergedId)) {
        auto& active = lib.stations[mergedId];
        if (active.mergedSourceIds == members) {
            active.name = g.name.isEmpty() ? active.name : g.name;
            if (lib.originalStations.contains(mergedId))
                lib.originalStations[mergedId].name = active.name;
            return true;
        }
    }
    QVector<StationLayout> sources;
    for (const auto& id : g.members) {
        auto it = lib.stations.constFind(id);
        if (it == lib.stations.cend() || it->isMerged()) return false;
        sources.append(*it);
    }
    if (sources.size() < 2) return false;
    auto merged = buildMergedStationLayout(sources, g.name.isEmpty() ? sources.first().name : g.name);
    if (!merged.isMerged()) return false;
    for (const auto& s : sources) {
        if (!lib.originalStations.contains(s.stationId)) lib.originalStations.insert(s.stationId, s);
        lib.stations.remove(s.stationId);
    }
    lib.stations.insert(merged.stationId, merged);
    lib.originalStations.insert(merged.stationId, merged);
    return true;
}

// Resolve a whole visit, not individual samples. A visual/manual association is
// never evidence that two independent constructions own the same track.
void StationRelations::resolveVisits(SaveMapData& data) const {
    // Resolve only groups that the game proved to be in one construction.
    // A manual map association between separate buildings is visual metadata
    // and must never turn a passenger through movement into a freight visit.
    QVector<QPair<QSet<int>, QString>> groupsToResolve;
    for (const auto& group : groups) {
        if (group.members.size() < 2) continue;
        QString construction;
        QSet<int> members;
        bool sameConstruction = true;
        for (const auto& id : group.members) {
            const auto node = data.nodes.constFind(id);
            if (node == data.nodes.cend() || node->isWaypoint || node->constructionId.isEmpty()
                || id.toInt() <= 0) {
                sameConstruction = false;
                break;
            }
            if (construction.isEmpty()) construction = node->constructionId;
            if (construction != node->constructionId) {
                sameConstruction = false;
                break;
            }
            members.insert(id.toInt());
        }
        if (sameConstruction && members.size() >= 2) groupsToResolve.append({members, construction});
    }
    for (auto& tr : data.tracks) {
        auto& pts = tr.points;
        for (qsizetype i = 0; i < pts.size();) {
            const auto groupIt = std::find_if(groupsToResolve.cbegin(), groupsToResolve.cend(),
                [&](const auto& group) { return group.first.contains(pts[i].inStationGroupId); });
            if (groupIt == groupsToResolve.cend()) { ++i; continue; }
            const auto& members = groupIt->first;
            QSet<int> stops, tracks;
            bool stopped = false;
            qsizetype j = i;
            for (; j < pts.size(); ++j) {
                const auto& p = pts[j];
                if (!members.contains(p.inStationGroupId)) {
                    if (p.inStationGroupId != 0) break;
                    auto k = j;
                    while (k < pts.size() && !pts[k].inStationGroupId && k-j < 7) ++k;
                    if (k == pts.size() || !members.contains(pts[k].inStationGroupId) || k-j > 6) break;
                    j = k-1;
                    continue;
                }
                if (members.contains(p.trackGroup)) tracks.insert(p.trackGroup);
                if (p.state != 2) continue;
                stopped = true;
                if (members.contains(p.terminalGroup)) stops.insert(p.terminalGroup);
            }
            int chosen = 0;
            if (stops.size() == 1) chosen = *stops.begin();
            else if (stops.isEmpty() && tracks.size() == 1) chosen = *tracks.begin();
            else if (!stopped) {
                const int configured = find(QString::number(pts[i].inStationGroupId)).through.toInt();
                if (members.contains(configured)) chosen = configured;
            }
            if (chosen) for (auto k = i; k < j; ++k)
                if (pts[k].inStationGroupId) pts[k].inStationGroupId = chosen;
            i = j;
        }
    }
}
}
