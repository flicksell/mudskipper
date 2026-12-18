cmake_minimum_required(VERSION 3.16)
project(ix_opt_promote VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(IxBase)
if(NOT IxBase_FOUND)
    message(FATAL_ERROR "IxBase was not found; cannot configure ix-opt-promote")
endif()

add_library(ix-opt-promote src/ix_opt_promote.cpp)
add_library(IxOptPromote::ix-opt-promote ALIAS ix-opt-promote)
target_include_directories(ix-opt-promote PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-opt-promote PUBLIC IxBase::ix-base)

install(TARGETS ix-opt-promote EXPORT IxOptPromoteTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxOptPromoteTargets
    FILE IxOptPromoteTargets.cmake
    NAMESPACE IxOptPromote::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOptPromote
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxOptPromoteConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxOptPromoteConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxOptPromoteConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOptPromote
)
