# mudskipper

mudskipper is a command-line tool (`mud`) for building, running, and testing C and C++ projects from a `mud.toml` manifest. It generates a CMake project inside `.mud/`, fetches and builds CMake dependencies into a shared store under `~/.mud/`, and drives CMake and Ninja underneath, so you do not have to write or maintain a `CMakeLists.txt` for everyday work. When you do need raw CMake, drop a `build.cmake` file next to `mud.toml`.

## Current status

- **Dependencies work for CMake libraries.** `mud add`, `mud remove`, `mud update`, `[dependencies]`, `[dev-dependencies]`, `mud.lock`, and automatic transitive dependency discovery are implemented.
- **Verification:** verified on macOS and on Linux only through the automated tests. Windows is not supported.
- **Built-in index:** 56 library entries are compiled into `mud`, and many of them have never been built end to end.
- **Limits:** no `path` dependencies; no git submodules (use an archive `url` for a release that includes its submodules); libraries without a CMake build, CMake install rules, or an exported CMake package are not supported yet.

## Quick start (macOS)

To build `mud` itself from source, install the Xcode Command Line Tools along with CMake (3.28 or newer) and Ninja:

```sh
xcode-select --install
brew install cmake ninja
```

From the root of this repository, build `mud` and copy it onto your `PATH`:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
mkdir -p ~/.local/bin
cp build/mud ~/.local/bin/mud
export PATH="$HOME/.local/bin:$PATH"
```

Add `export PATH="$HOME/.local/bin:$PATH"` to `~/.zshrc` if `~/.local/bin` is not already on your `PATH`.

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

`mud add` edits `mud.toml` and writes pinned commits into `mud.lock`; it fetches and builds nothing until the next `mud build`, `mud run`, or `mud test`.

Some libraries ignore CMake's `BUILD_TESTING=OFF` and need their own option in `mud.toml` to skip building their test suites or examples, and `spdlog` needs `SPDLOG_FMT_EXTERNAL = true` when used in the same translation unit as an external `fmt`:

```toml
[package]
name = "four"
version = "0.1.0"
cpp = 20

[dependencies]
fmt = { version = "12.2.1", options = { FMT_TEST = false } }
nlohmann-json = { version = "3.12.0", options = { JSON_BuildTests = false } }
spdlog = { version = "1.17.0", options = { SPDLOG_FMT_EXTERNAL = true, SPDLOG_BUILD_EXAMPLE = false } }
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
ld: warning: ignoring duplicate libraries: '.../store/zlib-829aee791356311a/lib/libz.a'
    Finished dev in 22.82s
     Running .mud/build/dev/bin/four
info: {"fmt":120201,"png":10659}
[2026-12-19 00:04:59.678] [info] ready with libpng 1.6.59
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
[2026-12-19 00:04:59.708] [info] ready with libpng 1.6.59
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

- Scaffolding applications and libraries with `mud new` and `mud init`
- Building, running, testing, and cleaning projects with `mud build`, `mud run`, `mud test`, and `mud clean`
- Managing CMake dependencies with `mud add`, `mud remove`, and `mud update`, from the built-in index, git repositories (tag, branch, commit, or default branch), or archive URLs (`.tar.*`, `.zip`)
- Transitive CMake dependency discovery (`find_package` and `FetchContent`) into a shared store under `~/.mud/`, with `mud.lock` pinning and per-dependency settings
- Separate `[dependencies]` and test-only `[dev-dependencies]`
- Automatic target discovery for C++ and C sources, plus explicit `[lib]`, `[[bin]]`, and `[[test]]` tables for custom folder layouts
- `dev` (`Debug`) and `--release` (`Release`) profiles with separate build directories
- Managed CMake and Ninja downloads, or custom executables via `MUD_CMAKE`, `MUD_NINJA`, `CC`, and `CXX`
- Automatic `compile_commands.json` at the project root for clangd and IDEs
- `build.cmake` escape hatch for custom CMake logic

## Roadmap

- **Windows and wrapped mode (next):** MSVC and `clang-cl` support; driving existing `CMakeLists.txt` projects without rewriting them
- **Registry and recipes:** remote recipe registry, version resolution, library features, `path` dependencies, and non-CMake builds
- **Tooling and scale:** native IDE project generation (`mud ide`), remote binary cache, cross-compilation, and formatting/linting commands

## Further reading

- [User guide](docs/guide.md) — project layout, dependencies, full `mud.toml` reference, commands, `build.cmake`, editor setup, and troubleshooting
- [Design plan](PLAN.md) — architecture and milestones
- [Internal contracts](docs/contracts/README.md) — exact specifications for the CLI, manifest, dependencies, store, interception, generated CMake, and toolchain
