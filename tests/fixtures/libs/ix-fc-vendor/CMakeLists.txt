cmake_minimum_required(VERSION 3.16)
project(ix_fc_vendor VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

FetchContent_Declare(
    ix_vendored_payload
    GIT_REPOSITORY "https://example.invalid/nobody/ix-vendored-payload.git"
    GIT_TAG v1
)
FetchContent_MakeAvailable(ix_vendored_payload)

add_library(ix-fc-vendor src/ix_fc_vendor.cpp)
add_library(IxFcVendor::ix-fc-vendor ALIAS ix-fc-vendor)
target_include_directories(ix-fc-vendor PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-fc-vendor PRIVATE $<BUILD_INTERFACE:ix_vendored_payload>)

install(TARGETS ix-fc-vendor EXPORT IxFcVendorTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxFcVendorTargets
    FILE IxFcVendorTargets.cmake
    NAMESPACE IxFcVendor::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxFcVendor
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxFcVendorConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxFcVendorConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxFcVendorConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxFcVendor
)
