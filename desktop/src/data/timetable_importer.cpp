#include "data/timetable_importer.h"
#include "core/i18n.h"

#include "xlsxcell.h"
#include "xlsxdocument.h"
#include "xlsxformat.h"
#include "xlsxworksheet.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QTime>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <numeric>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace tpft {

namespace {

// ================= 通用 Lua 解析辅助 =================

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
            if (nxt == 'n') {
                out.push_back('\n');
                ++i;
            } else if (nxt == 'r') {
                out.push_back('\r');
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

std::string escapeLuaString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

// 在一个 Lua table 文本（以 '{' 开头，以 '}' 结尾）的顶层（depth == 1）查找 fieldName = { ... }
bool findDirectSubTable(const std::string& tableBlock, const std::string& fieldName, std::string& outBlock) {
    if (tableBlock.empty() || tableBlock.front() != '{') return false;
    bool inStr = false;
    bool esc = false;
    int depth = 0;

    for (size_t i = 0; i < tableBlock.size(); ++i) {
        const char ch = tableBlock[i];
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
        if (depth == 1 && i + fieldName.size() <= tableBlock.size() &&
            tableBlock.compare(i, fieldName.size(), fieldName) == 0) {
            const char prev = (i > 0) ? tableBlock[i - 1] : '\n';
            const bool prevOk = !(std::isalnum(static_cast<unsigned char>(prev)) || prev == '_');
            size_t p = i + fieldName.size();
            const bool nextOk = (p >= tableBlock.size()) ||
                                !(std::isalnum(static_cast<unsigned char>(tableBlock[p])) || tableBlock[p] == '_');
            if (!prevOk || !nextOk) continue;

            while (p < tableBlock.size() && std::isspace(static_cast<unsigned char>(tableBlock[p]))) ++p;
            if (p < tableBlock.size() && tableBlock[p] == '=') {
                ++p;
                while (p < tableBlock.size() && std::isspace(static_cast<unsigned char>(tableBlock[p]))) ++p;
                if (p < tableBlock.size() && tableBlock[p] == '{') {
                    const size_t closePos = findMatchingBrace(tableBlock, p);
                    if (closePos != std::string::npos) {
                        outBlock = tableBlock.substr(p, closePos - p + 1);
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

// 解析 { [123] = "名称", ["456"] = "名称2", }
void parseIntToStringMapTable(const std::string& tableBlock, QVector<IdNameEntry>& out) {
    out.clear();
    if (tableBlock.size() < 2) return;
    size_t i = 1;
    const size_t n = tableBlock.size() - 1;

    while (i < n) {
        if (tableBlock[i] != '[') {
            ++i;
            continue;
        }
        size_t p = i + 1;
        while (p < n && std::isspace(static_cast<unsigned char>(tableBlock[p]))) ++p;
        bool quoted = false;
        if (p < n && tableBlock[p] == '"') {
            quoted = true;
            ++p;
        }
        const size_t dStart = p;
        while (p < n && std::isdigit(static_cast<unsigned char>(tableBlock[p]))) ++p;
        if (p == dStart) {
            ++i;
            continue;
        }
        const std::string idStr = tableBlock.substr(dStart, p - dStart);
        if (quoted) {
            if (p >= n || tableBlock[p] != '"') {
                ++i;
                continue;
            }
            ++p;
        }
        while (p < n && std::isspace(static_cast<unsigned char>(tableBlock[p]))) ++p;
        if (p >= n || tableBlock[p] != ']') {
            ++i;
            continue;
        }
        ++p;
        while (p < n && std::isspace(static_cast<unsigned char>(tableBlock[p]))) ++p;
        if (p >= n || tableBlock[p] != '=') {
            ++i;
            continue;
        }
        ++p;
        while (p < n && std::isspace(static_cast<unsigned char>(tableBlock[p]))) ++p;
        if (p >= n || tableBlock[p] != '"') {
            ++i;
            continue;
        }
        ++p;
        std::string rawVal;
        bool esc = false;
        while (p < n) {
            const char ch = tableBlock[p++];
            if (esc) {
                rawVal.push_back('\\');
                rawVal.push_back(ch);
                esc = false;
            } else if (ch == '\\') {
                esc = true;
            } else if (ch == '"') {
                break;
            } else {
                rawVal.push_back(ch);
            }
        }
        IdNameEntry entry;
        entry.id = std::atoi(idStr.c_str());
        entry.name = QString::fromUtf8(unescapeLuaString(rawVal).c_str());
        out.push_back(std::move(entry));
        i = p;
    }
}

// 解析 rail_profiler.lua 的 lineDetails 块：["123"] = { id = 123, name = "...", stops = { 1, 2 }, terminals = { 1, 2 } }
void parseLineDetailsTable(const std::string& tableBlock,
                           QHash<int, QVector<int>>& outStops,
                           QHash<int, QVector<int>>& outTerminals,
                           bool& outHasTerminals) {
    outStops.clear();
    outTerminals.clear();
    outHasTerminals = false;
    if (tableBlock.size() < 2) return;
    bool inStr = false;
    bool esc = false;
    int depth = 0;

    auto parseIntArrayBlock = [](const std::string& arrBlock) -> QVector<int> {
        QVector<int> vals;
        const char* sp = arrBlock.c_str();
        while (*sp != '\0') {
            if (std::isdigit(static_cast<unsigned char>(*sp))) {
                char* endp = nullptr;
                const long v = std::strtol(sp, &endp, 10);
                vals.push_back(static_cast<int>(v));
                sp = endp;
            } else {
                ++sp;
            }
        }
        return vals;
    };

    for (size_t i = 0; i < tableBlock.size(); ++i) {
        const char ch = tableBlock[i];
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
            size_t p = i + 1;
            if (p < tableBlock.size() && tableBlock[p] == '"') ++p;
            const size_t dStart = p;
            while (p < tableBlock.size() && std::isdigit(static_cast<unsigned char>(tableBlock[p]))) ++p;
            if (p == dStart) continue;
            const int lineId = std::atoi(tableBlock.substr(dStart, p - dStart).c_str());
            const size_t braceOpen = tableBlock.find('{', p);
            if (braceOpen == std::string::npos) break;
            const size_t braceClose = findMatchingBrace(tableBlock, braceOpen);
            if (braceClose == std::string::npos) break;

            const std::string entryBlock = tableBlock.substr(braceOpen, braceClose - braceOpen + 1);
            std::string stopsBlock;
            if (findDirectSubTable(entryBlock, "stops", stopsBlock)) {
                outStops.insert(lineId, parseIntArrayBlock(stopsBlock));
            }
            std::string termsBlock;
            if (findDirectSubTable(entryBlock, "terminals", termsBlock)) {
                outTerminals.insert(lineId, parseIntArrayBlock(termsBlock));
                outHasTerminals = true;
            }
            i = braceClose;
        }
    }
}

bool extractModBlock(const std::string& content, const std::string& modKey, std::string& outBlock) {
    const std::string needle = "[\"" + modKey + "\"]";
    const size_t pos = content.find(needle);
    if (pos == std::string::npos) return false;
    const size_t openPos = content.find('{', pos);
    if (openPos == std::string::npos) return false;
    const size_t closePos = findMatchingBrace(content, openPos);
    if (closePos == std::string::npos) return false;
    outBlock = content.substr(openPos, closePos - openPos + 1);
    return true;
}

// ================= CSV 与时间解析辅助 =================

struct CsvRow {
    int rowNumber = 0;
    QString col2Station;
    QString col3Arr;
    QString col4Dep;
    QString col5Platform;
};

struct TimeHMS {
    int hours = -1;
    int minutes = -1;
    int seconds = -1;

    bool isValid() const {
        return hours >= 0 && minutes >= 0 && minutes < 60 && seconds >= 0 && seconds < 60;
    }
    int totalMinutes() const { return hours * 60 + minutes; }
    bool operator==(const TimeHMS& o) const {
        return hours == o.hours && minutes == o.minutes && seconds == o.seconds;
    }
};

TimeHMS parseTimeString(const QString& raw) {
    QString s = raw.trimmed();
    if (s.isEmpty()) return {};
    s.replace(QStringLiteral("："), QStringLiteral(":"));
    const QStringList parts = s.split(QLatin1Char(':'));
    if (parts.size() != 2 && parts.size() != 3) return {};

    bool ok1 = false, ok2 = false, ok3 = true;
    const int a = parts[0].trimmed().toInt(&ok1);
    const int b = parts[1].trimmed().toInt(&ok2);
    const int c = (parts.size() == 3) ? parts[2].trimmed().toInt(&ok3) : 0;
    if (!ok1 || !ok2 || !ok3) return {};
    if (a < 0 || b < 0 || b >= 60 || c < 0 || c >= 60) return {};
    return TimeHMS{a, b, c};
}

TimeHMS parseXlsxTimeCell(const std::shared_ptr<QXlsx::Cell>& cell) {
    if (!cell) return {};
    QVariant v = cell->dateTime();
    if (v.isNull() || !v.isValid()) {
        v = cell->value();
    }
    if (v.isNull() || !v.isValid()) return {};

    if (v.typeId() == QMetaType::QDateTime) {
        const QTime t = v.toDateTime().time();
        if (!t.isValid()) return {};
        return TimeHMS{t.hour(), t.minute(), t.second()};
    }
    if (v.typeId() == QMetaType::QTime) {
        const QTime t = v.toTime();
        if (!t.isValid()) return {};
        return TimeHMS{t.hour(), t.minute(), t.second()};
    }
    if (v.typeId() == QMetaType::QString) {
        const QString txt = v.toString().trimmed();
        if (txt.isEmpty()) return {};
        const TimeHMS parsed = parseTimeString(txt);
        if (parsed.isValid()) return parsed;
        bool numOk = false;
        const double d = txt.toDouble(&numOk);
        if (numOk && d >= 0.0) {
            const long long totalSec = std::llround(d * 86400.0);
            if (totalSec < 0) return {};
            const int h = static_cast<int>(totalSec / 3600);
            const int m = static_cast<int>((totalSec % 3600) / 60);
            const int s = static_cast<int>(totalSec % 60);
            return TimeHMS{h, m, s};
        }
        return {};
    }
    if (v.canConvert<double>()) {
        bool ok = false;
        const double d = v.toDouble(&ok);
        if (!ok || d < 0.0) return {};
        const long long totalSec = std::llround(d * 86400.0);
        if (totalSec < 0) return {};
        const int h = static_cast<int>(totalSec / 3600);
        const int m = static_cast<int>((totalSec % 3600) / 60);
        const int s = static_cast<int>(totalSec % 60);
        return TimeHMS{h, m, s};
    }
    return {};
}

QVector<CsvRow> readCsvTimetable(const QString& filePath, bool* outOpened = nullptr) {
    QVector<CsvRow> rows;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (outOpened) *outOpened = false;
        return rows;
    }
    if (outOpened) *outOpened = true;

    QByteArray raw = file.readAll();
    file.close();
    if (raw.startsWith("\xEF\xBB\xBF")) {
        raw.remove(0, 3);
    }

    const QString text = QString::fromUtf8(raw);
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int idx = 0; idx < lines.size(); ++idx) {
        QString line = lines[idx];
        if (line.endsWith(QLatin1Char('\r'))) line.chop(1);
        if (line.trimmed().isEmpty()) continue;

        const QStringList cols = line.split(QLatin1Char(','));
        if (cols.size() < 4) continue;

        CsvRow r;
        r.rowNumber = idx + 1;
        r.col2Station = cols[1].trimmed();
        r.col3Arr = cols[2].trimmed();
        r.col4Dep = cols[3].trimmed();
        r.col5Platform = (cols.size() >= 5) ? cols[4].trimmed() : QString();
        if (r.col2Station.isEmpty() && r.col3Arr.isEmpty() && r.col4Dep.isEmpty()) continue;
        rows.push_back(std::move(r));
    }
    return rows;
}

bool slotsWithinFiveSec(const ArrDepSlot& a, const ArrDepSlot& b) {
    const int arrDiff = std::abs((a.arrMin * 60 + a.arrSec) - (b.arrMin * 60 + b.arrSec));
    const int depDiff = std::abs((a.depMin * 60 + a.depSec) - (b.depMin * 60 + b.depSec));
    return arrDiff <= 5 && depDiff <= 5;
}

QString formatCycleHMS(int totalMin, int sec) {
    return QStringLiteral("%1:%2:%3")
        .arg(totalMin / 60)
        .arg(totalMin % 60, 2, 10, QLatin1Char('0'))
        .arg(sec, 2, 10, QLatin1Char('0'));
}

// ================= TPF2 timetable_gui.lua 编辑辅助（与原 tpf2_autofill 完全兼容） =================

bool findNextTimetableEntry(const std::string& text, size_t start, size_t end,
                            int& lid, size_t& entryStart, size_t& bodyStart, size_t& bodyEnd,
                            bool& quotedKey) {
    size_t i = start;
    while (i < end) {
        if (text[i] != '[') {
            ++i;
            continue;
        }
        size_t p = i + 1;
        bool quoted = false;
        if (p < end && text[p] == '"') {
            quoted = true;
            ++p;
        }
        const size_t dStart = p;
        while (p < end && std::isdigit(static_cast<unsigned char>(text[p]))) ++p;
        if (p == dStart) {
            ++i;
            continue;
        }
        const std::string idStr = text.substr(dStart, p - dStart);
        if (quoted) {
            if (p < end && text[p] == '"') ++p;
            else {
                ++i;
                continue;
            }
        }
        if (p >= end || text[p] != ']') {
            ++i;
            continue;
        }
        size_t e = p + 1;
        while (e < end && std::isspace(static_cast<unsigned char>(text[e]))) ++e;
        if (e >= end || text[e] != '=') {
            ++i;
            continue;
        }
        ++e;
        while (e < end && std::isspace(static_cast<unsigned char>(text[e]))) ++e;
        if (e >= end || text[e] != '{') {
            ++i;
            continue;
        }
        const size_t closeBrace = findMatchingBrace(text, e);
        if (closeBrace == std::string::npos || closeBrace >= end) {
            ++i;
            continue;
        }
        lid = std::atoi(idStr.c_str());
        entryStart = i;
        bodyStart = e + 1;
        bodyEnd = closeBrace;
        quotedKey = quoted;
        return true;
    }
    return false;
}

size_t findEntryEndBrace(const std::string& text, size_t bodyStart) {
    if (bodyStart == 0 || bodyStart > text.size()) return std::string::npos;
    return findMatchingBrace(text, bodyStart - 1);
}

bool removeManagedLuaField(std::string& text, size_t start, size_t end, const std::string& name) {
    size_t i = start;
    while (i < end) {
        const size_t f = text.find(name, i);
        if (f == std::string::npos || f >= end) return false;

        const char prev = (f == 0) ? '\n' : text[f - 1];
        if (prev != '\n' && prev != '{' && prev != ',' && prev != ' ' && prev != '\t') {
            i = f + name.size();
            continue;
        }

        size_t e = f + name.size();
        while (e < end && (text[e] == ' ' || text[e] == '\t')) ++e;
        if (e >= end || text[e] != '=') {
            i = f + name.size();
            continue;
        }
        ++e;
        while (e < end && (text[e] == ' ' || text[e] == '\t')) ++e;
        if (e >= end) return false;

        size_t fieldEnd = e;
        if (text[e] == '{') {
            const size_t closePos = findMatchingBrace(text, e);
            if (closePos == std::string::npos || closePos >= end) return false;
            fieldEnd = closePos + 1;
        } else {
            size_t b = e;
            while (b < end && text[b] != ',' && text[b] != '\n') ++b;
            fieldEnd = (b < end && text[b] == ',') ? b + 1 : b;
        }
        if (fieldEnd < end && text[fieldEnd] == ',') ++fieldEnd;
        while (fieldEnd < end && (text[fieldEnd] == ' ' || text[fieldEnd] == '\t')) ++fieldEnd;
        if (fieldEnd < end && text[fieldEnd] == '\r') ++fieldEnd;
        if (fieldEnd < end && text[fieldEnd] == '\n') ++fieldEnd;

        size_t lineStart = f;
        while (lineStart > start && text[lineStart - 1] != '\n') --lineStart;
        if (lineStart == start) lineStart = f;

        text.erase(lineStart, fieldEnd - lineStart);
        return true;
    }
    return false;
}

std::string generateTpf2LineInnerLua(const PlannedLineImport& line) {
    std::ostringstream oss;
    oss << "\t\t\t\tfrequency = 1,\n";
    oss << "\t\t\t\thasTimetable = true,\n";
    oss << "\t\t\t\tstations = {\n";
    for (const auto& stop : line.stops) {
        oss << "\t\t\t\t\t\t{\n";
        oss << "\t\t\t\t\t\t\tconditions = {\n";
        oss << "\t\t\t\t\t\t\t\tArrDep = {\n";
        for (const auto& slot : stop.timeSlots) {
            oss << "\t\t\t\t\t\t\t\t\t{"
                << slot.arrMin << ", " << slot.arrSec << ", "
                << slot.depMin << ", " << slot.depSec << ", },\n";
        }
        oss << "\t\t\t\t\t\t\t\t},\n";
        oss << "\t\t\t\t\t\t\t\ttype = \"ArrDep\",\n";
        oss << "\t\t\t\t\t\t\t},\n";
        oss << "\t\t\t\t\t\t\tstationID = " << stop.stationId << ",\n";
        oss << "\t\t\t\t\t\t},\n";
    }
    oss << "\t\t\t\t},\n";
    return oss.str();
}

std::string generateTpf2FullLineBlockLua(const PlannedLineImport& line, bool quotedKeys) {
    std::ostringstream oss;
    if (quotedKeys) {
        oss << "\t\t\t[\"" << line.lineId << "\"] = {\n";
    } else {
        oss << "\t\t\t[" << line.lineId << "] = {\n";
    }
    oss << generateTpf2LineInnerLua(line);
    oss << "\t\t\t},\n";
    return oss.str();
}

QStringList collectSteamUserdataRoots() {
    QStringList roots;
    auto addIfDir = [&](const QString& rawPath) {
        if (rawPath.trimmed().isEmpty()) return;
        const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(rawPath));
        const QFileInfo fi(clean);
        if (!fi.exists() || !fi.isDir()) return;
        const QString canon = fi.canonicalFilePath().isEmpty() ? clean : fi.canonicalFilePath();
        for (const QString& existing : roots) {
            const QFileInfo efi(existing);
            const QString ecanon = efi.canonicalFilePath().isEmpty() ? existing : efi.canonicalFilePath();
            if (ecanon.compare(canon, Qt::CaseInsensitive) == 0) return;
        }
        roots.push_back(clean);
    };

#ifdef Q_OS_WIN
    {
        QSettings cu(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QSettings::NativeFormat);
        const QString sp = cu.value(QStringLiteral("SteamPath")).toString();
        if (!sp.isEmpty()) addIfDir(QDir(sp).filePath(QStringLiteral("userdata")));

        QSettings lm32(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Valve\\Steam"), QSettings::NativeFormat);
        QString ip = lm32.value(QStringLiteral("InstallPath")).toString();
        if (ip.isEmpty()) {
            QSettings lm64(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Valve\\Steam"), QSettings::NativeFormat);
            ip = lm64.value(QStringLiteral("InstallPath")).toString();
        }
        if (!ip.isEmpty()) addIfDir(QDir(ip).filePath(QStringLiteral("userdata")));
    }
    for (const QFileInfo& drv : QDir::drives()) {
        addIfDir(QDir(drv.absoluteFilePath()).filePath(QStringLiteral("Program Files (x86)/Steam/userdata")));
        addIfDir(QDir(drv.absoluteFilePath()).filePath(QStringLiteral("Steam/userdata")));
    }
#elif defined(Q_OS_MACOS)
    addIfDir(QDir::home().filePath(QStringLiteral("Library/Application Support/Steam/userdata")));
#else
    addIfDir(QDir::home().filePath(QStringLiteral(".local/share/Steam/userdata")));
#endif
    return roots;
}

}  // namespace

// ================= TimetableImportConfig =================

QJsonObject TimetableImportConfig::toJson() const {
    QJsonObject o;
    o.insert(QStringLiteral("workDir"), QDir::fromNativeSeparators(workDir));
    o.insert(QStringLiteral("tpf2SavePath"), QDir::fromNativeSeparators(tpf2SavePath));
    o.insert(QStringLiteral("tpf2CompatVersion"), tpf2CompatVersion);
    o.insert(QStringLiteral("tpf3BridgeDir"), QDir::fromNativeSeparators(tpf3BridgeDir));
    o.insert(QStringLiteral("tpf3SteamUser"), tpf3SteamUser);
    o.insert(QStringLiteral("tpf3CycleIndex"), tpf3CycleIndex);
    o.insert(QStringLiteral("useXlsx"), useXlsx);
    o.insert(QStringLiteral("clearMode"), clearMode);
    o.insert(QStringLiteral("ignoreLastRow"), ignoreLastRow);
    o.insert(QStringLiteral("stackTimetables"), stackTimetables);
    o.insert(QStringLiteral("skipZeroStop"), skipZeroStop);
    o.insert(QStringLiteral("allowAddLine"), allowAddLine);
    o.insert(QStringLiteral("allowOverwriteLine"), allowOverwriteLine);
    o.insert(QStringLiteral("stationAppendMode"), stationAppendMode);
    o.insert(QStringLiteral("lineAppendMode"), lineAppendMode);
    o.insert(QStringLiteral("truncateLineName"), truncateLineName);
    o.insert(QStringLiteral("truncateChar"), QString(QChar::fromLatin1(truncateChar)));
    o.insert(QStringLiteral("warnClearMode2"), warnClearMode2);
    return o;
}

TimetableImportConfig TimetableImportConfig::fromJson(const QJsonObject& obj, const ProjectConfig& projectCfg) {
    TimetableImportConfig cfg;
    cfg.workDir = QDir::cleanPath(obj.value(QStringLiteral("workDir")).toString(projectCfg.projectDir));
    if (cfg.workDir.isEmpty()) cfg.workDir = projectCfg.projectDir;

    cfg.tpf2SavePath = QDir::cleanPath(obj.value(QStringLiteral("tpf2SavePath")).toString(projectCfg.saveFilePath));
    if (cfg.tpf2SavePath.isEmpty()) cfg.tpf2SavePath = projectCfg.saveFilePath;

    cfg.tpf2CompatVersion = qBound(0, obj.value(QStringLiteral("tpf2CompatVersion")).toInt(0), 1);
    cfg.tpf3BridgeDir = QDir::cleanPath(obj.value(QStringLiteral("tpf3BridgeDir")).toString());
    cfg.tpf3SteamUser = obj.value(QStringLiteral("tpf3SteamUser")).toString();
    cfg.tpf3CycleIndex = qBound(0, obj.value(QStringLiteral("tpf3CycleIndex")).toInt(0), 5);
    cfg.useXlsx = obj.value(QStringLiteral("useXlsx")).toBool(true);
    cfg.clearMode = qBound(1, obj.value(QStringLiteral("clearMode")).toInt(1), 3);
    cfg.ignoreLastRow = obj.value(QStringLiteral("ignoreLastRow")).toBool(false);
    cfg.stackTimetables = obj.value(QStringLiteral("stackTimetables")).toBool(false);
    cfg.skipZeroStop = obj.value(QStringLiteral("skipZeroStop")).toBool(false);
    cfg.allowAddLine = obj.value(QStringLiteral("allowAddLine")).toBool(false);
    cfg.allowOverwriteLine = obj.value(QStringLiteral("allowOverwriteLine")).toBool(false);
    cfg.stationAppendMode = obj.value(QStringLiteral("stationAppendMode")).toBool(false);
    cfg.lineAppendMode = obj.value(QStringLiteral("lineAppendMode")).toBool(false);
    cfg.truncateLineName = obj.value(QStringLiteral("truncateLineName")).toBool(false);
    const QString tc = obj.value(QStringLiteral("truncateChar")).toString(QStringLiteral("/"));
    if (!tc.isEmpty() && tc.at(0).unicode() <= 127) {
        cfg.truncateChar = tc.at(0).toLatin1();
    }
    cfg.warnClearMode2 = obj.value(QStringLiteral("warnClearMode2")).toBool(true);
    return cfg;
}

// ================= TimetableImportPlan =================

bool TimetableImportPlan::hasLineStructureChanges() const {
    for (const auto& ln : lines) {
        if (ln.syncAction != LineSyncAction::KeepExisting) return true;
    }
    return false;
}

bool TimetableImportPlan::hasAnyPlatformAssignments() const {
    for (const auto& ln : lines) {
        if (ln.hasAnyPlatform) return true;
    }
    return false;
}

GameLineSyncRequest TimetableImportPlan::buildLineSyncRequest() const {
    GameLineSyncRequest req;
    for (const auto& ln : lines) {
        if (ln.syncAction == LineSyncAction::CreateNew) {
            PlannedGameLineChange ch;
            ch.action = LineSyncAction::CreateNew;
            ch.lineId = -1;
            ch.lineName = ln.lineName;
            ch.reason = tpft::i18n::tr("游戏中未检测到该线路（允许添加线路）", "Line not found in the game (Allow Adding Lines enabled)");
            ch.newStops = ln.stops;
            req.newLines.push_back(std::move(ch));
        } else if (ln.syncAction == LineSyncAction::OverwriteExisting) {
            PlannedGameLineChange ch;
            ch.action = LineSyncAction::OverwriteExisting;
            ch.lineId = ln.lineId;
            ch.lineName = ln.gameLineName.isEmpty() ? ln.lineName : ln.gameLineName;
            ch.reason = ln.mismatchReason;
            ch.oldStopIds = ln.oldGameStopIds;
            ch.oldStopNames = ln.oldGameStopNames;
            ch.newStops = ln.stops;
            req.overwriteLines.push_back(std::move(ch));
        } else if (ln.hasAnyPlatform && !ln.terminalsVerifiedMatch) {
            PlannedGameLineChange ch;
            ch.action = LineSyncAction::KeepExisting;
            ch.lineId = ln.lineId;
            ch.lineName = ln.gameLineName.isEmpty() ? ln.lineName : ln.gameLineName;
            ch.reason = tpft::i18n::tr("第 5 列指定了站台分配", "Platform assignments specified in Column 5");
            ch.newStops = ln.stops;
            req.platformUpdates.push_back(std::move(ch));
        }
    }
    return req;
}

// ================= 路径与命名工具 =================

QString workPrefixForConfig(GameVersion version, const TimetableImportConfig& cfg) {
    if (version == GameVersion::TransportFever3) {
        return QString::fromLatin1(kTpf3WorkPrefix);
    }
    if (cfg.tpf2SavePath.trimmed().isEmpty()) return {};
    return QFileInfo(cfg.tpf2SavePath).completeBaseName();
}

QString stationLookupPath(GameVersion version, const TimetableImportConfig& cfg) {
    const QString prefix = workPrefixForConfig(version, cfg);
    if (cfg.workDir.isEmpty() || prefix.isEmpty()) return {};
    return QDir(cfg.workDir).filePath(prefix + QStringLiteral("_station.xlsx"));
}

QString lineLookupPath(GameVersion version, const TimetableImportConfig& cfg) {
    const QString prefix = workPrefixForConfig(version, cfg);
    if (cfg.workDir.isEmpty() || prefix.isEmpty()) return {};
    return QDir(cfg.workDir).filePath(prefix + QStringLiteral("_line.xlsx"));
}

QString listFilePath(GameVersion version, const TimetableImportConfig& cfg) {
    const QString prefix = workPrefixForConfig(version, cfg);
    if (cfg.workDir.isEmpty() || prefix.isEmpty()) return {};
    return QDir(cfg.workDir).filePath(prefix + QStringLiteral("_list.xlsx"));
}

QString tpf3BridgeFilePath(const QString& bridgeDir, const QString& baseName) {
    if (bridgeDir.isEmpty()) return {};
    return QDir(bridgeDir).filePath(QString::fromLatin1(kTpf3BridgePrefix) + baseName + QStringLiteral(".lua"));
}

int tpf3CycleSecFromIndex(int index) {
    static constexpr int kPresets[6] = {3600, 7200, 10800, 21600, 43200, 86400};
    return kPresets[qBound(0, index, 5)];
}

QString formatCycleLabelFromSec(int sec) {
    if (sec <= 0) return {};
    if (sec % 3600 == 0) {
        return tpft::i18n::tr("%1 小时", "%1 h").arg(sec / 3600);
    }
    return tpft::i18n::tr("%1 秒", "%1 s").arg(sec);
}

bool isLegacyTpf3BridgeDir(const QString& dirPath) {
    const QString leaf = QFileInfo(QDir::cleanPath(dirPath)).fileName();
    return leaf == QStringLiteral("autofill_bridge") ||
           leaf == QStringLiteral("tpf3_autofill_bridge") ||
           leaf == QStringLiteral("tpf3_timetable_bridge");
}

// ================= 对照表与模板文件 I/O =================

bool readIdNameXlsx(const QString& filePath, QVector<IdNameEntry>* outEntries, QString* errorMessage) {
    if (!outEntries) return false;
    outEntries->clear();
    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) return true;

    QXlsx::Document xls(filePath);
    if (!xls.load()) {
        if (errorMessage) {
            *errorMessage = tpft::i18n::tr("无法读取表格文件：%1", "Unable to read spreadsheet: %1").arg(QDir::toNativeSeparators(filePath));
        }
        return false;
    }

    for (int row = 1;; ++row) {
        const QVariant a = xls.read(row, 1);
        const QVariant b = xls.read(row, 2);
        if (a.isNull() || a.toString().trimmed().isEmpty() ||
            b.isNull() || b.toString().trimmed().isEmpty()) {
            break;
        }
        bool ok = false;
        const int id = b.toInt(&ok);
        if (!ok) {
            if (errorMessage) {
                *errorMessage = tpft::i18n::tr("对照表 %1 第 %2 行第 2 列不是有效整数：%3", "Lookup table %1, row %2, column 2 contains an invalid integer: %3")
                    .arg(QFileInfo(filePath).fileName())
                    .arg(row)
                    .arg(b.toString());
            }
            outEntries->clear();
            return false;
        }
        outEntries->push_back(IdNameEntry{a.toString().trimmed(), id});
    }
    return true;
}

bool writeIdNameXlsx(const QString& filePath, const QVector<IdNameEntry>& entries, QString* errorMessage) {
    QXlsx::Document xls;
    QXlsx::Format fmt;
    fmt.setFontName(QStringLiteral("宋体"));
    fmt.setFontSize(20);
    if (auto* ws = xls.currentWorksheet()) {
        ws->setColumnFormat(1, 2, fmt);
    }
    for (int i = 0; i < entries.size(); ++i) {
        xls.write(i + 1, 1, entries[i].name);
        xls.write(i + 1, 2, entries[i].id);
    }
    if (!xls.saveAs(filePath)) {
        if (errorMessage) {
            *errorMessage = tpft::i18n::tr("文件写入失败：%1\n请检查目录权限、是否被 Excel 占用或磁盘空间。", "Failed to write file: %1\nCheck folder permissions, whether the file is open in Excel, and available disk space.")
                .arg(QDir::toNativeSeparators(filePath));
        }
        return false;
    }
    return true;
}

bool ensureListTemplateXlsx(const QString& listPath, bool* outCreated, QString* errorMessage) {
    if (outCreated) *outCreated = false;
    if (listPath.isEmpty()) {
        if (errorMessage) *errorMessage = tpft::i18n::tr("列表文件路径为空。", "The list file path is empty.");
        return false;
    }
    if (QFileInfo::exists(listPath)) return true;

    QXlsx::Document doc;
    QXlsx::Format fmt;
    fmt.setFontName(QStringLiteral("宋体"));
    fmt.setFontSize(20);
    if (auto* ws = doc.currentWorksheet()) {
        ws->setColumnFormat(1, 6, fmt);
    }
    doc.write(1, 1, tpft::i18n::tr("线路", "Line"));
    doc.write(1, 2, tpft::i18n::tr("文件1", "File 1"));
    doc.write(1, 3, tpft::i18n::tr("表单名称", "Sheet Name"));
    doc.write(1, 4, tpft::i18n::tr("文件2", "File 2"));
    doc.write(1, 5, tpft::i18n::tr("表单名称", "Sheet Name"));
    doc.write(1, 6, QStringLiteral("..."));

    if (!doc.saveAs(listPath)) {
        if (errorMessage) {
            *errorMessage = tpft::i18n::tr("无法生成列表模板文件：%1", "Unable to create list template: %1").arg(QDir::toNativeSeparators(listPath));
        }
        return false;
    }
    if (outCreated) *outCreated = true;
    return true;
}

int countListFileEntries(const QString& listPath) {
    if (listPath.isEmpty() || !QFileInfo::exists(listPath)) return -1;
    QXlsx::Document doc(listPath);
    if (!doc.load()) return -1;
    int count = 0;
    for (int r = 2;; ++r) {
        const QVariant v = doc.read(r, 1);
        if (v.isNull() || v.toString().trimmed().isEmpty()) break;
        ++count;
    }
    return count;
}

int stationEndingRank(const QString& stationName) {
    const QString lower = stationName.toLower();
    if (lower.endsWith(QStringLiteral("路")) || lower.endsWith(QStringLiteral("road"))) {
        return 3;
    }
    if (lower.startsWith(QStringLiteral("前")) ||
        lower.endsWith(QStringLiteral("侧站")) ||
        lower.endsWith(QStringLiteral("分站")) ||
        lower.startsWith(QStringLiteral("降低"))) {
        return 2;
    }
    return 1;
}

bool truncateLineNameByChar(QString& lineName, char token) {
    const qsizetype pos = lineName.indexOf(QChar::fromLatin1(token));
    if (pos < 0) return false;
    lineName = lineName.left(pos);
    return true;
}

QStringList findDuplicateNames(const QVector<IdNameEntry>& entries) {
    QMap<QString, int> counts;
    for (const auto& e : entries) {
        counts[e.name] += 1;
    }
    QStringList dups;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        if (it.value() > 1) dups.push_back(it.key());
    }
    return dups;
}

// ================= 第 5 列站台解析 =================

bool parsePlatformText(const QString& text, int* outPlatform, QString* errorMessage) {
    if (!outPlatform) return false;
    *outPlatform = 0;

    const QString s = text.trimmed();
    if (s.isEmpty()) return true;

    for (const QChar& ch : s) {
        if (ch < QLatin1Char('0') || ch > QLatin1Char('9')) {
            if (errorMessage) {
                *errorMessage = tpft::i18n::tr("无效的站台编号「%1」（仅支持纯正整数，如 1、2，留空表示未指定）", "Invalid platform number \"%1\" (enter a positive integer such as 1 or 2, or leave blank if unspecified)").arg(s);
            }
            return false;
        }
    }

    bool ok = false;
    const int val = s.toInt(&ok);
    if (!ok || val < 1 || val > 10000) {
        if (errorMessage) {
            *errorMessage = tpft::i18n::tr("站台编号必须为正整数（>= 1），当前值：「%1」", "Platform number must be a positive integer (>= 1). Current value: \"%1\"").arg(s);
        }
        return false;
    }

    *outPlatform = val;
    return true;
}

bool parsePlatformValue(const QVariant& value, int* outPlatform, QString* errorMessage) {
    if (!outPlatform) return false;
    *outPlatform = 0;
    if (!value.isValid() || value.isNull()) return true;

    if (value.typeId() == QMetaType::Int || value.typeId() == QMetaType::LongLong ||
        value.typeId() == QMetaType::UInt || value.typeId() == QMetaType::ULongLong) {
        const long long n = value.toLongLong();
        if (n < 1 || n > 10000) {
            if (errorMessage) {
                *errorMessage = tpft::i18n::tr("站台编号必须为正整数（>= 1），当前值：%1", "Platform number must be a positive integer (>= 1). Current value: %1").arg(n);
            }
            return false;
        }
        *outPlatform = static_cast<int>(n);
        return true;
    }

    if (value.typeId() == QMetaType::Double || value.typeId() == QMetaType::Float) {
        const double d = value.toDouble();
        const double rounded = std::round(d);
        if (!std::isfinite(d) || std::abs(d - rounded) > 1e-6 || rounded < 1.0 || rounded > 10000.0) {
            if (errorMessage) {
                *errorMessage = tpft::i18n::tr("站台编号必须为正整数（>= 1），当前值：%1", "Platform number must be a positive integer (>= 1). Current value: %1").arg(value.toString());
            }
            return false;
        }
        *outPlatform = static_cast<int>(std::llround(rounded));
        return true;
    }

    return parsePlatformText(value.toString(), outPlatform, errorMessage);
}

// ================= 游戏存档 / 桥接读取 =================

bool readTpf2GameExport(const QString& savLuaPath, GameExportSnapshot* outSnapshot, QString* errorMessage) {
    if (!outSnapshot) return false;
    *outSnapshot = GameExportSnapshot{};

    QFile file(savLuaPath);
    if (!file.exists()) {
        if (errorMessage) {
            *errorMessage = tpft::i18n::tr("存档文件不存在：%1", "Save file does not exist: %1").arg(QDir::toNativeSeparators(savLuaPath));
        }
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = tpft::i18n::tr("无法打开存档文件：%1", "Unable to open save file: %1").arg(file.errorString());
        }
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();
    const std::string content(bytes.constData(), static_cast<size_t>(bytes.size()));

    // 仅读取本工具箱配套四合一 Mod ["rail_profiler.lua"]（不再兼容经典 timetable_idget.lua）
    std::string profilerBlock;
    if (!extractModBlock(content, "rail_profiler.lua", profilerBlock)) {
        if (errorMessage) {
            *errorMessage = tpft::i18n::tr(
                "未在存档中找到配套 Mod 的数据块（rail_profiler.lua）。\n"
                "请先在游戏中启用「狂热运输时刻表工具箱配套 Mod」并保存存档。",
                "The companion mod's data block (rail_profiler.lua) was not found in the save file.\n"
                "Enable the Transport Fever Timetable Toolkit Companion Mod in the game and save your game.");
        }
        return false;
    }

    std::string stBlock, lnBlock, ldBlock;
    if (findDirectSubTable(profilerBlock, "stations", stBlock)) {
        parseIntToStringMapTable(stBlock, outSnapshot->stations);
    }
    if (findDirectSubTable(profilerBlock, "lines", lnBlock)) {
        parseIntToStringMapTable(lnBlock, outSnapshot->lines);
    }
    if (findDirectSubTable(profilerBlock, "lineDetails", ldBlock)) {
        parseLineDetailsTable(ldBlock, outSnapshot->lineStops, outSnapshot->lineTerminals, outSnapshot->hasLineTerminals);
        if (!outSnapshot->lineStops.isEmpty()) {
            outSnapshot->hasLineStops = true;
        }
    }

    if (outSnapshot->stations.isEmpty() && outSnapshot->lines.isEmpty()) {
        if (errorMessage) {
            *errorMessage = tpft::i18n::tr(
                "当前存档的配套 Mod 数据（rail_profiler.lua）尚无铁路站点/线路信息。\n"
                "请在游戏内保存一次存档（或点击「时刻表助手 -> 立即刷新站点/线路ID」后保存）。",
                "The companion mod data (rail_profiler.lua) in this save contains no railway station or line information yet.\n"
                "Save your game, or select \"Timetable Assistant -> Refresh Station/Line IDs Now\" and then save.");
        }
        return false;
    }

    outSnapshot->sourceLabel = QStringLiteral("rail_profiler.lua");
    outSnapshot->ok = true;
    return true;
}

bool readTpf3GameExport(const QString& exportLuaPath, GameExportSnapshot* outSnapshot, QString* errorMessage) {
    if (!outSnapshot) return false;
    *outSnapshot = GameExportSnapshot{};

    QFile file(exportLuaPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("未能读取游戏数据文件：%1\n请先启动一次游戏，让桥接 Mod 导出数据。")
                .arg(QDir::toNativeSeparators(exportLuaPath));
        }
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();
    const std::string content(bytes.constData(), static_cast<size_t>(bytes.size()));

    enum class Sec { None, Stations, Lines, LineStops, LineTerminals };
    Sec sec = Sec::None;

    std::istringstream iss(content);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.find("lineTerminals = {") != std::string::npos) {
            sec = Sec::LineTerminals;
            continue;
        }
        if (line.find("lineStops = {") != std::string::npos) {
            sec = Sec::LineStops;
            continue;
        }
        if (line.find("stations = {") != std::string::npos) {
            sec = Sec::Stations;
            continue;
        }
        if (line.find("lines = {") != std::string::npos) {
            sec = Sec::Lines;
            continue;
        }
        if (sec == Sec::None && line.find("cycleSec") != std::string::npos) {
            const size_t eq = line.find('=');
            if (eq != std::string::npos) {
                outSnapshot->cycleSec = std::atoi(line.substr(eq + 1).c_str());
            }
            continue;
        }
        if (sec == Sec::None && line.find("saveId") != std::string::npos) {
            const size_t q1 = line.find('"');
            if (q1 != std::string::npos) {
                std::string rawVal;
                for (size_t p = q1 + 1; p < line.size(); ++p) {
                    if (line[p] == '\\' && p + 1 < line.size()) {
                        rawVal.push_back('\\');
                        rawVal.push_back(line[++p]);
                        continue;
                    }
                    if (line[p] == '"') break;
                    rawVal.push_back(line[p]);
                }
                outSnapshot->saveId = QString::fromUtf8(unescapeLuaString(rawVal).c_str());
            }
            continue;
        }
        if (line.find('}') != std::string::npos) {
            sec = Sec::None;
            continue;
        }
        if (sec == Sec::None) continue;

        const size_t lb = line.find('[');
        const size_t rb = (lb == std::string::npos) ? std::string::npos : line.find(']', lb);
        const size_t eq = (rb == std::string::npos) ? std::string::npos : line.find('=', rb);
        if (eq == std::string::npos) continue;

        std::string idStr = line.substr(lb + 1, rb - lb - 1);
        idStr.erase(std::remove(idStr.begin(), idStr.end(), '"'), idStr.end());
        idStr.erase(std::remove(idStr.begin(), idStr.end(), ' '), idStr.end());
        if (idStr.empty()) continue;
        const int id = std::atoi(idStr.c_str());

        const size_t q1 = line.find('"', eq);
        if (q1 == std::string::npos) continue;
        std::string rawVal;
        for (size_t p = q1 + 1; p < line.size(); ++p) {
            if (line[p] == '\\' && p + 1 < line.size()) {
                rawVal.push_back('\\');
                rawVal.push_back(line[++p]);
                continue;
            }
            if (line[p] == '"') break;
            rawVal.push_back(line[p]);
        }
        const std::string decoded = unescapeLuaString(rawVal);

        if (sec == Sec::Stations) {
            outSnapshot->stations.push_back(IdNameEntry{QString::fromUtf8(decoded.c_str()), id});
        } else if (sec == Sec::Lines) {
            outSnapshot->lines.push_back(IdNameEntry{QString::fromUtf8(decoded.c_str()), id});
        } else if (sec == Sec::LineStops || sec == Sec::LineTerminals) {
            QVector<int> seq;
            std::stringstream ss(decoded);
            std::string tok;
            while (std::getline(ss, tok, ',')) {
                if (!tok.empty()) seq.push_back(std::atoi(tok.c_str()));
            }
            if (sec == Sec::LineStops) {
                outSnapshot->lineStops.insert(id, std::move(seq));
                outSnapshot->hasLineStops = true;
            } else {
                outSnapshot->lineTerminals.insert(id, std::move(seq));
                outSnapshot->hasLineTerminals = true;
            }
        }
    }

    outSnapshot->sourceLabel = QStringLiteral("tpf3_export");
    outSnapshot->ok = true;
    return true;
}

QVector<Tpf3BridgeCandidate> collectTpf3BridgeCandidates() {
    QVector<Tpf3BridgeCandidate> out;
    const QStringList roots = collectSteamUserdataRoots();
    for (const QString& root : roots) {
        const QDir rootDir(root);
        const QStringList accounts = rootDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString& account : accounts) {
            const QString cand = QDir::cleanPath(
                rootDir.filePath(account + QStringLiteral("/3493540/local/") + QString::fromLatin1(kTpf3BridgeDirName)));
            if (!QFileInfo(cand).isDir()) continue;

            const bool hasBridge = QFileInfo::exists(tpf3BridgeFilePath(cand, QStringLiteral("export"))) ||
                                   QFileInfo::exists(tpf3BridgeFilePath(cand, QStringLiteral("data"))) ||
                                   QFileInfo::exists(tpf3BridgeFilePath(cand, QStringLiteral("probe_result")));
            if (!hasBridge) continue;

            const QString canon = QFileInfo(cand).canonicalFilePath();
            bool dup = false;
            for (const auto& existing : out) {
                const QString ecanon = QFileInfo(existing.path).canonicalFilePath();
                if (!canon.isEmpty() && canon.compare(ecanon, Qt::CaseInsensitive) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                out.push_back(Tpf3BridgeCandidate{account, cand});
            }
        }
    }
    return out;
}

QString defaultSteamUserdataRoot() {
    const QStringList roots = collectSteamUserdataRoots();
    if (!roots.isEmpty()) return roots.front();
#ifdef Q_OS_MACOS
    return QDir::home().filePath(QStringLiteral("Library/Application Support/Steam/userdata"));
#else
    return QStringLiteral("C:/Program Files (x86)/Steam/userdata");
#endif
}

QString chooseBestTpf3BridgeDir(const QString& preferredAccount, QString* outAccount) {
    const QVector<Tpf3BridgeCandidate> cands = collectTpf3BridgeCandidates();
    if (cands.isEmpty()) return {};

    if (!preferredAccount.isEmpty()) {
        for (const auto& c : cands) {
            if (c.account == preferredAccount) {
                if (outAccount) *outAccount = c.account;
                return c.path;
            }
        }
    }

    int bestIdx = 0;
    QDateTime bestMtime;
    for (int i = 0; i < cands.size(); ++i) {
        const QFileInfo fi(tpf3BridgeFilePath(cands[i].path, QStringLiteral("export")));
        if (!fi.exists()) continue;
        const QDateTime mt = fi.lastModified();
        if (!bestMtime.isValid() || mt > bestMtime) {
            bestMtime = mt;
            bestIdx = i;
        }
    }
    if (outAccount) *outAccount = cands[bestIdx].account;
    return cands[bestIdx].path;
}

bool writeTpf3ProbeFile(const QString& bridgeDir, const QString& token) {
    if (bridgeDir.isEmpty()) return false;
    QDir().mkpath(bridgeDir);
    QSaveFile out(tpf3BridgeFilePath(bridgeDir, QStringLiteral("probe")));
    if (!out.open(QIODevice::WriteOnly)) return false;
    const std::string payload =
        "function data()\nreturn {\n\ttoken = \"" + escapeLuaString(token.toUtf8().toStdString()) + "\",\n}\nend\n";
    const QByteArray bytes(payload.data(), static_cast<qsizetype>(payload.size()));
    return out.write(bytes) == bytes.size() && out.commit();
}

bool readTpf3ProbeResult(const QString& bridgeDir, Tpf3ProbeResult* outResult) {
    if (!outResult) return false;
    *outResult = Tpf3ProbeResult{};

    QFile file(tpf3BridgeFilePath(bridgeDir, QStringLiteral("probe_result")));
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray raw = file.readAll();
    file.close();

    auto readQuoted = [](const std::string& val) -> QString {
        const size_t q1 = val.find('"');
        if (q1 == std::string::npos) return {};
        std::string buf;
        for (size_t p = q1 + 1; p < val.size(); ++p) {
            if (val[p] == '\\' && p + 1 < val.size()) {
                buf.push_back('\\');
                buf.push_back(val[++p]);
                continue;
            }
            if (val[p] == '"') break;
            buf.push_back(val[p]);
        }
        return QString::fromUtf8(unescapeLuaString(buf).c_str());
    };

    std::istringstream iss(std::string(raw.constData(), static_cast<size_t>(raw.size())));
    std::string line;
    while (std::getline(iss, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        QString key = QString::fromUtf8(line.substr(0, eq).c_str()).trimmed();
        if (key.startsWith(QStringLiteral("[\"")) && key.endsWith(QStringLiteral("\"]"))) {
            key = key.mid(2, key.size() - 4);
        }
        const std::string val = line.substr(eq + 1);
        if (key == QStringLiteral("applyReceipt")) {
            outResult->applyReceipt = readQuoted(val);
        } else if (key == QStringLiteral("token")) {
            outResult->token = readQuoted(val);
        } else if (key == QStringLiteral("saveId")) {
            outResult->saveId = readQuoted(val);
        } else if (key == QStringLiteral("cycleSec")) {
            outResult->cycleSec = std::atoi(val.c_str());
        }
    }
    outResult->ok = !outResult->token.isEmpty();
    return outResult->ok;
}

QString readTpf3DataRevision(const QString& bridgeDir) {
    QFile file(tpf3BridgeFilePath(bridgeDir, QStringLiteral("data")));
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) return {};
    const QList<QByteArray> lines = file.peek(512).split('\n');
    for (const QByteArray& rawLine : lines) {
        const QByteArray entry = rawLine.trimmed();
        if (entry.startsWith("revision = ") && entry.endsWith(',')) {
            bool ok = false;
            const qint64 rev = entry.mid(11, entry.size() - 12).toLongLong(&ok);
            if (ok) return QString::number(rev);
            break;
        }
    }
    return {};
}

// ================= 核心校验与规划流水线（仅列表匹配模式） =================

TimetableImportPlan prepareTimetableImportPlan(
    GameVersion gameVersion,
    const TimetableImportConfig& cfg,
    const QVector<IdNameEntry>& stationTable,
    const QVector<IdNameEntry>& lineTable,
    const QString& targetDisplayName,
    const ImportProgressCallback& progressCb) {

    TimetableImportPlan plan;
    plan.gameVersion = gameVersion;
    plan.targetDisplayName = targetDisplayName;
    plan.clearMode = cfg.clearMode;
    plan.tpf3CycleSec = tpf3CycleSecFromIndex(cfg.tpf3CycleIndex);

    auto fail = [&](const QString& title, const QString& msg) -> TimetableImportPlan {
        plan.ok = false;
        plan.errorTitle = title;
        plan.errorMessage = msg;
        return plan;
    };

    if (cfg.workDir.trimmed().isEmpty() || !QFileInfo(cfg.workDir).isDir()) {
        return fail(tpft::i18n::tr("工作目录无效", "Invalid Working Directory"), tpft::i18n::tr("请先选择有效的时刻表工作目录。", "Select a valid timetable working directory first."));
    }

    if (stationTable.isEmpty()) {
        return fail(tpft::i18n::tr("缺少站点数据", "Missing Station Data"), tpft::i18n::tr("未发现站点 ID 对照表数据，请先录入站点数据。", "No station ID lookup data found. Import station data first."));
    }

    if (lineTable.isEmpty() && !cfg.allowAddLine) {
        return fail(tpft::i18n::tr("缺少线路数据", "Missing Line Data"),
                    tpft::i18n::tr("未发现线路 ID 对照表数据，请先录入线路数据（或勾选「允许添加线路」以创建全新线路）。", "No line ID lookup data found. Import line data first, or enable \"Allow Adding Lines\" to create new lines."));
    }

    // 1. 读取游戏内实时快照（TPF3 必须存在 export.lua；TPF2 读取 .sav.lua 中的 rail_profiler / timetable_idget）
    GameExportSnapshot gameData;
    QString gameReadErr;
    if (gameVersion == GameVersion::TransportFever3) {
        if (cfg.tpf3BridgeDir.isEmpty()) {
            return fail(tpft::i18n::tr("未找到桥接目录", "Bridge Directory Not Found"),
                        tpft::i18n::tr("尚未检测到狂热运输 3 桥接目录，请点击「刷新」检测。", "The Transport Fever 3 bridge directory has not been detected. Click \"Refresh\" to detect it."));
        }
        if (!readTpf3GameExport(tpf3BridgeFilePath(cfg.tpf3BridgeDir, QStringLiteral("export")),
                                &gameData, &gameReadErr)) {
            return fail(tpft::i18n::tr("读取游戏导出数据失败", "Failed to Read Game Export Data"), gameReadErr);
        }
    } else {
        if (cfg.tpf2SavePath.isEmpty() || !QFileInfo::exists(cfg.tpf2SavePath)) {
            return fail(tpft::i18n::tr("存档文件无效", "Invalid Save File"), tpft::i18n::tr("目标存档 .sav.lua 不存在，请重新选择。", "The selected .sav.lua save file does not exist. Select a different file."));
        }
        // TPF2 必须通过配套四合一 Mod (rail_profiler.lua) 读取存档数据
        if (!readTpf2GameExport(cfg.tpf2SavePath, &gameData, &gameReadErr)) {
            return fail(tpft::i18n::tr("缺少配套 Mod 数据", "Missing Companion Mod Data"), gameReadErr);
        }
        if (!gameData.hasLineStops) {
            plan.warnings.push_back(
                tpft::i18n::tr("当前存档中的配套 Mod 数据未包含完整站序明细（lineDetails），请使用最新版配套 Mod 在游戏内保存一次存档后再试。", "The companion mod data in this save lacks complete stop sequences (lineDetails). Update the companion mod to the latest version, save your game, and try again."));
        }
    }
    plan.gameHadLineStops = gameData.hasLineStops;

    // 2. 构建站点与线路索引表（兼顾对照表与游戏内导出）
    QHash<QString, QVector<int>> stationTableByName;
    QHash<int, QString> stationTableById;
    for (const auto& s : stationTable) {
        stationTableByName[s.name].push_back(s.id);
        stationTableById.insert(s.id, s.name);
    }

    QHash<int, QString> gameStationById;
    QHash<QString, int> gameStationNameCount;
    for (const auto& s : gameData.stations) {
        gameStationById.insert(s.id, s.name);
        gameStationNameCount[s.name] += 1;
    }

    QHash<QString, QVector<int>> lineTableByName;
    for (const auto& l : lineTable) {
        lineTableByName[l.name].push_back(l.id);
    }

    QHash<int, QString> gameLineById;
    QHash<QString, QVector<int>> gameLineByName;
    for (const auto& l : gameData.lines) {
        gameLineById.insert(l.id, l.name);
        gameLineByName[l.name].push_back(l.id);
    }

    // 站点严格匹配校验（不能缺失，不能重名）
    auto resolveStationStrictly = [&](const QString& stName, const QString& where,
                                      int* outStationId, QString* outErr) -> bool {
        const auto ids = stationTableByName.value(stName);
        if (ids.isEmpty()) {
            if (outErr) {
                *outErr = tpft::i18n::tr("站点「%1」不存在于站点对照表中。\n位置：%2", "Station \"%1\" was not found in the station lookup table.\nLocation: %2").arg(stName, where);
            }
            return false;
        }
        if (ids.size() > 1) {
            if (outErr) {
                *outErr = tpft::i18n::tr("站点「%1」在站点对照表中存在重名（共 %2 个，请先消除重名）。\n位置：%3", "The station lookup table contains %2 stations named \"%1\". Resolve the duplicate names first.\nLocation: %3")
                    .arg(stName).arg(ids.size()).arg(where);
            }
            return false;
        }
        const int sid = ids.front();
        if (gameData.ok && !gameStationById.isEmpty()) {
            if (!gameStationById.contains(sid)) {
                if (outErr) {
                    *outErr = tpft::i18n::tr(
                        "站点「%1」(ID %2) 未在当前游戏存档中检测到。\n"
                        "可能存档已变动或站点对照表未刷新，请重新执行「录入站点 / 线路」。\n位置：%3",
                        "Station \"%1\" (ID %2) was not found in the current save.\n"
                        "The save may have changed or the station lookup table may be outdated. Run \"Import Stations / Lines\" again.\nLocation: %3")
                        .arg(stName).arg(sid).arg(where);
                }
                return false;
            }
            const QString gameStName = gameStationById.value(sid);
            if (gameStationNameCount.value(stName) > 1 || gameStationNameCount.value(gameStName) > 1) {
                if (outErr) {
                    *outErr = tpft::i18n::tr(
                        "站点「%1」在当前游戏存档中存在重名，无法确保唯一匹配；请先在游戏内消除重名站点。\n位置：%2",
                        "Multiple stations named \"%1\" exist in the current save, so a unique match is impossible. Resolve duplicate station names in the game first.\nLocation: %2")
                        .arg(gameStName.isEmpty() ? stName : gameStName, where);
                }
                return false;
            }
        }
        *outStationId = sid;
        return true;
    };

    // 3. 强制列表匹配模式：读取 <sgName>_list.xlsx
    const QString listPath = listFilePath(gameVersion, cfg);
    if (!QFileInfo::exists(listPath)) {
        return fail(tpft::i18n::tr("缺少列表文件", "Missing List File"),
                    tpft::i18n::tr("列表文件不存在：%1\n请先点击「生成列表模板」并维护要导入的线路列表。", "List file does not exist: %1\nClick \"Generate List Template\" and fill in the list of lines to import.")
                        .arg(QDir::toNativeSeparators(listPath)));
    }

    QXlsx::Document listDoc(listPath);
    if (!listDoc.load()) {
        return fail(tpft::i18n::tr("列表文件无法打开", "Unable to Open List File"),
                    tpft::i18n::tr("无法读取列表文件：%1\n请检查文件是否损坏或被占用。", "Unable to read list file: %1\nCheck whether the file is corrupted or in use.")
                        .arg(QDir::toNativeSeparators(listPath)));
    }

    struct RawListLine {
        QString lineName;
        QString gameLineName;
        int lineId = -1;
        LineSyncAction initialAction = LineSyncAction::KeepExisting;
        QVector<SheetSourceRef> rawSources;
    };

    QVector<RawListLine> rawLines;
    QHash<QString, int> mergeIndexByKey;

    const QString expectedSuffix = cfg.useXlsx ? QStringLiteral("xlsx") : QStringLiteral("csv");

    for (int r = 2;; ++r) {
        const QVariant lineVar = listDoc.read(r, 1);
        if (lineVar.isNull() || lineVar.toString().trimmed().isEmpty()) break;
        const QString lineName = lineVar.toString().trimmed();

        // 判断该线路属于已有线路还是待新增线路
        int resolvedId = -1;
        QString resolvedGameName = lineName;
        LineSyncAction initAction = LineSyncAction::KeepExisting;

        const auto matchedIds = lineTableByName.value(lineName);
        if (matchedIds.size() > 1) {
            return fail(tpft::i18n::tr("线路重名", "Duplicate Line Names"),
                        tpft::i18n::tr("线路「%1」在线路对照表中存在重名（共 %2 条），无法唯一匹配。", "The line lookup table contains %2 lines named \"%1\". A unique match is impossible.")
                            .arg(lineName).arg(matchedIds.size()));
        }

        if (matchedIds.size() == 1) {
            resolvedId = matchedIds.front();
            // 若能读取游戏内导出数据，核验该 lineId 是否仍在当前存档中存在
            if (gameData.ok && !gameLineById.isEmpty()) {
                if (gameLineById.contains(resolvedId)) {
                    resolvedGameName = gameLineById.value(resolvedId);
                    initAction = LineSyncAction::KeepExisting;
                } else if (cfg.allowAddLine) {
                    // 线路在存档中已不存在，但用户允许添加线路 -> 按新线路处理
                    if (gameLineByName.value(lineName).size() > 1) {
                        return fail(tpft::i18n::tr("游戏内线路重名", "Duplicate Line Names in Game"),
                                    tpft::i18n::tr("游戏存档中存在多条名为「%1」的线路，请先消除重名。", "The save contains multiple lines named \"%1\". Resolve the duplicate names first.").arg(lineName));
                    }
                    if (gameLineByName.value(lineName).size() == 1) {
                        return fail(tpft::i18n::tr("线路对照表未同步", "Line Lookup Table Out of Sync"),
                                    tpft::i18n::tr("游戏存档中已存在同名线路「%1」（ID %2），但与线路对照表中的 ID（%3）不一致。\n"
                                                   "请先重新执行「录入站点 / 线路」刷新对照表。",
                                                   "A line named \"%1\" (ID %2) already exists in the save, but its ID differs from the lookup table ID (%3).\n"
                                                   "Run \"Import Stations / Lines\" again to refresh the lookup table.")
                                        .arg(lineName)
                                        .arg(gameLineByName.value(lineName).front())
                                        .arg(resolvedId));
                    }
                    resolvedId = -1;
                    resolvedGameName = lineName;
                    initAction = LineSyncAction::CreateNew;
                } else {
                    return fail(tpft::i18n::tr("线路在存档中不存在", "Line Missing from Save"),
                                tpft::i18n::tr("线路「%1」(对照表 ID %2) 在当前游戏存档中不存在。\n"
                                               "若需自动添加为新线路，请勾选「允许添加线路」；否则请先刷新线路对照表。",
                                               "Line \"%1\" (lookup table ID %2) does not exist in the current save.\n"
                                               "Enable \"Allow Adding Lines\" to create it automatically, or refresh the line lookup table first.")
                                    .arg(lineName).arg(resolvedId));
                }
            }
        } else {
            // 不在线路对照表中
            if (!cfg.allowAddLine) {
                return fail(tpft::i18n::tr("线路不存在", "Line Not Found"),
                            tpft::i18n::tr("列表第 %1 行的线路「%2」未在游戏内/线路对照表中检测到。\n"
                                           "若需自动将该线路添加到游戏中，请勾选「允许添加线路」。",
                                           "Line \"%2\" in row %1 of the list was not found in the game or the line lookup table.\n"
                                           "Enable \"Allow Adding Lines\" to add this line to the game automatically.")
                                .arg(r).arg(lineName));
            }
            // 开启了允许添加线路：还要核查游戏内是否已有同名线路（防重复创建）
            if (gameData.ok) {
                const auto existingInGame = gameLineByName.value(lineName);
                if (existingInGame.size() > 1) {
                    return fail(tpft::i18n::tr("游戏内线路重名", "Duplicate Line Names in Game"),
                                tpft::i18n::tr("游戏存档中已存在多条重名线路「%1」，请先解决重名问题。", "The save already contains multiple lines named \"%1\". Resolve the duplicate names first.").arg(lineName));
                }
                if (existingInGame.size() == 1) {
                    return fail(tpft::i18n::tr("线路对照表未同步", "Line Lookup Table Out of Sync"),
                                tpft::i18n::tr("游戏存档中已存在线路「%1」(ID %2)，但尚未录入到线路对照表。\n"
                                               "为避免重复创建线路，请先点击「录入站点 / 线路」刷新对照表。",
                                               "Line \"%1\" (ID %2) already exists in the save but is missing from the line lookup table.\n"
                                               "To avoid creating duplicate lines, click \"Import Stations / Lines\" to refresh the lookup table first.")
                                    .arg(lineName).arg(existingInGame.front()));
                }
            }
            resolvedId = -1;
            resolvedGameName = lineName;
            initAction = LineSyncAction::CreateNew;
        }

        // 读取该行配置的所有 (文件, 表单) 对
        QVector<SheetSourceRef> rowRefs;
        for (int col = 2;; col += 2) {
            const QVariant fileVar = listDoc.read(r, col);
            if (fileVar.isNull() || fileVar.toString().trimmed().isEmpty()) break;
            const QString relFile = fileVar.toString().trimmed();
            const QString fullPath = QDir(cfg.workDir).filePath(relFile);

            if (!QFileInfo::exists(fullPath)) {
                return fail(tpft::i18n::tr("时刻表文件不存在", "Timetable File Not Found"),
                            tpft::i18n::tr("列表第 %1 行（线路「%2」）指向的文件不存在：\n%3", "The file specified in row %1 of the list (line \"%2\") does not exist:\n%3")
                                .arg(r).arg(lineName, QDir::toNativeSeparators(fullPath)));
            }
            if (QFileInfo(fullPath).suffix().compare(expectedSuffix, Qt::CaseInsensitive) != 0) {
                return fail(tpft::i18n::tr("文件格式不匹配", "File Format Mismatch"),
                            tpft::i18n::tr("列表第 %1 行的文件「%2」不是 %3 格式，请检查文件格式选项或修改列表文件。", "File \"%2\" in row %1 of the list is not in %3 format. Check the file format setting or edit the list file.")
                                .arg(r).arg(relFile, expectedSuffix.toUpper()));
            }

            if (!cfg.useXlsx) {
                rowRefs.push_back(SheetSourceRef{fullPath, QString()});
                continue;
            }

            const QVariant sheetVar = listDoc.read(r, col + 1);
            if (sheetVar.isNull() || sheetVar.toString().trimmed().isEmpty()) {
                rowRefs.push_back(SheetSourceRef{fullPath, QString()});
            } else {
                const QStringList sheets = sheetVar.toString().trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (const QString& sh : sheets) {
                    rowRefs.push_back(SheetSourceRef{fullPath, sh.trimmed()});
                }
            }
        }

        if (rowRefs.isEmpty()) continue;

        const QString mergeKey = (resolvedId >= 0)
            ? QStringLiteral("id:%1").arg(resolvedId)
            : QStringLiteral("new:%1").arg(lineName);

        auto it = mergeIndexByKey.find(mergeKey);
        if (it == mergeIndexByKey.end()) {
            RawListLine rl;
            rl.lineName = lineName;
            rl.gameLineName = resolvedGameName;
            rl.lineId = resolvedId;
            rl.initialAction = initAction;
            rl.rawSources = std::move(rowRefs);
            mergeIndexByKey.insert(mergeKey, rawLines.size());
            rawLines.push_back(std::move(rl));
        } else {
            auto& target = rawLines[it.value()].rawSources;
            for (const auto& ref : rowRefs) target.push_back(ref);
        }
    }

    if (rawLines.isEmpty()) {
        return fail(tpft::i18n::tr("无待导入时刻表", "No Timetables to Import"),
                    tpft::i18n::tr("列表文件「%1」中未配置任何有效的线路与文件映射。", "The list file \"%1\" contains no valid line-to-file mappings.")
                        .arg(QFileInfo(listPath).fileName()));
    }

    // 对每条线路的 (文件, 表单) 去重，同时统计唯一文件总数用于进度回调
    QSet<QString> uniqueFiles;
    for (auto& rl : rawLines) {
        QSet<QString> seen;
        QVector<SheetSourceRef> deduped;
        deduped.reserve(rl.rawSources.size());
        for (const auto& ref : rl.rawSources) {
            const QString k = ref.filePath + QLatin1Char('\x1F') + ref.sheetName;
            if (!seen.contains(k)) {
                seen.insert(k);
                deduped.push_back(ref);
                uniqueFiles.insert(ref.filePath);
            }
        }
        rl.rawSources = std::move(deduped);
    }

    // 4. 逐线路读取 XLSX / CSV（含第 5 列站台），做堆叠拆分、多表一致性校验与相近去重
    struct CachedWorkbook {
        std::unique_ptr<QXlsx::Document> doc;
        QHash<QString, QString> trimmedToActual;
        QStringList sheetOrder;
    };
    std::unordered_map<std::string, CachedWorkbook> workbookCache;
    const int totalFiles = static_cast<int>(uniqueFiles.size());
    int openedFiles = 0;

    for (const auto& rawLine : rawLines) {
        QVector<SheetSourceRef> expandedSources;
        if (cfg.useXlsx) {
            for (const auto& ref : rawLine.rawSources) {
                const std::string key = ref.filePath.toUtf8().toStdString();
                if (workbookCache.find(key) == workbookCache.end()) {
                    if (progressCb) {
                        progressCb(openedFiles, totalFiles,
                                   tpft::i18n::tr("正在打开文件：%1", "Opening file: %1").arg(QFileInfo(ref.filePath).fileName()));
                    }
                    ++openedFiles;

                    CachedWorkbook wb;
                    wb.doc = std::make_unique<QXlsx::Document>(ref.filePath);
                    if (!wb.doc->load()) {
                        return fail(tpft::i18n::tr("文件打开失败", "Failed to Open File"),
                                    tpft::i18n::tr("无法打开 Excel 文件：%1", "Unable to open Excel file: %1").arg(QDir::toNativeSeparators(ref.filePath)));
                    }
                    wb.sheetOrder = wb.doc->sheetNames();
                    if (wb.sheetOrder.isEmpty()) {
                        return fail(tpft::i18n::tr("工作簿为空", "Empty Workbook"),
                                    tpft::i18n::tr("文件「%1」内无工作表。", "File \"%1\" contains no worksheets.").arg(QFileInfo(ref.filePath).fileName()));
                    }
                    for (const QString& sh : wb.sheetOrder) {
                        if (!wb.trimmedToActual.contains(sh.trimmed())) {
                            wb.trimmedToActual.insert(sh.trimmed(), sh);
                        }
                    }
                    workbookCache.emplace(key, std::move(wb));
                }

                const auto& wb = workbookCache.at(key);
                if (ref.sheetName.isEmpty()) {
                    for (const QString& sh : wb.sheetOrder) {
                        expandedSources.push_back(SheetSourceRef{ref.filePath, sh});
                    }
                } else {
                    if (!wb.trimmedToActual.contains(ref.sheetName)) {
                        return fail(i18n::tr("工作表不存在", "Worksheet Not Found"),
                                    i18n::tr("文件「%1」中不存在工作表「%2」（线路：%3）。",
                                             "Worksheet \"%2\" does not exist in \"%1\" (line: %3).")
                                        .arg(QFileInfo(ref.filePath).fileName(), ref.sheetName, rawLine.lineName));
                    }
                    expandedSources.push_back(SheetSourceRef{ref.filePath, wb.trimmedToActual.value(ref.sheetName)});
                }
            }
        } else {
            expandedSources = rawLine.rawSources;
        }

        // 展开后再去重一次（防止列表里同时写空表单名与具体表单名导致重复读取）
        {
            QSet<QString> seen;
            QVector<SheetSourceRef> deduped;
            for (const auto& s : expandedSources) {
                const QString k = s.filePath + QLatin1Char('\x1F') + s.sheetName;
                if (!seen.contains(k)) {
                    seen.insert(k);
                    deduped.push_back(s);
                }
            }
            expandedSources = std::move(deduped);
        }

        QVector<int> lineStationIds;
        QStringList lineStationNames;
        QVector<int> linePlatforms;          // 0=未指定，>=1 为已确定站台号
        QStringList linePlatformSources;     // 用于报错时指明冲突来源
        QVector<QVector<ArrDepSlot>> allTrips;

        for (const auto& src : expandedSources) {
            const QString srcLabel = src.sheetName.isEmpty()
                ? QFileInfo(src.filePath).fileName()
                : QStringLiteral("%1 / %2").arg(QFileInfo(src.filePath).fileName(), src.sheetName);

            QVector<int> localStationIds;
            QStringList localStationNames;
            QVector<int> localPlatforms;
            QVector<ArrDepSlot> localSlots;

            if (!cfg.useXlsx) {
                if (progressCb) {
                    progressCb(openedFiles, totalFiles,
                               i18n::tr("正在读取文件：%1", "Reading file: %1").arg(QFileInfo(src.filePath).fileName()));
                }
                ++openedFiles;

                bool opened = false;
                QVector<CsvRow> rows = readCsvTimetable(src.filePath, &opened);
                if (!opened) {
                    return fail(i18n::tr("文件打开失败", "Failed to Open File"),
                                i18n::tr("无法打开 CSV 文件：%1", "Unable to open CSV file: %1").arg(QDir::toNativeSeparators(src.filePath)));
                }
                if (rows.isEmpty()) {
                    return fail(i18n::tr("时刻表无数据", "Empty Timetable"),
                                i18n::tr("文件「%1」内无有效数据。", "File \"%1\" contains no valid data.").arg(srcLabel));
                }
                if (cfg.ignoreLastRow && !rows.isEmpty()) {
                    rows.pop_back();
                }

                for (const auto& row : rows) {
                    const QString where = i18n::tr("线路「%1」· %2 · 第 %3 行", "Line \"%1\" · %2 · Row %3")
                        .arg(rawLine.lineName, srcLabel).arg(row.rowNumber);
                    const TimeHMS tArr = parseTimeString(row.col3Arr);
                    const TimeHMS tDep = parseTimeString(row.col4Dep);
                    if (!tArr.isValid() || !tDep.isValid()) {
                        return fail(i18n::tr("无效时间数据", "Invalid Time Data"),
                                    i18n::tr("时间格式无效（到达：「%1」，出发：「%2」）。\n位置：%3",
                                             "Invalid time format (Arrival: \"%1\", Departure: \"%2\").\nLocation: %3")
                                        .arg(row.col3Arr, row.col4Dep, where));
                    }
                    if (cfg.skipZeroStop && tArr == tDep) {
                        continue;
                    }

                    int sid = 0;
                    QString stErr;
                    if (!resolveStationStrictly(row.col2Station, where, &sid, &stErr)) {
                        return fail(i18n::tr("站点匹配失败", "Station Match Failed"), stErr);
                    }

                    int plat = 0;
                    QString platErr;
                    if (!parsePlatformText(row.col5Platform, &plat, &platErr)) {
                        return fail(i18n::tr("站台数据无效", "Invalid Platform Data"),
                                    i18n::tr("%1\n位置：%2", "%1\nLocation: %2").arg(platErr, where));
                    }

                    ArrDepSlot slot;
                    if (gameVersion == GameVersion::TransportFever3) {
                        slot.arrMin = tArr.totalMinutes();
                        slot.arrSec = tArr.seconds;
                        slot.depMin = tDep.totalMinutes();
                        slot.depSec = tDep.seconds;
                    } else {
                        slot.arrMin = tArr.minutes;
                        slot.arrSec = tArr.seconds;
                        slot.depMin = tDep.minutes;
                        slot.depSec = tDep.seconds;
                    }

                    localStationIds.push_back(sid);
                    localStationNames.push_back(row.col2Station);
                    localPlatforms.push_back(plat);
                    localSlots.push_back(slot);
                }
            } else {
                const std::string key = src.filePath.toUtf8().toStdString();
                auto& doc = workbookCache.at(key).doc;
                doc->selectSheet(src.sheetName);

                for (int r = 1;; ++r) {
                    const auto stCell = doc->cellAt(r, 2);
                    const auto arrCell = doc->cellAt(r, 3);
                    const auto depCell = doc->cellAt(r, 4);
                    if (!stCell || !arrCell || !depCell) break;

                    const QString stName = stCell->value().toString().trimmed();
                    const QVariant arrCheck = arrCell->dateTime().isNull() ? arrCell->value() : arrCell->dateTime();
                    const QVariant depCheck = depCell->dateTime().isNull() ? depCell->value() : depCell->dateTime();
                    if (stName.isEmpty() ||
                        arrCheck.isNull() || arrCheck.toString().trimmed().isEmpty() ||
                        depCheck.isNull() || depCheck.toString().trimmed().isEmpty()) {
                        break;
                    }

                    if (cfg.ignoreLastRow) {
                        const QVariant nextSt = doc->read(r + 1, 2);
                        if (nextSt.isNull() || nextSt.toString().trimmed().isEmpty()) {
                            break;
                        }
                    }

                    const QString where = i18n::tr("线路「%1」· %2 · 第 %3 行", "Line \"%1\" · %2 · Row %3")
                        .arg(rawLine.lineName, srcLabel).arg(r);

                    const TimeHMS tArr = parseXlsxTimeCell(arrCell);
                    const TimeHMS tDep = parseXlsxTimeCell(depCell);
                    if (!tArr.isValid() || !tDep.isValid()) {
                        return fail(i18n::tr("无效时间数据", "Invalid Time Data"),
                                    i18n::tr("Excel 单元格时间无法解析。\n位置：%1", "Unable to parse Excel time cell.\nLocation: %1").arg(where));
                    }
                    if (cfg.skipZeroStop && tArr == tDep) {
                        continue;
                    }

                    int sid = 0;
                    QString stErr;
                    if (!resolveStationStrictly(stName, where, &sid, &stErr)) {
                        return fail(i18n::tr("站点匹配失败", "Station Match Failed"), stErr);
                    }

                    int plat = 0;
                    if (const auto platCell = doc->cellAt(r, 5)) {
                        QString platErr;
                        if (!parsePlatformValue(platCell->value(), &plat, &platErr)) {
                            return fail(i18n::tr("站台数据无效", "Invalid Platform Data"),
                                        i18n::tr("%1\n位置：%2", "%1\nLocation: %2").arg(platErr, where));
                        }
                    }

                    ArrDepSlot slot;
                    if (gameVersion == GameVersion::TransportFever3) {
                        slot.arrMin = tArr.totalMinutes();
                        slot.arrSec = tArr.seconds;
                        slot.depMin = tDep.totalMinutes();
                        slot.depSec = tDep.seconds;
                    } else {
                        slot.arrMin = tArr.minutes;
                        slot.arrSec = tArr.seconds;
                        slot.depMin = tDep.minutes;
                        slot.depSec = tDep.seconds;
                    }

                    localStationIds.push_back(sid);
                    localStationNames.push_back(stName);
                    localPlatforms.push_back(plat);
                    localSlots.push_back(slot);
                }
            }

            if (localStationIds.isEmpty()) {
                return fail(i18n::tr("时刻表无有效站点", "No Valid Stations in Timetable"),
                            i18n::tr("表单「%1」（线路：%2）跳过过滤后无剩余有效站点数据。",
                                     "Sheet \"%1\" (line: %2) has no valid stations left after filtering.")
                                .arg(srcLabel, rawLine.lineName));
            }

            // 时刻表堆叠拆分（pile_if）：寻找最小可整除周期 period
            int period = static_cast<int>(localStationIds.size());
            if (cfg.stackTimetables && localStationIds.size() >= 2) {
                const int total = static_cast<int>(localStationIds.size());
                for (int m = 1; m <= total / 2; ++m) {
                    if (total % m != 0) continue;
                    bool allMatch = true;
                    for (int idx = m; idx < total; ++idx) {
                        if (localStationIds[idx] != localStationIds[idx % m]) {
                            allMatch = false;
                            break;
                        }
                    }
                    if (allMatch) {
                        period = m;
                        break;
                    }
                }
            }

            // 校验同一线路多表单间的站序一致性
            if (lineStationIds.isEmpty()) {
                lineStationIds = localStationIds.mid(0, period);
                lineStationNames = localStationNames.mid(0, period);
                linePlatforms.fill(0, period);
                linePlatformSources.resize(period);
            } else {
                bool match = (lineStationIds.size() == period);
                if (match) {
                    for (int k = 0; k < period; ++k) {
                        if (lineStationIds[k] != localStationIds[k]) {
                            match = false;
                            break;
                        }
                    }
                }
                if (!match) {
                    return fail(i18n::tr("同线路多表站序不一致", "Stop Sequence Mismatch Across Sheets"),
                                i18n::tr("线路「%1」包含的多个时刻表表单站序不对应。\n冲突表单：%2",
                                         "Multiple sheets for line \"%1\" have mismatched stop sequences.\nConflicting sheet: %2")
                                    .arg(rawLine.lineName, srcLabel));
                }
            }

            // 拆出每一组车次，并校验第 5 列站台号一致性（非空值必须一致，冲突直接报错）
            const int tripCount = static_cast<int>(localStationIds.size()) / period;
            for (int t = 0; t < tripCount; ++t) {
                QVector<ArrDepSlot> trip;
                trip.reserve(period);
                const QString tripSrc = (tripCount > 1)
                    ? i18n::tr("%1（第 %2 组）", "%1 (Group %2)").arg(srcLabel).arg(t + 1)
                    : srcLabel;

                for (int k = 0; k < period; ++k) {
                    const int idx = t * period + k;
                    const int p = localPlatforms[idx];
                    if (p > 0) {
                        if (linePlatforms[k] == 0) {
                            linePlatforms[k] = p;
                            linePlatformSources[k] = tripSrc;
                        } else if (linePlatforms[k] != p) {
                            return fail(
                                i18n::tr("同线路站台号冲突", "Platform Conflict on Same Line"),
                                i18n::tr("线路「%1」第 %2 站（%3）在不同表单/车次中指定了不同的站台号：\n"
                                         "• %4 站台（来源：%5）\n"
                                         "• %6 站台（来源：%7）\n\n"
                                         "请核对第 5 列站台编号后重试。",
                                         "Line \"%1\" stop #%2 (%3) specifies conflicting platforms across sheets/trips:\n"
                                         "• Platform %4 (source: %5)\n"
                                         "• Platform %6 (source: %7)\n\n"
                                         "Check Column 5 platform numbers and retry.")
                                    .arg(rawLine.lineName)
                                    .arg(k + 1)
                                    .arg(lineStationNames[k])
                                    .arg(linePlatforms[k])
                                    .arg(linePlatformSources[k])
                                    .arg(p)
                                    .arg(tripSrc));
                        }
                    }
                    trip.push_back(localSlots[idx]);
                }
                allTrips.push_back(std::move(trip));
            }
        }

        // 相近/重复组去重（所有站点到发时刻差均 <= 5s 视为相近，仅保留第一组）
        const int rawGroupCount = static_cast<int>(allTrips.size());
        QVector<int> leader(rawGroupCount);
        std::iota(leader.begin(), leader.end(), 0);
        for (int i = 0; i < rawGroupCount; ++i) {
            if (leader[i] != i) continue;
            for (int j = i + 1; j < rawGroupCount; ++j) {
                if (leader[j] != j) continue;
                bool allNear = true;
                for (int k = 0; k < lineStationIds.size(); ++k) {
                    if (!slotsWithinFiveSec(allTrips[i][k], allTrips[j][k])) {
                        allNear = false;
                        break;
                    }
                }
                if (allNear) {
                    leader[j] = i;
                }
            }
        }

        QVector<QVector<ArrDepSlot>> keptTrips;
        keptTrips.reserve(rawGroupCount);
        for (int i = 0; i < rawGroupCount; ++i) {
            if (leader[i] == i) keptTrips.push_back(std::move(allTrips[i]));
        }

        PlannedLineImport planned;
        planned.lineName = rawLine.lineName;
        planned.gameLineName = rawLine.gameLineName;
        planned.lineId = rawLine.lineId;
        planned.syncAction = rawLine.initialAction;
        planned.sources = expandedSources;
        planned.rawGroupCount = rawGroupCount;
        planned.finalGroupCount = static_cast<int>(keptTrips.size());
        planned.hadNearDuplicates = (planned.finalGroupCount < planned.rawGroupCount);
        if (planned.hadNearDuplicates) plan.anyNearDuplicates = true;

        planned.stops.reserve(lineStationIds.size());
        for (int k = 0; k < lineStationIds.size(); ++k) {
            PlannedStop st;
            st.stationId = lineStationIds[k];
            st.stationName = lineStationNames[k];
            st.platform = linePlatforms[k];
            if (st.platform > 0) planned.hasAnyPlatform = true;
            st.timeSlots.reserve(keptTrips.size());
            for (const auto& trip : keptTrips) {
                st.timeSlots.push_back(trip[k]);
            }
            planned.stops.push_back(std::move(st));
        }

        // 5. TPF3 周期越界校验
        if (gameVersion == GameVersion::TransportFever3) {
            const int cycleSec = plan.tpf3CycleSec;
            for (const auto& st : planned.stops) {
                for (const auto& slot : st.timeSlots) {
                    const int arrTotal = slot.arrMin * 60 + slot.arrSec;
                    const int depTotal = slot.depMin * 60 + slot.depSec;
                    const bool badArr = (slot.arrMin < 0 || slot.arrSec < 0 || arrTotal >= cycleSec);
                    const bool badDep = (slot.depMin < 0 || slot.depSec < 0 || depTotal >= cycleSec);
                    if (badArr || badDep) {
                        const QString which = badDep
                            ? i18n::tr("出发 %1", "Departure %1").arg(formatCycleHMS(slot.depMin, slot.depSec))
                            : i18n::tr("到达 %1", "Arrival %1").arg(formatCycleHMS(slot.arrMin, slot.arrSec));
                        return fail(i18n::tr("时刻超出周期范围", "Time Out of Cycle Range"),
                                    i18n::tr("线路「%1」站点「%2」（%3）超出了当前所选周期上限（%4）。",
                                             "Line \"%1\" station \"%2\" (%3) exceeds the selected cycle limit (%4).")
                                        .arg(planned.gameLineName, st.stationName, which,
                                             formatCycleLabelFromSec(cycleSec)));
                    }
                }
            }
        }

        // 6. 既有线路与游戏内站序（及未来站台）一致性核验 + 「允许覆盖原有线路」逻辑
        if (planned.syncAction == LineSyncAction::KeepExisting && gameData.hasLineStops) {
            auto stopIt = gameData.lineStops.constFind(planned.lineId);
            if (stopIt != gameData.lineStops.constEnd()) {
                const QVector<int>& gameStops = stopIt.value();
                planned.oldGameStopIds = gameStops;
                for (int sid : gameStops) {
                    QString nm = gameStationById.value(sid);
                    if (nm.isEmpty()) nm = stationTableById.value(sid);
                    if (nm.isEmpty()) nm = QStringLiteral("ID:%1").arg(sid);
                    planned.oldGameStopNames.push_back(nm);
                }

                bool stopsMatch = (gameStops.size() == planned.stops.size());
                if (stopsMatch) {
                    for (int k = 0; k < planned.stops.size(); ++k) {
                        if (gameStops[k] != planned.stops[k].stationId) {
                            stopsMatch = false;
                            break;
                        }
                    }
                }

                bool terminalsMatch = true;
                bool checkedTerminals = false;
                QString terminalDiffDetail;
                if (stopsMatch && gameData.hasLineTerminals && gameData.lineTerminals.contains(planned.lineId)) {
                    const QVector<int>& gameTerms = gameData.lineTerminals.value(planned.lineId);
                    if (gameTerms.size() == planned.stops.size()) {
                        checkedTerminals = true;
                        for (int k = 0; k < planned.stops.size(); ++k) {
                            if (planned.stops[k].platform > 0 && gameTerms[k] > 0 &&
                                planned.stops[k].platform != gameTerms[k]) {
                                terminalsMatch = false;
                                terminalDiffDetail = i18n::tr("第 %1 站「%2」游戏内为 %3 站台，表格为 %4 站台",
                                                              "Stop #%1 \"%2\": in-game Platform %3 vs table Platform %4")
                                    .arg(k + 1)
                                    .arg(planned.stops[k].stationName)
                                    .arg(gameTerms[k])
                                    .arg(planned.stops[k].platform);
                                break;
                            }
                        }
                    }
                }
                if (stopsMatch && checkedTerminals && terminalsMatch) {
                    planned.terminalsVerifiedMatch = true;
                }

                if (!stopsMatch || !terminalsMatch) {
                    QStringList newStopNames;
                    for (const auto& s : planned.stops) {
                        newStopNames.push_back(s.platform > 0
                                                   ? i18n::tr("%1[站台%2]", "%1[P%2]").arg(s.stationName).arg(s.platform)
                                                   : s.stationName);
                    }
                    const QString reason = !stopsMatch
                        ? i18n::tr("站序与游戏存档不一致（游戏内 %1 站，表格 %2 站）",
                                   "stop sequence differs from save (%1 in-game vs %2 in table)")
                              .arg(gameStops.size()).arg(planned.stops.size())
                        : i18n::tr("站台配置与游戏存档不一致（%1）",
                                   "platform assignment differs from save (%1)").arg(terminalDiffDetail);

                    if (!cfg.allowOverwriteLine) {
                        return fail(
                            i18n::tr("线路与游戏存档不一致", "Line Mismatch with Savegame"),
                            i18n::tr("线路「%1」%2。\n\n"
                                     "• 游戏内当前站序：%3\n"
                                     "• 时刻表表格站序：%4\n\n"
                                     "若需按表格强制更改游戏内线路，请勾选「允许覆盖原有线路」；"
                                     "否则请核对游戏内线路或刷新站点/线路对照表。",
                                     "Line \"%1\": %2.\n\n"
                                     "• Current in-game stops: %3\n"
                                     "• Timetable stops: %4\n\n"
                                     "Check \"Allow Overwriting Existing Lines\" to overwrite in-game, or refresh your lookup tables.")
                                .arg(planned.gameLineName,
                                     reason,
                                     planned.oldGameStopNames.join(QStringLiteral(" → ")),
                                     newStopNames.join(QStringLiteral(" → "))));
                    }

                    planned.syncAction = LineSyncAction::OverwriteExisting;
                    planned.mismatchReason = reason;
                }
            }
        }

        plan.lines.push_back(std::move(planned));
    }

    if (progressCb) {
        progressCb(totalFiles, totalFiles, i18n::tr("校验完成", "Validation complete"));
    }

    // 7. 若为清空模式 2，统计将被清空且本次无新时刻表的线路
    if (cfg.clearMode == 2) {
        QSet<int> importedIds;
        for (const auto& ln : plan.lines) {
            if (ln.lineId >= 0) importedIds.insert(ln.lineId);
        }
        for (const auto& entry : lineTable) {
            if (!importedIds.contains(entry.id)) {
                plan.clearOnlyLineNames.push_back(entry.name);
            }
        }
    }

    plan.ok = true;
    return plan;
}

// ================= 预留：自动创建/覆盖线路 Mod 接口 =================

LineSyncStubResult dispatchReservedLineSyncHook(GameVersion gameVersion,
                                                const GameLineSyncRequest& request) {
    Q_UNUSED(gameVersion);
    LineSyncStubResult res;
    res.pendingNewLines = static_cast<int>(request.newLines.size());
    res.pendingOverwriteLines = static_cast<int>(request.overwriteLines.size());
    res.pendingPlatformUpdates = static_cast<int>(request.platformUpdates.size());

    if (request.isEmpty()) {
        res.reservedStubCalled = false;
        return res;
    }

    // TODO: 后续接入自动设置线路 Mod 协议后在此实现真实下发（新增线路、覆写站序、设置站台）
    res.reservedStubCalled = true;
    QStringList parts;
    if (res.pendingNewLines > 0) parts << i18n::tr("新增线路 %1 条", "%1 new line(s)").arg(res.pendingNewLines);
    if (res.pendingOverwriteLines > 0) parts << i18n::tr("覆盖既有线路 %1 条", "%1 overwritten line(s)").arg(res.pendingOverwriteLines);
    if (res.pendingPlatformUpdates > 0) parts << i18n::tr("既有线路站台分配 %1 条", "%1 platform update(s)").arg(res.pendingPlatformUpdates);
    res.message = i18n::tr("自动线路设置 Mod 接口当前预留，已记录待同步项（%1），暂未向游戏写入线路结构变更。",
                           "Automatic line sync interface is reserved; recorded pending items (%1) without modifying in-game line topology.")
        .arg(parts.join(i18n::tr("、", ", ")));
    return res;
}

// ================= 执行写入（TPF2 .sav.lua / TPF3 data.lua + 预留接口） =================

namespace {

std::string serializePendingLineImportsLua(const GameLineSyncRequest& req, long long revisionMs) {
    auto writeItem = [](std::ostringstream& oss,
                        const QString& actionStr,
                        const QString& keyStr,
                        const PlannedGameLineChange& ch) {
        oss << "\t\t\t{\n";
        oss << "\t\t\t\taction = \"" << escapeLuaString(actionStr.toUtf8().toStdString()) << "\",\n";
        oss << "\t\t\t\tkey = \"" << escapeLuaString(keyStr.toUtf8().toStdString()) << "\",\n";
        oss << "\t\t\t\tlineId = " << ch.lineId << ",\n";
        oss << "\t\t\t\tname = \"" << escapeLuaString(ch.lineName.toUtf8().toStdString()) << "\",\n";
        oss << "\t\t\t\treason = \"" << escapeLuaString(ch.reason.toUtf8().toStdString()) << "\",\n";
        if (!ch.oldStopNames.isEmpty()) {
            oss << "\t\t\t\toldStopNames = { ";
            for (const QString& nm : ch.oldStopNames) {
                oss << "\"" << escapeLuaString(nm.toUtf8().toStdString()) << "\", ";
            }
            oss << "},\n";
        }
        oss << "\t\t\t\tstops = {\n";
        for (const auto& s : ch.newStops) {
            oss << "\t\t\t\t\t{ name = \"" << escapeLuaString(s.stationName.toUtf8().toStdString())
                << "\", platform = " << s.platform
                << ", stationGroup = " << s.stationId << ", },\n";
        }
        oss << "\t\t\t\t},\n";
        oss << "\t\t\t},\n";
    };

    std::ostringstream oss;
    oss << "\t\tpendingImportRevision = " << revisionMs << ",\n";
    oss << "\t\tpendingImportClearedByImport = false,\n";
    oss << "\t\tpendingLineImports = {\n";
    for (const auto& ch : req.newLines) {
        writeItem(oss, QStringLiteral("create"), QStringLiteral("create:") + ch.lineName, ch);
    }
    for (const auto& ch : req.overwriteLines) {
        writeItem(oss, QStringLiteral("overwrite"),
                  QStringLiteral("overwrite:%1:%2").arg(ch.lineId).arg(ch.lineName), ch);
    }
    for (const auto& ch : req.platformUpdates) {
        writeItem(oss, QStringLiteral("platform"),
                  QStringLiteral("platform:%1:%2").arg(ch.lineId).arg(ch.lineName), ch);
    }
    oss << "\t\t},\n";
    return oss.str();
}

bool removeDirectLuaFieldInBlock(std::string& text, size_t blockOpenBrace, size_t blockCloseBrace, const std::string& fieldName) {
    bool inStr = false;
    bool esc = false;
    int depth = 0;

    for (size_t i = blockOpenBrace; i <= blockCloseBrace && i < text.size(); ++i) {
        const char ch = text[i];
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
        if (depth == 1 && i + fieldName.size() <= blockCloseBrace &&
            text.compare(i, fieldName.size(), fieldName) == 0) {
            const char prev = (i > 0) ? text[i - 1] : '\n';
            const bool prevOk = !(std::isalnum(static_cast<unsigned char>(prev)) || prev == '_');
            size_t p = i + fieldName.size();
            const bool nextOk = (p >= blockCloseBrace) ||
                                !(std::isalnum(static_cast<unsigned char>(text[p])) || text[p] == '_');
            if (!prevOk || !nextOk) continue;

            while (p < blockCloseBrace && (text[p] == ' ' || text[p] == '\t')) ++p;
            if (p >= blockCloseBrace || text[p] != '=') continue;
            ++p;
            while (p < blockCloseBrace && (text[p] == ' ' || text[p] == '\t')) ++p;
            if (p >= blockCloseBrace) return false;

            size_t fieldEnd = p;
            if (text[p] == '{') {
                const size_t closeP = findMatchingBrace(text, p);
                if (closeP == std::string::npos || closeP >= blockCloseBrace) return false;
                fieldEnd = closeP + 1;
            } else {
                while (fieldEnd < blockCloseBrace && text[fieldEnd] != ',' && text[fieldEnd] != '\n') ++fieldEnd;
                if (fieldEnd < blockCloseBrace && text[fieldEnd] == ',') ++fieldEnd;
            }
            if (fieldEnd < blockCloseBrace && text[fieldEnd] == ',') ++fieldEnd;
            while (fieldEnd < blockCloseBrace && (text[fieldEnd] == ' ' || text[fieldEnd] == '\t')) ++fieldEnd;
            if (fieldEnd < blockCloseBrace && text[fieldEnd] == '\r') ++fieldEnd;
            if (fieldEnd < blockCloseBrace && text[fieldEnd] == '\n') ++fieldEnd;

            size_t lineStart = i;
            while (lineStart > blockOpenBrace + 1 && text[lineStart - 1] != '\n') --lineStart;
            if (lineStart == blockOpenBrace + 1) lineStart = i;

            text.erase(lineStart, fieldEnd - lineStart);
            return true;
        }
    }
    return false;
}

bool injectPendingLineImportsIntoSavText(std::string& text,
                                         const GameLineSyncRequest& lineReq,
                                         QString* errorMessage) {
    const size_t modKeyPos = text.find("[\"rail_profiler.lua\"]");
    if (modKeyPos == std::string::npos) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("存档中未找到配套 Mod 数据块（rail_profiler.lua），无法写入待导入线路列表。");
        }
        return false;
    }
    const size_t openPos = text.find('{', modKeyPos);
    const size_t closePos = (openPos == std::string::npos) ? std::string::npos : findMatchingBrace(text, openPos);
    if (openPos == std::string::npos || closePos == std::string::npos) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("存档中的配套 Mod 数据块（rail_profiler.lua）格式异常。");
        }
        return false;
    }

    size_t curClose = closePos;
    auto removeAndRefresh = [&](const std::string& field) {
        if (removeDirectLuaFieldInBlock(text, openPos, curClose, field)) {
            curClose = findMatchingBrace(text, openPos);
        }
    };
    removeAndRefresh("pendingLineImports");
    removeAndRefresh("pendingImportRevision");
    removeAndRefresh("pendingImportClearedByImport");
    removeAndRefresh("pendingImportLastImportedCount");
    removeAndRefresh("pendingCreateLines");

    if (curClose == std::string::npos) {
        if (errorMessage) *errorMessage = i18n::tr("写入待导入线路时配套 Mod 数据块（rail_profiler.lua）边界异常。",
                                                   "Malformed companion mod data block (rail_profiler.lua) while writing pending lines.");
        return false;
    }

    const long long nowMs = static_cast<long long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
    std::string insertText = serializePendingLineImportsLua(lineReq, nowMs);

    size_t at = curClose;
    while (at > openPos + 1 && text[at - 1] != '\n') --at;
    if (at == openPos + 1) insertText = "\n" + insertText;
    text.insert(at, insertText);
    return true;
}

