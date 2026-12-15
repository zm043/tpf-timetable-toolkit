#include "ui/update_dialog.h"
#include "core/i18n.h"
#include "ui/theme.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace tpft {

namespace {

QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
}

}  // namespace

UpdateDialog::UpdateDialog(UpdateChecker* checker,
                           const UpdateReleaseInfo& info,
                           QWidget* parent)
    : QDialog(parent), m_checker(checker), m_info(info) {
    setWindowTitle(i18n::tr("发现新版本 v%1", "Update Available: v%1").arg(info.version));
    setMinimumSize(500, 380);
    resize(540, 420);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto* titleLbl = new QLabel(
        i18n::tr("有新版本可用：v%1", "A new version is available: v%1").arg(info.version), this);
    titleLbl->setFont(theme::font(theme::TextRole::Title));
    root->addWidget(titleLbl);

    QString meta = i18n::tr("当前版本：v%1   →   最新版本：v%2",
                            "Current: v%1   →   Latest: v%2")
                       .arg(QCoreApplication::applicationVersion(), info.version);
    if (!info.releaseDate.isEmpty()) {
        meta += i18n::tr("   ·   发布日期：%1", "   ·   Released: %1").arg(info.releaseDate);
    }
    if (info.package.sizeBytes > 0) {
        meta += i18n::tr("   ·   大小：%1", "   ·   Size: %1").arg(formatBytes(info.package.sizeBytes));
    }
    auto* metaLbl = new QLabel(meta, this);
    metaLbl->setProperty("role", "secondary");
    metaLbl->setFont(theme::font(theme::TextRole::Caption));
    root->addWidget(metaLbl);

    auto* notesHdr = new QLabel(i18n::tr("更新说明", "Release Notes"), this);
    notesHdr->setProperty("role", "heading");
    root->addWidget(notesHdr);

    m_notesEdit = new QPlainTextEdit(this);
    m_notesEdit->setReadOnly(true);
    m_notesEdit->setPlainText(info.notes.trimmed().isEmpty()
                                  ? i18n::tr("常规优化与问题修复。", "General improvements and bug fixes.")
                                  : info.notes.trimmed());
    m_notesEdit->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background: #F8FAFC; border: 1px solid #CBD5E1; "
        "border-radius: 6px; padding: 8px; color: #1E293B; }"));
    root->addWidget(m_notesEdit, 1);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(true);
    m_progressBar->setVisible(false);
    root->addWidget(m_progressBar);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setProperty("role", "secondary");
    m_statusLabel->setFont(theme::font(theme::TextRole::Caption));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setVisible(false);
    root->addWidget(m_statusLabel);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);

    m_skipBtn = new QPushButton(i18n::tr("忽略此版本", "Skip This Version"), this);
    m_skipBtn->setProperty("variant", "subtle");
    btnRow->addWidget(m_skipBtn);

    m_openPageBtn = new QPushButton(i18n::tr("浏览器下载", "Download in Browser"), this);
    m_openPageBtn->setProperty("variant", "subtle");
    m_openPageBtn->setVisible(!info.pageUrl.isEmpty() || !info.package.url.isEmpty());
    btnRow->addWidget(m_openPageBtn);

    btnRow->addStretch(1);

    m_cancelBtn = new QPushButton(i18n::tr("稍后提醒", "Remind Me Later"), this);
    btnRow->addWidget(m_cancelBtn);

    m_primaryBtn = new QPushButton(i18n::tr("立即更新", "Update Now"), this);
    m_primaryBtn->setProperty("variant", "primary");
    m_primaryBtn->setEnabled(!info.package.url.isEmpty());
    if (info.package.url.isEmpty()) {
        m_primaryBtn->setToolTip(i18n::tr("当前平台未提供直链更新包，请点击「浏览器下载」",
                                         "No direct download is available for this platform. Click \"Download in Browser\" instead."));
    }
    btnRow->addWidget(m_primaryBtn);

    root->addLayout(btnRow);

    connect(m_skipBtn, &QPushButton::clicked, this, &UpdateDialog::onSkipClicked);
    connect(m_openPageBtn, &QPushButton::clicked, this, &UpdateDialog::onOpenPageClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        if (m_isDownloading && m_checker) {
            m_checker->cancelDownload();
            m_isDownloading = false;
        }
        reject();
    });
    connect(m_primaryBtn, &QPushButton::clicked, this, [this]() {
        if (m_downloadedZipPath.isEmpty()) {
            onDownloadClicked();
        } else {
            onInstallClicked();
        }
    });

    if (m_checker) {
        connect(m_checker, &UpdateChecker::downloadProgress,
                this, &UpdateDialog::onDownloadProgress);
        connect(m_checker, &UpdateChecker::downloadFinished,
                this, &UpdateDialog::onDownloadFinished);
        connect(m_checker, &UpdateChecker::downloadFailed,
                this, &UpdateDialog::onDownloadFailed);
    }
}

