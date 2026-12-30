# dxc compiles a shader for Direct3D and for Vulkan during the build, and the program asks the library
# for its version.
cmake_minimum_required(VERSION 3.20)
project(corpus-dxc LANGUAGES CXX)

find_package(dxc REQUIRED)
set(shader "${CMAKE_CURRENT_SOURCE_DIR}/shader.hlsl")
add_custom_command(
  OUTPUT dxil.h spirv.h
  COMMAND dxc::dxc -T ps_6_0 -E main -Vn dxil -Fh dxil.h "${shader}"
  COMMAND dxc::dxc -T ps_6_0 -E main -spirv -Vn spirv -Fh spirv.h "${shader}"
  DEPENDS shader.hlsl
  VERBATIM
)
add_executable(corpus-dxc main.cpp "${CMAKE_CURRENT_BINARY_DIR}/dxil.h" "${CMAKE_CURRENT_BINARY_DIR}/spirv.h")
target_compile_features(corpus-dxc PRIVATE cxx_std_17)
target_include_directories(corpus-dxc PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(corpus-dxc PRIVATE dxc::dxc-api dxc::dxcompiler)
