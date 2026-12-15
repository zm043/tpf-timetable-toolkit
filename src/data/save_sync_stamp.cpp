#include "data/save_sync_stamp.h"
#include "core/i18n.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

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

bool findRailProfilerBlock(const std::string& text, size_t& outOpen, size_t& outClose) {
    const size_t keyPos = text.find("[\"rail_profiler.lua\"]");
    if (keyPos == std::string::npos) return false;
    const size_t openPos = text.find('{', keyPos);
    if (openPos == std::string::npos) return false;
    const size_t closePos = findMatchingBrace(text, openPos);
    if (closePos == std::string::npos) return false;
    outOpen = openPos;
    outClose = closePos;
    return true;
}

// Finds a direct field `fieldName = <val>` at depth == 1 inside `{ ... }` [blockOpen, blockClose].
// Returns value start position (first non-space after '=') if found, else npos.
size_t findDirectFieldValuePos(const std::string& text,
                               size_t blockOpen,
                               size_t blockClose,
                               const std::string& fieldName,
                               size_t* outNamePos = nullptr) {
    bool inStr = false;
    bool esc = false;
    int depth = 0;

    for (size_t i = blockOpen; i <= blockClose && i < text.size(); ++i) {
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
        if (depth == 1 && i + fieldName.size() <= blockClose &&
            text.compare(i, fieldName.size(), fieldName) == 0) {
            const char prev = (i > 0) ? text[i - 1] : '\n';
            const bool prevOk = !(std::isalnum(static_cast<unsigned char>(prev)) || prev == '_');
            size_t p = i + fieldName.size();
            const bool nextOk = (p >= blockClose) ||
                                !(std::isalnum(static_cast<unsigned char>(text[p])) || text[p] == '_');
            if (!prevOk || !nextOk) continue;

            while (p < blockClose && (text[p] == ' ' || text[p] == '\t')) ++p;
            if (p >= blockClose || text[p] != '=') continue;
            ++p;
            while (p < blockClose && (text[p] == ' ' || text[p] == '\t')) ++p;
            if (p >= blockClose) return std::string::npos;

            if (outNamePos) *outNamePos = i;
            return p;
        }
    }
    return std::string::npos;
}

bool readDirectLongLongField(const std::string& text,
                             size_t blockOpen,
                             size_t blockClose,
                             const std::string& fieldName,
                             long long& outVal) {
    const size_t valPos = findDirectFieldValuePos(text, blockOpen, blockClose, fieldName);
    if (valPos == std::string::npos) return false;
    const char* startPtr = text.c_str() + valPos;
    char* endPtr = nullptr;
    const double d = std::strtod(startPtr, &endPtr);
    if (endPtr == startPtr) return false;
    outVal = static_cast<long long>(d);
    return true;
}

bool readDirectBoolField(const std::string& text,
                         size_t blockOpen,
                         size_t blockClose,
                         const std::string& fieldName,
                         bool& outVal) {
    const size_t valPos = findDirectFieldValuePos(text, blockOpen, blockClose, fieldName);
    if (valPos == std::string::npos) return false;
    if (valPos + 4 <= blockClose && text.compare(valPos, 4, "true") == 0) {
        outVal = true;
        return true;
    }
    if (valPos + 5 <= blockClose && text.compare(valPos, 5, "false") == 0) {
        outVal = false;
        return true;
    }
    return false;
}

bool readDirectStringField(const std::string& text,
                           size_t blockOpen,
                           size_t blockClose,
                           const std::string& fieldName,
                           QString& outVal) {
    const size_t valPos = findDirectFieldValuePos(text, blockOpen, blockClose, fieldName);
    if (valPos == std::string::npos || text[valPos] != '"') return false;
    std::string raw;
    bool esc = false;
    for (size_t i = valPos + 1; i < blockClose; ++i) {
        const char ch = text[i];
        if (esc) {
            raw.push_back(ch);
            esc = false;
        } else if (ch == '\\') {
            esc = true;
        } else if (ch == '"') {
            outVal = QString::fromUtf8(raw.data(), static_cast<int>(raw.size()));
            return true;
        } else {
            raw.push_back(ch);
        }
    }
    return false;
}

