cmake_minimum_required(VERSION 3.28)
project(own_zlib LANGUAGES C)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# The machine's zlib: the SDK's or /usr's, and one where a search is pointed.
list(APPEND CMAKE_PREFIX_PATH "${DECOY}")
# The library's own FindZLIB.cmake, for a name that means a mud package.
find_package(ZLIB REQUIRED)
message(STATUS "R ZLIB_INCLUDE_DIR=${ZLIB_INCLUDE_DIR}")
message(STATUS "R ZLIB_LIBRARY=${ZLIB_LIBRARY}")
