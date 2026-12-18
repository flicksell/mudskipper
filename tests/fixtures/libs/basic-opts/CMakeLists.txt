cmake_minimum_required(VERSION 3.20)
project(basic-opts VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(BASIC_FLAG "Enable flag" OFF)
set(BASIC_NUM 1 CACHE STRING "Numeric option")
set(BASIC_LABEL "default" CACHE STRING "String option")

if(BASIC_FLAG)
  set(BASIC_FLAG_INT 1)
else()
  set(BASIC_FLAG_INT 0)
endif()

configure_file(
  src/basic_opts_cfg.hpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/basic_opts_cfg.hpp
  @ONLY
)

add_library(basic-opts src/basic_opts.cpp)
target_include_directories(
  basic-opts
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)

install(
  TARGETS basic-opts
  EXPORT basic-opts-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-opts-targets
  NAMESPACE basic-opts::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-opts
)

configure_package_config_file(
  cmake/basic-opts-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-opts-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-opts
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-opts-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-opts-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-opts-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-opts
)
