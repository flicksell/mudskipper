# A project that downloads a CMake helper with its hash during its configure, as projects fetch
# CPM.cmake with CPM's get_cpm.cmake, and includes it.
cmake_minimum_required(VERSION 3.20)
project(download_hashed C)
set(HELPER_URL "http://127.0.0.1:9/helper.cmake" CACHE STRING "")
set(HELPER_SHA256 "" CACHE STRING "")
include(cmake/get_helper.cmake)
add_executable(download_hashed main.c)
target_compile_definitions(download_hashed PRIVATE "HELPER_VALUE=${HELPER_VALUE}")
