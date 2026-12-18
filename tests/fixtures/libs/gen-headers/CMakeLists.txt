cmake_minimum_required(VERSION 3.16)
project(gen_headers VERSION 1.0.0 LANGUAGES CXX)

# Headers only, and no CMake package or .pc file.
include(GNUInstallDirs)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
