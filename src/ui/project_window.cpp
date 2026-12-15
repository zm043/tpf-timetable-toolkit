#include "ui/project_window.h"

#include "core/i18n.h"
#include "ui/about_dialog.h"
#include "ui/csv_export_tab.h"
#include "ui/door_anim_tab.h"
#include "ui/help_dialog.h"
#include "ui/profiler_tab.h"
#include "ui/standardizer_tab.h"
#include "ui/station_layout_tab.h"
#include "ui/theme.h"
#include "ui/timetable_import_tab.h"
#include "ui/timetable_tab.h"
#include "ui/update_dialog.h"

#include <QAbstractItemView>
#include <QByteArray>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QSettings>
#include <QShortcut>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace tpft {

namespace {

const QString kGeometryKey = QStringLiteral("ProjectWindow/geometry");

class ElidedPathLabel final : public QLabel {
public:
    explicit ElidedPathLabel(const QString& path, QWidget* parent)
        : QLabel(parent), m_path(path) {
        setTextFormat(Qt::PlainText);
        setFont(theme::font(theme::TextRole::Caption));
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
        setAccessibleName(m_path);
        updateElidedText();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QLabel::resizeEvent(event);
        updateElidedText();
    }

    void changeEvent(QEvent* event) override {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::FontChange ||
            event->type() == QEvent::StyleChange) {
            updateElidedText();
        }
    }

private:
    void updateElidedText() {
        setText(fontMetrics().elidedText(
            m_path, Qt::ElideMiddle, contentsRect().width()));
    }

    QString m_path;
};

QString subtleButtonStyle() {
    return QStringLiteral(
        "QPushButton {"
        "  color: #475569; background: transparent;"
        "  border: 1px solid transparent; border-radius: 5px;"
        "  padding: 4px 8px;"
        "}"
        "QPushButton:hover {"
        "  color: #0F172A; background: #E2E8F0;"
        "}"
        "QPushButton:pressed {"
        "  background: #CBD5E1;"
        "}"
        "QPushButton:focus {"
        "  border-color: #2563EB;"
        "}");
}

QString formatByteSize(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
}

void styleBadge(QLabel* lbl, const QString& text, const QString& fg, const QString& bg, const QString& bd) {
    if (!lbl) return;
    lbl->setText(text);
    lbl->setStyleSheet(QStringLiteral(
        "QLabel { color: %1; background: %2; border: 1px solid %3; "
        "border-radius: 4px; padding: 1px 6px; font-size: 12px; }")
        .arg(fg, bg, bd));
}

}  // namespace

