# mudskipper

[![CI](https://github.com/flicksell/mudskipper/actions/workflows/ci.yml/badge.svg)](https://github.com/flicksell/mudskipper/actions/workflows/ci.yml)

`mud` is a command-line build and package tool for C and C++ that drives CMake and Ninja underneath. It builds new projects from a `mud.toml` manifest, or drives an existing `CMakeLists.txt` project without editing it. Dependencies are pinned in `mud.lock`, built statically into a shared per-user store (`~/.mud` on macOS and Linux, `%LOCALAPPDATA%\mud` on Windows), and kept isolated from libraries installed on the machine.

## 60-second start

Create a project, add `fmt` from the built-in index, and run it:

```mud
$ mud new hello
    Creating application `hello`
$ cd hello
$ mud add fmt
      Adding fmt 12.2.1 to dependencies
```

Edit `src/main.cpp`:

```cpp
#include <fmt/core.h>

int main() {
  fmt::print("Hello from {} (fmt {})\n", "hello", FMT_VERSION);
  return 0;
}
```

Build and run:

```mud
$ mud run
    Fetching fmt 12.2.1
   Resolving fmt 12.2.1
    Building fmt 12.2.1
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_hello.dir/.../hello/src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished dev in 3.62s
     Running .mud/build/dev/bin/hello
Hello from hello (fmt 120201)
```

The second run skips dependency resolution and CMake configure, and any other project on the machine reuses `fmt` from the store without rebuilding it.

## What works today

- **Built-in index:** 144 libraries in [`registry/`](registry/) — 124 CMake libraries, 8 `sources` recipes (such as `sqlite3`, `stb`, `imgui`, `lua`), and 12 `commands` recipes (such as `openssl`, `libsodium`).
- **Measured library pass rates** ([`docs/notes/recipe-size.md`](docs/notes/recipe-size.md)): 143 of 144 indexed libraries build and link on macOS, 141 of 144 on minimal Linux x86-64, and 121 of 144 on Windows (MSVC). 119 of 144 work unchanged on all three systems.
- **Top 50 C++ libraries** ([`docs/notes/corpus-linux-macos.md`](docs/notes/corpus-linux-macos.md)): 42 of 50 pass on Linux x86-64 (both minimal containers and containers loaded with distribution `-dev` packages), Linux arm64, and macOS arm64. All 42 that have index entries pass; the other 8 have no index entry yet.
- **Libraries outside the index** ([`docs/notes/recipe-size.md`](docs/notes/recipe-size.md)): among CMake libraries tried bare with no index entry, 44% to 48% build with no settings at all (51 of 115 on Windows, 53 of 117 on Linux, 56 of 117 on macOS), and 51% to 56% need at most one line (a target name or CMake package name).
- **Existing CMake projects** ([`docs/notes/wrapped-projects.md`](docs/notes/wrapped-projects.md)): 33 of 45 open-source CMake projects built in wrapped mode on macOS (16 with no `mud.toml`, 17 with a `mud.toml`). `FetchContent_Declare` / `FetchContent_MakeAvailable` declarations in a project's CMake are fetched and built through the store without adding a `mud.toml` entry.
- **Dependency management:** `mud add`, `mud remove`, `mud update`, `[dependencies]`, `[dev-dependencies]`, `[overrides]`, git URLs (with optional `submodules`), archive URLs, `sources` and `commands` recipes, `mud.lock`, and automatic transitive discovery.
- **Platforms tested in CI:** macOS Apple Silicon and Intel (Apple Clang), Ubuntu x86-64 (GCC and Clang 19), Ubuntu arm64 (GCC), and Windows x86-64 (MSVC).

## What does not work yet

- **Windows `commands` recipes:** libraries that need `configure` and `make` (or other `build = "commands"` recipes, such as `openssl` and `libsodium`) are not supported on Windows. This accounts for 14 of the 144 indexed libraries (including `curl` and `cpr`, which depend on `openssl`).
- **Shared library dependencies:** all dependencies are built and linked statically. A dependency that installs a shared library (`.dylib`, `.so`, `.dll`, or `.framework`) is rejected. A project's own `[lib]` can set `type = "shared"`, though symbol exports are not generated automatically on Windows.
- **No prebuilt release binaries yet:** build `mud` from source using the commands below.
- **Not yet implemented:** local `path` dependencies, version ranges, library `features`, `[profile.*]` tables, and using a `mud` project as a dependency of another `mud` project.

## Install

No release has been published yet, so there is nothing to install: build `mud` from source (next section). Once a release exists, these install the latest one into `~/.local/bin` (`%USERPROFILE%\.local\bin` on Windows), verifying its checksum, with no root or administrator:

```sh
# Linux and macOS
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

```powershell
# Windows
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

How releases are built and tested: [`docs/notes/release.md`](docs/notes/release.md).

## Building from source

You need a C++23 compiler (Apple Clang 16+, GCC 13+, Clang 19+ on Linux, or MSVC 19.38+), CMake 3.28 or newer, and Ninja.

macOS:

```sh
xcode-select --install
brew install cmake ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
mkdir -p ~/.local/bin
cp build/mud ~/.local/bin/mud
```

Debian / Ubuntu:

```sh
sudo apt install build-essential cmake ninja-build
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
mkdir -p ~/.local/bin
cp build/mud ~/.local/bin/mud
```

Windows (from a Visual Studio Developer PowerShell with Ninja installed):

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
```

Put `build/mud` (or `build\mud.exe`) on your `PATH`. On first use, `mud` downloads its own pinned CMake (4.5.1) and Ninja (1.13.2) into `~/.mud/tools/` (`%LOCALAPPDATA%\mud\tools\` on Windows). Set `MUD_CMAKE` and `MUD_NINJA` to use copies already on your machine.

## Documentation

- [Documentation index](docs/index.md)
- [Getting started](docs/getting-started.md) — installing, creating applications and libraries, layout conventions, `build.cmake`, editor setup
- [Manifest reference (`mud.toml`)](docs/manifest.md) — every table and key with an example
- [Dependencies](docs/dependencies.md) — index names, git and archive URLs, settings, `[dev-dependencies]`, `[overrides]`, `mud.lock`, `mud update`
- [Existing CMake projects](docs/existing-cmake.md) — wrapped mode with and without `mud.toml`, `FetchContent`, and wrapped-mode errors
- [Adding a library not in the index](docs/adding-libraries.md) — step-by-step tutorial covering CMake libraries, `options` and `targets`, `sources`, and `commands`
- [Contributing an entry to the index](docs/contributing-to-index.md) — writing and testing files in `registry/`
- [How it works](docs/how-it-works.md) — the store, build isolation, and leak checks
- [Platform notes](docs/platforms.md) — macOS, Linux, and Windows behaviour and limits
- [Troubleshooting](docs/troubleshooting.md) — error messages and how to fix them
- [Command reference](docs/commands.md) — commands, flags, exit codes, and environment variables
- [For contributors](docs/for-contributors.md) — contracts, measurement notes, tests, and building the docs site
