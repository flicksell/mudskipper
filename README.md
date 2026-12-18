# mudskipper

mudskipper is a command-line tool (`mud`) for building, running, and testing C and C++ projects from a `mud.toml` manifest. It generates a CMake project inside `.mud/` and drives CMake and Ninja underneath, so you do not have to write or maintain a `CMakeLists.txt` for everyday work. When you do need raw CMake, drop a `build.cmake` file next to `mud.toml`.

## Current status

- **Dependencies do not work yet.** Adding external libraries (`[dependencies]`, `[dev-dependencies]`, `mud add`) is the next milestone. Building a manifest that declares dependencies currently fails with an error.
- **Platforms:** macOS (Apple Silicon) and Linux x86-64 (GCC 13, Clang 19) are tested on every change. Linux arm64 is written for but not yet verified. Windows is not supported yet.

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

On first use, `mud` downloads its own pinned CMake (4.5.1) and Ninja (1.13.2) into `~/.mud/tools/`. If you already have CMake and Ninja installed and want to skip that download, point `MUD_CMAKE` and `MUD_NINJA` at them:

```sh
export MUD_CMAKE="$(which cmake)"
export MUD_NINJA="$(which ninja)"
```

## Example `mud.toml`

Most projects only need a short manifest. Targets are discovered from the directory layout (`src/main.cpp` becomes an executable, other files under `src/` become a static library, `include/` becomes its public headers, and `tests/*.cpp` become CTest tests):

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
- Automatic target discovery for C++ and C sources, plus explicit `[lib]`, `[[bin]]`, and `[[test]]` tables for custom folder layouts
- `dev` (`Debug`) and `--release` (`Release`) profiles with separate build directories
- Managed CMake and Ninja downloads, or custom executables via `MUD_CMAKE`, `MUD_NINJA`, `CC`, and `CXX`
- Automatic `compile_commands.json` at the project root for clangd and IDEs
- `build.cmake` escape hatch for custom CMake logic

## Roadmap

- **Dependencies (next):** git, URL archive, and local path dependencies; shared store in `~/.mud/`; `mud.lock`; CMake dependency interception
- **Windows and wrapped mode:** MSVC and `clang-cl` support; driving existing `CMakeLists.txt` projects without rewriting them
- **Registry and recipes:** `mud add` / `mud remove` / `mud update` against a recipe registry, version resolution, and library features
- **Tooling and scale:** native IDE project generation (`mud ide`), remote binary cache, cross-compilation, and formatting/linting commands

## Further reading

- [User guide](docs/guide.md) — project layout, full `mud.toml` reference, commands, `build.cmake`, editor setup, and troubleshooting
- [Design plan](PLAN.md) — architecture and milestones
- [Internal contracts](docs/contracts/README.md) — exact specifications for the CLI, manifest, generated CMake, and toolchain