bool writeTpf2SavLuaCombined(const TimetableImportConfig& cfg,
                             const QVector<IdNameEntry>& lineTable,
                             const QVector<PlannedLineImport>& writableLines,
                             const GameLineSyncRequest& lineReq,
                             QString* outBackupPath,
                             QString* errorMessage) {
    QFile inFile(cfg.tpf2SavePath);
    if (!inFile.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("存档文件无法打开，请检查权限：%1").arg(inFile.errorString());
        }
        return false;
    }
    const QByteArray rawBytes = inFile.readAll();
    inFile.close();
    std::string text(rawBytes.constData(), static_cast<size_t>(rawBytes.size()));

    const bool needTimetableEdit = !writableLines.isEmpty() || cfg.clearMode == 2 || cfg.clearMode == 3;
    if (needTimetableEdit) {
        const bool quotedKeys = (cfg.tpf2CompatVersion == 0);

        std::unordered_set<int> toReplace;
        std::unordered_set<int> toClear;
        const bool clearAll = (cfg.clearMode == 3);
        if (cfg.clearMode == 1) {
            for (const auto& ln : writableLines) toReplace.insert(ln.lineId);
        } else if (cfg.clearMode == 2) {
            for (const auto& entry : lineTable) toClear.insert(entry.id);
        }

        std::unordered_map<int, std::string> innerBlocks;
        std::unordered_map<int, std::string> fullBlocks;
        for (const auto& ln : writableLines) {
            innerBlocks[ln.lineId] = generateTpf2LineInnerLua(ln);
            fullBlocks[ln.lineId] = generateTpf2FullLineBlockLua(ln, quotedKeys);
        }

        size_t searchStart = 0;
        const size_t guiModPos = text.find("[\"timetable_gui.lua\"]");
        if (guiModPos != std::string::npos) searchStart = guiModPos;

        const size_t pos = text.find("timetable = {", searchStart);
        if (pos == std::string::npos) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("存档中未检测到时刻表 Mod（未找到 timetable = { 数据块）。");
            }
            return false;
        }
        const size_t blockStart = pos + 12;
        const size_t blockEnd = findMatchingBrace(text, blockStart);
        if (blockEnd == std::string::npos) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("存档中的 timetable 数据块格式异常（大括号不匹配）。");
            }
            return false;
        }

        struct Entry {
            size_t entryStart = 0;
            size_t bodyStart = 0;
            size_t bodyEnd = 0;
            int lid = 0;
            bool quotedKey = false;
        };
        std::vector<Entry> entries;
        {
            size_t scan = blockStart + 1;
            int lid = 0;
            size_t es = 0, bs = 0, be = 0;
            bool quoted = false;
            while (findNextTimetableEntry(text, scan, blockEnd, lid, es, bs, be, quoted)) {
                entries.push_back(Entry{es, bs, be, lid, quoted});
                scan = be + 1;
            }
        }

        for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
            size_t bodyStart = it->bodyStart;
            size_t bodyEnd = it->bodyEnd;

            if (it->quotedKey != quotedKeys) {
                const size_t kb = it->entryStart;
                size_t ke = text.find(']', kb);
                if (ke != std::string::npos) {
                    ++ke;
                    const std::string newKey = quotedKeys
                        ? ("[\"" + std::to_string(it->lid) + "\"]")
                        : ("[" + std::to_string(it->lid) + "]");
                    const long long delta = static_cast<long long>(newKey.size()) - static_cast<long long>(ke - kb);
                    text.replace(kb, ke - kb, newKey);
                    bodyStart = static_cast<size_t>(static_cast<long long>(bodyStart) + delta);
                    bodyEnd = static_cast<size_t>(static_cast<long long>(bodyEnd) + delta);
                }
            }

            const bool needUpdate = clearAll || toClear.count(it->lid) > 0 || toReplace.count(it->lid) > 0;
            if (!needUpdate) continue;

            removeManagedLuaField(text, bodyStart, bodyEnd, "stations");
            bodyEnd = findEntryEndBrace(text, bodyStart);
            removeManagedLuaField(text, bodyStart, bodyEnd, "hasTimetable");
            bodyEnd = findEntryEndBrace(text, bodyStart);
            removeManagedLuaField(text, bodyStart, bodyEnd, "frequency");
            bodyEnd = findEntryEndBrace(text, bodyStart);
            if (bodyEnd == std::string::npos) continue;

            auto innerIt = innerBlocks.find(it->lid);
            std::string insertText = (innerIt != innerBlocks.end())
                ? innerIt->second
                : std::string("\t\t\t\thasTimetable = false,\n\t\t\t\tstations = { },\n");

            size_t at = bodyEnd;
            while (at > bodyStart && text[at - 1] != '\n') --at;
            if (at == bodyStart) insertText = "\n" + insertText;
            text.insert(at, insertText);
        }

        {
            std::unordered_set<int> existingIds;
            for (const auto& e : entries) existingIds.insert(e.lid);

            std::string newBlocks;
            for (const auto& ln : writableLines) {
                if (existingIds.count(ln.lineId) == 0) {
                    newBlocks += fullBlocks.at(ln.lineId);
                }
            }
            if (!newBlocks.empty()) {
                size_t insertPos = blockStart + 1;
                if (insertPos < text.size() && text[insertPos] == '\n') {
                    ++insertPos;
                } else {
                    text.insert(insertPos, "\n");
                    ++insertPos;
                }
                text.insert(insertPos, newBlocks);
            }
        }
    }

    if (!lineReq.isEmpty()) {
        if (!injectPendingLineImportsIntoSavText(text, lineReq, errorMessage)) {
            return false;
        }
    }

    // 生成一次时间戳备份并写回 .sav.lua
    const QFileInfo fi(cfg.tpf2SavePath);
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    const QString backupFileName = QStringLiteral("%1_%2.%3.backup")
        .arg(fi.completeBaseName(), ts, fi.suffix());
    const QString backupPath = fi.dir().filePath(backupFileName);

    if (QFile::exists(backupPath)) QFile::remove(backupPath);
    if (!QFile::copy(cfg.tpf2SavePath, backupPath)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("无法生成备份文件：%1").arg(QDir::toNativeSeparators(backupPath));
        }
        return false;
    }

    QFile outFile(cfg.tpf2SavePath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("存档文件无法保存，请检查权限或是否被其他程序占用：%1")
                .arg(outFile.errorString());
        }
        return false;
    }
    const qint64 written = outFile.write(text.data(), static_cast<qint64>(text.size()));
    outFile.close();
    if (written != static_cast<qint64>(text.size())) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("存档文件写入不完整，请从备份恢复：%1")
                .arg(QDir::toNativeSeparators(backupPath));
        }
        return false;
    }

    if (outBackupPath) *outBackupPath = backupPath;
    return true;
}

