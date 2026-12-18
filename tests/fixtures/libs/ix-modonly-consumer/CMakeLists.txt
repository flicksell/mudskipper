cmake_minimum_required(VERSION 3.16)
project(ix_modonly_consumer VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_FORCE_CONFIG "Pass CONFIG directly to find_package(ZLIB)" OFF)
set(IX_ZLIB_NAME "ZLIB" CACHE STRING "Package name passed to find_package for zlib")

set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ON)
if(IX_FORCE_CONFIG)
    find_package(${IX_ZLIB_NAME} CONFIG REQUIRED)
else()
    find_package(${IX_ZLIB_NAME} REQUIRED)
endif()

add_library(ix-modonly-consumer src/ix_modonly_consumer.cpp)
add_library(IxModonlyConsumer::ix-modonly-consumer ALIAS ix-modonly-consumer)
target_include_directories(ix-modonly-consumer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-modonly-consumer PRIVATE ZLIB::ZLIB)

install(TARGETS ix-modonly-consumer EXPORT IxModonlyConsumerTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxModonlyConsumerTargets
    FILE IxModonlyConsumerTargets.cmake
    NAMESPACE IxModonlyConsumer::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxModonlyConsumer
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxModonlyConsumerConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxModonlyConsumerConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxModonlyConsumerConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxModonlyConsumer
)
