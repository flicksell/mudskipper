cmake_minimum_required(VERSION 3.20)
project(basic-script VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(basic-script src/basic_script.cpp)
target_include_directories(
  basic-script
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS basic-script
  EXPORT basic-script-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-script-targets
  NAMESPACE basic-script::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-script
)

configure_package_config_file(
  cmake/basic-script-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-script-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-script
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-script-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-script-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-script-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-script
)

# Written by an install script, as Catch2 writes its .pc files: DESTDIR joined to the prefix,
# which must be the entry's final place.
install(CODE [[file(WRITE "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/share/basic-script/prefix.txt" "${CMAKE_INSTALL_PREFIX}")]])
