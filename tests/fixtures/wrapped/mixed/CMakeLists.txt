# Targets in both places: `core` and `app` are defined here, the library `mixed`, the executable
# `tool` and the test `lib_test` in mud.toml. `app` links the library from mud.toml; build.cmake
# makes that library link `core`, and reaches `late`, defined at the very end of this file.
cmake_minimum_required(VERSION 3.20)
project(mixed LANGUAGES CXX)

add_library(core STATIC core/core.cpp)
target_include_directories(core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/core")

add_executable(app app/app.cpp)
target_link_libraries(app PRIVATE mixed::mixed)

enable_testing()
add_test(NAME app_runs COMMAND app)

add_library(late INTERFACE)
