cmake_minimum_required(VERSION 3.16)
project(ix_store_reject VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(IX_ASK_VERSION "9.0.0" CACHE STRING "Version of IxBase to request")
set(IX_DECOY_DIR "" CACHE STRING "Directory holding a decoy package reachable via PATHS")
option(IX_ASK_BAD_COMP "Request a nonexistent component of IxBase" OFF)
option(IX_ASK_OPTIONAL "Make the version lookup optional rather than REQUIRED" OFF)

set(_ix_paths_args "")
if(IX_DECOY_DIR)
    list(APPEND _ix_paths_args PATHS "${IX_DECOY_DIR}")
endif()

if(IX_ASK_BAD_COMP)
    find_package(IxBase REQUIRED COMPONENTS nonexistent ${_ix_paths_args})
elseif(IX_ASK_OPTIONAL)
    find_package(IxBase ${IX_ASK_VERSION} ${_ix_paths_args})
else()
    find_package(IxBase ${IX_ASK_VERSION} REQUIRED ${_ix_paths_args})
endif()

add_library(ix-store-reject src/ix_store_reject.cpp)
add_library(IxStoreReject::ix-store-reject ALIAS ix-store-reject)
target_include_directories(ix-store-reject PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
if(IxBase_FOUND)
    target_compile_definitions(ix-store-reject PRIVATE IX_STORE_REJECT_FOUND_BASE=1)
    target_link_libraries(ix-store-reject PUBLIC IxBase::ix-base)
endif()

install(TARGETS ix-store-reject EXPORT IxStoreRejectTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxStoreRejectTargets
    FILE IxStoreRejectTargets.cmake
    NAMESPACE IxStoreReject::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxStoreReject
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxStoreRejectConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxStoreRejectConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxStoreRejectConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxStoreReject
)
