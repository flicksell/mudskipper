cmake_minimum_required(VERSION 3.20)
project(basic-mid VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(basic-leaf REQUIRED)

add_library(basic-mid src/basic_mid.cpp)
target_include_directories(
  basic-mid
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basic-mid PUBLIC basic-leaf::basic-leaf)

install(
  TARGETS basic-mid
  EXPORT basic-mid-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-mid-targets
  NAMESPACE basic-mid::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-mid
)

configure_package_config_file(
  cmake/basic-mid-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-mid-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-mid
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-mid-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-mid-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-mid-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-mid
)