bool writeTpf3TimetableToDataLua(const TimetableImportConfig& cfg,
                                 const QVector<IdNameEntry>& lineTable,
                                 const QVector<PlannedLineImport>& writableLines,
                                 int cycleSec,
                                 QString* outDataPath,
                                 QString* errorMessage) {
    // 读取 export.lua 中的游戏内完整线路名，确保 clearLines 使用游戏全名
    GameExportSnapshot exp;
    readTpf3GameExport(tpf3BridgeFilePath(cfg.tpf3BridgeDir, QStringLiteral("export")), &exp, nullptr);
    QHash<int, QString> gameNameById;
    for (const auto& l : exp.lines) gameNameById.insert(l.id, l.name);

    const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();

    std::ostringstream oss;
    oss << "function data()\nreturn {\n";
    oss << "\trevision = " << nowMs << ",\n";
    oss << "\tforce = false,\n";
    oss << "\tcycleSec = " << cycleSec << ",\n";
    if (cfg.clearMode == 3) {
        oss << "\tclearAll = true,\n";
    } else if (cfg.clearMode == 2) {
        oss << "\tclearLines = {\n";
        for (const auto& entry : lineTable) {
            const QString fullName = gameNameById.contains(entry.id) ? gameNameById.value(entry.id) : entry.name;
            oss << "\t\t\"" << escapeLuaString(fullName.toUtf8().toStdString()) << "\",\n";
        }
        oss << "\t},\n";
    }

    oss << "\tlines = {\n";
    for (const auto& ln : writableLines) {
        const QString fullName = ln.gameLineName.isEmpty() ? ln.lineName : ln.gameLineName;
        oss << "\t\t{\n";
        oss << "\t\t\tname = \"" << escapeLuaString(fullName.toUtf8().toStdString()) << "\",\n";
        oss << "\t\t\tstops = {\n";
        for (int i = 0; i < ln.stops.size(); ++i) {
            oss << "\t\t\t\t{ index = " << (i + 1) << ", slots = {\n";
            for (const auto& slot : ln.stops[i].timeSlots) {
                oss << "\t\t\t\t\t{ arrMin = " << slot.arrMin << ", arrSec = " << slot.arrSec
                    << ", depMin = " << slot.depMin << ", depSec = " << slot.depSec << " },\n";
            }
            oss << "\t\t\t\t} },\n";
        }
        oss << "\t\t\t},\n";
        oss << "\t\t},\n";
    }
    oss << "\t},\n}\nend\n";

    QDir().mkpath(cfg.tpf3BridgeDir);
    const QString outFile = tpf3BridgeFilePath(cfg.tpf3BridgeDir, QStringLiteral("data"));
    QFile out(outFile);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("无法写入桥接数据文件：%1").arg(out.errorString());
        }
        return false;
    }
    const std::string payload = oss.str();
    const qint64 written = out.write(payload.data(), static_cast<qint64>(payload.size()));
    out.close();
    if (written != static_cast<qint64>(payload.size())) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("桥接数据文件写入不完整。");
        }
        return false;
    }

    if (outDataPath) *outDataPath = outFile;
    return true;
}

}  // namespace

