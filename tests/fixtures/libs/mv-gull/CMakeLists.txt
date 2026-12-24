# As SDL2_mixer: a CMake package, and its header in a folder of a family of libraries.
cmake_minimum_required(VERSION 3.20)
project(gull VERSION 2.8.2 LANGUAGES C)
add_library(gull STATIC gull.c)
target_include_directories(gull PUBLIC "$<INSTALL_INTERFACE:include;include/BIRDS2>")
install(TARGETS gull EXPORT GullTargets DESTINATION lib)
install(FILES gull_mix.h DESTINATION include/BIRDS2)
install(EXPORT GullTargets NAMESPACE Gull:: DESTINATION lib/cmake/Gull)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/GullConfig.cmake"
  "set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ON)\ninclude(\"\${CMAKE_CURRENT_LIST_DIR}/GullTargets.cmake\")\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/GullConfig.cmake" DESTINATION lib/cmake/Gull)
