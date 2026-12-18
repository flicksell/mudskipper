cmake_minimum_required(VERSION 3.16)
project(ix_leak_installed VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(IX_LEAK_EXPORT_PATH "" CACHE STRING "Existing external path to embed in an installed file")
option(IX_LEAK_IN_PC "Embed the path in an installed .pc file instead of .cmake" OFF)
option(IX_LEAK_IN_DOC_ONLY "Embed the path only in a share/doc text file" OFF)

add_library(ix-leak-installed src/ix_leak_installed.cpp)
add_library(IxLeakInstalled::ix-leak-installed ALIAS ix-leak-installed)
target_include_directories(ix-leak-installed PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(IX_LEAK_EXPORT_PATH AND NOT IX_LEAK_IN_DOC_ONLY AND NOT IX_LEAK_IN_PC)
    set(IX_CONFIG_LEAK_LINE "set(IX_LEAKED_EXTERNAL_PATH \"${IX_LEAK_EXPORT_PATH}\")")
else()
    set(IX_CONFIG_LEAK_LINE "")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxLeakInstalledConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/IxLeakInstalledConfig.cmake"
    @ONLY
)

install(TARGETS ix-leak-installed EXPORT IxLeakInstalledTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxLeakInstalledTargets
    FILE IxLeakInstalledTargets.cmake
    NAMESPACE IxLeakInstalled::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxLeakInstalled
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxLeakInstalledConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/IxLeakInstalledConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxLeakInstalledConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxLeakInstalled
)

if(IX_LEAK_EXPORT_PATH AND IX_LEAK_IN_PC AND NOT IX_LEAK_IN_DOC_ONLY)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ix-leak-installed.pc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/ix-leak-installed.pc"
        @ONLY
    )
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/ix-leak-installed.pc"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
    )
endif()

if(IX_LEAK_EXPORT_PATH AND IX_LEAK_IN_DOC_ONLY)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/README.txt.in"
        "${CMAKE_CURRENT_BINARY_DIR}/README.txt"
        @ONLY
    )
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/README.txt"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/ix-leak-installed
    )
endif()
