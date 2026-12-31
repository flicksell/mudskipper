# Manifest reference (`mud.toml`)

`mud.toml` describes a project and sits at its root. This page lists every table and key.

| Table | Holds |
|---|---|
| [`[package]`](#package) | Name, version, language standards |
| [`[build]`](#build) | Warnings and definitions for this package's code |
| [`[lib]`](#lib), [`[[bin]]`](#bin), [`[[test]]`](#test) | Targets, when the [folder layout](new-project.md#where-files-go) does not say enough |
| [`[dependencies]`](#dependencies), `[dev-dependencies]` | Libraries, also [those that `mud` does not build](#libraries-that-mud-does-not-build) |
| [`[overrides]`](#overrides) | Changes to libraries that other libraries bring |
| [`[cmake]`](#cmake) | CMake options, custom CMake, existing CMake projects |
| [`[workspace]`](#workspace) | Several packages in one build |

A complete example is [at the end](#example).

## General rules

- An unknown table or key, or a value of the wrong type, is an error that names the line. `mud` exits with 2.
- Paths are relative to the folder of `mud.toml`, use `/` on every system, and stay inside the project. A dependency's `path` and `[cmake] toolchain` may lead outside it. The `path` of a prebuilt library and `toolchain` may start with an environment variable, as `$env{NAME}`.
- The sequence `$<`, which CMake reads as a generator expression, is an error in paths, definitions and target names. Use `build.cmake` for those.
- A definition is `"NAME"` or `"NAME=VALUE"`. The value reaches the compiler as you wrote it. A line break, `$(NAME)` and a `\` at the end are errors.

## `[package]`

Required, except at the root of a workspace.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | required | Lower-case letters, digits, `_` and `-`, starting with a letter, at most 64 |
| `version` | string | required | `MAJOR.MINOR.PATCH`, with an optional `-prerelease` |
| `cpp` | integer | `20` | C++ standard: `11`, `14`, `17`, `20`, `23` or `26` |
| `c` | integer | the compiler's | C standard: `99`, `11`, `17` or `23` |
| `description` | string | | Not used by the build |
| `license` | string | | Not used by the build |
| `authors` | array of strings | | Not used by the build |
| `repository` | string | | Not used by the build |

```toml
[package]
name = "game"
version = "0.1.0"
cpp = 23
```

- Libraries are built with the same `cpp`, unless their entry sets another.
- In a project with `[cmake] root`, leaving `cpp` out keeps the standard that the project's CMake files choose. Its libraries are then built with 20.
- A library cannot have a name that CMake reserves (`all`, `clean`, `edit_cache`, `help`, `install`, `preinstall`, `rebuild_cache`, `test`) or the name of one of its dependencies.

## `[build]`

Applies to the code of this package only, but for the last two keys.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `defines` | array of strings | `[]` | Definitions |
| `links` | array of strings | `[]` | [System libraries](#system-libraries), for every program and test |
| `flags` | array of strings | `[]` | Compiler flags, one in each entry, added after those of `mud` |
| `warnings` | string | `"default"` | `"none"`, `"default"` or `"all"` |
| `warnings-as-errors` | boolean | `false` | Stop on a warning |
| `msvc-runtime` | string | `"dll"` | `"dll"` (`/MD`) or `"static"` (`/MT`), for this package and every library. Windows with MSVC or `clang-cl` only |
| `debug-dependencies` | boolean | `false` | Build every library for debugging, with debug information and without optimisation, to step into it in a debugger. Only in the `dev` profile. The libraries are then slow, and their folders several times larger |

```toml
[build]
warnings = "all"
warnings-as-errors = true
defines = ["GAME_TRACE=1"]

[build.unix]
flags = ["-Wno-unused-parameter"]
```

`flags` are for your code. Libraries never get them. Compilers have different flags, so write them [for one system](#for-one-system-only). To give flags to C++ files only, or to turn on link-time optimisation, see [CMake's own settings](#cmakes-own-settings).

The flags `mud` passes:

| Setting | GCC and Clang | MSVC and `clang-cl` |
|---|---|---|
| `"none"` | `-w` | `/w` |
| `"default"` | `-Wall -Wextra` | `/W3` |
| `"all"` | `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` | `/W4` |
| `warnings-as-errors` | `-Werror` | `/WX` |

With MSVC and `clang-cl`, your code also gets three things that other compilers do by themselves:

| | Why | To go back |
|---|---|---|
| `/utf-8` | Your source files are UTF-8 on every machine | `flags = ["/source-charset:.1252", "/execution-charset:.1252"]` |
| `/Zc:__cplusplus` | `__cplusplus` tells the standard you chose, not `199711L` | `flags = ["/Zc:__cplusplus-"]` |
| `_CRT_SECURE_NO_WARNINGS` | No warning for `fopen` or `strcpy` | `flags = ["/U_CRT_SECURE_NO_WARNINGS"]` |

Write such a line under `[build.windows]`. (From the version after 0.1.1.)

## `[lib]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `type` | string | `"static"`, or `"header-only"` without sources | `"static"`, `"shared"` or `"header-only"` |
| `sources` | array of [patterns](#source-patterns) | Every source file under `src/` that belongs to no program or test | Files to compile. `[]` makes the library header-only |
| `include` | array of strings | `["include"]` | Public header folders |
| `defines` | array of strings | `[]` | Definitions for this library and for whoever uses it |
| `links` | array of strings | `[]` | [System libraries](#system-libraries) for this library and for whoever uses it |

```toml
[lib]
sources = ["core/**/*.cpp"]
include = ["headers"]
```

`src/main.*` and everything in `src/bin/` stay out of the default sources. A shared library is built static when another project uses it as a dependency. On Windows a shared library exports no symbols by itself: mark them in the code, or set `WINDOWS_EXPORT_ALL_SYMBOLS` in `build.cmake`.

## `[[bin]]`

A program. Repeat the table for each one. With any `[[bin]]`, programs are no longer looked for in `src/main.*` and `src/bin/`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | required | The program's name, under the rules of `package.name` |
| `main` | string | required | The file with `main()` |
| `sources` | array of [patterns](#source-patterns) | `[]` | More files, for this program only |
| `defines` | array of strings | `[]` | Definitions for this program only |
| `links` | array of strings | `[]` | [System libraries](#system-libraries) for this program only |

```toml
[[bin]]
name = "calc-cli"
main = "apps/cli.cpp"
sources = ["apps/format.cpp"]
```

## `[[test]]`

A test: a program that passes when it returns 0. It has the keys of `[[bin]]`. With any `[[test]]`, tests are no longer looked for in `tests/`.

```toml
[[test]]
name = "arith"
main = "checks/arith.cpp"
```

## For one system only

Add `.windows`, `.macos`, `.linux` or `.unix` to a table. `unix` is every system but Windows.

```toml
[lib]
sources = ["src/*.cpp"]

[lib.windows]
sources = ["src/*_win32.cpp"]
defines = ["NOMINMAX"]
links = ["ws2_32"]

[lib.unix]
sources = ["src/*_posix.cpp"]

[build.macos]
links = ["-framework Cocoa"]
```

- A file that such a table names is left out on the other systems, also when `src/*.cpp` matches it.
- `[build.windows]` takes `defines`, `links` and `flags`. `[lib.windows]`, `[bin.windows]` and `[test.windows]` take `sources`, `defines` and `links`. What they say is added to the table without the ending.
- `[bin.windows]` belongs to the `[[bin]]` above it.
- For a library on some systems only, use [`systems`](#settings).

These tables, `links`, `flags`, and `defines` in `[[bin]]` and `[[test]]` came after `mud` 0.1.1, which refuses a file with one.

### System libraries

`links` names what is part of the system:

| Write | For |
|---|---|
| `"ws2_32"`, `"m"`, `"asound"` | The library of that name |
| `"-framework Cocoa"` | A framework of macOS |
| `"Threads"`, `"OpenGL"`, `"OpenMP"`, `"X11"` | Whatever this system has for it. On Linux, [install it](platforms.md#packages-for-programs-with-windows) first |

Libraries in `[dependencies]` are linked by themselves. Do not name them here.

### Source files

| Ending | Compiled |
|---|---|
| `.cpp`, `.cc`, `.cxx`, `.c++`, `.c` | Everywhere |
| `.m`, `.mm` | On macOS |
| `.S` | On every system but Windows |
| `.asm` | On Windows, by Microsoft's assembler |
| `.rc`, `.manifest` | On Windows. They go into your programs |

Put such a file where your other sources are. The systems that have no use for it pass it over. `mud` 0.1.1 knows the first row only.

### Source patterns

An entry of `sources` is a path or a pattern:

| In a pattern | Stands for |
|---|---|
| `*` | Any characters within one file or folder name |
| `?` | One character |
| `**` | Any number of folders. It is a whole part of the path, as in `src/**/*.cpp` |

There are no exclusions, braces or character sets. Only [source files](#source-files) match. An entry that matches no file is an error.

## `[dependencies]`

`[dependencies]` are linked by the library, every program and every test. `[dev-dependencies]` have the same form and are linked by tests only. A name can be in one of the two.

### Sources

An entry is a version, or a table with a source and settings:

```toml
[dependencies]
fmt   = "12.2.1"
zlib  = "*"
curl  = { version = "8.24.0", options = { CURL_ENABLE_SSL = false } }
mylib = { git = "https://example.com/mylib.git", tag = "v1.2" }
other = { url = "https://example.com/other-1.0.tar.gz", sha256 = "<64 hexadecimal characters>" }
near  = { path = "../near" }
```

| Key | Type | Meaning |
|---|---|---|
| `version` | string | From the index, at this version, or a higher one when [something else needs it](dependencies.md#which-version-you-get); `"*"` is the newest. `fmt = "12.2.1"` is short for `fmt = { version = "12.2.1" }` |
| `git` | string | A git repository. Without `tag`, `branch` or `rev`, its default branch |
| `tag`, `branch`, `rev` | string | At most one, with `git`. `rev` is a full 40-character commit |
| `url` | string | An archive: zip, or tar plain or compressed with gzip, bzip2, xz or zstd |
| `sha256` | string | Required with `url` |
| `path` | string | A folder on this machine. It may lie outside the project |

- An entry has one of `version`, `git`, `url`, `path` and [`from-machine`](#libraries-that-mud-does-not-build). A table with none of them is a library of the index, at any version.
- A name has lower-case letters, digits and `_ . + -`, and starts with a letter or digit.
- A URL with a password or token is an error. See [Private repositories](dependencies.md#private-repositories).

### Settings

All optional, with any source. For a library of the index they are laid over the index entry: `options`, `aliases`, `find-variables` and `vendor` are merged key by key, and any other setting replaces the entry's.

| Key | Type | Meaning | Example |
|---|---|---|---|
| `options` | table | The library's CMake options. `{ unset = true }` removes one that a lower layer sets | `options = { PNG_FRAMEWORK = false }` |
| `targets` | array of strings | The CMake targets to link | `targets = ["absl::strings"]` |
| `cpp` | integer | Build this library with another C++ standard | `cpp = 17` |
| `subdir` | string | The folder that holds its `CMakeLists.txt` | `subdir = "build/cmake"` |
| `submodules` | array of strings, or `true` | Git submodules to fetch: these paths, or all. Default: none | `submodules = ["third_party/proto"]` |
| `deps` | array of strings | Packages its CMake build needs and `mud` does not notice | `deps = ["openblas"]` |
| `trim` | boolean | `false` keeps its shared build and its own tests, examples, docs and tools. Default: `true` | `trim = false` |
| `find` | array of strings | More names that `find_package` calls it by | `find = ["glfw3"]` |
| `module-only` | array of strings | Those of its names that CMake's own Find module answers | `module-only = ["ZLIB"]` |
| `components` | array of strings | Components to ask for when its package defines no target without | `components = ["System", "Window"]` |
| `aliases` | table | More target names for it: alias to target | `aliases = { zlibstatic = "ZLIB::ZLIB" }` |
| `find-variables` | table | CMake variables to set before it is looked up | `find-variables = { ZLIB_USE_STATIC_LIBS = true }` |
| `vendor` | table of tables | Pinned sources for `FetchContent` requests it builds itself: `{ git, rev }` or `{ url, sha256 }` | `vendor = { imgui = { git = "...", rev = "..." } }` |
| `build` | string | `"cmake"` (default), `"sources"`, `"autotools"`, `"meson"` or `"commands"` | `build = "autotools"` |
| `sources`, `commands` | table | The recipe for `build`, below | |
| `linux`, `macos`, `windows` | table | Settings for that system only: any key of this table but `find` | [Cross-platform settings](cross-platform.md) |

Two more keys belong to the entry, not to the library, and work with any source:

| Key | Type | Meaning | Example |
|---|---|---|---|
| `profiles` | array of strings | The [builds](new-project.md#dev-and-release) that have this library: `"dev"` for `mud build`, `"release"` for `mud build --release`. Default: both. See [Only in dev builds](dependencies.md#only-in-dev-builds) | `profiles = ["dev"]` |

| `systems` | array of strings | The systems that have this library: `"windows"`, `"macos"`, `"linux"`, or `"unix"` for all but Windows. Default: all. See [Only on one system](cross-platform.md#a-library-for-one-system-only) | `systems = ["linux"]` |

They cannot be empty, and have no place in `[overrides]` or in the table of one system. `mud` 0.1.1 and older do not know them and refuse the file.

Without `targets`, `mud` links the only library target of the package or, of several, the one named after it (`fmt::fmt`, `zstd::libzstd_static`).

These options are set for every library, and `options` can change them: `BUILD_SHARED_LIBS=OFF`, `BUILD_TESTING=OFF`, `CMAKE_INSTALL_INCLUDEDIR=include`, `CMAKE_INSTALL_LIBDIR=lib`, `CMAKE_POLICY_VERSION_MINIMUM=3.5`, `CMAKE_EXPORT_NO_PACKAGE_REGISTRY=ON`, `CMAKE_EXPORT_PACKAGE_REGISTRY=OFF`, `CPM_USE_LOCAL_PACKAGES=ON`, `FETCHCONTENT_FULLY_DISCONNECTED=ON`. These belong to `mud` and cannot be set: `CMAKE_INSTALL_PREFIX`, `CMAKE_TOOLCHAIN_FILE`, `CMAKE_BUILD_TYPE`, `CMAKE_PREFIX_PATH`, `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_MAKE_PROGRAM`, `MUD_HOOK_DIR` and names that start with `FETCHCONTENT_SOURCE_DIR_`.

### `sources` recipe

Required with `build = "sources"`. `mud` compiles the files into a static library and exports it as `<name>::<name>`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `files` | array of patterns | required | C and C++ files to compile. `[]` for a header-only library |
| `include` | array of strings | `["include"]`, or `["."]` when there is no such folder | Public header folders |
| `headers` | array of patterns | every header under `include` | Headers to install |
| `defines` | array of strings | `[]` | Definitions, also for users of the library |
| `links` | array of strings | `[]` | [System libraries](#system-libraries) that users link, such as `ws2_32`. On Linux, `m`, `pthread` and `dl` are always linked |
| `deps` | array of strings | `[]` | Packages it is built against and links |

- `[dependencies.<name>.sources.linux]`, `.macos` and `.windows` add `files`, `defines` and `links` on that system.
- `[dependencies.<name>.sources.libraries.<Name>]` makes one more library from the same source, as `<name>::<Name>`. It takes `files`, `include`, `headers`, `defines` and `links`, and links the main library.
- Headers are files ending in `.h`, `.hh`, `.hpp`, `.hxx`, `.inl` or `.ipp`, and files without an extension that start with a preprocessor directive.

```toml
[dependencies.inih]
git = "https://github.com/benhoyt/inih"
tag = "r63"
build = "sources"

[dependencies.inih.sources]
files = ["ini.c"]
headers = ["ini.h"]

[dependencies.inih.sources.libraries.INIReader]
files = ["cpp/INIReader.cpp"]
include = ["cpp"]
headers = ["cpp/INIReader.h"]
```

### `autotools` and `meson` recipes

For a library with a configure script or a Meson build, the setting alone is a whole recipe: `build = "autotools"` or `build = "meson"`. `mud` runs the usual commands for a static library:

| | `autotools` | `meson` |
|---|---|---|
| Configure | `configure` with `--prefix`, `--libdir`, `--disable-shared`, `--enable-static`, `--with-pic`, `--disable-dependency-tracking`, `--disable-doc`, `--disable-docs`, `--disable-nls` | `meson setup` with `--prefix`, `--libdir=lib`, `--buildtype=plain`, `--default-library=static`, `--wrap-mode=nodownload`, `--auto-features=disabled` |
| Build | `make` | `meson compile` |
| Install | `make install` | `meson install` |

What differs goes into a `commands` table:

```toml
[dependencies.oldlib]
url = "https://example.com/oldlib-1.0.tar.gz"
sha256 = "<64 hexadecimal characters>"
build = "autotools"

[dependencies.oldlib.commands]
args = ["--without-readline"]
```

| Key | Meaning |
|---|---|
| `args` | Arguments added to the configure command. Not together with `configure` |
| `tools` | More programs the build starts |
| `deps` | Packages to build first |
| `configure`, `build`, `install` | Commands that replace that step |

With Meson, every optional feature is off until an argument turns it on (`-Dpng=enabled`). `autotools` needs a Unix shell, so on Windows the library needs another recipe.

On Linux and macOS, `options = { BUILD_SHARED_LIBS = true }` builds [a shared library](dependencies.md#use-a-shared-library) instead. With a toolchain file, both recipes build [for another system](cross-platform.md#build-for-another-system).

### `commands` recipe

Required with `build = "commands"`. No recipe of this kind, nor `autotools` or `meson`, can be combined with `vendor`, a `deps` outside the `commands` table, or `options` other than `BUILD_SHARED_LIBS`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `tools` | array of strings | `[]` | Programs the commands may start |
| `deps` | array of strings | `[]` | Packages to build first |
| `configure` | array of commands | `[]` | Commands that prepare the build |
| `build` | array of commands | required | Commands that build |
| `install` | array of commands | required | Commands that install into `{prefix}` |

A command is an array of arguments, run without a shell in the empty build folder. Its first word is one of `tools`, or a path that starts with `{source}/` or `{build}/`.

| Placeholder | Value |
|---|---|
| `{prefix}` | The folder the library is installed for |
| `{destdir}` | The staging folder of the install. Empty on Windows |
| `{source}`, `{build}` | The source folder and the build folder |
| `{jobs}` | The number of parallel jobs |
| `{cc}`, `{cxx}` | The compilers |
| `{cflags}`, `{cxxflags}`, `{ldflags}` | Their flags |
| `{deps.<name>}` | The folder of a package in `deps` |
| `{{`, `}}` | A literal brace |

`CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS` and `PKG_CONFIG_LIBDIR` are set. On macOS and Linux, `CPPFLAGS` holds the include folders of `deps`, and `DESTDIR` is set for `install`.

### Libraries that `mud` does not build

The intended way is that `mud` builds a library for your project. This is for the exceptions: one that is installed on this machine, or that you have as prebuilt files. The build then depends on this machine, and the library is not built with your compiler and settings. [Dependencies](dependencies.md#a-library-that-is-already-on-your-machine) has an example of each. `mud` 0.1.1 and older do not know these keys.

```toml
[dependencies]
openssl = { from-machine = true }
gtk     = { from-machine = true, pkg-config = ["gtk4"] }
fmod    = { path = "vendor/fmod", linux = { libs = ["lib/libfmod.so"] } }
```

With `from-machine = true`, the library is installed. One of these says where, or the index does:

| Key | Type | Meaning |
|---|---|---|
| `find` | array of strings | The names that `find_package` knows it by. The first that this machine has is taken |
| `pkg-config` | array of strings | pkg-config modules, all of them |
| `libs` | array of strings | Names of libraries that the compiler finds, such as `ws2_32`, or of macOS frameworks, such as `Metal` |

For a CMake package, also:

| Key | Type | Meaning |
|---|---|---|
| `targets` | array of strings | The CMake targets to link. Default: those of `components`, else the one named after the library |
| `components` | array of strings | Components to ask for |
| `find-variables` | table | CMake variables to set before it is looked up |

With `path`, it is a folder of prebuilt files. `path` may start with `$env{NAME}`, and the other paths are relative to it:

| Key | Type | Meaning |
|---|---|---|
| `libs` | array of strings | Files to link: `.a`, `.so`, `.dylib`, `.lib`, or a `.framework` folder. A `.dll` is put beside your programs |
| `debug-libs` | array of strings | The same for `mud build`, when it needs others than `mud build --release` |
| `include` | array of strings | Header folders. Default: `include`, when there is one |

- `linux`, `macos` and `windows` are tables of these keys for one system, but for `find` and `find-variables`. An entry that names the library in such tables only is left out on other systems.
- `profiles` and `systems` work as for any library.
- What is part of the system itself, such as `ws2_32` or a framework, needs no entry: name it in [`links`](#system-libraries).
- The settings above, such as `options`, say how `mud` builds a library, and are errors here. So is such an entry in `[overrides]`.
- `mud` builds libraries only against libraries it built. When one needs a library that `mud.toml` takes from the machine, the build stops and says how to have both from one place.
- In `build.cmake`, the library is the target `mud::<name>`.

## `[overrides]`

Entries of the same form as `[dependencies]`, for libraries that other libraries bring. An override replaces the source or settings wherever the library is needed, and links nothing by itself. A name cannot be in `[overrides]` and in a dependency table. Only the `[overrides]` of the project you build count, not those of its libraries.

```toml
[overrides]
zlib = { git = "https://github.com/me/zlib", branch = "fix" }
curl = { options = { CURL_ENABLE_SSL = false } }
```

## `[cmake]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `options` | table | `{}` | CMake cache variables for the project itself. Booleans become `ON` and `OFF` |
| `script` | string | `"build.cmake"`, if it exists | A CMake file to include after `mud`'s targets |
| `root` | string | | The `CMakeLists.txt` of an [existing CMake project](adopting.md) |
| `toolchain` | string | | A CMake toolchain file, to [build for another system](cross-platform.md#build-for-another-system) or for [vcpkg or Conan](adopting.md#vcpkg-and-conan): a path, or `$env{NAME}/...` |

These say what the CMake code you write yourself may take from this machine: your `build.cmake`, or your own `CMakeLists.txt` with `root`. For a library that your code links, an [entry in `[dependencies]`](#libraries-that-mud-does-not-build) is enough.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `from-machine` | array of strings | `[]` | CMake packages. A `*` at the end matches any ending. `["*"]` lets it find everything, in your own environment and with the network: the build is then not isolated |
| `pkg-config-from-machine` | array of strings | `[]` | pkg-config modules |
| `variables-from-machine` | array of strings | `[]` | Result variables of `find_library`, `find_path`, `find_file` and `find_program` calls that may search this machine |
| `environment` | array of strings | `[]` | Environment variables passed to the build |

One more needs `root`:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `conventions` | boolean | `false` | Also find targets by [folder](new-project.md#where-files-go) |

```toml
[cmake]
root = "CMakeLists.txt"
options = { VIEWER_BUILD_DOCS = false }
from-machine = ["OpenSSL", "Qt6*"]
```

### CMake's own settings

CMake has a variable for many things that have no key here. Set it in `options`, and you need no `build.cmake`:

```toml
[cmake]
options = { CMAKE_INTERPROCEDURAL_OPTIMIZATION = true }
```

| Option | What it does |
|---|---|
| `CMAKE_INTERPROCEDURAL_OPTIMIZATION = true` | Link-time optimisation, in both profiles |
| `CMAKE_UNITY_BUILD = true` | Compiles several files as one, which can be faster |
| `CMAKE_CXX_FLAGS = "-fno-rtti"`, `CMAKE_C_FLAGS` | Flags for C++ files only, or for C files only. On Windows add `/EHsc` for C++: the option replaces the flags CMake has there |
| `CMAKE_CXX_VISIBILITY_PRESET = "hidden"` | A shared library exports only what you mark |
| `CMAKE_OSX_DEPLOYMENT_TARGET = "13.0"` | [The oldest macOS](platforms.md#programs-for-an-older-macos) your program runs on |

They work in `mud` 0.1.1 too. All but the last are for your own code only.

### Rules

- Without `root`, `options` cannot set what `mud` sets itself, such as the language standard. Use `cpp` and `c`.
- `environment` refuses variables that change which compiler or libraries are found, such as `PATH`, `CC`, `CFLAGS` and names that end in `_ROOT` or `_DIR`.
- A name in `from-machine` that is also a dependency is an error, unless a pattern with `*` covers it.

## `[workspace]`

Makes this folder the root of a [workspace](workspaces.md).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `members` | array of strings | required | Folders with a `mud.toml`. `*` and `?` match within one part of the path |
| `exclude` | array of strings | `[]` | Folders to leave out |

Without a `[package]` beside it, only `[workspace]` and `[overrides]` may be in the file.

## Reserved names

`features` and `default-features` in a dependency, and `[profile.*]` tables, stop with `is not supported yet`.

## Example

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

[dependencies.curl]
version = "8"
options = { CURL_USE_LIBPSL = false }

[dependencies.curl.windows]
options = { CURL_USE_OPENSSL = false, CURL_USE_SCHANNEL = true }

[dev-dependencies]
doctest = "2"

[cmake]
options = { GAME_ENABLE_TRACE = false }
```
