#ifndef TPF_TIMETABLE_TOOLKIT_LAUNCHER_WINDOW_H
#define TPF_TIMETABLE_TOOLKIT_LAUNCHER_WINDOW_H

#include "project/project_config.h"

#include <QMainWindow>

class QListWidget;
class QListWidgetItem;
class QPushButton;

namespace tpft {

class ProjectWindow;

class LauncherWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit LauncherWindow(QWidget* parent = nullptr);

private slots:
    void onNewProject();
    void onOpenProject();
    void onOpenSelectedRecent();
    void onRecentItemDoubleClicked(QListWidgetItem* item);
    void onRecentContextMenu(const QPoint& pos);
    void onClearRecent();

private:
    void buildUi();
    void refreshRecentList();
    void openProjectFromFile(const QString& filePath);
    void enterProjectWorkspace(const ProjectConfig& config, int initialPageIndex = -1);

    QListWidget* m_recentList = nullptr;
    QPushButton* m_openSelectedBtn = nullptr;
    QPushButton* m_clearRecentBtn = nullptr;
    ProjectWindow* m_projectWindow = nullptr;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_LAUNCHER_WINDOW_H
