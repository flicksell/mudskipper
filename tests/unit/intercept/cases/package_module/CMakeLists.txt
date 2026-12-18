cmake_minimum_required(VERSION 3.28)
project(package_module LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# Brotli means a mud package: the library's own module for it would search the machine.
find_package(Brotli QUIET)
message(STATUS "R Brotli_FOUND=${Brotli_FOUND}")
message(STATUS "R BROTLI_LIBRARY=${BROTLI_LIBRARY}")
# LibM means none: its own module runs.
find_package(LibM QUIET)
message(STATUS "R LibM_FOUND=${LibM_FOUND}")
