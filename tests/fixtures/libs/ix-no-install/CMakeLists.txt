cmake_minimum_required(VERSION 3.16)
project(ix_no_install VERSION 1.0.0 LANGUAGES CXX)

add_library(ix-no-install STATIC src/ix_no_install.cpp)
target_include_directories(ix-no-install PUBLIC include)
