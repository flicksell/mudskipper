## Use it

A program links nothing of this. The Vulkan loader opens the layer when the program asks for `VK_LAYER_KHRONOS_validation` and has said in which folder it is. `build.cmake` finds the folder and gives it to debug builds:

```cmake
find_path(VALIDATION_LAYER VkLayer_khronos_validation.json PATH_SUFFIXES share/vulkan/explicit_layer.d bin REQUIRED)
target_compile_definitions(bin_game PRIVATE $<$<CONFIG:Debug>:VALIDATION_LAYER="${VALIDATION_LAYER}">)
```

The program passes it on before its first call of Vulkan, `volkInitialize` included:

```cpp
#ifdef VALIDATION_LAYER
#ifdef _WIN32
  SetEnvironmentVariableA("VK_ADD_LAYER_PATH", VALIDATION_LAYER);
#else
  setenv("VK_ADD_LAYER_PATH", VALIDATION_LAYER, 1);
#endif
#endif
```

and switches the layer on: `ppEnabledLayerNames` of `VkInstanceCreateInfo`, or `request_validation_layers()` with [vk-bootstrap](../vk-bootstrap). `mud run`, `mud test`, a debugger and the program started by hand then all have it. `mud run --release` does not.

## Platforms

A loader and a driver are needed too.

- **Linux:** those of the machine (`libvulkan1` and a driver such as `mesa-vulkan-drivers` on Debian and Ubuntu), or [vulkan-loader](../vulkan-loader) with the machine's driver.
- **Windows:** both come with the graphics driver. The loader heeds `VK_ADD_LAYER_PATH` only in a program that does not run as an administrator.
- **macOS:** [vulkan-loader](../vulkan-loader) and [moltenvk](../moltenvk).

## Warnings

- **The first build takes long:** ten minutes and more, once for each profile on Windows.
- **Keep it at the version of [vulkan-headers](../vulkan-headers)**, as the newest versions here are.
