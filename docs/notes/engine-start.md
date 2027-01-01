# Starting a game engine

For somebody who starts an engine with `mud`: what works on Linux, Windows and macOS, what does not, and what to do meanwhile. Everything here was seen in the [engine-start](../../examples/engine-start/) example, which is a place to start from: copy the folder.

## What works

Each part builds, links and runs in debug and release, without a screen:

| Part | Libraries | Linux | Windows | macOS |
|---|---|---|---|---|
| Window and input | `sdl3` | yes | yes | yes |
| Vulkan | `vulkan-headers`, `volk`, `vk-bootstrap`, `vulkan-memory-allocator`, `vulkan-loader`, `moltenvk` | yes, on Mesa's software driver and without a driver | builds; run without a driver only | yes, on the index's MoltenVK |
| Validation layer | `vulkan-validationlayers` | yes, it finds a mistake made on purpose | builds; not seen at work, for want of a driver | yes, as on Linux |
| Direct3D 12 | `directx-headers` | | yes, on the software adapter | |
| Shaders | `shaderc`, `spirv-reflect` | yes | yes | yes |
| Models and textures | `fastgltf`, `stb`, `meshoptimizer`, `ktx` | yes | yes | yes |
| Entities and physics | `entt`, `joltphysics`, `glm` | yes | yes | yes |
| Sound | `miniaudio` | yes, into memory | yes, into memory | yes, into memory |
| Tools | `imgui`, `spdlog`, `fmt`, `tracy` (off) | yes | yes | yes |

**What nobody has seen yet:** a picture. The machines of the runs have no screen, so no surface, swapchain or frame on a window was tried, nor a sound card or Tracy's connection to its viewer.

## Vulkan

Build without the Vulkan SDK: `vulkan-headers` has the headers and `volk` loads the functions while the program runs. Set `VK_NO_PROTOTYPES` in `[build] defines`, or a header that includes Vulkan's before volk declares functions nobody links.

The machine that runs the program needs a loader and a driver ([Supported systems](../libraries/volk.md)). `vulkan-loader` is a loader of the project's own, which volk finds in `mud run` and `mud test`. A build server needs no driver: the example says that there is none and passes. To test with one on Linux without a graphics card, install `mesa-vulkan-drivers`, which draws on the processor.

### Validation

`vulkan-validationlayers = { version = "1.4.370.0", profiles = ["dev"] }` in `[dependencies]` is all that a debug build needs beside the loader. Nothing links it: the loader opens it once the program has said where it is. The example does both in a few lines, and they are the same on each system:

- `build.cmake` finds the folder of the layer in the `dev` profile and gives it to the code as a definition.
- `src/vulkan_files.cpp` puts it into `VK_ADD_LAYER_PATH` before the first call of Vulkan. So `mud run`, `mud test`, a debugger and the program started by hand all have it.
- `src/gpu.cpp` asks vk-bootstrap for the layer and counts what it finds.

On Windows the loader heeds that variable only in a program that does not run as an administrator.

