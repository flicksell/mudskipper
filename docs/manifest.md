# `mud.toml` reference

`mud.toml` describes your project. This page lists everything you can write in it. To learn it step by step, read [A new project](new-project.md) and [Add libraries](dependencies.md).

A complete file looks like this:

```toml
[package]
name = "game"
version = "0.1.0"
cpp = 23

[build]
warnings = "all"

[[bin]]
name = "editor"
main = "tools/editor.cpp"

[dependencies]
fmt = "12"

[dependencies.spdlog]
version = "1"
options = { SPDLOG_NO_EXCEPTIONS = true }

[dev-dependencies]
doctest = "2"

[cmake]
options = { GAME_ENABLE_TRACE = false }
```

| Table | Holds |
|---|---|
| [`[package]`](#package) | Name, version, C++ version |
| [`[build]`](#build) | Warnings, flags and definitions for your code |
| [`[lib]`](#lib), [`[[bin]]`](#bin), [`[[test]]`](#test) | Your library, programs and tests, if your folders have [other names](new-project.md#your-own-folder-names) |
| [`[build.windows]`, `[lib.unix]` and others](#for-one-system-only) | What only one system needs |
| [`[dependencies]`](#dependencies), `[dev-dependencies]` | The libraries you use, also [those that `mud` doesn't build](#libraries-that-mud-does-not-build) |
| [`[overrides]`](#overrides) | Changes to libraries that other libraries bring |
| [`[cmake]`](#cmake) | Options for `build.cmake`, and settings for a CMake project |
| [`[workspace]`](#workspace) | Several packages in one repository |

## General rules

- If you misspell a key, `mud` stops and names the line.
- Paths start at the folder of `mud.toml`, use `/` on every system and stay inside the project. Only a library's `path` and `[cmake] toolchain` may lead outside. `toolchain`, and the `path` of compiled files, may start with an environment variable: `$env{NAME}`.
- A definition is `"NAME"` or `"NAME=VALUE"`. CMake's `$<...>` doesn't work here; use [`build.cmake`](build-cmake.md) for that.

## `[package]`

Every project needs this table. Only the root of a [workspace](workspaces.md) can do without.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | required | Lower-case letters, digits, `_` and `-`. Starts with a letter, at most 64 characters |
| `version` | string | required | `MAJOR.MINOR.PATCH`, with an optional `-prerelease` |
| `cpp` | integer | `20` | C++ version: `11`, `14`, `17`, `20`, `23` or `26` |
| `c` | integer | the compiler's | C version: `99`, `11`, `17` or `23` |
| `description`, `license`, `repository` | string | | For people to read. `mud` doesn't use them |
| `authors` | array of strings | | The same |

- Your libraries are compiled with the same `cpp`, unless their entry sets another.
- In a [CMake project](adopting.md), your CMake files choose the C++ version if you leave `cpp` out. Its libraries are then compiled as C++20.
- A library can't have the name of a library it uses, or one that CMake keeps for itself: `all`, `clean`, `edit_cache`, `help`, `install`, `preinstall`, `rebuild_cache`, `test`.

## `[build]`

These settings are for your own code. Only the last two are for your libraries too.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `defines` | array of strings | `[]` | Definitions |
| `links` | array of strings | `[]` | [Libraries of the system](#libraries-of-the-system), for all your programs and tests |
| `flags` | array of strings | `[]` | Compiler flags, each in quotes of its own. They come after those of `mud` |
| `warnings` | string | `"default"` | `"none"`, `"default"` or `"all"` |
| `warnings-as-errors` | boolean | `false` | Stop on a warning |
| `msvc-runtime` | string | `"dll"` | [The C++ runtime](cross-platform.md#programs-that-need-no-visual-c-redistributable) on Windows: `"dll"` (`/MD`) or `"static"` (`/MT`) |
| `debug-dependencies` | boolean | `false` | Compile your libraries for debugging in dev builds, so that you can [step into them](library-settings.md#debug-a-library) |

`warnings` stands for these compiler flags:

| Setting | GCC and Clang | MSVC and `clang-cl` |
|---|---|---|
| `"none"` | `-w` | `/w` |
| `"default"` | `-Wall -Wextra` | `/W3` |
| `"all"` | `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` | `/W4` |
| `warnings-as-errors` | `-Werror` | `/WX` |

With MSVC and `clang-cl`, your code also gets what other compilers do by themselves:

| Setting | What it does | To undo it, under `[build.windows]` |
|---|---|---|
| `/utf-8` | Your files are read as UTF-8 | `flags = ["/source-charset:.1252", "/execution-charset:.1252"]` |
| `/Zc:__cplusplus` | `__cplusplus` is the C++ version you chose | `flags = ["/Zc:__cplusplus-"]` |
| `_CRT_SECURE_NO_WARNINGS` | No warning about `fopen` or `strcpy` | `flags = ["/U_CRT_SECURE_NO_WARNINGS"]` |

`mud` 0.1.1 has none of these three, and refuses `links` and `flags`.

## `[lib]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `type` | string | `"static"`, or `"header-only"` without sources | `"static"`, `"shared"` or `"header-only"` |
| `sources` | array of [patterns](#source-patterns) | Everything in `src/` but `main` files and `src/bin/` | Files to compile. `[]` makes the library header-only |
| `include` | array of strings | `["include"]` | Public header folders |
| `private-include` | array of strings | `[]` | Header folders that only the library itself needs. Who uses it doesn't get them |
| `defines` | array of strings | `[]` | Definitions for the library and whoever uses it |
| `links` | array of strings | `[]` | [Libraries of the system](#libraries-of-the-system) for the library and whoever uses it |

```toml
[lib]
sources = ["core/**/*.cpp"]
include = ["headers"]
```

On Windows a shared library exports nothing by itself. Mark the functions in your code, or set `WINDOWS_EXPORT_ALL_SYMBOLS` in [`build.cmake`](build-cmake.md). When another project uses your library, it is built as a static one.

## `[[bin]]`

A program. Repeat the table for each one. Once you list one, `mud` no longer looks for programs in `src/`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | required | The program's name: letters, digits, `_` and `-` |
| `main` | string | required | The file with `main()`. With a pattern such as `"tools/*.cpp"`, each file is a program named after itself, and there is no `name` |
| `sources` | array of [patterns](#source-patterns) | `[]` | More files, for this program only |
| `include` | array of strings | `[]` | More header folders, for this program only |
| `defines`, `links` | array of strings | `[]` | Definitions and [libraries of the system](#libraries-of-the-system), for this program only |
| `files` | array of strings | `[]` | Files and folders that the program needs [beside it](#files-beside-the-program) |
| `gui` | boolean | `false` | [A program with windows](#a-program-with-windows) |

```toml
[[bin]]
name = "calc-cli"
main = "apps/cli.cpp"
sources = ["apps/format.cpp"]
```

### Files beside the program

```toml
[[bin]]
name = "game"
main = "src/main.cpp"
files = ["assets", "config/keys.conf"]
```

After each build, the folder `assets` and the file `keys.conf` are beside your program. [Files your program opens](new-project.md#files-your-program-opens) shows how it finds them.

- A file that you edit is copied again. One that only your program has changed stays as it is.
- Hidden files in a folder, such as `.DS_Store`, are left out.
- All your programs are in one folder, so two things can't have the same name there.
- [`mud install`](ship.md) takes the files along.

### A program with windows

```toml
[[bin]]
name = "Game"
main = "src/main.cpp"
gui = true

[bin.macos]
files = ["art/game.icns"]
```

| On | You get |
|---|---|
| Windows | A program that opens no console. Your `main()` works as before, and so does a `WinMain()` |
| macOS | An application, `Game.app`. The `.icns` file in `files` is its icon |
| Linux | A program like any other |

For an icon on Windows, put the `.ico` file beside your source, with a file `src/icon.rc` that has this line:

```text
1 ICON "game.ico"
```

On Windows, what such a program prints isn't shown in a terminal. [`build.cmake`](build-cmake.md#change-the-mac-application) can change everything else about the Mac application.

`mud` 0.1.1 and older refuse `files`, `gui` and a `name` with capitals.

## `[[test]]`

A test, with the same keys as `[[bin]]` except `files` and `gui`. Once you list one, `mud` no longer looks for tests in `tests/`.

```toml
[[test]]
name = "tokens"
main = "checks/tokens.cpp"
args = ["--file", "small.txt"]
folder = "checks/data"

[[test]]
name = "spec"
script = ["python3", "checks/spec.py", "{bin.calc-cli}"]
```

A test has three keys more:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `args` | array of strings | `[]` | What the test is started with |
| `folder` | string | the project's folder | Where the test runs |
| `script` | array of strings | | A command that is the test, one word each, in place of `main`. The first is a program on your `PATH`, or a file of the project if it has a `/`, such as `./check.sh` |

- `{bin.calc-cli}` stands for the path of your program `calc-cli`, in `args` and in `script`.
- `python3` is the Python you have installed, on Windows too, where it has another name.
- A test with a `script` has only `name` and `folder` besides. `mud` still looks for other tests in `tests/`.

`mud` 0.1.1 and older refuse these three keys, `include` here and `private-include`, and take no pattern in `main`.

## What `#include` finds

| | Looks in |
|---|---|
| `#include "x.h"` | The folder of the file, `src/`, in a test also `tests/`, and then where `<x.h>` looks |
| `#include <x.h>` | Your `include` folders, your libraries, the system |

So a `src/signal.h` of yours doesn't take the place of the system's `<signal.h>`.

If you write `<...>` for a header in `src/`, your project still builds, but without this protection. `mud` tells you:

```
warning: src/app.cpp:3 includes `<util.h>`, which is this project's own `src/util.h`: write `"util.h"`; the same in 2 more places
```

To keep the `<...>`, name the folder: `include = ["src"]` for a program or a test, `private-include = ["src"]` for the library.

With Visual C++ and `clang-cl`, both forms always look in `src/`. Don't name a header there like one of the system. In `mud` 0.1.1 and older it was so everywhere.

## Files to fill in

```c
// src/version.h.in
#define VERSION "@PROJECT_VERSION@"
#define COMMIT "@GIT_COMMIT@"
```

Your code includes `version.h`. `mud` writes it in the build folder, with these names filled in:

| Name | Becomes |
|---|---|
| `@PROJECT_NAME@` | The name in `[package]` |
| `@PROJECT_VERSION@`, `@PROJECT_VERSION_MAJOR@`, `_MINOR`, `_PATCH` | The version without what comes after a `-`, and its parts. `@game_VERSION@` with your project's name works too |
| `@MUD_PACKAGE_VERSION@` | The version as you wrote it |
| `@GIT_COMMIT@` | The commit that is checked out, or `unknown` outside git |
| `@CMAKE_SYSTEM_NAME@` and other `CMAKE_` names | CMake's own variables |
| `@GREETING@` | What `options = { GREETING = "Hi" }` under [`[cmake]`](#cmake) says |

- It works for headers and source files in `src/`, in your `include` folders and beside your sources. `src/version.cpp.in` is compiled like any other file.
- The commit is looked up again in each build.
- If `version.h` is there already, `mud` leaves both alone. So it does with a file that [`build.cmake`](build-cmake.md#generate-a-source-file) names.
- A file with `#cmakedefine` needs a check of the system, which only [`build.cmake`](build-cmake.md#generate-a-source-file) can make. `mud` tells you so.

`mud` 0.1.1 and older don't fill in files.

## For one system only

Add `windows`, `macos`, `linux` or `unix` to the name of a table. `unix` is every system but Windows.

```toml
[lib]
sources = ["src/*.cpp"]

[lib.windows]
sources = ["src/*_win32.cpp"]
links = ["ws2_32"]

[build.unix]
flags = ["-fvisibility=hidden"]
```

| Table | Can have |
|---|---|
| `[build.windows]` | `defines`, `links`, `flags` |
| `[lib.windows]`, `[bin.windows]`, `[test.windows]` | `sources`, `defines`, `links`. `[bin.windows]` also [`files`](#files-beside-the-program) |

They are added to what the table itself says. A file that is named for one system is left out on the others, even if `src/*.cpp` matches it. `[bin.windows]` is for the `[[bin]]` above it.

`mud` 0.1.1 and older refuse these tables.

### Libraries of the system

In `links` you name what belongs to the system. Your other libraries go into `[dependencies]`, and are linked by themselves.

| Write | For |
|---|---|
| `"ws2_32"`, `"m"` | The library with this name |
| `"-framework Cocoa"` | One of Apple's frameworks |
| `"Threads"`, `"OpenGL"`, `"OpenMP"`, `"X11"` | What this system has for it |

### Source files

| Files | Compiled |
|---|---|
| `.cpp`, `.cc`, `.cxx`, `.c++`, `.c` | Everywhere |
| `.m`, `.mm` | On macOS |
| `.S` | On every system but Windows |
| `.asm` | On Windows, with Microsoft's assembler |
| `.rc`, `.manifest` | On Windows. They become part of your programs |

`mud` 0.1.1 and older compile only the first row.

### Source patterns

In `sources` you can write a path or a pattern:

| In a pattern | Stands for |
|---|---|
| `*` | Any characters within one file or folder name |
| `?` | One character |
| `**` | Any number of folders, as in `src/**/*.cpp` |
| `!` at the start | Leaves out the files that match |

```toml
[lib]
sources = ["src/**/*.cpp", "!src/**/*_bench.cpp"]
```

Only [source files](#source-files) match. A pattern that matches no file is an error. If `[lib]` only leaves files out, as in `sources = ["!src/old/**"]`, it keeps all others in `src/`. `mud` 0.1.1 and older can't leave files out.

## `[dependencies]`

The libraries you use. Those in `[dev-dependencies]` are linked with your tests only.

### Where a library comes from

Write a version, or a table that says where the source is:

```toml
[dependencies]
fmt   = "12.2.1"
zlib  = "*"
mylib = { git = "https://example.com/mylib.git", tag = "v1.2" }
other = { url = "https://example.com/other-1.0.tar.gz", sha256 = "<64 hexadecimal characters>" }
near  = { path = "../near" }
```

| Key | Type | Meaning |
|---|---|---|
| `version` | string | From the index: this version, or a newer one if [another library needs it](dependencies.md#choose-a-version). `"*"` is the newest. `fmt = "12.2.1"` is short for `fmt = { version = "12.2.1" }` |
| `git` | string | A git repository. Without `tag`, `branch` or `rev`, its default branch |
| `tag`, `branch`, `rev` | string | With `git`, one of these. `rev` is a full 40-character commit |
| `url` | string | A zip or tar archive |
| `sha256` | string | Required with `url` |
| `path` | string | A folder on your machine |

A table with none of these is a library of the index, at any version. Don't put a password into a URL: see [Private repositories](dependencies.md#private-repositories).

### Settings

[Change how a library is built](library-settings.md) explains the common ones. A library of the index already has the settings it needs, and yours are added to them.

| Key | Type | Meaning | Example |
|---|---|---|---|
| `profiles` | array of strings | Which [builds](library-settings.md#only-in-dev-builds) have this library, `"dev"` or `"release"`. Default: both | `profiles = ["dev"]` |
| `systems` | array of strings | Which [systems](cross-platform.md#a-library-on-one-system-only) have this library: `"windows"`, `"macos"`, `"linux"`, or `"unix"` for all but Windows. Default: all | `systems = ["linux"]` |
| `options` | table | The library's CMake options. `{ unset = true }` removes one that the index sets | `options = { PNG_FRAMEWORK = false }` |
| `targets` | array of strings | The CMake targets to link. Default: the only one, or the one named after the library | `targets = ["absl::strings"]` |
| `cpp` | integer | Compile this library as another C++ version | `cpp = 17` |
| `subdir` | string | The folder that holds its `CMakeLists.txt` | `subdir = "build/cmake"` |
| `submodules` | array of strings, or `true` | Git submodules to download: these, or all of them | `submodules = ["third_party/proto"]` |
| `deps` | array of strings | Other libraries it needs, when `mud` doesn't notice | `deps = ["openblas"]` |
| `trim` | boolean | `false` also builds its tests, examples and tools | `trim = false` |
| `find` | array of strings | More names that `find_package` calls it by | `find = ["glfw3"]` |
| `module-only` | array of strings | Names for which CMake's own Find module is used | `module-only = ["ZLIB"]` |
| `components` | array of strings | Components to ask its CMake package for | `components = ["System", "Window"]` |
| `aliases` | table | More target names for it: alias to target | `aliases = { zlibstatic = "ZLIB::ZLIB" }` |
| `find-variables` | table | CMake variables to set before it is looked up | `find-variables = { ZLIB_USE_STATIC_LIBS = true }` |
| `vendor` | table of tables | Sources for what it downloads itself with `FetchContent` | `vendor = { imgui = { git = "...", rev = "..." } }` |
| `build` | string | `"cmake"` (default), `"sources"`, `"autotools"`, `"meson"` or `"commands"` | `build = "autotools"` |
| `sources`, `commands` | table | The [recipe](recipes.md) for `build` | |
| `windows`, `macos`, `linux`, `unix` | table | Settings for that system only: any of these but `find`, `profiles` and `systems` | [Different library settings](cross-platform.md#different-library-settings) |

`mud` 0.1.1 and older don't know `profiles`, `systems` and `unix`, and refuse the file. `profiles` and `systems` don't work in `[overrides]` or in the table for one system.

`mud` sets these CMake options for every library, and you can change them in `options`: `BUILD_SHARED_LIBS=OFF`, `BUILD_TESTING=OFF`, `CMAKE_INSTALL_INCLUDEDIR=include`, `CMAKE_INSTALL_LIBDIR=lib`, `CMAKE_POLICY_VERSION_MINIMUM=3.5`, `CMAKE_EXPORT_NO_PACKAGE_REGISTRY=ON`, `CMAKE_EXPORT_PACKAGE_REGISTRY=OFF`, `CPM_USE_LOCAL_PACKAGES=ON`, `FETCHCONTENT_FULLY_DISCONNECTED=ON`.

You can't set these, because `mud` needs them: `CMAKE_INSTALL_PREFIX`, `CMAKE_TOOLCHAIN_FILE`, `CMAKE_BUILD_TYPE`, `CMAKE_PREFIX_PATH`, `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_MAKE_PROGRAM`, `MUD_HOOK_DIR` and names that start with `FETCHCONTENT_SOURCE_DIR_`.

### Libraries that `mud` does not build

These are [already on your machine](from-machine.md), installed or as compiled files. That page has an example of each. `mud` 0.1.1 and older refuse these keys.

An installed library has `from-machine = true`. If the index doesn't know it, add one of these:

| Key | Type | Meaning |
|---|---|---|
| `find` | array of strings | Names for `find_package`. The first one that your machine has is used |
| `pkg-config` | array of strings | pkg-config modules, all of them |
| `libs` | array of strings | Names of installed libraries, as for the linker. What belongs to the system goes into [`links`](#libraries-of-the-system) instead |

A CMake package can also have `components`, `targets` and `find-variables`, as [above](#settings). Without `targets`, those of the `components` are linked, or the one named after the library.

Compiled files have a `path`, the folder they are in:

| Key | Type | Meaning |
|---|---|---|
| `libs` | array of strings | Files to link: `.a`, `.so`, `.dylib`, `.lib` or `.framework`. A `.dll` is copied beside your programs |
| `debug-libs` | array of strings | The same for dev builds, if they need other files |
| `include` | array of strings | Folders with headers. Default: `include`, if there is one |

- `windows`, `macos`, `linux` and `unix` hold these keys for one system, except `find` and `find-variables`. If a library has only such tables, it is left out on the other systems.
- `profiles` and `systems` work as for other libraries. `options` and the other settings don't, because `mud` doesn't build the library. It can't be in `[overrides]` either.
- In `build.cmake`, the library is the target `mud::<name>`.

## `[overrides]`

Changes a [library that another one brings](library-settings.md#change-a-library-that-another-one-brings). The entries look like those in `[dependencies]`. A library can be in one of the two, not in both. The `[overrides]` of a library you use don't count, only your own.

```toml
[overrides]
zlib = { git = "https://github.com/me/zlib", branch = "fix" }
libpng = { options = { PNG_TOOLS = false } }
```

## `[cmake]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `options` | table | `{}` | CMake variables for your project, which [`build.cmake`](build-cmake.md#pass-a-setting-from-mudtoml) can read |
| `script` | string | `"build.cmake"`, if it exists | The file with your own CMake |
| `root` | string | | The `CMakeLists.txt` of your [CMake project](adopting.md) |
| `toolchain` | string | | A CMake toolchain file, to [build for another system](cross-compile.md) or for [vcpkg or Conan](cmake-projects.md#vcpkg-and-conan): a path, or `$env{NAME}/...` |

These say what your own CMake may take from your machine, in [`build.cmake`](build-cmake.md#look-something-up-on-your-machine) or in the `CMakeLists.txt` of a [CMake project](adopting.md). You don't need them for a library in `[dependencies]`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `from-machine` | array of strings | `[]` | Packages to take from the machine, by the names your CMake files use. `"Qt6*"` means every name that starts so, and `["*"]` everything that isn't in `[dependencies]`. The build is then not isolated |
| `pkg-config-from-machine` | array of strings | `[]` | The same for pkg-config modules |
| `variables-from-machine` | array of strings | `[]` | The same for `find_library`, `find_path`, `find_file` and `find_program`, by the variable they set |
| `environment` | array of strings | `[]` | Environment variables that your build may see |
| `conventions` | boolean | `false` | Only with `root`: also look for programs and tests in [`src/` and `tests/`](new-project.md#where-files-go) |

```toml
[cmake]
root = "CMakeLists.txt"
options = { VIEWER_BUILD_DOCS = false }
from-machine = ["OpenSSL", "Qt6*"]
```

CMake has switches for things that `mud.toml` has no key for. You can set them in `options`, without a `build.cmake`:

| Option | What it does |
|---|---|
| `CMAKE_INTERPROCEDURAL_OPTIMIZATION = true` | Link-time optimisation |
| `CMAKE_UNITY_BUILD = true` | Compiles several files as one, which can be faster |
| `CMAKE_CXX_FLAGS = "-fno-rtti"`, `CMAKE_C_FLAGS` | Flags for your C++ files only, or your C files only. On Windows, write `/EHsc` in front of the C++ ones |
| `CMAKE_CXX_VISIBILITY_PRESET = "hidden"` | A shared library exports only what you mark |

You can't let variables such as `PATH`, `CC`, `CFLAGS` or names that end in `_ROOT` through with `environment`, because they change which compiler and libraries are found.

## `[workspace]`

Makes this folder the root of a [workspace](workspaces.md).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `members` | array of strings | required | Folders with a `mud.toml`. `*` and `?` match within one part of the path |
| `exclude` | array of strings | `[]` | Folders to leave out |

If the file has no `[package]`, only `[workspace]` and `[overrides]` can be in it.

## Reserved names

`features`, `default-features` and `[profile.*]` don't exist yet. `mud` stops with `is not supported yet`.
