cmake_minimum_required(VERSION 3.20)
project(basic-shared VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(BASIC_DYNAMIC "Build shared library" ON)

if(BASIC_DYNAMIC)
  add_library(basic-shared SHARED src/basic_shared.cpp)
else()
  add_library(basic-shared STATIC src/basic_shared.cpp)
endif()

target_include_directories(
  basic-shared
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(
  TARGETS basic-shared
  EXPORT basic-shared-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-shared-targets
  NAMESPACE basic-shared::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-shared
)

configure_package_config_file(
  cmake/basic-shared-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-shared-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-shared
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-shared-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-shared-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-shared-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-shared
)
