# Getting started

Install or build `mud`, check your machine with `mud doctor`, create an application or library, add a dependency, and set up your editor and shell completions.

## Install a release

No release has been published yet; build `mud` from source in the next section. Once a release exists, these scripts install the latest one:

```sh
# Linux and macOS
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

```powershell
# Windows (x86-64)
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

Each script downloads the archive for your system, verifies its SHA-256 checksum, and installs `mud` into `~/.local/bin` (`%USERPROFILE%\.local\bin` on Windows) with no root or administrator rights. When that folder is not on `PATH`, the script prints the line that adds it. Set `MUD_INSTALL_DIR` to install elsewhere, or `MUD_DOWNLOAD_URL` to `https://github.com/flicksell/mudskipper/releases/download/<tag>` for a specific release.

- **Linux:** one static binary for x86-64 and one for arm64 that run on any distribution. On musl distributions such as Alpine, point `MUD_CMAKE` and `MUD_NINJA` at the distribution's CMake and Ninja because the managed downloads require glibc.
- **macOS:** one universal binary for Apple Silicon and Intel, macOS 11 or later. It is not signed with a Developer ID yet. The script downloads with `curl`, so macOS does not quarantine it; if you download the archive in a browser, run `xattr -d com.apple.quarantine mud` once.
- **Windows:** x86-64 only, with no Visual C++ Redistributable needed. It is not code-signed yet, so SmartScreen may warn on a browser download.

How releases are built and tested: [`notes/release.md`](notes/release.md).

## Build `mud` from source

You need a C++23 compiler (Apple Clang 16+, GCC 13+, Clang 19+ on Linux, or MSVC 19.38+), CMake 3.28 or newer, and Ninja.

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