The layer is the largest library of the example to build. With `profiles = ["dev"]` a release build neither builds nor needs it ([Only in dev builds](../library-settings.md#only-in-dev-builds)). Before, it was built for the release too.

Tracy stays in both profiles: what a profiler measures counts in a release build, and `TRACY_ENABLE = false` makes its macros do nothing.

### macOS

macOS has no Vulkan of its own; `moltenvk` puts it on top of Metal. Neither the Vulkan SDK nor Homebrew is needed:

- **With volk,** as in the example, take it as a shared library: `moltenvk = { version = "1.4.2", options = { BUILD_SHARED_LIBS = true } }`. volk loads it by itself, or through `vulkan-loader`, which the validation layer needs. The loader is told where it is with `VK_ADD_DRIVER_FILES`.
- **Without volk,** `mud add moltenvk` links it into the program, which then calls Vulkan's functions directly and is one file. The example does not show this way.
- **Where it was seen:** on GitHub's Macs, which are virtual machines: with Apple silicon, and with an Intel processor. No run on a real Mac is recorded yet, neither with Apple silicon nor with an Intel processor and a graphics card.
- **On a virtual Intel Mac,** such as GitHub's `macos-15-intel`, set `MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0` in the environment. Without it the program ends with SIGABRT and no message at the first `vkCreateInstance`: Apple's Metal driver for those machines lacks the argument encoders that MoltenVK asks for. Leave it unset elsewhere, since it lowers how many resources a shader can use.
- **Without Apple's GPU, memory that the processor writes may need a flush,** which Apple silicon never does. Create a buffer that you fill with `vmaCopyMemoryToAllocation` with `VMA_ALLOCATION_CREATE_MAPPED_BIT`, as `src/gpu.cpp` does: without the flag, VulkanMemoryAllocator 3.5.0 unmaps the memory before it flushes it, and the validation layer reports a mistake.
- **In a debug build** MoltenVK has its assertions, as every library has. If a program stops at the first call of Vulkan with `Cereal Archive definitions incomplete`, `mud.lock` names an older build of it: run `mud update moltenvk`. That build also says that there are 16 descriptor sets, and MoltenVK 1.4.2 has 8.
- To give a program with the shared library to others, put `libMoltenVK.dylib` and its manifest into the application's bundle yourself. `mud` has no packaging command.

## Direct3D 12

`directx-headers` in `[dependencies]` is built on Windows and left out elsewhere. Guard the code with `#ifdef _WIN32`, and link `d3d12` and `dxgi` in `build.cmake`. A machine without a graphics card still has WARP, the software adapter of Windows: the example asks for it last, and GitHub's Windows machines run it.

HLSL: `shaderc` compiles it to SPIR-V for Vulkan. DXIL, which Direct3D 12 takes, is made by `dxc` alone:

- **On Windows,** use the one of the Windows SDK from `build.cmake`, or a newer [release](https://github.com/microsoft/DirectXShaderCompiler/releases). The index does not offer its own there yet.
- **On Linux,** `mud add dxc` builds it, as a program (`COMMAND dxc::dxc`) and a library. It is a fork of LLVM, so the first build takes about 20 minutes on a machine with 4 processors. The example leaves it out for that reason. The index offers it on macOS too, where nobody has built it yet.

## Shaders

`shaderc` brings the compiler `glslc`, and `build.cmake` runs it during the build. The example turns each file of `shaders/` into the words of an array, optimized, and compiles it again when it or a file it includes changes. `spirv-reflect` reads the bindings back, by their names because of `-g`: `-O` alone leaves names out.

- To compile while the engine runs, for hot reload, use the functions of `shaderc`.
- `glslang` alone has a compiler too ([Programs that come with a library](../build-cmake.md#generate-a-source-file)), which does not optimize. `spirv-tools` has `spirv-opt`, `spirv-val` and others for SPIR-V from any compiler: `find_program(SPIRV_OPT spirv-opt REQUIRED)` in `build.cmake`.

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
| First build, debug | 12 min | 22 min | 13 min |
| Then the first release build | 8 min | 12 min | 8 min |
| Fresh clone, libraries in the store | 10 to 12 s | 30 s | 16 to 24 s |
| One shader changed | 2 s | 3 s | 3 s |

The validation layer is the largest part of it. Before it, MoltenVK and shaderc were in the example, a first build took 3 to 7 minutes.

Every library is built again for the release build, but for the validation layer, which only debug builds have. With the layer in both, the first release build took 12, 23 and 17 minutes.

In continuous integration, [keep the store between runs](../continuous-integration.md), or each run pays for the first build.

## Consoles

A console's SDK comes with a CMake toolchain file, and `mud` needs no more than that file. It knows no console by name:

```sh
mud build --toolchain "$CONSOLE_SDK/console.cmake"
```

The build for the console has a folder of its own, `.mud/targets/console/`, so it stands beside the one for your machine. A project that is only for a console names the file in `mud.toml` instead ([Build for another system](../cross-compile.md)).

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
