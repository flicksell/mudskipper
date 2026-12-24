# imgui-app

A settings window in Dear ImGui, with `glfw` for the window and OpenGL 3 for the drawing.

`mud run` opens the window; close it to stop. `--headless` builds the same interface in memory, without a window:

```mud
$ mud run -- --headless
...
Dear ImGui 1.93.1, GLFW 3.5: a frame of more than 100 vertices
```

On Linux, GLFW needs the headers of the window system to build. On Debian and Ubuntu:

```sh
sudo apt install xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev
```

Look at:

- `[dependencies.imgui.sources]` in `mud.toml`. The index builds the core of Dear ImGui; which backends to add depends on the program, so this recipe names the two for GLFW and OpenGL 3. For SDL3, name `backends/imgui_impl_sdl3.cpp` and `deps = ["sdl3"]` instead.
- `build.cmake` links OpenGL, which belongs to the system and is no dependency.
