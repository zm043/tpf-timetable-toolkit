#include "ui/launcher_window.h"

#include "core/i18n.h"
#include "project/recent_projects.h"
#include "ui/about_dialog.h"
#include "ui/new_project_dialog.h"
#include "ui/project_window.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QWidget>

namespace tpft {

LauncherWindow::LauncherWindow(QWidget* parent)
    : QMainWindow(parent) {
    resize(740, 560);
    setMinimumSize(640, 480);
    buildUi();
    maybeShowPostUpdateChangelog(this);
}

void LauncherWindow::buildUi() {
    setWindowTitle(i18n::tr(
        "狂热运输时刻表工具箱 - TPF Timetable Toolkit",
        "TPF Timetable Toolkit"));

    if (m_recentList) {
        disconnect(m_recentList, nullptr, this, nullptr);
    }

    auto* central = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(28, 24, 28, 24);
    rootLayout->setSpacing(18);

    // Header
    auto* headerLayout = new QHBoxLayout();
    auto* titleLabel = new QLabel(
        i18n::tr("狂热运输时刻表工具箱", "TPF Timetable Toolkit"), central);
    QFont titleFont = titleLabel->font();
    titleFont.setPointSize(21);
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);

    auto* aboutBtn = new QPushButton(i18n::tr("关于", "About"), central);
    aboutBtn->setMinimumSize(72, 32);
    aboutBtn->setToolTip(i18n::tr("关于狂热运输时刻表工具箱", "About TPF Timetable Toolkit"));

    auto* languageBtn = new QPushButton(i18n::tr("English", "中文"), central);
    languageBtn->setMinimumSize(88, 32);
    languageBtn->setToolTip(i18n::tr("切换至英文", "Switch to Chinese"));

    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(aboutBtn, 0, Qt::AlignTop);
    headerLayout->addWidget(languageBtn, 0, Qt::AlignTop);
    rootLayout->addLayout(headerLayout);

    auto* subtitleLabel = new QLabel(
        i18n::tr(
            "TPF Timetable Toolkit  ·  标尺测算与时刻表集成工具  ·  项目文件 %1",
            "Running Time Calculation and Timetable Planning  ·  Project files: %1")
            .arg(QString::fromLatin1(kProjectFileExtension)),
        central);
    subtitleLabel->setStyleSheet(QStringLiteral("color: #666666; font-size: 13px;"));
    subtitleLabel->setWordWrap(true);
    rootLayout->addWidget(subtitleLabel);

    // Primary action buttons
    auto* actionLayout = new QHBoxLayout();
    actionLayout->setSpacing(14);

    auto* newBtn = new QPushButton(i18n::tr("＋  新建项目", "＋  New Project"), central);
    newBtn->setMinimumHeight(46);
    QFont btnFont = newBtn->font();
    btnFont.setPointSize(13);
    btnFont.setBold(true);
    newBtn->setFont(btnFont);

    auto* openBtn = new QPushButton(i18n::tr("打开已有项目...", "Open Existing Project..."), central);
    openBtn->setMinimumHeight(46);
    openBtn->setFont(btnFont);

    actionLayout->addWidget(newBtn, 1);
    actionLayout->addWidget(openBtn, 1);
    rootLayout->addLayout(actionLayout);

    // Divider
    auto* divider = new QFrame(central);
    divider->setFrameShape(QFrame::HLine);
    divider->setFrameShadow(QFrame::Sunken);
    rootLayout->addWidget(divider);

    // Recent projects header
    auto* recentHeaderLayout = new QHBoxLayout();
    auto* recentTitle = new QLabel(i18n::tr("最近项目", "Recent Projects"), central);
    QFont recentTitleFont = recentTitle->font();
    recentTitleFont.setPointSize(14);
    recentTitleFont.setBold(true);
    recentTitle->setFont(recentTitleFont);

    m_openSelectedBtn = new QPushButton(i18n::tr("打开选中", "Open Selected"), central);
    m_openSelectedBtn->setEnabled(false);

    m_clearRecentBtn = new QPushButton(i18n::tr("清空记录", "Clear Recent"), central);

    recentHeaderLayout->addWidget(recentTitle);
    recentHeaderLayout->addStretch();
    recentHeaderLayout->addWidget(m_openSelectedBtn);
    recentHeaderLayout->addWidget(m_clearRecentBtn);
    rootLayout->addLayout(recentHeaderLayout);

