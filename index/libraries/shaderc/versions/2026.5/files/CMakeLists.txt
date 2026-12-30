# In place of shaderc's own, which builds the copies of glslang and SPIRV-Tools it has in third_party
# and always installs a shared library. This one builds the same sources against the packages.
cmake_minimum_required(VERSION 3.22)
project(shaderc VERSION 2026.5 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# So that the packages' headers come before those that the Vulkan SDK puts into /usr/local/include.
set(CMAKE_NO_SYSTEM_FROM_IMPORTED ON)

find_package(Threads REQUIRED)
find_package(SPIRV-Headers CONFIG REQUIRED)
find_package(SPIRV-Tools-opt CONFIG REQUIRED)
find_package(glslang CONFIG REQUIRED)
# The sources ask for <SPIRV/GlslangToSpv.h>, which is installed as <glslang/SPIRV/GlslangToSpv.h>.
find_path(GLSLANG_FOLDER SPIRV/GlslangToSpv.h PATH_SUFFIXES glslang REQUIRED)

add_library(shaderc STATIC
  libshaderc/src/shaderc.cc
  libshaderc_util/src/args.cc
  libshaderc_util/src/compiler.cc
  libshaderc_util/src/file_finder.cc
  libshaderc_util/src/io_shaderc.cc
  libshaderc_util/src/message.cc
  libshaderc_util/src/resources.cc
  libshaderc_util/src/shader_stage.cc
  libshaderc_util/src/spirv_tools_wrapper.cc
  libshaderc_util/src/version_profile.cc
)
target_compile_definitions(shaderc PRIVATE ENABLE_HLSL SHADERC_ENABLE_HLSL=1)
target_include_directories(shaderc
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/libshaderc/include> $<INSTALL_INTERFACE:include>
  PRIVATE libshaderc_util/include "${GLSLANG_FOLDER}"
)
target_link_libraries(shaderc
  PUBLIC glslang::glslang glslang::SPIRV SPIRV-Tools-opt Threads::Threads
  PRIVATE $<BUILD_INTERFACE:SPIRV-Headers::SPIRV-Headers>
)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/build-version.inc" "\"shaderc v${PROJECT_VERSION}\\n\"\n")
add_executable(glslc
  glslc/src/dependency_info.cc
  glslc/src/file.cc
  glslc/src/file_compiler.cc
  glslc/src/file_includer.cc
  glslc/src/main.cc
  glslc/src/resource_parse.cc
  glslc/src/shader_stage.cc
)
target_compile_definitions(glslc PRIVATE SHADERC_ENABLE_HLSL=1)
target_include_directories(glslc PRIVATE libshaderc_util/include "${GLSLANG_FOLDER}" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(glslc PRIVATE shaderc SPIRV-Headers::SPIRV-Headers)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/shaderc-config.cmake" [[
include(CMakeFindDependencyMacro)
find_dependency(Threads)
find_dependency(SPIRV-Tools-opt CONFIG)
find_dependency(glslang CONFIG)
include("${CMAKE_CURRENT_LIST_DIR}/shaderc-targets.cmake")
]])
install(DIRECTORY libshaderc/include/shaderc DESTINATION include FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp")
install(TARGETS shaderc glslc EXPORT shaderc-targets ARCHIVE DESTINATION lib RUNTIME DESTINATION bin)
install(EXPORT shaderc-targets NAMESPACE shaderc:: DESTINATION lib/cmake/shaderc)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/shaderc-config.cmake" DESTINATION lib/cmake/shaderc)
