cmake_minimum_required(VERSION 3.16)
project(ix_dia_sdk VERSION 1.0.0 LANGUAGES CXX)

# As DXC's FindDiaSDK.cmake does: the SDK is in the folder of Visual Studio.
set(processor amd64)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64")
    set(processor arm64)
endif()
find_path(DIASDK_INCLUDE_DIR dia2.h HINTS "$ENV{VSINSTALLDIR}/DIA SDK/include")
find_library(DIASDK_GUIDS_LIBRARY diaguids.lib HINTS "$ENV{VSINSTALLDIR}/DIA SDK/lib/${processor}")
if(NOT DIASDK_INCLUDE_DIR OR NOT DIASDK_GUIDS_LIBRARY)
    message(FATAL_ERROR "no DIA SDK in $ENV{VSINSTALLDIR}")
endif()

add_library(ix-dia-sdk src/ix_dia_sdk.cpp)
target_include_directories(ix-dia-sdk
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE "${DIASDK_INCLUDE_DIR}"
)
target_link_libraries(ix-dia-sdk PRIVATE "${DIASDK_GUIDS_LIBRARY}")

install(TARGETS ix-dia-sdk EXPORT IxDiaSdkConfig)
install(DIRECTORY include/ DESTINATION include)
install(EXPORT IxDiaSdkConfig NAMESPACE IxDiaSdk:: DESTINATION lib/cmake/IxDiaSdk)
