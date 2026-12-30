# Starting a game engine

For somebody who starts an engine with `mud`: what works on Linux, Windows and macOS, what does not, and what to do meanwhile. Everything here was seen in the [engine-start](../../examples/engine-start/) example, which is a place to start from: copy the folder.

## What works

Each part builds, links and runs in debug and release, without a screen:

| Part | Libraries | Linux | Windows | macOS |
|---|---|---|---|---|
| Window and input | `sdl3` | yes | yes | yes |
| Vulkan | `vulkan-headers`, `volk`, `vk-bootstrap`, `vulkan-memory-allocator` | yes, on Mesa's software driver and without a driver | builds; run without a driver only | yes, on MoltenVK |
| Direct3D 12 | `directx-headers` | | yes, on the software adapter | |
| Shaders | `glslang`, `spirv-reflect` | yes | yes | yes |
| Models and textures | `fastgltf`, `stb`, `meshoptimizer`, `ktx` | yes | yes | yes |
| Entities and physics | `entt`, `joltphysics`, `glm` | yes | yes | yes |
| Sound | `miniaudio` | yes, into memory | yes, into memory | yes, into memory |
| Tools | `imgui`, `spdlog`, `fmt`, `tracy` (off) | yes | yes | yes |

**What nobody has seen yet:** a picture. The machines of the runs have no screen, so no surface, swapchain or frame on a window was tried, nor a sound card or Tracy's connection to its viewer.

## Vulkan

Build without the Vulkan SDK: `vulkan-headers` has the headers and `volk` loads the functions while the program runs. Set `VK_NO_PROTOTYPES` in `[build] defines`, or a header that includes Vulkan's before volk declares functions nobody links.

The machine that runs the program needs a loader and a driver ([Supported systems](../platforms.md#libraries-of-the-platform)). A build server needs neither: the example says that there is none and passes. To test with one on Linux without a graphics card, install `mesa-vulkan-drivers`, which draws on the processor.

The validation layers are not in the index. They come with the Vulkan SDK, or as `vulkan-validationlayers` on Debian and Ubuntu.

### macOS

macOS has no Vulkan of its own; MoltenVK puts it on top of Metal. MoltenVK is not in the index: its CMake build fetches its own copies of SPIRV-Cross and others and installs no CMake package. Until then:

- **To develop,** install the [Vulkan SDK](https://vulkan.lunarg.com), whose loader volk finds in `/usr/local/lib`, or `brew install molten-vk vulkan-loader`. Homebrew's folder is not searched by itself: the example's `build.cmake` adds it to the program.

- To give the program to others, put `libMoltenVK.dylib` into the application's bundle yourself. `mud` has no packaging command.

## Direct3D 12

`directx-headers` in `[dependencies]` is built on Windows and left out elsewhere. Guard the code with `#ifdef _WIN32`, and link `d3d12` and `dxgi` in `build.cmake`. A machine without a graphics card still has WARP, the software adapter of Windows: the example asks for it last, and GitHub's Windows machines run it.

HLSL: `glslang` compiles it to SPIR-V for Vulkan. For Direct3D you need `dxc`, which the index lacks: use the one of the Windows SDK, from `build.cmake`.

## Shaders

`glslang` brings its compiler, and `build.cmake` runs it during the build. The example turns each file of `shaders/` into a header, and compiles it again when it or a file it includes changes. The lines are also in [Programs that come with a library](../new-project.md#programs-that-come-with-a-library). `spirv-reflect` reads the bindings back.

- The SPIR-V is not optimized. `spirv-tools` is in the index as a library, without its programs.
- To compile while the engine runs, for hot reload, use the same library's functions. `shaderc` is not in the index.

## Debug and release

| | `mud build` | `mud build --release` |
|---|---|---|
| Your code | Not optimized, debug information | Optimized |
| Libraries | Optimized, with their assertions | Optimized |

- **The two never mix.** Each library is in the store once for each, and `mud` links the right one.
- **Physics and texture packing are slow in a debug build on Windows**, because Jolt and KTX are not optimized there. One library cannot be told otherwise. Use `--release` to judge speed.
- **Physics and texture packing are fast in a debug build too.** On Windows, with 512 boxes and a texture of 512x512:

  | | `mud build` | `mud build --release` |
  |---|---|---|
  | A physics step (Jolt) | 0.95 ms | 0.41 ms |
  | Packing a texture (KTX) | 0.27 s | 0.21 s |

  On Linux the two are nearly the same. The rest of the difference on Windows is the checks of the debug runtime and of the libraries.
- **To step into a library** set `debug-dependencies = true` in `[build]`. All libraries are then built without optimization.
- **Sanitizers** in `build.cmake` reach your code only.

## How long it takes

On GitHub's machines (4 processors; 3 on macOS), with nothing in the store at first:

| | Linux | Windows | macOS |
|---|---|---|---|
| First build, debug | 4 to 6 min | 3 to 5 min | 6 min |
| Then the first release build | 4 to 6 min | 5 to 7 min | 4 to 5 min |
| Fresh clone, libraries in the store | 8 to 13 s | 15 to 35 s | 8 to 10 s |
| One shader changed | 2 s | 2 to 4 s | 2 s |

The release build is as long as the debug one, since every library is built again for it.

In continuous integration, [keep the store between runs](../continuous-integration.md), or each run pays for the first build.

## Consoles

A console's SDK comes with a CMake toolchain file, and `mud` needs no more than that file. It knows no console by name:

```sh
mud build --toolchain "$CONSOLE_SDK/console.cmake"
```

The build for the console has a folder of its own, `.mud/targets/console/`, so it stands beside the one for your machine. A project that is only for a console names the file in `mud.toml` instead ([Build for another system](../cross-platform.md#build-for-another-system)).

This was tried on macOS with a file for a made-up system called `Console`, with its own `Platform/Console.cmake`, compiler flags, sysroot and file ending:

- The project and `fmt` were built with that file and its flags, and the library is kept apart from the one for this machine.
- The program got the file ending of the console (`console.elf`), and the build ends with `Finished dev for Console arm64`.
- `mud run` starts the program through `CMAKE_CROSSCOMPILING_EMULATOR`, which can be the vendor's program that sends it to a development kit.
- When `mud.toml` names the file through an environment variable that is not set, `mud` says which one.
- A library with a build system of its own is refused: `` `openssl` is built by its own build system, which mud cannot aim at Console arm64 yet ``. None of the example's libraries is one.
- The toolchain file has to name the SDK's folder, as `CMAKE_SYSROOT` or `CMAKE_FIND_ROOT_PATH`. Without one, `mud` can take the SDK's files for files of this machine and refuse the library.

By its rules, `mud` also builds `glslang`'s compiler for your own machine when you build for a console, so that the shaders still compile. A generator that is part of your own project is not: build that one separately.

Version 0.1.0 has neither `--toolchain` nor building for another system on Windows. The next version has both.

No console SDK was tried. Which libraries of the example build for one is not known: SDL, for example, has its console ports in private repositories.
