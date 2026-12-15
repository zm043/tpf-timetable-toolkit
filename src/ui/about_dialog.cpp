#include "ui/about_dialog.h"

#include "core/i18n.h"
#include "ui/theme.h"

#include <QCoreApplication>
#include <QDialog>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>
#include <QVersionNumber>

#include <memory>

namespace tpft {
namespace {

QString loadFullChangelogMarkdown() {
    QFile f(QStringLiteral(":/CHANGELOG.md"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    return QString::fromUtf8(f.readAll());
}

// Extracts the "## v<version>..." section from CHANGELOG.md.
// Returns empty string if no matching heading is found.
QString extractVersionSection(const QString& fullMarkdown, const QString& version) {
    const QString target = version.trimmed();
    if (fullMarkdown.isEmpty() || target.isEmpty()) return QString();

    const QStringList lines = fullMarkdown.split(QLatin1Char('\n'));
    const QRegularExpression headingRe(
        QStringLiteral("^##\\s+v?([0-9]+(?:\\.[0-9]+)*)(?:\\s|\\(|$)")
    );

    const QVersionNumber targetVer = QVersionNumber::fromString(target);
    int startLine = -1;
    int endLine = lines.size();

    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines[i].trimmed();
        const QRegularExpressionMatch m = headingRe.match(line);
        if (!m.hasMatch()) continue;

        if (startLine < 0) {
            const QString found = m.captured(1);
            if (found == target ||
                (!targetVer.isNull() &&
                 QVersionNumber::compare(QVersionNumber::fromString(found), targetVer) == 0)) {
                startLine = i;
            }
        } else {
            endLine = i;
            break;
        }
    }

    if (startLine < 0) return QString();

    QStringList slice;
    for (int i = startLine; i < endLine; ++i) {
        slice.append(lines[i]);
    }
    return slice.join(QLatin1Char('\n')).trimmed();
}

void setChangelogMarkdown(QTextBrowser* browser, const QString& markdown) {
    auto* doc = new QTextDocument(browser);
    doc->setDefaultStyleSheet(QStringLiteral(
        "body { font-family: 'Segoe UI', 'Microsoft YaHei UI', 'PingFang SC', sans-serif; "
        "       font-size: 14px; color: #1E293B; line-height: 1.6; }"
        "h1 { font-size: 20px; color: #0F172A; margin-top: 4px; margin-bottom: 10px; }"
        "h2 { font-size: 16px; color: #1D4ED8; margin-top: 14px; margin-bottom: 6px; }"
        "h3 { font-size: 14px; color: #0F172A; margin-top: 10px; margin-bottom: 4px; }"
        "ul, ol { margin-top: 4px; margin-bottom: 8px; }"
        "li { margin-bottom: 4px; }"
        "code { background-color: #F1F5F9; color: #0F172A; padding: 1px 4px; }"
        "a { color: #2563EB; text-decoration: none; }"
    ));
    doc->setDocumentMargin(14);
    doc->setMarkdown(markdown, QTextDocument::MarkdownDialectGitHub);
    browser->setDocument(doc);
}

}  // namespace

void showChangelogDialog(QWidget* parent, const QString& highlightVersion) {
    const QString fullMd = loadFullChangelogMarkdown();
    if (fullMd.isEmpty()) return;

    const QString sectionMd = highlightVersion.isEmpty()
                                  ? QString()
                                  : extractVersionSection(fullMd, highlightVersion);
    const bool hasSection = !sectionMd.isEmpty();

    QDialog dlg(parent);
    dlg.setModal(true);
    dlg.resize(560, hasSection ? 420 : 520);
    dlg.setMinimumSize(460, 340);
    dlg.setWindowTitle(
        hasSection
            ? i18n::tr("更新公告 - v%1", "What's New - v%1").arg(highlightVersion)
            : i18n::tr("更新日志", "Release Notes"));

    auto* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);

