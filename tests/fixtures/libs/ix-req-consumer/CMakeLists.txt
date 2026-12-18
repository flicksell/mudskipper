cmake_minimum_required(VERSION 3.16)
project(ix_req_consumer VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(IX_FIND_NAME "IxBase" CACHE STRING "Package name passed to find_package")
find_package(${IX_FIND_NAME} REQUIRED)

add_library(ix-req-consumer src/ix_req_consumer.cpp)
add_library(IxReqConsumer::ix-req-consumer ALIAS ix-req-consumer)
target_include_directories(ix-req-consumer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(ix-req-consumer PUBLIC IxBase::ix-base)

install(TARGETS ix-req-consumer EXPORT IxReqConsumerTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxReqConsumerTargets
    FILE IxReqConsumerTargets.cmake
    NAMESPACE IxReqConsumer::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxReqConsumer
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxReqConsumerConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxReqConsumerConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxReqConsumerConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxReqConsumer
)