// Counts top-level entries inside a Lua table `{ ... }` (supports both array subtables and keyed entries).
int countDirectTableEntries(const std::string& text, size_t tblOpen, size_t tblClose) {
    int count = 0;
    bool inStr = false;
    bool esc = false;
    int depth = 0;
    bool hasTokenInItem = false;

    for (size_t i = tblOpen + 1; i < tblClose && i < text.size(); ++i) {
        const char ch = text[i];
        if (inStr) {
            if (esc) esc = false;
            else if (ch == '\\') esc = true;
            else if (ch == '"') inStr = false;
            continue;
        }
        if (ch == '"') {
            inStr = true;
            if (depth == 0) hasTokenInItem = true;
            continue;
        }
        if (ch == '{') {
            if (depth == 0) hasTokenInItem = true;
            ++depth;
            continue;
        }
        if (ch == '}') {
            if (depth > 0) --depth;
            continue;
        }
        if (depth == 0) {
            if (ch == ',' || ch == ';') {
                if (hasTokenInItem) {
                    ++count;
                    hasTokenInItem = false;
                }
            } else if (!std::isspace(static_cast<unsigned char>(ch))) {
                hasTokenInItem = true;
            }
        }
    }
    if (hasTokenInItem) ++count;
    return count;
}

bool removeDirectLuaField(std::string& text,
                          size_t blockOpen,
                          size_t blockClose,
                          const std::string& fieldName) {
    size_t namePos = std::string::npos;
    const size_t valPos = findDirectFieldValuePos(text, blockOpen, blockClose, fieldName, &namePos);
    if (valPos == std::string::npos || namePos == std::string::npos) return false;

    size_t fieldEnd = valPos;
    if (text[valPos] == '{') {
        const size_t closeP = findMatchingBrace(text, valPos);
        if (closeP == std::string::npos || closeP >= blockClose) return false;
        fieldEnd = closeP + 1;
    } else if (text[valPos] == '"') {
        size_t j = valPos + 1;
        bool esc = false;
        while (j < blockClose) {
            if (esc) {
                esc = false;
            } else if (text[j] == '\\') {
                esc = true;
            } else if (text[j] == '"') {
                fieldEnd = j + 1;
                break;
            }
            ++j;
        }
    } else {
        while (fieldEnd < blockClose && text[fieldEnd] != ',' && text[fieldEnd] != '\n' && text[fieldEnd] != '\r') {
            ++fieldEnd;
        }
    }

    if (fieldEnd < blockClose && text[fieldEnd] == ',') ++fieldEnd;
    while (fieldEnd < blockClose && (text[fieldEnd] == ' ' || text[fieldEnd] == '\t')) ++fieldEnd;
    if (fieldEnd < blockClose && text[fieldEnd] == '\r') ++fieldEnd;
    if (fieldEnd < blockClose && text[fieldEnd] == '\n') ++fieldEnd;

    size_t lineStart = namePos;
    while (lineStart > blockOpen + 1 && text[lineStart - 1] != '\n') --lineStart;
    if (lineStart == blockOpen + 1) lineStart = namePos;

    text.erase(lineStart, fieldEnd - lineStart);
    return true;
}

void insertBeforeClosingBrace(std::string& text, size_t blockOpen, size_t blockClose, std::string payload) {
    size_t at = blockClose;
    while (at > blockOpen + 1 && text[at - 1] != '\n') --at;
    if (at == blockOpen + 1) {
        payload = "\n" + payload;
    }
    text.insert(at, payload);
}

std::vector<std::pair<size_t, size_t>> findDirectArraySubTables(const std::string& text,
                                                                size_t arrOpen,
                                                                size_t arrClose) {
    std::vector<std::pair<size_t, size_t>> items;
    bool inStr = false;
    bool esc = false;
    int depth = 0;

    for (size_t i = arrOpen; i <= arrClose && i < text.size(); ++i) {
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
            if (depth == 1) {
                const size_t closePos = findMatchingBrace(text, i);
                if (closePos != std::string::npos && closePos < arrClose) {
                    items.emplace_back(i, closePos);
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

bool readFileText(const QString& path, std::string& outText, QString* errorMessage) {
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        if (errorMessage) *errorMessage = i18n::tr("存档文件不存在：%1", "Save file does not exist: %1").arg(path);
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorMessage) *errorMessage = i18n::tr("无法读取存档文件：%1", "Unable to read save file: %1").arg(f.errorString());
        return false;
    }
    const QByteArray bytes = f.readAll();
    f.close();
    outText.assign(bytes.constData(), static_cast<size_t>(bytes.size()));
    return true;
}

bool writeFileTextAtomic(const QString& path, const std::string& text, QString* errorMessage) {
    QSaveFile sf(path);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorMessage) *errorMessage = i18n::tr("无法写入存档同步标记：%1", "Unable to write save sync stamp: %1").arg(sf.errorString());
        return false;
    }
    const qint64 written = sf.write(text.data(), static_cast<qint64>(text.size()));
    if (written != static_cast<qint64>(text.size()) || !sf.commit()) {
        if (errorMessage) *errorMessage = i18n::tr("提交存档同步标记失败：%1", "Failed to commit save sync stamp: %1").arg(sf.errorString());
        return false;
    }
    return true;
}

