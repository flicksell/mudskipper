project(one LANGUAGES CXX)
add_library(one STATIC one.cpp)
target_include_directories(one PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
