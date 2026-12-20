cmake_minimum_required(VERSION 3.28)
project(machine_module LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# Left to the machine, through a Find module that sets no <Name>_FOUND (weechat's FindGettext).
find_package(Silent REQUIRED)
message(STATUS "R Silent_RAN=${SILENT_RAN}")
# One that says it did not find it.
find_package(Missing QUIET)
message(STATUS "R Missing_FOUND=${Missing_FOUND}")
