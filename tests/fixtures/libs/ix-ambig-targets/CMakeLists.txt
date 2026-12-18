cmake_minimum_required(VERSION 3.16)
project(ix_ambig_targets VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(alpha src/alpha.cpp)
target_include_directories(alpha PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

add_library(beta src/beta.cpp)
target_include_directories(beta PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS alpha beta EXPORT IxAmbigTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxAmbigTargets
    FILE IxAmbigTargets.cmake
    NAMESPACE IxAmbig::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxAmbig
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxAmbigConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxAmbigConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxAmbigConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxAmbig
)
