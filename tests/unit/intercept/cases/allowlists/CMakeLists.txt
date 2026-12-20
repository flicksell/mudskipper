cmake_minimum_required(VERSION 3.28)
project(allowlists LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(SysLib)
message(STATUS "R SysLib_FOUND=${SysLib_FOUND}")
find_package(HelperTool QUIET)
message(STATUS "R HelperTool_FOUND=${HelperTool_FOUND}")
find_package(SysMissing QUIET)
message(STATUS "R SysMissing_FOUND=${SysMissing_FOUND}")
# The system allowlist is compared without regard to case; with no Find module of this
# spelling, the allowlist's is searched for.
find_package(syslib QUIET)
message(STATUS "R syslib_FOUND=${syslib_FOUND}")
# No interpreter was chosen, so Python3 is not on the tool allowlist.
find_package(Python3 QUIET)
message(STATUS "R Python3_FOUND=${Python3_FOUND}")
