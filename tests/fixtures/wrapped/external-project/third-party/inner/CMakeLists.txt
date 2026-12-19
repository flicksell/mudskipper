# Configured by the outer build at build time, with only what ExternalProject_Add passes.
cmake_minimum_required(VERSION 3.16)
project(inner LANGUAGES C)

configure_file(inner_info.h.in "${CMAKE_CURRENT_BINARY_DIR}/inner_info.h")
add_library(inner STATIC inner.c)
target_include_directories(inner PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
install(TARGETS inner ARCHIVE DESTINATION lib)
install(FILES inner.h DESTINATION include)
