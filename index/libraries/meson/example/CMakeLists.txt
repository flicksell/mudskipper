# Meson writes a header of this program. The machine's own Meson is not looked for.
cmake_minimum_required(VERSION 3.20)
project(corpus-meson LANGUAGES CXX)

find_program(MESON meson NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_SYSTEM_PATH REQUIRED)
add_custom_command(
  OUTPUT greeting/greeting.h
  COMMAND "${CMAKE_COMMAND}" -E rm -rf greeting
  COMMAND "${MESON}" setup --backend=none greeting "${CMAKE_CURRENT_SOURCE_DIR}"
  DEPENDS meson.build
  VERBATIM
)
add_executable(corpus-meson main.cpp "${CMAKE_CURRENT_BINARY_DIR}/greeting/greeting.h")
target_include_directories(corpus-meson PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/greeting")
