# A library that another one is hidden in: a program that links raft is told nothing of otter. It
# marks nothing for export, as a library whose authors never made a DLL.
cmake_minimum_required(VERSION 3.20)
project(raft VERSION 2.0.0 LANGUAGES C)
find_package(otter REQUIRED)
add_library(raft raft.c)
target_link_libraries(raft PRIVATE otter::otter)
target_include_directories(raft PUBLIC "$<INSTALL_INTERFACE:include>")
install(TARGETS raft EXPORT RaftTargets
  RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(FILES raft.h DESTINATION include)
install(EXPORT RaftTargets NAMESPACE raft:: DESTINATION lib/cmake/raft)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/raft-config.cmake"
  "include(CMakeFindDependencyMacro)\nfind_dependency(otter)\n"
  "include(\"\${CMAKE_CURRENT_LIST_DIR}/RaftTargets.cmake\")\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/raft-config.cmake" DESTINATION lib/cmake/raft)
