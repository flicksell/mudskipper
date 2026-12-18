cmake_minimum_required(VERSION 3.16)
project(ix_needs_closure VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(IxBase REQUIRED)

add_library(ix-needs-closure src/ix_needs_closure.cpp)
add_library(IxNeedsClosure::ix-needs-closure ALIAS ix-needs-closure)
target_include_directories(ix-needs-closure PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-needs-closure PUBLIC IxBase::ix-base)

install(TARGETS ix-needs-closure EXPORT IxNeedsClosureTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxNeedsClosureTargets
    FILE IxNeedsClosureTargets.cmake
    NAMESPACE IxNeedsClosure::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxNeedsClosure
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxNeedsClosureConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxNeedsClosureConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxNeedsClosureConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxNeedsClosure
)
