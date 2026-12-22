cmake_minimum_required(VERSION 3.20)
project(long-paths VERSION 1.0.0 LANGUAGES CXX)
# A target whose name makes the path of its object files longer than the compiler is said to
# take. The library's function returns 2 when CMake was told to shorten them, else 1.
set(CMAKE_OBJECT_PATH_MAX 128)
string(REPEAT "long_" 20 long)
add_library(${long} STATIC long_paths.cpp)
set_target_properties(${long} PROPERTIES OUTPUT_NAME long_paths EXPORT_NAME long)
if(CMAKE_INTERMEDIATE_DIR_STRATEGY STREQUAL "SHORT")
  target_compile_definitions(${long} PRIVATE LONG_PATHS_VALUE=2)
else()
  target_compile_definitions(${long} PRIVATE LONG_PATHS_VALUE=1)
endif()
target_include_directories(${long} PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>)
install(FILES include/long_paths.hpp DESTINATION include)
install(TARGETS ${long} EXPORT long-paths-config ARCHIVE DESTINATION lib)
install(EXPORT long-paths-config NAMESPACE long-paths:: DESTINATION lib/cmake/long-paths)
