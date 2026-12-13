#include "ui/new_project_dialog.h"
#include "core/i18n.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace tpft {

namespace {

QString findTpf2SaveDirInSteamRoot(const QString& steamRoot) {
    if (steamRoot.isEmpty()) return {};
    const QDir userdataDir(QDir(steamRoot).filePath(QStringLiteral("userdata")));
    if (!userdataDir.exists()) return {};

    const QStringList uids = userdataDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& uid : uids) {
        const QString candidate = userdataDir.filePath(uid + QStringLiteral("/1066780/local/save"));
        if (QDir(candidate).exists()) {
            return candidate;
        }
    }
    return {};
}

}  // namespace

NewProjectDialog::NewProjectDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(i18n::tr("新建时刻表项目", "New Timetable Project"));
    setMinimumWidth(600);
    setModal(true);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(24, 20, 24, 20);
    mainLayout->setSpacing(16);

    auto* titleLabel = new QLabel(i18n::tr("创建新项目", "Create a New Project"), this);
    QFont titleFont = titleLabel->font();
    titleFont.setPointSize(16);
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    mainLayout->addWidget(titleLabel);

    auto* descLabel = new QLabel(
        i18n::tr("选择游戏版本、项目保存目录以及狂热运输 2 的 .sav.lua 存档文件，将生成专属的 %1 项目文件。",
                 "Select the game version, project folder, and Transport Fever 2 .sav.lua savegame file to create a %1 project file.")
            .arg(QString::fromLatin1(kProjectFileExtension)),
        this);
    descLabel->setWordWrap(true);
    descLabel->setStyleSheet(QStringLiteral("color: #666666;"));
    mainLayout->addWidget(descLabel);

    // Form group
    auto* formGroup = new QGroupBox(i18n::tr("项目基本配置", "Project Settings"), this);
    auto* formLayout = new QFormLayout(formGroup);
    formLayout->setContentsMargins(16, 16, 16, 16);
    formLayout->setVerticalSpacing(14);
    formLayout->setHorizontalSpacing(14);
    formLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    // 1. Project name
    m_nameEdit = new QLineEdit(this);
    m_nameEdit->setPlaceholderText(i18n::tr("例如：沪宁城际时刻表项目", "e.g. Shanghai-Nanjing Intercity Timetable"));
    m_nameEdit->setText(i18n::tr("新建时刻表项目", "New Timetable Project"));
    formLayout->addRow(i18n::tr("项目名称：", "Project name:"), m_nameEdit);

    // 2. Game version (TPF2 active, TPF3 disabled)
    auto* gameRow = new QWidget(this);
    auto* gameLayout = new QHBoxLayout(gameRow);
    gameLayout->setContentsMargins(0, 0, 0, 0);
    gameLayout->setSpacing(20);

    m_tpf2Radio = new QRadioButton(i18n::tr("狂热运输 2 (Transport Fever 2)", "Transport Fever 2"), gameRow);
    m_tpf2Radio->setChecked(true);

    m_tpf3Radio = new QRadioButton(i18n::tr("狂热运输 3 (暂未开放)", "Transport Fever 3 (Coming Soon)"), gameRow);
    m_tpf3Radio->setEnabled(false);
    m_tpf3Radio->setToolTip(i18n::tr("狂热运输 3 适配将在后续版本开放",
                                     "Support for Transport Fever 3 will be available in a future release."));

    gameLayout->addWidget(m_tpf2Radio);
    gameLayout->addWidget(m_tpf3Radio);
    gameLayout->addStretch();
    formLayout->addRow(i18n::tr("游戏版本：", "Game version:"), gameRow);

    // 3. Project folder
    auto* dirRow = new QWidget(this);
    auto* dirLayout = new QHBoxLayout(dirRow);
    dirLayout->setContentsMargins(0, 0, 0, 0);
    dirLayout->setSpacing(8);

    m_dirEdit = new QLineEdit(dirRow);
    m_dirEdit->setPlaceholderText(i18n::tr("选择用于存放 .tpft 项目文件的文件夹",
                                          "Select a folder for the .tpft project file"));
    auto* dirBrowseBtn = new QPushButton(i18n::tr("浏览...", "Browse..."), dirRow);
    dirBrowseBtn->setFixedWidth(84);

    dirLayout->addWidget(m_dirEdit, 1);
    dirLayout->addWidget(dirBrowseBtn);
    formLayout->addRow(i18n::tr("项目文件夹：", "Project folder:"), dirRow);

    // 4. Savegame file (.sav.lua only for TPF2)
    auto* saveRow = new QWidget(this);
    auto* saveLayout = new QHBoxLayout(saveRow);
    saveLayout->setContentsMargins(0, 0, 0, 0);
    saveLayout->setSpacing(8);

    m_saveEdit = new QLineEdit(saveRow);
    m_saveEdit->setPlaceholderText(i18n::tr("选择狂热运输 2 存档脚本文件（仅支持 *.sav.lua）",
                                           "Select a Transport Fever 2 savegame script (*.sav.lua only)"));
    auto* saveBrowseBtn = new QPushButton(i18n::tr("浏览...", "Browse..."), saveRow);
    saveBrowseBtn->setFixedWidth(84);

    saveLayout->addWidget(m_saveEdit, 1);
    saveLayout->addWidget(saveBrowseBtn);
    formLayout->addRow(i18n::tr("存档文件：", "Savegame file:"), saveRow);

    mainLayout->addWidget(formGroup);

    // Preview path
    m_previewLabel = new QLabel(this);
    m_previewLabel->setWordWrap(true);
    m_previewLabel->setStyleSheet(QStringLiteral("color: #555555; font-size: 12px;"));
    mainLayout->addWidget(m_previewLabel);

    // Bottom buttons
    auto* btnLayout = new QHBoxLayout();
    btnLayout->addStretch();

    auto* cancelBtn = new QPushButton(i18n::tr("取消", "Cancel"), this);
    cancelBtn->setMinimumWidth(90);
    m_createBtn = new QPushButton(i18n::tr("创建并打开项目", "Create and Open Project"), this);
    m_createBtn->setMinimumWidth(130);
    m_createBtn->setDefault(true);

    btnLayout->addWidget(cancelBtn);
    btnLayout->addWidget(m_createBtn);
    mainLayout->addLayout(btnLayout);

    connect(dirBrowseBtn, &QPushButton::clicked, this, &NewProjectDialog::onBrowseProjectDir);
    connect(saveBrowseBtn, &QPushButton::clicked, this, &NewProjectDialog::onBrowseSaveFile);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_createBtn, &QPushButton::clicked, this, &NewProjectDialog::onCreateClicked);
    connect(m_nameEdit, &QLineEdit::textChanged, this, &NewProjectDialog::updatePreviewPath);
    connect(m_dirEdit, &QLineEdit::textChanged, this, &NewProjectDialog::updatePreviewPath);

    updatePreviewPath();
}

