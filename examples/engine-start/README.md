# engine-start

The first week of a game engine: a window, Vulkan, shaders, assets, physics, sound and tools, each from its own library and each used once. Direct3D 12 joins on Windows.

`mud run` starts every part, runs two seconds of a ball that falls, says what each part found and stops. It opens no window, and a machine without a graphics card, a screen or a sound card passes too:

```mud
$ mud run
...
```

`mud test` checks the parts one by one.

On Linux, SDL needs the headers of the window system to build. On Debian and Ubuntu:

```sh
sudo apt install xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev
```

| Part | Files | Libraries |
|---|---|---|
| Window and input | `src/window.cpp` | `sdl3` |
| Vulkan | `src/gpu.cpp` | `volk`, `vk-bootstrap`, `vulkan-memory-allocator`, `vulkan-headers` |
| Direct3D 12 | `src/direct3d.cpp` | `directx-headers` |
| Shaders | `shaders/`, `src/shaders.cpp` | `glslang`, `spirv-reflect` |
| Models and textures | `src/assets.cpp` | `fastgltf`, `stb`, `meshoptimizer`, `ktx` |
| Entities and physics | `src/simulation.cpp` | `entt`, `joltphysics`, `glm` |
| Sound | `src/sound.cpp` | `miniaudio` |
| Tools | `src/overlay.cpp`, `src/main.cpp` | `imgui`, `tracy`, `spdlog`, `fmt` |

Look at:

- `build.cmake` compiles the shaders during the build, with the compiler that comes with `glslang`. Change `shaders/camera.glsl` and run `mud build`: the shaders that include it are compiled again.
- `[dependencies.imgui.sources]` in `mud.toml` adds the SDL3 and Vulkan backends to Dear ImGui.
- `directx-headers` needs no condition in `mud.toml`: `mud` leaves it out where it cannot be built, and `src/direct3d.cpp` asks for `_WIN32`.
- `TRACY_ENABLE` in `mud.toml` turns the profiler on.

[Starting a game engine](../../docs/notes/engine-start.md) says what works on each system, how long the first build takes, and what to do for the parts that `mud` does not cover.
