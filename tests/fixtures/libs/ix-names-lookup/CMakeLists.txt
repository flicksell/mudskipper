cmake_minimum_required(VERSION 3.16)
project(ix_names_lookup VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_NAMES_REQUIRED "Make the NAMES lookup REQUIRED" OFF)
set(IX_DECOY_DIR "" CACHE STRING "Directory holding a decoy package reachable via PATHS")

set(_ix_paths_args "")
if(IX_DECOY_DIR)
    list(APPEND _ix_paths_args PATHS "${IX_DECOY_DIR}")
endif()

if(IX_NAMES_REQUIRED)
    find_package(IxPrimary NAMES IxAltOne IxAltTwo REQUIRED ${_ix_paths_args})
else()
    find_package(IxPrimary NAMES IxAltOne IxAltTwo ${_ix_paths_args})
endif()

add_library(ix-names-lookup src/ix_names_lookup.cpp)
add_library(IxNamesLookup::ix-names-lookup ALIAS ix-names-lookup)
target_include_directories(ix-names-lookup PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(IxPrimary_FOUND)
    target_compile_definitions(ix-names-lookup PRIVATE IX_NAMES_WAS_FOUND=1)
endif()

install(TARGETS ix-names-lookup EXPORT IxNamesLookupTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxNamesLookupTargets
    FILE IxNamesLookupTargets.cmake
    NAMESPACE IxNamesLookup::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxNamesLookup
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxNamesLookupConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxNamesLookupConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxNamesLookupConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxNamesLookup
)
