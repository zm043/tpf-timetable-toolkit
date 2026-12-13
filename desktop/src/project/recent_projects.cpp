#include "project/recent_projects.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace tpft {

namespace {

QSettings makeSettings() {
    return QSettings(QStringLiteral("TPFTimetableToolkit"), QStringLiteral("TPFTimetableToolkit"));
}

QString normalizePathKey(const QString& path) {
    const QString cleaned = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#ifdef Q_OS_WIN
    return cleaned.toLower();
#else
    return cleaned;
#endif
}

void writeList(const QVector<RecentProjectItem>& items) {
    QSettings settings = makeSettings();
    settings.beginWriteArray(QStringLiteral("recentProjects"), static_cast<int>(items.size()));
    for (int i = 0; i < items.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("projectName"), items[i].projectName);
        settings.setValue(QStringLiteral("projectFilePath"), QDir::fromNativeSeparators(items[i].projectFilePath));
        settings.setValue(QStringLiteral("gameVersion"), gameVersionToCode(items[i].gameVersion));
        settings.setValue(QStringLiteral("lastOpenedAt"), items[i].lastOpenedAt.toString(Qt::ISODate));
    }
    settings.endArray();
    settings.sync();
}

}  // namespace

QVector<RecentProjectItem> RecentProjectsStore::load() {
    QVector<RecentProjectItem> items;
    QSettings settings = makeSettings();
    const int count = settings.beginReadArray(QStringLiteral("recentProjects"));
    items.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        RecentProjectItem item;
        item.projectFilePath = QDir::cleanPath(settings.value(QStringLiteral("projectFilePath")).toString());
        if (item.projectFilePath.isEmpty()) continue;
        item.projectName = settings.value(QStringLiteral("projectName")).toString();
        if (item.projectName.isEmpty()) {
            item.projectName = QFileInfo(item.projectFilePath).completeBaseName();
        }
        item.gameVersion = gameVersionFromCode(
            settings.value(QStringLiteral("gameVersion"), QStringLiteral("tpf2")).toString());
        item.lastOpenedAt = QDateTime::fromString(
            settings.value(QStringLiteral("lastOpenedAt")).toString(), Qt::ISODate);
        items.push_back(item);
    }
    settings.endArray();
    return items;
}

void RecentProjectsStore::addOrUpdate(const ProjectConfig& config) {
    if (config.projectFilePath.isEmpty()) return;

    const QString canonicalPath = QDir::cleanPath(QFileInfo(config.projectFilePath).absoluteFilePath());
    const QString targetKey = normalizePathKey(canonicalPath);
    QVector<RecentProjectItem> items = load();

    for (int i = items.size() - 1; i >= 0; --i) {
        if (normalizePathKey(items[i].projectFilePath) == targetKey) {
            items.removeAt(i);
        }
    }

    RecentProjectItem fresh;
    fresh.projectName = config.projectName;
    fresh.projectFilePath = canonicalPath;
    fresh.gameVersion = config.gameVersion;
    fresh.lastOpenedAt = config.lastOpenedAt.isValid() ? config.lastOpenedAt : QDateTime::currentDateTime();
    items.prepend(fresh);

    while (items.size() > kMaxEntries) {
        items.removeLast();
    }
    writeList(items);
}

void RecentProjectsStore::removeByPath(const QString& projectFilePath) {
    const QString targetKey = normalizePathKey(projectFilePath);
    QVector<RecentProjectItem> items = load();
    for (int i = items.size() - 1; i >= 0; --i) {
        if (normalizePathKey(items[i].projectFilePath) == targetKey) {
            items.removeAt(i);
        }
    }
    writeList(items);
}

void RecentProjectsStore::clearAll() {
    writeList({});
}

}  // namespace tpft
