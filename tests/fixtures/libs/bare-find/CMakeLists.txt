cmake_minimum_required(VERSION 3.20)
project(bare-find VERSION 1.0.0 LANGUAGES CXX)
# Looks its dependency up with find_library alone, as armadillo does its BLAS: mud sees no
# find_package, so only the index entry can say that it needs one.
find_library(SPLIT_CORE_LIBRARY NAMES split_core)
if(NOT SPLIT_CORE_LIBRARY)
  message(FATAL_ERROR "split_core was not found")
endif()
find_path(SPLIT_BASE_INCLUDE NAMES split_base.hpp REQUIRED)
add_library(bare_find STATIC bare.cpp)
target_include_directories(bare_find PRIVATE "${SPLIT_BASE_INCLUDE}")
install(TARGETS bare_find ARCHIVE DESTINATION lib)
install(FILES bare_find.hpp DESTINATION include)
