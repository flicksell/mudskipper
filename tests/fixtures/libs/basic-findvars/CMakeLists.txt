cmake_minimum_required(VERSION 3.20)
project(basic-findvars VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(basic-findvars src/basic_findvars.cpp)
target_include_directories(
  basic-findvars
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS basic-findvars
  EXPORT basic-findvars-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-findvars-targets
  NAMESPACE basic-findvars::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-findvars
)

configure_package_config_file(
  cmake/basic-findvars-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-findvars-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-findvars
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-findvars-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-findvars-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-findvars-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-findvars
)
