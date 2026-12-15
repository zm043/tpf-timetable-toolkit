#include "core/i18n.h"
#include "ui/launcher_window.h"
#include "ui/theme.h"

#include <QApplication>
#ifdef Q_OS_WIN
#include <QSurfaceFormat>
#endif

int main(int argc, char* argv[]) {
#ifdef Q_OS_WIN
    // Enable 4x MSAA hardware OpenGL acceleration for QOpenGLWidget viewports on Windows
    QSurfaceFormat glFmt = QSurfaceFormat::defaultFormat();
    glFmt.setSamples(4);
    glFmt.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    QSurfaceFormat::setDefaultFormat(glFmt);
#endif

    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("TPFTimetableToolkit"));
    app.setApplicationName(QStringLiteral("TPF Timetable Toolkit"));
    app.setApplicationVersion(QStringLiteral("1.0.1"));
    tpft::i18n::init();
    tpft::theme::applyAppTheme(app);
    app.setWindowIcon(tpft::theme::makeAppIcon());

    tpft::LauncherWindow launcher;
    launcher.show();

    return app.exec();
}
