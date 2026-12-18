# The top-level project() and one in each subdirectory. mud's file is included after each, and
# must do its work once, for the top-level project.
cmake_minimum_required(VERSION 3.21)
project(multi LANGUAGES CXX)

add_subdirectory(one)
add_subdirectory(two)

# The top-level project's CMake sees what mud defined.
if(NOT TARGET bin_multi_tool)
  message(FATAL_ERROR "bin_multi_tool is not defined")
endif()
file(WRITE "${CMAKE_BINARY_DIR}/seen.txt" "${MUD_PACKAGE_NAME} ${MUD_BINS}\n")
