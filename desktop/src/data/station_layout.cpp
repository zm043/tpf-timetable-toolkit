#include "data/station_layout.h"
#include "core/i18n.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <algorithm>
#include <QStringList>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>

namespace tpft {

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

bool findSubTable(const std::string& parent, const std::string& fieldName, std::string& outBlock) {
    if (parent.empty() || parent.front() != '{') {
        const std::string needle = fieldName + " = {";
        const size_t pos = parent.find(needle);
        if (pos == std::string::npos) return false;
        const size_t openPos = parent.find('{', pos);
        const size_t closePos = findMatchingBrace(parent, openPos);
        if (closePos == std::string::npos) return false;
        outBlock = parent.substr(openPos, closePos - openPos + 1);
        return true;
    }
    bool inStr = false;
    bool esc = false;
    int depth = 0;
    for (size_t i = 0; i < parent.size(); ++i) {
        const char ch = parent[i];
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
        if (depth == 1 && i + fieldName.size() <= parent.size() &&
            parent.compare(i, fieldName.size(), fieldName) == 0) {
            const char prev = (i > 0) ? parent[i - 1] : '\n';
            const bool prevOk = !(std::isalnum(static_cast<unsigned char>(prev)) || prev == '_');
            size_t p = i + fieldName.size();
            const bool nextOk = (p >= parent.size()) ||
                                !(std::isalnum(static_cast<unsigned char>(parent[p])) || parent[p] == '_');
            if (!prevOk || !nextOk) continue;
            while (p < parent.size() && std::isspace(static_cast<unsigned char>(parent[p]))) ++p;
            if (p < parent.size() && parent[p] == '=') {
                ++p;
                while (p < parent.size() && std::isspace(static_cast<unsigned char>(parent[p]))) ++p;
                if (p < parent.size() && parent[p] == '{') {
                    const size_t closePos = findMatchingBrace(parent, p);
                    if (closePos != std::string::npos) {
                        outBlock = parent.substr(p, closePos - p + 1);
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

void parseNodesCsv(const std::string& csv, QVector<YardNode>* outNodes) {
    std::istringstream iss(csv);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.empty()) continue;
        const QStringList parts = QString::fromStdString(line).split(',');
        if (parts.size() < 6) continue;
        YardNode n;
        n.id = parts[0].toLongLong();
        n.x = parts[1].toDouble();
        n.y = parts[2].toDouble();
        n.z = parts[3].toDouble();
        n.degree = parts[4].toInt();
        n.doubleSlip = (parts[5].toInt() != 0);
        outNodes->push_back(n);
    }
}

void parseEdgesCsv(const std::string& csv, QVector<YardEdge>* outEdges) {
    std::istringstream iss(csv);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.empty()) continue;
        const QStringList parts = QString::fromStdString(line).split(',');
        if (parts.size() < 13) continue;
        YardEdge e;
        e.id = parts[0].toLongLong();
        e.n0 = parts[1].toLongLong();
        e.n1 = parts[2].toLongLong();
        e.t0x = parts[3].toDouble();
        e.t0y = parts[4].toDouble();
        e.t1x = parts[5].toDouble();
        e.t1y = parts[6].toDouble();
        e.speedKmh = parts[7].toDouble();
        e.catenary = (parts[8].toInt() != 0);
        e.isStation = (parts[9].toInt() != 0);
        e.platformIdx = parts[10].toInt();
        e.signalMask = parts[11].toInt();
        e.hasWaypoint = (parts[12].toInt() != 0);
        outEdges->push_back(e);
    }
}

void parseExitsCsv(const std::string& csv, QVector<YardExit>* outExits) {
    std::istringstream iss(csv);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.empty()) continue;
        const QString qline = QString::fromUtf8(line.c_str(), static_cast<int>(line.size()));
        const int c1 = qline.indexOf(',');
        const int c2 = (c1 >= 0) ? qline.indexOf(',', c1 + 1) : -1;
        const int c3 = (c2 >= 0) ? qline.indexOf(',', c2 + 1) : -1;
        if (c1 < 0 || c2 < 0 || c3 < 0) continue;
        YardExit ex;
        ex.nodeId = qline.left(c1).toLongLong();
        ex.toStationId = qline.mid(c1 + 1, c2 - c1 - 1).toLongLong();
        ex.distM = qline.mid(c2 + 1, c3 - c2 - 1).toDouble();
        ex.toStationName = qline.mid(c3 + 1).trimmed();
        outExits->push_back(ex);
    }
}

}  // namespace