    if (hasSection) {
        auto* banner = new QFrame(&dlg);
        banner->setStyleSheet(QStringLiteral(
            "QFrame { background: #EFF6FF; border: 1px solid #BFDBFE; border-radius: 8px; }"));
        auto* bannerLayout = new QHBoxLayout(banner);
        bannerLayout->setContentsMargins(14, 10, 14, 10);
        bannerLayout->setSpacing(12);

        auto* iconLabel = new QLabel(banner);
        iconLabel->setPixmap(theme::makeAppIcon().pixmap(32, 32));
        iconLabel->setFixedSize(32, 32);
        iconLabel->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
        bannerLayout->addWidget(iconLabel);

        auto* titleLabel = new QLabel(
            i18n::tr("已更新至 v%1 — 本次更新内容",
                     "Updated to v%1 — Release Highlights").arg(highlightVersion),
            banner);
        titleLabel->setFont(theme::font(theme::TextRole::Heading));
        titleLabel->setStyleSheet(QStringLiteral(
            "color: #1E3A8A; font-weight: 700; border: none; background: transparent;"));
        bannerLayout->addWidget(titleLabel, 1);

        root->addWidget(banner);
    }

    auto* viewer = new QTextBrowser(&dlg);
    viewer->setOpenExternalLinks(true);
    viewer->setFrameShape(QFrame::StyledPanel);
    viewer->setStyleSheet(QStringLiteral(
        "QTextBrowser { background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 6px; }"));
    setChangelogMarkdown(viewer, hasSection ? sectionMd : fullMd);
    root->addWidget(viewer, 1);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);

    if (hasSection) {
        auto* toggleBtn = new QPushButton(
            i18n::tr("查看全部历史版本", "View Full History"), &dlg);
        toggleBtn->setCursor(Qt::PointingHandCursor);
        toggleBtn->setProperty("variant", "subtle");
        auto showingFull = std::make_shared<bool>(false);
        QObject::connect(toggleBtn, &QPushButton::clicked, &dlg,
                         [viewer, toggleBtn, showingFull, sectionMd, fullMd]() {
                             *showingFull = !*showingFull;
                             setChangelogMarkdown(viewer, *showingFull ? fullMd : sectionMd);
                             toggleBtn->setText(
                                 *showingFull
                                     ? i18n::tr("仅看当前版本", "Current Version Only")
                                     : i18n::tr("查看全部历史版本", "View Full History"));
                         });
        btnRow->addWidget(toggleBtn);
    }

    btnRow->addStretch();

    auto* okBtn = new QPushButton(
        hasSection ? i18n::tr("我知道了", "Got It") : i18n::tr("关闭", "Close"), &dlg);
    okBtn->setDefault(true);
    okBtn->setMinimumWidth(92);
    okBtn->setMinimumHeight(32);
    okBtn->setCursor(Qt::PointingHandCursor);
    QObject::connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnRow->addWidget(okBtn);

    root->addLayout(btnRow);
    dlg.exec();
}

void maybeShowPostUpdateChangelog(QWidget* parent) {
    const QString curStr = QCoreApplication::applicationVersion().trimmed();
    if (curStr.isEmpty()) return;

    QSettings settings;
    const QString key = QStringLiteral("App/lastSeenVersion");
    const QString lastStr = settings.value(key).toString().trimmed();

    if (lastStr.isEmpty()) {
        // First-time install: record version quietly without popping up.
        settings.setValue(key, curStr);
        return;
    }

    const QVersionNumber curVer = QVersionNumber::fromString(curStr);
    const QVersionNumber lastVer = QVersionNumber::fromString(lastStr);
    if (curVer.isNull() || lastVer.isNull()) {
        settings.setValue(key, curStr);
        return;
    }

    if (QVersionNumber::compare(curVer, lastVer) > 0) {
        settings.setValue(key, curStr);
        const QPointer<QWidget> guard(parent);
        QTimer::singleShot(350, parent, [guard, curStr]() {
            if (!guard) return;
            showChangelogDialog(guard.data(), curStr);
        });
    } else if (lastStr != curStr) {
        settings.setValue(key, curStr);
    }
}