TimetableWriteResult executeTimetableImportPlan(
    const TimetableImportConfig& cfg,
    const QVector<IdNameEntry>& lineTable,
    const TimetableImportPlan& plan) {

    TimetableWriteResult res;
    if (!plan.ok) {
        res.errorMessage = plan.errorMessage;
        return res;
    }

    const GameLineSyncRequest lineReq = plan.buildLineSyncRequest();

    QVector<PlannedLineImport> writableLines;
    for (const auto& ln : plan.lines) {
        if (ln.syncAction == LineSyncAction::KeepExisting && ln.lineId >= 0) {
            writableLines.push_back(ln);
        }
    }
    res.writtenTimetableLines = static_cast<int>(writableLines.size());

    if (plan.gameVersion == GameVersion::TransportFever3) {
        // TPF3 自动建线接口暂留空占位
        res.lineSyncStub = dispatchReservedLineSyncHook(plan.gameVersion, lineReq);
        if (writableLines.isEmpty() && cfg.clearMode == 1) {
            res.ok = true;
            return res;
        }
        if (!writeTpf3TimetableToDataLua(cfg, lineTable, writableLines, plan.tpf3CycleSec,
                                         &res.tpf3DataFilePath, &res.errorMessage)) {
            res.ok = false;
            return res;
        }
    } else {
        // TPF2：将时刻表写入 ["timetable_gui.lua"]，并将待新增/覆盖/改站台线路写入 ["rail_profiler.lua"].pendingLineImports
        if (writableLines.isEmpty() && cfg.clearMode == 1 && lineReq.isEmpty()) {
            res.ok = true;
            return res;
        }
        if (!writeTpf2SavLuaCombined(cfg, lineTable, writableLines, lineReq,
                                     &res.backupPath, &res.errorMessage)) {
            res.ok = false;
            return res;
        }
        if (!lineReq.isEmpty()) {
            res.lineSyncStub.reservedStubCalled = true;
            res.lineSyncStub.writtenToTpf2Save = true;
            res.lineSyncStub.pendingNewLines = static_cast<int>(lineReq.newLines.size());
            res.lineSyncStub.pendingOverwriteLines = static_cast<int>(lineReq.overwriteLines.size());
            res.lineSyncStub.pendingPlatformUpdates = static_cast<int>(lineReq.platformUpdates.size());
            QStringList parts;
            if (res.lineSyncStub.pendingNewLines > 0)
                parts << i18n::tr("新增线路 %1 条", "%1 new line(s)").arg(res.lineSyncStub.pendingNewLines);
            if (res.lineSyncStub.pendingOverwriteLines > 0)
                parts << i18n::tr("覆盖既有线路 %1 条", "%1 overwritten line(s)").arg(res.lineSyncStub.pendingOverwriteLines);
            if (res.lineSyncStub.pendingPlatformUpdates > 0)
                parts << i18n::tr("调整既有线路站台 %1 条", "%1 platform update(s)").arg(res.lineSyncStub.pendingPlatformUpdates);
            res.lineSyncStub.message = i18n::tr(
                "已将待变更线路（%1）写入存档待导入队列！\n"
                "进入游戏加载该存档后，点击底部「时刻表助手 → 线路导入」标签页即可核对路线并正式导入到游戏。",
                "Pending line changes (%1) written to the savegame import queue!\n"
                "Reload this save in-game and open \"Timetable Assistant -> Line Import\" to review and apply them.")
                .arg(parts.join(i18n::tr("、", ", ")));
        }
    }

    res.ok = true;
    return res;
}

}  // namespace tpft
