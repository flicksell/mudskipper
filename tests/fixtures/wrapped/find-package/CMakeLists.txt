# Uses the fixture library alpha through its own find_package. Before mud it came from wherever
# the machine had it; with mud.toml it comes from mud's store, with no change here.
cmake_minimum_required(VERSION 3.20)
project(uses_alpha LANGUAGES C CXX)

find_package(alpha CONFIG REQUIRED)
add_executable(uses_alpha main.cpp)
target_link_libraries(uses_alpha PRIVATE alpha::alpha)
