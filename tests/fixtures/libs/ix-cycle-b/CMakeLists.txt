cmake_minimum_required(VERSION 3.16)
project(ix_cycle_b VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_CYCLE_OPT "Look up IxCycleA optionally" OFF)

if(IX_CYCLE_OPT)
    find_package(IxCycleA)
else()
    find_package(IxCycleA REQUIRED)
endif()

add_library(ix-cycle-b src/ix_cycle_b.cpp)
add_library(IxCycleB::ix-cycle-b ALIAS ix-cycle-b)
target_include_directories(ix-cycle-b PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(IxCycleA_FOUND)
    target_compile_definitions(ix-cycle-b PRIVATE IX_CYCLE_HAS_A=1)
    target_link_libraries(ix-cycle-b PRIVATE IxCycleA::ix-cycle-a)
    set(IX_CYCLE_B_FIND_A "include(CMakeFindDependencyMacro)\nfind_dependency(IxCycleA)")
else()
    set(IX_CYCLE_B_FIND_A "")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxCycleBConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/IxCycleBConfig.cmake"
    @ONLY
)

install(TARGETS ix-cycle-b EXPORT IxCycleBTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxCycleBTargets
    FILE IxCycleBTargets.cmake
    NAMESPACE IxCycleB::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxCycleB
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxCycleBConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/IxCycleBConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxCycleBConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxCycleB
)