ProjectWindow::ProjectWindow(const ProjectConfig& config, int initialPageIndex, QWidget* parent)
    : QMainWindow(parent), m_config(config) {
    setWindowTitle(i18n::tr("%1 [%2] - 狂热运输时刻表工具箱 (TPF Timetable Toolkit)",
                            "%1 [%2] - TPF Timetable Toolkit")
                       .arg(m_config.projectName,
                            gameVersionToDisplayName(m_config.gameVersion)));
    resize(1080, 720);

    auto* central = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(central);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // Persistent project information and non-blocking notifications.
    auto* bar = new QStatusBar(this);
    bar->setObjectName(QStringLiteral("projectStatusBar"));
    bar->setStyleSheet(QStringLiteral(
        "QStatusBar#projectStatusBar {"
        "  background: #F8FAFC; color: #475569;"
        "  border-top: 1px solid #E2E8F0; padding: 2px 8px;"
        "}"
        "QStatusBar#projectStatusBar::item { border: none; }"));
    setStatusBar(bar);

    const QString projectPath = m_config.projectFilePath.isEmpty()
        ? QString()
        : QFileInfo(m_config.projectFilePath).absoluteFilePath();
    const QString projectDisplay = QDir::toNativeSeparators(projectPath);
    const QString saveDisplay = (m_config.gameVersion == GameVersion::TransportFever3)
        ? i18n::tr("狂热运输 3 桥接同步模式（无需指定 .sav.lua）",
                   "Transport Fever 3 bridge sync mode (no .sav.lua required)")
        : (m_config.saveFilePath.isEmpty()
               ? i18n::tr("未关联", "Not linked")
               : QDir::toNativeSeparators(
                     QFileInfo(m_config.saveFilePath).absoluteFilePath()));

    auto* pathLabel = new ElidedPathLabel(projectDisplay, bar);
    pathLabel->setStyleSheet(QStringLiteral(
        "QLabel { color: #64748B; background: transparent; border: none; }"));
    pathLabel->setToolTip(
        i18n::tr("项目文件：%1\n关联存档：%2",
                 "Project file: %1\nLinked save: %2")
            .arg(projectDisplay, saveDisplay));
    bar->addWidget(pathLabel, 1);

    auto* openDirBtn = new QPushButton(i18n::tr("打开目录", "Open Folder"), bar);
    openDirBtn->setFont(theme::font(theme::TextRole::Caption));
    openDirBtn->setStyleSheet(subtleButtonStyle());
    openDirBtn->setCursor(Qt::PointingHandCursor);
    openDirBtn->setEnabled(!projectPath.isEmpty());
    openDirBtn->setToolTip(i18n::tr("打开项目文件所在目录", "Open the folder containing the project file"));
    bar->addWidget(openDirBtn);

    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        const QString directory = QFileInfo(m_config.projectFilePath).absolutePath();
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory))) {
            showStatusMessage(i18n::tr("无法打开项目目录：%1", "Could not open project folder: %1")
                                  .arg(QDir::toNativeSeparators(directory)));
        }
    });

    auto* saveIndicator = new QLabel(bar);
    saveIndicator->setFont(theme::font(theme::TextRole::Caption));
    saveIndicator->setStyleSheet(QStringLiteral(
        "QLabel { color: #64748B; background: transparent;"
        " border: none; padding: 0 8px; }"));
    bar->addPermanentWidget(saveIndicator);

    m_updateBadgeBtn = new QPushButton(bar);
    m_updateBadgeBtn->setFont(theme::font(theme::TextRole::Caption));
    m_updateBadgeBtn->setCursor(Qt::PointingHandCursor);
    m_updateBadgeBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: #2563EB; color: #FFFFFF; border: 1px solid #1D4ED8; "
        "border-radius: 10px; padding: 3px 12px; font-weight: 700; }"
        "QPushButton:hover { background: #1D4ED8; }"));
    m_updateBadgeBtn->setVisible(false);
    bar->addPermanentWidget(m_updateBadgeBtn);

    m_updateChecker = new UpdateChecker(this);
    connect(m_updateBadgeBtn, &QPushButton::clicked, this, [this]() {
        if (!m_pendingUpdate.isValid()) return;
        UpdateDialog dlg(m_updateChecker, m_pendingUpdate, this);
        dlg.exec();
    });
    connect(m_updateChecker, &UpdateChecker::updateAvailable, this,
            [this](const UpdateReleaseInfo& info, bool silent) {
                m_pendingUpdate = info;
                m_updateBadgeBtn->setText(
                    i18n::tr("● 发现新版本 v%1", "● Update v%1 Available").arg(info.version));
                m_updateBadgeBtn->setToolTip(
                    i18n::tr("点击查看更新日志并一键更新",
                             "Click to view release notes and install the update"));
                m_updateBadgeBtn->setVisible(true);
                if (!silent) {
                    UpdateDialog dlg(m_updateChecker, info, this);
                    dlg.exec();
                }
            });
    connect(m_updateChecker, &UpdateChecker::alreadyUpToDate, this,
            [this](const QString& curVer, bool silent) {
                if (!silent) {
                    theme::showToast(this, i18n::tr("当前已是最新版本（v%1）",
                                                    "You are up to date (v%1)").arg(curVer));
                }
            });
    connect(m_updateChecker, &UpdateChecker::checkFailed, this,
            [this](const QString& err, bool silent) {
                if (!silent) {
                    theme::showToast(this, i18n::tr("检查更新失败：%1",
                                                    "Update check failed: %1").arg(err), true, 4500);
                }
            });
    QTimer::singleShot(2500, this, [this]() {
        if (m_updateChecker) m_updateChecker->checkForUpdates(true);
    });

    // Watch the directory as well because QSaveFile can replace the watched inode.
    auto* projectWatcher = new QFileSystemWatcher(this);
    const QString projectDirectory = projectPath.isEmpty()
        ? QString()
        : QFileInfo(projectPath).absolutePath();
    if (!projectDirectory.isEmpty() &&
        !projectWatcher->addPath(projectDirectory)) {
        showStatusMessage(i18n::tr("无法监视项目目录的文件替换",
                                   "Could not monitor the project folder for file replacements"));
    }

    const auto updateSaveIndicator =
        [projectWatcher, saveIndicator, projectPath](bool fileChanged) {
            const QFileInfo info(projectPath);
            if (projectPath.isEmpty() || !info.isFile()) {
                saveIndicator->setText(i18n::tr("项目文件不可用", "Project file unavailable"));
                saveIndicator->setToolTip(i18n::tr("无法找到项目文件", "Project file not found"));
                return;
            }

            if (!projectWatcher->files().contains(projectPath) &&
                !projectWatcher->addPath(projectPath)) {
                saveIndicator->setText(i18n::tr("无法监视保存状态", "Save monitoring unavailable"));
                saveIndicator->setToolTip(i18n::tr("无法监视项目文件的更改",
                                                  "Could not monitor changes to the project file"));
                return;
            }

            const QDateTime modified = info.lastModified();
            if (fileChanged && modified.isValid()) {
                saveIndicator->setText(
                    i18n::tr("已自动保存 · %1", "Autosaved · %1")
                        .arg(modified.toLocalTime().toString(QStringLiteral("HH:mm:ss"))));
            } else {
                saveIndicator->setText(i18n::tr("已自动保存", "Autosaved"));
            }
            saveIndicator->setToolTip(
                modified.isValid()
                    ? i18n::tr("项目文件最后修改时间：%1", "Project file last modified: %1")
                          .arg(modified.toLocalTime().toString(
                              QStringLiteral("yyyy-MM-dd HH:mm:ss")))
                    : i18n::tr("项目文件保存状态", "Project file save status"));
        };

    connect(projectWatcher, &QFileSystemWatcher::fileChanged,
            this, [updateSaveIndicator](const QString&) {
                updateSaveIndicator(true);
            });
    connect(projectWatcher, &QFileSystemWatcher::directoryChanged,
            this, [projectWatcher, projectPath, updateSaveIndicator](const QString&) {
                if (!projectWatcher->files().contains(projectPath)) {
                    updateSaveIndicator(true);
                }
            });
    updateSaveIndicator(false);

    // Global Save Cache Status & Explicit Cleanup Bar (visible across all tabs for TPF2 saves)
    if (m_config.gameVersion != GameVersion::TransportFever3 && !m_config.saveFilePath.isEmpty()) {
        auto* cacheFrame = new QFrame(central);
        cacheFrame->setObjectName(QStringLiteral("projectCacheBar"));
        cacheFrame->setFrameShape(QFrame::NoFrame);
        cacheFrame->setMinimumHeight(36);
        cacheFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        cacheFrame->setStyleSheet(QStringLiteral(
            "QFrame#projectCacheBar {"
            "  background: #FFFFFF; border: none;"
            "  border-bottom: 1px solid #E2E8F0;"
            "}"
            "QFrame#projectCacheBar QPushButton {"
            "  color: #475569; background: #FFFFFF;"
            "  border: 1px solid #CBD5E1; border-radius: 4px;"
            "  padding: 3px 8px; font-size: 12px; min-height: 16px;"
            "}"
            "QFrame#projectCacheBar QPushButton:hover {"
            "  background: #F1F5F9; color: #0F172A;"
            "}"
            "QFrame#projectCacheBar QPushButton:pressed {"
            "  background: #E2E8F0;"
            "}"
            "QFrame#projectCacheBar QPushButton:disabled {"
            "  color: #94A3B8; background: #F8FAFC; border-color: #E2E8F0;"
            "}"));
        auto* cacheLay = new QHBoxLayout(cacheFrame);
        cacheLay->setContentsMargins(12, 4, 12, 4);
        cacheLay->setSpacing(6);

        m_cacheSizeLabel = new QLabel(i18n::tr("存档缓存：", "Save cache:"), cacheFrame);
        m_cacheSizeLabel->setStyleSheet(QStringLiteral(
            "color: #334155; font-size: 12px; font-weight: bold; border: none; background: transparent;"));

        m_sessBadge = new QLabel(cacheFrame);
        m_stLnBadge = new QLabel(cacheFrame);
        m_yardBadge = new QLabel(cacheFrame);
        m_pendBadge = new QLabel(cacheFrame);

        auto* refreshCacheBtn = new QPushButton(i18n::tr("刷新", "Refresh"), cacheFrame);
        refreshCacheBtn->setIcon(theme::makeIcon(
            theme::IconKind::Refresh, QColor(theme::kTextSecondary), 14));
        refreshCacheBtn->setIconSize(QSize(14, 14));
        refreshCacheBtn->setToolTip(
            i18n::tr("重新扫描关联 .sav.lua 的缓存状态",
                     "Rescan the cache in the linked .sav.lua file"));
        m_clearSessBtn = new QPushButton(i18n::tr("清理轨迹", "Clear Tracks"), cacheFrame);
        m_clearSessBtn->setToolTip(
            i18n::tr("显式清理关联 .sav.lua 中的轨迹录制缓存以瘦身存档",
                     "Remove recorded trajectory data from the linked .sav.lua file to reduce its size"));
        m_clearYardBtn = new QPushButton(i18n::tr("清理站场", "Clear Yards"), cacheFrame);
        m_clearYardBtn->setToolTip(
            i18n::tr("显式清理关联 .sav.lua 中的站场咽喉缓存以瘦身存档",
                     "Remove cached station throat data from the linked .sav.lua file to reduce its size"));

        auto* pageHelpBtn = new QPushButton(i18n::tr("? 本页说明", "? Page Help"), cacheFrame);
        pageHelpBtn->setToolTip(
            i18n::tr("打开内置使用手册并定位到当前页面的说明（快捷键 F1）",
                     "Open the built-in user manual at the current page's section (F1)"));
        pageHelpBtn->setCursor(Qt::PointingHandCursor);

        cacheLay->addWidget(m_cacheSizeLabel);
        cacheLay->addWidget(m_sessBadge);
        cacheLay->addWidget(m_stLnBadge);
        cacheLay->addWidget(m_yardBadge);
        cacheLay->addWidget(m_pendBadge);
        cacheLay->addStretch(1);
        cacheLay->addWidget(refreshCacheBtn);
        cacheLay->addWidget(m_clearSessBtn);
        cacheLay->addWidget(m_clearYardBtn);
        cacheLay->addWidget(pageHelpBtn);

        mainLayout->addWidget(cacheFrame);

        connect(refreshCacheBtn, &QPushButton::clicked, this, &ProjectWindow::refreshSaveCacheBar);
        connect(m_clearSessBtn, &QPushButton::clicked, this, &ProjectWindow::onClearSessionsClicked);
        connect(m_clearYardBtn, &QPushButton::clicked, this, &ProjectWindow::onClearYardClicked);
        connect(pageHelpBtn, &QPushButton::clicked, this, &ProjectWindow::openHelpForCurrentPage);
    }

    // Read & parse the .tpft project file ONCE and share the parsed root JSON across all tabs!
    QJsonObject preloadedRoot;
    const QJsonObject* preloadedPtr = nullptr;
    {
        QFile pf(m_config.projectFilePath);
        if (pf.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(pf.readAll());
            pf.close();
            if (doc.isObject()) {
                preloadedRoot = doc.object();
                preloadedPtr = &preloadedRoot;
            }
        }
    }

    // Grouped navigation and page content share the remaining window height.
    auto* workspace = new QWidget(central);
    auto* workspaceLayout = new QHBoxLayout(workspace);
    workspaceLayout->setContentsMargins(0, 0, 0, 0);
    workspaceLayout->setSpacing(0);

    auto* sidebar = new QFrame(workspace);
    sidebar->setObjectName(QStringLiteral("projectSidebar"));
    sidebar->setFrameShape(QFrame::NoFrame);
    sidebar->setFixedWidth(i18n::isEnglish() ? 232 : 196);
    sidebar->setStyleSheet(QStringLiteral(
        "QFrame#projectSidebar {"
        "  background: #F8FAFC; border: none;"
        "  border-right: 1px solid #E2E8F0;"
        "}"));
    auto* sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(8, 8, 9, 10);
    sidebarLayout->setSpacing(8);

    auto* navigation = new QListWidget(sidebar);
    navigation->setObjectName(QStringLiteral("projectNavigation"));
    navigation->setAccessibleName(i18n::tr("项目导航", "Project navigation"));
    navigation->setFrameShape(QFrame::NoFrame);
    navigation->setFont(theme::font(theme::TextRole::Body));
    navigation->setSelectionMode(QAbstractItemView::SingleSelection);
    navigation->setEditTriggers(QAbstractItemView::NoEditTriggers);
    navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navigation->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    navigation->setTextElideMode(Qt::ElideRight);
    navigation->setSpacing(1);
    navigation->setStyleSheet(QStringLiteral(
        "QListWidget#projectNavigation {"
        "  background: transparent; border: none;"
        "  color: #1E293B; outline: none;"
        "}"
        "QListWidget#projectNavigation::item {"
        "  border: none; border-left: 3px solid transparent;"
        "  border-radius: 5px; padding: 0 10px 0 16px;"
        "}"
        "QListWidget#projectNavigation::item:enabled:hover {"
        "  background: #E2E8F0; color: #0F172A;"
        "}"
        "QListWidget#projectNavigation::item:selected,"
        "QListWidget#projectNavigation::item:selected:!active {"
        "  background: #DBEAFE; color: #1D4ED8;"
        "  border-left: 3px solid #2563EB; font-weight: 600;"
        "}"
        "QListWidget#projectNavigation::item:disabled {"
        "  background: transparent; color: #94A3B8;"
        "  border-left: none; border-radius: 0px;"
        "  padding: 10px 6px 2px 6px;"
        "}"));
    sidebarLayout->addWidget(navigation, 1);

    auto* updateAboutLayout = new QHBoxLayout();
    updateAboutLayout->setContentsMargins(0, 0, 0, 0);
    updateAboutLayout->setSpacing(4);

    auto* checkUpdateBtn = new QPushButton(
        i18n::tr("检查更新 v%1", "Updates v%1")
            .arg(QCoreApplication::applicationVersion()), sidebar);
    checkUpdateBtn->setFont(theme::font(theme::TextRole::Caption));
    checkUpdateBtn->setStyleSheet(subtleButtonStyle());
    checkUpdateBtn->setMinimumHeight(28);
    checkUpdateBtn->setCursor(Qt::PointingHandCursor);
    checkUpdateBtn->setToolTip(i18n::tr("联网检查软件更新", "Check online for software updates"));
    connect(checkUpdateBtn, &QPushButton::clicked, this, [this]() {
        if (m_pendingUpdate.isValid()) {
            UpdateDialog dlg(m_updateChecker, m_pendingUpdate, this);
            dlg.exec();
            return;
        }
        if (m_updateChecker) {
            showStatusMessage(i18n::tr("正在检查更新…", "Checking for updates…"), 2000);
            m_updateChecker->checkForUpdates(false);
        }
    });
    connect(m_updateChecker, &UpdateChecker::updateAvailable, checkUpdateBtn,
            [checkUpdateBtn](const UpdateReleaseInfo& info, bool) {
                checkUpdateBtn->setText(
                    i18n::tr("● 新版 v%1", "● v%1").arg(info.version));
                checkUpdateBtn->setStyleSheet(QStringLiteral(
                    "QPushButton { background: #2563EB; color: #FFFFFF; border: 1px solid #1D4ED8; "
                    "border-radius: 6px; padding: 4px 10px; font-weight: 700; }"
                    "QPushButton:hover { background: #1D4ED8; }"));
                checkUpdateBtn->setToolTip(
                    i18n::tr("点击查看更新日志并一键更新",
                             "Click to view release notes and install the update"));
            });
    updateAboutLayout->addWidget(checkUpdateBtn, 1);

    auto* aboutBtn = new QPushButton(i18n::tr("关于", "About"), sidebar);
    aboutBtn->setFont(theme::font(theme::TextRole::Caption));
    aboutBtn->setStyleSheet(subtleButtonStyle());
    aboutBtn->setMinimumHeight(28);
    aboutBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    aboutBtn->setCursor(Qt::PointingHandCursor);
    aboutBtn->setToolTip(i18n::tr("关于狂热运输时刻表工具箱", "About TPF Timetable Toolkit"));
    connect(aboutBtn, &QPushButton::clicked, this, [this]() {
        showAboutDialog(this);
    });
    updateAboutLayout->addWidget(aboutBtn);

    sidebarLayout->addLayout(updateAboutLayout);

    auto* helpLanguageLayout = new QHBoxLayout();
    helpLanguageLayout->setContentsMargins(0, 0, 0, 0);
    helpLanguageLayout->setSpacing(4);

    auto* helpBtn = new QPushButton(i18n::tr("使用手册 (F1)", "User Manual (F1)"), sidebar);
    helpBtn->setFont(theme::font(theme::TextRole::Body));
    helpBtn->setStyleSheet(subtleButtonStyle());
    helpBtn->setMinimumHeight(32);
    helpBtn->setCursor(Qt::PointingHandCursor);
    helpBtn->setToolTip(
        i18n::tr("打开内置使用手册（可拖放至一侧对照操作，按 F1 自动定位当前页）",
                 "Open the built-in user manual. Move it to one side for reference, "
                 "or press F1 to jump to the current page's section."));
    connect(helpBtn, &QPushButton::clicked, this, &ProjectWindow::openHelpForCurrentPage);
    helpLanguageLayout->addWidget(helpBtn, 1);

    auto* languageBtn = new QPushButton(i18n::tr("English", "中文"), sidebar);
    languageBtn->setObjectName(QStringLiteral("projectLanguageToggle"));
    languageBtn->setFont(theme::font(theme::TextRole::Body));
    languageBtn->setMinimumHeight(32);
    languageBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    languageBtn->setCursor(Qt::PointingHandCursor);
    languageBtn->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  color: #1D4ED8; background: #EFF6FF;"
        "  border: 1px solid #BFDBFE; border-radius: 5px;"
        "  padding: 4px 8px; font-weight: 600;"
        "}"
        "QPushButton:hover { background: #DBEAFE; border-color: #93C5FD; }"
        "QPushButton:pressed { background: #BFDBFE; }"
        "QPushButton:focus { border-color: #2563EB; }"));
    languageBtn->setToolTip(i18n::tr("切换至英文界面", "Switch to Chinese"));
    languageBtn->setAccessibleName(languageBtn->toolTip());
    connect(languageBtn, &QPushButton::clicked, this, [this]() {
        emit languageToggleRequested(m_pages ? m_pages->currentIndex() : -1);
    });
    helpLanguageLayout->addWidget(languageBtn);
    sidebarLayout->addLayout(helpLanguageLayout);

    auto* backBtn = new QPushButton(i18n::tr("← 返回项目列表", "← Back to Projects"), sidebar);
    backBtn->setFont(theme::font(theme::TextRole::Body));
    backBtn->setStyleSheet(subtleButtonStyle());
    backBtn->setMinimumHeight(32);
    backBtn->setCursor(Qt::PointingHandCursor);
    sidebarLayout->addWidget(backBtn);

    auto* pages = new QStackedWidget(workspace);
    m_pages = pages;
    pages->setObjectName(QStringLiteral("projectPages"));
    pages->setFrameShape(QFrame::NoFrame);
    pages->setContentsMargins(12, 10, 12, 10);

    workspaceLayout->addWidget(sidebar);
    workspaceLayout->addWidget(pages, 1);
    mainLayout->addWidget(workspace, 1);

    // Preserve the original construction order and shared project preload.
    auto* profilerTab = new ProfilerTab(m_config, preloadedPtr, pages);
    auto* doorAnimTab = new DoorAnimTab(m_config, preloadedPtr, pages);
    connect(profilerTab, &ProfilerTab::doorAnimLibraryUpdated,
            doorAnimTab, &DoorAnimTab::reloadFromProject);
    connect(profilerTab, &ProfilerTab::saveCacheStatusChanged,
            this, &ProjectWindow::refreshSaveCacheBar);
    auto* stdTab = new StandardizerTab(m_config, preloadedPtr, pages);
    auto* stationLayoutTab = new StationLayoutTab(m_config, pages);
    connect(stationLayoutTab,&StationLayoutTab::stationRelationsChanged,profilerTab,&ProfilerTab::refreshStationRelations);
    connect(stationLayoutTab, &StationLayoutTab::saveCacheStatusChanged,
            this, &ProjectWindow::refreshSaveCacheBar);
    auto* timetableTab = new TimetableTab(m_config, preloadedPtr, pages);
    auto* timetableImportTab = new TimetableImportTab(m_config, preloadedPtr, pages);
    auto* csvExportTab = new CsvExportTab(m_config, preloadedPtr, pages);

    int groupCount = 0;
    const auto addGroup = [navigation, &groupCount](const QString& title) {
        if (groupCount > 0) {
            auto* sep = new QListWidgetItem(navigation);
            sep->setFlags(Qt::NoItemFlags);
            sep->setSizeHint(QSize(0, 9));
            auto* line = new QFrame(navigation);
            line->setFrameShape(QFrame::HLine);
            line->setStyleSheet(QStringLiteral("QFrame { color: #E2E8F0; background: #E2E8F0; max-height: 1px; margin: 4px 6px; }"));
            navigation->setItemWidget(sep, line);
        }
        ++groupCount;
        auto* item = new QListWidgetItem(title, navigation);
        item->setFlags(Qt::NoItemFlags);
        QFont groupFont = theme::font(theme::TextRole::Micro);
        groupFont.setBold(true);
        item->setFont(groupFont);
        item->setForeground(QColor(QStringLiteral("#94A3B8")));
        item->setSizeHint(QSize(0, qMax(26, QFontMetrics(groupFont).height() + 12)));
    };

    const auto addPage = [navigation, pages](const QString& title, QWidget* page) {
        const int pageIndex = pages->addWidget(page);
        auto* item = new QListWidgetItem(title, navigation);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        item->setData(Qt::UserRole, pageIndex);
        item->setToolTip(title);
        item->setSizeHint(QSize(0, qMax(36, navigation->fontMetrics().height() + 12)));
        return item;
    };

    addGroup(i18n::tr("准备", "Preparation"));
    addPage(i18n::tr("动力标准化 (Mod)", "Power Standardization (Mod)"), stdTab);
    addPage(i18n::tr("开关门动画库", "Door Animation Library"), doorAnimTab);

    addGroup(i18n::tr("建模", "Modeling"));
    auto* profilerItem = addPage(i18n::tr("标尺测算", "Running Time Profiler"), profilerTab);
    addPage(i18n::tr("站场结构", "Station Layout"), stationLayoutTab);

    addGroup(i18n::tr("排图与导出", "Scheduling & Export"));
    addPage(i18n::tr("站台分配自动化", "Auto Platform Assignment"), timetableTab);
    addPage(i18n::tr("时刻表导入", "Timetable Import"), timetableImportTab);
    addPage(i18n::tr("CSV 批量转换", "Batch CSV Conversion"), csvExportTab);

    connect(navigation, &QListWidget::currentItemChanged,
            this, [pages](QListWidgetItem* current, QListWidgetItem*) {
                if (!current || !current->flags().testFlag(Qt::ItemIsSelectable)) {
                    return;
                }
                bool validIndex = false;
                const int pageIndex = current->data(Qt::UserRole).toInt(&validIndex);
                if (validIndex && pageIndex >= 0 && pageIndex < pages->count()) {
                    pages->setCurrentIndex(pageIndex);
                }
            });

    // Restore the page by its stack index, not its navigation row.
    // Group headings and separators have no Qt::UserRole page index.
    QListWidgetItem* initialItem = profilerItem;
    if (initialPageIndex >= 0) {
        initialItem = nullptr;
        for (int row = 0; row < navigation->count(); ++row) {
            auto* item = navigation->item(row);
            if (!item || !item->flags().testFlag(Qt::ItemIsSelectable)) {
                continue;
            }
            bool validIndex = false;
            const int pageIndex = item->data(Qt::UserRole).toInt(&validIndex);
            if (validIndex && pageIndex == initialPageIndex) {
                initialItem = item;
                break;
            }
        }
        if (!initialItem) {
            showStatusMessage(
                i18n::tr("无法恢复页面（索引 %1），已打开标尺测算。",
                         "Could not restore page index %1. Opened Running Time Profiler instead.")
                    .arg(initialPageIndex));
            initialItem = profilerItem;
        }
    }

    // Select the initial page before installing the page-enter refresh hook.
    navigation->setCurrentItem(initialItem);

    connect(pages, &QStackedWidget::currentChanged, this, [this](int) {
        refreshSaveCacheBar();
    });

    setCentralWidget(central);

    const QByteArray geometryState = QSettings().value(kGeometryKey).toByteArray();
    if (!geometryState.isEmpty()) {
        restoreGeometry(geometryState);
    }

    refreshSaveCacheBar();

    connect(backBtn, &QPushButton::clicked, this, [this]() {
        emit returnToLauncherRequested();
        close();
    });

    auto* helpShortcut = new QShortcut(QKeySequence::HelpContents, this);
    helpShortcut->setContext(Qt::WindowShortcut);
    connect(helpShortcut, &QShortcut::activated, this, &ProjectWindow::openHelpForCurrentPage);
}