QPointF StationLayout::principalAxis() const {
    QHash<qint64, QPointF> nodePos;
    nodePos.reserve(nodes.size());
    for (const auto& n : nodes) {
        nodePos.insert(n.id, QPointF(n.x, n.y));
    }

    // Use double-angle vector sum over station edges so opposite directions reinforce
    double sumCos2 = 0.0;
    double sumSin2 = 0.0;
    double totalW = 0.0;

    auto accumulateEdge = [&](const YardEdge& e) {
        const auto it0 = nodePos.constFind(e.n0);
        const auto it1 = nodePos.constFind(e.n1);
        if (it0 == nodePos.constEnd() || it1 == nodePos.constEnd()) return;
        const double dx = it1->x() - it0->x();
        const double dy = it1->y() - it0->y();
        const double len = std::hypot(dx, dy);
        if (len < 1e-3) return;
        const double ang = std::atan2(dy, dx);
        sumCos2 += len * std::cos(2.0 * ang);
        sumSin2 += len * std::sin(2.0 * ang);
        totalW += len;
    };

    for (const auto& e : edges) {
        if (e.isStation) accumulateEdge(e);
    }
    if (totalW < 1e-3) {
        for (const auto& e : edges) {
            accumulateEdge(e);
        }
    }
    if (totalW < 1e-3) {
        return QPointF(1.0, 0.0);
    }

    double theta = 0.5 * std::atan2(sumSin2, sumCos2);
    double ax = std::cos(theta);
    double ay = std::sin(theta);
    // Prefer pointing generally to the right (+X), or if vertical, pointing up (+Y)
    if (ax < -1e-4 || (std::abs(ax) <= 1e-4 && ay < 0.0)) {
        ax = -ax;
        ay = -ay;
    }
    return QPointF(ax, ay);
}

QPointF StationLayout::evalHermite(const QPointF& p0,
                                   const QPointF& p1,
                                   const QPointF& t0,
                                   const QPointF& t1,
                                   double t) {
    const double t2 = t * t;
    const double t3 = t2 * t;
    const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
    const double h10 = t3 - 2.0 * t2 + t;
    const double h01 = -2.0 * t3 + 3.0 * t2;
    const double h11 = t3 - t2;
    return QPointF(
        h00 * p0.x() + h10 * t0.x() + h01 * p1.x() + h11 * t1.x(),
        h00 * p0.y() + h10 * t0.y() + h01 * p1.y() + h11 * t1.y()
    );
}

QPointF StationLayout::evalHermiteTangent(const QPointF& p0,
                                          const QPointF& p1,
                                          const QPointF& t0,
                                          const QPointF& t1,
                                          double t) {
    const double t2 = t * t;
    const double dh00 = 6.0 * t2 - 6.0 * t;
    const double dh10 = 3.0 * t2 - 4.0 * t + 1.0;
    const double dh01 = -6.0 * t2 + 6.0 * t;
    const double dh11 = 3.0 * t2 - 2.0 * t;
    return QPointF(
        dh00 * p0.x() + dh10 * t0.x() + dh01 * p1.x() + dh11 * t1.x(),
        dh00 * p0.y() + dh10 * t0.y() + dh01 * p1.y() + dh11 * t1.y()
    );
}

bool StationLayout::hasPlatformIndices() const {
    for (const auto& claim : platformClaims) {
        if (claim.platformIdx <= 0) continue;
        for (const auto& edge : edges) {
            if (edge.id == claim.edgeId && edge.isStation) return true;
        }
    }
    for (const auto& e : edges) {
        if (e.isStation && e.platformIdx > 0) return true;
    }
    return false;
}

QJsonObject StationLayout::toJson() const {
    QJsonObject o;
    o[QStringLiteral("stationId")] = stationId;
    o[QStringLiteral("name")] = name;
    o[QStringLiteral("x")] = x;
    o[QStringLiteral("y")] = y;
    o[QStringLiteral("z")] = z;
    o[QStringLiteral("platformCount")] = platformCount;
    o[QStringLiteral("switchCount")] = switchCount;
    if (!mergedSourceIds.isEmpty()) {
        o[QStringLiteral("mergedSourceIds")] = QJsonArray::fromStringList(mergedSourceIds);
    }
    if (!mergedSourceNames.isEmpty()) {
        o[QStringLiteral("mergedSourceNames")] = QJsonArray::fromStringList(mergedSourceNames);
    }

    QJsonArray nArr;
    for (const auto& n : nodes) {
        QJsonArray row;
        row.append(static_cast<double>(n.id));
        row.append(n.x);
        row.append(n.y);
        row.append(n.z);
        row.append(n.degree);
        row.append(n.doubleSlip ? 1 : 0);
        nArr.append(row);
    }
    o[QStringLiteral("nodes")] = nArr;

    QJsonArray eArr;
    for (const auto& e : edges) {
        QJsonArray row;
        row.append(static_cast<double>(e.id));
        row.append(static_cast<double>(e.n0));
        row.append(static_cast<double>(e.n1));
        row.append(e.t0x);
        row.append(e.t0y);
        row.append(e.t1x);
        row.append(e.t1y);
        row.append(e.speedKmh);
        row.append(e.catenary ? 1 : 0);
        row.append(e.isStation ? 1 : 0);
        row.append(e.platformIdx);
        row.append(e.signalMask);
        row.append(e.hasWaypoint ? 1 : 0);
        // Keep the original 13 positional fields compatible with existing projects.
        if (!e.ownerStationId.isEmpty()) {
            QJsonObject metadata;
            metadata[QStringLiteral("os")] = e.ownerStationId;
            row.append(metadata);
        }
        eArr.append(row);
    }
    o[QStringLiteral("edges")] = eArr;

    QJsonArray exArr;
    for (const auto& ex : exits) {
        QJsonObject exo;
        exo[QStringLiteral("nodeId")] = static_cast<double>(ex.nodeId);
        exo[QStringLiteral("toStationId")] = static_cast<double>(ex.toStationId);
        exo[QStringLiteral("distM")] = ex.distM;
        exo[QStringLiteral("toStationName")] = ex.toStationName;
        if (!ex.enabled) {
            exo[QStringLiteral("enabled")] = false;
        }
        if (ex.directionOverride != 0) {
            exo[QStringLiteral("directionOverride")] = ex.directionOverride;
        }
        exArr.append(exo);
    }
    o[QStringLiteral("exits")] = exArr;
    QJsonArray claims;
    for (const auto& c : platformClaims)
        claims.append(QJsonObject{{"edgeId",static_cast<double>(c.edgeId)},
            {"platformIdx",c.platformIdx},{"owner",c.ownerStationId}});
    o["platformClaims"] = claims;
    return o;
}

