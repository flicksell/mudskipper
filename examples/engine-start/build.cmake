# Compiles shaders/*.vert and *.frag to optimized SPIR-V during the build. Each becomes the words of an
# array, which src/shaders.cpp includes: mesh.vert is shaders/mesh.vert.inc.
# shaderc::glslc is the compiler that comes with the library shaderc. -g keeps the names of what a
# shader binds, which -O would leave out and src/shaders.cpp reads.
set(compiled "${CMAKE_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${compiled}")
file(GLOB shaders CONFIGURE_DEPENDS "${MUD_PROJECT_DIR}/shaders/*.vert" "${MUD_PROJECT_DIR}/shaders/*.frag")
foreach(shader IN LISTS shaders)
  cmake_path(GET shader FILENAME name)
  set(words "${compiled}/${name}.inc")
  add_custom_command(
    OUTPUT "${words}"
    COMMAND shaderc::glslc -O -g --target-env=vulkan1.3 -mfmt=num -MD -MF "${words}.d" -MT "${words}"
            -o "${words}" "${shader}"
    DEPENDS "${shader}"
    DEPFILE "${words}.d"  # the files a shader includes
    COMMENT "Compiling ${name}"
    VERBATIM
  )
  target_sources(${MUD_LIB} PRIVATE "${words}")
endforeach()
target_include_directories(${MUD_LIB} PRIVATE "${CMAKE_BINARY_DIR}")

# Where the validation layer is, which mud.toml has in the dev profile only, and the driver on macOS
# (src/vulkan_files.cpp).
if(MUD_PROFILE STREQUAL "dev")
  find_path(VALIDATION_LAYER VkLayer_khronos_validation.json PATH_SUFFIXES share/vulkan/explicit_layer.d bin REQUIRED)
  target_compile_definitions(${MUD_LIB} PRIVATE VALIDATION_LAYER="${VALIDATION_LAYER}")
endif()

if(WIN32)
  target_link_libraries(${MUD_LIB} PUBLIC d3d12 dxgi)
elseif(APPLE)
  find_file(VULKAN_DRIVER MoltenVK_icd.json PATH_SUFFIXES share/vulkan/icd.d REQUIRED)
  target_compile_definitions(${MUD_LIB} PRIVATE VULKAN_DRIVER="${VULKAN_DRIVER}")
endif()
