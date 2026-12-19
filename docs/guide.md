# User guide

This guide documents what `mud` does today.

- **Existing CMake projects:** `mud build`, `mud run`, `mud test`, and `mud clean` drive an existing `CMakeLists.txt` unchanged, with or without a `mud.toml`. See [Existing CMake projects](#existing-cmake-projects).
- **Dependencies work for CMake libraries and for libraries written with `mud`.** `mud add`, `mud remove`, `mud update`, `[dependencies]`, `[dev-dependencies]`, `[overrides]`, `mud.lock`, and shared builds under `~/.mud/` are implemented. See [Dependencies](#dependencies) and [Current limits](#current-limits).
- **Platforms:** Linux on x86-64 (GCC, Clang) and arm64 (GCC), and macOS on Apple Silicon and Intel (Apple Clang), are tested on every change (see [`.github/workflows/ci.yml`](../.github/workflows/ci.yml)). Windows is in progress.

## Contents

- [Project layout and how files become targets](#project-layout-and-how-files-become-targets)
- [Existing CMake projects](#existing-cmake-projects)
- [Dependencies](#dependencies)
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

- The library (if one exists) links every entry in `[dependencies]` publicly (`INTERFACE` when header-only).
- Every executable links the package library (if one exists) and every entry in `[dependencies]`.
- Every test links the package library (if one exists), every entry in `[dependencies]`, and every entry in `[dev-dependencies]`.
- When the library is static, the package's own executables and tests link it whole (`$<LINK_LIBRARY:WHOLE_ARCHIVE,...>`), so self-registering objects in the library are not dropped by the linker.
- Default include directories:
  - **Library:** `include/` is `PUBLIC` (or `INTERFACE` for header-only); `src/` is `PRIVATE` (omitted for header-only).
  - **Executables:** `src/` is `PRIVATE`.
  - **Tests:** `src/` and `tests/` are `PRIVATE`.

---

## Existing CMake projects

Wrapped mode lets `mud` drive a project that already has its own `CMakeLists.txt`, leaving that file untouched as the true CMake root. You can adopt `mud` in stages: start with no manifest at all, add a small `mud.toml` for CMake options and dependencies, and optionally add `mud.toml` targets later.

### Building, running, and testing with no manifest

Run `mud build`, `mud run`, `mud test`, or `mud clean` in a folder that contains a top-level `CMakeLists.txt` and no `mud.toml`. `mud` uses the folder name (with no version) in status lines and builds the project with its toolchain file and Ninja:

```sh
git clone --depth=1 --branch 0.31.1 https://github.com/commonmark/cmark.git
cd cmark
mud build
```

```text
 Configuring cmark (dev)
    Building cmark (dev)
[1/26] Building C object src/CMakeFiles/cmark.dir/cmark_ctype.c.o
...
[24/26] Linking C static library src/libcmark.a
[25/26] Linking CXX executable api_test/api_test
[26/26] Linking C executable src/cmark
    Finished dev in 1.99s
```

`mud run` inspects CMake's File API reply for executable targets, skips executables that are CTest test programs (unless every executable is one), and runs the program when one remains (or `--bin <name>` selects any executable by target name or file name, building `EXCLUDE_FROM_ALL` targets on demand):

```sh
printf '# Hello\n' | mud run
```

```text
    Building cmark (dev)
ninja: no work to do.
    Finished dev in 0.02s
     Running .mud/build/dev/src/cmark
<h1>Hello</h1>
```

`mud test` runs CTest over the tests registered by the project (or the exact test names you pass):

```sh
mud test
```

```text
    Building cmark (dev)
ninja: no work to do.
    Finished dev in 0.02s
     Testing 5 tests
Test project .../cmark/.mud/build/dev
    Start 1: api_test
1/5 Test #1: api_test .........................   Passed    0.01 sec
...
    Start 5: regressiontest_executable
5/5 Test #5: regressiontest_executable ........   Passed    0.15 sec

100% tests passed, 0 tests failed out of 5

Total Test time (real) =   3.75 sec
```

Without a manifest, `mud` checks only the starting folder (it does not walk upward looking for `CMakeLists.txt`), so run it from the folder of the top-level `CMakeLists.txt`. `mud add`, `mud remove`, and `mud update` still require a `mud.toml`.

### What `mud` adds to the folder

`mud` does not modify `CMakeLists.txt` or any project source file. It writes only:

- `.mud/` (`.mud/gen/mud-targets.cmake`, `.mud/gen/mud-deps.cmake` when the manifest has dependencies, `.mud/toolchain/<profile>.cmake`, `.mud/build/<profile>/` (with the dependency hook's folder `.mud/build/<profile>/.mud-hook/`), `.mud/state.json`, and `.mud/lock`)
- `compile_commands.json` at the project root (copied from the last-built profile)
- `mud.lock` at the project root when a `mud.toml` declares dependencies

`mud clean` removes everything inside `.mud/` (keeping `.mud/` and `.mud/lock`) and removes `compile_commands.json`.

### Adding a `mud.toml` for options and dependencies

Because `mud` runs CMake with its dependency hook, a wrapped project that calls `find_package` for a third-party library fails until that library is declared. For example, running `mud build` with no manifest in a checkout of `libpng` (`v1.6.59`) refuses the undeclared `ZLIB` lookup:

```text
 Configuring libpng (dev)
...
  mud: package ZLIB is not a dependency of this build
error: configuring `libpng` failed
```

Add a small `mud.toml` with `[cmake] root`, any `[cmake] options`, and `[dependencies]`. `mud` fetches and builds the dependencies into `~/.mud/store/`, pins them in `mud.lock`, and answers the project's own `find_package` calls from the store without changing `CMakeLists.txt`:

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
    Building libpng v1.6.59 (dev)
ninja: no work to do.
    Finished dev in 0.03s
     Testing 1 test
Test project .../libpng/.mud/build/dev
    Start 1: pngtest
1/1 Test #1: pngtest ..........................   Passed    0.55 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.55 sec
```

`cmake.root` may point to a `CMakeLists.txt` in a subdirectory as well (for example, `root = "cmake/CMakeLists.txt"`), as long as the file name is `CMakeLists.txt`. Putting a `mud.toml` without `cmake.root` next to a `CMakeLists.txt` is an error (exit code 2) rather than a silent choice between native and wrapped mode.

### Layout conventions and mixing targets (`[cmake] conventions`)

In wrapped mode, automatic target discovery is **off** by default (`conventions = false`), so a project's existing `src/`, `include/`, and `tests/` directories are never turned into duplicate targets by surprise.

- With `conventions = false` (the default), a `mud.toml` with no `[lib]`, `[[bin]]`, or `[[test]]` tables defines no targets of `mud`'s own; it holds only options and dependencies. Explicit `[lib]`, `[[bin]]`, and `[[test]]` tables are still allowed (with no default `src/` or `include/` on `[lib]`).
- Setting `conventions = true` under `[cmake]` turns on the native layout conventions described above. (`conventions` is only valid alongside `root`.)
- Any targets defined in `mud.toml` exist right after the project's first `project()` call, and can link targets defined in `CMakeLists.txt` (and vice versa) via `target_link_libraries` in `CMakeLists.txt` or `build.cmake`. `mud` does not set global `CMAKE_CXX_STANDARD` or `CMAKE_*_OUTPUT_DIRECTORY` on the project's own targets; it applies those per target on `mud`'s targets only.
- With a manifest, `build.cmake` (or `[cmake].script`) is included via `cmake_language(DEFER CALL ...)` at the end of the top-level `CMakeLists.txt`, so it sees both the project's targets and `mud`'s. Without a manifest, any `build.cmake` file belongs to the project and is not included by `mud`.

### What is detected and refused

Before configuring (and whenever the top-level `CMakeLists.txt` changes), `mud` scans it and checks for conflicts with `mud`'s toolchain or hooks. It also checks `CMAKE_TOOLCHAIN_FILE` inside CMake right after the first `project()` call:

| Condition | Exit | What to do |
|---|---|---|
| Top-level `CMakeLists.txt` has no `project()` call | `2` | Call `project()` in the top-level `CMakeLists.txt` (or run `mud` from the top-level folder, not a subdirectory) |
| Unconditional `set(CMAKE_TOOLCHAIN_FILE ...)` before `project()`, or `CMAKE_TOOLCHAIN_FILE` replaced in an included file or conditional block | `2` | Remove the line, or guard it with `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)` (which leaves `mud`'s toolchain file in place) |
| Unconditional `set(CMAKE_C_COMPILER ...)` or `set(CMAKE_CXX_COMPILER ...)` before `project()` | `2` | Remove the line and choose the compiler with `CC` and `CXX` instead |
| First `cmake_minimum_required(VERSION <min>...)` asks for a version newer than `mud`'s CMake | `1` | Point `MUD_CMAKE` at a newer `cmake` |

Projects that declare an old minimum CMake version (below 3.5) still configure under CMake 4 because `mud` passes `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`.

### Limits of wrapped mode

- **Isolated dependencies:** `mud` configures wrapped projects with the same dependency hook and minimal build environment as native projects. Third-party `find_package` calls for libraries installed on the machine are refused unless declared in `[dependencies]` (system allowlist packages such as `Threads` and `OpenGL`, tool allowlist packages, and Find modules or config files inside the project's own source or build tree still work).
- **Top-level folder without a manifest:** without a `mud.toml`, `mud` does not walk upward looking for `CMakeLists.txt`. Running `mud build` inside a subdirectory that has its own sub-`CMakeLists.txt` without `project()` fails with the missing-`project()` check.
- **Environment variables:** projects whose CMake scripts require arbitrary environment variables from the caller's shell beyond the minimal build environment cannot yet forward them through `mud.toml`.
- **Single-configuration Ninja builds:** wrapped mode always configures with Ninja in `.mud/build/<profile>/` (`dev` or `--release`).

---

## Dependencies

`mud` fetches, builds, and links external C and C++ libraries that have a CMake build with install rules. Dependencies are declared in `[dependencies]` (linked by every target) or `[dev-dependencies]` (linked by tests only), pinned in `mud.lock`, and built as static libraries into a shared store under `~/.mud/store/`. When a CMake library installs no CMake package (or one that defines no targets), `mud` writes a CMake package for it automatically if the library installs `pkg-config` (`.pc`) files, headers alone, or headers plus one static library.

### Adding a dependency by name

Libraries listed in the built-in index can be added by name without specifying a URL:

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

`mud add` edits `mud.toml` (leaving every other byte and comment untouched) and writes `mud.lock`. For an index package, this uses no network. It does not fetch or build anything until the next `mud build`, `mud run`, or `mud test`.

`mud.toml` afterwards:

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

`mud.lock` afterwards:

```toml
# Generated by mud. Do not edit.
version = 1

[[package]]
name = "fmt"
version = "12.2.1"
source = "git+https://github.com/fmtlib/fmt?tag=12.2.1#208219daff58f2a7438f6931cc2ddc358acf33ef"

[[package]]
name = "libpng"
version = "1.6.59"
source = "git+https://github.com/pnggroup/libpng?tag=v1.6.59#cd952f49f95bb27154ae77dbb103032d95f6e580"

[[package]]
name = "nlohmann-json"
version = "3.12.0"
source = "git+https://github.com/nlohmann/json?tag=v3.12.0#55f93686c01528224f448c19128836e7df245f72"

[[package]]
name = "spdlog"
version = "1.17.0"
source = "git+https://github.com/gabime/spdlog?tag=v1.17.0#79524ddd08a4ec981b7fea76afd08ee05f83755d"
```

Commit `mud.lock` alongside `mud.toml`. It records only package names, index versions, and pinned commits or archive hashes, with nothing compiler- or OS-specific.

### Adding a dependency by git URL or archive URL

For libraries not in the index (or a fork or specific revision), pass `--git` or `--url`:

- `--git <url>` with `--tag <tag>`, `--branch <branch>`, `--rev <40-char commit>`, or none (the remote's default branch). `mud` resolves tags, branches, and default branches to a 40-character commit SHA using `git ls-remote`.
- `--url <url>` for `.tar.gz`, `.tgz`, `.tar.xz`, `.tar.bz2`, `.tar`, or `.zip` archives. Pass `--sha256 <64-char hash>`, or omit `--sha256` to let `mud` download the archive once and record its hash.

```sh
mud add alpha --git file:///.../repos/alpha --tag v1.0.0
mud add beta --git file:///.../repos/beta --branch main
mud add gamma --git file:///.../repos/gamma --rev 787493831135c34204403dd9a47b7da7c8d914a9
mud add checklib --url file:///.../archives/checklib-1.0.tar.gz --dev
```

```text
      Adding alpha v1.0.0 to dependencies
      Adding beta a388ad7d9d to dependencies
      Adding gamma 7874938311 to dependencies
      Adding checklib to dev-dependencies
```

`mud.toml` afterwards:

```toml
[package]
name = "proj-sources"
version = "0.1.0"
cpp = 20

[dependencies]
alpha = { git = "file:///.../repos/alpha", tag = "v1.0.0" }
beta = { git = "file:///.../repos/beta", branch = "main" }
gamma = { git = "file:///.../repos/gamma", rev = "787493831135c34204403dd9a47b7da7c8d914a9" }

[dev-dependencies]
checklib = { url = "file:///.../archives/checklib-1.0.tar.gz", sha256 = "3fd5fff0b150e9bd8b88c19fed2a07bf70df19394c19aa003f13f55ab5389179" }
```

`mud.lock` afterwards (entries with an explicit `git` or `url` source have no `version` key):

```toml
# Generated by mud. Do not edit.
version = 1

[[package]]
name = "alpha"
source = "git+file:///.../repos/alpha?tag=v1.0.0#61670c52a9e51c35c261d9cc9d780816dec48093"

[[package]]
name = "beta"
source = "git+file:///.../repos/beta?branch=main#a388ad7d9d0ef870fa08f21a889b64dea311f5d0"

[[package]]
name = "checklib"
source = "url+file:///.../archives/checklib-1.0.tar.gz#sha256=3fd5fff0b150e9bd8b88c19fed2a07bf70df19394c19aa003f13f55ab5389179"

[[package]]
name = "gamma"
source = "git+file:///.../repos/gamma?rev=787493831135c34204403dd9a47b7da7c8d914a9#787493831135c34204403dd9a47b7da7c8d914a9"
```

### Depending on a library written with `mud`

A library whose repository has a `mud.toml` is built as a `mud` project: add it like any git or archive dependency.

```toml
# greet/mud.toml, in its own repository
[package]
name = "greet"
version = "1.2.0"

[dependencies]
fmt = "12"
```

```console
$ mud add greet --git https://example.com/greet.git --tag v1.2.0
$ mud run
```

`mud` writes the library's CMake build itself, with install rules and a CMake package that defines `greet::greet`, and builds it into the store like any other dependency. Your targets link `greet` and everything it depends on.

- Only its library is built: its executables, tests and `[dev-dependencies]` are left out. Its `[build]` settings, `[lib]` table and `build.cmake` apply. A `build.cmake` that changes one of its executables or tests guards that part with `if(NOT MUD_AS_DEPENDENCY)`.
- Its `[dependencies]` become packages of your graph and are pinned in **your** `mud.lock`; its own `mud.lock` is not read. Your own entry for one of those packages, in `[dependencies]` or `[overrides]`, takes the place of the library's. When two libraries ask for the same package in different ways, `mud` stops and asks you to settle it in `[overrides]`.
- Its `[overrides]` never apply to your project.
- The dependency's name must be the library's package name.
- A `mud` project with only executables cannot be a dependency.
- A CMake library with a wrapped `mud.toml` (`[cmake] root`) is built by its own `CMakeLists.txt`, with the dependencies its `mud.toml` lists provided to its `find_package` calls.

### Depending on a folder (`path`)

While you work on a library and an application side by side, depend on the library's folder:

```console
$ mud add greet --path ../greet
$ mud run
```

```toml
[dependencies]
greet = { path = "../greet" }
```

- The path is relative to the folder of the `mud.toml` that names it, written with `/`. `mud add --path` takes it relative to where you run it and writes it relative to the project.
- The folder can be a `mud` library (above) or a CMake library with install rules, like any dependency.
- It is built where it is, never copied, into a store entry like any other dependency. Nothing is written into the folder.
- Edit a file in it and the next `mud build` rebuilds it and your project. `mud` notices a change by the names, sizes and modification times of the files in the folder, skipping hidden files and folders and any build folder with a `CMakeCache.txt`; it never reads their contents. On a folder of 10,000 files that adds about 0.2 seconds to a build that has nothing to do.
- `path` works in `[overrides]` too: use a local checkout of a library deep in your graph.
- `mud.lock` records only the path (`source = "path+../greet"`), so it does not reproduce the build on another machine. When the folder is outside your project's git repository, `mud` warns you when it pins it.
- A library fetched by `git` or `url` cannot depend on a folder; a library that is itself a `path` dependency can.

### First build, second build, and reuse

On the first build, `mud` processes each dependency in name order:

1. **Fetch** the pinned source into `~/.mud/src/<name>-<id>/` (removing `.git` for git checkouts, or verifying the SHA-256 and unpacking archives).
2. **Resolve** its dependencies by configuring it in a clean build folder under `~/.mud/build/` with `mud`'s CMake dependency hook. Every `find_package` and `FetchContent_MakeAvailable` call is intercepted: if the library requires another library (as `libpng` requires `ZLIB`), `mud` resolves it through the index or manifest, builds it first, and re-configures.
3. **Build and install** the static library into `~/.mud/store/<name>-<key>/`, check for machine leaks and shared libraries, discover its exported CMake targets, write `.mud-meta.json`, and record the resolution under `~/.mud/resolved/`.
4. **Update `mud.lock`** with any transitive dependencies discovered during resolution, then configure and build your project.

Every dependency is configured as a top-level CMake project with `BUILD_TESTING=OFF` by default. Some libraries define their own test or example flags that ignore `BUILD_TESTING`; for index packages such as `fmt`, `nlohmann-json`, `spdlog`, and `libpng`, the built-in index already sets those options (including `SPDLOG_FMT_EXTERNAL = true` so `spdlog` links the store's `fmt` instead of colliding with its bundled copy).

In the `four` project with `mud.toml` exactly as `mud add` wrote it:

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

`src/main.cpp`:

```cpp
#include <fmt/core.h>
#include <nlohmann/json.hpp>
#include <png.h>
#include <spdlog/spdlog.h>

int main() {
  nlohmann::json info = {
      {"fmt", FMT_VERSION},
      {"png", png_access_version_number()},
  };
  fmt::print("info: {}\n", info.dump());
  spdlog::info("ready with libpng {}", PNG_LIBPNG_VER_STRING);
  return 0;
}
```

First run (cold `~/.mud`, fetching and building all four direct dependencies plus transitive `zlib`):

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

`mud.lock` now also contains `zlib`, which `libpng` pulled in:

```toml
[[package]]
name = "zlib"
version = "1.4"
source = "git+https://github.com/madler/zlib?tag=v1.4#99623ef7097352da7993ba614161fd6a311e046e"
```

Second run (manifest, lockfile, sources, and store entries are unchanged, so `mud` skips dependency resolution and CMake configure):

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

Another project on the same machine that uses the same dependency (same source, options, profile, and C++ standard) reuses the existing `~/.mud/store/` entry directly and prints no `Fetching`, `Resolving`, or `Building` lines for it:

```sh
mud run
```

```text
 Configuring greet2 v0.1.0 (dev)
    Building greet2 v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_greet2.dir/.../greet2/src/main.cpp.o
[2/2] Linking CXX executable bin/greet2
    Finished dev in 0.47s
     Running .mud/build/dev/bin/greet2
Reused fmt 120201
```

### Dev-dependencies

Pass `--dev` to `mud add` (or write entries under `[dev-dependencies]` in `mud.toml`) for libraries used only by tests, such as a test framework:

```sh
mud add checklib --url file:///.../archives/checklib-1.0.tar.gz --dev
```

Dev-dependencies are linked into test targets (`tests/*.cpp` and `[[test]]`) and are not linked into the package library or executables. A library cannot be listed in both `[dependencies]` and `[dev-dependencies]`.

```sh
mud test
```

```text
    Building proj-sources v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.03s
     Testing 1 test
Test project .../proj-sources/.mud/build/dev
    Start 1: check
1/1 Test #1: check ............................   Passed    0.01 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.02 sec
```

### Removing and updating dependencies

`mud remove <name>...` removes dependencies from `mud.toml` (whether in `[dependencies]` or `[dev-dependencies]`) and deletes their entries from `mud.lock`. It does not delete anything from `~/.mud/store/`, and it leaves transitive lockfile entries that were only pulled in by the removed library:

```sh
mud remove libpng
```

```text
    Removing libpng from dependencies
```

Run `mud update` with no names to re-resolve every dependency in `mud.toml` and drop any unused transitive entries from `mud.lock`:

```sh
mud update
```

```text
    Removing zlib from mud.lock
```

When a git branch or tag moves to a new commit on the remote, `mud build` keeps the commit pinned in `mud.lock` until you run `mud update` (or `mud update <name>...`):

```sh
mud update
```

```text
    Updating alpha 61670c52a9 -> 596901a6e5
    Updating beta a388ad7d9d -> ae1755fb31
```

If a tag kept its name while pointing at a new commit (like `alpha`'s `v1.0.0` above), `mud update` displays the first ten characters of the old and new commits. When nothing changed:

```sh
mud update
```

```text
    Updating nothing: mud.lock is up to date
```

`mud update` only updates `mud.lock`; it fetches and builds nothing until the next build.

### Per-dependency settings

Most index entries already carry the settings their library needs, and many CMake libraries need no settings at all. When you need to adjust how a dependency is configured or linked, use the table form in `[dependencies]` or `[dev-dependencies]`. Every setting is optional; when a library is also in the built-in index, tables (`options`, `aliases`, `find-variables`, `vendor`) are merged key by key with your manifest winning, and any non-empty scalar or array replaces the index's value.

| Key | Type | Meaning |
|---|---|---|
| `options` | table (string, boolean, or integer values) | CMake cache variables passed as `-D<KEY>=<VALUE>` (`true` -> `ON`, `false` -> `OFF`) when configuring the dependency. |
| `targets` | array of strings | Exported CMake targets to link instead of `mud`'s default target rule. Changing `targets` does not rebuild the dependency. |
| `cpp` | integer | Override the C++ standard (`11`, `14`, `17`, `20`, `23`, or `26`) used to build this dependency instead of `package.cpp`. |
| `subdir` | string | Path to the folder containing the dependency's `CMakeLists.txt`, relative to its source root (`/` separators, no `..`). |
| `find` | array of strings | Extra CMake package names that refer to this dependency besides its own name (e.g. `PNG` for `libpng`). |
| `module-only` | array of strings | Names answered by CMake's built-in Find module rather than the library's installed config file. Each name must be the dependency's own name or in its `find` list. |
| `aliases` | table (string values) | Extra target aliases (`alias = "exported::target"`) created when another dependency pulls this library through `FetchContent`. |
| `find-variables` | table (string, boolean, or integer values) | CMake variables set before looking up this dependency's package. |
| `vendor` | table of tables | `FetchContent` requests the library builds internally from a source pinned here: `<request> = { git = "...", rev = "..." }` or `{ url = "...", sha256 = "..." }`. |

One realistic example of each:

```toml
[dependencies]
# options: turn off tests, examples, or shared builds, or toggle library features
spdlog = { version = "1.17.0", options = { SPDLOG_FMT_EXTERNAL = true, SPDLOG_BUILD_EXAMPLE = false } }

# targets: choose specific exported targets when a library exports many
abseil = { version = "20260817.0", targets = ["absl::strings", "absl::flat_hash_map"] }

# cpp: build an older library with C++17 in a C++20 project
legacy = { git = "https://example.com/legacy.git", tag = "v1.4.0", cpp = 17 }

# subdir: CMakeLists.txt is not at the repository root
lz4 = { git = "https://github.com/lz4/lz4", tag = "v1.11.1", subdir = "build/cmake" }

# find: another library looks this package up as find_package(glfw3)
glfw = { git = "https://github.com/glfw/glfw", tag = "3.5.1", find = ["glfw3"] }

# module-only: answer find_package(ZLIB) with CMake's FindZLIB.cmake instead of a broken static config
zlib = { git = "https://github.com/madler/zlib", tag = "v1.4", find = ["ZLIB"], module-only = ["ZLIB"], options = { ZLIB_BUILD_SHARED = false } }

# aliases: expose target names expected by a dependent's FetchContent build
libpng = { git = "https://github.com/pnggroup/libpng", tag = "v1.6.59", find = ["PNG"], aliases = { png = "PNG::PNG" }, options = { PNG_SHARED = false, PNG_FRAMEWORK = false } }

# find-variables: set variables that the library's installed config file reads
cpp-lazy = { git = "https://github.com/Kaaserne/cpp-lazy", tag = "v9.0.1", options = { CPP_LAZY_INSTALL = true, CPP_LAZY_USE_INSTALLED_FMT = true }, find-variables = { CPP_LAZY_USE_INSTALLED_FMT = true } }

# vendor: let a library build an un-installable FetchContent helper from a pinned commit
box2d = { version = "3.2.0", options = { BOX2D_SAMPLES = true }, vendor = { imgui = { git = "https://github.com/ocornut/imgui", rev = "<40-character commit>" } } }
```

`mud` sets a small set of defaults on every dependency configure (`BUILD_SHARED_LIBS=OFF`, `BUILD_TESTING=OFF`, `CMAKE_INSTALL_INCLUDEDIR=include`, `CMAKE_INSTALL_LIBDIR=lib`, `CMAKE_POLICY_VERSION_MINIMUM=3.5`, `CPM_USE_LOCAL_PACKAGES=ON`, `FETCHCONTENT_FULLY_DISCONNECTED=ON`). You can override any of those in `options`. Variables controlled by `mud` itself (`CMAKE_INSTALL_PREFIX`, `CMAKE_TOOLCHAIN_FILE`, `CMAKE_BUILD_TYPE`, `CMAKE_PREFIX_PATH`, `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_MAKE_PROGRAM`, `MUD_HOOK_DIR`, and `FETCHCONTENT_SOURCE_DIR_*`) are rejected in `options`.

### Overriding a library your dependencies use

Your dependencies pull in libraries of their own: curl pulls in OpenSSL and zlib, drogon pulls in trantor and jsoncpp. To change one of those (use your fork, another version, other options) without depending on it yourself, give it an entry in `[overrides]`:

```toml
[dependencies]
cpr = "1"    # pulls in curl, which pulls in OpenSSL and zlib

[overrides]
openssl = "3.5.4"                                             # as a [dependencies] string
zlib    = { git = "https://github.com/me/zlib", rev = "..." } # a fork
curl    = { options = { CURL_USE_LIBSSH2 = false } }          # settings only
```

- An entry is written exactly as a `[dependencies]` entry, with the same keys and the same errors.
- It applies to the package of that name wherever it turns up in the graph, however it got there, just as a `[dependencies]` entry of that name would. Everything built against it is rebuilt to match, and `mud.lock` records what it resolved to.
- It does not make the package a dependency: the package is not linked into your targets other than through the libraries that use it, and it is not fetched or built unless something needs it. An override that nothing uses prints a warning naming it.
- A library listed in both `[overrides]` and `[dependencies]` (or `[dev-dependencies]`) is an error: put the settings on the dependency itself.
- Only your project's own `[overrides]` counts; a library's own `mud.toml` never steers your graph.
- `mud add` does not write `[overrides]`, and `mud remove` does not remove from it: edit `mud.toml`. `mud update <name>` works for an overridden package as for any package your dependencies pull in: it drops the `mud.lock` entry, and the next build pins it again through the override.

Delete the entry to go back to the index's package.

### The built-in index

"From the index" means a library has a TOML entry in `registry/` compiled directly into the `mud` binary. Each entry holds one pinned version and commit (or archive hash), alternate CMake `find_package` names and repository URLs (so transitive lookups from other libraries resolve automatically), and any default build settings the library needs.

Set `MUD_REGISTRY` to a directory of `<name>.toml` files to replace the built-in index for testing or trying a custom entry without rebuilding `mud`.

The built-in index currently contains 56 entries:

`abseil`, `ada`, `benchmark`, `boost`, `box2d`, `brotli`, `c-ares`, `catch2`, `cpp-lazy`, `cpr`, `curl`, `cxxopts`, `expat`, `flatbuffers`, `fmt`, `freetype`, `gflags`, `glfw`, `glm`, `glog`, `googletest`, `grpc`, `harfbuzz`, `lcms2`, `libevent`, `libjpeg-turbo`, `libogg`, `libpng`, `libsndfile`, `libtiff`, `libuv`, `libwebp`, `libxml2`, `lz4`, `mbedtls`, `nlohmann-json`, `onetbb`, `opencv`, `openjpeg`, `pcre2`, `protobuf`, `pugixml`, `qt`, `rapidjson`, `raylib`, `re2`, `sdl3`, `sdl3_image`, `snappy`, `spdlog`, `tinyxml2`, `xz`, `yaml-cpp`, `zeromq`, `zlib`, `zstd`.

### Current limits

- **Platforms:** Linux on x86-64 (GCC, Clang) and arm64 (GCC), and macOS on Apple Silicon and Intel (Apple Clang), are tested on every change. Windows is in progress.
- **Git submodules only when asked for:** `mud` fetches a git dependency without its submodules unless its `submodules` setting lists the paths it needs (`submodules = ["third_party/proto"]`) or is `true` (all of them, recursively). Each is checked out at the commit the dependency's own commit records for it.
- **CMake builds and `mud` projects:** a dependency must have a `CMakeLists.txt` with install rules, or a `mud.toml` of its own, and install static libraries only. A library without a CMake package (or whose CMake package defines no targets) is handled when it installs `pkg-config` (`.pc`) files, headers alone, or headers plus one static library (`mud` writes the CMake package itself). Libraries with no CMake build at all (Meson, Autotools, Make, or bare source repositories) are not supported yet.
- **One version per package:** the built-in index has one version per library, and a build graph holds at most one copy of each package. Version ranges and library features (`features`, `default-features`) are not supported yet.

---

## `mud.toml` reference

Unknown tables and unknown keys are rejected with exit code 2. When a key name is within two edits of a valid one, `mud` suggests the spelling.

### General rules

- **Names** (`package.name`, `[[bin]].name`, `[[test]].name`): 1 to 64 characters, starting with a lower-case ASCII letter and continuing with lower-case letters, digits, `_`, or `-` (`^[a-z][a-z0-9_-]{0,63}$`). Dependency names allow lower-case letters, digits, `_`, `.`, `+`, or `-` starting with a letter or digit (`^[a-z0-9][a-z0-9_.+-]*$`).
- **Paths:** always relative to the directory containing `mud.toml`, using `/` separators (backslashes are rejected on every platform), and must stay inside the project (no absolute paths, no `..` that escapes the project root).
- **No `$<`:** the sequence `$<` is rejected in paths, compile definitions, and a dependency's `targets`, `aliases`, or `subdir` because CMake interprets it as a generator expression.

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
| `script` | string | `"build.cmake"` if that file exists | Path to a CMake file included at the end of the generated `CMakeLists.txt` (or deferred to the end of the project's top-level `CMakeLists.txt` in wrapped mode). Naming a file that does not exist is an error. |
| `root` | string | — | Wrapped mode: path to the project's own top-level `CMakeLists.txt`. Its file name must be `CMakeLists.txt` and it must exist. |
| `conventions` | boolean | `false` | Wrapped mode only (requires `root`): enable automatic target discovery from `src/`, `include/`, and `tests/`. |

Example:

```toml
[cmake]
options = { ESCAPE_THREADS = true }
script = "cmake/extra.cmake"
```

### `[dependencies]` and `[dev-dependencies]` (optional)

Entries in `[dependencies]` are linked into the library (`PUBLIC`, or `INTERFACE` if header-only), every executable, and every test. Entries in `[dev-dependencies]` are linked into tests only. A name cannot appear in both tables.

Each entry is `<name> = "<version>"` (from the built-in index: `"*"` or one to four dot-separated numbers for the lowest accepted version) or `<name> = { ... }` with:

| Key | Type | Meaning |
|---|---|---|
| `version` | string | Lowest version accepted from the built-in index (`"*"` or one to four dot-separated numbers). Cannot be combined with `git`, `url` or `path`. |
| `git` | string | Git repository URL. Optional `tag`, `branch`, or `rev` (40-character hexadecimal commit); at most one ref key. |
| `url` | string | Archive URL (`.tar.gz`, `.tgz`, `.tar.xz`, `.tar.bz2`, `.tar`, `.zip`). Requires `sha256` (64-character hexadecimal hash). |
| `path` | string | A folder on this machine, relative to this `mud.toml`, with `/`. See [Depending on a folder](#depending-on-a-folder-path). Only one of `git`, `url` and `path`. |
| `options`, `targets`, `cpp`, `subdir`, `find`, `module-only`, `aliases`, `find-variables`, `vendor` | various | Per-dependency settings. See [Per-dependency settings](#per-dependency-settings). |

### `[overrides]` (optional)

Entries of the same form as `[dependencies]` for libraries your dependencies pull in. Each settles the package of that name wherever the graph needs it, without linking it into your targets. A name cannot appear in `[overrides]` and in either dependency table. See [Overriding a library your dependencies use](#overriding-a-library-your-dependencies-use).

### Reserved keys (not yet supported)

- `features` and `default-features` inside a dependency or override table are reserved and rejected with `"is not supported yet"`.
- `[profile.*]` is reserved for a later milestone and rejected with `"is not supported yet"`.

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
| `-v`, `--verbose` | Print the full CMake, Ninja, CTest, and compiler command lines, and stream dependency configure/build output live to stderr (in addition to its log file). |
| `-q`, `--quiet` | Suppress status lines and build output (still prints errors, failing build/test output, and the program's output during `mud run`). |
| `--help` | Show general help, or help for the named command (`mud build --help` or `mud --help build`). |
| `--version` | Print `mud 0.0.1` and exit. |

Command-specific flags come after the command name:

| Flag | Commands | Meaning |
|---|---|---|
| `--release` | `build`, `run`, `test` | Use the `release` profile instead of `dev`. |
| `-j <n>`, `--jobs <n>` | `build`, `run`, `test` | Parallel build jobs (`1` or more), applied to dependency builds as well. Default: Ninja's default. |
| `--bin <name>` | `run` | Executable to run when the project has several. |
| `--lib` | `new`, `init` | Create a library with a test instead of an application. |
| `--name <name>` | `init` | Package name (default: current directory name). |
| `--dev` | `add` | Add the dependency to `[dev-dependencies]`. |
| `--git <url>` | `add` | Git repository source. Optional `--tag <tag>`, `--branch <branch>`, or `--rev <commit>` (at most one). |
| `--url <url>` | `add` | Archive source. Optional `--sha256 <hash>` (downloaded and hashed if omitted). |
| `--path <folder>` | `add` | A folder on this machine, relative to the current folder. |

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

Generates `.mud/gen/CMakeLists.txt` (or `.mud/gen/mud-targets.cmake` in wrapped mode) and `.mud/toolchain/<profile>.cmake` when needed, runs CMake configure if inputs changed, updates the root `compile_commands.json`, and builds every target in the project. Works in a folder with a `CMakeLists.txt` and no `mud.toml`.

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
/opt/homebrew/bin/cmake -S .../multi/.mud/gen -B .../multi/.mud/build/dev -G Ninja -DCMAKE_MAKE_PROGRAM=/opt/homebrew/bin/ninja -DCMAKE_TOOLCHAIN_FILE=.../multi/.mud/toolchain/dev.cmake -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DMUD_PROFILE=dev -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=.../hook/mud-hook-....cmake -DMUD_HOOK_DIR=.../multi/.mud/build/dev/.mud-hook ... --no-warn-unused-cli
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

Empties `.mud/` (keeping the `.mud/` folder and its `lock` file) and removes the root `compile_commands.json`. Requires a `mud.toml`, or a `CMakeLists.txt` in the starting folder, so it will not delete anything outside a project. Succeeds quietly if there is nothing to delete. Leaves `mud.lock` and `~/.mud/` (built dependencies and fetched sources) intact.

```sh
mud clean
```

```text
    Removing .mud/build
    Removing .mud/gen
    Removing .mud/state.json
    Removing .mud/toolchain
    Removing compile_commands.json
```

### `mud add <name> [--git <url> [--tag <t> | --branch <b> | --rev <c>]] [--url <url> [--sha256 <h>]] [--path <folder>] [--dev]`

Adds one entry to `[dependencies]` (or `[dev-dependencies]` with `--dev`) in `mud.toml`, preserving every other byte and comment, and writes its pinned entry to `mud.lock`. Fetches and builds nothing.

- Without `--git`, `--url` or `--path`, looks `<name>` up in the built-in index (no network needed).
- With `--git`, resolves `--tag`, `--branch`, or the default branch using `git ls-remote`, or records `--rev` directly.
- With `--url`, uses `--sha256` if given, otherwise downloads the archive once to compute its SHA-256.
- With `--path`, writes `{ path = "..." }` relative to the project, and warns when the folder is outside the project's git repository.

### `mud remove <name>...`

Removes one or more dependencies from whichever table (`[dependencies]` or `[dev-dependencies]`) holds them in `mud.toml`, and removes their entries from `mud.lock`. Duplicate names are ignored. If any name is not a dependency, exits with code 2 and leaves all files unchanged. Leaves `~/.mud/` and any transitive lockfile entries untouched; run `mud update` to drop unused lockfile entries.

### `mud update [<name>...]`

Re-resolves dependencies and rewrites `mud.lock`. Fetches and builds nothing.

- Without names: re-resolves every dependency in `mud.toml` (refreshing index entries against the running `mud` and re-running `git ls-remote` on tags, branches, and default branches) and removes any entry in `mud.lock` that is no longer in `mud.toml`.
- With names: updates only those names (and removes any named transitive entry that is in `mud.lock` but not in `mud.toml`). Duplicate names are ignored; a name in neither `mud.toml` nor `mud.lock` exits with code 2.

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
  new <name>          Create a project in a new folder
  init                Create a project in the current folder
  build               Build every target
  run                 Build, then run an executable
  test                Build, then run the tests
  clean               Delete what mud generated
  add <name>          Add a dependency to mud.toml and mud.lock
  remove <name>...    Remove dependencies from mud.toml and mud.lock
  update [<name>...]  Resolve dependencies again and rewrite mud.lock
  help [<command>]    Show this text, or how to use one command

Options:
  -C <dir>            Act as if started in <dir>
  -v, --verbose       Show the commands mud runs and full compiler command lines
  -q, --quiet         Print nothing but errors and the program's own output
      --help          Show this text
      --version       Print the version

Environment:
  MUD_HOME              Location of the per-user folder
  MUD_CMAKE, MUD_NINJA  Use these executables instead of the managed ones
  MUD_REGISTRY          Folder of index files to use instead of the built-in index
  CC, CXX               Choose the compiler
  NO_COLOR              Disable colour
```

### Output streams and exit codes

- **stdout** receives what you asked for: the program's stdout in `mud run`, CTest results in `mud test`, and the output of `help` / `--version`.
- **stderr** receives all `mud` status lines, warnings, errors, and all CMake/Ninja/compiler output (both streams). Because of this, redirecting `mud run > out.txt` captures only the program's output.

| Exit code | Meaning |
|---|---|
| `0` | Success |
| `1` | Build/runtime failure: compile or link error, failing test, missing compiler or `git`, failed tool download or dependency fetch/configure/build/install/check, invalid `MUD_CMAKE`/`MUD_NINJA`/`MUD_REGISTRY`/`CC`/`CXX`, I/O error |
| `2` | Usage or project error: bad command/flag, missing `mud.toml` (and no `CMakeLists.txt` in the starting folder), invalid manifest or `mud.lock`, wrapped-mode check failure (such as missing `project()` or replaced toolchain file), nothing to build, ambiguous `--bin`, unknown test name, `add`/`remove`/`update` usage error, unknown index package or version mismatch |
| other | `mud run` only: the executable's own exit code |

---

## Build profiles

`mud` has two build profiles:

| Profile | Flag | Project `CMAKE_BUILD_TYPE` | Dependency `CMAKE_BUILD_TYPE` (macOS/Linux) | Build directory |
|---|---|---|---|---|
| `dev` | (default) | `Debug` | `RelWithDebInfo` | `.mud/build/dev/` |
| `release` | `--release` | `Release` | `Release` | `.mud/build/release/` |

Dependencies use `RelWithDebInfo` under `dev` on macOS and Linux so debug builds stay responsive while keeping symbols. Each profile has its own build directory and toolchain file (`.mud/toolchain/dev.cmake` and `.mud/toolchain/release.cmake`), and dependency builds share per-profile toolchain files under `~/.mud/toolchain/`. Switching between `mud build` and `mud build --release` leaves the other profile's compiled objects intact.

The generated toolchain file sets:

- `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER` (absolute paths)
- Default `CMAKE_CXX_STANDARD` from `package.cpp` (or a dependency's `cpp` setting)
- Default `CMAKE_CXX_SCAN_FOR_MODULES OFF`
- `CMAKE_POSITION_INDEPENDENT_CODE ON`
- `CMAKE_OSX_DEPLOYMENT_TARGET` and `CMAKE_OSX_SYSROOT` on macOS
- CMake search restrictions blocking package registries, environment paths, `/usr/local`, Homebrew, MacPorts, and non-SDK frameworks

---

## What `mud` puts where and environment variables

### Inside the project

```text
your-project/
  mud.toml                         manifest (commit this)
  mud.lock                         pinned dependency sources (commit this)
  build.cmake                      optional CMake escape hatch (commit this)
  compile_commands.json            copied from the last-built profile (gitignored)
  .mud/                            generated files and build output (gitignored)
    gen/
      CMakeLists.txt               generated root CMakeLists.txt (native mode)
      mud-targets.cmake            included after the project's first project() call (wrapped mode)
      mud-deps.cmake               dependency lookups and target lists (with dependencies)
    toolchain/<profile>.cmake      generated toolchain file
    build/<profile>/               CMake build directory
      .mud-hook/                   dependency hook state and request log
      bin/                         compiled executables and test binaries
      lib/                         compiled static or shared libraries
    state.json                     input hash, configure stamps, and store prefixes used
    lock                           project file lock
```

Nothing outside `.mud/` is written except `compile_commands.json`, `mud.lock` (when the project has dependencies), and edits `mud add`/`mud remove` make to `mud.toml`.

### Per-user directory (`~/.mud`)

By default, `mud` stores downloaded tools and built dependencies in `~/.mud`:

```text
~/.mud/
  tools/
    cmake-4.5.1/
    ninja-1.13.2/
  src/<name>-<source-id>/          unpacked pinned dependency sources
  store/<name>-<key16>/            built dependency install prefixes (each with .mud-meta.json)
  build/<name>-<key16>/            scratch build folders (removed after success; kept on failure with .log)
  resolved/                        cached dependency-graph resolutions
  toolchain/<profile-key16>.cmake  shared toolchain files for dependency builds
  hook/mud-hook-<id>.cmake         embedded CMake dependency hook
  locks/                           file locks coordinating concurrent mud processes
  pkgconfig/                       empty folder (and on Linux, allowlisted system .pc links) isolating pkg-config
```

On first use (when `MUD_CMAKE` or `MUD_NINJA` is not set), `mud` downloads the pinned GitHub release archives using `curl`, verifies their SHA-256 checksums, and unpacks them into `~/.mud/tools/`.

`mud` never deletes entries under `~/.mud/store/` automatically. Everything under `build/` is safe to remove at any time; removing `src/`, `resolved/`, or `store/` causes the next build that needs those entries to fetch, resolve, or build them again.

### Environment variables

| Variable | Effect |
|---|---|
| `MUD_HOME` | Replaces `~/.mud` as the per-user directory. |
| `MUD_CMAKE` | Path or command name of a `cmake` executable to use instead of downloading CMake. `ctest` is expected in the same folder as `cmake`. |
| `MUD_NINJA` | Path or command name of a `ninja` executable to use instead of downloading Ninja. |
| `MUD_REGISTRY` | Folder of `<name>.toml` index files to use instead of the built-in index. |
| `CXX` | C++ compiler executable (path or name on `PATH`). |
| `CC` | C compiler executable (path or name on `PATH`). |
| `NO_COLOR` | Disables ANSI colour in stderr output when set to anything (even an empty string). Colour is also disabled automatically when stderr is not a terminal. |

Every CMake configure, build, and install process runs in a minimal environment (`PATH=/usr/bin:/bin:/usr/sbin:/sbin` plus `HOME`, `USER`, `LOGNAME`, `TMPDIR`, `TERM`, `LANG`, `LC_ALL`, `LC_CTYPE`, and `PKG_CONFIG_LIBDIR`) so variables such as `CPATH`, `LIBRARY_PATH`, `CMAKE_PREFIX_PATH`, `PKG_CONFIG_PATH`, `CFLAGS`, and `<Name>_ROOT` cannot leak host libraries into builds. Dependency builds also run with proxy and git variables that block nested downloads. Programs started by `mud run` and tests started by `mud test` inherit your environment unchanged.

Compiler detection order:

1. `CXX` and `CC` from the environment, when set and non-empty. On macOS, a compiler resolved under `/usr/bin` (Apple's launcher shims) is resolved to the real compiler via `xcrun --find`.
2. On macOS: `xcrun --find clang++` and `xcrun --find clang` (plus the SDK from `xcrun --show-sdk-path`).
3. On Linux: `c++` and `cc` on `PATH`.

`mud` probes both the C++ compiler (`-x c++ -dM -E -include cstddef -`) and the C compiler (`-x c -dM -E -`) in the clean build environment to detect their identity (AppleClang, Clang, or GNU), version, and C++ standard library (`libc++` or `libstdc++`). Changing `CC` or `CXX` is tracked automatically and triggers a clean reconfigure of that profile's build directory.

Setting `MUD_HOME`, `MUD_CMAKE`, `MUD_NINJA`, `MUD_REGISTRY`, `CC`, or `CXX` to an empty string counts as unset. Pointing `MUD_CMAKE`, `MUD_NINJA`, `CC`, or `CXX` at something that is not an executable file, or `MUD_REGISTRY` at something that is not a folder, fails with exit code 1.

---

## The `build.cmake` escape hatch

If a file named `build.cmake` exists next to `mud.toml` (or at the path set in `[cmake].script`), `mud` appends `include("${MUD_PROJECT_DIR}/<script>")` at the very end of `.mud/gen/CMakeLists.txt` (or defers it to the end of the project's top-level `CMakeLists.txt` in wrapped mode), after all targets and `[build]` settings have been defined. Editing `build.cmake` causes Ninja to re-run CMake automatically on the next build.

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
| `MUD_DEP_TARGETS` | Dependency targets linked by every target (defined only when the project has dependencies). |
| `MUD_DEV_DEP_TARGETS` | Extra dependency targets linked by tests only (defined only when the project has dependencies). |
| `MUD_AS_DEPENDENCY` | `TRUE` when the package is built as another project's dependency; its executables and tests do not exist then. |

If your package has a header-only library, `MUD_LIB` is an `INTERFACE` target and is included in `MUD_TARGETS`. Calling `target_compile_options(${target} PRIVATE ...)` on an `INTERFACE` target is a CMake error; loop over `MUD_BINS MUD_TESTS` instead, or skip `INTERFACE` targets.

Every imported target exported by your dependencies is already available to `build.cmake` (for example, to link an optional target that is not in the default list). Any `find_package` call inside `build.cmake` goes through `mud`'s dependency hook, so it can find your declared dependencies and platform/tool allowlist packages (such as `Threads` or `OpenGL`), while other libraries installed on the machine are answered as not found.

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

Nothing to do. CMake records absolute paths in its build folder, but `mud` notices that the project has moved and configures it again from scratch on the next `mud build`.

### Multiple executables with `mud run`

If your project has both `src/main.cpp` and `src/bin/worker.cpp` (or multiple `[[bin]]` tables), `mud run` asks you to pick one:

```text
error: package `multi` has several executables
  help: choose one with `--bin <name>`: multi, worker
```

Run `mud run --bin worker`.

### Dependency not in the index, wrong name, or URL conflict

Dependency names must be lower case, so passing an uppercase CMake package name fails validation:

```text
error: `PNG` is not a valid dependency name
  help: a name is lower-case letters, digits and `_ . + -`, starting with a letter or digit
```

With a lower-case CMake package name or a typo, `mud add` suggests the index package name:

```text
error: `png` is not in the index
  help: the package is called `libpng`: mud add libpng
```

```text
error: `zlb` is not in the index
  help: did you mean `zlib`?
```

For a library that is not in the built-in index, pass `--git` or `--url`:

```text
error: `unknownlib` is not in the index
  help: give its source: mud add unknownlib --git <url>
```

If you pass a `--git` or `--url` repository that belongs to an index entry under a different name, `mud` refuses to put the same library in the graph under two names:

```text
error: the URL given for `myfmt` belongs to the index package `fmt`
  help: add it under that name: mud add fmt
```

Use the index name (`mud add fmt`, or `fmt = { git = "...", branch = "..." }` in `mud.toml` for a fork).

### Version mismatch or unsupported `path` dependency

The built-in index has one version per library. Asking for a higher version in `mud.toml` fails before fetching:

```text
error: `fmt` asks for version 99.0 or higher, but the index has 12.2.1
```

Lower the version in `mud.toml` or point the dependency at a `git` tag/commit with the newer release.

Local `path` dependencies are not supported yet:

```text
error: .../mud.toml:7: `dependencies.local.path` is not supported yet
```

### Tag or branch not found, or archive checksum mismatch

When a `--tag` or `--branch` does not exist on the remote, `mud` lists up to ten refs that do:

```text
error: `alpha`: tag `v9.9.9` not found in file:///.../repos/alpha
  help: available tags: v1.0.0
```

When an archive's SHA-256 does not match `sha256` in `mud.toml` / `mud.lock`, the download is deleted and the build stops:

```text
error: `checklib`: checksum mismatch for file:///.../archives/checklib-1.0.tar.gz: expected 00000000..., got 3fd5fff0...
```

Verify the archive URL and update `sha256` in `mud.toml`, then run `mud update <name>`.

### Dependency has no `CMakeLists.txt` or installs nothing

```text
error: `nocmake` has no CMakeLists.txt
  help: set `subdir` to the folder that holds it; a library without a CMake build cannot be a dependency yet
```

If the library keeps its `CMakeLists.txt` in a subdirectory (such as `build/cmake`), set `subdir` in `mud.toml`. If the library does not have a CMake build, it cannot be used as a dependency yet.

```text
error: `noinstall` installs nothing
  help: the library has no install rules, or they are behind an option
```

Check the library's `CMakeLists.txt` for an install option (for example, `CPP_LAZY_INSTALL = true`) and set it under `options`.

### Dependency installs a shared library

`mud` links dependencies statically and rejects any entry that installs `.dylib`, `.so`, `.so.*`, `.dll`, or `.framework` outputs:

```text
error: `sharedlib` installs a shared library: lib/libsharedlib.dylib
  help: set the library's own option that switches its shared build off, in `options`; dependencies are static
```

Some libraries ignore `BUILD_SHARED_LIBS=OFF`. Find the library's own shared-build option (such as `ZLIB_BUILD_SHARED = false`, `PNG_SHARED = false`, or `ZSTD_BUILD_SHARED = false`) and set it in `options`.

### No default target, or unknown target name

When a library exports several library targets and none matches the package name (or when `targets` names one that does not exist), `mud` prints the exported library targets:

```text
error: `multitarget` has no default target to link; it exports multi::one, multi::two
  help: choose in mud.toml: multitarget = { ..., targets = ["multi::one"] }
```

```text
error: `fmt` does not export the target `fmt::nope`; it exports fmt::fmt, fmt::fmt-c, fmt::fmt-header-only
  help: choose in mud.toml: fmt = { ..., targets = ["fmt::fmt"] }
```

Set `targets = [...]` in `mud.toml` with the target names you need. Changing `targets` does not rebuild the dependency.

### Slow first build, bundled copies, or git submodules

- **Tests or examples built despite `BUILD_TESTING=OFF`:** some libraries added by `--git` or `--url` default their own test or example flags to `ON` when configured as a top-level project. Pass those flags as `false` in `options` (for example, `MYLIB_BUILD_TESTS = false`). For libraries in the built-in index (`fmt`, `nlohmann-json`, `spdlog`, `libpng`, and others), the index already sets these flags.
- **Bundled copies of another dependency:** some CMake libraries bundle a private copy of another library by default unless told to use the installed package. The built-in index sets this where needed (such as `SPDLOG_FMT_EXTERNAL = true` for `spdlog`); for a library added outside the index, pass its "use external/installed" flag in `options`.
- **Git submodules:** if configuring a git dependency fails because a submodule directory is empty, list the submodules it needs in `submodules` (for example `mylib = { git = "...", tag = "v1", submodules = ["third_party/proto"] }`), or set `submodules = true` for all of them. Listing only what the build needs avoids downloading submodules that are other libraries `mud` already provides.
- **Inspecting a failed dependency build:** when configure, build, or install fails for a dependency, `mud` prints that step's output to stderr, keeps the scratch folder under `~/.mud/build/<name>-<key16>/`, and names `~/.mud/build/<name>-<key16>.log` in the help line. Pass `-v` to stream CMake and compiler output live (while still writing it to the log file).

### No `mud.toml` found, or nothing to build

Running `mud build` outside a project (a folder with neither `mud.toml` nor a `CMakeLists.txt` in the starting folder):

```text
error: no mud.toml found in `.../empty-dir` or any folder above it
  help: run `mud init` to make this folder a project, or `mud new <name>` to start one
```

In a folder with a top-level `CMakeLists.txt` and no `mud.toml`, `mud build`, `mud run`, `mud test`, and `mud clean` work in wrapped mode, while `mud add`, `mud remove`, and `mud update` still require a `mud.toml`.

Running `mud build` in a project that has a `mud.toml` but no source files and no files under `include/`:

```text
error: package `nothing` has nothing to build
  help: add src/main.cpp for an executable, other files under src/ or an include/ folder for a library, or tests/<name>.cpp for a test
```
