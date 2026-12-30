# gperf writes a source file of this program. The machine's own gperf is not looked for.
cmake_minimum_required(VERSION 3.20)
project(corpus-gperf LANGUAGES CXX)

find_program(GPERF gperf NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_SYSTEM_PATH REQUIRED)
add_custom_command(
  OUTPUT colours.hpp
  COMMAND "${GPERF}" --language=C++ --struct-type --readonly-tables --output-file=colours.hpp
          "${CMAKE_CURRENT_SOURCE_DIR}/colours.gperf"
  DEPENDS colours.gperf
  VERBATIM
)
add_executable(corpus-gperf main.cpp "${CMAKE_CURRENT_BINARY_DIR}/colours.hpp")
target_include_directories(corpus-gperf PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
