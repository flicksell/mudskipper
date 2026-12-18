cmake_minimum_required(VERSION 3.20)
project(basic-modonly VERSION 1.3.1 LANGUAGES C)

include(GNUInstallDirs)

add_library(z STATIC src/z.c)
target_include_directories(
  z
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS z
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(FILES include/zlib.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  FILES cmake/ZLIBConfig.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ZLIB
)
