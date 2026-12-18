cmake_minimum_required(VERSION 3.16)
project(ix_base VERSION 1.2.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(ix-base src/ix_base.cpp)
add_library(IxBase::ix-base ALIAS ix-base)
target_include_directories(ix-base PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-base EXPORT IxBaseTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxBaseTargets
    FILE IxBaseTargets.cmake
    NAMESPACE IxBase::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxBase
)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxBaseConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/IxBaseConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxBase
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxBaseConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/IxBaseConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxBaseConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxBase
)
