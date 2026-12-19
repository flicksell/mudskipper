# mudskipper

mudskipper is a command-line tool (`mud`) for building, running, and testing C and C++ projects. It can build a project from a `mud.toml` manifest (generating a CMake project inside `.mud/`), or drive an existing `CMakeLists.txt` project unchanged. In both modes it fetches and builds CMake dependencies into a shared store under `~/.mud/` and drives CMake and Ninja underneath. When you need raw CMake in a `mud.toml` project, drop a `build.cmake` file next to `mud.toml`.

## Current status

- **Existing CMake projects:** `mud build`, `mud run`, `mud test`, and `mud clean` work in a folder with a `CMakeLists.txt`, with or without a `mud.toml`.
- **Dependencies:** `mud add`, `mud remove`, `mud update`, `[dependencies]`, `[dev-dependencies]`, `mud.lock`, and automatic transitive dependency discovery work for CMake libraries.
- **Platforms:** Linux on x86-64 (GCC, Clang) and arm64 (GCC), and macOS on Apple Silicon and Intel (Apple Clang), are tested on every change (see [`.github/workflows/ci.yml`](.github/workflows/ci.yml)). Windows is in progress.
- **Index:** the libraries `mud add <name>` knows are the files of [`registry/`](registry), which `mud` fetches from this repository; a copy is compiled into `mud` for use without the network. A library is added by pull request: [CONTRIBUTING.md](CONTRIBUTING.md).
- **Limits:** no `path` dependencies; no git submodules (use an archive `url` for a release that includes its submodules). A CMake library without an exported CMake package is handled when it installs `pkg-config` (`.pc`) files, headers alone, or headers plus one static library (`mud` writes the package itself). Libraries with no CMake build at all are not supported yet.

## Quick start

To build `mud` itself from source, install a C++23 compiler (Apple Clang 16+, GCC 13+, or Clang 19+ on Linux), CMake (3.28 or newer), and Ninja:

```sh
# macOS
xcode-select --install
brew install cmake ninja

# Debian / Ubuntu
sudo apt install build-essential cmake ninja-build
```

From the root of this repository, build `mud` and copy it onto your `PATH`:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
mkdir -p ~/.local/bin
cp build/mud ~/.local/bin/mud
export PATH="$HOME/.local/bin:$PATH"
```

Add `export PATH="$HOME/.local/bin:$PATH"` to your shell profile (such as `~/.zshrc` or `~/.bashrc`) if `~/.local/bin` is not already on your `PATH`.

On first use, `mud` downloads its own pinned CMake (4.5.1) and Ninja (1.13.2) into `~/.mud/tools/`. If you already have CMake and Ninja installed and want to skip that download, point `MUD_CMAKE` and `MUD_NINJA` at them:

```sh
export MUD_CMAKE="$(which cmake)"
export MUD_NINJA="$(which ninja)"
```

Create a project and run it:

```sh
mud new hello
cd hello
mud run
```

```text
    Creating application `hello`
```

```text
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_hello.dir/.../hello/src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished dev in 0.70s
     Running .mud/build/dev/bin/hello
Hello from hello!
```

## Existing CMake projects

Run `mud build`, `mud run`, `mud test`, or `mud clean` directly in any folder with a top-level `CMakeLists.txt`, with no `mud.toml`. `mud` leaves `CMakeLists.txt` untouched and writes only `.mud/` and `compile_commands.json` into the folder:

```sh
git clone --depth=1 --branch 0.31.1 https://github.com/commonmark/cmark.git
cd cmark
mud build
printf '# Hello\n' | mud run
mud test
```

```text
 Configuring cmark (dev)
    Building cmark (dev)
[1/26] Building C object src/CMakeFiles/cmark.dir/cmark_ctype.c.o
...
[26/26] Linking C executable src/cmark
    Finished dev in 1.99s
```

```text
    Building cmark (dev)
ninja: no work to do.
    Finished dev in 0.02s
     Running .mud/build/dev/src/cmark
<h1>Hello</h1>
```

```text
     Testing 5 tests
Test project .../cmark/.mud/build/dev
    Start 1: api_test