ProjectConfig NewProjectDialog::createdProject() const {
    return m_result;
}

QString NewProjectDialog::detectDefaultSaveDir() {
#ifdef Q_OS_WIN
    {
        QSettings steamReg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QSettings::NativeFormat);
        const QString regSteamPath = steamReg.value(QStringLiteral("SteamPath")).toString();
        const QString found = findTpf2SaveDirInSteamRoot(regSteamPath);
        if (!found.isEmpty()) return found;
    }
    const QStringList commonWinRoots = {
        QStringLiteral("C:/Program Files (x86)/Steam"),
        QStringLiteral("C:/Program Files/Steam"),
        QStringLiteral("D:/Steam"),
        QStringLiteral("E:/Steam"),
    };
    for (const QString& root : commonWinRoots) {
        const QString found = findTpf2SaveDirInSteamRoot(root);
        if (!found.isEmpty()) return found;
    }
#elif defined(Q_OS_MACOS)
    const QString macSteam = QDir::homePath() + QStringLiteral("/Library/Application Support/Steam");
    const QString found = findTpf2SaveDirInSteamRoot(macSteam);
    if (!found.isEmpty()) return found;
#else
    const QString linuxSteam = QDir::homePath() + QStringLiteral("/.local/share/Steam");
    const QString found = findTpf2SaveDirInSteamRoot(linuxSteam);
    if (!found.isEmpty()) return found;
