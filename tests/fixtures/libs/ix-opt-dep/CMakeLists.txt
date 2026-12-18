cmake_minimum_required(VERSION 3.16)
project(ix_opt_dep VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(ix-opt-dep src/ix_opt_dep.cpp)
add_library(IxOptDep::ix-opt-dep ALIAS ix-opt-dep)
target_include_directories(ix-opt-dep PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-opt-dep EXPORT IxOptDepTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxOptDepTargets
    FILE IxOptDepTargets.cmake
    NAMESPACE IxOptDep::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOptDep
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxOptDepConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxOptDepConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxOptDepConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOptDep
)
