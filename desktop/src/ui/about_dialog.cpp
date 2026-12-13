#include "ui/about_dialog.h"

#include "core/i18n.h"
#include "ui/theme.h"

#include <QCoreApplication>
#include <QDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace tpft {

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

    // Footer button
    auto* btnLayout = new QHBoxLayout();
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
