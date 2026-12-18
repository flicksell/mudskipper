# Bootstrap build for mudskipper. Replaced by mud building itself at milestone 2.
cmake_minimum_required(VERSION 3.28)
project(mudskipper VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Sources are globbed so that parallel workstreams never edit a shared build file.
file(GLOB_RECURSE MUD_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
list(REMOVE_ITEM MUD_CORE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
file(GLOB_RECURSE MUD_UNIT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/*.cpp")

if(MSVC)
  set(MUD_WARNINGS /W4 /WX /permissive- /utf-8)
else()
  set(MUD_WARNINGS -Wall -Wextra -Wpedantic -Werror)
endif()

# Vendored C code is compiled into mud_core, but without our warning flags.
add_library(mud_miniz OBJECT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz/miniz.c")

add_library(mud_core STATIC ${MUD_CORE_SOURCES} $<TARGET_OBJECTS:mud_miniz>)
target_include_directories(mud_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(mud_core SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
target_compile_definitions(mud_core PUBLIC MUD_VERSION="${PROJECT_VERSION}")
target_compile_options(mud_core PRIVATE ${MUD_WARNINGS})

add_executable(mud src/main.cpp)
target_link_libraries(mud PRIVATE mud_core)
target_compile_options(mud PRIVATE ${MUD_WARNINGS})

enable_testing()

add_executable(mud_unit ${MUD_UNIT_SOURCES})
target_link_libraries(mud_unit PRIVATE mud_core)
target_compile_options(mud_unit PRIVATE ${MUD_WARNINGS})
target_compile_definitions(mud_unit PRIVATE MUD_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_test(NAME unit COMMAND mud_unit)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME e2e
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/e2e/run.py" --mud "$<TARGET_FILE:mud>")
endif()