std::string currentStampUtf8() {
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")).toUtf8().toStdString();
}

}  // namespace

SaveCacheStatus inspectSaveCacheStatus(const QString& savLuaPath) {
    SaveCacheStatus st;
    if (savLuaPath.isEmpty() || !QFileInfo::exists(savLuaPath)) {
        st.errorMessage = i18n::tr("存档文件不存在", "Save file does not exist");
        return st;
    }

    QFileInfo fi(savLuaPath);
    st.fileSizeBytes = fi.size();

    std::string text;
    if (!readFileText(savLuaPath, text, &st.errorMessage)) {
        return st;
    }
    st.valid = true;

    size_t modOpen = 0, modClose = 0;
    if (!findRailProfilerBlock(text, modOpen, modClose)) {
        st.hasModBlock = false;
        return st;
    }
    st.hasModBlock = true;

    // 1. Trajectory sessions
    readDirectStringField(text, modOpen, modClose, "lastSessionsClearedAt", st.lastSessionsClearedAt);
    const size_t sessPos = findDirectFieldValuePos(text, modOpen, modClose, "sessions");
    if (sessPos != std::string::npos && text[sessPos] == '{') {
        const size_t sessClose = findMatchingBrace(text, sessPos);
        if (sessClose != std::string::npos && sessClose <= modClose) {
            const auto ranges = findDirectArraySubTables(text, sessPos, sessClose);
            st.sessionCount = static_cast<int>(ranges.size());
            int idx1 = 0;
            for (const auto& r : ranges) {
                ++idx1;
                bool isSynced = false;
                if (readDirectBoolField(text, r.first, r.second, "synced", isSynced) && isSynced) {
                    ++st.syncedSessionCount;
                    st.syncedSessionIndices.insert(idx1);
                } else {
                    ++st.unsyncedSessionCount;
                }
            }
        }
    }

    // 2. Stations & lines
    const size_t stPos = findDirectFieldValuePos(text, modOpen, modClose, "stations");
    if (stPos != std::string::npos && text[stPos] == '{') {
        const size_t stClose = findMatchingBrace(text, stPos);
        if (stClose != std::string::npos && stClose <= modClose) {
            st.stationCount = countDirectTableEntries(text, stPos, stClose);
        }
    }
    const size_t lnPos = findDirectFieldValuePos(text, modOpen, modClose, "lines");
    if (lnPos != std::string::npos && text[lnPos] == '{') {
        const size_t lnClose = findMatchingBrace(text, lnPos);
        if (lnClose != std::string::npos && lnClose <= modClose) {
            st.lineCount = countDirectTableEntries(text, lnPos, lnClose);
        }
    }
    long long slGen = 0, stSyncedGen = 0, lnSyncedGen = 0;
    readDirectLongLongField(text, modOpen, modClose, "stationsLinesGen", slGen);
    readDirectLongLongField(text, modOpen, modClose, "stationsSyncedGen", stSyncedGen);
    readDirectLongLongField(text, modOpen, modClose, "linesSyncedGen", lnSyncedGen);
    if (st.stationCount > 0 || st.lineCount > 0) {
        const bool stOk = (st.stationCount == 0) || (slGen > 0 && stSyncedGen == slGen);
        const bool lnOk = (st.lineCount == 0) || (slGen > 0 && lnSyncedGen == slGen);
        st.stationsLinesSynced = stOk && lnOk;
    }

    // 3. Station yard structures
    readDirectStringField(text, modOpen, modClose, "lastYardClearedAt", st.lastYardClearedAt);
    const size_t ssPos = findDirectFieldValuePos(text, modOpen, modClose, "stationStructures");
    if (ssPos != std::string::npos && text[ssPos] == '{') {
        const size_t ssClose = findMatchingBrace(text, ssPos);
        if (ssClose != std::string::npos && ssClose <= modClose) {
            const size_t yStPos = findDirectFieldValuePos(text, ssPos, ssClose, "stations");
            if (yStPos != std::string::npos && text[yStPos] == '{') {
                const size_t yStClose = findMatchingBrace(text, yStPos);
                if (yStClose != std::string::npos && yStClose <= ssClose) {
                    st.yardStationCount = countDirectTableEntries(text, yStPos, yStClose);
                }
            }
        }
    }
    long long yGen = 0, ySyncedGen = 0;
    readDirectLongLongField(text, modOpen, modClose, "stationStructuresGen", yGen);
    readDirectLongLongField(text, modOpen, modClose, "stationStructuresSyncedGen", ySyncedGen);
    if (st.yardStationCount > 0) {
        st.yardSynced = (yGen > 0 && ySyncedGen == yGen);
    }

    // 4. Pending line imports
    const size_t pendPos = findDirectFieldValuePos(text, modOpen, modClose, "pendingLineImports");
    if (pendPos != std::string::npos && text[pendPos] == '{') {
        const size_t pendClose = findMatchingBrace(text, pendPos);
        if (pendClose != std::string::npos && pendClose <= modClose) {
            st.pendingImportCount = static_cast<int>(findDirectArraySubTables(text, pendPos, pendClose).size());
        }
    }

    return st;
}

