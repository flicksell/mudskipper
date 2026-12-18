cmake_minimum_required(VERSION 3.20)
project(basic-multi VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(alpha_part src/alpha_part.cpp)
target_include_directories(
  alpha_part
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

add_library(beta_part src/beta_part.cpp)
target_include_directories(
  beta_part
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS alpha_part beta_part
  EXPORT basic-multi-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-multi-targets
  NAMESPACE basic-multi::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-multi
)

configure_package_config_file(
  cmake/basic-multi-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-multi-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-multi
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-multi-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-multi-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-multi-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-multi
)
