cmake_minimum_required(VERSION 3.16)
project(ix_forced_shared VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_BUILD_SHARED "Build shared library ignoring BUILD_SHARED_LIBS" ON)

if(IX_BUILD_SHARED)
    add_library(ix_forced_shared SHARED src/ix_forced_shared.cpp)
else()
    add_library(ix_forced_shared STATIC src/ix_forced_shared.cpp)
endif()

target_include_directories(ix_forced_shared PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix_forced_shared EXPORT IxForcedSharedTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxForcedSharedTargets
    FILE IxForcedSharedTargets.cmake
    NAMESPACE IxForcedShared::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxForcedShared
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxForcedSharedConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxForcedSharedConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxForcedSharedConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxForcedShared
)