StationLayout StationLayout::fromJson(const QJsonObject& o) {
    StationLayout s;
    s.stationId = o[QStringLiteral("stationId")].toString();
    s.name = o[QStringLiteral("name")].toString();
    s.x = o[QStringLiteral("x")].toDouble();
    s.y = o[QStringLiteral("y")].toDouble();
    s.z = o[QStringLiteral("z")].toDouble();
    s.platformCount = o[QStringLiteral("platformCount")].toInt();
    s.switchCount = o[QStringLiteral("switchCount")].toInt();
    for (const auto& v : o[QStringLiteral("mergedSourceIds")].toArray()) {
        if (v.isString()) {
            s.mergedSourceIds.append(v.toString());
        }
    }
    for (const auto& v : o[QStringLiteral("mergedSourceNames")].toArray()) {
        if (v.isString()) {
            s.mergedSourceNames.append(v.toString());
        }
    }

    for (const auto& v : o["platformClaims"].toArray()) {
        const auto c = v.toObject();
        YardPlatformClaim claim;
        claim.edgeId = static_cast<qint64>(c["edgeId"].toDouble());
        claim.platformIdx = c["platformIdx"].toInt();
        claim.ownerStationId = c["owner"].toString();
        if (claim.edgeId > 0 && claim.platformIdx > 0) s.platformClaims.append(claim);
    }
    for (const auto& v : o[QStringLiteral("nodes")].toArray()) {
        const QJsonArray r = v.toArray();
        if (r.size() < 6) continue;
        YardNode n;
        n.id = static_cast<qint64>(r[0].toDouble());
        n.x = r[1].toDouble();
        n.y = r[2].toDouble();
        n.z = r[3].toDouble();
        n.degree = r[4].toInt();
        n.doubleSlip = (r[5].toInt() != 0);
        s.nodes.push_back(n);
    }
    for (const auto& v : o[QStringLiteral("edges")].toArray()) {
        const QJsonArray r = v.toArray();
        if (r.size() < 13) continue;
        YardEdge e;
        e.id = static_cast<qint64>(r[0].toDouble());
        e.n0 = static_cast<qint64>(r[1].toDouble());
        e.n1 = static_cast<qint64>(r[2].toDouble());
        e.t0x = r[3].toDouble();
        e.t0y = r[4].toDouble();
        e.t1x = r[5].toDouble();
        e.t1y = r[6].toDouble();
        e.speedKmh = r[7].toDouble();
        e.catenary = (r[8].toInt() != 0);
        e.isStation = (r[9].toInt() != 0);
        e.platformIdx = r[10].toInt();
        e.signalMask = r[11].toInt();
        e.hasWaypoint = (r[12].toInt() != 0);
        if (r.size() > 13 && r[13].isObject()) {
            e.ownerStationId = r[13].toObject().value(QStringLiteral("os")).toString();
        }
        s.edges.push_back(e);
    }
    for (const auto& v : o[QStringLiteral("exits")].toArray()) {
        const QJsonObject exo = v.toObject();
        YardExit ex;
        ex.nodeId = static_cast<qint64>(exo[QStringLiteral("nodeId")].toDouble());
        ex.toStationId = static_cast<qint64>(exo[QStringLiteral("toStationId")].toDouble());
        ex.distM = exo[QStringLiteral("distM")].toDouble();
        ex.toStationName = exo[QStringLiteral("toStationName")].toString();
        ex.enabled = exo.contains(QStringLiteral("enabled"))
                         ? exo[QStringLiteral("enabled")].toBool(true)
                         : true;
        ex.directionOverride = exo[QStringLiteral("directionOverride")].toInt(0);
        s.exits.push_back(ex);
    }
    return s;
}

