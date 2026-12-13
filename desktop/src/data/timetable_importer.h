#ifndef TPF_TIMETABLE_TOOLKIT_TIMETABLE_IMPORTER_H
#define TPF_TIMETABLE_TOOLKIT_TIMETABLE_IMPORTER_H

#include "project/project_config.h"

#include <QHash>
#include <QJsonObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>
#include <functional>

namespace tpft {

inline constexpr const char* kTpf3BridgeDirName = "towns_industries";
inline constexpr const char* kTpf3BridgePrefix = "tpf3_timetable_bridge_";
inline constexpr const char* kTpf3WorkPrefix = "tpf3_timetable";

struct TimetableImportConfig {
    QString workDir;             // 时刻表工作文件夹（存放 _station/_line/_list 及各时刻表文件）
    QString tpf2SavePath;        // 狂热运输 2 目标存档 .sav.lua 路径
    int tpf2CompatVersion = 0;   // 0=时刻表&运行图 / 时刻表 1.2 (["id"]), 1=时刻表 1.3-1.5 ([id])

    QString tpf3BridgeDir;       // 狂热运输 3 桥接目录 (.../3493540/local/towns_industries)
    QString tpf3SteamUser;       // 狂热运输 3 当前 Steam 账号目录名
    int tpf3CycleIndex = 0;      // 0..5 -> 1/2/3/6/12/24 小时

    bool useXlsx = true;         // true=XLSX, false=CSV-UTF8
    int clearMode = 1;           // 1=仅覆盖, 2=按线路表清空后导入, 3=全部清空后导入
    bool ignoreLastRow = false;  // 忽略每张时刻表的最后一行数据
    bool stackTimetables = false;// 时刻表堆叠（同表内重复站序拆分）
    bool skipZeroStop = false;   // 跳过停站时间为 0 的站点

    // 游戏内线路同步策略（新业务逻辑）
    bool allowAddLine = false;       // 允许添加线路（新线路自动添加到游戏，否则报错）
    bool allowOverwriteLine = false; // 允许覆盖原有线路（内外不一致强制覆盖，否则报错）

    // 站点/线路对照表录入选项
    bool stationAppendMode = false;  // false=覆盖, true=仅添加
    bool lineAppendMode = false;     // false=覆盖, true=仅添加
    bool truncateLineName = false;   // 线路名截断开关
    char truncateChar = '/';         // 线路名截断字符
    bool warnClearMode2 = true;      // 清空模式 2 二次警示确认

    QJsonObject toJson() const;
    static TimetableImportConfig fromJson(const QJsonObject& obj, const ProjectConfig& projectCfg);
};

struct IdNameEntry {
    QString name;
    int id = 0;
};

struct ArrDepSlot {
    int arrMin = 0;
    int arrSec = 0;
    int depMin = 0;
    int depSec = 0;
};

struct SheetSourceRef {
    QString filePath;
    QString sheetName;  // CSV 为空
};

struct GameExportSnapshot {
    bool ok = false;
    QString sourceLabel;                      // "rail_profiler.lua" / "timetable_idget.lua" / "tpf3_export"
    QVector<IdNameEntry> stations;
    QVector<IdNameEntry> lines;
    QHash<int, QVector<int>> lineStops;       // lineId -> ordered stationGroupId list
    QHash<int, QVector<int>> lineTerminals;   // 预留：未来 Mod 导出站台后自动参与比对 (1-based)
    bool hasLineStops = false;
    bool hasLineTerminals = false;
    int cycleSec = 0;                         // TPF3 原存档周期（秒）
    QString saveId;                           // TPF3 存档名
};

struct Tpf3BridgeCandidate {
    QString account;
    QString path;
};

struct Tpf3ProbeResult {
    bool ok = false;
    QString token;
    QString saveId;
    int cycleSec = 0;
    QString applyReceipt;
};

enum class LineSyncAction {
    KeepExisting,       // 既有线路且与游戏内一致（正常写入时刻表）
    CreateNew,          // 游戏中不存在的新线路（allowAddLine == true）
    OverwriteExisting,  // 既有线路内外不一致（allowOverwriteLine == true）
};

struct PlannedStop {
    int stationId = 0;
    QString stationName;
    int platform = 0;               // 第 5 列站台（0=未指定，>=1 为 1-based 站台编号）
    QVector<ArrDepSlot> timeSlots;  // 每组车次在此站的到发时刻
};

struct PlannedLineImport {
    QString lineName;               // 列表/表格中的线路名称
    QString gameLineName;           // 游戏内完整名称（TPF3 写入时以游戏内名称为准；新增线路时同 lineName）
    int lineId = -1;                // 既有线路 ID；新增线路为 -1
    LineSyncAction syncAction = LineSyncAction::KeepExisting;
    QString mismatchReason;         // OverwriteExisting 时的不一致原因描述
    QVector<int> oldGameStopIds;    // 游戏内原站序 ID（若可读）
    QStringList oldGameStopNames;   // 游戏内原站序名称（用于确认对话框对比展示）
    QVector<PlannedStop> stops;
    QVector<SheetSourceRef> sources;
    int rawGroupCount = 0;          // 去重前组数
    int finalGroupCount = 0;        // 去重后组数
    bool hadNearDuplicates = false; // 是否存在 <5s 相近/重复组
    bool hasAnyPlatform = false;    // 第 5 列是否至少指定了一个站台
    bool terminalsVerifiedMatch = false; // 游戏导出含 terminals 且所有已指定站台均已匹配
};

// 预留：自动创建/覆盖游戏内线路及设置站台的请求载荷（后续接入 Mod 时直接使用）
struct PlannedGameLineChange {
    LineSyncAction action = LineSyncAction::KeepExisting;
    int lineId = -1;
    QString lineName;
    QString reason;
    QVector<int> oldStopIds;
    QStringList oldStopNames;
    QVector<PlannedStop> newStops;
};

struct GameLineSyncRequest {
    QVector<PlannedGameLineChange> newLines;
    QVector<PlannedGameLineChange> overwriteLines;
    QVector<PlannedGameLineChange> platformUpdates;  // 既有线路站序一致但第 5 列指定了站台

