cmake_minimum_required(VERSION 3.16)
project(ix_fc_unmapped VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

option(IX_FC_FETCH_UNMAPPED "Attempt FetchContent of an unmapped URL under a known name" ON)

if(IX_FC_FETCH_UNMAPPED)
    FetchContent_Declare(
        ix-base
        GIT_REPOSITORY "https://example.invalid/unrelated/not-ix-base.git"
        GIT_TAG v1
    )
    FetchContent_MakeAvailable(ix-base)
endif()

add_library(ix-fc-unmapped src/ix_fc_unmapped.cpp)
add_library(IxFcUnmapped::ix-fc-unmapped ALIAS ix-fc-unmapped)
target_include_directories(ix-fc-unmapped PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-fc-unmapped EXPORT IxFcUnmappedTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxFcUnmappedTargets
    FILE IxFcUnmappedTargets.cmake
    NAMESPACE IxFcUnmapped::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxFcUnmapped
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxFcUnmappedConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxFcUnmappedConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxFcUnmappedConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxFcUnmapped
)
