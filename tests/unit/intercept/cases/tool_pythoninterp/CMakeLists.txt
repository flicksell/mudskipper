# Declares a minimum older than CMP0148, as libraries that use FindPythonInterp do.
cmake_minimum_required(VERSION 3.10)
project(tool_pythoninterp LANGUAGES NONE)
find_package(PythonInterp REQUIRED)
message(STATUS "R PYTHONINTERP_FOUND=${PYTHONINTERP_FOUND}")