void showAboutDialog(QWidget* parent) {
    QDialog dlg(parent);
    dlg.setWindowTitle(i18n::tr("关于", "About"));
    dlg.setModal(true);
    dlg.setMinimumWidth(420);

    auto* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(24, 22, 24, 20);
    root->setSpacing(14);

    // Header: App Icon + Title & Version
    auto* headerLayout = new QHBoxLayout();
    headerLayout->setSpacing(14);

    auto* iconLabel = new QLabel(&dlg);
    iconLabel->setPixmap(theme::makeAppIcon().pixmap(48, 48));
    iconLabel->setFixedSize(48, 48);
    headerLayout->addWidget(iconLabel, 0, Qt::AlignTop);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(4);

    auto* appTitle = new QLabel(
        i18n::tr("狂热运输时刻表工具箱", "TPF Timetable Toolkit"), &dlg);
    appTitle->setFont(theme::font(theme::TextRole::Title));
    appTitle->setStyleSheet(QStringLiteral("color: #0F172A; font-weight: 700;"));
    titleCol->addWidget(appTitle);

    const QString version = QCoreApplication::applicationVersion().isEmpty()
                                ? QStringLiteral("1.0.1")
                                : QCoreApplication::applicationVersion();
    auto* versionLabel = new QLabel(QStringLiteral("Version %1").arg(version), &dlg);
    versionLabel->setFont(theme::font(theme::TextRole::Caption));
    versionLabel->setStyleSheet(QStringLiteral("color: #64748B;"));
    titleCol->addWidget(versionLabel);

    headerLayout->addLayout(titleCol, 1);
    root->addLayout(headerLayout);

    auto* sep = new QFrame(&dlg);
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet(QStringLiteral("color: #E2E8F0; background: #E2E8F0; max-height: 1px;"));
    root->addWidget(sep);

    // Body info (Chinese includes Bilibili homepage; English omits it)
    const QString bodyHtml = i18n::isEnglish()
        ? QStringLiteral(
              "<div style='line-height: 1.75; color: #1E293B;'>"
              "<b>Author:</b> zm043<br/>"
              "<b>GitHub:</b> <a href=\"https://github.com/zm043/tpf-timetable-toolkit\" "
              "style=\"color: #2563EB; text-decoration: none;\">"
              "https://github.com/zm043/tpf-timetable-toolkit</a><br/>"
              "<b>Email:</b> <a href=\"mailto:15800733391@163.com\" "
              "style=\"color: #2563EB; text-decoration: none;\">15800733391@163.com</a>"
              "</div>")
        : QStringLiteral(
              "<div style='line-height: 1.75; color: #1E293B;'>"
              "<b>作者：</b>今天学高代了吗<br/>"
              "<b>B站主页：</b><a href=\"https://space.bilibili.com/352468871\" "
              "style=\"color: #2563EB; text-decoration: none;\">"
              "https://space.bilibili.com/352468871</a><br/>"
              "<b>GitHub：</b><a href=\"https://github.com/zm043/tpf-timetable-toolkit\" "
              "style=\"color: #2563EB; text-decoration: none;\">"
              "https://github.com/zm043/tpf-timetable-toolkit</a><br/>"
              "<b>邮箱：</b><a href=\"mailto:15800733391@163.com\" "
              "style=\"color: #2563EB; text-decoration: none;\">15800733391@163.com</a>"
              "</div>");

    auto* infoLabel = new QLabel(bodyHtml, &dlg);
    infoLabel->setFont(theme::font(theme::TextRole::Body));
    infoLabel->setTextFormat(Qt::RichText);
    infoLabel->setTextInteractionFlags(Qt::TextBrowserInteraction);
    infoLabel->setOpenExternalLinks(true);
    infoLabel->setWordWrap(true);
    root->addWidget(infoLabel);

    // Footer buttons
    auto* btnLayout = new QHBoxLayout();
    auto* changelogBtn = new QPushButton(i18n::tr("更新日志", "Release Notes"), &dlg);
    changelogBtn->setMinimumHeight(32);
    changelogBtn->setCursor(Qt::PointingHandCursor);
    changelogBtn->setProperty("variant", "subtle");
    QObject::connect(changelogBtn, &QPushButton::clicked, &dlg, [&dlg]() {
        showChangelogDialog(&dlg);
    });
    btnLayout->addWidget(changelogBtn);
    btnLayout->addStretch();

    auto* okBtn = new QPushButton(i18n::tr("确定", "OK"), &dlg);
    okBtn->setDefault(true);
    okBtn->setMinimumWidth(84);
    okBtn->setMinimumHeight(32);
    okBtn->setCursor(Qt::PointingHandCursor);
    QObject::connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnLayout->addWidget(okBtn);
    root->addLayout(btnLayout);

    dlg.exec();
}

}  // namespace tpft
