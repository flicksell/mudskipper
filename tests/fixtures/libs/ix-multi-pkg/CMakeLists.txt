cmake_minimum_required(VERSION 3.16)
project(ix_multi_pkg VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(core_impl src/core.cpp)
target_include_directories(core_impl PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

add_library(IxMultiExtra src/extra.cpp)
target_include_directories(IxMultiExtra PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS core_impl EXPORT IxMultiCoreTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(TARGETS IxMultiExtra EXPORT IxMultiExtraTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(EXPORT IxMultiCoreTargets
    FILE IxMultiCoreTargets.cmake
    NAMESPACE IxMultiCore::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxMultiCore
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxMultiCoreConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxMultiCoreConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxMultiCoreConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxMultiCore
)

install(EXPORT IxMultiExtraTargets
    FILE IxMultiExtraTargets.cmake
    NAMESPACE IxMultiExtra::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxMultiExtra
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxMultiExtraConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxMultiExtraConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxMultiExtraConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxMultiExtra
)