void ProjectWindow::openHelpForCurrentPage() {
    if (!m_helpDialog) {
        m_helpDialog = new HelpDialog(this);
    }
    QString docId = QStringLiteral("00_quickstart");
    if (m_pages) {
        switch (m_pages->currentIndex()) {
        case 0: docId = QStringLiteral("02_standardizer"); break;
        case 1: docId = QStringLiteral("03_door_anim"); break;
        case 2: docId = QStringLiteral("04_profiler"); break;
        case 3: docId = QStringLiteral("05_station_layout"); break;
        case 4: docId = QStringLiteral("06_platform_scheduler"); break;
        case 5: docId = QStringLiteral("07_timetable_import"); break;
        case 6: docId = QStringLiteral("07_timetable_import"); break;
        default: docId = QStringLiteral("00_quickstart"); break;
        }
    }
    m_helpDialog->openSection(docId);
}

void ProjectWindow::showStatusMessage(const QString& msg, int timeoutMs) {
    statusBar()->showMessage(msg, timeoutMs);
}

void ProjectWindow::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event);
    if (event->isAccepted()) {
        QSettings settings;
        settings.setValue(kGeometryKey, saveGeometry());
    }
}

void ProjectWindow::refreshSaveCacheBar() {
    if (!m_cacheSizeLabel) return;
    m_lastCacheStatus = inspectSaveCacheStatus(m_config.saveFilePath);

    if (!m_lastCacheStatus.valid) {
        m_cacheSizeLabel->setText(i18n::tr("存档缓存：未读取", "Save cache: unavailable"));
        styleBadge(m_sessBadge, i18n::tr("存档不可读", "Save unreadable"), QStringLiteral("#991B1B"),
                   QStringLiteral("#FEF2F2"), QStringLiteral("#FCA5A5"));
        styleBadge(m_stLnBadge, QStringLiteral("-"), QStringLiteral("#64748B"),
                   QStringLiteral("#F1F5F9"), QStringLiteral("#CBD5E1"));
        styleBadge(m_yardBadge, QStringLiteral("-"), QStringLiteral("#64748B"),
                   QStringLiteral("#F1F5F9"), QStringLiteral("#CBD5E1"));
        styleBadge(m_pendBadge, QStringLiteral("-"), QStringLiteral("#64748B"),
                   QStringLiteral("#F1F5F9"), QStringLiteral("#CBD5E1"));
        m_clearSessBtn->setEnabled(false);
        m_clearYardBtn->setEnabled(false);
        return;
    }

    m_cacheSizeLabel->setText(
        i18n::tr("存档缓存 (%1)：", "Save cache (%1):")
            .arg(formatByteSize(m_lastCacheStatus.fileSizeBytes)));

    // 1. Trajectory sessions
    if (m_lastCacheStatus.sessionCount == 0) {
        styleBadge(m_sessBadge, i18n::tr("○ 轨迹: 空", "○ Tracks: empty"), QStringLiteral("#475569"),
                   QStringLiteral("#F1F5F9"), QStringLiteral("#CBD5E1"));
    } else if (m_lastCacheStatus.unsyncedSessionCount == 0) {
        styleBadge(m_sessBadge,
                   i18n::tr("● 轨迹: %1段(已同步)", "● Tracks: %1 (synced)")
                       .arg(m_lastCacheStatus.sessionCount),
                   QStringLiteral("#166534"), QStringLiteral("#DCFCE7"), QStringLiteral("#86EFAC"));
    } else {
        styleBadge(m_sessBadge,
                   i18n::tr("● 轨迹: %1段(%2未同步)", "● Tracks: %1 (%2 unsynced)")
                       .arg(m_lastCacheStatus.sessionCount)
                       .arg(m_lastCacheStatus.unsyncedSessionCount),
                   QStringLiteral("#991B1B"), QStringLiteral("#FEE2E2"), QStringLiteral("#FCA5A5"));
    }

    // 2. Stations & lines
    if (m_lastCacheStatus.stationCount == 0 && m_lastCacheStatus.lineCount == 0) {
        styleBadge(m_stLnBadge, i18n::tr("○ 站线: 空", "○ Stations/Lines: empty"),
                   QStringLiteral("#475569"), QStringLiteral("#F1F5F9"), QStringLiteral("#CBD5E1"));
    } else if (m_lastCacheStatus.stationsLinesSynced) {
        styleBadge(m_stLnBadge,
                   i18n::tr("● 站线: %1站/%2线", "● Stations/Lines: %1/%2")
                       .arg(m_lastCacheStatus.stationCount)
                       .arg(m_lastCacheStatus.lineCount),
                   QStringLiteral("#166534"), QStringLiteral("#DCFCE7"), QStringLiteral("#86EFAC"));
    } else {
        styleBadge(m_stLnBadge,
                   i18n::tr("● 站线: %1站/%2线(待同步)", "● Stations/Lines: %1/%2 (pending)")
                       .arg(m_lastCacheStatus.stationCount)
                       .arg(m_lastCacheStatus.lineCount),
                   QStringLiteral("#9A3412"), QStringLiteral("#FFEDD5"), QStringLiteral("#FDBA74"));
    }

    // 3. Station yards
    if (m_lastCacheStatus.yardStationCount == 0) {
        styleBadge(m_yardBadge, i18n::tr("○ 站场: 空", "○ Yards: empty"), QStringLiteral("#475569"),
                   QStringLiteral("#F1F5F9"), QStringLiteral("#CBD5E1"));
    } else if (m_lastCacheStatus.yardSynced) {
        styleBadge(m_yardBadge,
                   i18n::tr("● 站场: %1站(已同步)", "● Yards: %1 (synced)")
                       .arg(m_lastCacheStatus.yardStationCount),
                   QStringLiteral("#166534"), QStringLiteral("#DCFCE7"), QStringLiteral("#86EFAC"));
    } else {
        styleBadge(m_yardBadge,
                   i18n::tr("● 站场: %1站(未同步)", "● Yards: %1 (unsynced)")
                       .arg(m_lastCacheStatus.yardStationCount),
                   QStringLiteral("#991B1B"), QStringLiteral("#FEE2E2"), QStringLiteral("#FCA5A5"));
    }

    // 4. Pending line imports
    if (m_lastCacheStatus.pendingImportCount == 0) {
        styleBadge(m_pendBadge, i18n::tr("○ 待导线: 无", "○ Imports: none"), QStringLiteral("#475569"),
                   QStringLiteral("#F1F5F9"), QStringLiteral("#CBD5E1"));
    } else {
        styleBadge(m_pendBadge,
                   i18n::tr("● 待导线: %1条", "● Pending lines: %1")
                       .arg(m_lastCacheStatus.pendingImportCount),
                   QStringLiteral("#991B1B"), QStringLiteral("#FEE2E2"), QStringLiteral("#FCA5A5"));
    }

    m_clearSessBtn->setEnabled(m_lastCacheStatus.sessionCount > 0);
    m_clearYardBtn->setEnabled(m_lastCacheStatus.yardStationCount > 0);
}

