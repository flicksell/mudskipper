# The programs assemble and optimize a shader during the build, and the library reads the result.
# The machine's own programs are not looked for.
cmake_minimum_required(VERSION 3.20)
project(corpus-spirv-tools LANGUAGES CXX)

find_package(SPIRV-Tools-opt REQUIRED)
foreach(program as opt val)
  find_program(SPIRV_${program} spirv-${program} NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_SYSTEM_PATH REQUIRED)
endforeach()
add_custom_command(
  OUTPUT shader.spv
  COMMAND "${SPIRV_as}" --target-env vulkan1.3 -o plain.spv "${CMAKE_CURRENT_SOURCE_DIR}/shader.spvasm"
  COMMAND "${SPIRV_opt}" -O -o shader.spv plain.spv
  COMMAND "${SPIRV_val}" --target-env vulkan1.3 shader.spv
  DEPENDS shader.spvasm
  VERBATIM
)
add_executable(corpus-spirv-tools main.cpp "${CMAKE_CURRENT_BINARY_DIR}/shader.spv")
target_compile_definitions(corpus-spirv-tools PRIVATE FOLDER="${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(corpus-spirv-tools PRIVATE cxx_std_17)
target_link_libraries(corpus-spirv-tools PRIVATE SPIRV-Tools-opt)
