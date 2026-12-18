cmake_minimum_required(VERSION 3.16)
project(ix_closure_top VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Deliberately does NOT call find_package(IxBase): relies on mud loading the closure first.
find_package(IxNeedsClosure REQUIRED)

add_library(ix-closure-top src/ix_closure_top.cpp)
add_library(IxClosureTop::ix-closure-top ALIAS ix-closure-top)
target_include_directories(ix-closure-top PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-closure-top PUBLIC IxNeedsClosure::ix-needs-closure)

install(TARGETS ix-closure-top EXPORT IxClosureTopTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxClosureTopTargets
    FILE IxClosureTopTargets.cmake
    NAMESPACE IxClosureTop::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxClosureTop
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxClosureTopConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxClosureTopConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxClosureTopConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxClosureTop
)
