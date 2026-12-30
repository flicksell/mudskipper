# glslc compiles a shader during the build, and the library compiles the same one at run time.
cmake_minimum_required(VERSION 3.20)
project(corpus-shaderc LANGUAGES CXX)

find_package(shaderc REQUIRED)
add_custom_command(
  OUTPUT shader.inc
  COMMAND shaderc::glslc -O --target-env=vulkan1.3 -mfmt=num -MD -MF shader.d -MT shader.inc
          -o shader.inc "${CMAKE_CURRENT_SOURCE_DIR}/shader.comp"
  DEPENDS shader.comp
  DEPFILE shader.d
  VERBATIM
)
add_executable(corpus-shaderc main.cpp "${CMAKE_CURRENT_BINARY_DIR}/shader.inc")
target_compile_features(corpus-shaderc PRIVATE cxx_std_17)
target_compile_definitions(corpus-shaderc PRIVATE SHADER="${CMAKE_CURRENT_SOURCE_DIR}/shader.comp")
target_include_directories(corpus-shaderc PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(corpus-shaderc PRIVATE shaderc::shaderc)
