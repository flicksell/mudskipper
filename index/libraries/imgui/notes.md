## What you get

- **On:** the core: widgets, windows, tables, drawing lists, and the demo window.
- **Off:** the backends that connect it to a window and a graphics API. Which ones a program needs depends on the program.

## If you need more

| For | Add | Set | Built | Note |
|---|---|---|---|---|
| A window with GLFW and OpenGL 3 | glfw | The recipe below | [imgui-app](https://github.com/flicksell/mudskipper/tree/main/examples/imgui-app) | |
| A window with SDL3 and Vulkan | sdl3, volk | The second recipe below | [engine-start](https://github.com/flicksell/mudskipper/tree/main/examples/engine-start) | |
| Plots | implot | | | |
| 3D plots | implot3d | | | |
| Node editors | imnodes | | | [imgui-node-editor](../imgui-node-editor) is another. |
| Moving objects in a scene | imguizmo | | | |
| Dear ImGui with raylib | rlimgui | | | |

A backend is a source file of the same repository, so you name it in a recipe of your own, which takes the place of the one in the mud index:

```toml
[dependencies]
glfw = "3.5.1"
imgui.version = "1.93.1"

[dependencies.imgui.sources]
files = ["imgui*.cpp", "backends/imgui_impl_glfw.cpp", "backends/imgui_impl_opengl3.cpp"]
include = [".", "backends"]
headers = ["*.h", "backends/imgui_impl_glfw.h", "backends/imgui_impl_opengl3*.h"]
deps = ["glfw"]
```

For SDL3 and Vulkan, with Vulkan's functions loaded by [volk](../volk):

```toml
[dependencies.imgui.sources]
files = ["imgui*.cpp", "backends/imgui_impl_sdl3.cpp", "backends/imgui_impl_vulkan.cpp"]
include = [".", "backends"]
headers = ["*.h", "backends/imgui_impl_sdl3.h", "backends/imgui_impl_vulkan.h"]
defines = ["IMGUI_IMPL_VULKAN_USE_VOLK"]
deps = ["sdl3", "volk", "vulkan-headers"]
```

## Warnings

- **The core alone shows nothing.** It compiles and links without a backend, and no window opens.