void UpdateDialog::closeEvent(QCloseEvent* event) {
    if (m_isDownloading && m_checker) {
        m_checker->cancelDownload();
        m_isDownloading = false;
    }
    QDialog::closeEvent(event);
}

void UpdateDialog::onDownloadClicked() {
    if (!m_checker || m_info.package.url.isEmpty()) return;
    m_isDownloading = true;
    m_downloadedZipPath.clear();
    m_primaryBtn->setEnabled(false);
    m_skipBtn->setEnabled(false);
    m_cancelBtn->setText(i18n::tr("取消下载", "Cancel Download"));
    m_progressBar->setVisible(true);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_statusLabel->setVisible(true);
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(i18n::tr("正在连接更新服务器并下载更新包…",
                                    "Connecting to the update server and downloading the update…"));
    m_checker->startDownload(m_info);
}

void UpdateDialog::onInstallClicked() {
    if (m_downloadedZipPath.isEmpty()) return;
    m_primaryBtn->setEnabled(false);
    m_statusLabel->setVisible(true);
    m_statusLabel->setText(i18n::tr("正在解压并启动更新程序，即将自动重启…",
                                    "Extracting the update and launching the installer. The application will restart automatically…"));
    QCoreApplication::processEvents();

    QString err;
    if (!UpdateChecker::installAndRestart(m_downloadedZipPath, &err)) {
        m_primaryBtn->setEnabled(true);
        m_statusLabel->setStyleSheet(QStringLiteral("color: #DC2626; font-weight: 600;"));
        m_statusLabel->setText(i18n::tr("安装失败：%1", "Installation failed: %1").arg(err));
        QMessageBox::warning(this, i18n::tr("更新安装失败", "Update Installation Failed"), err);
        return;
    }
    accept();
    QCoreApplication::quit();
}

void UpdateDialog::onSkipClicked() {
    UpdateChecker::skipVersion(m_info.version);
    reject();
}

void UpdateDialog::onOpenPageClicked() {
    const QString target = !m_info.pageUrl.isEmpty() ? m_info.pageUrl : m_info.package.url;
    if (!target.isEmpty()) {
        QDesktopServices::openUrl(QUrl(target));
    }
}

void UpdateDialog::onDownloadProgress(qint64 received, qint64 total, double bytesPerSec) {
    const qint64 effTotal = total > 0 ? total : m_info.package.sizeBytes;
    if (effTotal > 0) {
        m_progressBar->setRange(0, 100);
        const int pct = static_cast<int>(std::clamp((received * 100) / effTotal, qint64(0), qint64(100)));
        m_progressBar->setValue(pct);
        m_statusLabel->setText(
            i18n::tr("正在下载：%1 / %2  (%3/s)", "Downloading: %1 / %2  (%3/s)")
                .arg(formatBytes(received), formatBytes(effTotal), formatBytes(static_cast<qint64>(bytesPerSec))));
    } else {
        m_progressBar->setRange(0, 0);
        m_statusLabel->setText(
            i18n::tr("正在下载：%1  (%2/s)", "Downloading: %1  (%2/s)")
                .arg(formatBytes(received), formatBytes(static_cast<qint64>(bytesPerSec))));
    }
}

void UpdateDialog::onDownloadFinished(const QString& zipPath) {
    m_isDownloading = false;
    m_downloadedZipPath = zipPath;
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(100);
    m_statusLabel->setStyleSheet(QStringLiteral("color: #059669; font-weight: 600;"));
    m_statusLabel->setText(i18n::tr("下载与 SHA-256 完整性校验通过！点击下方按钮即可自动覆盖并重启。",
                                    "Download complete and SHA-256 checksum verified. Click the button below to install the update and restart automatically."));
    m_primaryBtn->setText(i18n::tr("立即安装并重启", "Install and Restart Now"));
    m_primaryBtn->setEnabled(true);
    m_cancelBtn->setText(i18n::tr("稍后安装", "Install Later"));
}

void UpdateDialog::onDownloadFailed(const QString& error) {
    m_isDownloading = false;
    m_progressBar->setVisible(false);
    m_statusLabel->setVisible(true);
    m_statusLabel->setStyleSheet(QStringLiteral("color: #DC2626; font-weight: 600;"));
    m_statusLabel->setText(i18n::tr("下载失败：%1", "Download failed: %1").arg(error));
    m_primaryBtn->setText(i18n::tr("重试下载", "Retry Download"));
    m_primaryBtn->setEnabled(true);
    m_skipBtn->setEnabled(true);
    m_cancelBtn->setText(i18n::tr("关闭", "Close"));
}

}  // namespace tpft
