# Getting started

This page walks through building `mud` from source, creating an application and a library, adding a dependency, and setting up your editor.

## Install a release

No release has been published yet: until one is, build `mud` from source (next section). Once a release exists, these scripts install the latest one:

```sh
# Linux and macOS
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

```powershell
# Windows (x86-64)
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

They download the archive for your system, check its SHA-256 checksum, and put `mud` in `~/.local/bin` (`%USERPROFILE%\.local\bin` on Windows), with no root or administrator rights. When that folder is not on your `PATH`, they print the line that adds it. Set `MUD_INSTALL_DIR` to install somewhere else, or `MUD_DOWNLOAD_URL` to `https://github.com/flicksell/mudskipper/releases/download/<tag>` for one release.

- **Linux:** one static binary for x86-64 and one for arm64, which run on any distribution. On a musl distribution such as Alpine, point `MUD_CMAKE` and `MUD_NINJA` at the distribution's CMake and Ninja: the ones `mud` downloads need glibc.
- **macOS:** one binary for Apple Silicon and Intel, macOS 11 or later. It is not signed with a Developer ID yet. The script downloads with `curl`, so macOS does not block it; if you download the archive with a browser instead, run `xattr -d com.apple.quarantine mud` once before the first run.
- **Windows:** x86-64 only, no Visual C++ Redistributable needed. The binary is not code-signed yet, so SmartScreen may warn about a copy downloaded with a browser.

How releases are built and tested: [`notes/release.md`](notes/release.md).

## Install `mud` from source

To build `mud`, install a C++23 compiler (Apple Clang 16+, GCC 13+, Clang 19+ on Linux, or MSVC 19.38+), CMake 3.28 or newer, and Ninja.

macOS:

```sh
xcode-select --install
brew install cmake ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
mkdir -p ~/.local/bin
cp build/mud ~/.local/bin/mud
export PATH="$HOME/.local/bin:$PATH"
```

Debian or Ubuntu:

```sh
sudo apt install build-essential cmake ninja-build
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
mkdir -p ~/.local/bin
cp build/mud ~/.local/bin/mud
export PATH="$HOME/.local/bin:$PATH"
```

Fedora or Arch Linux: install `gcc-c++ cmake ninja-build` (Fedora) or `base-devel cmake ninja` (Arch), then run the same `cmake` commands.

Windows (from a Visual Studio Developer PowerShell with Ninja installed):

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
```

Add `export PATH="$HOME/.local/bin:$PATH"` to your shell profile on macOS or Linux, or put `build\mud.exe` in a folder on your `PATH` on Windows. Check that `mud` works:

```mud
$ mud --version
mud 0.0.1 (9645c699ca8f aarch64-apple-darwin)
```

On first use, `mud` downloads its pinned CMake (4.5.1) and Ninja (1.13.2) into `~/.mud/tools/` (`%LOCALAPPDATA%\mud\tools\` on Windows) and verifies their SHA-256 checksums. If you want to use copies already installed on your machine instead, set `MUD_CMAKE` and `MUD_NINJA`:

```sh
export MUD_CMAKE="$(which cmake)"
export MUD_NINJA="$(which ninja)"
```

## Create an application and add a library

Create a new project folder with `mud new`:

```mud
$ mud new hello
    Creating application `hello`
$ cd hello
```

`mud new` creates three files:

- `mud.toml` with `name = "hello"`, `version = "0.1.0"`, and `cpp = 20`.
- `src/main.cpp` printing `Hello from hello!`.
- `.gitignore` ignoring `.mud/` and `compile_commands.json`.

Add `fmt` from the built-in index:

```mud
$ mud add fmt
      Adding fmt 12.2.1 to dependencies
```

`mud add` appends `fmt = "12.2.1"` to `[dependencies]` in `mud.toml` and pins the commit in `mud.lock`. It uses no network for an index library and does not fetch or build anything yet.

Edit `src/main.cpp` to use `fmt`:

```cpp
#include <fmt/core.h>

int main() {
  fmt::print("Hello from {} (fmt {})\n", "hello", FMT_VERSION);
  return 0;
}
```

Build and run the program:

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

`mud` fetched `fmt` into `~/.mud/src/`, configured and built it as a static library into `~/.mud/store/`, generated `.mud/gen/CMakeLists.txt`, compiled `src/main.cpp`, and ran `.mud/build/dev/bin/hello`.

Run it a second time:

```mud
$ mud run
    Building hello v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.01s
     Running .mud/build/dev/bin/hello