QJsonObject StationLayoutLibrary::toJson() const {
    QJsonObject o;
    o[QStringLiteral("throatRadiusM")] = throatRadiusM;
    QJsonObject stObj;
    for (auto it = stations.constBegin(); it != stations.constEnd(); ++it) {
        stObj[it.key()] = it.value().toJson();
    }
    o[QStringLiteral("stations")] = stObj;
    if (!originalStations.isEmpty()) {
        // Absorbed sources have no active entry but must survive project reloads.
        QMap<QString, bool> absorbedIds;
        for (auto it = stations.constBegin(); it != stations.constEnd(); ++it) {
            if (it.value().isMerged()) {
                for (const QString& sourceId : it.value().mergedSourceIds) {
                    absorbedIds.insert(sourceId, true);
                }
            }
        }
        QJsonObject origObj;
        for (auto it = originalStations.constBegin(); it != originalStations.constEnd(); ++it) {
            if (stations.contains(it.key()) || absorbedIds.contains(it.key())) {
                origObj[it.key()] = it.value().toJson();
            }
        }
        if (!origObj.isEmpty()) {
            o[QStringLiteral("originalStations")] = origObj;
        }
    }
    return o;
}

StationLayoutLibrary StationLayoutLibrary::fromJson(const QJsonObject& o) {
    StationLayoutLibrary lib;
    lib.throatRadiusM = o[QStringLiteral("throatRadiusM")].toDouble(600.0);
    const QJsonObject stObj = o[QStringLiteral("stations")].toObject();
    for (auto it = stObj.constBegin(); it != stObj.constEnd(); ++it) {
        StationLayout s = StationLayout::fromJson(it.value().toObject());
        if (!s.stationId.isEmpty()) {
            lib.stations.insert(s.stationId, s);
        }
    }
    const QJsonObject origObj = o[QStringLiteral("originalStations")].toObject();
    for (auto it = origObj.constBegin(); it != origObj.constEnd(); ++it) {
        StationLayout s = StationLayout::fromJson(it.value().toObject());
        if (!s.stationId.isEmpty()) {
            lib.originalStations.insert(s.stationId, s);
        }
    }
    return lib;
}

