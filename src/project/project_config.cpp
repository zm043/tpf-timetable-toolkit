#include "project/project_config.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

namespace tpft {

QString gameVersionToCode(GameVersion version) {
    switch (version) {
        case GameVersion::TransportFever3:
            return QStringLiteral("tpf3");
        case GameVersion::TransportFever2:
        default:
            return QStringLiteral("tpf2");
    }
}

QString gameVersionToDisplayName(GameVersion version) {
    switch (version) {
        case GameVersion::TransportFever3:
            return QStringLiteral("狂热运输 3");
        case GameVersion::TransportFever2:
        default:
            return QStringLiteral("狂热运输 2");
    }
}

GameVersion gameVersionFromCode(const QString& code) {
    if (code.compare(QStringLiteral("tpf3"), Qt::CaseInsensitive) == 0) {
        return GameVersion::TransportFever3;
    }
    return GameVersion::TransportFever2;
}

bool ProjectConfig::saveToFile(QString* errorMessage) const {
    if (projectFilePath.isEmpty()) {
        if (errorMessage) *errorMessage = QStringLiteral("项目文件路径为空。");
        return false;
    }

    const QFileInfo fi(projectFilePath);
    QDir dir = fi.dir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("无法创建项目目录：%1")
                .arg(QDir::toNativeSeparators(dir.absolutePath()));
        }
        return false;
    }

    // Preserve existing profiler/timetable sections if updating an existing .tpft file!
    QJsonObject root;
    if (QFile::exists(projectFilePath)) {
        QFile existingFile(projectFilePath);
        if (existingFile.open(QIODevice::ReadOnly)) {
            QJsonParseError pe;
            const QJsonDocument existingDoc = QJsonDocument::fromJson(existingFile.readAll(), &pe);
            existingFile.close();
            if (pe.error == QJsonParseError::NoError && existingDoc.isObject()) {
                root = existingDoc.object();
            }
        }
    }

    root.insert(QStringLiteral("formatVersion"), formatVersion);
    root.insert(QStringLiteral("projectName"), projectName);
    root.insert(QStringLiteral("gameVersion"), gameVersionToCode(gameVersion));
    root.insert(QStringLiteral("projectDir"),
                QDir::fromNativeSeparators(projectDir.isEmpty() ? dir.absolutePath() : projectDir));
    root.insert(QStringLiteral("saveFilePath"), QDir::fromNativeSeparators(saveFilePath));
    root.insert(QStringLiteral("createdAt"),
                (createdAt.isValid() ? createdAt : QDateTime::currentDateTime()).toString(Qt::ISODate));
    root.insert(QStringLiteral("lastOpenedAt"),
                (lastOpenedAt.isValid() ? lastOpenedAt : QDateTime::currentDateTime()).toString(Qt::ISODate));
    root.insert(QStringLiteral("leftHandRunning"), leftHandRunning);
    root.insert(QStringLiteral("waypointPrefix"), waypointPrefix);
    root.insert(QStringLiteral("waypointMergeRadiusM"), waypointMergeRadiusM);

    if (!root.contains(QStringLiteral("profiler"))) {
        root.insert(QStringLiteral("profiler"), QJsonObject());
    }
    if (!root.contains(QStringLiteral("timetable"))) {
        root.insert(QStringLiteral("timetable"), QJsonObject());
    }

    QFile file(projectFilePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage) *errorMessage = QStringLiteral("无法写入项目文件：%1").arg(file.errorString());
        return false;
    }

    const QJsonDocument doc(root);
    file.write(doc.toJson(QJsonDocument::Compact));
    file.close();
    return true;
}

bool ProjectConfig::loadFromFile(const QString& filePath, ProjectConfig* outConfig, QString* errorMessage) {
    if (!outConfig) return false;

    QFile file(filePath);
    if (!file.exists()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("项目文件不存在：%1").arg(QDir::toNativeSeparators(filePath));
        }
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) *errorMessage = QStringLiteral("无法打开项目文件：%1").arg(file.errorString());
        return false;
    }

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseErr);
    file.close();

    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("项目文件格式损坏（JSON 解析失败）：%1").arg(parseErr.errorString());
        }
        return false;
    }

    const QJsonObject root = doc.object();
    const QFileInfo fi(filePath);

    ProjectConfig cfg;
    cfg.formatVersion = root.value(QStringLiteral("formatVersion")).toInt(kProjectFormatVersion);
    cfg.projectName = root.value(QStringLiteral("projectName")).toString(fi.completeBaseName());
    cfg.gameVersion = gameVersionFromCode(root.value(QStringLiteral("gameVersion")).toString(QStringLiteral("tpf2")));
    cfg.projectDir = QDir::cleanPath(root.value(QStringLiteral("projectDir")).toString(fi.absolutePath()));
    cfg.projectFilePath = QDir::cleanPath(fi.absoluteFilePath());
    cfg.saveFilePath = QDir::cleanPath(root.value(QStringLiteral("saveFilePath")).toString());
    cfg.createdAt = QDateTime::fromString(root.value(QStringLiteral("createdAt")).toString(), Qt::ISODate);
    cfg.lastOpenedAt = QDateTime::fromString(root.value(QStringLiteral("lastOpenedAt")).toString(), Qt::ISODate);
    cfg.leftHandRunning = root.value(QStringLiteral("leftHandRunning")).toBool(true);
    cfg.waypointPrefix = root.contains(QStringLiteral("waypointPrefix"))
        ? root.value(QStringLiteral("waypointPrefix")).toString()
        : QStringLiteral("#");
    cfg.waypointMergeRadiusM = root.value(QStringLiteral("waypointMergeRadiusM")).toDouble(15.0);
    if (cfg.waypointMergeRadiusM < 1.0) cfg.waypointMergeRadiusM = 15.0;

    if (cfg.projectName.trimmed().isEmpty()) {
        cfg.projectName = fi.completeBaseName();
    }

    *outConfig = cfg;
    return true;
}

}  // namespace tpft