Put `~/.local/bin` (or `build\mud.exe`'s folder) on your `PATH`, then verify your installation and machine setup:

```mud
$ mud --version
mud 0.0.1 (d56011c2f59f aarch64-apple-darwin)
$ mud doctor
ok    compiler  AppleClang 21.0.0, /Library/Developer/CommandLineTools/usr/bin/clang++; C++20 needs 12 or newer
ok    xcode     /Library/Developer/CommandLineTools, macOS SDK 27.3
ok    cmake     4.5.1, from MUD_CMAKE, .../cmake
ok    ninja     1.13.2, from MUD_NINJA, .../ninja
ok    git       2.54.0 (Apple Git-157), /usr/bin/git
ok    home      ~/.mud, writable, 0 bytes (build/ 0 bytes); deleting its build/, src/ or store/ frees space, and builds make again what they need
ok    index     built into mud, 294 libraries, as old as this mud binary: today
ok    network   github.com answers
```

On first use, `mud` downloads its pinned CMake (4.5.1) and Ninja (1.13.2) into `~/.mud/tools/` (`%LOCALAPPDATA%\mud\tools\` on Windows) and checks their SHA-256 hashes. To use copies already installed on your machine, set `MUD_CMAKE` and `MUD_NINJA`:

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

`mud new` creates four files:

- `mud.toml` with `name = "hello"`, `version = "0.1.0"`, and `cpp = 20`.
- `src/main.cpp` printing `Hello from hello!`.
- `.gitignore` ignoring `.mud/` and `compile_commands.json`.
- `AGENTS.md` describing how to build, run, test, and configure the project with `mud`. Pass `--no-agents` or set `MUD_NO_AGENTS=1` to omit it.

Add `fmt` from the index:

```mud
$ mud add fmt
    Updating index from https://github.com/flicksell/mudskipper-index (main, registry)
      Adding fmt 12.2.1 to dependencies
```

`mud add` updates the local copy of the index (or falls back to the copy compiled into `mud` if you are offline or set `MUD_INDEX=builtin`), appends `fmt = "12.2.1"` to `[dependencies]` in `mud.toml`, and pins its exact commit and index entry in `mud.lock`. Nothing is fetched or built until the next build.

Edit `src/main.cpp` to use `fmt`:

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
    Building fmt 12.2.1
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/2] Building CXX object src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished dev in 4.38s
     Running .mud/build/dev/bin/hello
hello from fmt 120201
```

`mud` fetched `fmt` into `~/.mud/src/`, switched off its tests and docs automatically (`-v` shows which), built it statically into `~/.mud/store/`, generated `.mud/gen/CMakeLists.txt`, compiled `src/main.cpp`, and ran `.mud/build/dev/bin/hello`.

A second run skips dependency resolution and configure. Pass `--release` for an optimised build in `.mud/build/release/`:

```mud
$ mud build --release
   Resolving fmt 12.2.1
    Building fmt 12.2.1
 Configuring hello v0.1.0 (release)
    Building hello v0.1.0 (release)
[1/2] Building CXX object src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished release in 3.26s
```

Run `mud clean` to delete generated files and build output inside `.mud/` and root `compile_commands.json`. `mud.lock` and the built dependencies in `~/.mud/store/` stay, but for those that are a folder on your machine (`path`), which the next build builds again:

```mud
$ mud clean
    Removing .mud/ and compile_commands.json
```

## Create a library with tests

Pass `--lib` to scaffold a library and a test:

```mud
$ mud new calc --lib
    Creating library `calc`
$ cd calc
```

This creates `include/calc/calc.hpp`, `src/calc.cpp` defining `int calc::add(int, int)`, `tests/add.cpp`, `mud.toml`, `.gitignore`, and `AGENTS.md`.

Run all tests, or name specific tests:

```mud
$ mud test
 Configuring calc v0.1.0 (dev)
    Building calc v0.1.0 (dev)
[1/4] Building CXX object src/calc.cpp.o
[2/4] Building CXX object tests/add.cpp.o
[3/4] Linking CXX static library lib/libcalc.a
[4/4] Linking CXX executable bin/test_add
    Finished dev in 0.34s
     Testing 1 test
Test project .../calc/.mud/build/dev
    Start 1: add
1/1 Test #1: add ..............................   Passed    0.38 sec

100% tests passed out of 1

Total Test time (real) =   0.39 sec
```

Each test runs with the project root as its working directory and passes when it exits with `0`.

## Initialize an existing folder

Run `mud init` inside an existing directory to create `mud.toml`, `.gitignore`, `AGENTS.md`, and starter source files without overwriting any existing file. If the folder name is not a valid package name (lower-case ASCII letters, digits, `_`, `-`), pass `--name`:

```mud
$ mud init --name my-app
    Creating application `my-app`
```

If the folder already has a `CMakeLists.txt`, you do not need `mud init` first: run `mud build` to build it as CMake does on this machine. See [Existing CMake projects](adopting.md).

## Project layout conventions

You can run `mud` from the project root or any subdirectory; `mud` walks upward to find `mud.toml`.

Without explicit `[lib]`, `[[bin]]`, or `[[test]]` tables in `mud.toml`, `mud` turns files on disk into targets automatically:

| On disk | Target created |
|---|---|
| `src/main.<ext>` | Executable named after `package.name` |
| `src/bin/<name>.<ext>` | Executable named `<name>` |
| Every other source file under `src/` | Static library named after `package.name` |
| `include/` containing at least one file | Public include directory of the library |
| `tests/<name>.<ext>` | CTest test executable named `<name>` |

Rules to keep in mind:

- **Source extensions:** `.cpp`, `.cc`, `.cxx`, `.c++` (C++) and `.c` (C), matched in lower case. Hidden files and directories (starting with `.`) are skipped.
- **Linked folders:** a symbolic link to a folder in `src/`, `include/` or `tests/`, or one that is such a folder, is followed like a folder.
- **Direct children only for binaries and tests:** `src/bin/sub/tool.cpp` is not a binary, `tests/sub/check.cpp` is not a test, and `src/sub/main.cpp` is a library source.
- **Names:** two executables, or two tests, need names that differ in more than upper and lower case (`tests/Parse.cc` beside `tests/parse.cpp` is an error), because macOS and Windows would put both programs in one file.
- **Header-only libraries:** if `include/` has files and there are no library sources, the library is header-only (`INTERFACE`). An empty `include/` directory counts as absent.
- **Automatic regeneration:** adding or removing a source file is picked up on the next `mud build`, `mud run`, or `mud test`.
- **Linking:** the library links `[dependencies]` publicly (`INTERFACE` when header-only). Executables link the library and `[dependencies]`. Tests link the library, `[dependencies]`, and `[dev-dependencies]`. When the library is static, the package's own executables and tests link it whole (`WHOLE_ARCHIVE`) so self-registering objects are not dropped.
- **Include directories:** `include/` is public on the library; `src/` is private on the library, executables, and tests; `tests/` is private on tests.

### Custom layouts

To use your own folder structure, add explicit `[lib]`, `[[bin]]`, or `[[test]]` tables in `mud.toml`. Each table disables automatic discovery only for its own kind. Files claimed by `[[bin]]` or `[[test]]` are always excluded from `[lib]`, even if a glob such as `src/**/*.cpp` matches them. Every entry of `sources` must match at least one source file ([source patterns](manifest.md#source-patterns)).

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

On macOS and Linux, dependencies build with `RelWithDebInfo` in `dev` mode so debug runs stay fast while keeping debug symbols. On Windows with MSVC, Debug (`/MDd`) and Release (`/MD`) runtimes cannot be mixed, so dependencies match the project's build type.

## The `build.cmake` escape hatch

When you need custom CMake logic (code generation, platform flags, sanitizers, or linking an optional target from a dependency), create `build.cmake` next to `mud.toml` (or set `[cmake] script`). `mud` includes it at the end of the generated `CMakeLists.txt`, after all targets and `[build]` settings are defined.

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
| `MUD_AS_DEPENDENCY` | `TRUE` when built as another project's dependency; executables and tests do not exist then |

Example `build.cmake` generating a version header and enabling UndefinedBehaviorSanitizer in `dev` builds:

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

If your library is header-only, `MUD_LIB` is an `INTERFACE` target and is included in `MUD_TARGETS`; use `MUD_BINS` and `MUD_TESTS` for `PRIVATE` compile options.

## Editor setup and shell completions

Every build writes `.mud/build/<profile>/compile_commands.json` and (when `mud.toml` exists) copies it to `compile_commands.json` at the project root:

- **clangd (VS Code, Neovim, Helix, Zed, Emacs):** reads `compile_commands.json` from the project root automatically. Run `mud build` after cloning or adding source files.
- **CLion:** open `compile_commands.json` as a Compilation Database project.

Enable shell completions for `bash`, `zsh`, `fish`, or `powershell`:

```sh
# bash or zsh (add to ~/.bashrc or ~/.zshrc)
source <(mud completions zsh)
```

```fish
# fish
mud completions fish | source
```

```powershell
# PowerShell (add to $PROFILE)
mud completions powershell | Out-String | Invoke-Expression
```

For offline reference at any time, run `mud help <topic>` (`manifest`, `dependencies`, `existing-cmake`, `recipes`, `errors`, `platforms`) or `mud help --all`.

## Next steps

- Read and run small complete projects: [Examples](examples.md).
- Build an existing CMake project and move its libraries over: [Existing CMake projects](adopting.md).
- Learn how dependencies, `[overrides]`, per-system tables, and `mud.lock` work: [Dependencies](dependencies.md).
- Browse the [`mud.toml` reference](manifest.md) or [Command reference](commands.md).