bool stampSaveSessionsSynced(const QString& savLuaPath,
                             const QSet<int>& sessionIndices1Based,
                             QString* errorMessage) {
    if (sessionIndices1Based.isEmpty()) return true;

    std::string text;
    if (!readFileText(savLuaPath, text, errorMessage)) return false;

    size_t modOpen = 0, modClose = 0;
    if (!findRailProfilerBlock(text, modOpen, modClose)) {
        if (errorMessage) *errorMessage = i18n::tr("存档中未找到配套 Mod 数据（rail_profiler.lua），请确认已在游戏内启用配套 Mod 并保存过一次存档。", "Companion mod data (rail_profiler.lua) was not found in the save. Enable the companion mod in-game and save once.");
        return false;
    }

    const size_t sessValPos = findDirectFieldValuePos(text, modOpen, modClose, "sessions");
    if (sessValPos == std::string::npos || text[sessValPos] != '{') {
        return false;
    }
    const size_t sessClose = findMatchingBrace(text, sessValPos);
    if (sessClose == std::string::npos || sessClose > modClose) return false;

    const auto sessionRanges = findDirectArraySubTables(text, sessValPos, sessClose);
    if (sessionRanges.empty()) return false;

    const std::string ts = currentStampUtf8();
    bool modified = false;

    // Modify from back to front so earlier byte offsets remain valid
    for (int idx = static_cast<int>(sessionRanges.size()); idx >= 1; --idx) {
        if (!sessionIndices1Based.contains(idx)) continue;
        const size_t sOpen = sessionRanges[static_cast<size_t>(idx - 1)].first;
        size_t sClose = sessionRanges[static_cast<size_t>(idx - 1)].second;

        if (removeDirectLuaField(text, sOpen, sClose, "synced")) {
            sClose = findMatchingBrace(text, sOpen);
        }
        if (sClose != std::string::npos && removeDirectLuaField(text, sOpen, sClose, "syncedAt")) {
            sClose = findMatchingBrace(text, sOpen);
        }
        if (sClose == std::string::npos) continue;

        const std::string insert =
            "\t\t\t\tsynced = true,\n"
            "\t\t\t\tsyncedAt = \"" + ts + "\",\n";
        insertBeforeClosingBrace(text, sOpen, sClose, insert);
        modified = true;
    }

    if (!modified) return true;
    return writeFileTextAtomic(savLuaPath, text, errorMessage);
}

