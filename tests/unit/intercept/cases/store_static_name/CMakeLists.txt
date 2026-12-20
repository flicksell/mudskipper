cmake_minimum_required(VERSION 3.28)
project(store_static_name LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
message(STATUS "R before=${CMAKE_FIND_LIBRARY_SUFFIXES}")
# As ccache's FindZstd and FindHiredis: the libraries are looked up by the names they have on
# Linux and macOS.
find_package(Squash REQUIRED)
message(STATUS "R SQUASH_LIBRARY=${SQUASH_LIBRARY}")
message(STATUS "R SQUASH_EXTRA_LIBRARY=${SQUASH_EXTRA_LIBRARY}")
message(STATUS "R after=${CMAKE_FIND_LIBRARY_SUFFIXES}")
