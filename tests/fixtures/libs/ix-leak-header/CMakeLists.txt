cmake_minimum_required(VERSION 3.16)
project(ix_leak_header VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(IX_LEAK_INC_DIR "" CACHE STRING "Directory added to include search path for header leak test")

add_library(ix-leak-header src/ix_leak_header.cpp)
add_library(IxLeakHeader::ix-leak-header ALIAS ix-leak-header)
target_include_directories(ix-leak-header PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(IX_LEAK_INC_DIR)
    target_compile_definitions(ix-leak-header PRIVATE IX_USE_DECOY_HEADER=1)
    target_include_directories(ix-leak-header PRIVATE "${IX_LEAK_INC_DIR}")
endif()

install(TARGETS ix-leak-header EXPORT IxLeakHeaderTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxLeakHeaderTargets
    FILE IxLeakHeaderTargets.cmake
    NAMESPACE IxLeakHeader::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxLeakHeader
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxLeakHeaderConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxLeakHeaderConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxLeakHeaderConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxLeakHeader
)
