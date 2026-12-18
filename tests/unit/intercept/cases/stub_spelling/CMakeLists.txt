cmake_minimum_required(VERSION 3.28)
project(stub_spelling LANGUAGES NONE)
list(APPEND CMAKE_PREFIX_PATH "${DECOY}")
# Refused: a stub LibeventConfig.cmake is written.
find_package(Libevent QUIET)
message(STATUS "R Libevent_FOUND=${Libevent_FOUND}")
# Another spelling, passed to the machine: a file system that ignores case would find the stub.
find_package(LibEvent QUIET)
message(STATUS "R LibEvent_FOUND=${LibEvent_FOUND} ${LibEvent_WHERE}")
