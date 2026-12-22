cmake_minimum_required(VERSION 3.20)
project(corpus-ecm VERSION 1.2.3 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)

find_package(ECM 6 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(ECMSetupVersion)
ecm_setup_version(PROJECT VARIABLE_PREFIX CORPUS VERSION_HEADER corpus_version.h)

add_executable(corpus-ecm main.cpp)
target_include_directories(corpus-ecm PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