    // Recent projects list
    m_recentList = new QListWidget(central);
    m_recentList->setAlternatingRowColors(true);
    m_recentList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_recentList->setSpacing(2);
    rootLayout->addWidget(m_recentList, 1);

    auto* hintLabel = new QLabel(
        i18n::tr(
            "提示：双击最近项目可直接进入工作区，右键可将记录从列表中移除。",
            "Tip: Double-click a recent project to open its workspace, or right-click to remove it from the list."),
        central);
    hintLabel->setStyleSheet(QStringLiteral("color: #777777; font-size: 12px;"));
    hintLabel->setWordWrap(true);
    rootLayout->addWidget(hintLabel);

    setCentralWidget(central);

    connect(aboutBtn, &QPushButton::clicked, this, [this]() {
        showAboutDialog(this);
    });
    connect(languageBtn, &QPushButton::clicked, this, [this]() {
        i18n::toggleLanguage();
        buildUi();
    });
    connect(newBtn, &QPushButton::clicked, this, &LauncherWindow::onNewProject);
    connect(openBtn, &QPushButton::clicked, this, &LauncherWindow::onOpenProject);
    connect(m_openSelectedBtn, &QPushButton::clicked, this, &LauncherWindow::onOpenSelectedRecent);
    connect(m_clearRecentBtn, &QPushButton::clicked, this, &LauncherWindow::onClearRecent);
    connect(m_recentList, &QListWidget::itemDoubleClicked, this, &LauncherWindow::onRecentItemDoubleClicked);
    connect(m_recentList, &QListWidget::customContextMenuRequested, this, &LauncherWindow::onRecentContextMenu);
    connect(m_recentList, &QListWidget::itemSelectionChanged, this, [this]() {
        const auto* cur = m_recentList->currentItem();
        m_openSelectedBtn->setEnabled(cur != nullptr && !cur->data(Qt::UserRole).toString().isEmpty());
    });

    refreshRecentList();
}

void LauncherWindow::refreshRecentList() {
    m_recentList->clear();
    const QVector<RecentProjectItem> items = RecentProjectsStore::load();

    if (items.isEmpty()) {
        auto* emptyItem = new QListWidgetItem(i18n::tr(
            "暂无最近项目，请点击上方「新建项目」或「打开已有项目」。",
            "No recent projects. Click \"New Project\" or \"Open Existing Project\" above."));
        emptyItem->setFlags(Qt::NoItemFlags);
        m_recentList->addItem(emptyItem);
        m_openSelectedBtn->setEnabled(false);
        m_clearRecentBtn->setEnabled(false);
        return;
    }

    m_clearRecentBtn->setEnabled(true);
    for (const auto& entry : items) {
        const bool exists = QFileInfo::exists(entry.projectFilePath);
        const QString timeStr = entry.lastOpenedAt.isValid()
            ? entry.lastOpenedAt.toString(i18n::tr("yyyy-MM-dd HH:mm", "yyyy-MM-dd HH:mm"))
            : i18n::tr("-", "-");
        const QString statusTag = exists
            ? QString()
            : i18n::tr("  [文件缺失]", "  [File Missing]");

        const QString line1 = i18n::tr("%1   [%2]%3", "%1   [%2]%3")
            .arg(entry.projectName, gameVersionToDisplayName(entry.gameVersion), statusTag);
        const QString line2 = i18n::tr(
            "路径：%1   |   上次打开：%2",
            "Path: %1   |   Last opened: %2")
            .arg(QDir::toNativeSeparators(entry.projectFilePath), timeStr);

        auto* listItem = new QListWidgetItem(line1 + QLatin1Char('\n') + line2);
        listItem->setData(Qt::UserRole, entry.projectFilePath);
        listItem->setSizeHint(QSize(0, 54));
        if (!exists) {
            listItem->setForeground(QColor(150, 150, 150));
        }
        m_recentList->addItem(listItem);
    }
    m_openSelectedBtn->setEnabled(false);
}

void LauncherWindow::onNewProject() {
    NewProjectDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        const ProjectConfig cfg = dlg.createdProject();
        RecentProjectsStore::addOrUpdate(cfg);
        refreshRecentList();
        enterProjectWorkspace(cfg);
    }
}

