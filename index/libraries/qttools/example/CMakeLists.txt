# A small Qt Widgets application as projects write one: a database, translations and an SVG in
# its resources, and components that come from three packages (qt, qtsvg, qttools).
cmake_minimum_required(VERSION 3.21)
project(corpus-qt-widgets VERSION 0.1.0 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets Sql Svg LinguistTools)
qt_standard_project_setup()

qt_add_executable(corpus-qt-widgets main.cpp)
target_link_libraries(corpus-qt-widgets PRIVATE Qt6::Widgets Qt6::Sql Qt6::Svg)
qt_add_translations(corpus-qt-widgets TS_FILES app_de.ts RESOURCE_PREFIX "/i18n")
qt_add_resources(corpus-qt-widgets data PREFIX "/" FILES logo.svg)
# It runs where there is no display.
qt_import_plugins(corpus-qt-widgets INCLUDE Qt6::QOffscreenIntegrationPlugin)
