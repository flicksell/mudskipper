# More about CMake projects

[Build a CMake project with `mud`](adopting.md) is the place to start. This page is for projects that use FetchContent, vcpkg, Conan or Homebrew, that keep libraries in their own tree, or that download files.

## FetchContent and CPM

You don't have to do anything. `mud` compiles each library that you declare with `FetchContent_Declare` once, and keeps it for the next build:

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

CPM.cmake 0.40 and newer work the same way.

If you set an option of the library with `set(...)` before `FetchContent_MakeAvailable`, `mud` doesn't see it. Add the library to `mud.toml` with that option instead.

Some libraries can't be compiled on their own. `mud` then compiles them as part of your project, as CMake does, and tells you why.

## vcpkg and Conan

You can keep getting your libraries from vcpkg or Conan, and move them one at a time.

- **vcpkg:** set `VCPKG_ROOT`. Your project needs a `vcpkg.json`.
- **Conan:** first run `conan install . --output-folder=build --build=missing -s build_type=Debug`, or `Release` for release builds.

Then run `mud init`. It writes a `mud.toml` like this one:

```toml
[cmake]
root = "CMakeLists.txt"
toolchain = "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
from-machine = ["fmt", "nlohmann_json"]
```

`mud add fmt` then moves `fmt` alone.

If you already build with vcpkg's file in `CMAKE_TOOLCHAIN_FILE`, you don't need `mud init`: keep the variable set, and run `mud build`. When a library has moved, take it out of your `vcpkg.json`.

vcpkg on Windows gives you DLLs, and `mud` static libraries, which go into your program. If your project insists on the DLL, the error tells you how to [get one](dependencies.md#use-a-shared-library).

## Homebrew

`mud` finds what you installed with Homebrew, as CMake does. `mud status` shows where each library comes from, and `mud add` moves one:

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

A library can bring others along. Here, `libpng` came with its own zlib, and your program now uses that one too.

If CMake needs `CMAKE_PREFIX_PATH` to find a library that Homebrew keeps apart, so does `mud`. After you move the library, you don't need the variable for it.

## Libraries in your own tree

A library that you build with `add_subdirectory` works as before. To use the one from the index instead:

1. Run `mud add <name>`.
2. In `CMakeLists.txt`, replace the `add_subdirectory` line with `find_package(<Name> REQUIRED)`.
3. Delete the folder.

## Isolate the project from the start

Instead of moving libraries until none is left, you can start with a list. In a project without a `mud.toml`, `mud init` writes down every library that comes from the machine:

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

If the project needs CMake options to configure, give them here: `mud init -DUSE_QT6=ON`. They go into `mud.toml`.

`mud init --isolated` lists nothing. Build, and add what the errors name.

## Options and other settings

```toml
[cmake]
root = "CMakeLists.txt"
options = { VIEWER_BUILD_DOCS = false }
from-machine = ["OpenSSL", "Qt6*"]
pkg-config-from-machine = ["gtk+-3.0"]
variables-from-machine = ["LIBMAD_INCLUDE_DIR"]
environment = ["XML_CATALOG_FILES"]
```

`options` are what you would pass to `cmake` with `-D`. The three `-from-machine` lists name what may come from the machine, spelled as in your CMake files. `environment` names the variables of your shell that the build may see. The [`mud.toml` reference](manifest.md#cmake) has the details.

A library that is [in dev builds only](library-settings.md#only-in-dev-builds) isn't found in a release build, so look it up without `REQUIRED`.

## Projects that download files

An isolated build has no network while CMake configures. A `file(DOWNLOAD)` works if it gives the file's hash (`EXPECTED_HASH`). Otherwise `mud` stops the download, and the error names it. Look for an option of your project that turns the download off, and add the library it was for with `mud add`.

A build that isn't isolated downloads as CMake does.

## What differs from plain CMake

- `mud` uses Ninja. A project that needs Make or a Visual Studio solution doesn't build with `mud`.
- `mud` brings its own CMake. To use yours, set [`MUD_CMAKE`](environment.md).
- The build type is `Debug`, or `Release` with `--release`.
- CMake presets are not used. Put their variables into `[cmake] options`.
- If you install a library that your project looks for optionally, run `mud clean` before the next build.
