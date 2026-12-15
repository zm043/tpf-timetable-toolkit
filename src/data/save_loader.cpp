#include "data/save_loader.h"
#include "core/i18n.h"

#include <QFile>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace tpft {

QString MapInfo::formatRatioText() const {
    if (!isValid()) return QStringLiteral("-");
    const double r = widthM / heightM;
    if (std::abs(r - 1.0) < 0.05) return QStringLiteral("1:1");
    if (r > 1.0) {
        const double rounded = std::round(r);
        if (std::abs(r - rounded) < 0.08) {
            return tpft::i18n::tr("%1:1 (横向)", "%1:1 (Landscape)").arg(static_cast<int>(rounded));
        }
        return tpft::i18n::tr("%1:1 (横向)", "%1:1 (Landscape)").arg(r, 0, 'f', 2);
    } else {
        const double inv = 1.0 / r;
        const double rounded = std::round(inv);
        if (std::abs(inv - rounded) < 0.08) {
            return tpft::i18n::tr("1:%1 (纵向)", "1:%1 (Portrait)").arg(static_cast<int>(rounded));
        }
        return tpft::i18n::tr("1:%1 (纵向)", "1:%1 (Portrait)").arg(inv, 0, 'f', 2);
    }
}

namespace {

size_t findMatchingBrace(const std::string& text, size_t openPos) {
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    for (size_t i = openPos; i < text.size(); ++i) {
        const char ch = text[i];
        if (inStr) {
            if (esc) {
                esc = false;
            } else if (ch == '\\') {
                esc = true;
            } else if (ch == '"') {
                inStr = false;
            }
        } else {
            if (ch == '"') {
                inStr = true;
            } else if (ch == '{') {
                ++depth;
            } else if (ch == '}') {
                --depth;
                if (depth == 0) return i;
            }
        }
    }
    return std::string::npos;
}

std::string unescapeLuaString(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            const char nxt = raw[i + 1];
            if (nxt == '\n') {
                out.push_back('\n');
                ++i;
            } else if (nxt == '\r') {
                out.push_back('\n');
                if (i + 2 < raw.size() && raw[i + 2] == '\n') {
                    i += 2;
                } else {
                    ++i;
                }
            } else if (nxt == 'n') {
                out.push_back('\n');
                ++i;
            } else if (nxt == 'r') {
                ++i;
            } else if (nxt == 't') {
                out.push_back('\t');
                ++i;
            } else {
                out.push_back(nxt);
                ++i;
            }
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

bool extractLuaStringField(const std::string& chunk, const std::string& key, std::string& outVal) {
    const std::string needle = key + " = \"";
    const size_t pos = chunk.find(needle);
    if (pos == std::string::npos) return false;
    size_t i = pos + needle.size();
    std::string raw;
    bool esc = false;
    while (i < chunk.size()) {
        const char ch = chunk[i];
        if (esc) {
            raw.push_back('\\');
            raw.push_back(ch);
            esc = false;
        } else if (ch == '\\') {
            esc = true;
        } else if (ch == '"') {
            outVal = unescapeLuaString(raw);
            return true;
        } else {
            raw.push_back(ch);
        }
        ++i;
    }
    return false;
}

bool extractLuaNumberField(const std::string& chunk, const std::string& key, double& outVal) {
    const std::string needle = key + " = ";
    const size_t pos = chunk.find(needle);
    if (pos == std::string::npos) return false;
    const char* startPtr = chunk.c_str() + pos + needle.size();
    char* endPtr = nullptr;
    const double val = std::strtod(startPtr, &endPtr);
    if (endPtr == startPtr) return false;
    outVal = val;
    return true;
}

bool extractLuaBoolField(const std::string& chunk, const std::string& key, bool& outVal) {
    const std::string needle = key + " = ";
    const size_t pos = chunk.find(needle);
    if (pos == std::string::npos) return false;
    const size_t vPos = pos + needle.size();
    if (chunk.compare(vPos, 4, "true") == 0) {
        outVal = true;
        return true;
    }
    if (chunk.compare(vPos, 5, "false") == 0) {
        outVal = false;
        return true;
    }
    return false;
}

bool findSubTable(const std::string& parent, const std::string& fieldName, std::string& outBlock) {
    const std::string needle = fieldName + " = {";
    const size_t pos = parent.find(needle);
    if (pos == std::string::npos) return false;
    const size_t openPos = parent.find('{', pos);
    const size_t closePos = findMatchingBrace(parent, openPos);
    if (closePos == std::string::npos) return false;
    outBlock = parent.substr(openPos, closePos - openPos + 1);
    return true;
}

std::vector<std::pair<std::string, std::string>> iterateTopLevelTableEntries(const std::string& tableBody) {
    std::vector<std::pair<std::string, std::string>> entries;
    bool inStr = false;
    bool esc = false;
    int depth = 0;

    for (size_t i = 0; i < tableBody.size(); ++i) {
        const char ch = tableBody[i];
        if (inStr) {
            if (esc) esc = false;
            else if (ch == '\\') esc = true;
            else if (ch == '"') inStr = false;
            continue;
        }
        if (ch == '"') {
            inStr = true;
            continue;
        }
        if (ch == '{') {
            ++depth;
            continue;
        }
        if (ch == '}') {
            --depth;
            continue;
        }
        if (depth == 1 && ch == '[') {
            if (i + 1 < tableBody.size() && tableBody[i + 1] == '"') {
                const size_t kStart = i + 2;
                const size_t kEnd = tableBody.find("\"]", kStart);
                if (kEnd != std::string::npos) {
                    const std::string key = tableBody.substr(kStart, kEnd - kStart);
                    const size_t braceOpen = tableBody.find('{', kEnd);
                    if (braceOpen != std::string::npos) {
                        const size_t braceClose = findMatchingBrace(tableBody, braceOpen);
                        if (braceClose != std::string::npos) {
                            entries.emplace_back(key, tableBody.substr(braceOpen, braceClose - braceOpen + 1));
                            i = braceClose;
                        }
                    }
                }
            }
        }
    }
    return entries;
}

std::vector<std::string> iterateArraySubTables(const std::string& arrayBlock) {
    std::vector<std::string> items;
    bool inStr = false;
    bool esc = false;
    int depth = 0;

    for (size_t i = 0; i < arrayBlock.size(); ++i) {
        const char ch = arrayBlock[i];
        if (inStr) {
            if (esc) esc = false;
            else if (ch == '\\') esc = true;
            else if (ch == '"') inStr = false;
            continue;
        }
        if (ch == '"') {
            inStr = true;
            continue;
        }
        if (ch == '{') {
            if (depth == 1) {
                const size_t closePos = findMatchingBrace(arrayBlock, i);
                if (closePos != std::string::npos) {
                    items.push_back(arrayBlock.substr(i, closePos - i + 1));
                    i = closePos;
                    continue;
                }
            }
            ++depth;
        } else if (ch == '}') {
            --depth;
        }
    }
    return items;
}

void parseCsvPoints(const std::string& csvText, QVector<TrajectoryPoint>& outPoints) {
    std::istringstream iss(csvText);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.empty()) continue;
        double vals[14] = {0.0};
        int count = 0;
        const char* p = line.c_str();
        while (*p != '\0' && count < 14) {
            while (*p == ' ' || *p == '\t' || *p == '\r') ++p;
            if (*p == '\0') break;
            char* endp = nullptr;
            const double v = std::strtod(p, &endp);
            if (endp == p) break;
            vals[count++] = v;
            p = endp;
            if (*p == ',') ++p;
        }
        if (count >= 9) {
            TrajectoryPoint pt;
            pt.timeSec = vals[0];
            pt.x = vals[1];
            pt.y = vals[2];
            pt.z = vals[3];
            pt.speedMs = vals[4];
            pt.state = static_cast<int>(vals[5]);
            pt.doorsOpen = (vals[6] > 0.5);
            pt.stopIndex = static_cast<int>(vals[7]);
            pt.lineId = static_cast<int>(vals[8]);
            pt.inStationGroupId = (count >= 10) ? static_cast<int>(vals[9]) : 0;
            pt.edgeEntityId = (count >= 11) ? static_cast<int>(vals[10]) : 0;
            pt.doorDirty = (count >= 12) ? (vals[11] > 0.5) : false;
            if (count >= 13) pt.terminalGroup = static_cast<int>(vals[12]);
            if (count >= 14) pt.trackGroup = static_cast<int>(vals[13]);
            outPoints.push_back(pt);
        }
    }
}

}  // namespace

