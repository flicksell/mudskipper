# Tells the program the folder of the layer's manifest, which the program tells the loader.
cmake_minimum_required(VERSION 3.20)
project(corpus-vulkan-validationlayers LANGUAGES CXX)

find_package(VulkanHeaders CONFIG REQUIRED)
find_package(VulkanLoader CONFIG REQUIRED)
find_package(VulkanValidationLayers CONFIG REQUIRED)
find_path(LAYER_FOLDER VkLayer_khronos_validation.json PATH_SUFFIXES share/vulkan/explicit_layer.d bin REQUIRED)
add_executable(corpus-vulkan-validationlayers main.cpp)
target_compile_definitions(corpus-vulkan-validationlayers PRIVATE LAYER_FOLDER="${LAYER_FOLDER}")
target_link_libraries(corpus-vulkan-validationlayers PRIVATE Vulkan::Headers Vulkan::Loader Vulkan::ValidationLayers ${CMAKE_DL_LIBS})
