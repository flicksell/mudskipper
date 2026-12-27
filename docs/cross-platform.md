# Cross-platform settings

One `mud.toml` and one `mud.lock` serve macOS, Linux and Windows. This guide shows how to say what differs between them.

## Library options for one system

Add a `linux`, `macos` or `windows` table to the library's entry. It is laid over the entry on that system and ignored on the others:

```toml
[dependencies.curl]
version = "8"
options = { CURL_USE_LIBPSL = false }

[dependencies.curl.windows]
options = { CURL_USE_OPENSSL = false, CURL_USE_SCHANNEL = true }
```

`options` are merged one by one. To drop an option that the entry or the index sets, give it the value `{ unset = true }`:

```toml
[dependencies.fmt]
version = "12"
options = { FMT_OS = false }

[dependencies.fmt.macos]
options = { FMT_OS = { unset = true } }
```

`mud add` writes a library on one line, as `fmt = "12.2.1"`. TOML does not let a table extend such a line, so rewrite the entry as `[dependencies.fmt]` with `version = "12.2.1"` first.

The source and the version of a library are the same on every system. A system table takes every other setting except `find`.

## Another recipe on one system

A system table can also change how the library is built. Here Windows compiles the files, and the other systems run the library's makefile:

```toml
[dependencies.mk]
git = "https://example.com/mk.git"
tag = "v1.0"
build = "commands"

[dependencies.mk.commands]
tools = ["make"]
build = [["make", "-f", "{source}/Makefile", "SRC={source}"]]
install = [["make", "-f", "{source}/Makefile", "SRC={source}", "PREFIX={prefix}", "install"]]

[dependencies.mk.windows]
build = "sources"

[dependencies.mk.windows.sources]
files = ["mk.c"]
include = ["."]
```

## Libraries that exist on some systems

Some entries of the index build on certain systems only: `liburing` on Linux, `pthreads4w` on Windows, `readline` on Linux and macOS. On another system, `mud` leaves such a dependency out and says so:

```mud
$ mud build
    Skipping `pthreads4w`, which the index builds on windows only
 Configuring z v0.1.0 (dev)
...
$ mud status
Package     From                                                 To move it to mud
pthreads4w  not built here: the index builds it on windows only
```

Guard the code that uses it with `#ifdef _WIN32` and the like. In a project with its own CMake files, guard the lookup with `if(WIN32)`.

There is no other way to name a dependency for one system only.

## Build for another system

`mud` builds for the machine it runs on. To build for another, name a CMake toolchain file: the one your SDK comes with, or your own. This one is for arm64 Linux, with the cross compiler of Debian and Ubuntu (`sudo apt install g++-aarch64-linux-gnu`):

```cmake
# cmake/arm64.cmake
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_FIND_ROOT_PATH /usr/aarch64-linux-gnu)
```

```toml
[cmake]
toolchain = "cmake/arm64.cmake"
```

Your code and every library are then built with that file. The libraries are kept beside those for other systems, so going back costs nothing.

```mud
$ mud build
       Using the toolchain file `cmake/arm64.cmake`, for Linux arm64
...
    Finished dev for Linux arm64 in 4.82s, isolated
```

- **An SDK outside the project** is named through the environment: `toolchain = "$env{EMSDK}/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"`.
- **What the file reads** reaches the libraries too: variables of your environment that it mentions as `$ENV{NAME}`, and `[cmake] options` that it mentions by name, such as `ANDROID_ABI`.
- **A project without a `mud.toml`** uses the file that the environment variable `CMAKE_TOOLCHAIN_FILE` names, and `mud init` writes it down.
- **`mud run` and `mud test`** start programs through `CMAKE_CROSSCOMPILING_EMULATOR`, when the file sets it: `set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-aarch64;-L;/usr/aarch64-linux-gnu")`.
- **A library that runs a program it has just built**, as many that generate code do, needs that emulator as well.
- **Libraries with a build system of their own**, such as `openssl` and `ffmpeg`, are refused.
- **`mud` on Windows** builds for Windows only.

A file that sets a compiler for this system, and no other system, works in the same way.

## Your own code

Compile definitions and warnings in `[build]` apply on every system; `mud` translates `warnings` into the flags of your compiler. For flags or sources that one system needs, use `build.cmake`:

```cmake
if(WIN32)
  target_link_libraries(bin_tool PRIVATE ws2_32)
elseif(APPLE)
  target_link_libraries(bin_tool PRIVATE "-framework CoreFoundation")
endif()
```

With MSVC, `__cplusplus` stays at `199711L` unless you pass `/Zc:__cplusplus`, which `mud` does not add. Test `_MSVC_LANG` there.

## The C runtime on Windows

Programs link the DLL runtime (`/MD`) by default. For programs that need no Visual C++ Redistributable, use the static one:

```toml
[build]
msvc-runtime = "static"
```

It applies to your code and to every library, because MSVC cannot link the two kinds together. In a project with its own CMake files, `mud` reads the choice from what CMake generates and builds the libraries to match.

## Libraries that come from the system

`mud` never builds the libraries that are part of a platform, such as OpenGL, threads, X11 or Apple's frameworks. On Linux you install their development packages; on Debian and Ubuntu, a program that opens a window with `sdl2`, `sdl3` or `glfw` needs:

```sh
sudo apt install xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev
```

[Supported systems](platforms.md#packages-for-programs-with-windows) has the command for other distributions, and lists what comes from each system.
