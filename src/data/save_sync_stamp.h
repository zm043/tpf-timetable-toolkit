#ifndef TPF_TIMETABLE_TOOLKIT_SAVE_SYNC_STAMP_H
#define TPF_TIMETABLE_TOOLKIT_SAVE_SYNC_STAMP_H

#include <QSet>
#include <QString>

namespace tpft {

struct SaveCacheStatus {
    bool valid = false;
    bool hasModBlock = false;
    qint64 fileSizeBytes = 0;

    int sessionCount = 0;
    int syncedSessionCount = 0;
    int unsyncedSessionCount = 0;
    QSet<int> syncedSessionIndices;
    QString lastSessionsClearedAt;

    int stationCount = 0;
    int lineCount = 0;
    bool stationsLinesSynced = false;

    int yardStationCount = 0;
    bool yardSynced = false;
    QString lastYardClearedAt;

    int pendingImportCount = 0;
    QString errorMessage;
};

// Lightweight inspection of the 4 cache blocks inside ["rail_profiler.lua"] without parsing CSV bodies.
SaveCacheStatus inspectSaveCacheStatus(const QString& savLuaPath);

// Atomically stamps selected 1-based recording sessions inside ["rail_profiler.lua"].sessions
// with `synced = true` and `syncedAt = "YYYY-MM-DD HH:mm:ss"`.
// Returns false gracefully (without modifying the file) if ["rail_profiler.lua"] is absent.
bool stampSaveSessionsSynced(const QString& savLuaPath,
                             const QSet<int>& sessionIndices1Based,
                             QString* errorMessage = nullptr);

// Atomically clears the synced stamp (`synced = false`) for selected 1-based recording sessions
// (e.g., after restoring an older .tpft snapshot that no longer contains those imported tracks).
bool unstampSaveSessionsSynced(const QString& savLuaPath,
                               const QSet<int>& sessionIndices1Based,
                               QString* errorMessage = nullptr);

// Atomically stamps Cache 2 (stations and/or lines) inside ["rail_profiler.lua"] as synced
// against the current `stationsLinesGen` (initializes `stationsLinesGen = 1` for legacy saves).
bool stampSaveStationsLinesSynced(const QString& savLuaPath,
                                  bool markStations,
                                  bool markLines,
                                  QString* errorMessage = nullptr);

// Atomically stamps Cache 3 (stationStructures) inside ["rail_profiler.lua"] as synced
// against the current `stationStructuresGen` (initializes `stationStructuresGen = 1` for legacy saves).
bool stampSaveStationStructuresSynced(const QString& savLuaPath,
                                      QString* errorMessage = nullptr);

// Atomically removes the specified 1-based recording sessions from ["rail_profiler.lua"].sessions
// after they have been safely persisted into .tpft, leaving any unsynced sessions intact.
// Records `lastSessionsClearedAt` and bumps `cacheMetaRev` when at least one session is removed.
bool clearSaveSyncedSessions(const QString& savLuaPath,
                             const QSet<int>& sessionIndices1Based,
                             int* outRemovedCount = nullptr,
                             int* outRemainingCount = nullptr,
                             QString* errorMessage = nullptr);

// Atomically removes ALL recording sessions from ["rail_profiler.lua"].sessions (explicit user action).
bool clearSaveAllSessions(const QString& savLuaPath,
                          int* outRemovedCount = nullptr,
                          QString* errorMessage = nullptr);

// Atomically clears ["rail_profiler.lua"].stationStructures.stations (replacing with empty table while
// preserving `throatRadiusM`), resets `stationStructuresGen = 0`, records `lastYardClearedAt`,
// and bumps `cacheMetaRev`.
bool clearSaveStationStructures(const QString& savLuaPath,
                                QString* errorMessage = nullptr);

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_SAVE_SYNC_STAMP_H
