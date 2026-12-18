cmake_minimum_required(VERSION 3.16)
project(gen_two_libs VERSION 1.0.0 LANGUAGES CXX)

# Headers and two static libraries, with no CMake package and no .pc file: mud cannot tell how
# they go together.
include(GNUInstallDirs)
add_library(gen_two_a STATIC src/gen_two_a.cpp)
add_library(gen_two_b STATIC src/gen_two_b.cpp)
install(TARGETS gen_two_a gen_two_b ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
