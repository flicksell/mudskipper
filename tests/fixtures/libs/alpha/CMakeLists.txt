# Fixture library: a plain library with install rules and a config package, `alpha`, that
# exports `alpha::alpha`. It needs nothing else. alpha_value() returns 11.
cmake_minimum_required(VERSION 3.20)
project(alpha VERSION 1.0.0 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(alpha src/alpha.c)
add_library(alpha::alpha ALIAS alpha)
target_include_directories(alpha PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

install(TARGETS alpha EXPORT alphaTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT alphaTargets FILE alphaConfig.cmake NAMESPACE alpha::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/alpha)
write_basic_package_version_file(alphaConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/alphaConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/alpha)
