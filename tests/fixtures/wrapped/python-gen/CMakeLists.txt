# A plain CMake project that writes a source file with Python while it builds. Python is looked
# up before project(), as DuckDB does, and after it under each of its three package names.
cmake_minimum_required(VERSION 3.20)
if(NOT PYTHON_GEN_NO_EARLY_LOOKUP)
  find_package(Python3)
endif()
project(python_gen LANGUAGES C)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Python REQUIRED COMPONENTS Interpreter)
find_package(PythonInterp REQUIRED)
file(WRITE "${CMAKE_BINARY_DIR}/pythons.txt"
  "${Python3_EXECUTABLE}\n${Python_EXECUTABLE}\n${PYTHON_EXECUTABLE}\n")

add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated.c"
  COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/gen.py"
          "${CMAKE_CURRENT_BINARY_DIR}/generated.c"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen.py")
add_executable(python_gen main.c "${CMAKE_CURRENT_BINARY_DIR}/generated.c")
