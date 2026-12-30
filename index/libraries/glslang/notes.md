## Use it

The library compiles shaders while your program runs. Its compiler, `glslang`, is built with it and does so while your program is built. In `build.cmake`:

```cmake
set(header "${CMAKE_BINARY_DIR}/shaders/mesh.vert.h")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shaders")
add_custom_command(
  OUTPUT "${header}"
  COMMAND glslang::glslang-standalone --quiet --target-env vulkan1.3 --vn mesh_vert
          --depfile "${header}.d" -o "${header}" "${MUD_PROJECT_DIR}/shaders/mesh.vert"
  DEPENDS "${MUD_PROJECT_DIR}/shaders/mesh.vert"
  DEPFILE "${header}.d"
  VERBATIM
)
target_sources(bin_game PRIVATE "${header}")
target_include_directories(bin_game PRIVATE "${CMAKE_BINARY_DIR}")
```

`#include "shaders/mesh.vert.h"` then gives an array `mesh_vert` with the SPIR-V. The [engine-start](https://github.com/flicksell/mudskipper/tree/main/examples/engine-start) example does this for a folder of shaders.

## What you get

- **On:** GLSL and HLSL to SPIR-V, the resource limits most programs start from, and the program `glslang`.
- **Off:** the optimizer. The program `spirv-opt` of [spirv-tools](../spirv-tools) optimizes what the compiler wrote, and `glslc` of [shaderc](../shaderc) does both in one step.
