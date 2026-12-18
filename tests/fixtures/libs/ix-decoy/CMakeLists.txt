cmake_minimum_required(VERSION 3.16)
project(ix_decoy VERSION 1.2.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(IX_DECOY_VERSION "1.2.0" CACHE STRING "Package version advertised by decoy IxBase")

add_library(ix-base STATIC src/ix_decoy.cpp)
target_include_directories(ix-base PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

add_library(ix_decoy STATIC src/ix_decoy_extra.cpp)
target_include_directories(ix_decoy PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-base EXPORT IxBaseTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(TARGETS ix_decoy
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxBaseTargets
    FILE IxBaseTargets.cmake
    NAMESPACE IxBase::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxBase
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxBaseConfigVersion.cmake"
    VERSION ${IX_DECOY_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxBaseConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxBaseConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxBase
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxOptDepConfig.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOptDep
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxAltOneConfig.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxAltOne
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ix-decoy.pc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/ix-decoy.pc"
    @ONLY
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/ix-decoy.pc"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)
