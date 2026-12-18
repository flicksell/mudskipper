cmake_minimum_required(VERSION 3.20)
project(basic-find VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(custompkg src/basic_find.cpp)
target_include_directories(
  custompkg
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS custompkg
  EXPORT custompkg-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT custompkg-targets
  NAMESPACE custompkg::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/custompkg
)

configure_package_config_file(
  cmake/custompkg-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/custompkg-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/custompkg
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/custompkg-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/custompkg-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/custompkg-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/custompkg
)
