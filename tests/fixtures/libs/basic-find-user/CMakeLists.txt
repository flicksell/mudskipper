cmake_minimum_required(VERSION 3.20)
project(basic-find-user VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(custompkg REQUIRED)

add_library(basic-find-user src/basic_find_user.cpp)
target_include_directories(
  basic-find-user
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(basic-find-user PUBLIC custompkg::custompkg)

install(
  TARGETS basic-find-user
  EXPORT basic-find-user-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(
  EXPORT basic-find-user-targets
  NAMESPACE basic-find-user::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-find-user
)

configure_package_config_file(
  cmake/basic-find-user-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/basic-find-user-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-find-user
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/basic-find-user-config-version.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/basic-find-user-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/basic-find-user-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/basic-find-user
)