namespace {

void recomputeStationLayoutCounts(StationLayout& layout) {
    layout.switchCount = 0;
    for (const YardNode& node : layout.nodes) {
        if (node.degree >= 3) {
            ++layout.switchCount;
        }
    }

    // Preserve per-source logical platform claims even when physical edges overlap.
    QMap<QString, QMap<int, bool>> platforms;
    QSet<qint64> validEdges;
    for (const auto& edge : layout.edges) validEdges.insert(edge.id);
    for (const auto& c : layout.platformClaims) {
        if (validEdges.contains(c.edgeId) && c.platformIdx > 0)
            platforms[c.ownerStationId.isEmpty()?layout.stationId:c.ownerStationId].insert(c.platformIdx,true);
    }
    if (layout.platformClaims.isEmpty()) for (const YardEdge& edge : layout.edges) {
        if (!edge.isStation || edge.platformIdx <= 0) continue;
        const QString& owner = edge.ownerStationId.isEmpty()?layout.stationId:edge.ownerStationId;
        platforms[owner].insert(edge.platformIdx,true);
    }

    layout.platformCount = 0;
    for (auto it = platforms.constBegin(); it != platforms.constEnd(); ++it) {
        layout.platformCount += static_cast<int>(it.value().size());
    }
}

bool stationLayoutRawDiffers(const StationLayout& a, const StationLayout& b) {
    if (a.nodes.size() != b.nodes.size()
        || a.edges.size() != b.edges.size()
        || a.exits.size() != b.exits.size()
        || a.platformClaims.size() != b.platformClaims.size()
        || a.name != b.name) {
        return true;
    }

    // Compare by entity ID so serialization order does not trigger a refresh.
    // Round coordinates to millimetres to suppress floating-point export noise.
    auto claimKeys=[](const QVector<YardPlatformClaim>& claims) {
        QSet<QString> keys;
        for (const auto& c : claims)
            keys.insert(QStringLiteral("%1|%2|%3").arg(c.edgeId).arg(c.platformIdx).arg(c.ownerStationId));
        return keys;
    };
    if (claimKeys(a.platformClaims) != claimKeys(b.platformClaims)) return true;
    QMap<qint64, const YardNode*> nodesById;
    for (const YardNode& node : a.nodes) {
        nodesById.insert(node.id, &node);
    }
    for (const YardNode& node : b.nodes) {
        const auto it = nodesById.constFind(node.id);
        if (it == nodesById.constEnd()) {
            return true;
        }
        const YardNode& previous = *it.value();
        if (qRound64(previous.x * 1000.0) != qRound64(node.x * 1000.0)
            || qRound64(previous.y * 1000.0) != qRound64(node.y * 1000.0)
            || qRound64(previous.z * 1000.0) != qRound64(node.z * 1000.0)) {
            return true;
        }
    }

    QMap<qint64, const YardEdge*> edgesById;
    for (const YardEdge& edge : a.edges) {
        edgesById.insert(edge.id, &edge);
    }
    for (const YardEdge& edge : b.edges) {
        const auto it = edgesById.constFind(edge.id);
        if (it == edgesById.constEnd()) {
            return true;
        }
        const YardEdge& previous = *it.value();
        if (previous.speedKmh != edge.speedKmh
            || previous.isStation != edge.isStation
            || previous.platformIdx != edge.platformIdx) {
            return true;
        }
    }

    // Count repeated exit pairs as well as distinct destinations.
    QMap<qint64, QMap<QString, int>> exitCounts;
    for (const YardExit& exit : a.exits) {
        ++exitCounts[exit.nodeId][exit.toStationName];
    }
    for (const YardExit& exit : b.exits) {
        auto nodeIt = exitCounts.find(exit.nodeId);
        if (nodeIt == exitCounts.end()) {
            return true;
        }
        auto& destinations = nodeIt.value();
        auto destinationIt = destinations.find(exit.toStationName);
        if (destinationIt == destinations.end() || destinationIt.value() <= 0) {
            return true;
        }
        --destinationIt.value();
    }
    return false;
}

const YardExit* findMatchingLayoutExit(const QVector<YardExit>& exits,
                                       const YardExit& reference) {
    const YardExit* singleCandidate = nullptr;
    const YardExit* nameCandidate = nullptr;
    qsizetype candidateCount = 0;
    for (const YardExit& candidate : exits) {
        if (candidate.nodeId != reference.nodeId) {
            continue;
        }
        if (reference.toStationId != 0
            && candidate.toStationId == reference.toStationId) {
            return &candidate;
        }
        if (candidate.toStationName == reference.toStationName) {
            nameCandidate = &candidate;
        }
        singleCandidate = &candidate;
        ++candidateCount;
    }
    if (nameCandidate != nullptr) {
        return nameCandidate;
    }
    // A unique node still identifies an exit after a destination rename.
    return candidateCount == 1 ? singleCandidate : nullptr;
}

StationLayout applyCropsAndExitOverrides(const StationLayout& fresh,
                                         const StationLayout& prevOrig,
                                         const StationLayout& prevEdited) {
    StationLayout updated = fresh;

    QMap<qint64, bool> removedEdgeIds;
    for (const YardEdge& edge : prevOrig.edges) {
        removedEdgeIds.insert(edge.id, true);
    }
    for (const YardEdge& edge : prevEdited.edges) {
        removedEdgeIds.remove(edge.id);
    }

    QMap<qint64, bool> referencedNodes;
    QVector<YardEdge> retainedEdges;
    retainedEdges.reserve(fresh.edges.size());
    for (const YardEdge& edge : fresh.edges) {
        if (removedEdgeIds.contains(edge.id)) {
            continue;
        }
        retainedEdges.append(edge);
        referencedNodes.insert(edge.n0, true);
        referencedNodes.insert(edge.n1, true);
    }
    updated.edges.swap(retainedEdges);

    QVector<YardNode> retainedNodes;
    retainedNodes.reserve(fresh.nodes.size());
    for (const YardNode& node : fresh.nodes) {
        if (referencedNodes.contains(node.id)) {
            retainedNodes.append(node);
        }
    }
    updated.nodes.swap(retainedNodes);

    QVector<YardExit> retainedExits;
    retainedExits.reserve(fresh.exits.size());
    for (const YardExit& freshExit : fresh.exits) {
        if (!referencedNodes.contains(freshExit.nodeId)) {
            continue;
        }
        YardExit exit = freshExit;
        const YardExit* previousOriginal =
            findMatchingLayoutExit(prevOrig.exits, freshExit);
        const YardExit* previousEdited =
            findMatchingLayoutExit(prevEdited.exits,
                                   previousOriginal != nullptr ? *previousOriginal : freshExit);
        if (previousEdited != nullptr) {
            exit.enabled = previousEdited->enabled;
            exit.directionOverride = previousEdited->directionOverride;
            if (previousOriginal != nullptr
                && previousEdited->toStationName != previousOriginal->toStationName) {
                exit.toStationName = previousEdited->toStationName;
            }
        }
        retainedExits.append(exit);
    }
    updated.exits.swap(retainedExits);

    recomputeStationLayoutCounts(updated);
    return updated;
}

}  // namespace

