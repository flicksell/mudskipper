cmake_minimum_required(VERSION 3.16)
project(ix_cycle_a VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_CYCLE_OPT "Look up IxCycleB optionally" OFF)

if(IX_CYCLE_OPT)
    find_package(IxCycleB)
else()
    find_package(IxCycleB REQUIRED)
endif()

add_library(ix-cycle-a src/ix_cycle_a.cpp)
add_library(IxCycleA::ix-cycle-a ALIAS ix-cycle-a)
target_include_directories(ix-cycle-a PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(IxCycleB_FOUND)
    target_compile_definitions(ix-cycle-a PRIVATE IX_CYCLE_HAS_B=1)
    target_link_libraries(ix-cycle-a PRIVATE IxCycleB::ix-cycle-b)
    set(IX_CYCLE_A_FIND_B "include(CMakeFindDependencyMacro)\nfind_dependency(IxCycleB)")
else()
    set(IX_CYCLE_A_FIND_B "")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxCycleAConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/IxCycleAConfig.cmake"
    @ONLY
)

install(TARGETS ix-cycle-a EXPORT IxCycleATargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxCycleATargets
    FILE IxCycleATargets.cmake
    NAMESPACE IxCycleA::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxCycleA
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxCycleAConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/IxCycleAConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxCycleAConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxCycleA
)
