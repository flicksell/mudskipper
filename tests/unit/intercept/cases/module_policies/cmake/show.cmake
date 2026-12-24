# CMP0121 is of CMake 3.21, CMP0153 of 3.28, and the project asks for 3.10.
cmake_policy(GET CMP0121 list)
cmake_policy(GET CMP0153 program)
message(STATUS "R ${CMAKE_FIND_PACKAGE_NAME}: CMP0121=${list} CMP0153=${program}")
