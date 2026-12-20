# The shape of OpenRCT2's top-level CMakeLists.txt: a compiler cache looked up before project(), in
# an if that is on by default, so that project() can put it in front of the compiler. And an
# optional library looked up there too, which mud answers "not found" before project() and from
# its store after it.
cmake_minimum_required(VERSION 3.20)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(USE_CCACHE "Use a compiler cache when there is one" ON)
if(USE_CCACHE)
  find_package(CCache)
  if(CCache_FOUND)
    set(CMAKE_C_COMPILER_LAUNCHER "${CCache_EXECUTABLE}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCache_EXECUTABLE}")
  endif()
endif()

find_package(alpha CONFIG QUIET)
if(alpha_FOUND)
  message(FATAL_ERROR "alpha was found before project(), from ${alpha_DIR}")
endif()

project(openrct2_shape LANGUAGES C CXX)

find_package(alpha CONFIG REQUIRED)
add_executable(openrct2_shape main.cpp)
target_link_libraries(openrct2_shape PRIVATE alpha::alpha)
