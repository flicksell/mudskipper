# Compiles programs and runs them to write source files, as protobuf and Qt do: one by the name of
# its target, one by its file. The first is installed, for those who use the library.
cmake_minimum_required(VERSION 3.20)
project(tc-tool VERSION 1.0.0 LANGUAGES CXX)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_executable(tc-writer writer.cpp)
add_executable(tc-second writer.cpp)
add_custom_command(OUTPUT answer.cpp COMMAND tc-writer answer.cpp tc_answer DEPENDS tc-writer)
add_custom_command(OUTPUT second.cpp COMMAND $<TARGET_FILE:tc-second> second.cpp tc_second DEPENDS tc-second)
add_library(tc-tool answer.cpp second.cpp)
target_include_directories(tc-tool PUBLIC $<INSTALL_INTERFACE:include>)
install(TARGETS tc-tool tc-writer EXPORT tc-tool ARCHIVE DESTINATION lib RUNTIME DESTINATION bin)
install(FILES tc_tool.hpp DESTINATION include)
install(EXPORT tc-tool NAMESPACE tc-tool:: FILE tc-tool-config.cmake DESTINATION lib/cmake/tc-tool)