#endif
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

bool NewProjectDialog::isValidProjectFileName(const QString& name, QString* reason) {
    if (name.isEmpty()) {
        if (reason) *reason = i18n::tr("请填写项目名称。", "Enter a project name.");
        return false;
    }

    // Reject Windows & macOS forbidden filename characters: < > : " / \ | ? * and control chars
    static const QRegularExpression kForbiddenChars(QStringLiteral(R"([<>:"/\\|?*\x00-\x1F])"));
    if (kForbiddenChars.match(name).hasMatch()) {
        if (reason) *reason = i18n::tr("项目名称不能包含 < > : \" / \\ | ? * 等非法文件名字符。",
                                       "The project name cannot contain invalid filename characters such as < > : \" / \\ | ? *.");
        return false;
    }
    if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '))) {
        if (reason) *reason = i18n::tr("项目名称不能以空格或英文句点结尾。",
                                       "The project name cannot end with a space or a period.");
        return false;
    }

    // Reject Windows reserved device names
    static const QRegularExpression kWinReserved(
        QStringLiteral(R"(^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$)"),
        QRegularExpression::CaseInsensitiveOption);
    if (kWinReserved.match(name).hasMatch()) {
        if (reason) *reason = i18n::tr("项目名称不能使用 Windows 系统保留名称（如 CON、NUL 等）。",
                                       "The project name cannot be a reserved Windows name such as CON or NUL.");
        return false;
    }

    return true;
}

void NewProjectDialog::onBrowseProjectDir() {
    const QString startDir = !m_dirEdit->text().trimmed().isEmpty()
        ? m_dirEdit->text().trimmed()
        : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString dir = QFileDialog::getExistingDirectory(
        this, i18n::tr("选择项目文件夹", "Select Project Folder"), startDir);
    if (!dir.isEmpty()) {
        m_dirEdit->setText(QDir::toNativeSeparators(dir));
    }
}

void NewProjectDialog::onBrowseSaveFile() {
    const QString startDir = !m_saveEdit->text().trimmed().isEmpty()
        ? QFileInfo(m_saveEdit->text().trimmed()).absolutePath()
        : detectDefaultSaveDir();
    const QString file = QFileDialog::getOpenFileName(
        this,
        i18n::tr("选择狂热运输 2 存档脚本文件 (.sav.lua)", "Select Transport Fever 2 Savegame Script (.sav.lua)"),
        startDir,
        i18n::tr("狂热运输 2 存档脚本 (*.sav.lua)", "Transport Fever 2 Savegame Scripts (*.sav.lua)"));
    if (!file.isEmpty()) {
        m_saveEdit->setText(QDir::toNativeSeparators(file));
    }
}

void NewProjectDialog::updatePreviewPath() {
    const QString name = m_nameEdit->text().trimmed();
    const QString dir = m_dirEdit->text().trimmed();
    if (name.isEmpty() || dir.isEmpty()) {
        m_previewLabel->setText(i18n::tr("项目文件预览：请选择项目文件夹并填写项目名称。",
                                         "Project file preview: Select a project folder and enter a project name."));
        return;
    }
    const QString fullPath = QDir::toNativeSeparators(
        QDir(QDir::fromNativeSeparators(dir)).filePath(name + QString::fromLatin1(kProjectFileExtension)));
    m_previewLabel->setText(i18n::tr("将生成项目文件：%1", "Project file to be created: %1").arg(fullPath));
}

