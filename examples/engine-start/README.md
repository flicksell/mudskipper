# engine-start

The first week of a game engine: a window, Vulkan, shaders, assets, physics, sound and tools, each from its own library and each used once. Direct3D 12 joins on Windows.

On Linux, SDL needs the headers of the window system to build. On Debian and Ubuntu:

```sh
sudo apt install xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev
```

`mud run` starts every part, runs two seconds of a ball that falls, says what each part found and stops. It opens no window, and a machine without a graphics card, a screen or a sound card passes too. On a Windows machine without a graphics card:

```mud
$ mud run
...
[2026-12-27 23:49:02.656] [info] window: SDL 3.4.22, driver dummy
[2026-12-27 23:49:03.663] [info] assets: 4 vertices, 6 indices, an image of 64x64: 407 bytes as KTX 2, 4096 on the GPU
[2026-12-27 23:49:03.663] [info] shaders: mesh.frag binds 0.0 base_color and takes 80 bytes of push constants
[2026-12-27 23:49:05.897] [warning] Vulkan: no Vulkan driver (failed_create_instance)
[2026-12-27 23:49:07.409] [info] Direct3D: Direct3D 12 on Microsoft Basic Render Driver
[2026-12-27 23:49:07.466] [info] simulation: after two seconds the ball lies at a height of 0.48
[2026-12-27 23:49:07.466] [info] overlay: laid out
[2026-12-27 23:49:07.467] [info] sound: the loudest sample of the tone is 0.50
[2026-12-27 23:49:07.467] [info] every part started
```

`mud test` checks the parts one by one. In a debug build Vulkan's validation layer checks each call: one test makes a mistake on purpose, and passes when the layer finds it.

| Part | Files | Libraries |
|---|---|---|
| Window and input | `src/window.cpp` | `sdl3` |
| Vulkan | `src/gpu.cpp`, `src/vulkan_files.cpp` | `volk`, `vk-bootstrap`, `vulkan-memory-allocator`, `vulkan-headers`, `vulkan-loader`, `vulkan-validationlayers`; on macOS `moltenvk` |
| Direct3D 12 | `src/direct3d.cpp` | `directx-headers` |
| Shaders | `shaders/`, `src/shaders.cpp` | `shaderc`, `spirv-reflect` |
| Models and textures | `src/assets.cpp` | `fastgltf`, `stb`, `meshoptimizer`, `ktx` |
| Entities and physics | `src/simulation.cpp` | `entt`, `joltphysics`, `glm` |
| Sound | `src/sound.cpp` | `miniaudio` |
| Tools | `src/overlay.cpp`, `src/main.cpp` | `imgui`, `tracy`, `spdlog`, `fmt` |

Look at:

- `build.cmake` compiles and optimizes the shaders during the build, with `glslc`, the compiler that comes with `shaderc`. Change `shaders/camera.glsl` and run `mud build`: the shaders that include it are compiled again.
- `[dependencies.imgui.sources]` in `mud.toml` adds the SDL3 and Vulkan backends to Dear ImGui.
- `src/vulkan_files.cpp` tells the Vulkan loader where the validation layer is and, on macOS, the driver. A Mac needs neither the Vulkan SDK nor Homebrew.
- `profiles = ["dev"]` in `mud.toml` keeps the validation layer, which takes the longest to build, out of release builds. `build.cmake` looks for it in the `dev` profile only, and the code asks for what that defines.
- `directx-headers` and `moltenvk` need no condition in `mud.toml`: `mud` leaves each out where it cannot be built, and `src/direct3d.cpp` asks for `_WIN32`.
- `TRACY_ENABLE` in `mud.toml` turns the profiler on.

[Starting a game engine](../../docs/notes/engine-start.md) says what works on each system, how long the first build takes, and what to do for the parts that `mud` does not cover.
