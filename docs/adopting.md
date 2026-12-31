# Existing CMake projects

`mud` does not replace CMake: it runs it. Your `CMakeLists.txt` stays the build, and `mud` supplies the libraries, so there is nothing to port.

This guide builds a CMake project without changing its files, moves its libraries one at a time into `mud`'s [store](how-it-works.md#the-store), where each is built once for all your projects, and shows how to go back. You can stop after any step: each one leaves a project that builds.

The example, `viewer`, uses the zlib that is installed on the machine. The output is from a Mac, whose SDK has one:

```cmake
cmake_minimum_required(VERSION 3.20)
project(viewer VERSION 1.0 LANGUAGES CXX)

find_package(ZLIB REQUIRED)

add_executable(viewer main.cpp)
target_link_libraries(viewer PRIVATE ZLIB::ZLIB)
```

## 1. Build it unchanged

Run `mud build` in the folder of the top-level `CMakeLists.txt`:

```mud
$ mud build
 Configuring viewer (dev) as CMake does on this machine
    Building viewer (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable viewer
       Using 1 package from this machine: mud status lists it, mud init records it
    Finished dev in 1.06s, not isolated
```

`mud` configures the project with your installed libraries and your whole environment, as `cmake -G Ninja` does. It writes to `.mud/` only, which git does not see. `mud run` runs the project's program (`--bin <target>` when there are several), and `mud test` runs what the project registers with `add_test`.

`not isolated` means that the result depends on what this machine has installed, as with plain CMake. `mud status` lists what that is, with the command that moves each library:

```mud
$ mud status
Package  From                                                                                     To move it to mud
ZLIB     this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr, not isolated  mud add zlib
```

## 2. Move one library

```mud
$ mud add zlib
    Updating index from https://github.com/flicksell/mudskipper-index (main)
    Creating mud.toml for `viewer`
      Adding zlib 1.4 to dependencies
$ mud build
    Fetching zlib 1.4
   Resolving zlib 1.4
    Building zlib 1.4
 Configuring viewer v0.1.0 (dev) as CMake does on this machine
    Building viewer v0.1.0 (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable viewer
       Using no library from this machine: to keep it so, delete `from-machine = ["*"]` from mud.toml
    Finished dev in 4.27s, no library from this machine
$ mud status
Package  From                     To move it to mud
zlib     mud store 1.4, isolated
```

`CMakeLists.txt` is unchanged: `find_package(ZLIB)` finds the store's zlib. It was the only library this project took from the machine, so the last line now says that none is left. In a project with more libraries, the others still come from the machine, and the last line stays `not isolated` until the last of them has moved. The first `mud add` wrote this `mud.toml`:

```toml
[package]
name = "viewer"
version = "0.1.0"

[cmake]
root = "CMakeLists.txt"
# What [dependencies] does not name still comes from this machine, as CMake finds it:
# `mud status` lists it. Names in place of "*" isolate the build from all others.
from-machine = ["*"]

[dependencies]
zlib = "1.4"
```

It does not matter how the project looks the library up. `find_package`, `pkg_check_modules`, `find_library`, `find_path`, and an `#include` with a library linked by name all get the store's copy first. When a project names the machine's file in a way that nothing can redirect, `mud build` warns that the project still takes the library from the machine.

Some libraries have to move together, and `mud add` takes them along. Qt is several libraries in the index, so a project that asks CMake for `Qt6` with `Svg` gets two:

```mud
$ mud add qt
    Creating mud.toml for `viewer`
      Adding qt 6.12.1 to dependencies
      Adding qtsvg 6.12.1 to dependencies: the project asks `Qt6` for `Svg`
```

`mud remove qt` then removes both.

Commit `mud.toml` and `mud.lock`. Then add the next library.

## 3. Go back

`mud remove` undoes an add, and the project builds as before:

```mud
$ mud remove zlib
    Removing zlib from dependencies
$ mud build
 Configuring viewer v0.1.0 (dev) as CMake does on this machine
    Building viewer v0.1.0 (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable viewer
       Using 1 package from this machine: mud status lists it
    Finished dev in 0.82s, not isolated
```

To leave `mud` altogether, delete `mud.toml`, `mud.lock` and `.mud/`. Your CMake files never depended on them.

When a library from the store does not fit the project, the build stops, names the library, and gives this command. That library then stays on the machine, and the others go on coming from the store. The usual reasons:

