## What you get

- **On:** on Linux both X11 and Wayland, chosen when the program starts.
- **Off:** tests, examples and documentation.
- **The package is `glfw3`, the target `glfw`.** Both spellings of the package name work.

## If you need more

| For | Add | Set | Built | Note |
|---|---|---|---|---|
| A graphical interface | imgui | See [imgui](../imgui) | [imgui-app](https://github.com/flicksell/mudskipper/tree/main/examples/imgui-app) | |
| OpenGL functions | glad | | | [glew](../glew) and [libepoxy](../libepoxy) are others. |
| Vulkan | volk | | | Loads the Vulkan driver itself. The headers are [vulkan-headers](../vulkan-headers). |
| X11 only | | `GLFW_BUILD_WAYLAND = false` | | Then Linux needs no Wayland packages. |
| Wayland only | | `GLFW_BUILD_X11 = false` | | |

## Platforms

- **Linux:** without the packages the build stops with `Failed to find wayland-scanner`.
- **openSUSE:** `sudo zypper install libX11-devel libXext-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel wayland-devel libxkbcommon-devel Mesa-libGL-devel libglvnd-devel`
- **Alpine:** `apk add libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev wayland-dev libxkbcommon-dev mesa-dev`