void ProjectWindow::onClearSessionsClicked() {
    refreshSaveCacheBar();
    if (!m_lastCacheStatus.valid || m_lastCacheStatus.sessionCount == 0) return;

    int removed = 0;
    QString err;
    bool ok = false;

    if (m_lastCacheStatus.unsyncedSessionCount == 0) {
        QMessageBox box(QMessageBox::Question,
                        i18n::tr("确认清理轨迹缓存", "Confirm Trajectory Cache Cleanup"),
                        i18n::tr(
                            "当前存档中的 %1 段轨迹缓存均已同步至项目文件 (.tpft)。\n\n"
                            "确定清理存档 (.sav.lua) 中的这些轨迹缓存以瘦身存档吗？\n"
                            "（不会影响项目文件内已保存的标尺与开关门动画数据。）",
                            "All %1 recorded trajectories in the current save have been synced "
                            "to the project file (.tpft).\n\n"
                            "Remove these trajectories from the save (.sav.lua) to reduce its size?\n"
                            "(Running time profiles and door animations saved in the project "
                            "will not be affected.)")
                            .arg(m_lastCacheStatus.sessionCount),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.button(QMessageBox::Yes)->setText(i18n::tr("是", "Yes"));
        box.button(QMessageBox::No)->setText(i18n::tr("否", "No"));
        box.setDefaultButton(QMessageBox::Yes);
        if (box.exec() != QMessageBox::Yes) return;
        ok = clearSaveAllSessions(m_config.saveFilePath, &removed, &err);
    } else {
        QMessageBox box(this);
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(i18n::tr("确认清理轨迹缓存（含未同步数据）",
                                    "Confirm Trajectory Cache Cleanup (Unsynced Data)"));
        box.setText(i18n::tr(
            "当前存档共有 %1 段轨迹缓存，其中 %2 段尚未标记为已同步（%3 段已同步）。\n\n"
            "请确认您已在「标尺测算」与「开关门动画库」完成所需导入后再清理：",
            "The current save contains %1 recorded trajectories. "
            "%2 have not been marked as synced (%3 synced).\n\n"
            "Before clearing the cache, make sure you have completed all necessary imports "
            "in Running Time Profiler and Door Animation Library:")
            .arg(m_lastCacheStatus.sessionCount)
            .arg(m_lastCacheStatus.unsyncedSessionCount)
            .arg(m_lastCacheStatus.syncedSessionCount));
        QPushButton* syncedOnlyBtn = nullptr;
        if (m_lastCacheStatus.syncedSessionCount > 0) {
            syncedOnlyBtn = box.addButton(
                i18n::tr("仅清理已同步 (%1段)", "Clear Synced Only (%1)")
                    .arg(m_lastCacheStatus.syncedSessionCount),
                QMessageBox::AcceptRole);
        }
        auto* allBtn = box.addButton(
            i18n::tr("全部清空 (%1段)", "Clear All (%1)").arg(m_lastCacheStatus.sessionCount),
            QMessageBox::DestructiveRole);
        box.addButton(i18n::tr("取消", "Cancel"), QMessageBox::RejectRole);
        box.exec();

        if (syncedOnlyBtn && box.clickedButton() == syncedOnlyBtn) {
            int rem = 0;
            ok = clearSaveSyncedSessions(m_config.saveFilePath,
                                         m_lastCacheStatus.syncedSessionIndices,
                                         &removed, &rem, &err);
        } else if (box.clickedButton() == allBtn) {
            ok = clearSaveAllSessions(m_config.saveFilePath, &removed, &err);
        } else {
            return;
        }
    }

    refreshSaveCacheBar();
    if (!ok) {
        QMessageBox box(QMessageBox::Warning,
                        i18n::tr("清理轨迹缓存失败", "Trajectory Cache Cleanup Failed"),
                        err, QMessageBox::Ok, this);
        box.button(QMessageBox::Ok)->setText(i18n::tr("确定", "OK"));
        box.exec();
    } else {
        QMessageBox box(
            QMessageBox::Information,
            i18n::tr("轨迹缓存已清理", "Trajectory Cache Cleared"),
            i18n::tr("已从关联存档 (.sav.lua) 中清理 %1 段轨迹缓存，当前存档大小：%2。",
                     "Removed %1 recorded trajectories from the linked save (.sav.lua). "
                     "Current save size: %2.")
                .arg(removed)
                .arg(formatByteSize(m_lastCacheStatus.fileSizeBytes)),
            QMessageBox::Ok, this);
        box.button(QMessageBox::Ok)->setText(i18n::tr("确定", "OK"));
        box.exec();
    }
}

void ProjectWindow::onClearYardClicked() {
    refreshSaveCacheBar();
    if (!m_lastCacheStatus.valid || m_lastCacheStatus.yardStationCount == 0) return;

    const QString msg = m_lastCacheStatus.yardSynced
        ? i18n::tr(
              "当前存档中的 %1 座车站站场咽喉缓存已同步至项目文件 (.tpft)。\n\n"
              "确定清理存档 (.sav.lua) 中的站场缓存以大幅瘦身存档吗？\n"
              "（不会影响项目文件内已保存与裁剪好的站场结构。）",
              "Cached station throat data for %1 stations in the current save has been "
              "synced to the project file (.tpft).\n\n"
              "Clear the station yard cache from the save (.sav.lua) to substantially "
              "reduce its size?\n"
              "(Station layouts saved and trimmed in the project will not be affected.)")
              .arg(m_lastCacheStatus.yardStationCount)
        : i18n::tr(
              "【注意】当前存档中的 %1 座车站站场咽喉缓存尚未标记为已同步！\n\n"
              "建议先在「站场结构」页签导入后再清理。确定仍要立即清空存档中的站场缓存吗？",
              "Warning: Cached station throat data for %1 stations in the current save "
              "has not been marked as synced!\n\n"
              "Import the data on the Station Layout page before clearing the cache. "
              "Do you still want to clear the station yard cache now?")
              .arg(m_lastCacheStatus.yardStationCount);

    QMessageBox confirmBox(QMessageBox::Question,
                           i18n::tr("确认清理站场缓存", "Confirm Station Yard Cache Cleanup"),
                           msg, QMessageBox::Yes | QMessageBox::No, this);
    confirmBox.button(QMessageBox::Yes)->setText(i18n::tr("是", "Yes"));
    confirmBox.button(QMessageBox::No)->setText(i18n::tr("否", "No"));
    confirmBox.setDefaultButton(m_lastCacheStatus.yardSynced ? QMessageBox::Yes : QMessageBox::No);
    if (confirmBox.exec() != QMessageBox::Yes) return;

    QString err;
    const bool ok = clearSaveStationStructures(m_config.saveFilePath, &err);
    refreshSaveCacheBar();
    if (!ok) {
        QMessageBox box(QMessageBox::Warning,
                        i18n::tr("清理站场缓存失败", "Station Yard Cache Cleanup Failed"),
                        err, QMessageBox::Ok, this);
        box.button(QMessageBox::Ok)->setText(i18n::tr("确定", "OK"));
        box.exec();
    } else {
        QMessageBox box(
            QMessageBox::Information,
            i18n::tr("站场缓存已清理", "Station Yard Cache Cleared"),
            i18n::tr("已清空关联存档 (.sav.lua) 中的站场咽喉缓存，当前存档大小：%1。",
                     "Cleared the station throat cache from the linked save (.sav.lua). "
                     "Current save size: %1.")
                .arg(formatByteSize(m_lastCacheStatus.fileSizeBytes)),
            QMessageBox::Ok, this);
        box.button(QMessageBox::Ok)->setText(i18n::tr("确定", "OK"));
        box.exec();
    }
}

}  // namespace tpft