StationLayout buildMergedStationLayout(const QVector<StationLayout>& sources,
                                       const QString& mergedName) {
    StationLayout merged;
    merged.name = mergedName;

    // Sorted IDs give stable identity, source/name alignment and duplicate resolution.
    QMap<QString, const StationLayout*> sortedSources;
    for (const StationLayout& source : sources) {
        if (!source.stationId.isEmpty() && !sortedSources.contains(source.stationId)) {
            sortedSources.insert(source.stationId, &source);
        }
    }
    if (sortedSources.isEmpty()) {
        return merged;
    }

    for (auto it = sortedSources.constBegin(); it != sortedSources.constEnd(); ++it) {
        merged.mergedSourceIds.append(it.key());
        merged.mergedSourceNames.append(it.value()->name);
    }
    merged.stationId = QStringLiteral("merged_")
                       + merged.mergedSourceIds.join(QStringLiteral("_"));

    QMap<qint64, qsizetype> nodeIndices;
    QMap<qint64, qsizetype> edgeIndices;
    QMap<qint64, QMap<qint64, QMap<QString, bool>>> seenExits;

    for (auto it = sortedSources.constBegin(); it != sortedSources.constEnd(); ++it) {
        const StationLayout& src = *it.value();
        merged.x += src.x;
        merged.y += src.y;
        merged.z += src.z;

        for (const YardNode& node : src.nodes) {
            const auto existing = nodeIndices.constFind(node.id);
            if (existing == nodeIndices.constEnd()) {
                nodeIndices.insert(node.id, merged.nodes.size());
                merged.nodes.append(node);
            } else {
                YardNode& retained = merged.nodes[existing.value()];
                if (node.degree > retained.degree) {
                    retained.degree = node.degree;
                }
                retained.doubleSlip = retained.doubleSlip || node.doubleSlip;
            }
        }

        for (const YardEdge& sourceEdge : src.edges) {
            YardEdge edge = sourceEdge;
            if (edge.isStation && edge.platformIdx > 0) {
                const auto addClaim = [&](const YardPlatformClaim& sourceClaim) {
                    const QString owner = sourceClaim.ownerStationId.isEmpty()?src.stationId:sourceClaim.ownerStationId;
                    for (const auto& old : merged.platformClaims)
                        if (old.edgeId==sourceClaim.edgeId && old.platformIdx==sourceClaim.platformIdx && old.ownerStationId==owner) return;
                    merged.platformClaims.append({sourceClaim.edgeId,sourceClaim.platformIdx,owner});
                };
                if (src.platformClaims.isEmpty()) addClaim({edge.id,edge.platformIdx,edge.ownerStationId});
                else for (const auto& claim : src.platformClaims) if (claim.edgeId==edge.id) addClaim(claim);
                if (edge.ownerStationId.isEmpty()) edge.ownerStationId = src.stationId;
            }

            const auto existing = edgeIndices.constFind(edge.id);
            if (existing == edgeIndices.constEnd()) {
                edgeIndices.insert(edge.id, merged.edges.size());
                merged.edges.append(edge);
                continue;
            }

            YardEdge& retained = merged.edges[existing.value()];
            if (retained.platformIdx == 0 && edge.platformIdx > 0) {
                retained.platformIdx = edge.platformIdx;
                retained.ownerStationId = edge.ownerStationId;
            } else if (retained.platformIdx == edge.platformIdx
                       && retained.platformIdx > 0
                       && retained.ownerStationId.isEmpty()
                       && !edge.ownerStationId.isEmpty()) {
                retained.ownerStationId = edge.ownerStationId;
            }
            retained.isStation = retained.isStation || edge.isStation;
        }

        for (const YardExit& exit : src.exits) {
            if (sortedSources.contains(QString::number(exit.toStationId))
                || (!exit.toStationName.isEmpty()
                    && merged.mergedSourceNames.contains(exit.toStationName))) {
                continue;
            }
            auto& destinations = seenExits[exit.nodeId][exit.toStationId];
            if (destinations.contains(exit.toStationName)) {
                continue;
            }
            destinations.insert(exit.toStationName, true);
            merged.exits.append(exit);
        }
    }

    const double sourceCount = static_cast<double>(sortedSources.size());
    merged.x /= sourceCount;
    merged.y /= sourceCount;
    merged.z /= sourceCount;
    recomputeStationLayoutCounts(merged);
    return merged;
}

bool splitMergedStationLayout(StationLayoutLibrary& lib, const QString& mergedStationId) {
    const auto mergedIt = lib.stations.constFind(mergedStationId);
    if (mergedIt == lib.stations.constEnd() || !mergedIt.value().isMerged()) {
        return false;
    }

    const StationLayout merged = mergedIt.value();
    // Validate every backup before changing the library.
    for (const QString& sourceId : merged.mergedSourceIds) {
        const auto original = lib.originalStations.constFind(sourceId);
        if (sourceId.isEmpty()
            || sourceId == mergedStationId
            || original == lib.originalStations.constEnd()
            || original.value().stationId != sourceId) {
            return false;
        }
    }

    lib.stations.remove(mergedStationId);
    lib.originalStations.remove(mergedStationId);
    for (const QString& sourceId : merged.mergedSourceIds) {
        lib.stations.insert(sourceId, lib.originalStations.value(sourceId));
    }
    return true;
}

