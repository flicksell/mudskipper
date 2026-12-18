cmake_minimum_required(VERSION 3.16)
project(ix_pc_provider VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(ix-pc-provider src/ix_pc_provider.cpp)
add_library(IxPcProvider::ix-pc-provider ALIAS ix-pc-provider)
target_include_directories(ix-pc-provider PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ix-pc-provider.pc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/ix-pc-provider.pc"
    @ONLY
)

install(TARGETS ix-pc-provider EXPORT IxPcProviderTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxPcProviderTargets
    FILE IxPcProviderTargets.cmake
    NAMESPACE IxPcProvider::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxPcProvider
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxPcProviderConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxPcProviderConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxPcProviderConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxPcProvider
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/ix-pc-provider.pc"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)
