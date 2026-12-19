cmake_minimum_required(VERSION 3.16)
project(ix_fc_consumer VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

set(IX_FC_URL "@LIBS@/ix-base" CACHE STRING "FetchContent URL for ix-base")
set(IX_FC_TAG v1 CACHE STRING "FetchContent GIT_TAG for ix-base")
option(IX_FC_BY_ARCHIVE_URL "Declare FetchContent with URL instead of GIT_REPOSITORY" OFF)
option(IX_FC_USE_SHORT_ALIAS "Link the short alias ix-base" ON)
option(IX_FC_USE_CUSTOM_ALIAS "Link the custom alias ixbase_legacy" OFF)
option(IX_FC_CHECK_SOURCE_DIR "Verify ixbase_SOURCE_DIR points to source root" ON)

if(IX_FC_BY_ARCHIVE_URL)
    FetchContent_Declare(
        ixbase
        URL "${IX_FC_URL}"
    )
else()
    FetchContent_Declare(
        ixbase
        GIT_REPOSITORY "${IX_FC_URL}"
        GIT_TAG "${IX_FC_TAG}"
    )
endif()
FetchContent_MakeAvailable(ixbase)

if(IX_FC_CHECK_SOURCE_DIR)
    if(NOT EXISTS "${ixbase_SOURCE_DIR}/IX_BASE_SOURCE_MARKER.txt")
        message(FATAL_ERROR "ixbase_SOURCE_DIR (${ixbase_SOURCE_DIR}) is missing IX_BASE_SOURCE_MARKER.txt")
    endif()
endif()

if(IX_FC_USE_CUSTOM_ALIAS)
    set(_ix_target ixbase_legacy)
elseif(IX_FC_USE_SHORT_ALIAS)
    set(_ix_target ix-base)
else()
    set(_ix_target IxBase::ix-base)
endif()

if(NOT TARGET "${_ix_target}")
    message(FATAL_ERROR "expected target ${_ix_target} after FetchContent_MakeAvailable(ixbase)")
endif()

add_library(ix-fc-consumer src/ix_fc_consumer.cpp)
add_library(IxFcConsumer::ix-fc-consumer ALIAS ix-fc-consumer)
target_include_directories(ix-fc-consumer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

get_target_property(_ix_aliased "${_ix_target}" ALIASED_TARGET)
if(_ix_aliased)
    get_target_property(_ix_imported "${_ix_aliased}" IMPORTED)
else()
    get_target_property(_ix_imported "${_ix_target}" IMPORTED)
endif()

if(_ix_imported)
    target_link_libraries(ix-fc-consumer PRIVATE "${_ix_target}")
    set(IX_FC_FIND_DEP "include(CMakeFindDependencyMacro)\nfind_dependency(IxBase)")
else()
    target_link_libraries(ix-fc-consumer PRIVATE $<BUILD_INTERFACE:${_ix_target}>)
    set(IX_FC_FIND_DEP "")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxFcConsumerConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/IxFcConsumerConfig.cmake"
    @ONLY
)

install(TARGETS ix-fc-consumer EXPORT IxFcConsumerTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxFcConsumerTargets
    FILE IxFcConsumerTargets.cmake
    NAMESPACE IxFcConsumer::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxFcConsumer
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxFcConsumerConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/IxFcConsumerConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxFcConsumerConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxFcConsumer
)
