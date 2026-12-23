# mudskipper

[![CI](https://github.com/flicksell/mudskipper/actions/workflows/ci.yml/badge.svg)](https://github.com/flicksell/mudskipper/actions/workflows/ci.yml)

`mud` is a build and package tool for C and C++ that drives CMake and Ninja underneath.

In an existing CMake project with no `mud.toml`, `mud build` builds it as CMake does on your machine and tells you what it took from the machine. From there, `mud add <name>` moves one library at a time into `mud`'s store without editing `CMakeLists.txt`, `mud status` shows what is left, and `mud init --isolated` turns on a strict isolated build.

In a new project, `mud` builds from `mud.toml` with no `CMakeLists.txt` to write. Dependencies managed by `mud` are pinned in `mud.lock`, built statically into a shared per-user store (`~/.mud` on macOS and Linux, `%LOCALAPPDATA%\mud` on Windows), and isolated from host libraries.

## In an existing CMake project

Run `mud build` in the folder holding `CMakeLists.txt`. Nothing is written outside `.mud/`:

```mud
$ mud build
 Configuring cmakeapp (dev) as CMake does on this machine
    Building cmakeapp (dev)
[1/2] Building CXX object CMakeFiles/cmakeapp.dir/main.cpp.o
[2/2] Linking CXX executable cmakeapp
       Using 1 package from this machine: mud status lists it, mud init records it
    Finished dev in 0.82s, not isolated
$ mud status
Package  From                                                                                     To move it to mud
ZLIB     this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr, not isolated  mud add zlib
```

`not isolated` is exact: that build is as reproducible as plain CMake on this machine, no more.

Move one library at a time to `mud` with `mud add <name>`. That library is pinned in `mud.lock` and built statically from source into `mud`'s store, while everything else keeps coming from the machine (`from-machine = ["*"]`). Run `mud init` to record only the machine packages found today, or `mud init --isolated` to require every library to come from `mud` (besides the compiler and platform). See [Existing CMake projects](docs/adopting.md).

| State | From `mud`'s store (pinned in `mud.lock`) | From this machine |
|---|---|---|
| No `mud.toml` | `FetchContent` declarations `mud` builds (pinned in `.mud/mud.lock`, not committed) | Everything else |
| `from-machine = ["*"]` (`mud add`) | `[dependencies]` and `FetchContent` declarations | Everything else |
| `from-machine = ["ZLIB", ...]` (`mud init`) | `[dependencies]` and `FetchContent` declarations | Listed packages, compiler, and platform |
| No `from-machine` (`mud init --isolated`, `mud new`) | Every library | Compiler and platform only |

## In a new project

Create a project, add `fmt` from the index, and run it:

```mud
$ mud new hello
    Creating application `hello`
$ cd hello
$ mud add fmt
    Updating index from https://github.com/flicksell/mudskipper (main, registry)
      Adding fmt 12.2.1 to dependencies
```

Edit `src/main.cpp`:

```cpp
#include <fmt/core.h>

int main() {
  fmt::print("hello from fmt {}\n", FMT_VERSION);
  return 0;
}
```

Build and run:

```mud
$ mud run
    Fetching fmt 12.2.1
   Resolving fmt 12.2.1
    Trimming fmt 12.2.1: FMT_DOC=OFF, FMT_TEST=OFF
    Building fmt 12.2.1
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_hello.dir/.../hello/src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished dev in 4.38s
     Running .mud/build/dev/bin/hello
hello from fmt 120201
```

A second run skips dependency resolution and CMake configure, and any other project on the machine reuses `fmt` from the store without rebuilding it. See [Getting started](docs/getting-started.md).

## Measured numbers and their limits

- **Unseen existing CMake projects** ([`docs/notes/held-out-2.md`](docs/notes/held-out-2.md)): on 40 projects never looked at before, plain CMake (with Ninja) built 27 of 40 on Linux, 21 of 31 on Windows, and 19 of 27 on macOS (67 builds across 32 projects; 10 macOS jobs got no runner). `mud build` with no `mud.toml` built **67 of 67** where plain CMake built (plus 1 where plain CMake stopped on missing OpenSSL and `mud` built after `mud add openssl`). Limits: this does not mean every CMake project builds; both sides used Ninja, `mud` used CMake 4.5.1, configure options were not compared, and 0 of 67 still allows a real failure rate of up to roughly 1 in 20. In 6 Linux `mud add` trials, all 6 built and 5 linked the store copy; 1 (`enet` via `pkg_check_modules`) stayed on the machine copy silently because the store entry installs no `.pc` file. That is fixed since: in 18 later trials ([`docs/notes/moving-over.md`](docs/notes/moving-over.md)), 14 built and all 14 took the store copy.
- **Strict isolated builds of unseen projects** ([`docs/notes/held-out-projects.md`](docs/notes/held-out-projects.md)): when every library had to come from `mud`'s store with nothing from the machine, 10 of 40 built on Linux, 10 of 39 on macOS, and 6 of 38 on Windows; a quarter to a third stopped on a library not yet in the index. That is why `mud build` starts open and moves libraries one at a time.
- **Library index** ([`registry/`](registry/)): **210** entries today — 158 CMake libraries, 18 `sources` recipes (such as `sqlite3`, `stb`, `imgui`, `lua`), and 34 `commands` recipes (such as `openssl`, `libsodium`, `luajit`, `ffmpeg`, `icu`). `mud` fetches `registry/` from GitHub into `~/.mud/index/` and keeps a copy compiled into the binary for offline use.
- **Index pass rates** ([`docs/notes/m2-windows.md`](docs/notes/m2-windows.md)): in the full sweep when the index held 193 entries, **191 of 193** built and linked on minimal Linux x86-64, **188 of 193** on macOS arm64, and **171 of 193** on Windows (MSVC), with 13 skipped on Windows via `systems` and 9 failing there. The 17 entries added since (including Qt modules and `extra-cmake-modules`) were checked individually on PRs rather than in one combined 210-entry sweep.
- **Libraries outside the index and recipe sizes** ([`docs/notes/recipe-size.md`](docs/notes/recipe-size.md)): with automatic trimming of tests, examples, benchmarks, docs, fuzzers, and tools enabled, **51% to 56%** of CMake libraries tried bare with no index entry built with no settings at all (59 of 115 on Windows, 64 of 117 on Linux, 65 of 117 on macOS), and **60% to 64%** needed at most one line (a target name or CMake package name). Across all 210 index entries today, the median entry is 8 lines total (3 lines beyond name, version, and source for CMake entries; 6 for `sources`; 14.5 for `commands`).
- **Compilers and platforms** ([`docs/compilers.md`](docs/compilers.md)): tested weekly across GCC 9–16, Clang 14–23 (libstdc++ and libc++), Apple Clang 16–21, MSVC 19.29–19.52, `clang-cl`, Clang targeting MSVC, and MinGW-w64 GCC on Ubuntu, Debian, Arch, Alpine (musl), macOS, and Windows.

## What does not work yet

- **Shared library dependencies:** every dependency is built and linked statically. A dependency that installs a shared library (`.dylib`, `.so`, `.dll`, or `.framework`) is rejected. A project's own `[lib]` may set `type = "shared"`, though symbol exports are not generated automatically on Windows.
- **Unix-only `commands` recipes on Windows:** `commands` recipes run on Windows in Visual Studio's environment with no shell (`openssl` uses Strawberry Perl and `nmake`; `luajit` and `libsodium` use `cmd`; `icu` uses its Windows recipe). Libraries with no Visual C++ build (14 entries, including `ffmpeg`, `gmp`, `libffi`, `ncurses`, `readline`) are marked `systems = ["linux", "macos"]`, and 9 entries in the 193-entry sweep still fail on Windows (see [Platform notes](docs/platforms.md#current-windows-limits)).
- **No prebuilt release binaries yet:** build `mud` from source using the commands below.
- **Not yet implemented:** workspaces, version ranges, library `features`, `[profile.*]` tables, and full MinGW store/runtime support.

## Install

No release has been published yet; build from source below. Once a release is published, the install scripts download the release archive, verify its SHA-256 checksum, and put `mud` in `~/.local/bin` (`%USERPROFILE%\.local\bin` on Windows):

```sh
# Linux and macOS
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

```powershell
# Windows (x86-64)
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

See [Getting started](docs/getting-started.md#install-a-release) for details.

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

Put `build/mud` (or `build\mud.exe`) on your `PATH`, then check `mud --version` and `mud doctor`. On first use, `mud` downloads its pinned CMake (4.5.1) and Ninja (1.13.2) into `~/.mud/tools/` (`%LOCALAPPDATA%\mud\tools\` on Windows); set `MUD_CMAKE` and `MUD_NINJA` to use copies already installed.

## Documentation

- [Documentation overview](docs/index.md)
- [Getting started](docs/getting-started.md) — installing, new projects, layout conventions, `build.cmake`, editor setup, completions
- [Examples](docs/examples.md) — small complete projects: tools, servers, windows, tests, code generation
- [Existing CMake projects](docs/adopting.md) — building without `mud.toml`, moving libraries one at a time, `mud status`, `mud init`, `FetchContent`, and wrapped errors
- [Dependencies](docs/dependencies.md) — index, `mud index update`, git, archive, and `path` dependencies, per-system tables, trimming, `[overrides]`, `mud.lock`, `mud update`
- [Adding a library not in the index](docs/adding-libraries.md) — CMake options and targets, `deps`, `sources` and `commands` recipes, `mud-package.toml`
- [Contributing an entry to the index](docs/contributing-to-index.md) — writing and testing files in `registry/`
- [Manifest reference (`mud.toml`)](docs/manifest.md) — every table and key with examples
- [Command reference](docs/commands.md) — commands, flags, status lines, exit codes, and environment variables
- [Platform notes](docs/platforms.md) — macOS, Linux, and Windows behaviour, tools, Windows recipes, and limits
- [Compilers and platforms](docs/compilers.md) — tested compilers and versions
- [Troubleshooting](docs/troubleshooting.md) — real error messages and how to fix them
- [How it works](docs/how-it-works.md) — the per-user store, build isolation, trimming, and leak checks
- [For contributors](docs/for-contributors.md) — contracts, measurement notes, tests, and site generator
