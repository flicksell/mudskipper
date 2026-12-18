cmake_minimum_required(VERSION 3.28)
project(library_module LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake" "${DECOY}/cmake")
find_package(CMathX REQUIRED)
message(STATUS "R CMathX_FOUND=${CMathX_FOUND}")
find_package(OwnMissing QUIET)
message(STATUS "R OwnMissing_FOUND=${OwnMissing_FOUND}")
# Not the library's own: it lies outside its tree.
find_package(Outside QUIET)
message(STATUS "R Outside_FOUND=${Outside_FOUND}")
# Spelled otherwise than the library's file.
find_package(cmathx QUIET)
message(STATUS "R cmathx_FOUND=${cmathx_FOUND}")
