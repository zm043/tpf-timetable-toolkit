#include "updater/update_checker.h"
#include "core/i18n.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>

#include <algorithm>

namespace tpft {

namespace {

constexpr const char* kDefaultManifestUrl = "https://dl.6352653.xyz/latest.json";

UpdatePackageInfo parsePackageObj(const QJsonObject& obj) {
    UpdatePackageInfo pkg;
    pkg.url = obj.value(QStringLiteral("url")).toString().trimmed();
    pkg.sha256 = obj.value(QStringLiteral("sha256")).toString().trimmed().toLower();
    pkg.sizeBytes = static_cast<qint64>(obj.value(QStringLiteral("size")).toDouble(0.0));
    return pkg;
}

bool parseManifestJson(const QByteArray& bytes, UpdateReleaseInfo* outInfo, QString* errOut) {
    QJsonParseError jerr;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errOut) {
            *errOut = tpft::i18n::tr("更新清单 JSON 解析失败：%1", "Failed to parse update manifest JSON: %1").arg(jerr.errorString());
        }
        return false;
    }

    const QJsonObject root = doc.object();
    UpdateReleaseInfo info;
    info.version = root.value(QStringLiteral("version")).toString().trimmed();
    info.releaseDate = root.value(QStringLiteral("releaseDate")).toString().trimmed();
    info.notes = root.value(QStringLiteral("notes")).toString();
    info.pageUrl = root.value(QStringLiteral("page")).toString().trimmed();

    if (info.version.isEmpty()) {
        if (errOut) *errOut = tpft::i18n::tr("更新清单缺少 version 字段。", "The update manifest is missing the version field.");
        return false;
    }

#if defined(Q_OS_WIN)
    const QJsonObject platObj = root.value(QStringLiteral("windows")).toObject();
#elif defined(Q_OS_MACOS)
    const QJsonObject platObj = root.value(QStringLiteral("macos")).toObject();
#else
    const QJsonObject platObj = root.value(QStringLiteral("linux")).toObject();
#endif
    info.package = parsePackageObj(platObj);

    if (info.pageUrl.isEmpty()) {
        const QJsonObject dlObj = root.value(QStringLiteral("downloads")).toObject();
        info.pageUrl = dlObj.value(QStringLiteral("page")).toString().trimmed();
    }

    if (outInfo) *outInfo = std::move(info);
    return true;
}

}  // namespace

UpdateChecker::UpdateChecker(QObject* parent) : QObject(parent) {
    m_nam = new QNetworkAccessManager(this);
    m_manifestTimeout = new QTimer(this);
    m_manifestTimeout->setSingleShot(true);
    connect(m_manifestTimeout, &QTimer::timeout, this, [this]() {
        if (m_manifestReply) {
            m_lastManifestError = tpft::i18n::tr("连接更新服务器超时", "Connection to the update server timed out");
            m_manifestReply->abort();
        }
    });
}

UpdateChecker::~UpdateChecker() {
    cancelDownload();
    if (m_manifestReply) {
        m_manifestReply->abort();
        m_manifestReply->deleteLater();
        m_manifestReply = nullptr;
    }
}

QStringList UpdateChecker::defaultManifestUrls() {
    const QString envUrl = qEnvironmentVariable("TPFT_UPDATE_MANIFEST_URL").trimmed();
    if (!envUrl.isEmpty()) {
        return {envUrl};
    }
    return {
        QString::fromLatin1(kDefaultManifestUrl),
    };
}

void UpdateChecker::skipVersion(const QString& version) {
    if (version.trimmed().isEmpty()) return;
    QSettings settings;
    settings.setValue(QStringLiteral("Updater/skippedVersion"), version.trimmed());
}

void UpdateChecker::checkForUpdates(bool silent) {
    if (m_manifestReply) {
        return;  // Already checking
    }

    m_checkSilent = silent;
    m_manifestQueue = defaultManifestUrls();
    m_manifestIdx = 0;
    m_lastManifestError.clear();

    tryNextManifestUrl();
}

void UpdateChecker::tryNextManifestUrl() {
    if (m_manifestIdx >= m_manifestQueue.size()) {
        emit checkFailed(m_lastManifestError.isEmpty()
                             ? tpft::i18n::tr("无法连接到任何更新服务器。", "Unable to connect to any update server.")
                             : m_lastManifestError,
                         m_checkSilent);
        return;
    }

    const QUrl url(m_manifestQueue[m_manifestIdx++]);
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader("Cache-Control", "no-cache");
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("TPFTimetableToolkit/%1").arg(QCoreApplication::applicationVersion()));

    m_manifestReply = m_nam->get(req);
    m_manifestTimeout->start(6000);

    connect(m_manifestReply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply* reply = m_manifestReply;
        m_manifestReply = nullptr;
        m_manifestTimeout->stop();
        if (reply) {
            handleManifestFinished(reply);
            reply->deleteLater();
        }
    });
}