Hello from hello (fmt 120201)
```

Pass `--release` to build with optimizations in a separate `.mud/build/release/` directory:

```mud
$ mud build --release
   Resolving fmt 12.2.1
    Building fmt 12.2.1
 Configuring hello v0.1.0 (release)
    Building hello v0.1.0 (release)
[1/2] Building CXX object CMakeFiles/bin_hello.dir/.../hello/src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished release in 2.70s
```

Run `mud clean` to delete generated files and build output inside `.mud/` and `compile_commands.json`. Your built dependencies in `~/.mud/store/` and `mud.lock` stay untouched.

```mud
$ mud clean
    Removing .mud/build
    Removing .mud/gen
    Removing .mud/state.json
    Removing .mud/toolchain
    Removing compile_commands.json
```

## Create a library with tests

Pass `--lib` to scaffold a library and a test:

```mud
$ mud new calc --lib
    Creating library `calc`
$ cd calc
```

This creates:

- `include/calc/calc.hpp` and `src/calc.cpp` defining `int calc::add(int, int)`.
- `tests/add.cpp` testing `calc::add`.
- `mud.toml` and `.gitignore`.

Run all tests, or pass one or more exact test names:

```mud
$ mud test
 Configuring calc v0.1.0 (dev)
    Building calc v0.1.0 (dev)
[1/4] Building CXX object CMakeFiles/calc.dir/.../calc/src/calc.cpp.o
[2/4] Building CXX object CMakeFiles/test_add.dir/.../calc/tests/add.cpp.o
[3/4] Linking CXX static library lib/libcalc.a
[4/4] Linking CXX executable bin/test_add
    Finished dev in 0.29s
     Testing 1 test
Test project .../calc/.mud/build/dev
    Start 1: add
1/1 Test #1: add ..............................   Passed    0.02 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.02 sec
$ mud test add
    Building calc v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.01s
     Testing 1 test
Test project .../calc/.mud/build/dev
    Start 1: add
1/1 Test #1: add ..............................   Passed    0.00 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.00 sec
```

Each test runs with the project root as its working directory, so tests can open data files by relative path. A test passes when it exits with `0`.

## Initialize an existing folder

Run `mud init` inside an existing directory to create `mud.toml`, `.gitignore`, and starter source files without touching any file that already exists. If the folder name is not a valid package name (lower-case ASCII letters, digits, `_`, `-`), pass `--name`:

```mud
$ mud init --name my-app
    Creating application `my-app`
```

If the directory already has a `CMakeLists.txt`, you need no `mud init`: run `mud build`, and `mud` builds the project as CMake does on this machine. `mud init` there lists in `mud.toml` what the project takes from the machine, and isolates it from the rest. See [Adopting mud in an existing project](adopting.md).

## Project layout conventions

You can run `mud` from the project root or any subdirectory inside it; `mud` walks upward to find `mud.toml`.

Without `[lib]`, `[[bin]]`, or `[[test]]` tables in `mud.toml`, `mud` turns files on disk into targets automatically:

| On disk | Target created |
|---|---|
| `src/main.<ext>` | Executable named after `package.name` |
| `src/bin/<name>.<ext>` | Executable named `<name>` |
| Every other source file under `src/` | Static library named after `package.name` |
| `include/` containing at least one file | Public include directory of the library |
| `tests/<name>.<ext>` | CTest test executable named `<name>` |

Rules to keep in mind:

- **Source extensions:** `.cpp`, `.cc`, `.cxx`, `.c++` (C++) and `.c` (C), matched in lower case. Hidden files and directories (starting with `.`) are skipped.
- **Direct children only for binaries and tests:** `src/bin/sub/tool.cpp` is not a binary, `tests/sub/check.cpp` is not a test, and `src/sub/main.cpp` is a library source.
- **Header-only libraries:** if `include/` has files and there are no library sources, the library is header-only (`INTERFACE`). An empty `include/` directory counts as absent because git does not store empty folders.
- **Automatic regeneration:** adding or removing a source file is picked up on the next `mud build`, `mud run`, or `mud test`.
- **Linking:** the library links `[dependencies]` publicly (`INTERFACE` when header-only). Executables link the library and `[dependencies]`. Tests link the library, `[dependencies]`, and `[dev-dependencies]`. When the library is static, the package's own executables and tests link it whole (`WHOLE_ARCHIVE`) so self-registering objects are not dropped.
- **Include directories:** `include/` is public on the library; `src/` is private on the library, executables, and tests; `tests/` is private on tests.

### Custom layouts

To use your own folder structure, add explicit `[lib]`, `[[bin]]`, or `[[test]]` tables in `mud.toml`. Each explicit table disables automatic discovery only for its own kind. Files claimed by `[[bin]]` or `[[test]]` are always excluded from `[lib]`, even if a glob such as `src/**/*.cpp` matches them.

```toml
[package]
name = "calc"
version = "0.2.0"
cpp = 20