1/5 Test #1: api_test .........................   Passed    0.01 sec
...
100% tests passed, 0 tests failed out of 5
```

A `FetchContent_Declare` in the project's own CMake counts as a dependency declaration: `mud` builds the named source at the declared tag or archive through the store, pins it in `.mud/mud.lock` (or `mud.lock` beside a `mud.toml`), and answers `FetchContent_MakeAvailable` with it. A library listed in `mud.toml` takes the place of the declaration.

When a CMake project calls `find_package` for third-party libraries (or needs cache options), add a small `mud.toml` with `[cmake] root`, `options`, and `[dependencies]`. `mud` fetches and builds the declared dependencies into `~/.mud/store/` and answers the project's own `find_package` calls from the store without editing `CMakeLists.txt`. For example, in a checkout of `libpng` (`v1.6.59`), which calls `find_package(ZLIB REQUIRED)`:

```toml
[package]
name = "libpng"
version = "1.6.59"

[cmake]
root = "CMakeLists.txt"
options = { PNG_FRAMEWORK = false }

[dependencies]
zlib = "*"
```

```sh
mud build
mud test pngtest
```

```text
    Fetching zlib 1.4
   Resolving zlib 1.4
    Building zlib 1.4
 Configuring libpng v1.6.59 (dev)
    Building libpng v1.6.59 (dev)
[1/68] Generating pngprefix.h
...
[68/68] Linking C executable pngvalid
    Finished dev in 11.68s
```

```text
     Testing 1 test
Test project .../libpng/.mud/build/dev
    Start 1: pngtest
1/1 Test #1: pngtest ..........................   Passed    0.55 sec

100% tests passed, 0 tests failed out of 1
```

In wrapped mode, automatic layout discovery is off by default (set `[cmake] conventions = true` to enable it), and `mud` refuses projects that lack a `project()` call, replace `CMAKE_TOOLCHAIN_FILE`, set `CMAKE_C_COMPILER` or `CMAKE_CXX_COMPILER` before `project()`, or require a newer CMake than `mud`'s. See [Existing CMake projects](docs/guide.md#existing-cmake-projects) in the user guide for the full details and limits.

## Adding dependencies

Add libraries from the built-in index by name, or from any git repository or archive URL with `--git` or `--url`:

```sh
mud new four
cd four
mud add fmt
mud add nlohmann-json
mud add spdlog
mud add libpng
```

```text
    Creating application `four`
      Adding fmt 12.2.1 to dependencies
      Adding nlohmann-json 3.12.0 to dependencies
      Adding spdlog 1.17.0 to dependencies
      Adding libpng 1.6.59 to dependencies
```

`mud add` edits `mud.toml` and writes pinned commits into `mud.lock`; it fetches and builds nothing until the next `mud build`, `mud run`, or `mud test`. The built-in index already carries the options these libraries need (such as skipping their test suites and building `spdlog` against the external `fmt`):

```toml
[package]
name = "four"
version = "0.1.0"
cpp = 20

[dependencies]
fmt = "12.2.1"
nlohmann-json = "3.12.0"
spdlog = "1.17.0"
libpng = "1.6.59"
```

With `src/main.cpp` using `<fmt/core.h>`, `<nlohmann/json.hpp>`, `<png.h>`, and `<spdlog/spdlog.h>`, the first `mud run` fetches and builds every dependency (including `zlib`, discovered automatically when `libpng` configures) into `~/.mud/store/` and adds `zlib` to `mud.lock`:

```sh
mud run
```

```text
    Fetching fmt 12.2.1
   Resolving fmt 12.2.1
    Building fmt 12.2.1
    Fetching libpng 1.6.59
   Resolving libpng 1.6.59
    Fetching zlib 1.4
   Resolving zlib 1.4
    Building zlib 1.4
    Building libpng 1.6.59
    Fetching nlohmann-json 3.12.0
   Resolving nlohmann-json 3.12.0
    Building nlohmann-json 3.12.0
    Fetching spdlog 1.17.0
   Resolving spdlog 1.17.0
    Building spdlog 1.17.0
 Configuring four v0.1.0 (dev)
    Building four v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_four.dir/.../four/src/main.cpp.o
