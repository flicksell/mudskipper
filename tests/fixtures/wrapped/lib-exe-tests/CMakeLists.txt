# A library, two executables and CTest tests, each in a subdirectory. No mud.toml.
cmake_minimum_required(VERSION 3.20)
project(calc VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
enable_testing()

add_subdirectory(lib)
add_subdirectory(app)
add_subdirectory(tests)
