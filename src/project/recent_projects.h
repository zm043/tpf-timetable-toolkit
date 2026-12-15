#ifndef TPF_TIMETABLE_TOOLKIT_RECENT_PROJECTS_H
#define TPF_TIMETABLE_TOOLKIT_RECENT_PROJECTS_H

#include "project/project_config.h"

#include <QDateTime>
#include <QString>
#include <QVector>

namespace tpft {

struct RecentProjectItem {
    QString projectName;
    QString projectFilePath;
    GameVersion gameVersion = GameVersion::TransportFever2;
    QDateTime lastOpenedAt;
};

class RecentProjectsStore {
public:
    static constexpr int kMaxEntries = 12;

    static QVector<RecentProjectItem> load();
    static void addOrUpdate(const ProjectConfig& config);
    static void removeByPath(const QString& projectFilePath);
    static void clearAll();
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_RECENT_PROJECTS_H
