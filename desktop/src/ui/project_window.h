#ifndef TPF_TIMETABLE_TOOLKIT_PROJECT_WINDOW_H
#define TPF_TIMETABLE_TOOLKIT_PROJECT_WINDOW_H

#include "data/save_sync_stamp.h"
#include "project/project_config.h"
#include "updater/update_checker.h"

#include <QMainWindow>
#include <QString>

class QCloseEvent;
class QLabel;
class QPushButton;
class QStackedWidget;

namespace tpft {

class HelpDialog;

class ProjectWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit ProjectWindow(const ProjectConfig& config,
                           int initialPageIndex = -1,
                           QWidget* parent = nullptr);

    void showStatusMessage(const QString& msg, int timeoutMs = 3500);

signals:
    void returnToLauncherRequested();
    void languageToggleRequested(int currentPageIndex);

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void refreshSaveCacheBar();
    void onClearSessionsClicked();
    void onClearYardClicked();
    void openHelpForCurrentPage();

private:
    ProjectConfig m_config;
    SaveCacheStatus m_lastCacheStatus;

    QLabel* m_cacheSizeLabel = nullptr;
    QLabel* m_sessBadge = nullptr;
    QLabel* m_stLnBadge = nullptr;
    QLabel* m_yardBadge = nullptr;
    QLabel* m_pendBadge = nullptr;
    QPushButton* m_clearSessBtn = nullptr;
    QPushButton* m_clearYardBtn = nullptr;

    UpdateChecker* m_updateChecker = nullptr;
    UpdateReleaseInfo m_pendingUpdate;
    QPushButton* m_updateBadgeBtn = nullptr;
    QStackedWidget* m_pages = nullptr;
    HelpDialog* m_helpDialog = nullptr;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_PROJECT_WINDOW_H
