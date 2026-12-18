cmake_minimum_required(VERSION 3.16)
project(ix_lib_and_exe VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(core src/core.cpp)
target_include_directories(core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

add_executable(helper_cli src/cli.cpp)
target_link_libraries(helper_cli PRIVATE core)

install(TARGETS core helper_cli EXPORT IxLibAndExeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxLibAndExeTargets
    FILE IxLibAndExeTargets.cmake
    NAMESPACE IxLibAndExe::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxLibAndExe
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxLibAndExeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxLibAndExeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxLibAndExeConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxLibAndExe
)
