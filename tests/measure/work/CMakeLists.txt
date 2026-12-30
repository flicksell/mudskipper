cmake_minimum_required(VERSION 3.25)
project(work CXX)
set(CMAKE_CXX_STANDARD 20)
# A library whose work is the standard library's containers.
add_library(work STATIC work.cpp)
install(TARGETS work EXPORT work-config DESTINATION lib)
install(EXPORT work-config NAMESPACE work:: DESTINATION lib/cmake/work)
# What the checked containers cost: the same work in a program without them.
add_executable(unchecked work.cpp main.cpp)
if(MSVC)
  target_compile_definitions(unchecked PRIVATE _ITERATOR_DEBUG_LEVEL=0)
endif()
install(TARGETS unchecked DESTINATION bin)
