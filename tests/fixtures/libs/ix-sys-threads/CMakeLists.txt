cmake_minimum_required(VERSION 3.16)
project(ix_sys_threads VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_WRONG_CASE "Look up lowercase 'threads' instead of the allowlist's 'Threads'" OFF)

if(IX_WRONG_CASE)
    find_package(threads REQUIRED)
else()
    find_package(Threads REQUIRED)
endif()

add_library(ix-sys-threads src/ix_sys_threads.cpp)
add_library(IxSysThreads::ix-sys-threads ALIAS ix-sys-threads)
target_include_directories(ix-sys-threads PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-sys-threads PUBLIC Threads::Threads)

install(TARGETS ix-sys-threads EXPORT IxSysThreadsTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxSysThreadsTargets
    FILE IxSysThreadsTargets.cmake
    NAMESPACE IxSysThreads::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxSysThreads
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxSysThreadsConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxSysThreadsConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxSysThreadsConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxSysThreads
)
