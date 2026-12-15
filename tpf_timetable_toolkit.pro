QT += core gui gui-private network widgets xml
win32 {
    QT += openglwidgets
}

CONFIG += c++17
TARGET = tpf_timetable_toolkit
TEMPLATE = app

msvc {
    QMAKE_CXXFLAGS += /utf-8 /W4
} else {
    QMAKE_CXXFLAGS += -Wall -Wextra
}

INCLUDEPATH += $$PWD/src $$PWD/third_party/QXlsx/header

HEADERS += \
    $$files($$PWD/third_party/QXlsx/header/*.h) \
    src/core/types.h \
    src/core/analyzer.h \
    src/core/estimator.h \
    src/core/i18n.h \
    src/data/platform_scheduler.h \
    src/data/project_model.h \
    src/data/save_loader.h \
    src/data/save_sync_stamp.h \
    src/data/station_relations.h \
    src/data/station_layout.h \
    src/data/timetable_importer.h \
    src/data/topology_builder.h \
    src/data/xlsx_exporter.h \
    src/project/project_config.h \
    src/project/recent_projects.h \
    src/ui/about_dialog.h \
    src/ui/csv_export_tab.h \
    src/ui/door_anim_tab.h \
    src/ui/help_dialog.h \
    src/ui/import_review_dialog.h \
    src/ui/launcher_window.h \
    src/ui/station_manager.h \
    src/ui/map_canvas.h \
    src/ui/new_project_dialog.h \
    src/ui/profiler_tab.h \
    src/ui/project_window.h \
    src/ui/standardizer_tab.h \
    src/ui/station_layout_tab.h \
    src/ui/station_layout_views.h \
    src/ui/theme.h \
    src/ui/timetable_import_tab.h \
    src/ui/timetable_tab.h \
    src/ui/update_dialog.h \
    src/updater/update_checker.h

SOURCES += \
    $$files($$PWD/third_party/QXlsx/source/*.cpp) \
    src/main.cpp \
    src/core/analyzer.cpp \
    src/core/estimator.cpp \
    src/core/i18n.cpp \
    src/data/platform_scheduler.cpp \
    src/data/platform_writeback.cpp \
    src/data/project_model.cpp \
    src/data/save_loader.cpp \
    src/data/save_sync_stamp.cpp \
    src/data/station_relations.cpp \
    src/data/station_layout.cpp \
    src/data/timetable_importer.cpp \
    src/data/topology_builder.cpp \
    src/data/xlsx_exporter.cpp \
    src/project/project_config.cpp \
    src/project/recent_projects.cpp \
    src/ui/about_dialog.cpp \
    src/ui/csv_export_tab.cpp \
    src/ui/door_anim_tab.cpp \
    src/ui/help_dialog.cpp \
    src/ui/import_review_dialog.cpp \
    src/ui/launcher_window.cpp \
    src/ui/station_manager.cpp \
    src/ui/map_canvas.cpp \
    src/ui/new_project_dialog.cpp \
    src/ui/profiler_tab.cpp \
    src/ui/project_window.cpp \
    src/ui/standardizer_tab.cpp \
    src/ui/station_layout_tab.cpp \
    src/ui/station_layout_views.cpp \
    src/ui/theme.cpp \
    src/ui/timetable_import_tab.cpp \
    src/ui/timetable_tab.cpp \
    src/ui/update_dialog.cpp \
    src/updater/update_checker.cpp

RESOURCES += \
    resources.qrc

win32 {
    RC_ICONS = resources/icons/app_icon.ico
}

macx {
    ICON = resources/icons/app_icon.icns
}
