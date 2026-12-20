# A project whose own CMake builds vendored code from a local folder with ExternalProject_Add,
# as transmission does for libevent, miniupnpc and libpsl, and links what it installed.
cmake_minimum_required(VERSION 3.16)
project(external_project LANGUAGES C)

include(ExternalProject)

set(inner_prefix "${CMAKE_BINARY_DIR}/inner")
set(inner_lib "${inner_prefix}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}inner${CMAKE_STATIC_LIBRARY_SUFFIX}")
ExternalProject_Add(inner
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third-party/inner"
    INSTALL_DIR "${inner_prefix}"
    CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=<INSTALL_DIR> -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
    BUILD_BYPRODUCTS "${inner_lib}"
)
file(MAKE_DIRECTORY "${inner_prefix}/include")
add_library(inner_lib STATIC IMPORTED)
set_target_properties(inner_lib PROPERTIES
    IMPORTED_LOCATION "${inner_lib}"
    INTERFACE_INCLUDE_DIRECTORIES "${inner_prefix}/include")
add_dependencies(inner_lib inner)

add_executable(external-project main.c)
target_link_libraries(external-project PRIVATE inner_lib)
