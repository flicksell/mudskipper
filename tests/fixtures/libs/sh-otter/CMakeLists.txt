# As zlib and zstd: an option of its own for each linkage, BUILD_SHARED_LIBS not looked at, and a
# header that reads a define of the shared build.
cmake_minimum_required(VERSION 3.20)
project(otter VERSION 1.4.2 LANGUAGES C)
option(OTTER_BUILD_SHARED "Build the shared library" ON)
option(OTTER_BUILD_STATIC "Build the static library" ON)
set(targets "")
if(OTTER_BUILD_SHARED)
  add_library(otter SHARED otter.c)
  set_target_properties(otter PROPERTIES VERSION 1.4.2 SOVERSION 1)
  target_compile_definitions(otter PRIVATE OTTER_BUILD INTERFACE OTTER_DLL)
  list(APPEND targets otter)
endif()
if(OTTER_BUILD_STATIC)
  add_library(otter_static STATIC otter.c)
  list(APPEND targets otter_static)
endif()
foreach(target IN LISTS targets)
  target_include_directories(${target} PUBLIC "$<INSTALL_INTERFACE:include>")
endforeach()
install(TARGETS ${targets} EXPORT OtterTargets
  RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(FILES otter.h DESTINATION include)
install(EXPORT OtterTargets NAMESPACE otter:: DESTINATION lib/cmake/otter)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/otter-config.cmake"
  "include(\"\${CMAKE_CURRENT_LIST_DIR}/OtterTargets.cmake\")\n"
  "if(NOT TARGET otter::otter)\n  add_library(otter::otter ALIAS otter::otter_static)\nendif()\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/otter-config.cmake" DESTINATION lib/cmake/otter)