void UpdateChecker::handleManifestFinished(QNetworkReply* reply) {
    if (reply->error() != QNetworkReply::NoError) {
        if (m_lastManifestError.isEmpty()) {
            m_lastManifestError = reply->errorString();
        }
        tryNextManifestUrl();
        return;
    }

    UpdateReleaseInfo info;
    QString parseErr;
    if (!parseManifestJson(reply->readAll(), &info, &parseErr)) {
        m_lastManifestError = parseErr;
        tryNextManifestUrl();
        return;
    }

    const QString curVerStr = QCoreApplication::applicationVersion();
    const QVersionNumber curVer = QVersionNumber::fromString(curVerStr);
    const QVersionNumber remoteVer = QVersionNumber::fromString(info.version);

    if (remoteVer > curVer) {
        if (m_checkSilent) {
            QSettings settings;
            const QString skipped = settings.value(QStringLiteral("Updater/skippedVersion")).toString().trimmed();
            if (!skipped.isEmpty() && skipped == info.version) {
                emit alreadyUpToDate(curVerStr, true);
                return;
            }
        }
        emit updateAvailable(info, m_checkSilent);
    } else {
        emit alreadyUpToDate(curVerStr, m_checkSilent);
    }
}

void UpdateChecker::startDownload(const UpdateReleaseInfo& info) {
    cancelDownload();
    if (info.package.url.isEmpty()) {
        emit downloadFailed(tpft::i18n::tr("更新清单未提供当前平台的安装包下载地址。", "The update manifest does not provide a package download URL for this platform."));
        return;
    }

    const QString tempRoot =
        QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/tpft_update");
    QDir().mkpath(tempRoot);
    const QString zipPath = tempRoot + QStringLiteral("/package.zip");
    QFile::remove(zipPath);

    m_downloadFile.setFileName(zipPath);
    if (!m_downloadFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit downloadFailed(tpft::i18n::tr("无法创建临时下载文件：%1", "Unable to create temporary download file: %1").arg(m_downloadFile.errorString()));
        return;
    }

    m_downloadingInfo = info;
    m_hasher = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    m_downloadCancelled = false;
    m_dlClock.start();

    QNetworkRequest req(QUrl(info.package.url));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("TPFTimetableToolkit/%1").arg(QCoreApplication::applicationVersion()));

    m_downloadReply = m_nam->get(req);

    connect(m_downloadReply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_downloadReply || !m_downloadFile.isOpen()) return;
        const QByteArray chunk = m_downloadReply->readAll();
        if (!chunk.isEmpty()) {
            m_downloadFile.write(chunk);
            if (m_hasher) m_hasher->addData(chunk);
        }
    });

    connect(m_downloadReply, &QNetworkReply::downloadProgress, this, [this](qint64 rec, qint64 tot) {
        const double elapsedSec = std::max(0.1, m_dlClock.elapsed() / 1000.0);
        emit downloadProgress(rec, tot, static_cast<double>(rec) / elapsedSec);
    });

    connect(m_downloadReply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply* reply = m_downloadReply;
        m_downloadReply = nullptr;
        if (reply) {
            finishDownload(reply);
            reply->deleteLater();
        }
    });
}

void UpdateChecker::cancelDownload() {
    m_downloadCancelled = true;
    if (m_downloadReply) {
        m_downloadReply->abort();
        m_downloadReply->deleteLater();
        m_downloadReply = nullptr;
    }
    if (m_downloadFile.isOpen()) {
        const QString path = m_downloadFile.fileName();
        m_downloadFile.close();
        QFile::remove(path);
    }
    m_hasher.reset();
}

void UpdateChecker::finishDownload(QNetworkReply* reply) {
    const QString zipPath = m_downloadFile.fileName();
    if (m_downloadFile.isOpen()) {
        const QByteArray rem = reply->readAll();
        if (!rem.isEmpty()) {
            m_downloadFile.write(rem);
            if (m_hasher) m_hasher->addData(rem);
        }
        m_downloadFile.flush();
        m_downloadFile.close();
    }

    if (m_downloadCancelled) {
        QFile::remove(zipPath);
        m_hasher.reset();
        return;
    }

    if (reply->error() != QNetworkReply::NoError) {
        QFile::remove(zipPath);
        m_hasher.reset();
        emit downloadFailed(reply->errorString());
        return;
    }

    if (!m_downloadingInfo.package.sha256.isEmpty() && m_hasher) {
        const QString actual = QString::fromLatin1(m_hasher->result().toHex()).toLower();
        if (actual != m_downloadingInfo.package.sha256.toLower()) {
            QFile::remove(zipPath);
            m_hasher.reset();
            emit downloadFailed(
                tpft::i18n::tr("安装包 SHA-256 校验失败（期望 %1，实际 %2），已放弃安装。", "Package SHA-256 verification failed (expected %1, got %2). Installation aborted.")
                    .arg(m_downloadingInfo.package.sha256.left(12), actual.left(12)));
            return;
        }
    }

    m_hasher.reset();
    emit downloadFinished(zipPath);
}

