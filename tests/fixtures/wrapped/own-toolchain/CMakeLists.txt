# Sets its own toolchain file before project(), as many vcpkg users do.
cmake_minimum_required(VERSION 3.20)
set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/toolchain.cmake")
project(own_toolchain LANGUAGES CXX)

add_executable(own_toolchain main.cpp)