int mergeStationLayouts(StationLayoutLibrary& target,
                        const StationLayoutLibrary& incoming,
                        bool appendOnly) {
    if (!appendOnly) {
        target = incoming;
        return static_cast<int>(target.stations.size());
    }
    if (target.stations.isEmpty()) {
        target.throatRadiusM = incoming.throatRadiusM;
    }

    QMap<QString, QString> absorbedMap;
    QStringList mergedIds;
    for (auto it = target.stations.constBegin(); it != target.stations.constEnd(); ++it) {
        const StationLayout& station = it.value();
        if (!station.isMerged()) {
            continue;
        }
        mergedIds.append(it.key());
        for (const QString& sourceId : station.mergedSourceIds) {
            absorbedMap.insert(sourceId, it.key());
        }
    }

    int changed = 0;

    // Refresh standalone stations against their last uncropped originals.
    for (auto it = incoming.stations.constBegin(); it != incoming.stations.constEnd(); ++it) {
        const QString& sid = it.key();
        const StationLayout& incomingSt = it.value();
        if (absorbedMap.contains(sid)) {
            continue;
        }

        const auto existing = target.stations.constFind(sid);
        if (existing == target.stations.constEnd()) {
            target.stations.insert(sid, incomingSt);
            ++changed;
            continue;
        }
        if (existing.value().isMerged()) {
            continue;
        }

        const StationLayout prevEdited = existing.value();
        const StationLayout prevOrig = target.originalStations.value(sid, prevEdited);
        if (!stationLayoutRawDiffers(prevOrig, incomingSt)) {
            continue;
        }

        target.originalStations.insert(sid, incomingSt);
        target.stations.insert(
            sid, applyCropsAndExitOverrides(incomingSt, prevOrig, prevEdited));
        ++changed;
    }

    // Rebuild each affected hub once, keeping raw and edited snapshots separate.
    for (const QString& mergedId : mergedIds) {
        const StationLayout oldMerged = target.stations.value(mergedId);
        const StationLayout prevOrig =
            target.originalStations.value(mergedId, oldMerged);
        QVector<StationLayout> updatedSources;
        updatedSources.reserve(oldMerged.mergedSourceIds.size());
        bool anyIncoming = false;
        bool anyChanged = false;
        bool complete = true;

        for (const QString& sourceId : oldMerged.mergedSourceIds) {
            const auto fresh = incoming.stations.constFind(sourceId);
            const auto original = target.originalStations.constFind(sourceId);
            if (fresh != incoming.stations.constEnd()) {
                anyIncoming = true;
                if (original == target.originalStations.constEnd()
                    || stationLayoutRawDiffers(original.value(), fresh.value())) {
                    anyChanged = true;
                }
                updatedSources.append(fresh.value());
            } else if (original != target.originalStations.constEnd()) {
                updatedSources.append(original.value());
            } else {
                // A partial rebuild would lose a constituent and change the hub ID.
                complete = false;
            }
        }

        if (!anyIncoming) {
            target.stations.remove(mergedId);
            target.originalStations.remove(mergedId);
            for (const QString& sourceId : oldMerged.mergedSourceIds) {
                if (absorbedMap.value(sourceId) == mergedId) {
                    target.originalStations.remove(sourceId);
                }
            }
            continue;
        }
        if (!complete || !anyChanged) {
            continue;
        }

        const StationLayout freshMerged =
            buildMergedStationLayout(updatedSources, oldMerged.name);
        if (freshMerged.stationId != mergedId) {
            // Preserve the existing hub if source identities are inconsistent.
            continue;
        }

        const StationLayout updated =
            applyCropsAndExitOverrides(freshMerged, prevOrig, oldMerged);
        for (const StationLayout& source : updatedSources) {
            if (incoming.stations.contains(source.stationId)) {
                target.originalStations.insert(source.stationId, source);
            }
        }
        target.originalStations.insert(mergedId, freshMerged);
        target.stations.insert(mergedId, updated);
        ++changed;
    }

    // Removed stations do not contribute to the addition/refresh count.
    for (auto it = target.stations.begin(); it != target.stations.end(); ) {
        if (!it.value().isMerged() && !incoming.stations.contains(it.key())) {
            if (!absorbedMap.contains(it.key())) {
                target.originalStations.remove(it.key());
            }
            it = target.stations.erase(it);
        } else {
            ++it;
        }
    }

    return changed;
}