[lib]
type = "static"
sources = ["core/**/*.cpp"]
include = ["headers"]

[[bin]]
name = "calc-cli"
main = "apps/cli.cpp"
sources = ["apps/format.cpp"]

[[test]]
name = "arith"
main = "checks/arith.cpp"
```

See the [Manifest reference](manifest.md) for every key.

## Build profiles

`mud` has two build profiles:

| Profile | Flag | Project build type | Dependency build type (macOS / Linux) | Dependency build type (Windows MSVC) | Build directory |
|---|---|---|---|---|---|
| `dev` | default | `Debug` | `RelWithDebInfo` | `Debug` | `.mud/build/dev/` |
| `release` | `--release` | `Release` | `Release` | `Release` | `.mud/build/release/` |

On macOS and Linux, dependencies build with `RelWithDebInfo` in `dev` mode so debug builds run quickly while keeping debug symbols. On Windows with MSVC, Debug and Release runtimes (`/MDd` and `/MD`) cannot be linked together, so dependencies match the project's build type.

## The `build.cmake` escape hatch

When you need custom CMake logic (code generation, platform flags, sanitizers, or linking an optional target from a dependency), create a `build.cmake` file next to `mud.toml` (or point `[cmake] script` at another path). `mud` includes it at the end of the generated `CMakeLists.txt`, after all targets and `[build]` settings are defined.

Fixed target names you can refer to in `build.cmake`:

| Kind | CMake target name | Output name | Alias |
|---|---|---|---|
| Library | `<package.name>` | `lib<name>.a` / `.dylib` / `.so` / `<name>.lib` | `<package.name>::<package.name>` |
| Executable | `bin_<name>` | `<name>` | — |
| Test | `test_<name>` | `test_<name>` | — |

Variables defined for `build.cmake`:

| Variable | Value |
|---|---|
| `MUD_PROJECT_DIR` | Absolute path to the folder holding `mud.toml` |
| `MUD_PACKAGE_NAME` | `package.name` |
| `MUD_PACKAGE_VERSION` | Full `package.version` (including `-prerelease`) |
| `MUD_PROFILE` | `dev` or `release` |
| `MUD_LIB` | Library target name, or empty |
| `MUD_BINS` | List of executable targets (`bin_<name>`) |
| `MUD_TESTS` | List of test targets (`test_<name>`) |
| `MUD_TARGETS` | All targets combined |
| `MUD_DEP_TARGETS` | Dependency targets linked into every target (defined only with dependencies) |
| `MUD_DEV_DEP_TARGETS` | Extra dependency targets linked into tests (defined only with dependencies) |
| `MUD_AS_DEPENDENCY` | `TRUE` when the package is built as another project's dependency; its executables and tests do not exist then |

Example `build.cmake` generating a version header and turning on UndefinedBehaviorSanitizer in `dev` builds:

```cmake
configure_file(
  "${MUD_PROJECT_DIR}/src/version.hpp.in"
  "${CMAKE_BINARY_DIR}/generated/version.hpp"
  @ONLY
)
foreach(target IN LISTS MUD_TARGETS)
  target_include_directories(${target} PRIVATE "${CMAKE_BINARY_DIR}/generated")
endforeach()

if(MUD_PROFILE STREQUAL "dev")
  foreach(target IN LISTS MUD_BINS MUD_TESTS)
    target_compile_options(${target} PRIVATE -fsanitize=undefined)
    target_link_options(${target} PRIVATE -fsanitize=undefined)
  endforeach()
endif()
```

Note that if your library is header-only, `MUD_LIB` is an `INTERFACE` target and is included in `MUD_TARGETS`; use `MUD_BINS` and `MUD_TESTS` when applying `PRIVATE` compile options.

## Editor setup

Every build generates `.mud/build/<profile>/compile_commands.json` and copies it to `compile_commands.json` at the project root.

- **clangd (VS Code, Neovim, Helix, Zed, Emacs):** clangd reads `compile_commands.json` from the project root automatically. Run `mud build` once after cloning or adding new source files so the file is up to date.
- **CLion:** open `compile_commands.json` as a Compilation Database project.

## Next steps

- Learn how dependencies, `[overrides]`, and `mud.lock` work in [Dependencies](dependencies.md).
- Build a CMake project you already have, and move its libraries one at a time: [Adopting mud in an existing project](adopting.md).
- Browse the full [`mud.toml` reference](manifest.md) or [Command reference](commands.md).
