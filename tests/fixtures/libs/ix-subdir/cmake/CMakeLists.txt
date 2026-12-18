cmake_minimum_required(VERSION 3.16)
project(ix_subdir VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(ix-subdir ../src/ix_subdir.cpp)
add_library(IxSubdir::ix-subdir ALIAS ix-subdir)
target_include_directories(ix-subdir PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-subdir EXPORT IxSubdirTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY ../include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxSubdirTargets
    FILE IxSubdirTargets.cmake
    NAMESPACE IxSubdir::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxSubdir
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxSubdirConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/IxSubdirConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxSubdirConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxSubdir
)
