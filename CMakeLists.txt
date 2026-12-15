cmake_minimum_required(VERSION 3.16)

project(tpf_timetable_toolkit VERSION 1.0.1 LANGUAGES CXX)

option(TPFT_BUILD_TESTS "Build focused data-layer tests" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui GuiPrivate Network Widgets Xml)
if(WIN32)
    find_package(Qt6 REQUIRED COMPONENTS OpenGLWidgets)
endif()

# Vendored QXlsx static library
file(GLOB QXLSX_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/QXlsx/header/*.h")
file(GLOB QXLSX_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/QXlsx/source/*.cpp")

add_library(QXlsx STATIC ${QXLSX_HEADERS} ${QXLSX_SOURCES})
target_include_directories(QXlsx PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/QXlsx/header")
target_link_libraries(QXlsx PUBLIC Qt6::Core Qt6::GuiPrivate)
if(MSVC)
    target_compile_options(QXlsx PRIVATE /utf-8)
endif()

set(PROJECT_SOURCES
    src/main.cpp
    src/core/types.h
    src/core/analyzer.h
    src/core/analyzer.cpp
    src/core/estimator.h
    src/core/estimator.cpp
    src/core/i18n.h
    src/core/i18n.cpp
    src/data/platform_scheduler.h
    src/data/platform_scheduler.cpp
    src/data/platform_writeback.cpp
    src/data/project_model.h
    src/data/project_model.cpp
    src/data/save_loader.h
    src/data/save_loader.cpp
    src/data/save_sync_stamp.h
    src/data/save_sync_stamp.cpp
    src/data/station_relations.h
    src/data/station_layout.h
    src/data/station_relations.cpp
    src/data/station_layout.cpp
    src/data/timetable_importer.h
    src/data/timetable_importer.cpp
    src/data/topology_builder.h
    src/data/topology_builder.cpp
    src/data/xlsx_exporter.h
    src/data/xlsx_exporter.cpp
    src/project/project_config.h
    src/project/project_config.cpp
    src/project/recent_projects.h
    src/project/recent_projects.cpp
    src/ui/about_dialog.h
    src/ui/about_dialog.cpp
    src/ui/csv_export_tab.h
    src/ui/csv_export_tab.cpp
    src/ui/door_anim_tab.h
    src/ui/door_anim_tab.cpp
    src/ui/help_dialog.h
    src/ui/help_dialog.cpp
    src/ui/import_review_dialog.h
    src/ui/import_review_dialog.cpp
    src/ui/launcher_window.h
    src/ui/launcher_window.cpp
    src/ui/station_manager.h
    src/ui/map_canvas.h
    src/ui/station_manager.cpp
    src/ui/map_canvas.cpp
    src/ui/new_project_dialog.h
    src/ui/new_project_dialog.cpp
    src/ui/profiler_tab.h
    src/ui/profiler_tab.cpp
    src/ui/project_window.h
    src/ui/project_window.cpp
    src/ui/standardizer_tab.h
    src/ui/standardizer_tab.cpp
    src/ui/station_layout_tab.h
    src/ui/station_layout_tab.cpp
    src/ui/station_layout_views.h
    src/ui/station_layout_views.cpp
    src/ui/theme.h
    src/ui/theme.cpp
    src/ui/timetable_import_tab.h
    src/ui/timetable_import_tab.cpp
    src/ui/timetable_tab.h
    src/ui/timetable_tab.cpp
    src/ui/update_dialog.h
    src/ui/update_dialog.cpp
    src/updater/update_checker.h
    src/updater/update_checker.cpp
    resources.qrc
)

if(WIN32)
    list(APPEND PROJECT_SOURCES resources/app_icon.rc)
elseif(APPLE)
    set(APP_ICON_MACOS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/app_icon.icns")
    set_source_files_properties(${APP_ICON_MACOS} PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )
    list(APPEND PROJECT_SOURCES ${APP_ICON_MACOS})
endif()

qt_add_executable(tpf_timetable_toolkit
    MANUAL_FINALIZATION
    ${PROJECT_SOURCES}
)

target_include_directories(tpf_timetable_toolkit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(tpf_timetable_toolkit PRIVATE Qt6::Network Qt6::Widgets Qt6::Xml QXlsx)
if(WIN32)
    target_link_libraries(tpf_timetable_toolkit PRIVATE Qt6::OpenGLWidgets)
endif()

if(MSVC)
    target_compile_options(tpf_timetable_toolkit PRIVATE /utf-8 /W4)
else()
    target_compile_options(tpf_timetable_toolkit PRIVATE -Wall -Wextra)
endif()

set_target_properties(tpf_timetable_toolkit PROPERTIES
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "TPF Timetable Toolkit"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.tpftimetabletoolkit.app"
    MACOSX_BUNDLE_ICON_FILE "app_icon.icns"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
)

qt_finalize_executable(tpf_timetable_toolkit)

# Standalone zero-Qt-dependency updater executable (replaces locked binaries after main app exits)
add_executable(tpft_updater
    src/updater/updater_main.cpp
)
if(WIN32)
    set_target_properties(tpft_updater PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_libraries(tpft_updater PRIVATE shell32)
endif()
if(MSVC)
    target_compile_options(tpft_updater PRIVATE /utf-8 /W4)
else()
    target_compile_options(tpft_updater PRIVATE -Wall -Wextra)
endif()

if(TPFT_BUILD_TESTS)
    enable_testing()
    add_executable(station_relations_tests
        tests/station_relations_test.cpp
        src/core/i18n.cpp
        src/data/station_layout.cpp
        src/data/station_relations.cpp
    )
    target_include_directories(station_relations_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(station_relations_tests PRIVATE Qt6::Core)
    if(MSVC)
        target_compile_options(station_relations_tests PRIVATE /utf-8 /W4)
    else()
        target_compile_options(station_relations_tests PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME station_relations_tests COMMAND station_relations_tests)
endif()