bool UpdateChecker::installAndRestart(const QString& zipPath, QString* errorOut) {
    if (!QFileInfo::exists(zipPath)) {
        if (errorOut) *errorOut = tpft::i18n::tr("更新包文件不存在：%1", "Update package file does not exist: %1").arg(zipPath);
        return false;
    }

    const QString tempRoot =
        QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/tpft_update");
    const QString stagingDir = tempRoot + QStringLiteral("/staging");
    QDir(stagingDir).removeRecursively();
    if (!QDir().mkpath(stagingDir)) {
        if (errorOut) *errorOut = tpft::i18n::tr("无法创建临时解压目录：%1", "Unable to create temporary extraction directory: %1").arg(stagingDir);
        return false;
    }

#if defined(Q_OS_WIN)
    const int tarRc = QProcess::execute(
        QStringLiteral("tar.exe"), {QStringLiteral("-xf"), zipPath, QStringLiteral("-C"), stagingDir});
    if (tarRc != 0) {
        if (errorOut) *errorOut = tpft::i18n::tr("解压更新包失败（tar.exe 返回码 %1）。", "Failed to extract the update package (tar.exe exit code %1).").arg(tarRc);
        return false;
    }

    // If zip wrapped everything in a single top-level directory containing the exe, descend into it
    QString effectiveStaging = stagingDir;
    const QFileInfoList entries =
        QDir(stagingDir).entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
    if (entries.size() == 1 && entries.front().isDir()) {
        const QString sub = entries.front().absoluteFilePath();
        if (QFileInfo::exists(sub + QStringLiteral("/tpf_timetable_toolkit.exe"))) {
            effectiveStaging = sub;
        }
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    const QString srcUpdater = appDir + QStringLiteral("/tpft_updater.exe");
    if (!QFileInfo::exists(srcUpdater)) {
        if (errorOut) {
            *errorOut = tpft::i18n::tr("找不到独立更新程序 tpft_updater.exe（应位于 %1）。", "Standalone updater tpft_updater.exe not found (expected in %1).").arg(appDir);
        }
        return false;
    }

    const QString tempUpdater = tempRoot + QStringLiteral("/tpft_updater_run.exe");
    QFile::remove(tempUpdater);
    if (!QFile::copy(srcUpdater, tempUpdater)) {
        if (errorOut) *errorOut = tpft::i18n::tr("无法复制更新程序至临时目录。", "Unable to copy the updater to the temporary directory.");
        return false;
    }

    const QStringList args = {
        QStringLiteral("--pid"),      QString::number(QCoreApplication::applicationPid()),
        QStringLiteral("--staging"),  QDir::toNativeSeparators(effectiveStaging),
        QStringLiteral("--target"),   QDir::toNativeSeparators(appDir),
        QStringLiteral("--relaunch"), QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
    };
    if (!QProcess::startDetached(tempUpdater, args)) {
        if (errorOut) *errorOut = tpft::i18n::tr("启动更新程序失败。", "Failed to start the updater.");
        return false;
    }
    return true;

#elif defined(Q_OS_MACOS)
    const int rc = QProcess::execute(
        QStringLiteral("/usr/bin/ditto"), {QStringLiteral("-x"), QStringLiteral("-k"), zipPath, stagingDir});
    if (rc != 0) {
        if (errorOut) *errorOut = tpft::i18n::tr("解压 macOS 更新包失败（ditto 返回码 %1）。", "Failed to extract the macOS update package (ditto exit code %1).").arg(rc);
        return false;
    }

    QString newAppPath;
    for (const QFileInfo& fi : QDir(stagingDir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (fi.fileName().endsWith(QStringLiteral(".app"), Qt::CaseInsensitive)) {
            newAppPath = fi.absoluteFilePath();
            break;
        }
    }
    if (newAppPath.isEmpty()) {
        if (errorOut) *errorOut = tpft::i18n::tr("更新包中未找到 .app 程序包。", "No .app bundle found in the update package.");
        return false;
    }

    // Locate current .app bundle from .../Foo.app/Contents/MacOS/binary
    QDir bundleDir(QCoreApplication::applicationDirPath());
    bundleDir.cdUp();
    bundleDir.cdUp();
    const QString curAppPath = bundleDir.absolutePath();

    const QString script = QStringLiteral(
        "PID=%1; while kill -0 \"$PID\" 2>/dev/null; do sleep 0.2; done; "
        "rm -rf \"%2\" && mv \"%3\" \"%2\" && open -n \"%2\"")
                               .arg(QCoreApplication::applicationPid())
                               .arg(curAppPath, newAppPath);
    if (!QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), script})) {
        if (errorOut) *errorOut = tpft::i18n::tr("启动 macOS 更新替换脚本失败。", "Failed to start the macOS update replacement script.");
        return false;
    }
    return true;
#else
    Q_UNUSED(stagingDir);
    if (errorOut) *errorOut = tpft::i18n::tr("当前操作系统暂不支持应用内自动替换，请手动解压更新包。", "Automatic in-app replacement is currently unsupported on this operating system. Please extract the update package manually.");
    return false;
#endif
}

}  // namespace tpft
