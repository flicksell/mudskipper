cmake_minimum_required(VERSION 3.20)
project(basic-leaf-alt VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(basic-leaf src/basic_leaf.cpp)
target_include_directories(
  basic-leaf
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS basic-leaf
  EXPORT basic-leaf-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-leaf-targets
  NAMESPACE basic-leaf::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-leaf
)

configure_package_config_file(
  cmake/basic-leaf-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-leaf-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-leaf
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-leaf-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-leaf-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-leaf-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-leaf
)
