---
description: Windows, input and OpenGL, OpenGL ES and Vulkan contexts
licence: Zlib
categories: User interface, Graphics
documentation: https://www.glfw.org/docs/latest/
apt: xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev
---

## What you get

- **On:** on Linux both X11 and Wayland, chosen when the program starts.
- **Off:** tests, examples and documentation.
- **The package is `glfw3`, the target `glfw`.** Both spellings of the package name work.

## If you need more

| For | Add | Set | Built | Note |
|---|---|---|---|---|
| A graphical interface | imgui | See [imgui](imgui.toml) | [imgui-app](../examples/imgui-app/) | |
| OpenGL functions | glad | | | [glew](glew.toml) and [libepoxy](libepoxy.toml) are others. |
| Vulkan | volk | | | Loads the Vulkan driver itself. The headers are [vulkan-headers](vulkan-headers.toml). |
| X11 only | | `GLFW_BUILD_WAYLAND = false` | | Then Linux needs no Wayland packages. |
| Wayland only | | `GLFW_BUILD_X11 = false` | | |

## Platforms

- **Linux:** without the packages the build stops with `Failed to find wayland-scanner`.
