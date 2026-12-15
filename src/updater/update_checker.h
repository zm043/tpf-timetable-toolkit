#ifndef TPFT_UPDATER_UPDATE_CHECKER_H
#define TPFT_UPDATER_UPDATE_CHECKER_H

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace tpft {

struct UpdatePackageInfo {
    QString url;
    QString sha256;
    qint64 sizeBytes = 0;
};

struct UpdateReleaseInfo {
    QString version;
    QString releaseDate;
    QString notes;
    QString pageUrl;
    UpdatePackageInfo package;

    bool isValid() const { return !version.isEmpty(); }
};

class UpdateChecker : public QObject {
    Q_OBJECT

public:
    explicit UpdateChecker(QObject* parent = nullptr);
    ~UpdateChecker() override;

    static QStringList defaultManifestUrls();
    static void skipVersion(const QString& version);
    static bool installAndRestart(const QString& zipPath, QString* errorOut = nullptr);

    void checkForUpdates(bool silent = true);
    void startDownload(const UpdateReleaseInfo& info);
    void cancelDownload();

signals:
    void updateAvailable(const tpft::UpdateReleaseInfo& info, bool silent);
    void alreadyUpToDate(const QString& currentVersion, bool silent);
    void checkFailed(const QString& errorMessage, bool silent);

    void downloadProgress(qint64 received, qint64 total, double bytesPerSec);
    void downloadFinished(const QString& zipPath);
    void downloadFailed(const QString& error);

private:
    void tryNextManifestUrl();
    void handleManifestFinished(QNetworkReply* reply);
    void finishDownload(QNetworkReply* reply);

    QNetworkAccessManager* m_nam = nullptr;
    QTimer* m_manifestTimeout = nullptr;
    QNetworkReply* m_manifestReply = nullptr;
    QStringList m_manifestQueue;
    int m_manifestIdx = 0;
    bool m_checkSilent = true;
    QString m_lastManifestError;

    QNetworkReply* m_downloadReply = nullptr;
    UpdateReleaseInfo m_downloadingInfo;
    QFile m_downloadFile;
    std::unique_ptr<QCryptographicHash> m_hasher;
    QElapsedTimer m_dlClock;
    bool m_downloadCancelled = false;
};

}  // namespace tpft

#endif  // TPFT_UPDATER_UPDATE_CHECKER_H
