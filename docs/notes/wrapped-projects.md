# Wrapped mode on real projects

**Status: partial.** This note covers sweep run [50532069534](https://github.com/flicksell/mudskipper/actions/runs/50532069534) as it stood when it was written: Linux and Windows are complete except LLVM on Linux (still building); macOS has 10 of its 22 jobs (the rest were still waiting for a runner). The run builds `mud` from `sweep-ci` at 33dec79, whose base is `main` at 9645c69: it predates the per-system settings of index entries (curl, cpr, trantor, drogon and enet on Windows) and the refusal of a `.mud/` folder that is a link. The Windows rows that name `openssl` or `hwloc` "built with `commands`" are the ones that change is likely to move. Earlier hand sweeps (one Mac, 45 projects, 33 built at the second) are in this file's history.

## Finishing this note

When run 50532069534 has finished:

```sh
mkdir -p /tmp/sweep && cd /tmp/sweep
gh run download 50532069534 -R flicksell/mudskipper -p 'sweep-*'   # one folder per job
cd -
python3 tests/sweep/run.py --merge /tmp/sweep --out /tmp/sweep-merged
```

`/tmp/sweep-merged/results.md` is the summary per system and the table; it replaces the "Results" section below, and the macOS column and the hand-classified sections are updated from it and from the logs (`/tmp/sweep/*/logs/<project>-<system>.log`). A rerun of some projects on a newer `main` (`projects` as `name@system`, comma-separated, for instance `Craft@windows,transmission@windows,xmrig@windows,yquake2@windows,Craft@linux,SkyEmu@linux,tidy-html5@windows`) is downloaded into the same folder after the first: `--merge` keeps the later result of each project and system. `workflow_dispatch` finds the workflow only once `sweep.yml` is on `main`.

## How it is measured

Everything runs in GitHub Actions on standard runners ([sweep.yml](../../.github/workflows/sweep.yml), [sweep-system.yml](../../.github/workflows/sweep-system.yml)): Linux x86-64 in a bare `ubuntu:24.04` image (GCC 13), macOS 15 arm64 (Apple Clang), Windows Server with MSVC. `mud` is built once per system and shared with the jobs as an artifact; each job has its own `MUD_HOME`; `mud` downloads its own CMake 4.5.1 and Ninja.

The list is [tests/sweep/projects.toml](../../tests/sweep/projects.toml): the 45 projects of the hand sweeps at their tags, and 27 more (11 large projects with few libraries, 11 game and graphics projects, 5 Windows-first projects). Godot (SCons) and Unreal Engine (its own build tool) are not CMake projects and are not in it.

For each project [tests/sweep/run.py](../../tests/sweep/run.py) makes a shallow clone at the tag, runs `mud build` with no manifest (with a manifest holding `[cmake] options` only for the projects whose own instructions set options: LLVM, shaderc, Jolt, OpenCV, protobuf, binaryen, raylib's examples, SDL's tests), and while the build fails with mud's `help: add it with: mud add <name>`, runs that `mud add` and builds again. Then a second `mud build` with nothing changed (timed), `mud test`, and the project's `--version` or `--help` (GUI programs and games are never started: "builds" is the result). A failure is classified from its log: a problem in mud, a library missing from the index, a project that does not support the system or needs something no build tool provides, the time cap, or the runner. `--merge` classifies again from the saved logs, so a better classifier applies to old runs; the rows the classifier leaves "unclassified" are classified by hand below.

On Linux the image has the compiler, git, Python, `flex`, `bison`, `pkg-config` and the platform's development packages of the system allowlist (OpenGL, EGL, X11 and its extensions, Wayland, ALSA, PulseAudio, udev, D-Bus, xkbcommon), and no other library. The runner's own image is not used: it has the headers of dozens of libraries in `/usr/include`, which a compiler finds whatever `mud`'s search restrictions say (lighttpd built there only because `pcre2.h` was on the machine).

## Summary

| | Linux | Windows | macOS (10 of 22 jobs) | Mac, sweep 2 (by hand) |
|---|---:|---:|---:|---:|
| The 45 of sweep 2: build with no manifest | 23 | 13 of 38 | 3 of 7 | 16 |
| The 45: build after `mud add` | 2 (6 adds) | 0 | 1 (2 adds) | 17 (by hand, some with options) |
| The 45: total built | 25 / 45 | 13 / 38 | 4 / 7 | 33 / 45 |
| The 27 added: build with no manifest | 4 | 5 | 1 | |
| The 27 added: build with their own options | 7 | 6 | 0 | |
| The 27 added: build after `mud add` | 2 (3 adds) | 1 (2 adds) | 0 | |
| The 27 added: total built | 13 / 21 | 12 / 27 | 1 / 3 | |
| All: built | 38 / 66 | 25 / 65 | 5 / 10 | |

The automated loop adds only what an error names. Sweep 2 by hand also read the CMake files, set options and added libraries no error named, which is why its "after adds" count is higher. Most Linux failures below are a lookup `mud` answers without naming anything to add.

The failures are grouped by cause below; each group gives the projects it blocks on each system. The classifier's own classes are in the results table at the end.

## Large projects

Wall time of `mud build` on a 4-core runner (Debug, LLVM Release), with every dependency built from nothing, and of a second `mud build` with nothing changed.

| Project | Linux | Again | Windows | Again | macOS | Again |
|---|---:|---:|---:|---:|---:|---:|
| DuckDB 2.0.1 | 37m16s | 43.1s | fails (find_package before project) | | 19m40s | 2.8s |
| gRPC 1.86.1 (bundled abseil, protobuf, re2, c-ares, BoringSSL) | 24m54s | 0.4s | fails (abseil: C++ < 17) | | pending | |
| z3 5.5.0 | 14m18s | 0.1s | fails (no Python) | | pending | |
| protobuf 37.1 | 9m05s | 0.1s | 9m48s | 0.2s | pending | |
| OpenCV 5.1.0 (no tests) | 6m30s | 0.1s | 15m51s | 0.5s | pending | |
| binaryen 134 | 5m58s | 0.1s | 12m21s | 1.6s | pending | |
| shaderc 2026.5 with glslang and SPIRV-Tools | 5m12s | 0.1s | fails (no Python) | | pending | |
| llama.cpp | 4m33s | 0.1s | 2m51s | 0.2s | pending | |
| Jolt Physics 5.7.0 (samples off) | 55s | 0.0s | 1m19s | 0.2s | pending | |
| Bitcoin Core 32.1 | fails (Cap'n Proto) | | 11m14s (after `mud add boost sqlite3`) | 0.5s | pending | |
| CMake 4.5.2 | fails (OpenSSL) | | fails (zlib) | | fails | |
| LLVM 23.1.8, clang only | running | | fails (no Python) | | pending | |

DuckDB's 43 s on Linux is the second build re-running its own generators; every other second build is under 2 s. The scale itself caused no failure: everything large that failed, failed on a lookup in its first seconds.

## Problems in mud

Grouped by cause, most projects first. Each reproduction is the smallest `CMakeLists.txt` taken from the failing project; those marked "checked" were run with `mud` on a Mac in an empty folder and fail the same way.

### 1. A lookup of an index library that mud refuses without naming it (Linux 6, Windows 2)

An optional `find_package` of a library that is not a dependency is answered "not found" ("mud: package ZLIB is not a dependency of this build", only in CMake's output), and the project then stops with its own message, so the error names nothing and nothing is added; a `pkg_check_modules` of an index library likewise. Blocks: cmake (OpenSSL in `cmcurl`, zlib in `cmlibarchive`), i2pd (`ZLIB::ZLIB`), exiv2 (`inih`, through its own `Findinih.cmake`), timg (`libsixel`, `libdeflate` through pkg-config), neovim (a Lua interpreter, which `mud add luajit` provided in sweep 2); Windows: cmake, exiv2.

```cmake
cmake_minimum_required(VERSION 3.20)
project(optional C)
find_package(ZLIB)
if(NOT ZLIB_FOUND)
  message(FATAL_ERROR "zlib is required")
endif()
```

Checked: `error: configuring `optional` failed`, with "zlib is required" above it and no `mud add zlib`. The pkg-config form (`pkg_check_modules(DEFLATE REQUIRED IMPORTED_TARGET libdeflate)`) checked the same way: "The following required packages were not found: libdeflate".

### 2. mud finds no Python on Windows (Windows 10)

`find_python` (`src/toolchain/tools.cpp`) splits `PATH` at `:` and looks for a file called `python3`; Windows separates `PATH` with `;`, has `C:` in every entry, and calls the program `python.exe`. With no interpreter, `Python`, `Python3` and `PythonInterp` leave the tool allowlist, so every lookup of them is refused ("requires the CMake package `Python3`, which is neither a dependency nor in the index"), and one before `project()` is refused by the static check (duckdb). Blocks: LLVM, shaderc, z3, luau, glslViewer, doxygen, uncrustify, wabt, slang, duckdb.

```cmake
cmake_minimum_required(VERSION 3.20)
project(py C)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
```

Not checked here (Windows only); the CI logs of the ten projects show it.

### 3. A nested CMake cannot find mud's Ninja (Linux 2, macOS 1 in the shake-out run)

`ExternalProject_Add` configures its sub-build with the parent's generator, Ninja, but `mud`'s Ninja is not on `PATH`, so the sub-build stops with "CMake was unable to find a build program corresponding to "Ninja"". On a machine with its own `ninja` it works, which hides it. Blocks: ioquake3 (its QVM tools), transmission.

```cmake
cmake_minimum_required(VERSION 3.20)
project(ep C)
include(ExternalProject)
ExternalProject_Add(tool SOURCE_DIR ${CMAKE_SOURCE_DIR}/tool INSTALL_COMMAND "")
```

with `tool/CMakeLists.txt` a one-file executable. Checked, with `PATH=/usr/bin:/bin` and `MUD_NINJA` set.

### 4. Index entries that do not build or do not answer (Linux 4, Windows 8)

- `openssl` and `hwloc` are built with `commands`, which Windows does not support yet: blocks Craft, transmission and yquake2 (curl needs openssl) and xmrig (hwloc). `main` has since given curl per-system settings; rerun these.
- `openal-soft` does not compile with this MSVC (`alc.cpp(1784): error C3889`, a ranges call): blocks woof and dhewm3 on Windows.
- `ppqsort` downloads `CPM.cmake` in its own configure, which the offline build stops: blocks tracy on Linux and Windows.
- `boost` with the `regex` component: "`boost_regex` installs nothing": blocks slang on Linux and Windows.
- `inih` lacks the `INIReader` library (sweep 2's problem 10): exiv2.
- `curl` is answered from its config file, which sets no `CURL_INCLUDE_DIR`; projects that use FindCURL's variables get no include folder: yquake2 on Linux (`curl/curl.h: No such file or directory`). Not reproduced here (building curl and OpenSSL is not small); the Linux log shows the compile line without curl's folder.
- A version or component check the store's copy fails on Windows: i2pd ("requires `boost_atomic` version 1.93.0, which the store's copy does not satisfy"), ccache ("requires `Zstd` version 1.3.4, which the built `zstd` does not satisfy").
- `libsodium` is not found under its CMake name `sodium`, and `libuv` not under `UV`: devilutionX, xmrig.

### 5. `find_package` of a tool before `project()` (Linux 1, Windows 1, plus duckdb through 2)

The static check refuses every `find_package` before the first `project()` but the allowlisted tools, also inside an `if` that is on by default: openrct2 looks for `CCache` first so that `project()` can use it.

```cmake
cmake_minimum_required(VERSION 3.20)
option(USE_CCACHE "" ON)
if(USE_CCACHE)
  find_package(CCache)
endif()
project(preproj C)
```

Checked: "`CMakeLists.txt:4` calls find_package() before project(), before mud's toolchain and hook are loaded". The same file with `Python3` builds on the Mac.

### 6. FetchContent declarations mud cannot take (Linux 1, Windows 2)

- A declared library with no `CMakeLists.txt` is an error, where FetchContent only downloads it and the project compiles its files: box2d's samples declare `implot`. Checked: `FetchContent_Declare(implot GIT_REPOSITORY https://github.com/epezent/implot.git GIT_TAG v0.16)` + `FetchContent_MakeAvailable(implot)` gives "`implot` has no CMakeLists.txt".
- A declaration whose name is an index package's, from another source, is an error: textadept declares `lua` from lua.org. Checked: `FetchContent_Declare(lua URL https://www.lua.org/ftp/lua-5.4.7.tar.gz)` gives "has the name of the index package `lua`, whose source is another".

### 7. Downloads during configure are stopped (Linux 1, Windows 1)

Ogre downloads its dependencies (pugixml, zlib, freetype, SDL) with `file(DOWNLOAD)` in its configure, which the offline environment stops by design: "Downloading https://github.com/zeux/pugixml/... failed: "Could not connect to server"". The help says nothing about it. (OpenCV's downloads of IPP and ADE failed the same way, but OpenCV goes on without them.)

### 8. Ninja only (Windows 3)

`mud` always generates for Ninja. teraterm requires a Visual Studio generator ("CMAKE_GENERATOR_PLATFORM must be Win32, x64, or ARM64"); jsonnet's static and shared libraries both produce `jsonnet.lib` ("multiple rules generate jsonnet.lib"), which only Ninja minds; civetweb's unit tests build `libcheck` with `ExternalProject_Add` and no `BUILD_BYPRODUCTS` (all systems). These are arguably the projects', but every Windows developer meets them through `mud`.

## Missing from the index

Most wanted first (projects blocked; Linux and Windows):

| Library | Blocks | How it is asked for |
|---|---|---|
| Vulkan headers and loader (`Vulkan`) | imgui's GLFW+Vulkan example, Sascha Willems' Vulkan examples (Linux), and every Vulkan project | `find_package(Vulkan)`: neither in the index nor on the system allowlist |
| GLEW | endless-sky | `find_package(GLEW)` |
| Cap'n Proto | Bitcoin Core (IPC, on by default on Linux) | `find_package(CapnProto)` |
| libgcrypt, gnutls | weechat | pkg-config |
| GTK 3, GLib, poppler, librsvg | xournalpp, textadept (its GTK front end on Linux) | pkg-config |
| libepoxy | mgba on Windows | its own module |
| PThreads4W | mosquitto on Windows | `find_package` |
| libmicrohttpd, xsltproc | mosquitto on Linux | pkg-config, a program |
| `sodium` and `UV` as names of libsodium and libuv | devilutionX, xmrig | `find_package` (the libraries are in the index) |

## Not on this system

- btop needs `std::ranges::to`, which GCC 13 (Ubuntu 24.04) lacks.
- flac needs `pandoc` for its man pages (on by default from a git checkout).
- angband on Windows needs `pkg-config`, which Windows does not have.
- notepad-plus-plus's CMake expects a Scintilla library built beforehand (`find_library(SCINTILLA_STATIC_LIBRARY)`).
- tic-80 compiles with warnings as errors, which this MSVC trips (C2220).
- grpc on Windows: abseil decides the compiler defaults to C++ < 17; to be looked at with the log (it may be `mud`'s).
- tidy-html5 on Windows failed writing its `.pdb` (LNK1201): a runner failure, to rerun.
- Linux image: Craft's bundled GLFW needs `libxxf86vm-dev` and SkyEmu `OpenGL::OpenGL` needs `libopengl-dev`, which the image lacked; both are now installed by the workflow for the next run.

## Results

Every project on every system that had finished, as `run.py --merge` prints it; the classes are the classifier's, before the hand review above.

| Project | Ref | System | Outcome | Adds | Build | Again | Test | Run | Class | First error |
|---|---|---|---|---|---:|---:|---|---|---|---|
| ada | v4.1.1 | linux | builds with no manifest |  | 4.5s | 0.0s | no tests | builds is the result |  |  |
| ada | v4.1.1 | windows | builds with no manifest |  | 6.1s | 0.2s | no tests | builds is the result |  |  |
| angband | 4.2.6 | linux | builds with no manifest |  | 6.4s | 0.1s | skipped | builds is the result |  |  |
| angband | 4.2.6 | windows | fails |  | 1.1s |  |  |  | not on this system: tool pkg-config | error: `angband` needs `pkg-config`, which is not installed |
| binaryen | version_134 | linux | builds with options |  | 5m58s | 0.1s | skipped | pass |  |  |
| binaryen | version_134 | windows | builds with options |  | 12m21s | 1.6s | skipped | pass |  |  |
| bitcoin | v32.1 | linux | fails | boost, sqlite3 | 3m54s |  |  |  | unclassified: | CMake Error at src/ipc/libmultiprocess/CMakeLists.txt:18 (message):   Cap'n Proto is required but was not found.    To resolve, choose one of the following:      - Install Cap'n Proto (version 1.0+ recommended)     - For Bitcoin Core compilation build with -DENABLE_IPC=OFF to disable multiprocess su |
| bitcoin | v32.1 | windows | builds after adds | boost, sqlite3 | 11m14s | 0.5s | skipped | pass |  |  |
| box2d | v3.2.0 | linux | fails |  | 17.9s |  |  |  | unclassified: | error: `implot` has no CMakeLists.txt |
| box2d | v3.2.0 | windows | fails |  | 14.9s |  |  |  | unclassified: | error: `implot` has no CMakeLists.txt |
| btop | v1.4.8 | linux | fails |  | 0.6s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:127 (message):   The compiler doesn't support std::ranges::to |
| ccache | v4.14.4 | linux | builds after adds | xxhash, zstd, doctest, hiredis | 1m31s | 0.0s | fail 48/56 | pass |  |  |
| ccache | v4.14.4 | windows | fails | xxhash, zstd | 40.5s |  |  |  | problem in mud: `ccache` requires `Zstd` version 1.3.4, which the built `zstd` does not satisfy | error: `ccache` requires `Zstd` version 1.3.4, which the built `zstd` does not satisfy |
| civetweb | v1.16 | linux | fails |  | 1.1s |  |  |  | unclassified: | ninja: error: 'third_party/lib/libcheck.a', needed by 'unittest/main-c-unit-test', missing and no known rule to make it |
| civetweb | v1.16 | windows | fails |  | 9.1s |  |  |  | unclassified: | ninja: error: 'third_party/lib/check.lib', needed by 'unittest/main-c-unit-test.exe', missing and no known rule to make it |
| cmake | v4.5.2 | linux | fails |  | 5.7s |  |  |  | unclassified: | CMake Error at Utilities/cmcurl/CMakeLists.txt:1007 (message):   Could not find OpenSSL.  Install an OpenSSL development package or   configure CMake with -DCMAKE_USE_OPENSSL=OFF to build without OpenSSL. |
| cmake | v4.5.2 | macos | fails |  | 14.4s |  |  |  | unclassified: | CMake Error at Source/Modules/CMakeBuildUtilities.cmake:116 (message):   CMAKE_USE_SYSTEM_ZLIB is ON but a zlib is not found! |
| cmake | v4.5.2 | windows | fails |  | 46.8s |  |  |  | unclassified: | CMake Error at Utilities/cmlibarchive/CMakeLists.txt:556 (MESSAGE):   CMake requires zlib to be available to libarchive |
| cmark | 0.31.2 | linux | builds with no manifest |  | 1.2s | 0.0s | pass (5) | pass |  |  |
| cmark | 0.31.2 | windows | builds with no manifest |  | 3.7s | 0.2s | pass (1) | pass |  |  |
| cppcheck | 2.23.1 | linux | builds with no manifest |  | 1m20s | 0.4s | no tests | pass |  |  |
| cppcheck | 2.23.1 | macos | builds with no manifest |  | 55.2s | 3.4s | no tests | pass |  |  |
| cppcheck | 2.23.1 | windows | builds with no manifest |  | 57.8s | 3.7s | no tests | pass |  |  |
| Craft | v1.0 | linux | fails |  | 0.5s |  |  |  | unclassified: | CMake Error at deps/glfw/CMakeLists.txt:225 (message):   The Xf86VidMode library and headers were not found |
| Craft | v1.0 | windows | fails | curl | 21.9s |  |  |  | problem in mud: index package `openssl` is built with `commands`, not on Windows | error: `openssl` is built with `commands`, which Windows does not support yet |
| devilutionX | 1.5.5 | linux | fails | sdl2 | 42.4s |  |  |  | missing from the index: sodium | error: `devilutionx` requires the CMake package `sodium`, which is neither a dependency nor in the index |
| devilutionX | 1.5.5 | windows | fails | sdl2 | 48.2s |  |  |  | missing from the index: sodium | error: `devilutionx` requires the CMake package `sodium`, which is neither a dependency nor in the index |
| dhewm3 | 1.5.5 | linux | builds after adds | openal-soft, sdl2 | 1m00s | 0.0s | skipped | builds is the result |  |  |
| dhewm3 | 1.5.5 | windows | fails | openal-soft | 2m01s |  |  |  | problem in mud: index package `openal-soft` fails at building | C:\s\h\src\openal-soft-8a6f3f1e8e4317ef\alc\alc.cpp(1784): error C3889: call to object of class type 'std::ranges::views::_Transform_fn': no matching call operator found |
| DirectXMesh | dec2026 | windows | builds with no manifest |  | 7.8s | 0.2s | skipped | pass |  |  |
| DirectXTex | dec2026 | windows | builds with no manifest |  | 32.5s | 0.2s | skipped | pass |  |  |
| doxygen | Release_1_18_0 | linux | builds with no manifest |  | 2m28s | 0.1s | skipped | pass |  |  |
| doxygen | Release_1_18_0 | windows | fails |  | 2.7s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python` is refused | error: `doxygen` requires the CMake package `Python`, which is neither a dependency nor in the index |
| duckdb | v2.0.1 | linux | builds with no manifest |  | 37m15s | 43.1s | skipped | pass |  |  |
| duckdb | v2.0.1 | macos | builds with no manifest |  | 19m40s | 2.8s | skipped | pass |  |  |
| duckdb | v2.0.1 | windows | fails |  | 18.5s |  |  |  | problem in mud: `CMakeLists.txt:4` calls find_package() before project(), before mud's toolchain and hook are loaded | error: `CMakeLists.txt:4` calls find_package() before project(), before mud's toolchain and hook are loaded |
| endless-sky | v0.11.4 | linux | fails | sdl2, libpng, libjpeg-turbo, libavif | 1m05s |  |  |  | missing from the index: GLEW | error: `endless-sky` requires the CMake package `GLEW`, which is neither a dependency nor in the index |
| endless-sky | v0.11.4 | windows | fails | sdl2, libpng, libjpeg-turbo, libavif | 1m24s |  |  |  | missing from the index: GLEW | error: `endless-sky` requires the CMake package `GLEW`, which is neither a dependency nor in the index |
| exiv2 | v0.28.9 | linux | fails | zlib, brotli, expat | 21.7s |  |  |  | unclassified: | CMake Error at cmake/Findinih.cmake:28 (message):   inih library not found |
| exiv2 | v0.28.9 | windows | fails | zlib, brotli, expat | 45.8s |  |  |  | unclassified: | CMake Error at cmake/Findinih.cmake:28 (message):   inih library not found |
| fastfetch | 2.73.0 | linux | builds with no manifest |  | 13.0s | 0.1s | no tests | pass |  |  |
| flac | 1.5.0 | linux | fails | libogg | 4.3s |  |  |  | not on this system: tool pandoc | CMake Error at CMakeLists.txt:312 (message):   Pandoc nor prebuild manpages are found.  Cannot install manpages.  Set   INSTALL_MANPAGES to OFF to build without man pages |
| flac | 1.5.0 | windows | fails | libogg | 16.9s |  |  |  | not on this system: tool pandoc | CMake Error at CMakeLists.txt:312 (message):   Pandoc nor prebuild manpages are found.  Cannot install manpages.  Set   INSTALL_MANPAGES to OFF to build without man pages |
| glslViewer | 5.5.0 | linux | builds with no manifest |  | 33.6s | 0.1s | skipped | builds is the result |  |  |
| glslViewer | 5.5.0 | macos | builds with no manifest |  | 35.8s | 0.1s | skipped | builds is the result |  |  |
| glslViewer | 5.5.0 | windows | fails |  | 2.0s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python3` is refused | error: `glslViewer` requires the CMake package `Python3`, which is neither a dependency nor in the index |
| grpc | v1.86.1 | linux | builds with no manifest |  | 24m53s | 0.4s | skipped | pass |  |  |
| grpc | v1.86.1 | windows | fails |  | 21.9s |  |  |  | unclassified: | CMake Error at third_party/abseil-cpp/CMake/AbseilDll.cmake:758 (message):   The compiler defaults to or is configured for C++ < 17.  C++ >= 17 is   required and Abseil and all libraries that use Abseil must use the same C++   language standard |
| HiGHS | v1.16.1 | linux | builds with no manifest |  | 1m28s | 0.0s | pass (3) | pass |  |  |
| HiGHS | v1.16.1 | windows | builds with no manifest |  | 2m24s | 0.2s | pass (3) | pass |  |  |
| i2pd | 3.0.0 | linux | fails | boost, openssl | 7m43s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:392 (target_link_libraries):   Target "libi2pd" links to:      ZLIB::ZLIB    but the target was not found.  Possible reasons include:      * There is a typo in the target name.     * A find_package call is missing for an IMPORTED target.     * An ALIAS target is missing |
| i2pd | 3.0.0 | windows | fails | boost | 5m48s |  |  |  | problem in mud: `i2pd` requires `boost_atomic` version 1.93.0, which the store's copy does not satisfy | error: `i2pd` requires `boost_atomic` version 1.93.0, which the store's copy does not satisfy |
| imgui-glfw-vulkan | v1.93.1 | linux | fails |  | 0.7s |  |  |  | missing from the index: Vulkan | error: `example_glfw_vulkan` requires the CMake package `Vulkan`, which is neither a dependency nor in the index |
| imgui-glfw-vulkan | v1.93.1 | windows | fails |  | 2.0s |  |  |  | missing from the index: Vulkan | error: `example_glfw_vulkan` requires the CMake package `Vulkan`, which is neither a dependency nor in the index |
| ioquake3 | 2d3151f65e23f5959020ba030d68db546b6729f5 | linux | fails | sdl2 | 30.3s |  |  |  | problem in mud: a nested CMake (ExternalProject) cannot find mud's Ninja | CMake Error: CMake was unable to find a build program corresponding to "Ninja".  CMAKE_MAKE_PROGRAM is not set.  You probably need to select a different build tool. |
| ioquake3 | 2d3151f65e23f5959020ba030d68db546b6729f5 | windows | builds with no manifest |  | 26.7s | 0.3s | skipped | builds is the result |  |  |
| jolt | v5.7.0 | linux | builds with options |  | 55.3s | 0.0s | skipped | pass |  |  |
| jolt | v5.7.0 | windows | builds with options |  | 1m18s | 0.2s | skipped | pass |  |  |
| jsonnet | v0.22.0 | linux | builds with no manifest |  | 28.5s | 0.1s | pass (57) | pass |  |  |
| jsonnet | v0.22.0 | windows | fails |  | 18.3s |  |  |  | unclassified: | ninja: error: build.ninja:412: multiple rules generate jsonnet.lib |
| libarchive | v3.8.11 | linux | builds with no manifest |  | 29.0s | 0.1s | fail 1134/1137 | pass |  |  |
| libarchive | v3.8.11 | windows | builds with no manifest |  | 3m07s | 0.2s | timeout (1137) | pass |  |  |
| lighttpd | lighttpd-1.4.85 | linux | builds with no manifest |  | 8.6s | 0.0s | pass (9) | pass |  |  |
| lighttpd | lighttpd-1.4.85 | macos | fails |  | 9.7s |  |  |  | unclassified: | CMake Error at src/CMakeLists.txt:601 (message):   pcre2.h couldn't be found |
| llama.cpp | v1.2.0 | linux | builds with no manifest |  | 4m33s | 0.1s | skipped | pass |  |  |
| llama.cpp | v1.2.0 | windows | builds with no manifest |  | 2m50s | 0.2s | skipped | pass |  |  |
| llvm-clang | llvmorg-23.1.8 | windows | fails |  | 23.0s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python3` is refused | error: `llvm-clang` requires the CMake package `Python3`, which is neither a dependency nor in the index |
| luau | 0.751 | linux | builds with no manifest |  | 3m23s | 0.0s | no tests | pass |  |  |
| luau | 0.751 | windows | fails |  | 28.7s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python3` is refused | error: `luau` requires the CMake package `Python3`, which is neither a dependency nor in the index |
| mgba | 0.10.5 | linux | builds after adds | zlib | 23.8s | 0.1s | skipped | fail (exit 2) |  |  |
| mgba | 0.10.5 | macos | fails | zlib | 16.2s |  |  |  | unclassified: header fp.h not found | /Users/runner/work/_temp/s/w/mgba/mgba/src/third-party/libpng/scripts/../pngpriv.h:527:16: fatal error: 'fp.h' file not found |
| mgba | 0.10.5 | windows | fails | zlib | 18.8s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:747 (message):   Windows requires epoxy module! |
| mosquitto | v2.1.4 | linux | fails | cjson, openssl, sqlite3 | 2m01s |  |  |  | missing from the index: libmicrohttpd (pkg-config) | CMake Error at man/CMakeLists.txt:56 (message):   xsltproc not found: manpages cannot be built |
| mosquitto | v2.1.4 | windows | fails | cjson | 9.6s |  |  |  | missing from the index: PThreads4W | error: `mosquitto` requires the CMake package `PThreads4W`, which is neither a dependency nor in the index |
| nanomq | 0.25.7 | linux | builds with no manifest |  | 18.2s | 0.1s | no tests | pass |  |  |
| nanomq | 0.25.7 | macos | builds with no manifest |  | 19.5s | 0.1s | no tests | pass |  |  |
| nanomq | 0.25.7 | windows | builds with no manifest |  | 46.3s | 0.3s | no tests | pass |  |  |
| neovim | v0.13.0 | linux | fails |  | 0.2s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:196 (message):   Failed to find a Lua 5.1-compatible interpreter |
| neovim | v0.13.0 | windows | fails |  | 1.2s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:196 (message):   Failed to find a Lua 5.1-compatible interpreter |
| ninja | v1.13.2 | linux | builds with no manifest |  | 31.0s | 0.0s | pass (1) | pass |  |  |
| ninja | v1.13.2 | windows | builds with no manifest |  | 1m03s | 0.2s | pass (1) | pass |  |  |
| notepad-plus-plus | v8.9.9.1 | windows | fails |  | 1.9s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:405 (find_library):   Could not find SCINTILLA_STATIC_LIBRARY using the following names:   libscintilla |
| ogre | v14.6.4 | linux | fails |  | 3.7s |  |  |  | problem in mud: downloads during configure, which mud blocks | CMake Error at CMake/Dependencies.cmake:118 (message):   Downloading   https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz   failed: "Could not connect to server" |
| ogre | v14.6.4 | windows | fails |  | 29.7s |  |  |  | problem in mud: downloads during configure, which mud blocks | CMake Error at CMake/Dependencies.cmake:118 (message):   Downloading   https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz   failed: "Could not connect to server" |
| opencv | 5.1.0 | linux | builds with options |  | 6m29s | 0.1s | skipped | pass |  |  |
| opencv | 5.1.0 | windows | builds with options |  | 15m50s | 0.5s | skipped | pass |  |  |
| openrct2 | v0.5.8 | linux | fails |  | 3.7s |  |  |  | problem in mud: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded | error: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded |
| openrct2 | v0.5.8 | windows | fails |  | 21.7s |  |  |  | problem in mud: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded | error: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded |
| protobuf | v37.1 | linux | builds with options |  | 9m05s | 0.1s | skipped | pass |  |  |
| protobuf | v37.1 | windows | builds with options |  | 9m48s | 0.2s | skipped | pass |  |  |
| quickjs-ng | v0.18.0 | linux | builds with no manifest |  | 10.5s | 0.0s | no tests | pass |  |  |
| quickjs-ng | v0.18.0 | windows | builds with no manifest |  | 12.7s | 0.1s | no tests | pass |  |  |
| raylib-examples | 6.2 | linux | builds with options |  | 12.6s | 0.0s | skipped | builds is the result |  |  |
| raylib-examples | 6.2 | windows | builds with options |  | 52.8s | 0.2s | skipped | builds is the result |  |  |
| sdl-tests | release-3.4.22 | linux | builds with options |  | 38.4s | 0.1s | skipped | builds is the result |  |  |
| sdl-tests | release-3.4.22 | windows | builds with options |  | 38.0s | 0.3s | skipped | builds is the result |  |  |
| shaderc | v2026.5 | linux | builds with options |  | 5m11s | 0.1s | skipped | pass |  |  |
| shaderc | v2026.5 | windows | fails |  | 20.1s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python` is refused | error: `shaderc` requires the CMake package `Python`, which is neither a dependency nor in the index |
| SkyEmu | v5 | linux | fails |  | 16.1s |  |  |  | missing from the index: bcm_host (pkg-config) | CMake Error at CMakeLists.txt:259 (target_link_libraries):   The link interface of target "sokol" contains:      OpenGL::OpenGL    but the target was not found.  Possible reasons include:      * There is a typo in the target name.     * A find_package call is missing for an IMPORTED target.     * An |
| SkyEmu | v5 | windows | builds with no manifest |  | 2m00s | 0.3s | skipped | builds is the result |  |  |
| slang | v12.2 | linux | fails |  | 1.9s |  |  |  | problem in mud: index package `boost_regex`: installs nothing | error: `boost_regex` installs nothing |
| slang | v12.2 | windows | fails |  | 1.1s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python` is refused | error: `slang` requires the CMake package `Python`, which is neither a dependency nor in the index |
| squirrel | v3.2 | linux | builds with no manifest |  | 2.6s | 0.0s | no tests | pass |  |  |
| squirrel | v3.2 | windows | builds with no manifest |  | 5.5s | 0.2s | no tests | timeout (exit 1) |  |  |
| teraterm | v5.7.2 | windows | fails |  | 1.6s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:12 (message):   CMAKE_GENERATOR_PLATFORM must be Win32, x64, or ARM64   (CMAKE_GENERATOR_PLATFORM=) |
| textadept | textadept_13.1 | linux | fails |  | 0.4s |  |  |  | missing from the index: gtk+-3.0 (pkg-config) | CMake Error at CMakeLists.txt:44 (message):   No suitable UI found. |
| textadept | textadept_13.1 | macos | fails |  | 1.5s |  |  |  | problem in mud: a FetchContent declaration named `lua` from another source | error: `lua`, declared from https://lua.org/ftp/lua-5.5.1.tar.gz, has the name of the index package `lua`, whose source is another |
| textadept | textadept_13.1 | windows | fails |  | 1.8s |  |  |  | problem in mud: a FetchContent declaration named `lua` from another source | error: `lua`, declared from https://lua.org/ftp/lua-5.5.1.tar.gz, has the name of the index package `lua`, whose source is another |
| tic-80 | v1.4.1 | linux | builds with no manifest |  | 10.2s | 0.1s | skipped | builds is the result |  |  |
| tic-80 | v1.4.1 | windows | fails |  | 40.3s |  |  |  | unclassified: | C:\s\w\tic-80\tic-80\src\studio\studio.c(2082): error C2220: the following warning is treated as an error |
| tidy-html5 | 5.8.0 | linux | builds with no manifest |  | 2.5s | 0.0s | no tests | pass |  |  |
| tidy-html5 | 5.8.0 | windows | fails |  | 4.3s |  |  |  | unclassified: | LINK : fatal error LNK1201: error writing to program database 'C:\s\w\tidy-html5\tidy-html5\.mud\build\dev\tidyd.pdb'; check for insufficient disk space, invalid path, or insufficient privilege |
| timg | v1.6.3 | linux | fails |  | 0.2s |  |  |  | missing from the index: libdeflate (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libsixel |
| tracy | v0.15.1 | linux | fails |  | 36.8s |  |  |  | problem in mud: index package `ppqsort` fails at configuring | CMake Error at cmake/CPM.cmake:19 (file):   file DOWNLOAD cannot compute hash on failed download      from url: "https://github.com/cpm-cmake/CPM.cmake/releases/download/v0.38.7/CPM.cmake"     status: [7;"Could not connect to server"] |
| tracy | v0.15.1 | windows | fails |  | 50.2s |  |  |  | problem in mud: index package `ppqsort` fails at configuring | CMake Error at cmake/CPM.cmake:19 (file):   file DOWNLOAD cannot compute hash on failed download      from url: "https://github.com/cpm-cmake/CPM.cmake/releases/download/v0.38.7/CPM.cmake"     status: [7;"Could not connect to server"] |
| transmission | 4.1.5 | linux | fails | curl | 1m18s |  |  |  | problem in mud: a nested CMake (ExternalProject) cannot find mud's Ninja | CMake Error: CMake was unable to find a build program corresponding to "Ninja".  CMAKE_MAKE_PROGRAM is not set.  You probably need to select a different build tool. |
| transmission | 4.1.5 | windows | fails | curl | 14.8s |  |  |  | problem in mud: index package `openssl` is built with `commands`, not on Windows | error: `openssl` is built with `commands`, which Windows does not support yet |
| uncrustify | uncrustify-0.84.0 | linux | builds with no manifest |  | 27.4s | 0.1s | pass (14) | pass |  |  |
| uncrustify | uncrustify-0.84.0 | windows | fails |  | 27.4s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python3` is refused | error: `uncrustify` requires the CMake package `Python3`, which is neither a dependency nor in the index |
| upx | v5.3.1 | linux | builds with no manifest |  | 18.5s | 0.0s | pass (1500) | pass |  |  |
| upx | v5.3.1 | windows | builds with no manifest |  | 24.2s | 0.2s | pass (1599) | pass |  |  |
| UVAtlas | oct2025 | windows | builds with no manifest |  | 7.1s | 0.2s | skipped | fail (exit 2) |  |  |
| vulkan-examples | 4415c09b08f3042d12c018944cc6641e1cca07d3 | linux | fails |  | 3.4s |  |  |  | unclassified: | CMake Error at /s/h/hook/mud-hook-bdbc794bce7386b2.cmake:1724:EVAL:8:EVAL:1 (_find_library):   Could not find Vulkan_LIBRARY using the following names: vulkan |
| vulkan-examples | 4415c09b08f3042d12c018944cc6641e1cca07d3 | windows | builds with no manifest |  | 4m11s | 0.3s | skipped | builds is the result |  |  |
| wabt | 1.0.42 | linux | builds with no manifest |  | 1m10s | 0.2s | no tests | pass |  |  |
| wabt | 1.0.42 | windows | fails |  | 32.5s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python3` is refused | error: `wabt` requires the CMake package `Python3`, which is neither a dependency nor in the index |
| weechat | v4.10.6 | linux | fails |  | 0.7s |  |  |  | missing from the index: libgcrypt (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libgcrypt>=1.8.0 |
| weechat | v4.10.6 | macos | fails |  | 2.2s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libgcrypt>=1.8.0 |
| woof | woof_16.0.0 | linux | builds after adds | sdl3, openal-soft | 1m58s | 0.0s | skipped | builds is the result |  |  |
| woof | woof_16.0.0 | macos | builds after adds | sdl3, openal-soft | 1m28s | 0.0s | skipped | builds is the result |  |  |
| woof | woof_16.0.0 | windows | fails | sdl3, openal-soft | 2m08s |  |  |  | problem in mud: index package `openal-soft` fails at building | C:\s\h\src\openal-soft-8a6f3f1e8e4317ef\alc\alc.cpp(1784): error C3889: call to object of class type 'std::ranges::views::_Transform_fn': no matching call operator found |
| xmrig | v6.27.0 | linux | fails | hwloc | 13.0s |  |  |  | missing from the index: UV | error: `xmrig` requires the CMake package `UV`, which is neither a dependency nor in the index |
| xmrig | v6.27.0 | windows | fails | hwloc | 3.0s |  |  |  | problem in mud: index package `hwloc` is built with `commands`, not on Windows | error: `hwloc` is built with `commands`, which Windows does not support yet |
| xournalpp | v1.3.8 | linux | fails |  | 40.6s |  |  |  | missing from the index: glib-2.0 (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - glib-2.0 >= 2.32.0    - gtk+-3.0 >= 3.18.9    - poppler-glib >= 0.41.0    - gthread-2.0 >= 2.4.0    - libxml-2.0 >= 2.0.0 |
| yquake2 | QUAKE2_8_70 | linux | fails | sdl3, curl | 2m50s |  |  |  | unclassified: header curl/curl.h not found | /s/w/yquake2/yquake2/src/client/header/../curl/header/download.h:35:10: fatal error: curl/curl.h: No such file or directory |
| yquake2 | QUAKE2_8_70 | windows | fails | sdl3, curl | 50.5s |  |  |  | problem in mud: index package `openssl` is built with `commands`, not on Windows | error: `openssl` is built with `commands`, which Windows does not support yet |
| z3 | z3-5.5.0 | linux | builds with no manifest |  | 14m17s | 0.1s | skipped | pass |  |  |
| z3 | z3-5.5.0 | windows | fails |  | 28.3s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python3` is refused | error: `z3` requires the CMake package `Python3`, which is neither a dependency nor in the index |
| znc | znc-1.10.3 | linux | builds with no manifest |  | 41.9s | 0.0s | no tests | pass |  |  |
| zopfli | zopfli-1.0.3 | linux | builds with no manifest |  | 1.5s | 0.0s | no tests | pass |  |  |
| zopfli | zopfli-1.0.3 | windows | builds with no manifest |  | 4.0s | 0.2s | no tests | pass |  |  |
