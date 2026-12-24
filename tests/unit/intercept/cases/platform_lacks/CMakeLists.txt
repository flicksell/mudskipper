cmake_minimum_required(VERSION 3.28)
project(platform_lacks LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(XCB QUIET)
find_library(LATER_LIB NAMES xcb-later PATHS "${ROOT}/nowhere" NO_DEFAULT_PATH)
find_library(LATER_LIB NAMES xcb-later PATHS "${ROOT}/lib" NO_DEFAULT_PATH)
find_path(XCB_HEADER xcb/xcb_cursor.h PATHS "${ROOT}/include" NO_DEFAULT_PATH)
# Another package's file, which looks for more than this project needs.
include("${OTHER}/module.cmake")
