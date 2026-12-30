## Use it

The program `dxc` compiles HLSL while your program is built. In `build.cmake`:

```cmake
set(header "${CMAKE_BINARY_DIR}/shaders/mesh.ps.h")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shaders")
add_custom_command(
  OUTPUT "${header}"
  COMMAND dxc::dxc -T ps_6_6 -E main -Vn mesh_ps -Fh "${header}" "${MUD_PROJECT_DIR}/shaders/mesh.hlsl"
  DEPENDS "${MUD_PROJECT_DIR}/shaders/mesh.hlsl"
  VERBATIM
)
target_sources(bin_game PRIVATE "${header}")
target_include_directories(bin_game PRIVATE "${CMAKE_BINARY_DIR}")
```

`#include "shaders/mesh.ps.h"` then gives an array `mesh_ps` with the DXIL. With `-spirv` it is SPIR-V, for Vulkan.

**While the program runs,** for hot reload say, load `libdxcompiler.so` or `libdxcompiler.dylib` by its name and ask it for `DxcCreateInstance`: `mud run` and `mud test` find it. `<dxc/dxcapi.h>` is there without more. To link the library, set `targets = ["dxc::dxc-api", "dxc::dxcompiler"]`.

## Platforms

On Windows `mud` leaves it out: its build needs the DIA SDK that comes with Visual Studio, which `mud` does not let a library use yet. Use the `dxc.exe` of the Windows SDK there, or one of its [releases](https://github.com/microsoft/DirectXShaderCompiler/releases), which `find_program` finds in a folder you give it.

## Warnings

- **The first build takes about 20 minutes** on a machine with 4 processors.
