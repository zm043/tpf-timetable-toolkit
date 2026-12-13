#ifndef TPF_TIMETABLE_TOOLKIT_PROJECT_CONFIG_H
#define TPF_TIMETABLE_TOOLKIT_PROJECT_CONFIG_H

#include <QDateTime>
#include <QString>

namespace tpft {

inline constexpr const char* kProjectFileExtension = ".tpft";
inline constexpr int kProjectFormatVersion = 1;

enum class GameVersion {
    TransportFever2 = 2,
    TransportFever3 = 3,
};

QString gameVersionToCode(GameVersion version);
QString gameVersionToDisplayName(GameVersion version);
GameVersion gameVersionFromCode(const QString& code);

struct ProjectConfig {
    int formatVersion = kProjectFormatVersion;
    QString projectName;
    GameVersion gameVersion = GameVersion::TransportFever2;
    QString projectDir;
    QString projectFilePath;
    QString saveFilePath;
    QDateTime createdAt;
    QDateTime lastOpenedAt;

    // Platform scheduler & waypoint rules (persisted in .tpft)
    bool leftHandRunning = true;
    QString waypointPrefix = QStringLiteral("#");
    double waypointMergeRadiusM = 15.0;

    bool saveToFile(QString* errorMessage = nullptr) const;
    static bool loadFromFile(const QString& filePath, ProjectConfig* outConfig, QString* errorMessage = nullptr);
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_PROJECT_CONFIG_H
