# Runs a program of a library it uses to write a source file, as a library with .proto files does.
cmake_minimum_required(VERSION 3.20)
project(tc-tool-user VERSION 1.0.0 LANGUAGES CXX)
find_package(tc-tool REQUIRED)
add_custom_command(OUTPUT user.cpp COMMAND tc-tool::tc-writer user.cpp tc_user)
add_library(tc-tool-user user.cpp)
target_link_libraries(tc-tool-user PUBLIC tc-tool::tc-tool)
target_include_directories(tc-tool-user PUBLIC $<INSTALL_INTERFACE:include>)
install(TARGETS tc-tool-user EXPORT tc-tool-user ARCHIVE DESTINATION lib)
install(FILES tc_tool_user.hpp DESTINATION include)
file(WRITE "${CMAKE_BINARY_DIR}/tc-tool-user-config.cmake"
  "include(CMakeFindDependencyMacro)\nfind_dependency(tc-tool)\n"
  "include(\"\${CMAKE_CURRENT_LIST_DIR}/tc-tool-user-targets.cmake\")\n")
install(FILES "${CMAKE_BINARY_DIR}/tc-tool-user-config.cmake" DESTINATION lib/cmake/tc-tool-user)
install(EXPORT tc-tool-user NAMESPACE tc-tool-user:: FILE tc-tool-user-targets.cmake
  DESTINATION lib/cmake/tc-tool-user)
