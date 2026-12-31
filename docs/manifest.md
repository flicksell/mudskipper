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
| [`[build]`](#build) | Warnings and definitions for your code |
| [`[lib]`](#lib), [`[[bin]]`](#bin), [`[[test]]`](#test) | Your library, programs and tests, if your folders have [other names](new-project.md#your-own-folder-names) |
| [`[dependencies]`](#dependencies), `[dev-dependencies]` | The libraries you use |
| [`[overrides]`](#overrides) | Changes to libraries that other libraries bring |
| [`[cmake]`](#cmake) | Options for `build.cmake`, and settings for a CMake project |
| [`[workspace]`](#workspace) | Several packages in one repository |

## General rules

- If you misspell a key, `mud` stops and names the line.
- Paths start at the folder of `mud.toml`, use `/` on every system and stay inside the project. Only a library's `path` and `[cmake] toolchain` may lead outside.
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

## `[lib]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `type` | string | `"static"`, or `"header-only"` without sources | `"static"`, `"shared"` or `"header-only"` |
| `sources` | array of [patterns](#source-patterns) | Everything in `src/` but `main` files and `src/bin/` | Files to compile. `[]` makes the library header-only |
| `include` | array of strings | `["include"]` | Public header folders |
| `defines` | array of strings | `[]` | Definitions for the library and whoever uses it |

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
| `name` | string | required | The program's name, written like `package.name` |
| `main` | string | required | The file with `main()` |
| `sources` | array of [patterns](#source-patterns) | `[]` | More files, for this program only |

```toml
[[bin]]
name = "calc-cli"
main = "apps/cli.cpp"
sources = ["apps/format.cpp"]
```

## `[[test]]`

A test, with the same keys as `[[bin]]`. Once you list one, `mud` no longer looks for tests in `tests/`.

```toml
[[test]]
name = "arith"
main = "checks/arith.cpp"
```

### Source patterns

In `sources` you can write a path or a pattern:

| In a pattern | Stands for |
|---|---|
| `*` | Any characters within one file or folder name |
| `?` | One character |
| `**` | Any number of folders, as in `src/**/*.cpp` |

Only source files match: `.cpp`, `.cc`, `.cxx`, `.c++` and `.c`. A pattern that matches no file is an error. You can't exclude files.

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
| `linux`, `macos`, `windows` | table | Settings for that system only: any of these but `find` | [Cross-platform settings](cross-platform.md) |

`mud` 0.1.1 and older don't know `profiles` and refuse the file. It doesn't work in `[overrides]` or in the table for one system.

`mud` sets these CMake options for every library, and you can change them in `options`: `BUILD_SHARED_LIBS=OFF`, `BUILD_TESTING=OFF`, `CMAKE_INSTALL_INCLUDEDIR=include`, `CMAKE_INSTALL_LIBDIR=lib`, `CMAKE_POLICY_VERSION_MINIMUM=3.5`, `CMAKE_EXPORT_NO_PACKAGE_REGISTRY=ON`, `CMAKE_EXPORT_PACKAGE_REGISTRY=OFF`, `CPM_USE_LOCAL_PACKAGES=ON`, `FETCHCONTENT_FULLY_DISCONNECTED=ON`.

You can't set these, because `mud` needs them: `CMAKE_INSTALL_PREFIX`, `CMAKE_TOOLCHAIN_FILE`, `CMAKE_BUILD_TYPE`, `CMAKE_PREFIX_PATH`, `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_MAKE_PROGRAM`, `MUD_HOOK_DIR` and names that start with `FETCHCONTENT_SOURCE_DIR_`.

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

These are for a project with `root`:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `from-machine` | array of strings | `[]` | Packages to take from the machine, by the names your CMake files use. `"Qt6*"` means every name that starts so, and `["*"]` everything that isn't in `[dependencies]` |
| `pkg-config-from-machine` | array of strings | `[]` | The same for pkg-config modules |
| `variables-from-machine` | array of strings | `[]` | The same for `find_library`, `find_path`, `find_file` and `find_program`, by the variable they set |
| `environment` | array of strings | `[]` | Environment variables that your build may see |
| `conventions` | boolean | `false` | Also look for programs and tests in [`src/` and `tests/`](new-project.md#where-files-go) |

```toml
[cmake]
root = "CMakeLists.txt"
options = { VIEWER_BUILD_DOCS = false }
from-machine = ["OpenSSL", "Qt6*"]
```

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
