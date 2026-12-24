cmake_minimum_required(VERSION 3.16)
project(ix_env_probe VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CheckIncludeFileCXX)

foreach(_var IN ITEMS
    CPATH LIBRARY_PATH PKG_CONFIG_PATH CMAKE_PREFIX_PATH
    IxBase_ROOT IxBase_DIR CFLAGS CXXFLAGS)
    if(DEFINED ENV{${_var}})
        message(FATAL_ERROR "forbidden environment variable ${_var} leaked into configure: $ENV{${_var}}")
    endif()
endforeach()
# mud's own, which names the store's folders and nothing else.
if(DEFINED ENV{LDFLAGS} AND NOT "$ENV{LDFLAGS}" MATCHES "^-L[^ ]*/mud-home/store/ix-base-[0-9a-f]+/lib$")
    message(FATAL_ERROR "LDFLAGS leaked into configure: $ENV{LDFLAGS}")
endif()

check_include_file_cxx("ix_decoy_only.hpp" IX_FOUND_DECOY_HEADER)
if(IX_FOUND_DECOY_HEADER)
    message(FATAL_ERROR "decoy header ix_decoy_only.hpp was visible to the compiler")
endif()

find_library(IX_PROBE_DECOY_LIB NAMES ix_decoy)
if(IX_PROBE_DECOY_LIB)
    message(FATAL_ERROR "decoy library ix_decoy was visible to bare find_library: ${IX_PROBE_DECOY_LIB}")
endif()

find_package(IxBase REQUIRED)

add_library(ix-env-probe src/ix_env_probe.cpp)
add_library(IxEnvProbe::ix-env-probe ALIAS ix-env-probe)
target_include_directories(ix-env-probe PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-env-probe PUBLIC IxBase::ix-base)

install(TARGETS ix-env-probe EXPORT IxEnvProbeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxEnvProbeTargets
    FILE IxEnvProbeTargets.cmake
    NAMESPACE IxEnvProbe::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxEnvProbe
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxEnvProbeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxEnvProbeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxEnvProbeConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxEnvProbe
)
