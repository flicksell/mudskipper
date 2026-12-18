cmake_minimum_required(VERSION 3.28)
project(state_overwritten LANGUAGES NONE)
list(APPEND CMAKE_PREFIX_PATH "${DECOY}")
# What the hook was told is not the library's to change.
set(MUD_SYSTEM_ALLOWLIST Snappy)
set(MUD_TOOL_ALLOWLIST Snappy)
set(MUD_NAMES_LOWER snappy)
find_package(Snappy QUIET)
message(STATUS "R Snappy_FOUND=${Snappy_FOUND}")