bool unstampSaveSessionsSynced(const QString& savLuaPath,
                               const QSet<int>& sessionIndices1Based,
                               QString* errorMessage) {
    if (sessionIndices1Based.isEmpty()) return true;

    std::string text;
    if (!readFileText(savLuaPath, text, errorMessage)) return false;

    size_t modOpen = 0, modClose = 0;
    if (!findRailProfilerBlock(text, modOpen, modClose)) {
        return false;
    }

    const size_t sessValPos = findDirectFieldValuePos(text, modOpen, modClose, "sessions");
    if (sessValPos == std::string::npos || text[sessValPos] != '{') {
        return false;
    }
    const size_t sessClose = findMatchingBrace(text, sessValPos);
    if (sessClose == std::string::npos || sessClose > modClose) return false;

    const auto sessionRanges = findDirectArraySubTables(text, sessValPos, sessClose);
    if (sessionRanges.empty()) return false;

    bool modified = false;
    for (int idx = static_cast<int>(sessionRanges.size()); idx >= 1; --idx) {
        if (!sessionIndices1Based.contains(idx)) continue;
        const size_t sOpen = sessionRanges[static_cast<size_t>(idx - 1)].first;
        size_t sClose = sessionRanges[static_cast<size_t>(idx - 1)].second;

        bool removedAny = false;
        if (removeDirectLuaField(text, sOpen, sClose, "synced")) {
            removedAny = true;
            sClose = findMatchingBrace(text, sOpen);
        }
        if (sClose != std::string::npos && removeDirectLuaField(text, sOpen, sClose, "syncedAt")) {
            removedAny = true;
            sClose = findMatchingBrace(text, sOpen);
        }
        if (!removedAny || sClose == std::string::npos) continue;

        const std::string insert = "\t\t\t\tsynced = false,\n";
        insertBeforeClosingBrace(text, sOpen, sClose, insert);
        modified = true;
    }

    if (!modified) return true;
    return writeFileTextAtomic(savLuaPath, text, errorMessage);
}

bool stampSaveStationsLinesSynced(const QString& savLuaPath,
                                  bool markStations,
                                  bool markLines,
                                  QString* errorMessage) {
    if (!markStations && !markLines) return true;

    std::string text;
    if (!readFileText(savLuaPath, text, errorMessage)) return false;

    size_t modOpen = 0, modClose = 0;
    if (!findRailProfilerBlock(text, modOpen, modClose)) {
        if (errorMessage) *errorMessage = i18n::tr("存档中未找到配套 Mod 数据（rail_profiler.lua），请确认已在游戏内启用配套 Mod 并保存过一次存档。", "Companion mod data (rail_profiler.lua) was not found in the save. Enable the companion mod in-game and save once.");
        return false;
    }

    long long gen = 0;
    const bool hasGen = readDirectLongLongField(text, modOpen, modClose, "stationsLinesGen", gen) && gen > 0;
    if (!hasGen) gen = 1;

    size_t curClose = modClose;
    auto removeField = [&](const std::string& f) {
        if (removeDirectLuaField(text, modOpen, curClose, f)) {
            curClose = findMatchingBrace(text, modOpen);
        }
    };

    if (!hasGen) removeField("stationsLinesGen");
    if (markStations) {
        removeField("stationsSyncedGen");
        removeField("stationsSyncedAt");
    }
    if (markLines) {
        removeField("linesSyncedGen");
        removeField("linesSyncedAt");
    }
    if (curClose == std::string::npos) return false;

    const std::string ts = currentStampUtf8();
    std::string payload;
    if (!hasGen) {
        payload += "\t\tstationsLinesGen = " + std::to_string(gen) + ",\n";
    }
    if (markStations) {
        payload += "\t\tstationsSyncedGen = " + std::to_string(gen) + ",\n";
        payload += "\t\tstationsSyncedAt = \"" + ts + "\",\n";
    }
    if (markLines) {
        payload += "\t\tlinesSyncedGen = " + std::to_string(gen) + ",\n";
        payload += "\t\tlinesSyncedAt = \"" + ts + "\",\n";
    }

    insertBeforeClosingBrace(text, modOpen, curClose, payload);
    return writeFileTextAtomic(savLuaPath, text, errorMessage);
}

