cmake_minimum_required(VERSION 3.16)
project(ix_vendored_payload VERSION 1.0.0 LANGUAGES CXX)

add_library(ix_vendored_payload INTERFACE)
target_include_directories(ix_vendored_payload INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