void NewProjectDialog::onCreateClicked() {
    const QString name = m_nameEdit->text().trimmed();
    const QString dirPath = QDir::fromNativeSeparators(m_dirEdit->text().trimmed());
    const QString savePath = QDir::fromNativeSeparators(m_saveEdit->text().trimmed());

    QString nameErr;
    if (!isValidProjectFileName(name, &nameErr)) {
        QMessageBox::warning(this, i18n::tr("名称无效", "Invalid Project Name"), nameErr);
        m_nameEdit->setFocus();
        return;
    }
    if (dirPath.isEmpty()) {
        QMessageBox::warning(this, i18n::tr("信息不完整", "Missing Information"),
                             i18n::tr("请选择项目文件夹。", "Select a project folder."));
        m_dirEdit->setFocus();
        return;
    }
    if (savePath.isEmpty() || !QFileInfo::exists(savePath)) {
        QMessageBox::warning(this, i18n::tr("存档无效", "Invalid Savegame"),
                             i18n::tr("请选择一个存在的 .sav.lua 存档脚本文件。",
                                      "Select an existing .sav.lua savegame script file."));
        m_saveEdit->setFocus();
        return;
    }
    if (!savePath.endsWith(QStringLiteral(".sav.lua"), Qt::CaseInsensitive)) {
        QMessageBox::warning(
            this,
            i18n::tr("不支持的存档格式", "Unsupported Savegame Format"),
            i18n::tr("狂热运输 2 仅支持 .sav.lua 存档脚本文件（.sav 二进制文件无法解析），请重新选择。",
                     "Only .sav.lua savegame scripts are supported for Transport Fever 2. "
                     "Binary .sav files cannot be parsed. Please select a .sav.lua file."));
        m_saveEdit->setFocus();
        return;
    }

    QDir dir(dirPath);
    if (!dir.exists()) {
        const auto ans = QMessageBox::question(
            this,
            i18n::tr("创建目录", "Create Folder"),
            i18n::tr("目标文件夹不存在：\n%1\n\n是否立即创建？",
                     "The destination folder does not exist:\n%1\n\nCreate it now?")
                .arg(QDir::toNativeSeparators(dirPath)),
            QMessageBox::Yes | QMessageBox::No);
        if (ans != QMessageBox::Yes || !dir.mkpath(QStringLiteral("."))) {
            return;
        }
    }

    const QString projectFilePath = dir.filePath(name + QString::fromLatin1(kProjectFileExtension));
    if (QFileInfo::exists(projectFilePath)) {
        const auto overwrite = QMessageBox::question(
            this,
            i18n::tr("项目文件已存在", "Project File Already Exists"),
            i18n::tr("文件已存在：\n%1\n\n是否覆盖？",
                     "The file already exists:\n%1\n\nOverwrite it?")
                .arg(QDir::toNativeSeparators(projectFilePath)),
            QMessageBox::Yes | QMessageBox::No);
        if (overwrite != QMessageBox::Yes) {
            return;
        }
    }

    ProjectConfig cfg;
    cfg.formatVersion = kProjectFormatVersion;
    cfg.projectName = name;
    cfg.gameVersion = GameVersion::TransportFever2;
    cfg.projectDir = QDir::cleanPath(dir.absolutePath());
    cfg.projectFilePath = QDir::cleanPath(QFileInfo(projectFilePath).absoluteFilePath());
    cfg.saveFilePath = QDir::cleanPath(QFileInfo(savePath).absoluteFilePath());
    cfg.createdAt = QDateTime::currentDateTime();
    cfg.lastOpenedAt = cfg.createdAt;

    QString errMsg;
    if (!cfg.saveToFile(&errMsg)) {
        QMessageBox::critical(this, i18n::tr("创建失败", "Project Creation Failed"), errMsg);
        return;
    }

    m_result = cfg;
    accept();
}

}  // namespace tpft
