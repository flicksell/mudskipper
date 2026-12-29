# An application that runs Python, whose development files are the machine's. mud.toml asks for
# pybind11's headers alone, which is what there is from the store.
cmake_minimum_required(VERSION 3.21)
project(corpus-pybind11 VERSION 0.1.0 LANGUAGES CXX)

find_package(Python REQUIRED COMPONENTS Interpreter Development)
find_package(pybind11 CONFIG REQUIRED)

add_executable(corpus-pybind11 main.cpp)
target_link_libraries(corpus-pybind11 PRIVATE pybind11::headers Python::Python)
