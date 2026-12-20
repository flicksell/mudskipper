cmake_minimum_required(VERSION 3.28)
project(system_spelling LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# The machine's copies, where a Find module looks by itself.
list(APPEND CMAKE_SYSTEM_PREFIX_PATH "${DECOY}")
# As SFML's Window: its config file looks up the allowlist's `udev` as UDev, with a Find module
# of its own that searches the machine.
find_package(Win REQUIRED)
if(TARGET UDev::UDev)
  message(STATUS "R UDev::UDev=yes")
endif()
# Another spelling of an allowlist name, with no Find module of that spelling: the allowlist's.
find_package(SYSLIB)
message(STATUS "R SYSLIB_FOUND=${SYSLIB_FOUND}")
