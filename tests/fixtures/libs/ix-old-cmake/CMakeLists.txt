cmake_minimum_required(VERSION 2.8.12)
project(ix_old_cmake CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

find_package(IxBase REQUIRED)
find_package(IxOldMod MODULE REQUIRED)

add_library(ix-old-cmake src/ix_old_cmake.cpp)
target_include_directories(ix-old-cmake
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        "${IxOldMod_INCLUDE_DIR}"
)
target_link_libraries(ix-old-cmake PUBLIC IxBase::ix-base)

install(TARGETS ix-old-cmake EXPORT IxOldCmakeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxOldCmakeTargets
    FILE IxOldCmakeTargets.cmake
    NAMESPACE IxOldCmake::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOldCmake
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxOldCmakeConfigVersion.cmake"
    VERSION 1.0.0
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxOldCmakeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxOldCmakeConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOldCmake
)
