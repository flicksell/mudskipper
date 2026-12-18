cmake_minimum_required(VERSION 3.20)
project(basic-dev VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(basic-dev src/basic_dev.cpp)
target_include_directories(
  basic-dev
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS basic-dev
  EXPORT basic-dev-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-dev-targets
  NAMESPACE basic-dev::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-dev
)

configure_package_config_file(
  cmake/basic-dev-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-dev-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-dev
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-dev-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-dev-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-dev-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-dev
)
