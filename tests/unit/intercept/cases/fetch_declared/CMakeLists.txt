cmake_minimum_required(VERSION 3.28)
project(fetch_declared LANGUAGES NONE)
include(FetchContent)
FetchContent_Declare(alpha_lib GIT_REPOSITORY https://github.com/example/alpha GIT_TAG v2)
FetchContent_Declare(other
  URL https://example.com/other-1.0.tar.gz
  URL_HASH SHA256=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff)
FetchContent_MakeAvailable(alpha_lib other)
message(STATUS "R alpha_lib ${alpha_lib_POPULATED} ${alpha_lib_SOURCE_DIR} ${alpha_lib_BINARY_DIR}")
message(STATUS "R other ${other_POPULATED} ${other_SOURCE_DIR}")
