cmake_minimum_required(VERSION 3.16)
project(ix_pc_consumer VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(DEFINED ENV{PKG_CONFIG_PATH})
    message(FATAL_ERROR "PKG_CONFIG_PATH must not be in the build environment: $ENV{PKG_CONFIG_PATH}")
endif()

find_package(IxPcProvider REQUIRED)
find_package(PkgConfig QUIET)

set(_used_pc 0)
if(PkgConfig_FOUND)
    pkg_check_modules(IX_PC_STORE REQUIRED ix-pc-provider)
    pkg_check_modules(IX_PC_DECOY QUIET ix-decoy)
    if(IX_PC_DECOY_FOUND)
        message(FATAL_ERROR "pkg-config must not see decoy ix-decoy from user PKG_CONFIG_PATH")
    endif()
    set(_used_pc 1)
endif()

add_library(ix-pc-consumer src/ix_pc_consumer.cpp)
add_library(IxPcConsumer::ix-pc-consumer ALIAS ix-pc-consumer)
target_include_directories(ix-pc-consumer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-pc-consumer PUBLIC IxPcProvider::ix-pc-provider)
target_compile_definitions(ix-pc-consumer PRIVATE IX_PC_USED_PKGCONFIG=${_used_pc})

install(TARGETS ix-pc-consumer EXPORT IxPcConsumerTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxPcConsumerTargets
    FILE IxPcConsumerTargets.cmake
    NAMESPACE IxPcConsumer::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxPcConsumer
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxPcConsumerConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxPcConsumerConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxPcConsumerConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxPcConsumer
)
