# A library whose own CMake builds vendored code from a folder of its source with
# ExternalProject_Add, as transmission does for libevent and miniupnpc. The nested build's
# header says what that nested configure was given.
cmake_minimum_required(VERSION 3.16)
project(ix_external_project VERSION 1.0.0 LANGUAGES C)

include(ExternalProject)

# CMake's own nested check projects, as libjpeg-turbo's check_language(ASM_NASM) and the
# project-mode try_compile of others: their caches hold CMake's default install prefix.
include(CheckLanguage)
check_language(CXX)
try_compile(IX_EP_PROBE_BUILT "${CMAKE_BINARY_DIR}/probe" "${CMAKE_CURRENT_SOURCE_DIR}/vendor/probe" probe)
if(NOT IX_EP_PROBE_BUILT)
  message(FATAL_ERROR "the probe project did not build")
endif()

set(IX_EP_SEARCH_DIR "" CACHE STRING "Folder the nested build's bare find_library searches")

set(inner_prefix "${CMAKE_BINARY_DIR}/inner")
ExternalProject_Add(inner
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/inner"
    INSTALL_DIR "${inner_prefix}"
    CMAKE_ARGS
        -DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>
        -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -DIX_EP_SEARCH_DIR=${IX_EP_SEARCH_DIR}
    BUILD_BYPRODUCTS
        "${inner_prefix}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}inner${CMAKE_STATIC_LIBRARY_SUFFIX}"
)
file(MAKE_DIRECTORY "${inner_prefix}/include")

add_library(ix-external-project STATIC src/ix_external_project.c)
add_dependencies(ix-external-project inner)
target_include_directories(ix-external-project
    PRIVATE "${inner_prefix}/include"
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>
)

install(TARGETS ix-external-project ARCHIVE DESTINATION lib)
install(FILES include/ix_external_project.h DESTINATION include)