void LauncherWindow::onOpenProject() {
    const QString filter = i18n::tr(
        "狂热运输时刻表项目 (*%1);;所有文件 (*)",
        "TPF Timetable Projects (*%1);;All Files (*)")
        .arg(QString::fromLatin1(kProjectFileExtension));
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        i18n::tr("打开已有项目", "Open Existing Project"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        filter);
    if (!filePath.isEmpty()) {
        openProjectFromFile(filePath);
    }
}

void LauncherWindow::onOpenSelectedRecent() {
    if (auto* item = m_recentList->currentItem()) {
        onRecentItemDoubleClicked(item);
    }
}

void LauncherWindow::onRecentItemDoubleClicked(QListWidgetItem* item) {
    if (!item) return;
    const QString path = item->data(Qt::UserRole).toString();
    if (path.isEmpty()) return;
    openProjectFromFile(path);
}

void LauncherWindow::onRecentContextMenu(const QPoint& pos) {
    QListWidgetItem* item = m_recentList->itemAt(pos);
    if (!item) return;
    const QString path = item->data(Qt::UserRole).toString();
    if (path.isEmpty()) return;

    QMenu menu(this);
    QAction* openAct = menu.addAction(i18n::tr("打开项目", "Open Project"));
    QAction* removeAct = menu.addAction(i18n::tr("从最近列表中移除", "Remove from Recent Projects"));
    QAction* chosen = menu.exec(m_recentList->viewport()->mapToGlobal(pos));

    if (chosen == openAct) {
        openProjectFromFile(path);
    } else if (chosen == removeAct) {
        RecentProjectsStore::removeByPath(path);
        refreshRecentList();
    }
}

void LauncherWindow::onClearRecent() {
    const auto ans = QMessageBox::question(
        this,
        i18n::tr("清空最近项目", "Clear Recent Projects"),
        i18n::tr(
            "确定要清空最近项目列表吗？（不会删除硬盘上的实际项目文件）",
            "Clear the recent projects list? This will not delete any project files from disk."),
        QMessageBox::Yes | QMessageBox::No);
    if (ans == QMessageBox::Yes) {
        RecentProjectsStore::clearAll();
        refreshRecentList();
    }
}

void LauncherWindow::openProjectFromFile(const QString& filePath) {
    ProjectConfig cfg;
    QString errMsg;
    if (!ProjectConfig::loadFromFile(filePath, &cfg, &errMsg)) {
        const auto ans = QMessageBox::warning(
            this,
            i18n::tr("无法打开项目", "Unable to Open Project"),
            errMsg + i18n::tr(
                "\n\n是否将该条目从最近列表中移除？",
                "\n\nRemove this entry from the recent projects list?"),
            QMessageBox::Yes | QMessageBox::No);
        if (ans == QMessageBox::Yes) {
            RecentProjectsStore::removeByPath(filePath);
            refreshRecentList();
        }
        return;
    }

    cfg.lastOpenedAt = QDateTime::currentDateTime();
    RecentProjectsStore::addOrUpdate(cfg);
    refreshRecentList();
    enterProjectWorkspace(cfg);
}

void LauncherWindow::enterProjectWorkspace(const ProjectConfig& config, int initialPageIndex) {
    if (m_projectWindow) {
        auto* oldWindow = m_projectWindow;
        m_projectWindow = nullptr;
        disconnect(oldWindow, nullptr, this, nullptr);
        oldWindow->hide();
        oldWindow->deleteLater();
    }

    m_projectWindow = new ProjectWindow(config, initialPageIndex);
    m_projectWindow->setAttribute(Qt::WA_DeleteOnClose);

    connect(m_projectWindow, &ProjectWindow::returnToLauncherRequested, this, [this]() {
        refreshRecentList();
        show();
        raise();
        activateWindow();
    });
    connect(m_projectWindow, &ProjectWindow::languageToggleRequested,
            this, [this, config](int currentPageIndex) {
        const ProjectConfig workspaceConfig = config;
        i18n::toggleLanguage();

        auto* oldWindow = m_projectWindow;
        m_projectWindow = nullptr;
        disconnect(oldWindow, nullptr, this, nullptr);
        oldWindow->hide();
        oldWindow->deleteLater();

        buildUi();
        enterProjectWorkspace(workspaceConfig, currentPageIndex);
    });
    connect(m_projectWindow, &QObject::destroyed, this, [this]() {
        m_projectWindow = nullptr;
    });

    hide();
    m_projectWindow->show();
}

}  // namespace tpft
