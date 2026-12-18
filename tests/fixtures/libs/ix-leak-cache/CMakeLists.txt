cmake_minimum_required(VERSION 3.16)
project(ix_leak_cache VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(IX_LEAK_SEARCH_DIR "" CACHE STRING "Directory searched by bare find_library")

if(IX_LEAK_SEARCH_DIR)
    find_library(IX_LEAKED_LIB
        NAMES ix_decoy
        PATHS "${IX_LEAK_SEARCH_DIR}/lib"
        NO_DEFAULT_PATH
        REQUIRED
    )
endif()

add_library(ix-leak-cache src/ix_leak_cache.cpp)
add_library(IxLeakCache::ix-leak-cache ALIAS ix-leak-cache)
target_include_directories(ix-leak-cache PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-leak-cache EXPORT IxLeakCacheTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxLeakCacheTargets
    FILE IxLeakCacheTargets.cmake
    NAMESPACE IxLeakCache::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxLeakCache
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxLeakCacheConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxLeakCacheConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxLeakCacheConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxLeakCache
)
