# Build for another system

`mud` builds for the machine it runs on. To build for a phone, the web or another processor, give it a CMake toolchain file: a short file that names the compiler for that system. The SDK of the system often brings one.

## Linux on ARM

This file is for Debian and Ubuntu, after `sudo apt install g++-aarch64-linux-gnu`:

```cmake
# cmake/arm64.cmake
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_FIND_ROOT_PATH /usr/aarch64-linux-gnu)
```

```mud
$ mud build --toolchain cmake/arm64.cmake
...
       Using the toolchain file `cmake/arm64.cmake`, for Linux arm64
...
    Finished dev for Linux arm64 in 4.82s, isolated
```

Your code and all your libraries are compiled for that system. The result is in `.mud/targets/arm64/build/dev/`, beside your normal build.

If you always build for the same system, name the file in `mud.toml` and leave out the flag:

```toml
[cmake]
toolchain = "cmake/arm64.cmake"
```

To start such a program with `mud run` and `mud test`, install an emulator (`sudo apt install qemu-user`) and add this line to the file: `set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-aarch64;-L;/usr/aarch64-linux-gnu")`.

## Android

Write a file that uses the one from the NDK:

```cmake
# cmake/android.cmake
set(ANDROID_ABI arm64-v8a)
set(ANDROID_PLATFORM android-24)
include("$ENV{ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake")
```

## WebAssembly

Use the file that comes with Emscripten. `mud run` starts the program with Node:

```sh
mud run --toolchain "$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"
```

In `mud.toml`, write `$env{EMSDK}` for `$EMSDK`.

## Windows on ARM

From a Windows machine with an x64 processor, tick *MSVC build tools for ARM64* in the Visual Studio Installer. The file is two lines:

```cmake
# cmake/windows-arm64.cmake
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR ARM64)
```

## Older Macs, and both kinds of Mac

You don't need a toolchain file for these.

A program runs on the macOS version you build it on, and on newer ones. To support older Macs, name the oldest version:

```toml
[cmake]
options = { CMAKE_OSX_DEPLOYMENT_TARGET = "13.0" }
```

For a program that runs on Apple silicon and on Intel, set `CMAKE_OSX_ARCHITECTURES = "arm64;x86_64"` in the same place.

## Programs that your build runs

Some projects compile a program and run it during the build, for example to generate code. Such a program has to run on your machine, not on the phone. `mud` notices this and compiles it for your machine first.

In this `build.cmake`, the program `embed` writes a source file for the program `motto`:

```cmake
add_custom_command(
  OUTPUT motto.cpp
  COMMAND bin_embed "${MUD_PROJECT_DIR}/data/motto.txt" motto.cpp
  DEPENDS bin_embed "${MUD_PROJECT_DIR}/data/motto.txt"
  VERBATIM
)
target_sources(bin_motto PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/motto.cpp")
```

```mud
$ mud build --toolchain cmake/arm64.cmake
...
    Building fmt 12.2.1
 Configuring motto v0.1.0 (dev)
...
    Building fmt 12.2.1 for this machine
 Configuring motto v0.1.0 (dev) for this machine
    Building bin_embed of motto v0.1.0 for this machine
...
    Building motto v0.1.0 (dev)
...
[3/6] Generating motto.cpp
...
```

Libraries are compiled for both systems, so the first build takes longer. In your own CMake files, don't leave such a program out when `CMAKE_CROSSCOMPILING` is set, or `mud` can't find it.

## Libraries that can't be built this way

Libraries with a CMake, Meson or `configure` build work. A few have a build of their own that knows only your machine. `mud` refuses these and names them.

If a library has to run something that it just compiled for the other system, set an emulator in the toolchain file, as above for Linux.

## Good to know

- Variables of your shell that the file uses, such as `$ENV{ANDROID_NDK_HOME}`, are passed on to the libraries. If only the SDK's compiler reads a variable, mention it in a comment in your file.
- A CMake project without a `mud.toml` uses the file in the environment variable `CMAKE_TOOLCHAIN_FILE`.
