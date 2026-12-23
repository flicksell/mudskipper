# As enet: a static library and its header, with no CMake package and no .pc file.
cmake_minimum_required(VERSION 3.20)
project(tern VERSION 1.3.18 LANGUAGES C)
add_library(tern STATIC tern.c)
install(TARGETS tern DESTINATION lib)
install(FILES tern.h DESTINATION include)