bool loadStationLayoutsFromSave(const QString& savLuaPath,
                                StationLayoutLibrary* outLib,
                                QString* errorMessage) {
    if (!outLib) return false;
    QFile f(savLuaPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorMessage) *errorMessage = i18n::tr("无法打开存档文件：%1", "Unable to open save file: %1").arg(savLuaPath);
        return false;
    }
    const QByteArray rawBytes = f.readAll();
    const std::string text(rawBytes.constData(), static_cast<size_t>(rawBytes.size()));

    // 1. 优先读取四合一 Mod ["rail_profiler.lua"] 内的 stationStructures
    std::string block;
    {
        const size_t profKey = text.find("[\"rail_profiler.lua\"]");
        if (profKey != std::string::npos) {
            const size_t profOpen = text.find('{', profKey);
            const size_t profClose = (profOpen != std::string::npos) ? findMatchingBrace(text, profOpen) : std::string::npos;
            if (profOpen != std::string::npos && profClose != std::string::npos) {
                const std::string profBlock = text.substr(profOpen, profClose - profOpen + 1);
                std::string structBlock;
                if (findSubTable(profBlock, "stationStructures", structBlock)) {
                    std::string testSt;
                    if (findSubTable(structBlock, "stations", testSt) && testSt.find("[\"") != std::string::npos) {
                        block = std::move(structBlock);
                    }
                }
            }
        }
    }

    // 2. 若旧存档尚未迁入四合一 Mod，兼容读取旧版 station_analyzer.lua 块
    if (block.empty()) {
        size_t anchor = text.find("[\"res/config/game_script/station_analyzer.lua\"]");
        if (anchor == std::string::npos) {
            anchor = text.find("[\"station_analyzer.lua\"]");
        }
        if (anchor == std::string::npos) {
            anchor = text.find("station_analyzer.lua");
        }
        if (anchor != std::string::npos) {
            const size_t openPos = text.find('{', anchor);
            const size_t closePos = (openPos != std::string::npos) ? findMatchingBrace(text, openPos) : std::string::npos;
            if (openPos != std::string::npos && closePos != std::string::npos) {
                block = text.substr(openPos, closePos - openPos + 1);
            }
        }
    }

    if (block.empty()) {
        if (errorMessage) {
            *errorMessage = i18n::tr(
                "当前 .sav.lua 中暂无站场结构缓存。\n"
                "如需采集或更新站场结构，请先在游戏内点击「时刻表助手 → 扫描全部铁路站场」并保存游戏。",
                "No station yard cache was found in .sav.lua.\n"
                "To scan or update station yards, click \"Timetable Assistant -> Scan All Railway Station Layouts\" in-game and save.");
        }
        return false;
    }

    StationLayoutLibrary lib;
    double rad = 600.0;
    if (extractLuaNumberField(block, "throatRadiusM", rad)) {
        lib.throatRadiusM = rad;
    }

    std::string stationsBlock;
    if (!findSubTable(block, "stations", stationsBlock)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("存档中已找到配套 Mod，但站场扫描数据为空。\n请先在游戏内点击「扫描全部铁路站场」再保存游戏。");
        }
        return false;
    }

    // Iterate top-level ["id"] = { ... } entries inside stationsBlock
    size_t pos = 1;
    while (pos < stationsBlock.size()) {
        const size_t kStart = stationsBlock.find("[\"", pos);
        if (kStart == std::string::npos) break;
        const size_t kEnd = stationsBlock.find("\"]", kStart + 2);
        if (kEnd == std::string::npos) break;
        const std::string keyStr = stationsBlock.substr(kStart + 2, kEnd - (kStart + 2));
        const size_t braceOpen = stationsBlock.find('{', kEnd);
        if (braceOpen == std::string::npos) break;
        const size_t braceClose = findMatchingBrace(stationsBlock, braceOpen);
        if (braceClose == std::string::npos) break;

        const std::string entry = stationsBlock.substr(braceOpen, braceClose - braceOpen + 1);
        pos = braceClose + 1;

        StationLayout st;
        st.stationId = QString::fromStdString(keyStr);
        std::string nameStr;
        if (extractLuaStringField(entry, "name", nameStr)) {
            st.name = QString::fromUtf8(nameStr.c_str(), static_cast<int>(nameStr.size()));
        } else {
            st.name = st.stationId;
        }
        extractLuaNumberField(entry, "x", st.x);
        extractLuaNumberField(entry, "y", st.y);
        extractLuaNumberField(entry, "z", st.z);
        double pfCount = 0.0;
        if (extractLuaNumberField(entry, "platformCount", pfCount)) {
            st.platformCount = static_cast<int>(std::round(pfCount));
        }
        double swCount = 0.0;
        if (extractLuaNumberField(entry, "switchCount", swCount)) {
            st.switchCount = static_cast<int>(std::round(swCount));
        }

        std::string nodesCsv, edgesCsv, exitsCsv;
        if (extractLuaStringField(entry, "nodesCsv", nodesCsv)) {
            parseNodesCsv(nodesCsv, &st.nodes);
        }
        if (extractLuaStringField(entry, "edgesCsv", edgesCsv)) {
            parseEdgesCsv(edgesCsv, &st.edges);
        }
        if (extractLuaStringField(entry, "exitsCsv", exitsCsv)) {
            parseExitsCsv(exitsCsv, &st.exits);
        }

        if (!st.nodes.isEmpty() && !st.edges.isEmpty()) {
            lib.stations.insert(st.stationId, st);
        }
    }

    if (lib.stations.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("当前存档中的站场缓存为空；如需更新请在游戏内打开「时刻表助手」，点击「扫描全部铁路站场」并保存游戏。");
        }
        return false;
    }

    *outLib = std::move(lib);
    return true;
}

StationLayoutLibrary loadStationLayoutsFromProject(const QString& projectFilePath) {
    StationLayoutLibrary lib;
    QFile f(projectFilePath);
    if (!f.open(QIODevice::ReadOnly)) return lib;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return lib;
    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("stationLayouts"))) {
        lib = StationLayoutLibrary::fromJson(root[QStringLiteral("stationLayouts")].toObject());
    }
    return lib;
}

bool saveStationLayoutsToProject(const QString& projectFilePath,
                                 const StationLayoutLibrary& lib,
                                 QString* errorMessage) {
    QJsonObject root;
    {
        QFile rf(projectFilePath);
        if (rf.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(rf.readAll());
            if (doc.isObject()) root = doc.object();
        }
    }
    root[QStringLiteral("stationLayouts")] = lib.toJson();

    QFile wf(projectFilePath);
    if (!wf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage) *errorMessage = i18n::tr("无法写入项目文件：%1", "Unable to write project file: %1").arg(projectFilePath);
        return false;
    }
    wf.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return true;
}

}  // namespace tpft