SaveMapData loadSaveMapData(const QString& savLuaPath) {
    SaveMapData res;

    QFile file(savLuaPath);
    if (!file.exists()) {
        res.errorMessage = tpft::i18n::tr("存档文件不存在：%1", "Save file does not exist: %1").arg(savLuaPath);
        return res;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        res.errorMessage = tpft::i18n::tr("无法读取存档文件：%1", "Unable to read save file: %1").arg(file.errorString());
        return res;
    }
    const QByteArray bytes = file.readAll();
    file.close();

    const std::string content(bytes.constData(), static_cast<size_t>(bytes.size()));

    const size_t modKeyPos = content.find("[\"rail_profiler.lua\"]");
    if (modKeyPos == std::string::npos) {
        res.errorMessage = tpft::i18n::tr(
            "该存档中未检测到配套 Mod 的数据！\n\n"
            "请先在狂热运输 2 中启用「狂热运输时刻表工具箱配套 Mod」，\n"
            "在游戏内点击「立即刷新站点/线路ID」或完成一次录制后再保存游戏。",
            "No companion mod data was found in this save file!\n\n"
            "Please enable \"TPF Timetable Toolkit Companion\" in Transport Fever 2,\n"
            "then click \"Refresh Station/Line IDs\" in-game or complete a recording before saving the game.");
        return res;
    }

    const size_t modOpen = content.find('{', modKeyPos);
    const size_t modClose = (modOpen != std::string::npos) ? findMatchingBrace(content, modOpen) : std::string::npos;
    if (modOpen == std::string::npos || modClose == std::string::npos) {
        res.errorMessage = tpft::i18n::tr(
            "存档中的 Mod 数据块格式损坏，请重新在游戏中保存。",
            "The mod data block in the save file is corrupted. Please save the game again.");
        return res;
    }
    const std::string modBlock = content.substr(modOpen, modClose - modOpen + 1);

    // 1. Strict mapInfo check (required, no fallback for legacy saves)
    std::string mapInfoBlock;
    if (findSubTable(modBlock, "mapInfo", mapInfoBlock)) {
        extractLuaNumberField(mapInfoBlock, "minX", res.mapInfo.minX);
        extractLuaNumberField(mapInfoBlock, "maxX", res.mapInfo.maxX);
        extractLuaNumberField(mapInfoBlock, "minY", res.mapInfo.minY);
        extractLuaNumberField(mapInfoBlock, "maxY", res.mapInfo.maxY);
        extractLuaNumberField(mapInfoBlock, "widthM", res.mapInfo.widthM);
        extractLuaNumberField(mapInfoBlock, "heightM", res.mapInfo.heightM);
        extractLuaNumberField(mapInfoBlock, "aspectRatio", res.mapInfo.aspectRatio);
    }

    if (!res.mapInfo.isValid()) {
        res.errorMessage = tpft::i18n::tr(
            "该存档缺少地图尺寸与比例信息（mapInfo）！\n\n"
            "请确认游戏内已更新并启用最新版「狂热运输时刻表工具箱配套 Mod」，\n"
            "进入存档后点击「立即刷新站点/线路ID」或重新录制，再保存游戏后点击右上角「刷新存档」。",
            "This save file is missing map dimensions and aspect ratio information (mapInfo)!\n\n"
            "Please make sure the latest version of \"TPF Timetable Toolkit Companion\" is installed and enabled in-game.\n"
            "Load the save, click \"Refresh Station/Line IDs\" or make a new recording, then save the game and click \"Refresh Save\" in the upper-right corner.");
        return res;
    }

    // 2. Parse nodes
    std::string nodesBlock;
    if (findSubTable(modBlock, "nodes", nodesBlock)) {
        for (const auto& [key, entry] : iterateTopLevelTableEntries(nodesBlock)) {
            StationNode node;
            node.id = QString::fromStdString(key);
            std::string nameStr;
            extractLuaStringField(entry, "name", nameStr);
            node.name = nameStr.empty() ? node.id : QString::fromUtf8(nameStr.c_str());
            extractLuaNumberField(entry, "x", node.x);
            extractLuaNumberField(entry, "y", node.y);
            extractLuaNumberField(entry, "z", node.z);
            extractLuaBoolField(entry, "isWaypoint", node.isWaypoint);
            double construction = 0;
            if (extractLuaNumberField(entry, "constructionId", construction) && construction > 0)
                node.constructionId = QString::number(qRound64(construction));
            std::string kind;
            if (extractLuaStringField(entry, "railKind", kind)) node.railKind = QString::fromStdString(kind);
            res.nodes.insert(node.id, node);
        }
    }

    // 3. Parse lineDetails
    std::string linesBlock;
    if (findSubTable(modBlock, "lineDetails", linesBlock)) {
        for (const auto& [key, entry] : iterateTopLevelTableEntries(linesBlock)) {
            LineMeta line;
            line.id = QString::fromStdString(key);
            std::string nameStr;
            extractLuaStringField(entry, "name", nameStr);
            line.name = nameStr.empty() ? line.id : QString::fromUtf8(nameStr.c_str());
            std::string stopsBlock;
            if (findSubTable(entry, "stops", stopsBlock)) {
                const char* p = stopsBlock.c_str();
                while (*p != '\0') {
                    if (std::isdigit(static_cast<unsigned char>(*p))) {
                        char* endp = nullptr;
                        const long sid = std::strtol(p, &endp, 10);
                        line.stopNodeIds.push_back(QString::number(sid));
                        p = endp;
                    } else {
                        ++p;
                    }
                }
            }
            res.lines.insert(line.id, line);
        }
    }

    // 4. Parse recorded sessions -> tracks
    std::string sessionsBlock;
    if (findSubTable(modBlock, "sessions", sessionsBlock)) {
        const auto sessionTables = iterateArraySubTables(sessionsBlock);
        for (size_t si = 0; si < sessionTables.size(); ++si) {
            std::string vehiclesBlock;
            if (!findSubTable(sessionTables[si], "vehicles", vehiclesBlock)) continue;

            for (const auto& [vehId, vEntry] : iterateTopLevelTableEntries(vehiclesBlock)) {
                std::string csvStr;
                if (!extractLuaStringField(vEntry, "csv", csvStr)) continue;

                RecordedTrack track;
                track.sessionIndex = static_cast<int>(si + 1);
                track.sessionLabel = QStringLiteral("录制 #%1").arg(static_cast<int>(si + 1));
                track.vehicleId = QString::fromStdString(vehId);

                std::string vehName;
                extractLuaStringField(vEntry, "name", vehName);
                track.vehicleName = vehName.empty() ? track.vehicleId : QString::fromUtf8(vehName.c_str());

                std::string coachName;
                extractLuaStringField(vEntry, "firstCoach", coachName);
                track.firstCoachName = QString::fromUtf8(coachName.c_str());

                double lineIdNum = 0.0;
                extractLuaNumberField(vEntry, "lineId", lineIdNum);
                track.lineId = QString::number(static_cast<long long>(std::llround(lineIdNum)));
                track.lineName = res.lines.contains(track.lineId) ? res.lines[track.lineId].name : track.lineId;

                parseCsvPoints(csvStr, track.points);
                if (track.points.size() >= 2) {
                    std::sort(track.points.begin(), track.points.end(),
                              [](const TrajectoryPoint& a, const TrajectoryPoint& b) {
                                  return a.timeSec < b.timeSec;
                              });
                    res.tracks.push_back(std::move(track));
                }
            }
        }
    }

    res.ok = true;
    return res;
}

