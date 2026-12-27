cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT})
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
endif()

project(packed CXX)

find_package(ZLIB REQUIRED)
add_executable(packed main.cpp)
target_link_libraries(packed PRIVATE ZLIB::ZLIB)