bool stampSaveStationStructuresSynced(const QString& savLuaPath, QString* errorMessage) {
    std::string text;
    if (!readFileText(savLuaPath, text, errorMessage)) return false;

    size_t modOpen = 0, modClose = 0;
    if (!findRailProfilerBlock(text, modOpen, modClose)) {
        if (errorMessage) *errorMessage = i18n::tr("存档中未找到配套 Mod 数据（rail_profiler.lua），请确认已在游戏内启用配套 Mod 并保存过一次存档。", "Companion mod data (rail_profiler.lua) was not found in the save. Enable the companion mod in-game and save once.");
        return false;
    }

    long long gen = 0;
    const bool hasGen = readDirectLongLongField(text, modOpen, modClose, "stationStructuresGen", gen) && gen > 0;
    if (!hasGen) gen = 1;

    size_t curClose = modClose;
    auto removeField = [&](const std::string& f) {
        if (removeDirectLuaField(text, modOpen, curClose, f)) {
            curClose = findMatchingBrace(text, modOpen);
        }
    };

    if (!hasGen) removeField("stationStructuresGen");
    removeField("stationStructuresSyncedGen");
    removeField("stationStructuresSyncedAt");
    if (curClose == std::string::npos) return false;

    const std::string ts = currentStampUtf8();
    std::string payload;
    if (!hasGen) {
        payload += "\t\tstationStructuresGen = " + std::to_string(gen) + ",\n";
    }
    payload += "\t\tstationStructuresSyncedGen = " + std::to_string(gen) + ",\n";
    payload += "\t\tstationStructuresSyncedAt = \"" + ts + "\",\n";

    insertBeforeClosingBrace(text, modOpen, curClose, payload);
    return writeFileTextAtomic(savLuaPath, text, errorMessage);
}

bool clearSaveSyncedSessions(const QString& savLuaPath,
                             const QSet<int>& sessionIndices1Based,
                             int* outRemovedCount,
                             int* outRemainingCount,
                             QString* errorMessage) {
    if (outRemovedCount) *outRemovedCount = 0;
    if (outRemainingCount) *outRemainingCount = 0;
    if (sessionIndices1Based.isEmpty()) return true;

    std::string text;
    if (!readFileText(savLuaPath, text, errorMessage)) return false;

    size_t modOpen = 0, modClose = 0;
    if (!findRailProfilerBlock(text, modOpen, modClose)) {
        if (errorMessage) *errorMessage = i18n::tr("存档中未找到配套 Mod 数据（rail_profiler.lua），请确认已在游戏内启用配套 Mod 并保存过一次存档。", "Companion mod data (rail_profiler.lua) was not found in the save. Enable the companion mod in-game and save once.");
        return false;
    }

    const size_t sessValPos = findDirectFieldValuePos(text, modOpen, modClose, "sessions");
    if (sessValPos == std::string::npos || text[sessValPos] != '{') {
        return true;
    }
    const size_t sessClose = findMatchingBrace(text, sessValPos);
    if (sessClose == std::string::npos || sessClose > modClose) return false;

    const auto sessionRanges = findDirectArraySubTables(text, sessValPos, sessClose);
    if (sessionRanges.empty()) return true;

    std::vector<std::string> kept;
    kept.reserve(sessionRanges.size());
    int removedCount = 0;
    for (int idx = 1; idx <= static_cast<int>(sessionRanges.size()); ++idx) {
        if (sessionIndices1Based.contains(idx)) {
            ++removedCount;
        } else {
            const auto& r = sessionRanges[static_cast<size_t>(idx - 1)];
            kept.push_back(text.substr(r.first, r.second - r.first + 1));
        }
    }

    if (outRemovedCount) *outRemovedCount = removedCount;
    if (outRemainingCount) *outRemainingCount = static_cast<int>(kept.size());
    if (removedCount == 0) return true;

    std::string replacement;
    if (kept.empty()) {
        replacement = "{ }";
    } else {
        replacement = "{\n";
        for (const std::string& item : kept) {
            replacement += "\t\t\t";
            replacement += item;
            replacement += ",\n";
        }
        replacement += "\t\t}";
    }

    text.replace(sessValPos, sessClose - sessValPos + 1, replacement);

    size_t curClose = findMatchingBrace(text, modOpen);
    if (curClose == std::string::npos) return false;

    long long rev = 0;
    readDirectLongLongField(text, modOpen, curClose, "cacheMetaRev", rev);
    if (rev < 0) rev = 0;

    auto removeField = [&](const std::string& f) {
        if (removeDirectLuaField(text, modOpen, curClose, f)) {
            curClose = findMatchingBrace(text, modOpen);
        }
    };
    removeField("cacheMetaRev");
    removeField("lastSessionsClearedAt");
    if (curClose == std::string::npos) return false;

    const std::string ts = currentStampUtf8();
    const std::string payload =
        "\t\tcacheMetaRev = " + std::to_string(rev + 1) + ",\n"
        "\t\tlastSessionsClearedAt = \"" + ts + "\",\n";
    insertBeforeClosingBrace(text, modOpen, curClose, payload);

    return writeFileTextAtomic(savLuaPath, text, errorMessage);
}

