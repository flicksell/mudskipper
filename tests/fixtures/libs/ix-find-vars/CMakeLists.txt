cmake_minimum_required(VERSION 3.16)
project(ix_find_vars VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(ix-find-vars src/ix_find_vars.cpp)
add_library(IxFindVars::ix-find-vars ALIAS ix-find-vars)
target_include_directories(ix-find-vars PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-find-vars EXPORT IxFindVarsTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxFindVarsTargets
    FILE IxFindVarsTargets.cmake
    NAMESPACE IxFindVars::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxFindVars
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxFindVarsConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxFindVarsConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxFindVarsConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxFindVars
)