- **The project needs it as a shared library.** `mud` builds static ones unless you [ask for a shared one](dependencies.md#use-a-shared-library).
- **The project asks for a version the index does not have**, such as SFML 2. `mud add` says so at once where it can tell, and changes nothing. When the index has a version that fits, the error names the command that takes it (`mud add fmt@11.2.0`).
- **A library left on the machine was built against the machine's copy.** The error names the one to move as well.
- **Building it needs a program** that this machine does not have. The error says how to install it.

## 4. Isolate the build

When the last line of a build says `no library from this machine`, as in step 2, delete the `from-machine` line from `mud.toml`, as the line above it says. After step 3, run `mud add zlib` again first. From then on nothing can come from the machine again but the compiler and the platform:

```mud
$ mud build
 Configuring viewer v0.1.0 (dev)
    Building viewer v0.1.0 (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable viewer
    Finished dev in 0.55s, isolated
```

When some still come from the machine, put their names in place of `"*"`, as in `from-machine = ["OpenSSL", "Qt6*"]`. Everything else is isolated.

From then on, a package that is not in `[dependencies]`, in `from-machine` or part of the platform is an error that says how to add it.

What each state takes from where:

| `mud.toml` | From the store, pinned | From this machine |
|---|---|---|
| None | What the project declares with `FetchContent` | Everything else |
| `from-machine = ["*"]` | The same, and `[dependencies]` | Everything else |
| `from-machine = ["OpenSSL"]` | The same | The listed packages, the compiler and the platform |
| No `from-machine` | The same | The compiler and the platform |

[How it works](how-it-works.md#isolation) says exactly what isolation covers.

## Start isolated instead

In place of steps 2 to 4, you can isolate the build from the start. In a project that has no `mud.toml` yet, `mud init` configures it once and lists what it found, and the build is isolated from everything else:

```mud
$ mud init
   Observing the configure of `viewer` on this machine
    Creating mud.toml for `viewer`
Package  From                                                                       To move it to mud
ZLIB     this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr  mud add zlib
$ mud build
...
       Using 1 package from this machine, not isolated: see mud status
    Finished dev in 0.40s, isolated but for 1
$ mud add zlib
    Updating index from ...
      Adding zlib 1.4 to dependencies
    Removing ZLIB from [cmake] from-machine: zlib answers it now
$ mud build
...
    Finished dev in 0.48s, isolated
```

- Packages found by `find_package` go into `from-machine`, pkg-config modules into `pkg-config-from-machine`, and results of the project's own `find_library` and similar calls into `variables-from-machine`.
- When a list is not enough, for example because the project downloads files during its configure, `mud init` writes `from-machine = ["*"]` and a `Note` line with the reason.
- When the project does not configure on this machine, `mud init` shows CMake's error and writes nothing.
- When the project configures only with options of its own, give them as you give them to `cmake`: `mud init -DUSE_QT6=ON`. They are kept as `options` in `mud.toml`.
- `mud init --isolated` looks at nothing and lists nothing. Build, and add what the errors name.

`mud init` sees the machine it runs on. A package that another machine lacks is reported when you build there.

## Vendored libraries

A library in the project's own tree, built with `add_subdirectory`, works as it does without `mud`. `mud status` shows it as `vendored`. To replace it with one from the index:

1. Run `mud add <name>`.
2. In `CMakeLists.txt`, replace the `add_subdirectory` line with `find_package(<Name> REQUIRED)` and link the package's target.
3. Delete the vendored folder.

## FetchContent and CPM

`mud` reads the project's `FetchContent_Declare` calls. It builds each declared library once into the store, pins it, and answers `FetchContent_MakeAvailable` with it:

```mud
$ mud build
 Configuring fc v0.1.0 (dev)
       Using tinymath v1.0.0, declared at CMakeLists.txt:4
    Fetching tinymath v1.0.0
   Resolving tinymath v1.0.0
    Building tinymath v1.0.0
 Configuring fc v0.1.0 (dev)
    Building fc v0.1.0 (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable fc
    Finished dev in 1.15s, isolated
```

There is nothing to write in `mud.toml`. CPM.cmake 0.40 or newer works the same way. Details that matter in some projects:

- **Some libraries are built inside your project instead.** This happens when the store cannot hold the library (it installs nothing, or a shared library), or when your CMake changes its targets. `mud` says so once: `Using <library> in the project's build (<reason>)`. The source is pinned all the same.
- **Variables you set before `FetchContent_MakeAvailable`** do not reach a library that is built in the store. Add the library to `mud.toml` with those `options`; an entry there takes the place of the declaration.
- **A library with a `PATCH_COMMAND`** (or CPM's `PATCHES`) is built inside your project too, from a patched copy of the pinned source.
- **Without a `mud.toml`** the pins are in `.mud/mud.lock`. To share them, copy that file to `mud.lock` beside `CMakeLists.txt` and commit it.

## vcpkg and Conan

A project that gets its libraries from vcpkg or Conan can keep doing so while you move them over. `mud init` finds the toolchain file and writes it into `mud.toml`:

```toml
[cmake]
root = "CMakeLists.txt"
toolchain = "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
from-machine = ["fmt", "nlohmann_json"]
```

- **vcpkg:** set `VCPKG_ROOT`, with a `vcpkg.json` in the project.
- **Conan:** run `conan install . --output-folder=build --build=missing -s build_type=Debug` first (`Release` for `mud build --release`). `mud init` finds `build/conan_toolchain.cmake`.

`mud add fmt` then moves `fmt` alone. A file that also sets a compiler or a system is one that [says what to build for](cross-platform.md#build-for-another-system).

### On Windows, with vcpkg

A project that is built with `CMAKE_TOOLCHAIN_FILE` naming vcpkg's file needs nothing else: keep the variable set, run `mud build`, and move the libraries one at a time. This is [Exiv2](https://github.com/Exiv2/exiv2), with its libraries from vcpkg:

```mud
$ mud build
...
       Using 5 packages from this machine: mud status lists them, mud init records them
$ mud status
Package     From                        To move it to mud
Python3     the platform
Iconv       the platform: not found
Filesystem  this machine, not isolated  not in the index: mud add <name> --git <url>
ZLIB        vcpkg, not isolated         mud add zlib
Brotli      vcpkg, not isolated         mud add brotli
EXPAT       vcpkg, not isolated         mud add expat
inih        vcpkg, not isolated         mud add inih
$ mud add zlib
$ mud build
```

- vcpkg goes on installing what your `vcpkg.json` names. Take a library out of it once it has moved.
- vcpkg's libraries are DLLs unless your triplet says otherwise; `mud`'s are static, and are linked into your program. What a static library needs of Windows is linked with it.
- A library that has moved is built for the same MSVC runtime as your project, in the debug and the release form.
- A project that defines a library's DLL macros itself, such as `BOOST_PROGRAM_OPTIONS_DYN_LINK`, needs [the shared library](dependencies.md#use-a-shared-library). The error says so.

### On macOS, with Homebrew

`mud` finds what Homebrew has installed as `cmake` does, and what the macOS SDK brings, such as zlib. Each library moves on its own. Here is a program that uses libpng, zlib and zstd:

```mud
$ mud status
Package    From                                                                                     To move it to mud
PkgConfig  the platform
PNG        this machine: /opt/homebrew/Cellar/libpng/1.6.58, not isolated                           mud add libpng
ZLIB       this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr, not isolated  mud add zlib
libzstd    pkg-config: /opt/homebrew/Cellar/zstd/1.5.7_1, not isolated                              mud add zstd
$ mud add libpng
$ mud build
$ mud status
Package    From                                                         To move it to mud
libpng     mud store 1.6.59, isolated
PkgConfig  the platform
libzstd    pkg-config: /opt/homebrew/Cellar/zstd/1.5.7_1, not isolated  mud add zstd
```

`mud`'s libpng is built against `mud`'s zlib, and the program takes that one too: ZLIB is off the list with it.

- A library that Homebrew does not link into its prefix, such as `openssl@3` or `qt@5`, is found when `CMAKE_PREFIX_PATH` names it, as with `cmake`.
- The frameworks a static library needs are linked with it. You do not list them.
- `brew upgrade` no longer changes a library that has moved: `mud.lock` pins it.

## Downloads during the configure

An isolated configure has no network. A `file(DOWNLOAD)` into the build folder works when it gives a hash (`EXPECTED_HASH`): `mud` fetches the file once, checks it and hands it to CMake. Without a hash, the download is stopped, and if the configure then fails, the error names the URL and the line. Look for an option of the project that turns the download off, set it under `[cmake] options`, and `mud add` the library it was for.

A build that is not isolated downloads as CMake does.

## Settings for an existing project

```toml
[cmake]
root = "CMakeLists.txt"
options = { VIEWER_BUILD_DOCS = false }
from-machine = ["OpenSSL", "Qt6*"]
pkg-config-from-machine = ["gtk+-3.0"]
variables-from-machine = ["LIBMAD_INCLUDE_DIR"]
environment = ["XML_CATALOG_FILES"]
```

All keys are in the [manifest reference](manifest.md#cmake). In short:

- `options` are the `-D` settings of your own project.
- Names in the `-from-machine` lists are spelled as the project spells them; a `*` at the end matches any ending.
- `profiles = ["dev"]` in the entry of a library keeps it [out of release builds](dependencies.md#only-in-dev-builds): `find_package` does not find it there, so look it up without `REQUIRED`. `dev` is the build type `Debug`, and `release` is `Release`.
- `environment` lets variables of your shell through to an isolated build. Variables that would change which compiler or libraries are found are refused.
- `[lib]`, `[[bin]]` and `[[test]]` tables add targets of `mud`'s beside the project's own. `conventions = true` finds them by [folder](new-project.md#where-files-go).

## When a project does not build

`mud` is made to take a CMake project as it is. z3 and llama.cpp build with `mud build` alone on Linux, macOS and Windows; so do OpenCV and LLVM with Clang, with their CMake options set in a `mud.toml`. If yours builds with `cmake -G Ninja` and not with `mud build`, that is a bug: please [report it](https://github.com/flicksell/mudskipper/issues) with the output of `mud build -v`.

The section below lists the differences that are intended, and [Troubleshooting](troubleshooting.md#existing-cmake-projects) explains the errors.

## What stays different from plain CMake

- The generator is Ninja. A project that only builds with Make or a Visual Studio solution does not build with `mud`.
- CMake is the version `mud` brings. To use your own, set [`MUD_CMAKE`](environment.md).
- The build type is `Debug`, or `Release` with `--release`.
- Configure presets are not applied. Put their cache variables under `[cmake] options`.
- After you install a library that the project looks for optionally, run `mud clean` before the next build. A changed `PATH`, `CMAKE_PREFIX_PATH`, `PKG_CONFIG_PATH` or `CFLAGS` is noticed by itself.
