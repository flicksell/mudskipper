cmake_minimum_required(VERSION 3.16)
project(ix_dl_file VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_DO_DOWNLOAD "Perform file(DOWNLOAD) during configure" ON)
set(IX_DL_URL "http://127.0.0.1:9/payload.txt" CACHE STRING "URL to fetch with file(DOWNLOAD)")

if(IX_DO_DOWNLOAD)
    file(DOWNLOAD "${IX_DL_URL}" "${CMAKE_CURRENT_BINARY_DIR}/downloaded.txt"
        STATUS _dl_status
        TIMEOUT 5
    )
    list(GET _dl_status 0 _dl_code)
    if(NOT _dl_code EQUAL 0)
        message(FATAL_ERROR "file(DOWNLOAD) failed: ${_dl_status}")
    endif()
endif()

add_library(ix-dl-file src/ix_dl_file.cpp)
add_library(IxDlFile::ix-dl-file ALIAS ix-dl-file)
target_include_directories(ix-dl-file PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-dl-file EXPORT IxDlFileTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxDlFileTargets
    FILE IxDlFileTargets.cmake
    NAMESPACE IxDlFile::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxDlFile
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxDlFileConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxDlFileConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxDlFileConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxDlFile
)