[2/2] Linking CXX executable bin/four
    Finished dev in 51.41s
     Running .mud/build/dev/bin/four
info: {"fmt":120201,"png":10659}
[2026-12-19 02:49:46.302] [info] ready with libpng 1.6.59
```

The second run skips dependency resolution and CMake configure completely:

```sh
mud run
```

```text
    Building four v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.02s
     Running .mud/build/dev/bin/four
info: {"fmt":120201,"png":10659}
[2026-12-19 02:49:46.351] [info] ready with libpng 1.6.59
```

Other projects on the same machine reuse the store entries under `~/.mud/store/` without rebuilding them.

## Example `mud.toml`

Targets are discovered from the directory layout (`src/main.cpp` becomes an executable, other files under `src/` become a static library, `include/` becomes its public headers, and `tests/*.cpp` become CTest tests):

```toml
[package]
name = "dice"
version = "0.1.0"
cpp = 20

[build]
warnings = "all"
warnings-as-errors = true
```

With `src/roll.hpp`, `src/roll.cpp`, `src/main.cpp`, and `tests/roll.cpp`:

```sh
mud run
mud test
```

```text
 Configuring dice v0.1.0 (dev)
    Building dice v0.1.0 (dev)
[1/6] Building CXX object CMakeFiles/dice.dir/.../dice/src/roll.cpp.o
[2/6] Building CXX object CMakeFiles/test_roll.dir/.../dice/tests/roll.cpp.o
[3/6] Linking CXX static library lib/libdice.a
[4/6] Linking CXX executable bin/test_roll
[5/6] Building CXX object CMakeFiles/bin_dice.dir/.../dice/src/main.cpp.o
[6/6] Linking CXX executable bin/dice
    Finished dev in 0.59s
     Running .mud/build/dev/bin/dice
rolled 6
```

```text
    Building dice v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.01s
     Testing 1 test
Test project .../dice/.mud/build/dev
    Start 1: roll
1/1 Test #1: roll .............................   Passed    0.01 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.01 sec
```

## What works today

- Driving existing `CMakeLists.txt` projects unchanged with `mud build`, `mud run`, `mud test`, and `mud clean`, with or without a `mud.toml`
- Scaffolding applications and libraries with `mud new` and `mud init`
- Building, running, testing, and cleaning `mud.toml` projects with `mud build`, `mud run`, `mud test`, and `mud clean`
- Managing CMake dependencies with `mud add`, `mud remove`, and `mud update`, from the built-in index, git repositories (tag, branch, commit, or default branch), or archive URLs (`.tar.*`, `.zip`)
- Transitive CMake dependency discovery (`find_package` and `FetchContent`) into a shared store under `~/.mud/`, with `mud.lock` pinning, per-dependency settings, and generated CMake packages for libraries that install `.pc` files, headers alone, or headers plus one static library
- Separate `[dependencies]` and test-only `[dev-dependencies]`
- Automatic target discovery for C++ and C sources, plus explicit `[lib]`, `[[bin]]`, and `[[test]]` tables for custom folder layouts
- `dev` (`Debug`) and `--release` (`Release`) profiles with separate build directories
- Managed CMake and Ninja downloads, or custom executables via `MUD_CMAKE`, `MUD_NINJA`, `CC`, and `CXX`
- Automatic `compile_commands.json` at the project root for clangd and IDEs
- `build.cmake` escape hatch for custom CMake logic

## Roadmap

- **Windows (in progress):** MSVC and `clang-cl` support
- **Registry and recipes:** remote recipe registry, version resolution, library features, `path` dependencies, and non-CMake builds
- **Tooling and scale:** native IDE project generation (`mud ide`), remote binary cache, cross-compilation, and formatting/linting commands

## Further reading

- [User guide](docs/guide.md) — existing CMake projects, project layout, dependencies, full `mud.toml` reference, commands, `build.cmake`, editor setup, and troubleshooting
- [Design plan](PLAN.md) — architecture and milestones
- [Internal contracts](docs/contracts/README.md) — exact specifications for the CLI, manifest, dependencies, store, interception, generated CMake, and toolchain
