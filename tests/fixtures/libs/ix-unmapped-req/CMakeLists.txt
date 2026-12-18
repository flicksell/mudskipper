cmake_minimum_required(VERSION 3.16)
project(ix_unmapped_req VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_USE_UNKNOWN "Require an unmapped package" ON)

if(IX_USE_UNKNOWN)
    find_package(IxNoSuchPkg REQUIRED)
endif()

find_package(IxNoSuchOpt)

add_library(ix-unmapped-req src/ix_unmapped_req.cpp)
add_library(IxUnmappedReq::ix-unmapped-req ALIAS ix-unmapped-req)
target_include_directories(ix-unmapped-req PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-unmapped-req EXPORT IxUnmappedReqTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxUnmappedReqTargets
    FILE IxUnmappedReqTargets.cmake
    NAMESPACE IxUnmappedReq::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxUnmappedReq
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxUnmappedReqConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxUnmappedReqConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxUnmappedReqConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxUnmappedReq
)
