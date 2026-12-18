cmake_minimum_required(VERSION 3.16)
project(ix_req_optdep VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(IxOptDep REQUIRED)

add_library(ix-req-optdep src/ix_req_optdep.cpp)
add_library(IxReqOptDep::ix-req-optdep ALIAS ix-req-optdep)
target_include_directories(ix-req-optdep PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-req-optdep PUBLIC IxOptDep::ix-opt-dep)

install(TARGETS ix-req-optdep EXPORT IxReqOptDepTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxReqOptDepTargets
    FILE IxReqOptDepTargets.cmake
    NAMESPACE IxReqOptDep::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxReqOptDep
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxReqOptDepConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxReqOptDepConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxReqOptDepConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxReqOptDep
)
