cmake_minimum_required(VERSION 3.20)
project(basic-subdir VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(basic-subdir src/basic_subdir.cpp)
target_include_directories(
  basic-subdir
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS basic-subdir
  EXPORT basic-subdir-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-subdir-targets
  NAMESPACE basic-subdir::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-subdir
)

configure_package_config_file(
  cmake/basic-subdir-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-subdir-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-subdir
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-subdir-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-subdir-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-subdir-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-subdir
)
