# Bootstrap build for cx. Replaced by cx building itself at milestone 2.
cmake_minimum_required(VERSION 3.28)
project(cx VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Sources are globbed so that parallel workstreams never edit a shared build file.
file(GLOB_RECURSE CX_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
list(REMOVE_ITEM CX_CORE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
file(GLOB_RECURSE CX_UNIT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/*.cpp")

if(MSVC)
  set(CX_WARNINGS /W4 /WX /permissive- /utf-8)
else()
  set(CX_WARNINGS -Wall -Wextra -Wpedantic -Werror)
endif()

add_library(cx_core STATIC ${CX_CORE_SOURCES})
target_include_directories(cx_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(cx_core SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
target_compile_definitions(cx_core PUBLIC CX_VERSION="${PROJECT_VERSION}")
target_compile_options(cx_core PRIVATE ${CX_WARNINGS})

add_executable(cx src/main.cpp)
target_link_libraries(cx PRIVATE cx_core)
target_compile_options(cx PRIVATE ${CX_WARNINGS})

enable_testing()

add_executable(cx_unit ${CX_UNIT_SOURCES})
target_link_libraries(cx_unit PRIVATE cx_core)
target_compile_options(cx_unit PRIVATE ${CX_WARNINGS})
target_compile_definitions(cx_unit PRIVATE CX_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_test(NAME unit COMMAND cx_unit)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME e2e
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/e2e/run.py" --cx "$<TARGET_FILE:cx>")
endif()
