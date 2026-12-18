cmake_minimum_required(VERSION 3.16)
project(ix_opt_consumer VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(IxOptDep)

add_library(ix-opt-consumer src/ix_opt_consumer.cpp)
add_library(IxOptConsumer::ix-opt-consumer ALIAS ix-opt-consumer)
target_include_directories(ix-opt-consumer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(IxOptDep_FOUND)
    target_compile_definitions(ix-opt-consumer PRIVATE IX_HAS_OPT_DEP=1)
    target_link_libraries(ix-opt-consumer PRIVATE IxOptDep::ix-opt-dep)
    set(IX_OPT_CONFIG_FIND_DEP "include(CMakeFindDependencyMacro)\nfind_dependency(IxOptDep)")
else()
    set(IX_OPT_CONFIG_FIND_DEP "")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxOptConsumerConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/IxOptConsumerConfig.cmake"
    @ONLY
)

install(TARGETS ix-opt-consumer EXPORT IxOptConsumerTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxOptConsumerTargets
    FILE IxOptConsumerTargets.cmake
    NAMESPACE IxOptConsumer::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOptConsumer
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxOptConsumerConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/IxOptConsumerConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxOptConsumerConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxOptConsumer
)
