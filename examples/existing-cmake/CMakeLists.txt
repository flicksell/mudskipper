cmake_minimum_required(VERSION 3.20)
project(checksum VERSION 1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ZLIB REQUIRED)

include(FetchContent)
FetchContent_Declare(fmt GIT_REPOSITORY https://github.com/fmtlib/fmt GIT_TAG 12.2.1)
FetchContent_MakeAvailable(fmt)

add_executable(checksum main.cpp)
target_link_libraries(checksum PRIVATE ZLIB::ZLIB fmt::fmt)
