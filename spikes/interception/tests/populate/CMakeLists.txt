# Routes that download at configure time without passing the dependency provider.
cmake_minimum_required(VERSION 3.24)
project(populate LANGUAGES NONE)
include(FetchContent)
# 1. The pre-3.14 pattern, still common, and what CPM.cmake does on CMake < 3.30.3
#    and for DOWNLOAD_ONLY packages.
FetchContent_Declare(cxxopts URL https://github.com/jarro2783/cxxopts/archive/refs/tags/v3.2.0.tar.gz)
FetchContent_GetProperties(cxxopts)
if(NOT cxxopts_POPULATED)
  FetchContent_Populate(cxxopts)
endif()
message(STATUS "RESULT FetchContent_Populate: populated=${cxxopts_POPULATED} has_source=$<0:>")
if(EXISTS "${cxxopts_SOURCE_DIR}/CMakeLists.txt")
  message(STATUS "RESULT FetchContent_Populate downloaded the source: YES")
else()
  message(STATUS "RESULT FetchContent_Populate downloaded the source: NO")
endif()
# 2. A plain download.
file(DOWNLOAD https://raw.githubusercontent.com/cpm-cmake/CPM.cmake/v0.40.2/cmake/CPM.cmake
     "${CMAKE_BINARY_DIR}/CPM.cmake" STATUS st)
message(STATUS "RESULT file(DOWNLOAD) status: ${st}")