WaypointFilterReport filterAndMergeSaveWaypoints(SaveMapData* data,
                                                 const QString& prefix,
                                                 double mergeRadiusM) {
    WaypointFilterReport rep;
    const QString effPrefix = prefix.trimmed();
    rep.prefix = effPrefix;
    rep.mergeRadiusM = (mergeRadiusM > 0.5) ? mergeRadiusM : 15.0;
    if (!data) return rep;

    struct RawWp {
        QString id;
        QString rawName;
        QString cleanName;
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
    };

    QHash<QString, QVector<RawWp>> byCleanName;
    QSet<QString> removedNodeIds;

    for (auto it = data->nodes.constBegin(); it != data->nodes.constEnd(); ++it) {
        if (!it.value().isWaypoint) continue;
        ++rep.totalRawWaypoints;
        const QString trimmed = it.value().name.trimmed();
        QString clean = trimmed;
        if (!effPrefix.isEmpty()) {
            if (!trimmed.startsWith(effPrefix)) {
                ++rep.ignoredNoPrefixCount;
                if (rep.ignoredSampleNames.size() < 12) {
                    rep.ignoredSampleNames.push_back(trimmed);
                }
                removedNodeIds.insert(it.key());
                continue;
            }
            clean = trimmed.mid(effPrefix.size()).trimmed();
            if (clean.isEmpty()) {
                ++rep.ignoredNoPrefixCount;
                removedNodeIds.insert(it.key());
                continue;
            }
        }
        byCleanName[clean].push_back(
            RawWp{it.key(), trimmed, clean, it.value().x, it.value().y, it.value().z});
    }

    QHash<QString, QString> idRemap;  // oldId -> canonicalId

    for (auto it = byCleanName.constBegin(); it != byCleanName.constEnd(); ++it) {
        const auto& list = it.value();
        const int m = list.size();
        QVector<bool> vis(m, false);
        for (int i = 0; i < m; ++i) {
            if (vis[i]) continue;
            QVector<int> comp;
            QVector<int> stk{i};
            vis[i] = true;
            while (!stk.isEmpty()) {
                const int u = stk.back();
                stk.pop_back();
                comp.push_back(u);
                for (int v = 0; v < m; ++v) {
                    if (vis[v]) continue;
                    const double d = std::hypot(list[u].x - list[v].x, list[u].y - list[v].y);
                    const double dz = std::abs(list[u].z - list[v].z);
                    if (d <= rep.mergeRadiusM && dz <= 5.0) {
                        vis[v] = true;
                        stk.push_back(v);
                    }
                }
            }

            std::sort(comp.begin(), comp.end(), [&](int a, int b) {
                return list[a].id < list[b].id;
            });

            MergedWaypointGroup grp;
            grp.canonicalId = list[comp.front()].id;
            grp.displayName = it.key();
            double sx = 0.0, sy = 0.0, sz = 0.0;
            for (int a = 0; a < comp.size(); ++a) {
                const auto& wa = list[comp[a]];
                grp.rawNodeIds.push_back(wa.id);
                grp.rawNames.push_back(wa.rawName);
                sx += wa.x;
                sy += wa.y;
                sz += wa.z;
                for (int b = a + 1; b < comp.size(); ++b) {
                    const auto& wb = list[comp[b]];
                    grp.maxPairDistM = std::max(grp.maxPairDistM, std::hypot(wa.x - wb.x, wa.y - wb.y));
                }
                if (wa.id != grp.canonicalId) {
                    idRemap.insert(wa.id, grp.canonicalId);
                    removedNodeIds.insert(wa.id);
                }
            }
            const double inv = 1.0 / static_cast<double>(comp.size());
            grp.x = sx * inv;
            grp.y = sy * inv;
            grp.z = sz * inv;

            // Update canonical node in data->nodes
            auto& cn = data->nodes[grp.canonicalId];
            cn.id = grp.canonicalId;
            cn.name = grp.displayName;
            cn.x = grp.x;
            cn.y = grp.y;
            cn.z = grp.z;
            cn.isWaypoint = true;
            cn.mergedAnchors.clear();
            if (comp.size() >= 2) {
                cn.mergedAnchors.reserve(comp.size());
                for (int idx : comp) {
                    const auto& wa = list[idx];
                    WaypointAnchor anc;
                    anc.sourceId = wa.id;
                    anc.sourceName = wa.rawName;
                    anc.x = wa.x;
                    anc.y = wa.y;
                    anc.z = wa.z;
                    cn.mergedAnchors.push_back(std::move(anc));
                }
            }

            rep.mergedGroups.push_back(std::move(grp));
        }
    }

    // Remove ignored & absorbed waypoint nodes
    for (const QString& rid : removedNodeIds) {
        data->nodes.remove(rid);
    }

    // Remap and clean all LineMeta::stopNodeIds
    for (auto lit = data->lines.begin(); lit != data->lines.end(); ++lit) {
        QVector<QString> cleaned;
        cleaned.reserve(lit->stopNodeIds.size());
        for (const QString& sid : lit->stopNodeIds) {
            QString mapped = idRemap.contains(sid) ? idRemap.value(sid) : sid;
            if (removedNodeIds.contains(mapped) && !data->nodes.contains(mapped)) {
                continue;
            }
            if (!cleaned.isEmpty() && cleaned.back() == mapped) continue;
            cleaned.push_back(mapped);
        }
        lit->stopNodeIds = std::move(cleaned);
    }

    std::sort(rep.mergedGroups.begin(), rep.mergedGroups.end(),
              [](const MergedWaypointGroup& a, const MergedWaypointGroup& b) {
                  return a.displayName < b.displayName;
              });
    return rep;
}

}  // namespace tpft
