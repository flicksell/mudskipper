# The shape of stlink's top-level CMakeLists.txt: CMAKE_MODULE_PATH set to one folder before
# project(), and a file of that folder included by the variable's value.
cmake_minimum_required(VERSION 3.20)
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules")
project(stlink_shape C)
include(${CMAKE_MODULE_PATH}/get_version.cmake)
add_executable(stlink_shape main.c)
target_compile_definitions(stlink_shape PRIVATE "VERSION=\"${PROJECT_VERSION_FROM_FILE}\"")
