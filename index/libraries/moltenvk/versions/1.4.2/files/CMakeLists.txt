# In place of MoltenVK's own, which downloads its dependencies, always makes a shared library and
# installs no CMake package. This one builds the same sources against the packages, but for the two
# pinned below: a static library or, with BUILD_SHARED_LIBS, the driver that the Vulkan loader loads.
cmake_minimum_required(VERSION 3.22)
project(MoltenVK VERSION 1.4.2 LANGUAGES C CXX OBJC OBJCXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# So that the packages' headers come before those that the Vulkan SDK puts into /usr/local/include.
set(CMAKE_NO_SYSTEM_FROM_IMPORTED ON)
include(GNUInstallDirs)
include(FetchContent)

# Vulkan's headers as MoltenVK is written for them. Later ones lack VK_KHR_portability_subset, which it
# has. Its users get those of the package.
FetchContent_Declare(moltenvk-vulkan-headers GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers
  GIT_TAG e3b1eec08173d6b825cd3ac88c885a63b621504a SOURCE_SUBDIR include)
FetchContent_MakeAvailable(moltenvk-vulkan-headers)

# SPIRV-Cross as MoltenVK is written for it, compiled into MoltenVK under a namespace of its own, as
# upstream does. MoltenVK writes each member of its options into the pipeline cache and takes its limit
# of descriptor sets, and both changed later: an assertion stops a debug build with the package's, and
# a release build reports 16 sets for 8. Move it with MoltenVK's ExternalRevisions/SPIRV-Cross_repo_revision.
FetchContent_Declare(moltenvk-spirv-cross GIT_REPOSITORY https://github.com/KhronosGroup/SPIRV-Cross
  GIT_TAG 6c09849fe88c48eaed08413aa022aaa136a3a057 SOURCE_SUBDIR include)
FetchContent_MakeAvailable(moltenvk-spirv-cross)

find_package(VulkanHeaders CONFIG REQUIRED)
find_package(cereal CONFIG REQUIRED)
find_package(SPIRV-Tools CONFIG REQUIRED)

file(GLOB_RECURSE sources
  Common/*.mm
  MoltenVKShaderConverter/MoltenVKShaderConverter/*.cpp MoltenVKShaderConverter/MoltenVKShaderConverter/*.mm
  MoltenVK/MoltenVK/*.cpp MoltenVK/MoltenVK/*.m MoltenVK/MoltenVK/*.mm
)
foreach(part cross cross_parsed_ir parser cfg glsl msl reflect)
  list(APPEND sources "${moltenvk-spirv-cross_SOURCE_DIR}/spirv_${part}.cpp")
endforeach()
add_library(MoltenVK ${sources})
set_target_properties(MoltenVK PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR})
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/mvkGitRevDerived.h" "static const char* mvkRevString = \"v${PROJECT_VERSION}\";\n")
target_compile_definitions(MoltenVK PRIVATE MVK_FRAMEWORK_VERSION=${PROJECT_VERSION} MVK_CONFIG_LOG_LEVEL=3 MVK_USE_METAL_PRIVATE_API=0
  SPIRV_CROSS_NAMESPACE_OVERRIDE=MVK_spirv_cross)
target_compile_options(MoltenVK PRIVATE -Wno-deprecated-declarations)
target_include_directories(MoltenVK
  PUBLIC $<INSTALL_INTERFACE:include>
  PRIVATE "${moltenvk-vulkan-headers_SOURCE_DIR}/include" "${moltenvk-spirv-cross_SOURCE_DIR}" Common MoltenVKShaderConverter MoltenVKShaderConverter/MoltenVKShaderConverter MoltenVK/include
          MoltenVK/MoltenVK/API MoltenVK/MoltenVK/Commands MoltenVK/MoltenVK/GPUObjects MoltenVK/MoltenVK/Layers
          MoltenVK/MoltenVK/OS MoltenVK/MoltenVK/Utility MoltenVK/MoltenVK/Vulkan "${CMAKE_CURRENT_BINARY_DIR}"
)
target_link_libraries(MoltenVK
  INTERFACE Vulkan::Headers
  PRIVATE $<BUILD_INTERFACE:cereal::cereal> SPIRV-Tools-static "-framework Foundation" "-framework Metal"
          "-framework AppKit" "-framework IOKit" "-framework IOSurface" "-framework QuartzCore"
)

set(needed "find_dependency(VulkanHeaders CONFIG)\n")
if(BUILD_SHARED_LIBS)
  # The manifest by which the loader finds the driver.
  configure_file(Templates/cmake/MoltenVK_icd.json.in MoltenVK_icd.json @ONLY)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/MoltenVK_icd.json" DESTINATION share/vulkan/icd.d)
else()
  string(APPEND needed "find_dependency(SPIRV-Tools CONFIG)\n")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/MoltenVKConfig.cmake"
  "include(CMakeFindDependencyMacro)\n${needed}include(\"\${CMAKE_CURRENT_LIST_DIR}/MoltenVKTargets.cmake\")\n")
install(DIRECTORY MoltenVK/MoltenVK/API/ DESTINATION include/MoltenVK FILES_MATCHING PATTERN "*.h")
install(TARGETS MoltenVK EXPORT MoltenVKTargets DESTINATION lib)
install(EXPORT MoltenVKTargets NAMESPACE MoltenVK:: DESTINATION lib/cmake/MoltenVK)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/MoltenVKConfig.cmake" DESTINATION lib/cmake/MoltenVK)
