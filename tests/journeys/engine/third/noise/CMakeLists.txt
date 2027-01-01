cmake_minimum_required(VERSION 3.20)
project(noise C)
add_library(noise noise.c)
target_include_directories(noise PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
