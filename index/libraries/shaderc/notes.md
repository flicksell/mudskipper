## Use it

The library compiles shaders while your program runs, for hot reload say. The program `glslc` does so while your program is built. In `build.cmake`:

```cmake
set(header "${CMAKE_BINARY_DIR}/shaders/mesh.vert.inc")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shaders")
add_custom_command(
  OUTPUT "${header}"
  COMMAND shaderc::glslc -O --target-env=vulkan1.3 -mfmt=num -MD -MF "${header}.d" -MT "${header}"
          -o "${header}" "${MUD_PROJECT_DIR}/shaders/mesh.vert"
  DEPENDS "${MUD_PROJECT_DIR}/shaders/mesh.vert"
  DEPFILE "${header}.d"
  VERBATIM
)
target_sources(bin_game PRIVATE "${header}")
target_include_directories(bin_game PRIVATE "${CMAKE_BINARY_DIR}")
```

`const std::uint32_t mesh_vert[] = {` and `#include "shaders/mesh.vert.inc"` then give an array with the SPIR-V.

## What you get

- **On:** GLSL and HLSL to SPIR-V, the optimizer, and the program `glslc`. They use the [glslang](../glslang) and [spirv-tools](../spirv-tools) of this index, not copies of their own.
- **Off:** WGSL, and the libraries `shaderc_shared` and `shaderc_combined`. Link `shaderc::shaderc`, which brings what it needs.
