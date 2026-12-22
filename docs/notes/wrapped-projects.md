# Wrapped mode on real projects

75 open-source CMake projects built with `mud` in wrapped mode, with their `CMakeLists.txt` unchanged, on Linux x86-64, macOS arm64 and Windows, by [tests/sweep/run.py](../../tests/sweep/run.py) in GitHub Actions ([sweep.yml](../../.github/workflows/sweep.yml)).

**Which `mud`.** Sweep run [50840141639](https://github.com/flicksell/mudskipper/actions/runs/50840141639) on `main` at f136ab1, with the index built into that `mud`. GitHub never started eight macOS jobs ("not acquired by Runner", capacity); they were run again on the same run id, as attempts 2 and 3, on the same commit, so every number below is from one `mud`. `main` is now at 4cf7ed2, which adds Windows recipes to the index (luajit, libsodium, glad, opencv, openal-soft, cryptopp, hwloc, libusb, icu, gmp, ffmpeg and others) and drops a lower recipe when a system table chooses another way to build; the four failures those should fix are marked "likely fixed since, not re-run". The previous sweep, compared with below, is runs [50532069534](https://github.com/flicksell/mudskipper/actions/runs/50532069534) and [50637064493](https://github.com/flicksell/mudskipper/actions/runs/50637064493), on 33dec79 and e274433.

## How it is measured

- **Machines.** Standard GitHub runners, 4 cores (3 on macOS). Linux in a bare `ubuntu:24.04` image with GCC 13, git, Python, `flex`, `bison`, `pkg-config` and the development packages of the Linux system allowlist (OpenGL, EGL, GLES, X11 and its extensions, Wayland, ALSA, PulseAudio, udev, D-Bus, xkbcommon), and no other library: the runner's own image has the headers of dozens of libraries in `/usr/include`, which the compiler finds whatever `mud`'s search restrictions say. macOS 15 with Apple Clang and the Xcode command line tools. Windows (`windows-latest`, MSVC 14.52) outside a developer prompt. `mud` downloads its own CMake 4.5.1 and Ninja. `mud` is built once per system and shared with the jobs; each job has its own `MUD_HOME`. No Vulkan SDK on any machine.
- **Projects** ([tests/sweep/projects.toml](../../tests/sweep/projects.toml)): the 72 of the previous sweep (the 45 of the hand sweeps at their tags; 11 large projects with few external libraries; 11 game and graphics projects; 5 Windows-first projects), and three web frameworks since: drogon (all three systems), userver's core alone (Linux, macOS) and userver with drivers (Linux). Godot (SCons) and Unreal Engine (its own build tool) do not build with CMake and are not in the list. A project runs only on the systems it supports with that system's usual compiler: 70 on Linux, 69 on macOS, 66 on Windows.
- **Per project:** a shallow clone at the tag; what the project's instructions install outside `mud` (`setup`: userver's Python packages) and the index libraries they name (`add`: drogon's and userver's), as a user would; `mud build` with no manifest; while it fails with a help line naming `mud add <name>`, that `mud add` and `mud build` again. Eight projects whose instructions set options (LLVM, shaderc, Jolt, OpenCV, protobuf, binaryen, raylib's examples, SDL's tests) and userver get a manifest with those `[cmake] options` first. Then a second `mud build` with nothing changed (timed), `mud test` (15-minute cap; not for the large and GUI projects), and the project's `--version` or `--help`; a GUI program or game is never started, and "builds" is the result. Caps: 25 minutes for a small project, 45 for a medium one, 150 for a large one, 300 for LLVM. Debug, except LLVM (Release).
- **Classification.** By hand from the logs, below. `run.py`'s own classes were mostly `unknown` this time: `mud`'s errors had changed under it.

