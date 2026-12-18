cmake_minimum_required(VERSION 3.16)
project(ix_dl_fc_populate VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

option(IX_DO_POPULATE "Perform FetchContent_Populate during configure" ON)
set(IX_DL_URL "http://127.0.0.1:9/archive.tar.gz" CACHE STRING "URL for FetchContent_Populate")

if(IX_DO_POPULATE)
    if(POLICY CMP0169)
        cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Declare(
        ix_unintercepted_pop
        URL "${IX_DL_URL}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_Populate(ix_unintercepted_pop)
    add_subdirectory("${ix_unintercepted_pop_SOURCE_DIR}" "${ix_unintercepted_pop_BINARY_DIR}")
endif()

add_library(ix-dl-fc-populate src/ix_dl_fc_populate.cpp)
add_library(IxDlFcPopulate::ix-dl-fc-populate ALIAS ix-dl-fc-populate)
target_include_directories(ix-dl-fc-populate PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-dl-fc-populate EXPORT IxDlFcPopulateTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxDlFcPopulateTargets
    FILE IxDlFcPopulateTargets.cmake
    NAMESPACE IxDlFcPopulate::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxDlFcPopulate
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxDlFcPopulateConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxDlFcPopulateConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxDlFcPopulateConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxDlFcPopulate
)
