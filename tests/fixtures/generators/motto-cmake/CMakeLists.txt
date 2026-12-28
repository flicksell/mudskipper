# Two programs that write source files of the third: one is started by the name of its target, the
# other by its file, and that one is itself written by the first.
cmake_minimum_required(VERSION 3.20)
project(motto LANGUAGES CXX)
add_executable(embed tools/embed.cpp)
add_custom_command(OUTPUT number.hpp COMMAND embed number.hpp number DEPENDS embed)
add_executable(second tools/second.cpp "${CMAKE_CURRENT_BINARY_DIR}/number.hpp")
target_include_directories(second PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
set_target_properties(second PROPERTIES OUTPUT_NAME motto-second RUNTIME_OUTPUT_DIRECTORY tools)
add_custom_command(OUTPUT first.cpp COMMAND embed first.cpp first DEPENDS embed)
add_custom_command(OUTPUT second.cpp COMMAND $<TARGET_FILE:second> second.cpp DEPENDS second)
add_executable(motto main.cpp first.cpp second.cpp)
enable_testing()
add_test(NAME runs COMMAND motto)