To repeat: `gh workflow run sweep.yml -f projects=<names, or name@system>`, then `gh run download <id> -p 'sweep-*'` into a folder and `python3 tests/sweep/run.py --merge <folder> [<later folder>...] --out <dir>` (a later folder's result of a project and system wins; failures are classified again from their logs).

### What the sweep missed

`mud` now ends the error of a refused optional lookup with the fix, `help: mud answered `OpenSSL` "not found": mud add openssl; `mud init` writes ...`. The sweep's pattern for that line wanted the command at the end of the line or before a comma, so it stopped at the `;`, and on Windows at the `\r` that ends every line of a log. In 18 failures (12 projects) `mud` named the next step and the sweep did not take it; they are counted as failures below, in a class of their own, because it is not known what the next build would have done. `run.py` reads both forms now (with tests); it was not run again.

## Summary

| | Linux | macOS | Windows |
|---|---:|---:|---:|
| **Built** | **47 / 70** | **45 / 69** | **34 / 66** |
| with no manifest | 28 | 26 | 22 |
| with the project's own options | 8 | 8 | 8 |
| after `mud add` (adds) | 11 (34) | 11 (34) | 4 (16) |
| Failed: `mud` named the fix, the sweep did not follow it | 5 | 5 | 8 |
| Failed: problem in `mud` | 7 | 7 | 7 |
| Failed: missing or broken index entry | 3 | 3 | 4 (likely fixed since) |
| Failed: a tool or platform package the machine lacks | 7 | 6 | 4 |
| Failed: the project's own, or this compiler's | 1 | 3 | 9 |
| Failed: time cap or runner | 0 | 0 | 0 |

"After `mud add`" counts the libraries drogon's and userver's instructions name (7 to 13 each) with the ones `mud` asked for. Of the 72 projects of the previous sweep alone, with the three frameworks left out:

| The 72 | Linux | macOS | Windows |
|---|---:|---:|---:|
| Built | 46 / 67 | 44 / 67 | 33 / 65 |
| with no manifest | 28 | 26 | 22 |
| with the project's own options | 8 | 8 | 8 |
| after `mud add` (adds) | 10 (25) | 10 (25) | 3 (8) |

## Before and after

The 72 projects, previous sweep (33dec79 and e274433) against this one (f136ab1):

| Built | Linux | macOS | Windows |
|---|---:|---:|---:|
| Previous sweep | 40 / 67 | 38 / 67 | 25 / 65 |
| This sweep | 46 / 67 | 44 / 67 | 33 / 65 |
| Now building | +6 | +6 | +9 |
| No longer building | 0 | 0 | 1 |

Now building (21 project-systems, 15 projects):

- bitcoin (Linux, macOS): Cap'n Proto is in the index (`mud add boost sqlite3 capnproto`).
- exiv2 (Linux, macOS): inih with its `INIReader` library.
- i2pd (Linux, macOS): `mud` names zlib, which the project's optional lookup needed.
- xmrig (Linux, macOS): `UV` is a name of libuv.
- yquake2 (Linux, Windows): FindCURL's variables are set after the store answers.
- transmission (Linux, macOS): an `ExternalProject` sub-build finds `mud`'s Ninja.
- dhewm3 (macOS): static SDL2 brings its frameworks.
- LLVM, shaderc, z3, luau, wabt, glslViewer, uncrustify (Windows): Python is found on Windows.
- ccache (Windows): the version check of `Zstd` passes.

No longer building: **ioquake3 on Windows.** It built before because the runner's own `ninja` was on `PATH`; now `mud` gives a nested build its Ninja and puts its own folder first in `CMAKE_MODULE_PATH`, which ioquake3 forwards to its QVM tools' sub-build as one `-D` argument, so the list is split and the project's module folder is lost (problem B below). It fails the same way on Linux and macOS, where it failed before on Ninja.

## Large projects

`mud build` wall time with every dependency built from nothing, and a second `mud build` with nothing changed; the project's program was run after each (`clang --version`, `duckdb --version`, `protoc --version`) and passed. Shared runners vary from run to run by a third or more (gRPC on Linux: 24m54s last time, 37m34s now).

| Project | Linux | again | macOS | again | Windows | again |
|---|---:|---:|---:|---:|---:|---:|
| LLVM 23.1.8, clang only, Release | 63m18s | 0.5s | 54m59s | 1.5s | **90m58s** | 1.4s |
| DuckDB 2.0.1 | 36m43s | 43.0s | 18m35s | 2.7s | fails: MSVC 14.52 compile error (project) | |
| gRPC 1.86.1, with its own abseil, protobuf, re2, c-ares, BoringSSL | 37m34s | 0.6s | 23m27s | 0.7s | fails: needs `CMAKE_CXX_STANDARD=17` on MSVC (project) | |
| z3 5.5.0 | 19m27s | 0.1s | 8m53s | 0.1s | 15m55s | 0.2s |
| Bitcoin Core 32.1 | 14m21s after `mud add boost sqlite3 capnproto` | 0.5s | 7m07s, the same | 0.5s | 11m20s after `mud add boost sqlite3` | 0.6s |
| OpenCV 5.1.0, no tests | 6m48s | 0.2s | 7m37s | 0.3s | 13m08s | 0.5s |
| protobuf 37.1 | 5m51s | 0.1s | 8m13s | 0.1s | 9m52s | 0.3s |
| shaderc 2026.5 with glslang and SPIRV-Tools | 5m19s | 0.1s | 3m06s | 0.2s | 7m07s | 0.4s |
| binaryen 134 | 5m13s | 0.1s | 6m36s | 0.2s | 11m49s | 1.0s |
| llama.cpp 1.2.0 | 3m07s | 0.1s | 3m41s | 0.4s | 4m24s | 0.3s |
| Sascha Willems' Vulkan examples | fails: no Vulkan on the machine | | the same | | 4m49s | 1.1s |
| Jolt Physics 5.7.0, samples off | 55s | 0.0s | 1m10s | 0.2s | 1m18s | 0.2s |
| CMake 4.5.2 | fails: `mud add openssl` named, not followed | | `mud add zlib` named | | `mud add zlib` named | |
| userver 3.3, core | fails after 15m42s at `re2::re2` (H) | | fails: asks for `brew` (project) | | | |
| Ogre 14.6.4 | fails: a download with no hash (E) | | the same | | the same | |
| OpenRCT2 0.5.8 | fails: fontconfig's build needs `gperf` | | fails: discord-rpc not in the index | | fails: `mud add libzip` named | |

LLVM with clang now builds on all three systems. Every second build with nothing changed takes under 3 s, except DuckDB on Linux (43 s: its own generators run again).

## The eight problems of the previous sweep

| | Problem | Now | Evidence in this run, and the check on a Mac |
|---|---|---|---|
| 1 | A lookup of an index library refused without naming it | **closed** | Every such failure now has `Missing <name> (<kind>, optional): mud add <x>` lines and a help naming the first (cmake, i2pd, exiv2, timg, lighttpd, neovim, textadept, transmission, endless-sky, mgba, openrct2, weechat); i2pd and exiv2 build on Linux and macOS through it. The reproduction (`find_package(ZLIB)`, then a fatal error) now ends with `help: mud answered `ZLIB` "not found": mud add zlib`. What is left is the sweep's (above). |
| 2 | No Python on Windows | **closed** | LLVM, shaderc, z3, luau, wabt, glslViewer and uncrustify build on Windows; doxygen, slang and DuckDB get past it. |
| 3 | Index entries that do not build or do not answer | **mostly closed** | curl's variables (yquake2 on Linux and Windows), `sodium` and `UV` (devilutionX gets past libsodium; xmrig on Linux and macOS), inih's `INIReader` (exiv2), the version checks (ccache on Windows; i2pd gets past Boost), static SDL2 on macOS (dhewm3): all build. openal-soft with MSVC and hwloc on Windows failed in this run; both have Windows recipes on `main` since (likely fixed, not re-run). Boost's regex for slang turned out to be problem D. |
| 4 | Downloads during configure | **open, by design; explained** | A download with a hash is now fetched; Ogre's have none and still stop, now with a help that says so and what to do. tracy now stops on problem A. |
| 5 | Ninja only | **open (the projects')** | jsonnet, tidy-html5, Tera Term (Windows) and civetweb (all three) fail as before. |
| 6 | FetchContent declarations mud cannot take | **closed** | Box2D gets past `implot` (a source without a CMake build), and textadept past its own `lua`; both now stop on problems C and A. The two reproductions build. |
| 7 | A nested CMake cannot find mud's Ninja | **closed** | transmission builds on Linux and macOS; the reproduction builds. It opened problem B. |
| 8 | `find_package` of a tool before `project()` | **closed** | OpenRCT2 gets past it on all three; the reproduction builds. |

## Failures by cause

Every failure of this run, by cause, the cause with most projects first. A `mud` problem that is new or still open has the smallest `CMakeLists.txt` that reproduces it, taken from the failing project; "checked" means it was run with `mud` built from `main` at 4cf7ed2 (which differs from f136ab1 only in index entries) in an empty folder on a Mac and fails the same way.

### The eight projects of A to D, G and minizip, after the fixes

Built again with the fixes. Linux and Windows: sweep run [51029810650](https://github.com/flicksell/mudskipper/actions/runs/51029810650), at 3e7a366. macOS had few runners that day, so its results come from earlier commits of the same fixes: [50926227723](https://github.com/flicksell/mudskipper/actions/runs/50926227723) and [50922193150](https://github.com/flicksell/mudskipper/actions/runs/50922193150) at ecf1a2f (box2d, tracy, textadept; devilutionX), and [50914636152](https://github.com/flicksell/mudskipper/actions/runs/50914636152) at c18187d (ioquake3, endless-sky). slang and Craft were not run on macOS.

| Project | Linux | macOS | Windows |
|---|---|---|---|
| ioquake3 (B) | fails → **builds** | fails → **builds** | fails → **builds** |
| box2d (C) | fails → **builds** | fails → **builds** | fails → **builds** |
| devilutionX (A) | fails → **builds** | past its nine populates; its own old libpng includes `fp.h`, which the SDK no longer has (as mGBA's) | past them; MSVC 14.52 does not compile its own fmt (C2653, `stdext`) |
| tracy (A) | past every populate; its CMake downloads pandoc into `~/.cache/tracy`, outside the build folder, which `mud` names and does not do. It has no option against it, but uses a pandoc 3.12.1 that its `find_program` finds | the same | past every populate; the index's tidy-html5 does not install (`tidy-static.pdb`) |
| textadept (A) | stops before its populate, as before: no Qt, GTK or curses; with `mud add qt`, building Qt takes longer than the 25 minutes | its populate is answered; then sources its `PATCH_COMMAND`s create are missing (`cdk`'s `slider.c`) | its populate is answered; with `mud add qt`, building Qt takes longer than the 25 minutes |
| slang (D) | past Boost.Regex; the index's mimalloc fails a leak check (`-lmimalloc` in its `mimalloc.pc`) | not run | past Boost.Regex; it wants the target `mimalloc-obj` of a mimalloc built inside it |
| Craft (G) | no `GL/glu.h` on the runner, as before | not run (built before) | never links curl with MSVC, as before |
| endless-sky (minizip) | past minizip; libmad is not in the index | the same | past OpenAL; asks for minizip under vcpkg's name, `unofficial-minizip` |

### `mud` named the fix, the sweep did not follow it: 12 projects (18 project-systems)

cmake (all three: OpenSSL in its curl, zlib in its libarchive), neovim (all three: `mud add luajit` for its Lua interpreter), timg (Linux, macOS: libsixel), weechat (Linux, macOS: libgcrypt), exiv2 (Windows: inih), i2pd (Windows: zlib), endless-sky (Windows: openal-soft), lighttpd (macOS: pcre2), mgba (Windows: libepoxy), textadept (Linux: Qt or ncurses for its UI), transmission (Windows: fast-float, then a crypto library), openrct2 (Windows: libzip). Not problems in `mud`: the next build of each is not known.

### A. `FetchContent_Populate` is not answered: 3 projects (7 project-systems), fixed

A `FetchContent_Populate` call downloads, which the offline configure stops; `mud` answers `FetchContent_MakeAvailable` from the store but not `FetchContent_Populate`, and says so. CPM.cmake before 0.40 populates this way. tracy (all three: PPQSort's CPM 0.38 populates `PackageProject.cmake`), devilutionX (Linux, macOS: its libpng and 8 more), textadept (macOS, Windows: scintillua and others).

```cmake
cmake_minimum_required(VERSION 3.24)
project(populate NONE)
include(FetchContent)
FetchContent_Declare(pp URL https://github.com/TheLartians/PackageProject.cmake/archive/refs/tags/v1.8.0.tar.gz)
FetchContent_GetProperties(pp)
if(NOT pp_POPULATED)
  FetchContent_Populate(pp)
endif()
include(${pp_SOURCE_DIR}/CMakeLists.txt)
```

Checked: `mud stopped a download it made: `pp` with FetchContent_Populate`, help "mud answers FetchContent_MakeAvailable but not FetchContent_Populate (CPM.cmake before 0.40 uses it)".

**Fixed** ([wrapped.md](../contracts/wrapped.md), "FetchContent_Populate"; [interception.md](../contracts/interception.md), "Downloads during a configure"). The hook cannot stand in for `FetchContent_Populate` (CMake reads `FetchContent.cmake` again at every `include(FetchContent)`), so `mud` finds the call from CMake's trace and answers it with CMake's own `FETCHCONTENT_SOURCE_DIR_<NAME>`: the declared source is pinned in the lockfile (`populate = "<name>"`), fetched, never built, and the next configure is handed it. In the project's configure that is a declared package; in a dependency's (PPQSort's `PackageProject.cmake`) a package `<dependency>-<name>` the dependency is built against. Not answered: the form that names its source in the call itself, which CMake gives no folder to. Still open behind it: textadept's `PATCH_COMMAND`s (its `src/*.patch` files add the sources `cdk` and `termkey` are compiled from), which `mud` does not run. Tests: `FetchContentPopulate` in [test_fetchcontent_declared.py](../../tests/e2e/test_fetchcontent_declared.py), `test_fetchcontent_populate_during_configure_is_given_a_pinned_source` in [test_intercept_env_allowlists.py](../../tests/e2e/test_intercept_env_allowlists.py).

### B. `mud`'s folder in `CMAKE_MODULE_PATH` breaks a project that forwards it: 1 project (3 project-systems), fixed

`mud` puts its hook's module folder first in the project's `CMAKE_MODULE_PATH`. ioquake3 passes `-DCMAKE_MODULE_PATH=${CMAKE_MODULE_PATH}` in the `CMAKE_ARGS` of an `ExternalProject_Add`, where a list is split at its `;`, so the sub-build gets `mud`'s folder alone and "Ignoring extra path from command line" for its own: `include could not find requested file: utils/set_output_dirs`. With one entry, as without `mud`, it works.

```cmake
cmake_minimum_required(VERSION 3.20)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
project(ep C)
include(ExternalProject)
ExternalProject_Add(tool SOURCE_DIR ${CMAKE_SOURCE_DIR}/tool
  CMAKE_ARGS -DCMAKE_MODULE_PATH=${CMAKE_MODULE_PATH}
  INSTALL_COMMAND "")
```

with `cmake/helper.cmake` and a `tool/CMakeLists.txt` that does `include(helper)`. Checked: fails under `mud` with "include could not find requested file"; plain `cmake -G Ninja` builds it.

**Fixed**: in the project's own configure the hook no longer touches `CMAKE_MODULE_PATH`, which the project's CMake reads as it set it: ioquake3 forwards it to an `ExternalProject`, and stlink (held-out N11) sets it to one folder and includes `${CMAKE_MODULE_PATH}/get_version.cmake`, which no place in the list could keep working. In a dependency's configure the folder of `include(Find<Name>)` stand-ins is still there, appended rather than first (CMake reads its own modules after every folder of the path, so it stands in front of them anyway). What changed: an `include(Find<Name>)` in the project's CMake reads the module CMake finds, under the search restrictions, and is not answered from the store; its `find_package` calls are, as before. Tests: `test_a_module_path_handed_to_an_external_project_keeps_the_projects_folder` and `test_a_module_path_set_to_one_folder_stays_that_folder` in [test_wrapped_errors.py](../../tests/e2e/test_wrapped_errors.py), fixtures `wrapped/ioquake3-shape` and `wrapped/stlink-shape`.

### C. The index entry's submodules applied to an older declared version: 1 project (3 project-systems), fixed

Box2D's samples declare nativefiledialog-extended at `v1.3.0`. The index entry of that library (at `v1.4.1`) has `submodules = ["3ps/wayland-protocols"]`, which `v1.4.1` has and `v1.3.0` does not, and `mud` stops: "`3ps/wayland-protocols` is not a submodule of ... at fc168e86 (help: the repository has no submodules)".

```cmake
cmake_minimum_required(VERSION 3.24)
project(nfdr C CXX)
include(FetchContent)
FetchContent_Declare(nfd GIT_REPOSITORY https://github.com/btzy/nativefiledialog-extended.git GIT_TAG v1.3.0)
FetchContent_MakeAvailable(nfd)
```

Checked.

**Fixed**: a declared package gets, of the submodules its index entry lists, those its commit has; a listed path the declared commit lacks is left out instead of stopping the fetch. Test: `test_the_index_submodules_a_declared_version_lacks_are_left_out` in [test_fetchcontent_declared.py](../../tests/e2e/test_fetchcontent_declared.py).

### D. A populate-only declaration is built anyway: 1 project (3 project-systems), fixed (was "boost_regex installs nothing")

slang declares Boost.Regex with `SOURCE_SUBDIR _no_build_`, the usual way to make `FetchContent_MakeAvailable` download without building; it uses the headers from `boost_regex_SOURCE_DIR`. `mud` ignores `SOURCE_SUBDIR` and builds the repository's root `CMakeLists.txt`, which installs nothing: "`boost_regex` installs nothing".

```cmake
cmake_minimum_required(VERSION 3.24)
project(subdir CXX)
include(FetchContent)
FetchContent_Declare(boost_regex GIT_REPOSITORY https://github.com/boostorg/regex.git
  GIT_TAG boost-1.86.0 GIT_SHALLOW ON SOURCE_SUBDIR _no_build_)
FetchContent_MakeAvailable(boost_regex)
```

Checked.

**Fixed**: `SOURCE_SUBDIR` is read, from the hook's log and from the project's files, and is the declared package's `subdir`. A folder with no `CMakeLists.txt` there makes the package only fetched, as `FetchContent` would; a library whose CMake is in a subfolder is built from it. Tests: `test_a_source_subdir_with_no_cmakelists_makes_it_only_fetched` and `test_source_subdir_says_where_the_cmake_build_is` in [test_fetchcontent_declared.py](../../tests/e2e/test_fetchcontent_declared.py).

### E. A download during configure with no hash: 1 project (3 project-systems), open by design

Ogre downloads pugixml, zlib, freetype and SDL with `file(DOWNLOAD)` and no `EXPECTED_HASH`. The error now says that `mud` fetches a download only when the project gives its hash, and to look for the project's option that uses an installed copy. Checked with a `file(DOWNLOAD ...)` of pugixml and no hash.

### F. Builds only with another generator: 4 projects (6 project-systems), the projects'

`mud` always generates for Ninja. Tera Term requires a Visual Studio generator; jsonnet's static and shared libraries both write `jsonnet.lib`, and tidy-html5's two libraries the same `tidyd.pdb` (Windows); civetweb's unit tests build `libcheck` with `ExternalProject_Add` and no `BUILD_BYPRODUCTS` (all three). Unchanged.

### G. A static library answered through Find-module variables loses its definitions: 1 project (Windows), the project's

Craft links `${CURL_LIBRARIES}` and compiles with `${CURL_INCLUDE_DIR}`, the variables `mud` now sets after the store answers FindCURL. The store's curl is static, whose users must define `CURL_STATICLIB`, which `CURL::libcurl` carries and the variables do not, so the objects ask for the DLL's `__imp_curl_easy_init`: LNK2019. Windows only, not checked on the Mac. (yquake2 builds: it loads curl at run time.)

**The project's own.** Craft's `CMakeLists.txt` calls `target_link_libraries(craft ... ${CURL_LIBRARIES})` under `if(APPLE)`, `if(UNIX)` and `if(MINGW)` only: built with MSVC it never links curl at all, so `__imp_curl_easy_init` is unresolved whether or not `CURL_STATICLIB` is defined, and with any curl, also without `mud`. `CURL_LIBRARIES` holds `CURL::libcurl`, which carries the definition to whatever links it. Offering `<NAME>_DEFINITIONS` would not help Craft, and CMake's own FindCURL sets none; nothing was changed.

### H. userver's CPM fallback of re2 makes no `re2::re2`: 1 project (Linux), open

As in the section on userver below: userver's own `Findre2.cmake` rejects the store's re2 by its pkg-config version, falls back to its CPM declaration, which `mud` builds, and no `re2::re2` exists after it. Not small; not reduced further.

### Index entries: 8 projects (10 project-systems)

- **Windows recipes, likely fixed since, not re-run** (4): devilutionX (libsodium needed `sh`), dhewm3 and woof (openal-soft did not compile with MSVC 14.52), xmrig (hwloc needed `sh`). `main` has a Windows recipe for each since this run.
- **minizip has no `minizip.pc`** (endless-sky, Linux and macOS, after GLEW, OpenAL and FLAC): the index's minizip is minizip-ng 4.2.2, built with `MZ_COMPAT = false`, so `pkg_check_modules(... minizip)` finds nothing. Checked: with `mud add minizip`, "Package 'minizip' was not found". **Fixed** in `registry/minizip.toml`: `MZ_COMPAT = true`, which installs zlib's minizip API (`<minizip/zip.h>`, `<minizip/unzip.h>`) beside minizip-ng's own under minizip's names: `minizip.pc`, the library `minizip`, the CMake package `minizip` with `MINIZIP::minizip`. The names `minizip-ng` (package, `.pc`, `MINIZIP::minizip-ng`) are gone, so the entry no longer lists `find = ["minizip-ng"]`. The compatibility headers include `zlib.h` when they can find one, which is why the layer was off (on Linux they found the machine's); the entry now has `CMAKE_REQUIRE_FIND_PACKAGE_ZLIB = true`, which the hook counts as `REQUIRED`, so zlib is built from the store first. The index's zlib does not build zlib's own contrib minizip, so no two packages give those names.
- **GTK 3 and poppler** (xournalpp, Linux and macOS): not in the index; GLib is.
- **clickhouse-cpp** (userver with drivers, Linux): installs no CMake package; needs an entry.
- **discord-rpc** (OpenRCT2 on macOS, where it is required): not in the index.

### A tool or platform package the machine lacks: 9 projects (17 project-systems)

- No Vulkan SDK on the runners, which `mud` now leaves to the machine: Dear ImGui's GLFW+Vulkan example (all three), Sascha Willems' Vulkan examples (Linux, macOS). The error's help says how to install it.
- `pandoc` for flac's man pages (all three), `flex` for doxygen on Windows and bison 2.7 on macOS (the Xcode tools have 2.3), `pkg-config` for angband on Windows, `gperf` for the index's fontconfig (OpenRCT2 on Linux), `xsltproc` (Linux) and DocBook's stylesheets (macOS) for mosquitto's man pages.
- X11 for angband's default front end on macOS; GLU for Craft's bundled GLEW on Linux; `std::ranges::to`, which GCC 13 lacks, for btop on Linux.

### The project's own, or this compiler's: 7 projects (7 project-systems), besides F

- gRPC on Windows needs `CMAKE_CXX_STANDARD=17`, as its instructions say (MSVC defaults to C++14; wrapped mode leaves the standard alone).
- DuckDB on Windows: `error C2065: 'return_type': undeclared identifier` in its optimizer with MSVC 14.52.
- Tic-80 on Windows: warnings as errors (C2220).
- Notepad++ expects a Scintilla library built beforehand.
- mGBA on macOS: its bundled libpng includes `fp.h`, which the SDK no longer has.
- mosquitto on Windows: a test mock includes `pthread.h` without linking PThreads4W.
- userver on macOS asks Homebrew for each package's version.

Tests: libarchive passes 1134 of 1137 (Linux, macOS; 15-minute cap on Windows), ccache 48 and 49 of 56 (Linux, Windows), uncrustify 13 of 14 (macOS; cap on Windows), exiv2's suite does not run on Linux (0 of 5). mGBA builds on Linux without its SDL front end, so there is no `mgba` to run.

## drogon and userver

In this sweep: drogon builds on all three systems (Linux 1m45s, macOS 1m26s, Windows 4m56s for drogon itself; 3m36s, 3m22s and 13m06s with its dependencies built from nothing), userver-core stops at `re2::re2` on Linux after 15 minutes and at `brew` on macOS, and userver with drivers at clickhouse-cpp on Linux, as below.

Two web frameworks from their own repositories, first swept on branch `frameworks` (sweep runs [50666296603](https://github.com/flicksell/mudskipper/actions/runs/50666296603), [50670942025](https://github.com/flicksell/mudskipper/actions/runs/50670942025), [50676389944](https://github.com/flicksell/mudskipper/actions/runs/50676389944), [50683215862](https://github.com/flicksell/mudskipper/actions/runs/50683215862), [50779815865](https://github.com/flicksell/mudskipper/actions/runs/50779815865), [50787494955](https://github.com/flicksell/mudskipper/actions/runs/50787494955), [50796312159](https://github.com/flicksell/mudskipper/actions/runs/50796312159), [50799871509](https://github.com/flicksell/mudskipper/actions/runs/50799871509), [50803558404](https://github.com/flicksell/mudskipper/actions/runs/50803558404), [50808910825](https://github.com/flicksell/mudskipper/actions/runs/50808910825), with the branch's own index).

**drogon 1.9.14, whole.** What a user types, as its instructions install the libraries (`apt install libjsoncpp-dev uuid-dev zlib1g-dev libssl-dev libpq-dev libsqlite3-dev libhiredis-dev libbrotli-dev libc-ares-dev libyaml-cpp-dev`):

```
mud add openssl sqlite3 libpq hiredis brotli c-ares yaml-cpp   # Linux and macOS; Windows without libpq
mud build                                                      # asks for jsoncpp, then zlib
mud add jsoncpp
mud add zlib
mud build
```

No options. `drogon_ctl version` then reports PostgreSQL (pipeline mode), SQLite, OpenSSL, brotli, hiredis, c-ares and yaml-cpp on Linux and macOS, and all of them but PostgreSQL on Windows, where libpq's recipe is a Unix one ([50787494955](https://github.com/flicksell/mudskipper/actions/runs/50787494955): hiredis's Debug build is `hiredisd.lib`, which the confined search now finds, and OpenSSL has a Windows recipe). MariaDB is not in the index.

| | Linux | macOS | Windows |
|---|---:|---:|---:|
| drogon, after the last `mud add` (its dependencies built from nothing) | 3m51s | 5m41s | 13m47s |
| of which drogon itself | 1m21s | 2m14s | 5m08s |
| again, nothing changed | 0.0s | 0.1s | 0.2s |

What it needed in `mud`:

- drogon looks jsoncpp up with `find_package(jsoncpp CONFIG)` and links `jsoncpp_lib`, the target of jsoncpp's shared build. The store builds jsoncpp static, whose target is `jsoncpp_static`, so `jsoncpp_lib` was a plain `-l` name and the include folder never reached the compile (`json/json.h: No such file or directory`). drogon's own `FindJsoncpp.cmake` was never involved: it is the fallback for when the config file is not found. The index entry now names the alias (`jsoncpp_lib = "jsoncpp_static"`), and an entry's `aliases` are defined when `find_package` answers it ([interception.md](../contracts/interception.md), "From the store"). As a dependency from the index, drogon had `USE_STATIC_LIBS_ONLY = true`, which links `jsoncpp_static`; that is why it built there.
- The index's libpq recipe did not build PostgreSQL 19: `src/common` includes `catalog/pg_tablespace_d.h`, which `genbki.pl` writes; the recipe now runs `make -C src/include/catalog generated-headers` first.
- trantor builds with `-Werror` under GCC and calls `X509_check_ip_asc`, which OpenSSL 4.1 deprecates. The index's OpenSSL is now configured with `--api=3.0`: everything is built, but a consumer sees 3.0's deprecations, the API projects are written against.
- The sweep can now `mud add` what a project's instructions install before its first build (`add` in [projects.toml](../../tests/sweep/projects.toml)), and sweeps with the branch's own index.

Left: PostgreSQL on Windows. Windows takes longer since OpenSSL is built there too (8 of its 14 minutes are the dependencies).

**userver 3.3, core alone** (`userver-core`: every driver off, as in [projects.toml](../../tests/sweep/projects.toml)), Linux. userver looks each library up and, when it is not found, downloads it with CPM.cmake. `mud` builds each such declaration itself (cctz, crypto++ through cryptopp-cmake, fmt, base64, googletest, benchmark, re2), with no line in `mud.toml`; what userver looks up `REQUIRED`, and the declarations `mud` cannot build, are added. What a user does, once, outside `mud`, as userver's instructions say (Ubuntu 24.04; `--break-system-packages` is Debian's guard for the user's own Python):

```
sudo apt install python3-venv python3-pip python3-dev
python3 -m pip install --user --break-system-packages -r scripts/chaotic/requirements.txt \
  -r testsuite/requirements.txt -r testsuite/requirements-testsuite.txt \
  -r testsuite/requirements-internal-tests.txt -r scripts/pylint/requirements.txt
```

(the last four lists only for its tests; the first alone is Jinja2, PyYAML, pydantic and transliterate)

and then, in the project:

```
mud add boost openssl yaml-cpp zstd jemalloc zlib libev nghttp2 liburing c-ares curl
```

with these lines of `mud.toml`, besides the drivers switched off:

```toml
[cmake]
options = { USERVER_PIP_USE_SYSTEM_PACKAGES = true, USERVER_CHAOTIC_FORMAT = false, USERVER_CHECK_PACKAGE_VERSIONS = false }
```

and, for a program to run, `USERVER_BUILD_TESTS = true, USERVER_FEATURE_TESTSUITE = true` besides.

`USERVER_PIP_USE_SYSTEM_PACKAGES` is userver's own switch: the virtual environment its code generators run in sees the packages of the Python `mud` chose (the first `python3` on `/usr/bin:/bin`, with the user's `HOME`, so the user's site-packages too). pip still asks PyPI whether newer versions exist; the offline proxy refuses it, pip retries a few seconds and keeps what is installed, so `USERVER_PIP_OPTIONS = "--no-index"` is not needed. `USERVER_CHAOTIC_FORMAT = false` because the formatting of generated code needs `clang-format`; with it installed, `variables-from-machine = ["CLANG_FORMAT_BIN"]` under `[cmake]` instead. Why each library is added:

- boost: its declaration patches Boost.Locale's CMake file, which `mud` does not apply (below); the index's Boost answers userver's `find_package(Boost)`.
- curl: userver's fallback pins curl 7.81, which does not build with OpenSSL 4 (`ASN1_INTEGER` is opaque there); the index's curl 8.24 answers `find_package(CURL)`.
- openssl: userver's fallback builds OpenSSL itself, in the fetched folder, at build time.
- the rest: looked up `REQUIRED` (yaml-cpp, zstd, jemalloc, zlib, libev, nghttp2, liburing) or asked for by `mud` (c-ares).

`USERVER_CHECK_PACKAGE_VERSIONS = false` is userver's switch too, which its own message suggests: userver reads a library's version from `dpkg`, else from its pkg-config file, and re2's says `10.0.0` (re2 numbers its `.pc` file by ABI, `Version: @SONAME@.0.0` in its own `re2.pc.in`, not `mud`), below the `20180101` userver asks for; crypto++ through cryptopp-cmake installs no `libcrypto++.pc` at all. With the check on, userver ignores the store's copy and falls back to its CPM declaration, which on this path cannot work with any `mud` (below, "Left").

**The core builds, and a service of its own runs** ([50863791249](https://github.com/flicksell/mudskipper/actions/runs/50863791249)): with its tests, 1749 build steps and 31 programs (its unit tests, benchmarks and the services of its functional tests) in 38m30s with every dependency built from nothing; `mud build` again 0.4s; `mud run --bin userver-core-tests-dynamic-configs -- --help` prints the service's usage. The libraries alone, without the tests, are 866 steps in 14m40s ([50828140154](https://github.com/flicksell/mudskipper/actions/runs/50828140154)). userver defines no program of its own without its tests, and builds its samples only with them; its tests need its testsuite on (without it, `core/functional_tests/static_service` sets properties on a test that does not exist) and the Python packages above.

**Next wall: the samples do not link** ([50855051653](https://github.com/flicksell/mudskipper/actions/runs/50855051653)): `userver-samples-config_service` and `userver-samples-testsuite-support` stop at `cannot find -lnghttp2`, right after the store's `libcurl.a` on their link line, with no `-L` for nghttp2's folder; the core's own services, in folders below `core/`, link. The plain `nghttp2` is what curl's installed `FindNGHTTP2.cmake` makes `CURL::nghttp2` link, with nghttp2's library folder as its link directory; `samples/` is a sibling of `core/`, where userver looks curl up. The same layout (curl looked up in one folder, a program linking through it in a sibling) links on macOS, so the cause, on Linux, is still open.

What it needed in `mud`:

- Boost: userver's `find_package(Boost)` is optional, because `USERVER_DOWNLOAD_PACKAGES` is on by default; on a machine with Boost installed it is found, under `mud` nothing answers it until Boost is a dependency, so userver declares Boost 1.89 through CPM, with a patch for `libs/locale/CMakeLists.txt`. The `source_group` error is Boost 1.89's own with CMake 4.5 (the patch is upstream PR 273), not the `.source` copy. `mud` does not apply a declaration's `PATCH_COMMAND`; it now says so when it announces the package, and the failed build's help says so too and ends with `mud add boost`, after which the index's Boost answers userver's `find_package` (or the CPM request) and the patch is not needed.
- The discovery loop guessed five dependencies for that error, one 50-second configure each, because Boost had looked them up optionally before failing. It now guesses only a lookup that the configure's `CMake Error` text names, so an error no dependency fixes is shown at once.
- The help of that error suggested submodules for a source that is an archive; it now does so only for a git source.
- crypto++: cryptopp-cmake fetches the library's sources with `FetchContent`. A new index entry `cryptopp` builds cryptopp-cmake and pins those sources with `vendor`; userver's declaration of cryptopp-cmake maps to it by URL.
- New index entries for what userver requires and the index lacked: `libev`, `jemalloc` (checked on Linux; on macOS its build does not find the SDK's `math.h`), `liburing` (Linux).
- Declarations made from a function (CPM's), which no `FetchContent_Declare` in the project's files spells out, were forgotten from one configure to the next within a build: the hook was told only the last configure's declarations, so an earlier one was declared again and stopped the build ("its configure did not take what mud built"). Every declaration a build took is now told to the hook; the error, when it still happens, says why the hook did not take the request and names the index's package.

- curl 7 caches `/dev/urandom` as `RANDOM_FILE`, a `FILEPATH` entry, which the cache check took for something picked up from the machine. A device is the kernel's, and is now left out of the check.
- curl's own `FindZstd` and `FindNGHTTP2`, answered from the store, make `CURL::zstd` and `CURL::nghttp2`, which link the plain names `zstd` and `nghttp2`. Since those targets count among the lookup's, the hook made `zstd` a name for `CURL::zstd`: a cycle, in which curl's own walk of its link graph (`curl_collect_target_link_options`) ran out of recursion depth. A short name is now never the target that links it.
- A Find module of the project's that turned `<Name>_FOUND` off after `find_package_handle_standard_args` had set it and `<NAME>_FOUND` on (userver's `Findre2` for the version) was answered with `<Name>_FOUND` set back on: the hook took `<NAME>_FOUND` for the answer and filled `<Name>_FOUND` in. CMake leaves it off, and userver then goes on to its own copy; the hook now fills it in only when the module left it undefined. That is why the CPM path left no `re2::re2`: userver never reached it.
- On that path, CPM.cmake writes `re2-config.cmake` into CMake's redirects folder before it fetches, a file that defines no target and names the subdirectory CPM is about to add. The hook answered the declaration from the store, but its own lookup of the store's config file found CPM's first and made nothing. Before it answers a name, the hook now removes that spelling as it removes its own stubs. A plain `FetchContent_Declare` writes no such file, which is why it gave `re2::re2`.
- The sweep can run setup commands per project and system (`setup` in [projects.toml](../../tests/sweep/projects.toml)), for what a project's instructions install outside `mud`, and reads `mud add` from a help line that offers another way after it.

**Left on userver's CPM path**, which `USERVER_CHECK_PACKAGE_VERSIONS = false` avoids, and which are decisions about `mud` rather than fixes:

- `mud` configures every project with `CPM_USE_LOCAL_PACKAGES=ON` ([interception.md](../contracts/interception.md), "Configure command for a dependency"), so that CPM.cmake first looks a package up with `find_package`, which the hook answers. CPM passes the declaration's `VERSION` to it, and re2's, `2023-03-01`, is no version to CMake: `find_package called with invalid argument "2023-03-01"`, an error that fails the configure, where a user's own CPM, with the variable off, goes straight to the download. Dropping the variable costs the answer for CPM older than 0.40, which never reaches `FetchContent_MakeAvailable`.
- After `CPMAddPackage`, userver marks the targets of the added subdirectory as system ones, reading `get_property(DIRECTORY "${re2_SOURCE_DIR}" SUBDIRECTORIES)`. Answered from the store, `re2_SOURCE_DIR` is the store's source folder, which CMake never added, and the read is an error. FetchContent's contract is that the source folder was added; `mud` gives the folder and adds nothing.

**userver with drivers** (`userver`: the core, and SQLite, Redis, RabbitMQ and ClickHouse; `mud add sqlite3 hiredis` besides the core's), Linux. RabbitMQ's amqp-cpp and ClickHouse's abseil build from userver's declarations; **the next wall is clickhouse-cpp**, which userver declares with CPM and `mud` builds, but whose install holds no CMake package, and several static libraries (its own and the ones it bundles), so `mud` cannot write one either ("installs no CMake package"). It needs an index entry with the settings that make it install a usable package, or the four lines of `mud.toml` the error asks for. PostgreSQL is out of reach: userver links `libldap`, GSSAPI and the server's internal headers, or a shared `libpq`.

**macOS, core:** userver's own Find modules ask Homebrew for each package's version (`brew list --versions`) and stop without `brew`, which `mud` keeps out of a build: not cheap.


## What would move the most projects next

The sweep itself first: its fixed reading of the help line lets the 12 projects (18 project-systems) of "`mud` named the fix" take their next step at the next run; some will build, some will stop at their next lookup. Then, in `mud` and the index, by the projects each fix would move past their present failure:

1. **Answer `FetchContent_Populate` from the store** as `FetchContent_MakeAvailable` is (problem A): 3 projects, 7 project-systems (tracy, devilutionX, textadept on two systems each or three).
2. **Keep `mud`'s module folder out of the `CMAKE_MODULE_PATH` a project forwards** (problem B; for instance appended, or given to the hook another way): 1 project, 3 project-systems (ioquake3, the one project that got worse).
3. **Fetch the submodules a declared version has, not the index entry's list** (problem C): 1 project, 3 project-systems (Box2D's samples).
4. **Take `SOURCE_SUBDIR` with no `CMakeLists.txt` as "populate only"** (problem D): 1 project, 3 project-systems (slang).
5. **minizip with its compatibility layer** (`MZ_COMPAT = true` in its entry, which installs `minizip.pc`): 1 project, 2 project-systems (endless-sky on Linux and macOS).

After those, one project-system each: `CURL_STATICLIB` with curl's variables on Windows (Craft), an entry for clickhouse-cpp (userver), discord-rpc (OpenRCT2 on macOS). GTK and poppler would take a large stack for one project (xournalpp). Problem F (4 projects, 6 project-systems) would need a generator other than Ninja, which `mud` does not offer.

## Results

Every project on every system, as `run.py --merge` prints it from the three attempts. "Class" is the classifier's; the classes above are by hand.

| Project | Ref | System | Outcome | Adds | Build | Again | Test | Run | Class | First error |
|---|---|---|---|---|---:|---:|---|---|---|---|
| ada | v4.1.1 | linux | builds with no manifest |  | 4.4s | 0.0s | no tests | builds is the result |  |  |
| ada | v4.1.1 | macos | builds with no manifest |  | 3.9s | 0.0s | no tests | builds is the result |  |  |
| ada | v4.1.1 | windows | builds with no manifest |  | 6.2s | 0.2s | no tests | builds is the result |  |  |
| angband | 4.2.6 | linux | builds with no manifest |  | 8.7s | 0.1s | skipped | builds is the result |  |  |
| angband | 4.2.6 | macos | fails |  | 0.8s |  |  |  | unclassified: | CMake Error at src/cmake/macros/X11_Frontend.cmake:11 (message):   Support for X11 front end - Failed |
| angband | 4.2.6 | windows | fails |  | 1.3s |  |  |  | not on this system: tool pkg-config | error: `angband` needs `pkg-config`, which is not installed |
| binaryen | version_134 | linux | builds with options |  | 5m13s | 0.1s | skipped | pass |  |  |
| binaryen | version_134 | macos | builds with options |  | 6m36s | 0.2s | skipped | pass |  |  |
| binaryen | version_134 | windows | builds with options |  | 11m49s | 1.0s | skipped | pass |  |  |
| bitcoin | v32.1 | linux | builds after adds | boost, sqlite3, capnproto | 14m21s | 0.5s | skipped | pass |  |  |
| bitcoin | v32.1 | macos | builds after adds | boost, sqlite3, capnproto | 7m07s | 0.5s | skipped | pass |  |  |
| bitcoin | v32.1 | windows | builds after adds | boost, sqlite3 | 11m20s | 0.6s | skipped | pass |  |  |
| box2d | v3.2.0 | linux | fails |  | 4.8s |  |  |  | problem in mud: `nativefiledialog-extended`: `3ps/wayland-protocols` is not a submodule of https://github.com/btzy/nativefiledialog-extended.git at fc168e8605bfa51aaec22ab0c4e46b9de665a437 | error: `nativefiledialog-extended`: `3ps/wayland-protocols` is not a submodule of https://github.com/btzy/nativefiledialog-extended.git at fc168e8605bfa51aaec22ab0c4e46b9de665a437 |
| box2d | v3.2.0 | macos | fails |  | 12.5s |  |  |  | problem in mud: `nativefiledialog-extended`: `3ps/wayland-protocols` is not a submodule of https://github.com/btzy/nativefiledialog-extended.git at fc168e8605bfa51aaec22ab0c4e46b9de665a437 | error: `nativefiledialog-extended`: `3ps/wayland-protocols` is not a submodule of https://github.com/btzy/nativefiledialog-extended.git at fc168e8605bfa51aaec22ab0c4e46b9de665a437 |
| box2d | v3.2.0 | windows | fails |  | 15.6s |  |  |  | problem in mud: `nativefiledialog-extended`: `3ps/wayland-protocols` is not a submodule of https://github.com/btzy/nativefiledialog-extended.git at fc168e8605bfa51aaec22ab0c4e46b9de665a437 | error: `nativefiledialog-extended`: `3ps/wayland-protocols` is not a submodule of https://github.com/btzy/nativefiledialog-extended.git at fc168e8605bfa51aaec22ab0c4e46b9de665a437 |
| btop | v1.4.8 | linux | fails |  | 0.6s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:127 (message):   The compiler doesn't support std::ranges::to |
| btop | v1.4.8 | macos | builds with no manifest |  | 35.9s | 0.1s | pass (3) | pass |  |  |
| ccache | v4.14.4 | linux | builds after adds | xxhash, zstd, doctest, hiredis | 1m01s | 0.0s | fail 48/56 | pass |  |  |
| ccache | v4.14.4 | macos | builds after adds | xxhash, zstd, doctest, hiredis | 1m01s | 0.1s | pass (56) | pass |  |  |
| ccache | v4.14.4 | windows | builds after adds | xxhash, zstd, doctest, hiredis | 2m34s | 0.2s | fail 49/56 | pass |  |  |
| civetweb | v1.16 | linux | fails |  | 1.7s |  |  |  | unclassified: | ninja: error: 'third_party/lib/libcheck.a', needed by 'unittest/main-c-unit-test', missing and no known rule to make it |
| civetweb | v1.16 | macos | fails |  | 5.6s |  |  |  | unclassified: | ninja: error: 'third_party/lib/libcheck.a', needed by 'unittest/main-c-unit-test', missing and no known rule to make it |
| civetweb | v1.16 | windows | fails |  | 8.8s |  |  |  | unclassified: | ninja: error: 'third_party/lib/check.lib', needed by 'unittest/main-c-unit-test.exe', missing and no known rule to make it |
| cmake | v4.5.2 | linux | fails |  | 6.5s |  |  |  | unclassified: | CMake Error at Utilities/cmcurl/CMakeLists.txt:1007 (message):   Could not find OpenSSL.  Install an OpenSSL development package or   configure CMake with -DCMAKE_USE_OPENSSL=OFF to build without OpenSSL.        Missing `OpenSSL` (find_package, optional): mud add openssl |
| cmake | v4.5.2 | macos | fails |  | 21.3s |  |  |  | unclassified: | CMake Error at Source/Modules/CMakeBuildUtilities.cmake:116 (message):   CMAKE_USE_SYSTEM_ZLIB is ON but a zlib is not found! |
| cmake | v4.5.2 | windows | fails |  | 31.7s |  |  |  | unclassified: | CMake Error at Utilities/cmlibarchive/CMakeLists.txt:556 (MESSAGE):   CMake requires zlib to be available to libarchive        Missing `ZLIB` (find_package, optional): mud add zlib |
| cmark | 0.31.2 | linux | builds with no manifest |  | 1.1s | 0.0s | pass (5) | pass |  |  |
| cmark | 0.31.2 | macos | builds with no manifest |  | 1.9s | 0.0s | pass (5) | pass |  |  |
| cmark | 0.31.2 | windows | builds with no manifest |  | 3.5s | 0.2s | pass (5) | pass |  |  |
| cppcheck | 2.23.1 | linux | builds with no manifest |  | 1m02s | 0.2s | no tests | pass |  |  |
| cppcheck | 2.23.1 | macos | builds with no manifest |  | 57.7s | 4.0s | no tests | pass |  |  |
| cppcheck | 2.23.1 | windows | builds with no manifest |  | 1m15s | 5.1s | no tests | pass |  |  |
| Craft | v1.0 | linux | fails | curl | 2.8s |  |  |  | unclassified: header GL/glu.h not found | /s/w/Craft/Craft/deps/glew/include/GL/glew.h:1186:14: fatal error: GL/glu.h: No such file or directory |
| Craft | v1.0 | macos | builds after adds | curl | 27.8s | 0.1s | skipped | builds is the result |  |  |
| Craft | v1.0 | windows | fails | curl | 5.7s |  |  |  | unclassified: | auth.c.obj : error LNK2019: unresolved external symbol __imp_curl_easy_init referenced in function get_access_token |
| devilutionX | 1.5.5 | linux | fails | sdl2, libsodium, zlib, bzip2, googletest | 1m35s |  |  |  | problem in mud: FetchContent_Populate, which mud does not answer | CMake Error at 3rdParty/libpng/CMakeLists.txt:38 (target_include_directories):   Cannot specify include directories for target "png_static" which is not   built by this project. |
| devilutionX | 1.5.5 | macos | fails | sdl2, libsodium, zlib, bzip2, googletest | 2m56s |  |  |  | problem in mud: FetchContent_Populate, which mud does not answer | CMake Error at 3rdParty/libpng/CMakeLists.txt:38 (target_include_directories):   Cannot specify include directories for target "png_static" which is not   built by this project. |
| devilutionX | 1.5.5 | windows | fails | sdl2, libsodium | 1m01s |  |  |  | missing from the index: `libsodium` has no Windows recipe | error: `libsodium` needs `sh`, which is not installed |
| dhewm3 | 1.5.5 | linux | builds after adds | openal-soft, sdl2 | 53.3s | 0.1s | skipped | builds is the result |  |  |
| dhewm3 | 1.5.5 | macos | builds after adds | openal-soft, sdl2 | 45.2s | 0.1s | skipped | builds is the result |  |  |
| dhewm3 | 1.5.5 | windows | fails | openal-soft | 1m41s |  |  |  | problem in mud: index package `openal-soft` fails at building | C:\s\h\src\openal-soft-8a6f3f1e8e4317ef\alc\alc.cpp(1784): error C3889: call to object of class type 'std::ranges::views::_Transform_fn': no matching call operator found |
| DirectXMesh | dec2026 | windows | builds with no manifest |  | 6.1s | 0.2s | skipped | pass |  |  |
| DirectXTex | dec2026 | windows | builds with no manifest |  | 33.0s | 0.2s | skipped | pass |  |  |
| doxygen | Release_1_18_0 | linux | builds with no manifest |  | 3m17s | 0.1s | skipped | pass |  |  |
| doxygen | Release_1_18_0 | macos | fails |  | 3.4s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:261 (message):   Doxygen requires at least bison version 2.7 (installed: 2.3) |
| doxygen | Release_1_18_0 | windows | fails |  | 2.5s |  |  |  | not on this system: tool flex | error: `doxygen` needs `flex`, which is not installed |
| drogon | v1.9.14 | linux | builds after adds | openssl, sqlite3, libpq, hiredis, brotli, c-ares, yaml-cpp, jsoncpp, zlib | 1m45s | 0.0s | skipped | pass |  |  |
| drogon | v1.9.14 | macos | builds after adds | openssl, sqlite3, libpq, hiredis, brotli, c-ares, yaml-cpp, jsoncpp, zlib | 1m26s | 0.1s | skipped | pass |  |  |
| drogon | v1.9.14 | windows | builds after adds | openssl, sqlite3, hiredis, brotli, c-ares, yaml-cpp, jsoncpp, zlib | 4m56s | 0.2s | skipped | pass |  |  |
| duckdb | v2.0.1 | linux | builds with no manifest |  | 36m43s | 43.0s | skipped | pass |  |  |
| duckdb | v2.0.1 | macos | builds with no manifest |  | 18m35s | 2.7s | skipped | pass |  |  |
| duckdb | v2.0.1 | windows | fails |  | 1m23s |  |  |  | unclassified: | C:/s/w/duckdb/duckdb/src/optimizer/expression_rewriter.cpp(32): error C2065: 'return_type': undeclared identifier |
| endless-sky | v0.11.4 | linux | fails | sdl2, libpng, libjpeg-turbo, libavif, glew, openal-soft, flac, minizip | 3m21s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:138 (cmake_pkg_config):   cmake_pkg_config Could not find pkg-config: 'minizip' |
| endless-sky | v0.11.4 | macos | fails | sdl2, libpng, libjpeg-turbo, libavif, flac, minizip, openal-soft | 3m00s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - minizip |
| endless-sky | v0.11.4 | windows | fails | sdl2, libpng, libjpeg-turbo, libavif, glew | 2m24s |  |  |  | unclassified: | CMake Error at C:/s/h/hook/mud-hook-d0c1100ffb46f81a.cmake:2662:EVAL:13:EVAL:1 (_find_library):   Could not find OPENAL using the following names: openal |
| exiv2 | v0.28.9 | linux | builds after adds | zlib, brotli, expat, inih | 37.2s | 0.0s | fail 0/5 | pass |  |  |
| exiv2 | v0.28.9 | macos | builds after adds | zlib, brotli, expat, inih | 20.4s | 0.0s | pass (5) | pass |  |  |
| exiv2 | v0.28.9 | windows | fails | zlib, brotli, expat | 1m01s |  |  |  | unclassified: | CMake Error at cmake/Findinih.cmake:28 (message):   inih library not found |
| fastfetch | 2.73.0 | linux | builds with no manifest |  | 18.3s | 0.0s | no tests | pass |  |  |
| fastfetch | 2.73.0 | macos | builds with no manifest |  | 13.2s | 0.1s | no tests | pass |  |  |
| flac | 1.5.0 | linux | fails | libogg | 2.2s |  |  |  | not on this system: tool pandoc | CMake Error at CMakeLists.txt:312 (message):   Pandoc nor prebuild manpages are found.  Cannot install manpages.  Set   INSTALL_MANPAGES to OFF to build without man pages        Missing `HAVE_PANDOC` (find_program of pandoc, optional): if this machine has it, add `variables-from-machine = ["HAVE_PAN |
| flac | 1.5.0 | macos | fails | libogg | 5.1s |  |  |  | not on this system: tool pandoc | CMake Error at CMakeLists.txt:312 (message):   Pandoc nor prebuild manpages are found.  Cannot install manpages.  Set   INSTALL_MANPAGES to OFF to build without man pages        Missing `HAVE_PANDOC` (find_program of pandoc, optional): if this machine has it, add `variables-from-machine = ["HAVE_PAN |
| flac | 1.5.0 | windows | fails | libogg | 23.5s |  |  |  | not on this system: tool pandoc | CMake Error at CMakeLists.txt:312 (message):   Pandoc nor prebuild manpages are found.  Cannot install manpages.  Set   INSTALL_MANPAGES to OFF to build without man pages        Missing `HAVE_PANDOC` (find_program of pandoc, optional): if this machine has it, add `variables-from-machine = ["HAVE_PAN |
| glslViewer | 5.5.0 | linux | builds with no manifest |  | 22.6s | 0.0s | skipped | builds is the result |  |  |
| glslViewer | 5.5.0 | macos | builds with no manifest |  | 37.9s | 0.2s | skipped | builds is the result |  |  |
| glslViewer | 5.5.0 | windows | builds with no manifest |  | 46.4s | 0.2s | skipped | builds is the result |  |  |
| grpc | v1.86.1 | linux | builds with no manifest |  | 37m34s | 0.6s | skipped | pass |  |  |
| grpc | v1.86.1 | macos | builds with no manifest |  | 23m27s | 0.7s | skipped | pass |  |  |
| grpc | v1.86.1 | windows | fails |  | 26.6s |  |  |  | unclassified: | CMake Error at third_party/abseil-cpp/CMake/AbseilDll.cmake:758 (message):   The compiler defaults to or is configured for C++ < 17.  C++ >= 17 is   required and Abseil and all libraries that use Abseil must use the same C++   language standard |
| HiGHS | v1.16.1 | linux | builds with no manifest |  | 1m24s | 0.0s | pass (3) | pass |  |  |
| HiGHS | v1.16.1 | macos | builds with no manifest |  | 44.6s | 0.1s | pass (3) | pass |  |  |
| HiGHS | v1.16.1 | windows | builds with no manifest |  | 2m00s | 0.2s | pass (3) | pass |  |  |
| i2pd | 3.0.0 | linux | builds after adds | boost, openssl, zlib | 8m03s | 0.0s | no tests | pass |  |  |
| i2pd | 3.0.0 | macos | builds after adds | boost, openssl, zlib | 3m49s | 0.1s | no tests | pass |  |  |
| i2pd | 3.0.0 | windows | fails | boost, openssl | 15m29s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:392 (target_link_libraries):   Target "libi2pd" links to:      ZLIB::ZLIB    but the target was not found.  Possible reasons include:      * There is a typo in the target name.     * A find_package call is missing for an IMPORTED target.     * An ALIAS target is missing |
| imgui-glfw-vulkan | v1.93.1 | linux | fails |  | 0.9s |  |  |  | not on this system: system package Vulkan | error: `example_glfw_vulkan` requires `Vulkan`, a system package that is not installed |
| imgui-glfw-vulkan | v1.93.1 | macos | fails |  | 2.7s |  |  |  | not on this system: system package Vulkan | error: `example_glfw_vulkan` requires `Vulkan`, a system package that is not installed |
| imgui-glfw-vulkan | v1.93.1 | windows | fails |  | 2.1s |  |  |  | not on this system: system package Vulkan | error: `example_glfw_vulkan` requires `Vulkan`, a system package that is not installed |
| ioquake3 | 2d3151f65e23f5959020ba030d68db546b6729f5 | linux | fails | sdl2 | 37.4s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:4 (include):   include could not find requested file:      utils/set_output_dirs |
| ioquake3 | 2d3151f65e23f5959020ba030d68db546b6729f5 | macos | fails |  | 3.4s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:4 (include):   include could not find requested file:      utils/set_output_dirs |
| ioquake3 | 2d3151f65e23f5959020ba030d68db546b6729f5 | windows | fails |  | 5.5s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:4 (include):   include could not find requested file:      utils/set_output_dirs |
| jolt | v5.7.0 | linux | builds with options |  | 54.8s | 0.0s | skipped | pass |  |  |
| jolt | v5.7.0 | macos | builds with options |  | 1m10s | 0.2s | skipped | pass |  |  |
| jolt | v5.7.0 | windows | builds with options |  | 1m18s | 0.2s | skipped | pass |  |  |
| jsonnet | v0.22.0 | linux | builds with no manifest |  | 28.1s | 0.0s | pass (57) | pass |  |  |
| jsonnet | v0.22.0 | macos | builds with no manifest |  | 30.9s | 0.1s | pass (57) | pass |  |  |
| jsonnet | v0.22.0 | windows | fails |  | 22.0s |  |  |  | unclassified: | ninja: error: build.ninja:412: multiple rules generate jsonnet.lib |
| libarchive | v3.8.11 | linux | builds with no manifest |  | 36.0s | 0.1s | fail 1134/1137 | pass |  |  |
| libarchive | v3.8.11 | macos | builds with no manifest |  | 54.9s | 0.0s | fail 1134/1137 | pass |  |  |
| libarchive | v3.8.11 | windows | builds with no manifest |  | 3m05s | 0.2s | timeout (1137) | pass |  |  |
| lighttpd | lighttpd-1.4.85 | linux | builds with no manifest |  | 5.2s | 0.0s | pass (9) | pass |  |  |
| lighttpd | lighttpd-1.4.85 | macos | fails |  | 13.3s |  |  |  | unclassified: | CMake Error at src/CMakeLists.txt:601 (message):   pcre2.h couldn't be found        Missing `PCRE2` (find_package, optional): mud add pcre2      Missing `pcre2.h` (check_include_file, optional): mud add pcre2      Missing `libpcre2-8` (pkg-config, optional): mud add pcre2 |
| llama.cpp | v1.2.0 | linux | builds with no manifest |  | 3m07s | 0.1s | skipped | pass |  |  |
| llama.cpp | v1.2.0 | macos | builds with no manifest |  | 3m41s | 0.4s | skipped | pass |  |  |
| llama.cpp | v1.2.0 | windows | builds with no manifest |  | 4m24s | 0.3s | skipped | pass |  |  |
| llvm-clang | llvmorg-23.1.8 | linux | builds with options |  | 1h03m | 0.5s | skipped | pass |  |  |
| llvm-clang | llvmorg-23.1.8 | macos | builds with options |  | 54m59s | 1.5s | skipped | pass |  |  |
| llvm-clang | llvmorg-23.1.8 | windows | builds with options |  | 1h30m | 1.4s | skipped | pass |  |  |
| luau | 0.751 | linux | builds with no manifest |  | 3m41s | 0.0s | no tests | pass |  |  |
| luau | 0.751 | macos | builds with no manifest |  | 2m24s | 0.1s | no tests | pass |  |  |
| luau | 0.751 | windows | builds with no manifest |  | 4m41s | 0.3s | no tests | pass |  |  |
| mgba | 0.10.5 | linux | builds after adds | zlib | 17.8s | 0.1s | skipped | fail (exit 2) |  |  |
| mgba | 0.10.5 | macos | fails | zlib | 14.1s |  |  |  | unclassified: header fp.h not found | /Users/runner/work/_temp/s/w/mgba/mgba/src/third-party/libpng/scripts/../pngpriv.h:527:16: fatal error: 'fp.h' file not found |
| mgba | 0.10.5 | windows | fails | zlib | 14.1s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:747 (message):   Windows requires epoxy module!        Missing `epoxy` (find_package, optional): mud add libepoxy      Missing `epoxy` (pkg-config, optional): mud add libepoxy      Missing `minizip` (find_package, optional): mud add minizip      Missing `PNG` (find_pack |
| mosquitto | v2.1.4 | linux | fails | cjson, openssl, sqlite3 | 1m43s |  |  |  | missing from the index: libmicrohttpd (pkg-config) | CMake Error at man/CMakeLists.txt:56 (message):   xsltproc not found: manpages cannot be built        Missing `XSLTPROC` (find_program of xsltproc, optional): if this machine has it, add `variables-from-machine = ["XSLTPROC"]` under [cmake]      Missing `argon2` (find_package, optional): mud add arg |
| mosquitto | v2.1.4 | macos | fails | cjson, openssl, sqlite3, googletest, cunit | 2m24s |  |  |  | unclassified: | error: building `mosquitto` failed |
| mosquitto | v2.1.4 | windows | fails | cjson, pthreads4w, openssl, sqlite3, googletest, cunit | 6m27s |  |  |  | unclassified: header pthread.h not found | C:\s\w\mosquitto\mosquitto\test\mock\pthread_mock.hpp(4): fatal error C1083: Cannot open include file: 'pthread.h': No such file or directory |
| nanomq | 0.25.7 | linux | builds with no manifest |  | 14.7s | 0.1s | no tests | pass |  |  |
| nanomq | 0.25.7 | macos | builds with no manifest |  | 22.7s | 0.1s | no tests | pass |  |  |
| nanomq | 0.25.7 | windows | builds with no manifest |  | 55.5s | 0.4s | no tests | pass |  |  |
| neovim | v0.13.0 | linux | fails |  | 0.3s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:196 (message):   Failed to find a Lua 5.1-compatible interpreter        Missing `LUA_PRG` (find_program of luajit, optional): mud add luajit |
| neovim | v0.13.0 | macos | fails |  | 0.7s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:196 (message):   Failed to find a Lua 5.1-compatible interpreter        Missing `LUA_PRG` (find_program of luajit, optional): mud add luajit |
| neovim | v0.13.0 | windows | fails |  | 0.9s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:196 (message):   Failed to find a Lua 5.1-compatible interpreter        Missing `LUA_PRG` (find_program of luajit, optional): mud add luajit |
| ninja | v1.13.2 | linux | builds with no manifest |  | 27.8s | 0.0s | pass (1) | pass |  |  |
| ninja | v1.13.2 | macos | builds with no manifest |  | 27.5s | 0.1s | pass (1) | pass |  |  |
| ninja | v1.13.2 | windows | builds with no manifest |  | 1m10s | 0.2s | pass (1) | pass |  |  |
| notepad-plus-plus | v8.9.9.1 | windows | fails |  | 1.6s |  |  |  | unclassified: | CMake Error at C:/s/h/hook/mud-hook-d0c1100ffb46f81a.cmake:2662:EVAL:13:EVAL:1 (_find_library):   Could not find SCINTILLA_STATIC_LIBRARY using the following names:   libscintilla |
| ogre | v14.6.4 | linux | fails |  | 3.9s |  |  |  | problem in mud: a download during configure with no hash | CMake Error at CMake/Dependencies.cmake:118 (message):   Downloading   https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz   failed: "Could not connect to server" |
| ogre | v14.6.4 | macos | fails |  | 9.9s |  |  |  | problem in mud: a download during configure with no hash | CMake Error at CMake/Dependencies.cmake:118 (message):   Downloading   https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz   failed: "Couldn't connect to server" |
| ogre | v14.6.4 | windows | fails |  | 23.0s |  |  |  | problem in mud: a download during configure with no hash | CMake Error at CMake/Dependencies.cmake:118 (message):   Downloading   https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz   failed: "Could not connect to server" |
| opencv | 5.1.0 | linux | builds with options |  | 6m48s | 0.2s | skipped | pass |  |  |
| opencv | 5.1.0 | macos | builds with options |  | 7m37s | 0.3s | skipped | pass |  |  |
| opencv | 5.1.0 | windows | builds with options |  | 13m08s | 0.5s | skipped | pass |  |  |
| openrct2 | v0.5.8 | linux | fails | openssl, curl, fontconfig | 1m33s |  |  |  | not on this system: tool gperf | error: `fontconfig` needs `gperf`, which is not installed |
| openrct2 | v0.5.8 | macos | fails |  | 11.3s |  |  |  | missing from the index: discordrpc | error: `openrct2` requires the CMake package `discordrpc`, which is neither a dependency nor in the index |
| openrct2 | v0.5.8 | windows | fails | freetype, libpng, zstd, sdl2 | 1m58s |  |  |  | unclassified: | CMake Error: The following variables are used in this project, but they are set to NOTFOUND. |
| protobuf | v37.1 | linux | builds with options |  | 5m51s | 0.1s | skipped | pass |  |  |
| protobuf | v37.1 | macos | builds with options |  | 8m13s | 0.1s | skipped | pass |  |  |
| protobuf | v37.1 | windows | builds with options |  | 9m52s | 0.3s | skipped | pass |  |  |
| quickjs-ng | v0.18.0 | linux | builds with no manifest |  | 13.7s | 0.0s | no tests | pass |  |  |
| quickjs-ng | v0.18.0 | macos | builds with no manifest |  | 3.8s | 0.0s | no tests | pass |  |  |
| quickjs-ng | v0.18.0 | windows | builds with no manifest |  | 13.3s | 0.2s | no tests | pass |  |  |
| raylib-examples | 6.2 | linux | builds with options |  | 14.5s | 0.0s | skipped | builds is the result |  |  |
| raylib-examples | 6.2 | macos | builds with options |  | 24.4s | 0.1s | skipped | builds is the result |  |  |
| raylib-examples | 6.2 | windows | builds with options |  | 42.2s | 0.2s | skipped | builds is the result |  |  |
| sdl-tests | release-3.4.22 | linux | builds with options |  | 28.1s | 0.1s | skipped | builds is the result |  |  |
| sdl-tests | release-3.4.22 | macos | builds with options |  | 42.6s | 0.1s | skipped | builds is the result |  |  |
| sdl-tests | release-3.4.22 | windows | builds with options |  | 42.0s | 0.3s | skipped | builds is the result |  |  |
| shaderc | v2026.5 | linux | builds with options |  | 5m19s | 0.1s | skipped | pass |  |  |
| shaderc | v2026.5 | macos | builds with options |  | 3m06s | 0.2s | skipped | pass |  |  |
| shaderc | v2026.5 | windows | builds with options |  | 7m07s | 0.4s | skipped | pass |  |  |
| SkyEmu | v5 | linux | builds with no manifest |  | 2m00s | 0.1s | skipped | builds is the result |  |  |
| SkyEmu | v5 | macos | builds with no manifest |  | 2m16s | 0.2s | skipped | builds is the result |  |  |
| SkyEmu | v5 | windows | builds with no manifest |  | 1m54s | 0.2s | skipped | builds is the result |  |  |
| slang | v12.2 | linux | fails |  | 1.6s |  |  |  | problem in mud: index package `boost_regex`: installs nothing | error: `boost_regex` installs nothing |
| slang | v12.2 | macos | fails |  | 3.0s |  |  |  | problem in mud: index package `boost_regex`: installs nothing | error: `boost_regex` installs nothing |
| slang | v12.2 | windows | fails |  | 3.7s |  |  |  | problem in mud: index package `boost_regex`: installs nothing | error: `boost_regex` installs nothing |
| squirrel | v3.2 | linux | builds with no manifest |  | 2.5s | 0.0s | no tests | pass |  |  |
| squirrel | v3.2 | macos | builds with no manifest |  | 2.2s | 0.0s | no tests | pass |  |  |
| squirrel | v3.2 | windows | builds with no manifest |  | 5.5s | 0.2s | no tests | timeout (exit 1) |  |  |
| teraterm | v5.7.2 | windows | fails |  | 1.6s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:12 (message):   CMAKE_GENERATOR_PLATFORM must be Win32, x64, or ARM64   (CMAKE_GENERATOR_PLATFORM=) |
| textadept | textadept_13.1 | linux | fails |  | 0.7s |  |  |  | missing from the index: gtk+-3.0 (pkg-config) | CMake Error at CMakeLists.txt:44 (message):   No suitable UI found.        Missing `QT` (find_package, optional): mud add qt      Missing `Curses` (find_package, optional): mud add ncurses |
| textadept | textadept_13.1 | macos | fails |  | 10.1s |  |  |  | problem in mud: FetchContent_Populate, which mud does not answer | CMake Error at CMakeLists.txt:234 (add_library):   Cannot find source file:      /Users/runner/work/_temp/s/h/src/cdk-dc5b76ffaa4ca181/slider.c |
| textadept | textadept_13.1 | windows | fails |  | 19.5s |  |  |  | problem in mud: FetchContent_Populate, which mud does not answer | CMake Error at CMakeLists.txt:224 (add_library):   Cannot find source file:      C:/s/h/src/libtermkey-a9cbec1729b80c93/driver-win-pdcurses.c |
| tic-80 | v1.4.1 | linux | builds with no manifest |  | 10.8s | 0.1s | skipped | builds is the result |  |  |
| tic-80 | v1.4.1 | macos | builds with no manifest |  | 20.4s | 0.2s | skipped | builds is the result |  |  |
| tic-80 | v1.4.1 | windows | fails |  | 40.2s |  |  |  | unclassified: | C:\s\w\tic-80\tic-80\src\studio\studio.c(2082): error C2220: the following warning is treated as an error |
| tidy-html5 | 5.8.0 | linux | builds with no manifest |  | 1.6s | 0.0s | no tests | pass |  |  |
| tidy-html5 | 5.8.0 | macos | builds with no manifest |  | 1.8s | 0.1s | no tests | pass |  |  |
| tidy-html5 | 5.8.0 | windows | fails |  | 4.9s |  |  |  | unclassified: | LINK : fatal error LNK1201: error writing to program database 'C:\s\w\tidy-html5\tidy-html5\.mud\build\dev\tidyd.pdb'; check for insufficient disk space, invalid path, or insufficient privilege |
| timg | v1.6.3 | linux | fails |  | 0.3s |  |  |  | missing from the index: libdeflate (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libsixel |
| timg | v1.6.3 | macos | fails |  | 0.4s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libsixel |
| tracy | v0.15.1 | linux | fails |  | 41.6s |  |  |  | problem in mud: FetchContent_Populate, which mud does not answer | CMake Error at CMakeLists.txt:75 (packageProject):   Unknown CMake command "packageProject". |
| tracy | v0.15.1 | macos | fails |  | 43.8s |  |  |  | problem in mud: FetchContent_Populate, which mud does not answer | CMake Error at CMakeLists.txt:75 (packageProject):   Unknown CMake command "packageProject". |
| tracy | v0.15.1 | windows | fails |  | 1m05s |  |  |  | problem in mud: FetchContent_Populate, which mud does not answer | CMake Error at CMakeLists.txt:75 (packageProject):   Unknown CMake command "packageProject". |
| transmission | 4.1.5 | linux | builds after adds | curl | 3m01s | 0.1s | skipped | pass |  |  |
| transmission | 4.1.5 | macos | builds after adds | curl | 5m15s | 1.2s | skipped | pass |  |  |
| transmission | 4.1.5 | windows | fails | curl | 40.9s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:300 (message):   Unable to find any supported crypto library.        Missing `FastFloat` (find_package, optional): mud add fast-float      Missing `Fmt` (find_package, optional): mud add fmt      Missing `RapidJSON` (find_package, optional): mud add rapidjson      Missi |
| uncrustify | uncrustify-0.84.0 | linux | builds with no manifest |  | 24.4s | 0.1s | pass (14) | pass |  |  |
| uncrustify | uncrustify-0.84.0 | macos | builds with no manifest |  | 54.4s | 0.2s | fail 13/14 | pass |  |  |
| uncrustify | uncrustify-0.84.0 | windows | builds with no manifest |  | 1m18s | 0.3s | timeout (14) | pass |  |  |
| upx | v5.3.1 | linux | builds with no manifest |  | 11.5s | 0.0s | pass (1500) | pass |  |  |
| upx | v5.3.1 | macos | builds with no manifest |  | 24.2s | 0.3s | fail 9/1500 | pass |  |  |
| upx | v5.3.1 | windows | builds with no manifest |  | 16.7s | 0.2s | pass (1599) | pass |  |  |
| userver | v3.3 | linux | fails | boost, openssl, yaml-cpp, zstd, jemalloc, zlib, libev, nghttp2, liburing, c-ares, curl, sqlite3, hiredis | 13m54s |  |  |  | problem in mud: index package `clickhouse-cpp`: installs no CMake package | error: `clickhouse-cpp` installs no CMake package |
| userver-core | v3.3 | linux | fails | boost, openssl, yaml-cpp, zstd, jemalloc, zlib, libev, nghttp2, liburing, c-ares, curl | 15m42s |  |  |  | missing from the index: libcrypto++ (pkg-config) | CMake Error at universal/CMakeLists.txt:241 (target_link_libraries):   Target "userver-universal" links to:      re2::re2    but the target was not found.  Possible reasons include:      * There is a typo in the target name.     * A find_package call is missing for an IMPORTED target.     * An ALIAS |
| userver-core | v3.3 | macos | fails | boost, yaml-cpp, zstd, cryptopp, fmt | 23m48s |  |  |  | unclassified: | CMake Error at cmake/DetectVersion.cmake:168 (message):   Failed to find 'brew' |
| UVAtlas | oct2025 | windows | builds with no manifest |  | 5.7s | 0.2s | skipped | fail (exit 2) |  |  |
| vulkan-examples | 4415c09b08f3042d12c018944cc6641e1cca07d3 | linux | fails |  | 3.6s |  |  |  | unclassified: | CMake Error at /s/h/hook/mud-hook-d0c1100ffb46f81a.cmake:2662:EVAL:13:EVAL:1 (_find_library):   Could not find Vulkan_LIBRARY using the following names: vulkan |
| vulkan-examples | 4415c09b08f3042d12c018944cc6641e1cca07d3 | macos | fails |  | 12.2s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/hook/mud-hook-d0c1100ffb46f81a.cmake:2662:EVAL:13:EVAL:1 (_find_library):   Could not find Vulkan_LIBRARY using the following names: MoltenVK |
| vulkan-examples | 4415c09b08f3042d12c018944cc6641e1cca07d3 | windows | builds with no manifest |  | 4m49s | 1.1s | skipped | builds is the result |  |  |
| wabt | 1.0.42 | linux | builds with no manifest |  | 48.1s | 0.1s | no tests | pass |  |  |
| wabt | 1.0.42 | macos | builds with no manifest |  | 1m11s | 0.6s | no tests | pass |  |  |
| wabt | 1.0.42 | windows | builds with no manifest |  | 1m37s | 0.7s | no tests | pass |  |  |
| weechat | v4.10.6 | linux | fails |  | 0.5s |  |  |  | missing from the index: libgcrypt (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libgcrypt>=1.8.0 |
| weechat | v4.10.6 | macos | fails |  | 2.0s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libgcrypt>=1.8.0 |
| woof | woof_16.0.0 | linux | builds after adds | sdl3, openal-soft | 1m24s | 0.0s | skipped | builds is the result |  |  |
| woof | woof_16.0.0 | macos | builds after adds | sdl3, openal-soft | 1m32s | 0.1s | skipped | builds is the result |  |  |
| woof | woof_16.0.0 | windows | fails | sdl3, openal-soft | 4m03s |  |  |  | problem in mud: index package `openal-soft` fails at building | C:\s\h\src\openal-soft-8a6f3f1e8e4317ef\alc\alc.cpp(1784): error C3889: call to object of class type 'std::ranges::views::_Transform_fn': no matching call operator found |
| xmrig | v6.27.0 | linux | builds after adds | hwloc, libuv, openssl | 1m51s | 0.0s | no tests | pass |  |  |
| xmrig | v6.27.0 | macos | builds after adds | hwloc, libuv, openssl | 1m52s | 0.1s | no tests | pass |  |  |
| xmrig | v6.27.0 | windows | fails | hwloc | 2.5s |  |  |  | missing from the index: `hwloc` has no Windows recipe | error: `hwloc` needs `sh`, which is not installed |
| xournalpp | v1.3.8 | linux | fails |  | 36.8s |  |  |  | missing from the index: glib-2.0 (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - glib-2.0 >= 2.32.0    - gtk+-3.0 >= 3.18.9    - poppler-glib >= 0.41.0    - gthread-2.0 >= 2.4.0    - libxml-2.0 >= 2.0.0 |
| xournalpp | v1.3.8 | macos | fails |  | 40.5s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - glib-2.0 >= 2.32.0    - gtk+-3.0 >= 3.18.9    - poppler-glib >= 0.41.0    - |
| yquake2 | QUAKE2_8_70 | linux | builds after adds | sdl3, curl | 1m35s | 0.0s | skipped | builds is the result |  |  |
| yquake2 | QUAKE2_8_70 | macos | builds after adds | sdl3, curl | 1m59s | 0.1s | skipped | builds is the result |  |  |
| yquake2 | QUAKE2_8_70 | windows | builds after adds | sdl3, curl | 43.5s | 0.2s | skipped | builds is the result |  |  |
| z3 | z3-5.5.0 | linux | builds with no manifest |  | 19m27s | 0.1s | skipped | pass |  |  |
| z3 | z3-5.5.0 | macos | builds with no manifest |  | 8m53s | 0.1s | skipped | pass |  |  |
| z3 | z3-5.5.0 | windows | builds with no manifest |  | 15m55s | 0.2s | skipped | pass |  |  |
| znc | znc-1.10.3 | linux | builds with no manifest |  | 41.2s | 0.0s | no tests | pass |  |  |
| znc | znc-1.10.3 | macos | builds with no manifest |  | 47.2s | 0.2s | no tests | pass |  |  |
| zopfli | zopfli-1.0.3 | linux | builds with no manifest |  | 1.1s | 0.0s | no tests | pass |  |  |
| zopfli | zopfli-1.0.3 | macos | builds with no manifest |  | 3.0s | 0.2s | no tests | pass |  |  |
| zopfli | zopfli-1.0.3 | windows | builds with no manifest |  | 2.5s | 0.2s | no tests | pass |  |  |
