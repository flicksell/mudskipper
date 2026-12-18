cmake_minimum_required(VERSION 3.20)
project(basic-slow VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 0.6)

add_library(basic-slow src/basic_slow.cpp)
target_include_directories(
  basic-slow
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS basic-slow
  EXPORT basic-slow-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-slow-targets
  NAMESPACE basic-slow::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-slow
)

configure_package_config_file(
  cmake/basic-slow-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-slow-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-slow
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-slow-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-slow-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-slow-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-slow
)
