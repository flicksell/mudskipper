cmake_minimum_required(VERSION 3.20)
project(basic-cpp VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(basic-cpp src/basic_cpp.cpp)
target_include_directories(
  basic-cpp
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS basic-cpp
  EXPORT basic-cpp-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-cpp-targets
  NAMESPACE basic-cpp::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-cpp
)

configure_package_config_file(
  cmake/basic-cpp-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-cpp-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-cpp
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-cpp-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-cpp-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-cpp-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-cpp
)
