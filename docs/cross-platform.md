# Cross-platform settings

One `mud.toml` and one `mud.lock` serve macOS, Linux and Windows. This guide shows how to say what differs between them.

## Your own code

Put what one system needs into a table of its own: `[lib.windows]`, `[lib.macos]`, `[lib.linux]`, or `[lib.unix]` for all but Windows.

```toml
[lib.windows]
sources = ["src/*_win32.cpp"]
links = ["ws2_32"]

[lib.unix]
sources = ["src/*_posix.cpp"]
```

A file that is named there is left out on the other systems. `[build]`, `[[bin]]` and `[[test]]` take such tables too. A project that is one `src/main.cpp` uses `[build]`:

```toml
[build.windows]
links = ["ws2_32"]

[build.macos]
links = ["-framework CoreFoundation"]
```

[The manifest reference](manifest.md#for-one-system-only) lists what each table takes.

Some files need no table. `mud` compiles `.mm` files on macOS only, and `.rc` files on Windows only ([all of them](manifest.md#source-files)).

`warnings` needs no table either: `mud` translates it into the flags of your compiler. For something that depends on the processor, use `build.cmake`:

```cmake
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64" AND NOT MSVC)
  set_source_files_properties("${MUD_PROJECT_DIR}/src/crc_sse42.cpp" PROPERTIES COMPILE_OPTIONS -msse4.2)
endif()
```

## A library for one system only

`backward-cpp` prints a stack trace when a program crashes. Here only the Linux build has it:

```mud
$ mud add backward-cpp --system linux
...
      Adding backward-cpp 1.6 to dependencies, on linux only
```

The line in `mud.toml` is

```toml
[dependencies]
backward-cpp = { version = "1.6", systems = ["linux"] }
```

On Windows and macOS, `mud` neither fetches, builds nor links the library, and says so:

```
    Skipping `backward-cpp`, which mud.toml has on linux only
```

`systems` takes `windows`, `macos`, `linux`, and `unix` for all but Windows. Put the code that uses the library inside `#ifdef __linux__`, or ask for its header with [`__has_include`](dependencies.md#only-in-dev-builds). `mud.lock` is the same on every system. `mud` 0.1.1 refuses the key.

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

The source and the version of a library are the same on every system. A system table takes every other setting except `find`. There is no `unix` table here: write `linux` and `macos`.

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

## Build for another system

`mud` builds for the machine it runs on. To build for another, name a CMake toolchain file: the one your SDK comes with, or your own. This works on Linux, macOS and Windows. This file is for arm64 Linux, with the cross compiler of Debian and Ubuntu (`sudo apt install g++-aarch64-linux-gnu`):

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

Your code and every library are built with that file. `mud run` and `mud test` take the flag too.

Each toolchain file has a build folder of its own, `.mud/targets/arm64/build/dev/` for this one, and the libraries for each system are kept side by side. So you can go from one system to another and nothing is built again. `mud clean` removes all of them.

A project that is always built for one system names the file in `mud.toml`, and then needs no flag:

```toml
[cmake]
toolchain = "cmake/arm64.cmake"
```

### Android

The NDK brings its own toolchain file, which is told what to build for. Put that in a file of yours:

```cmake
# cmake/android.cmake
set(ANDROID_ABI arm64-v8a)
set(ANDROID_PLATFORM android-24)
include("$ENV{ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake")
```

### WebAssembly

Emscripten's file needs nothing more. `mud run` starts the program with Node:

```sh
mud run --toolchain "$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"
```

### Windows on ARM

From Windows on x64, two lines are enough. `mud` finds the compiler of Visual Studio for that processor, once "MSVC build tools for ARM64" is ticked in the Visual Studio Installer:

```cmake
# cmake/windows-arm64.cmake
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR ARM64)
```

### Programs your build runs

A project may build a program and run it in the same build: a code generator, a shader compiler, a tool that embeds a file. Built for another system, that program does not start here. `mud` sees which programs your build runs, and builds those for this machine first. You write nothing for it.

This `build.cmake` has the program `embed` write a source file of the program `motto`. Both use `fmt`:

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

It works in the same way in a project with its own `CMakeLists.txt`.

- **The build for this machine** is in `.mud/host/`, and holds only the programs that are run. An edit of one is noticed by the next build for the other system.
- **Libraries.** CMake configures your whole project for this machine too, so every library it uses is built for both systems. Those of an earlier build for this machine are used again.
- **The program is also built for the other system**, as every target of your project is. `mud run` and `mud test` start only what is built for that system.
- **Add the program in every build.** When your CMake files leave it out where `CMAKE_CROSSCOMPILING` is set, or add it only there, `mud` cannot build it for this machine, and the error says so. A project that has a setting of its own for where such programs are keeps working with it.
- **With an emulator** in the toolchain file, CMake starts a program that a command names by its target through the emulator, and `mud` leaves that as it is.

### Good to know

- **An SDK outside the project** is named through the environment in `mud.toml`: `toolchain = "$env{EMSDK}/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"`.
- **What the file reads** reaches the libraries too: variables of your environment that it mentions as `$ENV{NAME}`, and `[cmake] options` that it mentions by name, such as `ANDROID_ABI`. When only the SDK's compiler reads a variable, mention it in your file, in a comment if need be.
- **A project without a `mud.toml`** uses the file that the environment variable `CMAKE_TOOLCHAIN_FILE` names, and `mud init` writes it down.
- **`mud run` and `mud test`** start programs through `CMAKE_CROSSCOMPILING_EMULATOR`, when the file sets it. For the file above, after `sudo apt install qemu-user`: `set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-aarch64;-L;/usr/aarch64-linux-gnu")`.
- **Libraries that run a program while they are built**, as those that generate code do, get one that runs here: `mud` builds it for this machine first, with this machine's compiler. The same goes for a program of a library that your own CMake runs, such as `protoc`, and for [programs of your project](#programs-your-build-runs).
- **Libraries with a configure script or a Meson build** (`autotools` and `meson` recipes), such as `libffi`, `libusb` and `pixman`, are built for the other system with the same file. A few configure scripts have to run a program that they built: set `CMAKE_CROSSCOMPILING_EMULATOR` for those, as above.
- **Libraries with a build system all their own**, such as `openssl`, `ffmpeg` and `luajit`, are refused. `icu` stops too: its build needs one for this machine beside it.

A file that sets a compiler for this system, and no other system, works in the same way.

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
