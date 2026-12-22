# The shape of ioquake3's top-level CMakeLists.txt: its own module folder on CMAKE_MODULE_PATH,
# handed whole to a tool built with ExternalProject, whose CMAKE_ARGS split the list at `;`.
cmake_minimum_required(VERSION 3.20)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
project(ioquake3_shape C)
include(ExternalProject)
ExternalProject_Add(tool SOURCE_DIR ${CMAKE_SOURCE_DIR}/tool
  CMAKE_ARGS -DCMAKE_MODULE_PATH=${CMAKE_MODULE_PATH}
  INSTALL_COMMAND "")
add_executable(ioquake3_shape main.c)
add_dependencies(ioquake3_shape tool)