bool clearSaveAllSessions(const QString& savLuaPath,
                          int* outRemovedCount,
                          QString* errorMessage) {
    if (outRemovedCount) *outRemovedCount = 0;
    const SaveCacheStatus st = inspectSaveCacheStatus(savLuaPath);
    if (!st.valid) {
        if (errorMessage) *errorMessage = st.errorMessage;
        return false;
    }
    if (!st.hasModBlock || st.sessionCount == 0) {
        return true;
    }
    QSet<int> allIdx;
    for (int i = 1; i <= st.sessionCount; ++i) {
        allIdx.insert(i);
    }
    int rem = 0;
    return clearSaveSyncedSessions(savLuaPath, allIdx, outRemovedCount, &rem, errorMessage);
}

bool clearSaveStationStructures(const QString& savLuaPath, QString* errorMessage) {
    std::string text;
    if (!readFileText(savLuaPath, text, errorMessage)) return false;

    size_t modOpen = 0, modClose = 0;
    if (!findRailProfilerBlock(text, modOpen, modClose)) {
        if (errorMessage) *errorMessage = i18n::tr("存档中未找到配套 Mod 数据（rail_profiler.lua），请确认已在游戏内启用配套 Mod 并保存过一次存档。", "Companion mod data (rail_profiler.lua) was not found in the save. Enable the companion mod in-game and save once.");
        return false;
    }

    long long radiusM = 600;
    const size_t ssValPos = findDirectFieldValuePos(text, modOpen, modClose, "stationStructures");
    if (ssValPos != std::string::npos && text[ssValPos] == '{') {
        const size_t ssClose = findMatchingBrace(text, ssValPos);
        if (ssClose == std::string::npos || ssClose > modClose) return false;
        long long parsedRadius = 600;
        if (readDirectLongLongField(text, ssValPos, ssClose, "throatRadiusM", parsedRadius) &&
            parsedRadius >= 150 && parsedRadius <= 1500) {
            radiusM = parsedRadius;
        }
        const std::string emptyStruct =
            "{\n"
            "\t\t\tversion = 2,\n"
            "\t\t\tthroatRadiusM = " + std::to_string(radiusM) + ",\n"
            "\t\t\tstations = { },\n"
            "\t\t}";
        text.replace(ssValPos, ssClose - ssValPos + 1, emptyStruct);
    }

    size_t curClose = findMatchingBrace(text, modOpen);
    if (curClose == std::string::npos) return false;

    long long rev = 0;
    readDirectLongLongField(text, modOpen, curClose, "cacheMetaRev", rev);
    if (rev < 0) rev = 0;

    auto removeField = [&](const std::string& f) {
        if (removeDirectLuaField(text, modOpen, curClose, f)) {
            curClose = findMatchingBrace(text, modOpen);
        }
    };
    removeField("cacheMetaRev");
    removeField("stationStructuresGen");
    removeField("stationStructuresSyncedGen");
    removeField("stationStructuresSyncedAt");
    removeField("lastYardClearedAt");
    if (curClose == std::string::npos) return false;

    const std::string ts = currentStampUtf8();
    const std::string payload =
        "\t\tcacheMetaRev = " + std::to_string(rev + 1) + ",\n"
        "\t\tstationStructuresGen = 0,\n"
        "\t\tstationStructuresSyncedGen = 0,\n"
        "\t\tstationStructuresSyncedAt = \"\",\n"
        "\t\tlastYardClearedAt = \"" + ts + "\",\n";
    insertBeforeClosingBrace(text, modOpen, curClose, payload);

    return writeFileTextAtomic(savLuaPath, text, errorMessage);
}

}  // namespace tpft