    bool isEmpty() const {
        return newLines.isEmpty() && overwriteLines.isEmpty() && platformUpdates.isEmpty();
    }
};

struct LineSyncStubResult {
    bool reservedStubCalled = false;
    bool writtenToTpf2Save = false;
    int pendingNewLines = 0;
    int pendingOverwriteLines = 0;
    int pendingPlatformUpdates = 0;
    QString message;
};

struct TimetableImportPlan {
    bool ok = false;
    QString errorTitle;
    QString errorMessage;

    GameVersion gameVersion = GameVersion::TransportFever2;
    QString targetDisplayName;          // 目标存档名 / TPF3 当前存档名
    int clearMode = 1;
    int tpf3CycleSec = 3600;
    bool gameHadLineStops = false;

    QVector<PlannedLineImport> lines;
    QStringList clearOnlyLineNames;     // clearMode==2 时仅清空且无新时刻表的线路
    QStringList warnings;
    bool anyNearDuplicates = false;

    bool hasLineStructureChanges() const;
    bool hasAnyPlatformAssignments() const;
    GameLineSyncRequest buildLineSyncRequest() const;
};

struct TimetableWriteResult {
    bool ok = false;
    QString errorMessage;
    QString backupPath;                 // TPF2 写入成功后生成的备份路径
    QString tpf3DataFilePath;           // TPF3 生成的 data.lua 路径
    int writtenTimetableLines = 0;      // 实际写入时刻表的既有线路数
    LineSyncStubResult lineSyncStub;    // 预留自动线路设置接口回执
};

// ================= 路径与命名工具 =================

QString workPrefixForConfig(GameVersion version, const TimetableImportConfig& cfg);
QString stationLookupPath(GameVersion version, const TimetableImportConfig& cfg);
QString lineLookupPath(GameVersion version, const TimetableImportConfig& cfg);
QString listFilePath(GameVersion version, const TimetableImportConfig& cfg);
QString tpf3BridgeFilePath(const QString& bridgeDir, const QString& baseName);

int tpf3CycleSecFromIndex(int index);
QString formatCycleLabelFromSec(int sec);
bool isLegacyTpf3BridgeDir(const QString& dirPath);

// ================= 对照表与模板文件 I/O =================

bool readIdNameXlsx(const QString& filePath, QVector<IdNameEntry>* outEntries, QString* errorMessage = nullptr);
bool writeIdNameXlsx(const QString& filePath, const QVector<IdNameEntry>& entries, QString* errorMessage = nullptr);
bool ensureListTemplateXlsx(const QString& listPath, bool* outCreated = nullptr, QString* errorMessage = nullptr);
int countListFileEntries(const QString& listPath);

int stationEndingRank(const QString& stationName);
bool truncateLineNameByChar(QString& lineName, char token);
QStringList findDuplicateNames(const QVector<IdNameEntry>& entries);

// ================= 站台第 5 列与时间解析 =================

bool parsePlatformValue(const QVariant& value, int* outPlatform, QString* errorMessage = nullptr);
bool parsePlatformText(const QString& text, int* outPlatform, QString* errorMessage = nullptr);

// ================= 游戏存档 / 桥接数据读取 =================

bool readTpf2GameExport(const QString& savLuaPath, GameExportSnapshot* outSnapshot, QString* errorMessage = nullptr);
bool readTpf3GameExport(const QString& exportLuaPath, GameExportSnapshot* outSnapshot, QString* errorMessage = nullptr);

QVector<Tpf3BridgeCandidate> collectTpf3BridgeCandidates();
QString defaultSteamUserdataRoot();
QString chooseBestTpf3BridgeDir(const QString& preferredAccount, QString* outAccount = nullptr);

bool writeTpf3ProbeFile(const QString& bridgeDir, const QString& token);
bool readTpf3ProbeResult(const QString& bridgeDir, Tpf3ProbeResult* outResult);
QString readTpf3DataRevision(const QString& bridgeDir);

// ================= 导入流水线：校验规划 + 执行写入 =================

using ImportProgressCallback = std::function<void(int current, int total, const QString& label)>;

TimetableImportPlan prepareTimetableImportPlan(
    GameVersion gameVersion,
    const TimetableImportConfig& cfg,
    const QVector<IdNameEntry>& stationTable,
    const QVector<IdNameEntry>& lineTable,
    const QString& targetDisplayName,
    const ImportProgressCallback& progressCb = nullptr);

// 预留：自动创建/覆盖游戏内线路及设置站台的 Mod 写入接口（当前按约定留空占位）
LineSyncStubResult dispatchReservedLineSyncHook(GameVersion gameVersion,
                                                const GameLineSyncRequest& request);

TimetableWriteResult executeTimetableImportPlan(
    const TimetableImportConfig& cfg,
    const QVector<IdNameEntry>& lineTable,
    const TimetableImportPlan& plan);

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_TIMETABLE_IMPORTER_H
