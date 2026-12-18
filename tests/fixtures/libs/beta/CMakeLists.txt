# Fixture library: requires another package through find_package. `beta` exports `beta::beta`,
# which links `alpha::alpha` publicly, so its config file looks alpha up again for whoever
# uses it. beta_value() returns alpha_value() + 100: 111 with the fixture alpha.
cmake_minimum_required(VERSION 3.20)
project(beta VERSION 1.0.0 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(alpha 1.0 CONFIG REQUIRED)

add_library(beta src/beta.c)
add_library(beta::beta ALIAS beta)
target_include_directories(beta PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(beta PUBLIC alpha::alpha)

install(TARGETS beta EXPORT betaTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT betaTargets NAMESPACE beta:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/beta)
write_basic_package_version_file(betaConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(FILES cmake/betaConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/betaConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/beta)
