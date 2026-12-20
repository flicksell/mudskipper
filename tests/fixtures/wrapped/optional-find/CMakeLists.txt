# Looks the fixture library alpha up, optionally, as a project does a library it can do without.
cmake_minimum_required(VERSION 3.20)
project(optional_find LANGUAGES CXX)

find_package(alpha CONFIG)
add_executable(optional_find main.cpp)
if(alpha_FOUND)
  target_compile_definitions(optional_find PRIVATE HAVE_ALPHA=1)
endif()
