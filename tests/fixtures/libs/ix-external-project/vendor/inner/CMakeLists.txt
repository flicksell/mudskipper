# Configured by the outer build at build time, with only what ExternalProject_Add passes.
cmake_minimum_required(VERSION 3.16)
project(inner LANGUAGES C)

set(IX_EP_SEARCH_DIR "" CACHE STRING "Folder searched by a bare find_library")
if(IX_EP_SEARCH_DIR)
    find_library(IX_EP_LEAKED_LIB NAMES ix_decoy PATHS "${IX_EP_SEARCH_DIR}/lib" NO_DEFAULT_PATH
        REQUIRED)
endif()

configure_file(inner_info.h.in "${CMAKE_CURRENT_BINARY_DIR}/inner_info.h")
add_library(inner STATIC inner.c)
target_include_directories(inner PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
install(TARGETS inner ARCHIVE DESTINATION lib)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/inner_info.h" DESTINATION include)
