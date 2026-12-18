# User guide

This guide documents what `mud` does today.

- **Dependencies do not work yet.** Declaring `[dependencies]` or `[dev-dependencies]` in `mud.toml` currently fails at build time; dependency management is the next milestone.
- **Platforms:** verified on macOS (Apple Silicon). Linux (x86-64 and arm64) is written for but not yet verified. Windows is not supported yet.

## Contents

- [Project layout and how files become targets](#project-layout-and-how-files-become-targets)
- [`mud.toml` reference](#mudtoml-reference)
- [Using your own folder layout](#using-your-own-folder-layout)
- [Commands and flags](#commands-and-flags)
- [Build profiles](#build-profiles)
- [What `mud` puts where and environment variables](#what-mud-puts-where-and-environment-variables)
- [The `build.cmake` escape hatch](#the-buildcmake-escape-hatch)
- [Editor setup with `compile_commands.json`](#editor-setup-with-compile_commandsjson)
- [Troubleshooting](#troubleshooting)

---

## Project layout and how files become targets

A `mud` project is any folder containing a `mud.toml` file. You can run `mud` from the project root or any subdirectory inside it; `mud` walks upward until it finds `mud.toml`.

When you do not declare `[lib]`, `[[bin]]`, or `[[test]]` tables, `mud` discovers targets directly from the files on disk:

| Path on disk | Target created |
|---|---|
| `src/main.<ext>` | Executable named after `package.name` |
| `src/bin/<name>.<ext>` | Executable named `<name>` |
| Every other source file under `src/` (including subdirectories) | Static library named after `package.name` |
| `include/` containing at least one file | Public include directory for the library |
| `tests/<name>.<ext>` | Test executable named `<name>` |

### Discovery rules

- **Recognised extensions:** `.cpp`, `.cc`, `.cxx`, `.c++` (C++) and `.c` (C). Extensions are matched in lower case.
- **Hidden paths:** any file or directory starting with `.` is skipped.
- **Direct children only for binaries and tests:** `src/bin/sub/tool.cpp` is not discovered as an executable, and `tests/sub/check.cpp` is not discovered as a test. `src/sub/main.cpp` is a library source, not an executable.
- **When a library exists:** a library target is created if `[lib]` is present in `mud.toml`, or there is at least one library source file, or `include/` contains at least one file. An empty `include/` directory counts as absent (git does not track empty directories). If there are no library sources, the library is header-only (`INTERFACE`).
- **Automatic regeneration:** `mud` tracks the list of discovered source files and public include directories. Adding or removing a `.cpp` file is picked up automatically on the next `mud build`, `mud run`, or `mud test`.
- **Target names from filenames:** discovered executable and test names come from the filename stem (without extension) and may contain ASCII letters, digits, `_`, `.`, `+`, and `-`. Names written explicitly in `mud.toml` follow the stricter package-name pattern below.
- **C and mixed C/C++ projects:** CMake enables `CXX` when any target has C++ sources (or when there are no sources, as in a header-only library) and `C` when any target has `.c` sources. A C-only project enables `C` only.

### Linking and include directories

- Every executable links the package library (if one exists).
- Every test links the package library (if one exists).
- When the library is static, the package's own executables and tests link it whole (`$<LINK_LIBRARY:WHOLE_ARCHIVE,...>`), so self-registering objects in the library are not dropped by the linker.
- Default include directories:
  - **Library:** `include/` is `PUBLIC` (or `INTERFACE` for header-only); `src/` is `PRIVATE` (omitted for header-only).
  - **Executables:** `src/` is `PRIVATE`.
  - **Tests:** `src/` and `tests/` are `PRIVATE`.

---

## `mud.toml` reference

Unknown tables and unknown keys are rejected with exit code 2. When a key name is within two edits of a valid one, `mud` suggests the spelling.

### General rules

- **Names** (`package.name`, `[[bin]].name`, `[[test]].name`): 1 to 64 characters, starting with a lower-case ASCII letter and continuing with lower-case letters, digits, `_`, or `-` (`^[a-z][a-z0-9_-]{0,63}$`).
- **Paths:** always relative to the directory containing `mud.toml`, using `/` separators (backslashes are rejected on every platform), and must stay inside the project (no absolute paths, no `..` that escapes the project root).
- **No `$<`:** the sequence `$<` is rejected in paths and compile definitions because CMake interprets it as a generator expression.

### `[package]` (required)

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `name` | string | yes | — | Package name. Also the library target name and default executable name. |
| `version` | string | yes | — | `MAJOR.MINOR.PATCH`, with optional `-prerelease` (e.g. `0.1.0`, `0.3.0-rc.1`). Leading zeros on numbers are rejected. |
| `cpp` | integer | no | `20` | C++ standard: `11`, `14`, `17`, `20`, `23`, or `26`. Sets `CMAKE_CXX_STANDARD_REQUIRED ON` and `CMAKE_CXX_EXTENSIONS OFF`. |
| `c` | integer | no | compiler default | C standard: `99`, `11`, `17`, or `23`. When set, sets `CMAKE_C_STANDARD_REQUIRED ON` and `CMAKE_C_EXTENSIONS OFF`. |
| `description` | string | no | — | Package metadata (type-checked, not used by the build). |
| `license` | string | no | — | Package metadata (type-checked, not used by the build). |
| `authors` | array of strings | no | — | Package metadata (type-checked, not used by the build). |
| `repository` | string | no | — | Package metadata (type-checked, not used by the build). |

Example:

```toml
[package]
name = "meta-demo"
version = "0.1.0-alpha.1"
cpp = 23
c = 17
description = "Example package metadata"
license = "MIT"
authors = ["Ada Lovelace"]
repository = "https://example.com/meta-demo"
```

### `[build]` (optional)

Applied as `PRIVATE` to every target in the package that compiles source files (skipped for a header-only library).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `defines` | array of strings | `[]` | Private compile definitions (`"NAME"` or `"NAME=VALUE"` where `NAME` is a C identifier). |
| `warnings` | string | `"default"` | Warning level: `"none"`, `"default"`, or `"all"`. |
| `warnings-as-errors` | boolean | `false` | Turn compiler warnings into errors. |

Warning flag mapping:

| Setting | GCC, Clang, Apple Clang | MSVC, clang-cl |
|---|---|---|
| `warnings = "none"` | `-w` | `/w` |
| `warnings = "default"` | `-Wall -Wextra` | `/W3` |
| `warnings = "all"` | `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` | `/W4` |
| `warnings-as-errors = true` | `-Werror` | `/WX` |

Example:

```toml
[build]
defines = ["CALC_INTERNAL=1"]
warnings = "all"
warnings-as-errors = true
```

### `[lib]` (optional)

Overrides the library conventions.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `type` | string | `"static"` if sources exist, `"header-only"` if none | `"static"`, `"shared"`, or `"header-only"`. Setting `"header-only"` with sources, or `"static"`/`"shared"` with no sources, is an error. |
| `sources` | array of strings | `["src/**"]` minus `src/main.*`, `src/bin/*`, and files claimed by binaries/tests | Glob patterns for the library's source files. Files claimed by `[[bin]]` or `[[test]]` are still excluded. |
| `include` | array of strings | `["include"]` if `include/` has files, else `[]` | Public (`INTERFACE` if header-only) include directories. |
| `defines` | array of strings | `[]` | Public (`INTERFACE` if header-only) compile definitions, visible to the library and anything that links it. |

Example:

```toml
[lib]
type = "static"
sources = ["core/**/*.cpp"]
include = ["headers"]
defines = ["CALC_API_VERSION=2"]
```

A shared library only needs `type`:

```toml
[lib]
type = "shared"
```

### `[[bin]]` (optional, repeatable)

Declares an executable. Writing one or more `[[bin]]` tables switches off automatic executable discovery (`src/main.*` and `src/bin/*`). Writing `bin = []` is an error.

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `name` | string | yes | — | Executable name (also its output filename under `.mud/build/<profile>/bin/`). |
| `main` | string | yes | — | Path to the source file defining `main()`. Must exist and have a recognised source extension. |
| `sources` | array of strings | no | `[]` | Extra source globs compiled into this executable only. |

Example:

```toml
[[bin]]
name = "calc-cli"
main = "apps/cli.cpp"
sources = ["apps/format.cpp"]
```

### `[[test]]` (optional, repeatable)

Declares a test executable registered with CTest. Writing one or more `[[test]]` tables switches off automatic test discovery (`tests/*`). Writing `test = []` is an error.

| Key | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `name` | string | yes | — | Test name, used by `mud test <name>`. |
| `main` | string | yes | — | Path to the test source file. |
| `sources` | array of strings | no | `[]` | Extra source globs compiled into this test only. |

Example:

```toml
[[test]]
name = "arith"
main = "checks/arith.cpp"
```

### `[cmake]` (optional)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `options` | inline table / table | `{}` | CMake cache variables passed as `-D<KEY>=<VALUE>` when configuring. Values may be strings, booleans (`true` -> `ON`, `false` -> `OFF`), or integers. |
| `script` | string | `"build.cmake"` if that file exists | Path to a CMake file included at the end of the generated `CMakeLists.txt`. Naming a file that does not exist is an error. |

Example:

```toml
[cmake]
options = { ESCAPE_THREADS = true }
script = "cmake/extra.cmake"
```

### Parsed but not yet supported

- `[dependencies]` and `[dev-dependencies]` are parsed and validated, but building a project that contains entries in either table fails with exit code 2 until milestone 1.
- `[cmake].root`, `[profile.*]`, and `[overrides]` are reserved for later milestones and rejected with `"is not supported yet"`.

---

## Using your own folder layout

Explicit tables only disable discovery for their own kind:

- Adding `[[bin]]` disables automatic executable discovery, while keeping default library and test discovery.
- Adding `[[test]]` disables automatic test discovery only.
- Setting `[lib].sources` replaces the library's default source glob; setting `[lib].include` replaces `include/`.
- Glob patterns in `sources` support `*` (any characters within one path segment), `?` (any single character within one segment), and `**` (zero or more path segments). Only recognised source extensions match.
- Any source file claimed by `[[bin]]` or `[[test]]` is automatically excluded from the library, even if a `[lib].sources` glob would otherwise match it.
- Note that `mud` still adds `src/` as a private include directory on compiled targets (and `tests/` on tests). In a custom layout without `src/`, put shared headers in `[lib].include` or add extra private include directories in `build.cmake`.

### Example: custom layout

Suppose your files are organized under `headers/`, `core/`, `apps/`, and `checks/`:

```text
custom/
  mud.toml
  headers/calc/ops.hpp
  core/ops.cpp
  apps/cli.cpp
  apps/format.hpp
  apps/format.cpp
  checks/arith.cpp
```

`mud.toml`:

```toml
[package]
name = "calc"
version = "0.2.0"
cpp = 20

[build]
defines = ["CALC_INTERNAL=1"]
warnings = "all"
warnings-as-errors = true

[lib]
type = "static"
sources = ["core/**/*.cpp"]
include = ["headers"]
defines = ["CALC_API_VERSION=2"]

[[bin]]
name = "calc-cli"
main = "apps/cli.cpp"
sources = ["apps/format.cpp"]

[[test]]
name = "arith"
main = "checks/arith.cpp"
```

Running and testing it:

```sh
mud run
```

```text
 Configuring calc v0.2.0 (dev)
    Building calc v0.2.0 (dev)
[1/7] Building CXX object CMakeFiles/calc.dir/.../custom/core/ops.cpp.o
[2/7] Building CXX object CMakeFiles/test_arith.dir/.../custom/checks/arith.cpp.o
[3/7] Linking CXX static library lib/libcalc.a
[4/7] Linking CXX executable bin/test_arith
[5/7] Building CXX object CMakeFiles/bin_calc-cli.dir/.../custom/apps/format.cpp.o
[6/7] Building CXX object CMakeFiles/bin_calc-cli.dir/.../custom/apps/cli.cpp.o
[7/7] Linking CXX executable bin/calc-cli
    Finished dev in 0.59s
     Running .mud/build/dev/bin/calc-cli
result=42 (api v2)
```

```sh
mud test
```

```text
    Building calc v0.2.0 (dev)
ninja: no work to do.
    Finished dev in 0.02s
     Testing 1 test
Test project .../custom/.mud/build/dev
    Start 1: arith
1/1 Test #1: arith ............................   Passed    0.42 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.42 sec
```

---

## Commands and flags

### Global flags

These flags work with every command and are accepted either before or after the command name:

| Flag | Meaning |
|---|---|
| `-C <dir>` | Change to `<dir>` before running the command. |
| `-v`, `--verbose` | Print the full CMake, Ninja, CTest, and compiler command lines. |
| `-q`, `--quiet` | Suppress status lines and build output (still prints errors, failing build/test output, and the program's output during `mud run`). |
| `--help` | Show general help, or help for the named command (`mud build --help` or `mud --help build`). |
| `--version` | Print `mud 0.0.1` and exit. |

Build-related flags come after the command name:

| Flag | Commands | Meaning |
|---|---|---|
| `--release` | `build`, `run`, `test` | Use the `release` profile instead of `dev`. |
| `-j <n>`, `--jobs <n>` | `build`, `run`, `test` | Parallel build jobs (`1` or more). Default: Ninja's default. |

Long flags accept both `--flag value` and `--flag=value`. `-j` also accepts `-j4`. Passing `-q` and `-v` together is an error:

```sh
mud -q -v build
```

```text
error: `-q` and `-v` cannot be used together
```

### `mud new <name> [--lib]`

Creates a new folder `<name>` containing `mud.toml` (`version = "0.1.0"`, `cpp = 20`), `.gitignore` (ignoring `.mud/` and `compile_commands.json`), and starter source files. Fails if `<name>` already exists or is not a valid package name.

Application (default): creates `src/main.cpp`.

```sh
mud new hello
```

```text
    Creating application `hello`
```

Library (`--lib`): creates `include/<name>/<name>.hpp`, `src/<name>.cpp`, and `tests/add.cpp` (with `-` replaced by `_` in the C++ namespace).

```sh
mud new math-kit --lib
```

```text
    Creating library `math-kit`
```

### `mud init [--lib] [--name <name>]`

Creates the same starter files in the current directory without overwriting or modifying any file that already exists (`.gitignore` included). By default the package name is taken from the current directory's name; pass `--name <name>` if the folder name is not a valid package name.

```sh
mud init --name my-project
```

```text
    Creating application `my-project`
```

### `mud build [--release] [-j <n>]`

Generates `.mud/gen/CMakeLists.txt` and `.mud/toolchain/<profile>.cmake` when needed, runs CMake configure if inputs changed, updates the root `compile_commands.json`, and builds every target in the package.

```sh
mud build --release
```

```text
 Configuring hello v0.1.0 (release)
    Building hello v0.1.0 (release)
[1/2] Building CXX object CMakeFiles/bin_hello.dir/.../hello/src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished release in 0.58s
```

Running from another directory with `-C` and `-j`:

```sh
mud -C multi build -j 4
```

```text
    Building multi v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.02s
```

With `-v`, CMake configure output and the exact compiler/linker invocations are shown:

```sh
mud -C multi -v build
```

```text
 Configuring multi v0.1.0 (dev)
/opt/homebrew/bin/cmake -S .../multi/.mud/gen -B .../multi/.mud/build/dev -G Ninja -DCMAKE_MAKE_PROGRAM=/opt/homebrew/bin/ninja -DCMAKE_TOOLCHAIN_FILE=.../multi/.mud/toolchain/dev.cmake -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DMUD_PROFILE=dev --no-warn-unused-cli
...
    Building multi v0.1.0 (dev)
/opt/homebrew/bin/cmake --build .../multi/.mud/build/dev --verbose
Change Dir: '.../multi/.mud/build/dev'

Run Build Command(s): /opt/homebrew/bin/ninja -v
[1/4] /Library/Developer/CommandLineTools/usr/bin/clang++  -I.../multi/src -g -std=c++20 -arch arm64 -isysroot /Library/Developer/CommandLineTools/SDKs/MacOSX.sdk -mmacosx-version-min=27.0 -fPIE -Wall -Wextra ...
...
    Finished dev in 0.58s
```

### `mud run [--bin <name>] [--release] [-j <n>] [-- <args>...]`

Builds the project, then runs an executable in the user's current working directory (even when `mud run` is invoked from a subdirectory). Standard input, output, and error are passed straight through, and `mud run` exits with the program's own exit code.

- When the package has one executable, `--bin` is optional.
- When the package has several executables, `--bin <name>` selects which one to run.
- Everything after `--` is forwarded to the executable.

```sh
mud run --bin multi -- --flag value
```

```text
 Configuring multi v0.1.0 (dev)
    Building multi v0.1.0 (dev)
[1/4] Building CXX object CMakeFiles/bin_worker.dir/.../multi/src/bin/worker.cpp.o
[2/4] Building CXX object CMakeFiles/bin_multi.dir/.../multi/src/main.cpp.o
[3/4] Linking CXX executable bin/worker
[4/4] Linking CXX executable bin/multi
    Finished dev in 0.63s
     Running .mud/build/dev/bin/multi
args: --flag value
```

With `-q`, only the program's output is printed:

```sh
mud run --bin worker -q
```

```text
worker ready
```

### `mud test [<name>...] [--release] [-j <n>]`

Builds the project, then runs CTest in the build directory with `--output-on-failure`. Every test runs with the project root as its working directory so it can open test data by relative path. A test passes when it exits with `0`.

Run all tests:

```sh
mud test
```

```text
 Configuring math-kit v0.1.0 (dev)
    Building math-kit v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/test_sub.dir/.../math-kit/tests/sub.cpp.o
[2/2] Linking CXX executable bin/test_sub
    Finished dev in 0.14s
     Testing 2 tests
Test project .../math-kit/.mud/build/dev
    Start 1: add
1/2 Test #1: add ..............................   Passed    0.00 sec
    Start 2: sub
2/2 Test #2: sub ..............................   Passed    0.34 sec

100% tests passed, 0 tests failed out of 2

Total Test time (real) =   0.34 sec
```

Filter to one or more exact test names:

```sh
mud test add
```

```text
    Building math-kit v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.02s
     Testing 1 test
Test project .../math-kit/.mud/build/dev
    Start 1: add
1/1 Test #1: add ..............................   Passed    0.00 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.00 sec
```

When a test fails, its output is shown and `mud test` exits with `1`:

```sh
mud test fail_demo
```

```text
    Building math-kit v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.01s
     Testing 1 test
Test project .../math-kit/.mud/build/dev
    Start 2: fail_demo
1/1 Test #2: fail_demo ........................***Failed    0.32 sec
expected 5, got 4


0% tests passed, 1 tests failed out of 1

Total Test time (real) =   0.32 sec

The following tests FAILED:
	  2 - fail_demo (Failed)
Errors while running CTest
```

If a package has no tests, `mud test` prints `Testing no tests` and exits `0`:

```sh
mud test
```

```text
    Building hello v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.04s
     Testing no tests
```

### `mud clean`

Deletes `.mud/` and the root `compile_commands.json`. Requires a `mud.toml` so it will not delete anything outside a project. Succeeds quietly if there is nothing to delete.

```sh
mud clean
```

```text
    Removing .mud
    Removing compile_commands.json
```

### `mud help [<command>]`, `mud --help`, `mud --version`

```sh
mud --version
```

```text
mud 0.0.1
```

```sh
mud help
```

```text
mud 0.0.1: builds C and C++ projects

Usage: mud [-C <dir>] [-v | -q] <command> [<arguments>]

Commands:
  new <name>        Create a project in a new folder
  init              Create a project in the current folder
  build             Build every target
  run               Build, then run an executable
  test              Build, then run the tests
  clean             Delete what mud generated
  help [<command>]  Show this text, or how to use one command

Options:
  -C <dir>          Act as if started in <dir>
  -v, --verbose     Show the commands mud runs and full compiler command lines
  -q, --quiet       Print nothing but errors and the program's own output
      --help        Show this text
      --version     Print the version
```

### Output streams and exit codes

- **stdout** receives what you asked for: the program's stdout in `mud run`, CTest results in `mud test`, and the output of `help` / `--version`.
- **stderr** receives all `mud` status lines, errors, and all CMake/Ninja/compiler output (both streams). Because of this, redirecting `mud run > out.txt` captures only the program's output.

| Exit code | Meaning |
|---|---|
| `0` | Success |
| `1` | Build/runtime failure: compile or link error, failing test, missing compiler, failed tool download, invalid `MUD_CMAKE`/`MUD_NINJA`/`CC`/`CXX`, I/O error |
| `2` | Usage or project error: bad command/flag, missing `mud.toml`, invalid manifest, nothing to build, ambiguous `--bin`, unknown test name, dependencies declared |
| other | `mud run` only: the executable's own exit code |

---

## Build profiles

`mud` has two build profiles:

| Profile | Flag | `CMAKE_BUILD_TYPE` | Build directory |
|---|---|---|---|
| `dev` | (default) | `Debug` | `.mud/build/dev/` |
| `release` | `--release` | `Release` | `.mud/build/release/` |

Each profile has its own build directory and toolchain file (`.mud/toolchain/dev.cmake` and `.mud/toolchain/release.cmake`). Switching between `mud build` and `mud build --release` leaves the other profile's compiled objects intact.

The generated toolchain file sets:

- `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER` (absolute paths)
- Default `CMAKE_CXX_STANDARD` from `package.cpp`
- `CMAKE_POSITION_INDEPENDENT_CODE ON`
- `CMAKE_OSX_DEPLOYMENT_TARGET` on macOS (set to `<host major>.0`, for example `27.0`)

---

## What `mud` puts where and environment variables

### Inside the project

```text
your-project/
  mud.toml                         manifest (commit this)
  build.cmake                      optional CMake escape hatch (commit this)
  compile_commands.json            copied from the last-built profile (gitignored)
  .mud/                            generated files and build output (gitignored)
    gen/CMakeLists.txt             generated root CMakeLists.txt
    toolchain/<profile>.cmake      generated toolchain file
    build/<profile>/               CMake build directory
      bin/                         compiled executables and test binaries
      lib/                         compiled static or shared libraries
    state.json                     input hash and per-profile configure stamps
```

Nothing outside `.mud/` is written except the root `compile_commands.json`.

### Per-user directory (`~/.mud`)

By default, `mud` stores its downloaded tools in `~/.mud`:

```text
~/.mud/
  tools/
    cmake-4.5.1/
    ninja-1.13.2/
```

On first use (when `MUD_CMAKE` or `MUD_NINJA` is not set), `mud` downloads the pinned GitHub release archives using `curl`, verifies their SHA-256 checksums, and unpacks them into `~/.mud/tools/`.

### Environment variables

| Variable | Effect |
|---|---|
| `MUD_HOME` | Replaces `~/.mud` as the per-user directory. |
| `MUD_CMAKE` | Path or command name of a `cmake` executable to use instead of downloading CMake. `ctest` is expected in the same folder as `cmake`. |
| `MUD_NINJA` | Path or command name of a `ninja` executable to use instead of downloading Ninja. |
| `CXX` | C++ compiler executable (path or name on `PATH`). |
| `CC` | C compiler executable (path or name on `PATH`). |
| `NO_COLOR` | Disables ANSI colour in stderr output when set to anything (even an empty string). Colour is also disabled automatically when stderr is not a terminal. |

Compiler detection order:

1. `CXX` and `CC` from the environment, when set and non-empty.
2. On macOS: `xcrun --find clang++` and `xcrun --find clang`.
3. On Linux: `c++` and `cc` on `PATH`.

`mud` probes the chosen compiler by running it (`-x c++ -dM -E -include cstddef -`) to detect its identity (AppleClang, Clang, or GNU), version, and C++ standard library (`libc++` or `libstdc++`). Changing `CC` or `CXX` is tracked automatically and triggers a clean reconfigure of that profile's build directory.

Setting `MUD_HOME`, `MUD_CMAKE`, `MUD_NINJA`, `CC`, or `CXX` to an empty string counts as unset. Pointing `MUD_CMAKE`, `MUD_NINJA`, `CC`, or `CXX` at something that is not an executable file fails with exit code 1.

---

## The `build.cmake` escape hatch

If a file named `build.cmake` exists next to `mud.toml` (or at the path set in `[cmake].script`), `mud` appends `include("${MUD_PROJECT_DIR}/<script>")` at the very end of `.mud/gen/CMakeLists.txt`, after all targets and `[build]` settings have been defined. Editing `build.cmake` causes Ninja to re-run CMake automatically on the next build.

### Target names

| Kind | CMake target name | Output filename | Alias |
|---|---|---|---|
| Library | `<package.name>` | `lib<name>.a` / `.dylib` / `.so` | `<package.name>::<package.name>` |
| Executable | `bin_<name>` | `<name>` | — |
| Test | `test_<name>` | `test_<name>` | — |

The `bin_` and `test_` prefixes prevent collisions when a library, an executable, and a test share the same name.

### Variables available to `build.cmake`

| Variable | Value |
|---|---|
| `MUD_PROJECT_DIR` | Absolute path to the folder containing `mud.toml`. |
| `MUD_PACKAGE_NAME` | `package.name` from `mud.toml`. |
| `MUD_PACKAGE_VERSION` | Full `package.version` string (including any `-prerelease` suffix). |
| `MUD_PROFILE` | `dev` or `release`. |
| `MUD_LIB` | The library target name, or empty (`""`) if there is no library. |
| `MUD_BINS` | List of executable target names (`bin_<name>`), or empty. |
| `MUD_TESTS` | List of test target names (`test_<name>`), or empty. |
| `MUD_TARGETS` | All of the above combined into one list. |

If your package has a header-only library, `MUD_LIB` is an `INTERFACE` target and is included in `MUD_TARGETS`. Calling `target_compile_options(${target} PRIVATE ...)` on an `INTERFACE` target is a CMake error; loop over `MUD_BINS MUD_TESTS` instead, or skip `INTERFACE` targets.

### Realistic uses

The `build.cmake` below combines three common tasks in one file: generating a version header at configure time, linking a system library controlled by `[cmake].options`, and enabling UndefinedBehaviorSanitizer only in `dev` builds.

`mud.toml`:

```toml
[package]
name = "escape"
version = "0.3.0-rc.1"
cpp = 20

[cmake]
options = { ESCAPE_THREADS = true }
```

`src/version.hpp.in`:

```cpp
#pragma once
#define ESCAPE_VERSION "@MUD_PACKAGE_VERSION@"
```

`build.cmake`:

```cmake
# 1. Generate a version header from the manifest version.
configure_file(
  "${MUD_PROJECT_DIR}/src/version.hpp.in"
  "${CMAKE_BINARY_DIR}/generated/version.hpp"
  @ONLY
)
foreach(target IN LISTS MUD_TARGETS)
  target_include_directories(${target} PRIVATE "${CMAKE_BINARY_DIR}/generated")
endforeach()

# 2. Link a system library gated by [cmake].options.
if(ESCAPE_THREADS)
  find_package(Threads REQUIRED)
  target_link_libraries(bin_escape PRIVATE Threads::Threads)
  target_compile_definitions(bin_escape PRIVATE ESCAPE_HAS_THREADS=1)
endif()

# 3. Turn on sanitizers in dev builds only.
if(MUD_PROFILE STREQUAL "dev")
  foreach(target IN LISTS MUD_BINS MUD_TESTS)
    target_compile_options(${target} PRIVATE -fsanitize=undefined)
    target_link_options(${target} PRIVATE -fsanitize=undefined)
  endforeach()
endif()
```

Running it:

```sh
mud run
```

```text
 Configuring escape v0.3.0-rc.1 (dev)
    Building escape v0.3.0-rc.1 (dev)
[1/2] Building CXX object CMakeFiles/bin_escape.dir/.../escape/src/main.cpp.o
[2/2] Linking CXX executable bin/escape
    Finished dev in 0.69s
     Running .mud/build/dev/bin/escape
escape 0.3.0-rc.1 (thread=42)
```

---

## Editor setup with `compile_commands.json`

Every build exports `compile_commands.json` into `.mud/build/<profile>/compile_commands.json` and copies it to the project root `compile_commands.json` (following whichever profile you built most recently). The `.gitignore` created by `mud new` and `mud init` already ignores it.

- **clangd (VS Code, Neovim, Helix, Zed, Emacs):** clangd automatically looks for `compile_commands.json` in the project root. In VS Code, install the `clangd` extension (`llvm-vs-code-extensions.vscode-clangd`) and run `mud build` once so the file exists.
- **CLion:** open the project's `compile_commands.json` directly as a Compilation Database project.

After cloning a repository or adding new source files, run `mud build` once to refresh `compile_commands.json` for your editor.

---

## Troubleshooting

### No compiler found

```text
error: no C++ compiler found
  help: xcode-select --install
```

On macOS, install the Xcode Command Line Tools with `xcode-select --install`. On Linux, install your distribution's C++ toolchain (`sudo apt install build-essential` on Debian/Ubuntu, `sudo dnf install gcc-c++` on Fedora, `sudo pacman -S base-devel` on Arch), or point `CXX` and `CC` at your compilers.

If `CXX`, `CC`, `MUD_CMAKE`, or `MUD_NINJA` is set to a bad path:

```text
error: environment variable CXX is set to /no/such/compiler, which is not an executable file
  help: set CXX to a C++ compiler, or unset it to use the system's
```

Unset the variable or point it at an executable file.

### Unknown manifest key or wrong type

`mud` reports the file, line number, and a spelling suggestion when a key is close to a known one:

```text
error: .../mud.toml:6: unknown key `warnigs` in [build]
  help: did you mean `warnings`?
```

Type mismatches name the key, expected type, and actual type:

```text
error: .../mud.toml:4: `package.cpp` must be an integer, found a string
```

For example, `cpp = 20` is an integer, not `"20"`.

### Moved or renamed project folder

CMake records absolute source and build paths inside `.mud/build/<profile>/CMakeCache.txt`. If you move or rename a project folder after building it, the next `mud build` fails with:

```text
    Building app-before v0.1.0 (dev)
CMake Error: The current CMakeCache.txt directory .../app-after/.mud/build/dev/CMakeCache.txt is different than the directory .../app-before/.mud/build/dev where CMakeCache.txt was created. This may result in binaries being created in the wrong place. If you are not sure, reedit the CMakeCache.txt
[0/1] Re-running CMake...
CMake Error: The source directory ".../app-before/.mud/gen" does not exist.
...
error: building `app-before` failed
```

Fix it by cleaning and rebuilding:

```sh
mud clean
mud build
```

### Multiple executables with `mud run`

If your project has both `src/main.cpp` and `src/bin/worker.cpp` (or multiple `[[bin]]` tables), `mud run` asks you to pick one:

```text
error: package `multi` has several executables
  help: choose one with `--bin <name>`: multi, worker
```

Run `mud run --bin worker`.

### Dependencies in `mud.toml`

If you add `[dependencies]` or `[dev-dependencies]` today:

```text
error: dependencies are not supported yet: they arrive in milestone 1
  help: remove [dependencies] and [dev-dependencies] from mud.toml to build now
```

Remove those tables for now, or link system libraries through `build.cmake` until milestone 1 lands.

### No `mud.toml` found, or nothing to build

Running `mud build` outside a project:

```text
error: no mud.toml found in `.../empty-dir` or any folder above it
  help: run `mud init` to make this folder a project, or `mud new <name>` to start one
```

Running `mud build` in a project that has a `mud.toml` but no source files and no files under `include/`:

```text
error: package `nothing` has nothing to build
  help: add src/main.cpp for an executable, other files under src/ or an include/ folder for a library, or tests/<name>.cpp for a test
```
