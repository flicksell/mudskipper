## Use it

The library assembles, validates and optimizes SPIR-V while your program runs. Its programs do so while your program is built. In `build.cmake`, after a compiler such as the one of [glslang](../glslang) wrote `mesh.vert.spv`:

```cmake
find_program(SPIRV_OPT spirv-opt REQUIRED)
add_custom_command(
  OUTPUT mesh.vert.opt.spv
  COMMAND "${SPIRV_OPT}" -O -o mesh.vert.opt.spv mesh.vert.spv
  DEPENDS mesh.vert.spv
  VERBATIM
)
```

`-O` optimizes for speed and `-Os` for size.

## What you get

- **Libraries:** `SPIRV-Tools-static` assembles and validates, `SPIRV-Tools-opt` optimizes, and there are `SPIRV-Tools-link`, `-lint`, `-diff` and `-reduce`. A program gets the first three.
- **Programs:** `spirv-as`, `spirv-dis`, `spirv-val`, `spirv-opt`, `spirv-link`, `spirv-cfg`, `spirv-lint`, `spirv-diff`, `spirv-reduce` and `spirv-objdump`. `find_program` finds each, and after `find_package(SPIRV-Tools-tools)` each is a target too.
- **Off:** the shared library.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| GLSL and HLSL to optimized SPIR-V in one step | shaderc | | Its program `glslc` optimizes with this library. |
