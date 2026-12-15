#ifndef TPFT_UI_UPDATE_DIALOG_H
#define TPFT_UI_UPDATE_DIALOG_H

#include "updater/update_checker.h"

#include <QDialog>

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

namespace tpft {

class UpdateDialog : public QDialog {
    Q_OBJECT

public:
    explicit UpdateDialog(UpdateChecker* checker,
                          const UpdateReleaseInfo& info,
                          QWidget* parent = nullptr);

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void onDownloadClicked();
    void onInstallClicked();
    void onSkipClicked();
    void onOpenPageClicked();
    void onDownloadProgress(qint64 received, qint64 total, double bytesPerSec);
    void onDownloadFinished(const QString& zipPath);
    void onDownloadFailed(const QString& error);

private:
    UpdateChecker* m_checker = nullptr;
    UpdateReleaseInfo m_info;
    QString m_downloadedZipPath;
    bool m_isDownloading = false;

    QLabel* m_statusLabel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QPlainTextEdit* m_notesEdit = nullptr;
    QPushButton* m_primaryBtn = nullptr;
    QPushButton* m_skipBtn = nullptr;
    QPushButton* m_openPageBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

}  // namespace tpft

#endif  // TPFT_UI_UPDATE_DIALOG_H
