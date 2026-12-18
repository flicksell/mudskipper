cmake_minimum_required(VERSION 3.16)
project(ix_broken_config VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(ix-good src/ix_good.cpp)
target_include_directories(ix-good PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-good EXPORT IxGoodTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxGoodTargets
    FILE IxGoodTargets.cmake
    NAMESPACE IxGood::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxGood
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxGoodConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxGoodConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxGoodConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxGood
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxBrokenConfig.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxBroken
)
