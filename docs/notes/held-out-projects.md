# Wrapped mode on projects it was never tried on

The 75 projects of [wrapped-projects.md](wrapped-projects.md) were measured, and then what they showed was fixed, so their numbers partly measure the fixing. These 40 were chosen by a rule written down first, built once with `mud build` in wrapped mode on the three systems, and nothing in `src/` or `registry/` was changed afterwards. The list is [tests/sweep/held-out.toml](../../tests/sweep/held-out.toml); the sweep is the same one ([run.py](../../tests/sweep/run.py), [sweep.yml](../../.github/workflows/sweep.yml) with `file=tests/sweep/held-out.toml`).

**Which `mud`.** `main` at 4cf7ed2, with the index built into it (`MUD_INDEX=builtin`). Sweep runs [50874752564](https://github.com/flicksell/mudskipper/actions/runs/50874752564) (Linux and Windows) and [50886067910](https://github.com/flicksell/mudskipper/actions/runs/50886067910) (macOS, and 12 Linux and Windows results the harness fix below could change); checks in [50887221223](https://github.com/flicksell/mudskipper/actions/runs/50887221223), [50910624656](https://github.com/flicksell/mudskipper/actions/runs/50910624656) and [50916826062](https://github.com/flicksell/mudskipper/actions/runs/50916826062) ([held-out-check.yml](../../.github/workflows/held-out-check.yml)).

**Since then** a project with no `mud.toml` is built with what the machine has. The same 40 projects, compared with plain CMake: [like-cmake.md](like-cmake.md).

## The rule

Searched on GitHub on 2026-12-21, by stars, one topic per kind, repositories whose language is C or C++ and that are not archived (`archived:false`). For each kind, the first five in that order that:

1. are not in [projects.toml](../../tests/sweep/projects.toml) and are not in `registry/`, alone or as part of a package (by repository);
2. have a `CMakeLists.txt` at the root of the repository;
3. were not already taken for an earlier kind (the kinds in the order of the table);
4. build for a desktop or server host at all (not only firmware, a board's operating system, or another language's package);
5. do not need a proprietary SDK, and do not take more than an hour to build by the project's own documentation.

Nothing else was looked at: not the build system beyond rule 2, not the dependencies, not whether it was likely to work. Rules 4 and 5 left out two projects, rule 5 none.

**The version.** The latest GitHub release. Where the latest release has a name that moves (`latest`, `Latest`) or there is none, the highest version tag; where the release is a packaging tag (coturn's `docker/4.19.2-r0`), the source release it names (`4.19.2`). Where the newest release or tag is more than three years old, the head of the default branch on 2026-12-21, as a commit: azerothcore (its release v4.0.0 is from 2021) and cuberite (1.7EOL, 2019).

**The settings.** `systems` from each README (DuckStation's README says its CMake build is not supported on Windows; clifm's README lists Linux, BSD and macOS; zeal's README names Linux, BSD and Windows); all three otherwise. `run` only where the README shows the `--version` or `--help` of a command-line program: Clipboard (`cb --help`) and rhubarb (`rhubarb --version`); GUI programs and games are never started. `options` only where the README's own build commands set them (not a linked page), without `CMAKE_*` variables, which are the build type and install paths: tabulate (`SAMPLES`, `USE_CPP17`), matplotplusplus (`MATPLOTPP_BUILD_EXAMPLES=OFF`, `MATPLOTPP_BUILD_SHARED_LIBS=ON`, `MATPLOTPP_BUILD_TESTS=OFF`) and Serial Studio (`PRODUCTION_OPTIMIZATION=ON`). Pistache's README builds it with Meson; it has a root `CMakeLists.txt`, so rule 2 keeps it, with no options. No `add` lists.

| Kind | Search | Taken (stars) | Passed over: in projects.toml or the index | Passed over: no root `CMakeLists.txt` | Passed over: other rule |
|---|---|---|---|---|---|
| Command-line tools | `topic:cli language:C language:C++` | Slackadays/Clipboard (5,958), dankamongmen/notcurses (4,804), DanielSWolf/rhubarb-lip-sync (2,934), p-ranav/tabulate (2,185), leo-arch/clifm (1,746) | CLIUtils/CLI11, tukaani-project/xz | jarun/nnn, allinurl/goaccess, kunkundi/crossdesk, hpjansson/chafa, dvorka/hstr, neomutt/neomutt, emersion/mako, jhawthorn/fzy, tio/tio, microsoft/ProcDump-Linux, altdesktop/playerctl, jfernandez/bpftop, p-gen/smenu, microsoft/intelligent-terminal, yoanbernabeu/grepai, pixop/video-compare | - |
| Games | `topic:game language:C language:C++` | CleverRaven/Cataclysm-DDA (13,687), azerothcore/azerothcore-wotlk (9,261), OpenTTD/OpenTTD (8,615), wesnoth/wesnoth (7,042), vcmi/vcmi (6,110) | OpenRCT2/OpenRCT2, fogleman/Craft, diasurgical/DevilutionX, recastnavigation/recastnavigation, endless-sky/endless-sky | mapeditor/tiled, valentderah/totk-pc-recomp, diasurgical/devilution, 0xFA11/MultiplayerNetworkingResources, Provenance-Emu/Provenance | - |
| Emulators | `topic:emulator language:C language:C++` | shadps4-emu/shadPS4 (34,542), RPCS3/rpcs3 (20,667), PCSX2/pcsx2 (16,309), dolphin-emu/dolphin (15,995), stenzek/duckstation (11,176) | - | ish-app/ish | - |
| GUI applications | `topic:qt language:C language:C++` | barry-ran/QtScrcpy (33,379), flameshot-org/flameshot (31,974), dail8859/NotepadNext (14,925), zealdocs/zeal (12,936), PrismLauncher/PrismLauncher (11,453) | - | moonlight-stream/moonlight-qt, mapeditor/tiled | - |
| Network servers and daemons | `topic:server language:C language:C++` | coturn/coturn (14,644), mumble-voip/mumble (8,495), cuberite/cuberite (5,469), pistacheio/pistache (3,470), open62541/open62541 (3,310) | OpenRCT2/OpenRCT2, boostorg/beast (part of `boost`) | yuesong-feng/30dayMakeCppServer, kbengine/kbengine, gluster/glusterfs | azerothcore/azerothcore-wotlk: taken for games |
| Scientific and numeric code | `topic:scientific-computing language:C language:C++` | mlpack/mlpack (5,748), alandefreitas/matplotplusplus (4,958), arrayfire/arrayfire (4,921), dpilger26/NumCpp (3,977), mfem/mfem (2,323) | - | ProjectPhysX/FluidX3D, bshoshany/thread-pool, BOINC/boinc | - |
| Libraries built as projects with their own examples | `topic:library language:C language:C++` | webview/webview (14,369), FreeRDP/FreeRDP (14,208), apache/thrift (10,975), libgit2/libgit2 (10,664), tdlib/td (9,404) | ocornut/imgui, curl/curl, wolfpld/tracy | OpenGenus/cosmos | - |
| Embedded-style C | `topic:embedded language:C` | wasm3/wasm3 (8,116), Serial-Studio/Serial-Studio (7,380), wasm-micro-runtime/wasm-micro-runtime (6,266), nanopb/nanopb (5,634), stlink-org/stlink (5,275) | raysan5/raylib | micropython/micropython, cesanta/mongoose, hathach/tinyusb, littlefs-project/littlefs, lmarzen/esp32-weather-epd | zephyrproject-rtos/zephyr: an operating system built for boards (rule 4); hrvach/deskhop: firmware for a microcontroller (rule 4) |

The GUI kind is the `qt` topic: `desktop-app`, the first choice, lists mostly repositories that are not projects, and `gui` lists mostly libraries. Games are `game`, not `game-engine`.

## How it ran

As in [wrapped-projects.md](wrapped-projects.md), "How it is measured": the same runners and the same bare Linux image, a shallow clone at the tag, `mud build` with no manifest (or with the manifest of the README's options), and while the build fails with an error that names a library of the index, `mud add` it and build again.

Two faults of the harness itself were found in the first run and fixed before the second (commit 83539eb), and only the results they could change were run again:

- `mud`'s help now ends with "; `mud init` writes a mud.toml ...", and on Windows lines end in CRLF; the sweep's pattern for `help: ... mud add <name>` matched neither, so it never ran an add that `mud` had named (NumCpp's Boost, mumble's and libgit2's OpenSSL, Cataclysm's ncurses on Windows). The sweep also now acts on `mud`'s `Missing ... : mud add <name>` lines (which it did not know) when the help names no add; these adds are kept apart in the results (`missing_adds`). One build depended on one: OpenTTD on Linux (`sdl2`, named by a Missing line while the help named `Allegro`, which is not in the index).
- QtScrcpy's submodule has an SSH URL, and the runners have no SSH key; submodules on GitHub are now fetched over HTTPS.

macOS jobs that no runner took (GitHub: "The job was not acquired by Runner ... capacity constraints") were run again: the whole of macOS once, and wesnoth's twice more. Nothing was run again to change a result.

## Results

| | Linux | macOS | Windows |
|---|---:|---:|---:|
| **Built** | **10 / 40** | **10 / 39** | **6 / 38** |
| with no manifest | 4 | 7 | 3 |
| with the README's options | 2 | 1 | 1 |
| after `mud add` (adds) | 4 (4) | 2 (2) | 2 (2) |
| Failed: problem in `mud` | 11 | 10 | 13 |
| Failed: missing from the index | 10 | 9 | 12 |
| Failed: an index entry that is wrong | 1 | 1 | 2 |
| Failed: a tool or system package the machine lacks, which the project's instructions name | 7 | 6 | 3 |
| Failed: the project's own (fails with plain CMake there too) | 1 | 3 | 2 |

- **No manifest:** mfem, cuberite, open62541 and wasm-micro-runtime on Linux; OpenTTD, mfem, libgit2, cuberite, open62541, wasm-micro-runtime and TDLib on macOS; OpenTTD, mfem and open62541 on Windows.
- **The README's options:** tabulate (all three), matplotplusplus (Linux).
- **After adds:** Clipboard (`openssl`) and NumCpp (`boost`) on all three; libgit2 (`openssl`) and OpenTTD (`sdl2`) on Linux. With the help lines alone, as before the harness fix, Linux is 9 / 40.
- Every second `mud build` with nothing changed took under half a second. Clipboard's `cb --help` passed on all three. `mud test`: mfem's 99 tests fail on all three because its test programs are not in the default build (CTest finds no executable; the same with plain CMake until the `tests` target is built); libgit2 passes 9 of 12 on Linux (the three that fail need the network: `online`, `proxy`, `auth_clone`) and 12 of 12 on macOS.
- Of the 21 large projects, OpenTTD built on all three (6m40s on Linux, 4m07s on macOS, 8m20s on Windows) and TDLib on macOS; the rest stopped, most within their first minutes of configure. Building the index's Qt took about 22 minutes on Linux, for each project that asked for it.

## Failures by cause

Every failure, read from the log. "Checked" means a plain CMake build on the same runner (the same bare image on Linux), in the check runs above.

| Project | Linux | macOS | Windows |
|---|---|---|---|
| arrayfire | mud: N6 (FFTW) | mud: N6 | mud: N6 |
| azerothcore | mud: N1 (then `readline`, missing; `readline` added since) | mud: N1 | mud: N9 (git) |
| Cataclysm-DDA | tool: gettext (`msgfmt`), named in its build docs | project: its Curses lookup finds the SDK's library but no header (`CURSES_INCLUDE_PATH`); `Curses` is the system's on macOS (checked, plain CMake fails the same) | missing: `ncurses` is built on Linux and macOS only |
| clifm | missing: libmagic (no lookup; checked, plain CMake fails the same; `libmagic` added since, though clifm has no lookup for it) | system package: libintl (`Intl`), in its dependencies list | (not supported) |
| Clipboard | built | built | built |
| coturn | missing: libmicrohttpd (after `openssl`, `libevent`, `libpq`, `hiredis`; `libmicrohttpd` added since) | missing: libmicrohttpd (added since) | entry: `pthreads4w` does not answer `pthreads` (fixed since) |
| cuberite | built | built | project: its bundled fmt uses `stdext::checked_array_iterator`, which this MSVC lacks (checked) |
| Dolphin | missing: libevdev (added since) | missing: Qt Svg (after `zlib`, `qt`; `qtsvg` added since, though `find_package(Qt6 COMPONENTS ...)` does not suggest split module entries) | mud: N10 (PowerShell) |
| DuckStation | project: needs its prebuilt dependency pack (checked) | project: the same | (not supported) |
| flameshot | mud: N3 (Qt Widgets; worked around in `qt` since; underlying `mud` issue remains) | mud: N3 (worked around in `qt` since; underlying `mud` issue remains) | mud: N5 (kdsingleapplication's DLL) |
| FreeRDP | tool: nasm, for the index's `ffmpeg` | tool: nasm | missing: `ffmpeg` is built on Linux and macOS only |
| libgit2 | built (`openssl`) | built | mud: K5 (`git2.pdb` twice) |
| matplotplusplus | built (options) | project: its Debug flags add `-fsanitize=leak`, which Apple Clang refuses (checked) | project: C4834 as an error, `/WX` of its own (checked) |
| mfem | built | built | built |
| mlpack | missing: Armadillo (`armadillo` and `openblas` added since, though mlpack uses `find_path` rather than `find_package`) | missing: Armadillo (added since) | missing: Armadillo (added since) |
| mumble | tool: `g++-multilib` for its 32-bit overlay, named in its Linux build docs (after `openssl`) | missing: Qt 5 | mud: N9 (`fxc`; checked, plain CMake finds it) |
| nanopb | tool: `protoc` and Python's `protobuf`, named in its README | tool: the same | tool: the same |
| notcurses | mud: N7 (`ncursesw`, `tinfo`) | mud: N7 | missing: libunistring (after `doctest`; `libunistring` added for Linux and macOS only — upstream requires Cygwin or MSYS on Windows) |
| NotepadNext | missing: Qt Core5Compat (and N3; `qt5compat` added and N3 worked around since, though `find_package(Qt6 COMPONENTS ...)` does not suggest split module entries) | missing: Qt Core5Compat (same) | missing: Qt Core5Compat (same) |
| NumCpp | built (`boost`) | built (`boost`) | built (`boost`) |
| open62541 | built | built | built |
| OpenTTD | built (`sdl2`) | built | built |
| PCSX2 | missing: plutovg (after 7 adds; `plutovg` added since) | missing: plutovg (added since) | missing: plutovg (added since) |
| pistache | mud: N8 (RapidJSON) | mud: N8 | mud: N8 |
| PrismLauncher | missing: ECM (CMake modules only; `mud` rejects packages that define no target) | missing: ECM (same) | missing: ECM (same) |
| QtScrcpy | missing: Qt Multimedia (and N3; `qtmultimedia` added since, though `mud` probe/leak issues and split `Qt6` component suggestions remain) | missing: Qt Multimedia (same) | missing: Qt Multimedia (same) |
| rhubarb | mud: N4 (googletest) | tool: a JDK 8 for its Spine extension, named in its README (Gradle fails on Java 25) | mud: N4 |
| RPCS3 | mud: N2 | mud: N2 | mud: N2 |
| Serial Studio | missing: Qt Qml (`qtdeclarative` and `qtshadertools` added since, though Windows disk-space limits and split `Qt6` component suggestions remain) | missing: Qt Qml (same) | missing: Qt Qml (same) |
| shadPS4 | mud: K4 (prebuilt FFmpeg, no hash) | mud: K4 | mud: N4 (spdlog's fmt), then K4 |
| stlink | mud: N11 (checked) | mud: N11 | entry: the built `libusb` is refused ("does not satisfy"; stlink's own `Findlibusb.cmake` aborts on MSVC without `VCPKG_TARGET_TRIPLET`, not a `libusb` entry fault) |
| tabulate | built (options) | built (options) | built (options) |
| TDLib | tool: gperf, named in its README | built | tool: gperf |
| thrift | mud: N12 (OpenSSL) | tool: bison; the Xcode tools' 2.3 does not take the project's `--file-prefix-map` | tool: flex, named in its Windows install doc |
| vcmi | tool: nasm, for the index's `ffmpeg` | tool: nasm | missing: `ffmpeg` is built on Linux and macOS only |
| wasm-micro-runtime | built | built | mud: N8 (zycore) |
| wasm3 | mud: N5 (uvwasi) | mud: N5 | mud: K5 (`uvwasi.lib` twice) |
| webview | system package: GTK and WebKitGTK, named in its README | mud: N10 (Doxygen, for its documentation, on by default; the runner has no doxygen either) | mud: N13 (WebView2 `.nupkg`) |
| wesnoth | entry: `libvorbis` does not answer `VorbisFile` (after 4 adds; fixed since) | entry: the same (after the same 4 adds; fixed since) | missing: `icu` is built on Linux and macOS only (Windows recipe added since) |
| zeal | missing: ECM (CMake modules only; `mud` rejects packages that define no target) | (not supported) | missing: Qt WebEngine and WebChannel |

Missing from the index, by how many project-systems they block: Qt modules beyond qtbase (Core5Compat, Qml, Multimedia, Svg, WebEngine, and Qt 5 for mumble: 12), ECM (4), `ffmpeg`, `icu` and `ncurses` on Windows (4), plutovg (3), Armadillo (3), libmicrohttpd (2), libevdev, libmagic, libunistring (1 each), and readline behind azerothcore's first stop. Of the tools, nasm blocks four (the index's `ffmpeg` recipe needs it; neither FreeRDP's nor vcmi's README names it, so these four are counted with the tools only loosely) and gperf two.

**Changed since** (branch `tools-on-path`): the builds still stop, as `mud` installs no tools, but each error now names the tool and what installs it on that system. Before, TDLib's `gperf` and Cataclysm-DDA's gettext got only a `[cmake]` line for a machine that has them, thrift's `flex` on Windows no command, and `nasm` on macOS the Xcode command line tools, which do not have it. Seen in runs [51048011299](https://github.com/flicksell/mudskipper/actions/runs/51048011299) (TDLib and thrift on Windows) and [51048042420](https://github.com/flicksell/mudskipper/actions/runs/51048042420) (TDLib, Cataclysm-DDA, FreeRDP and vcmi on Linux). For thrift on macOS the failed build's help says that `/usr/bin/bison` is 2.3 and how to use Homebrew's; the macOS messages are covered by unit tests only.

## Problems in mud

New ones first, each with its smallest reproduction. "Reproduced" means run with `mud` from this branch on the runner named, in the check runs above.

### N1. An index entry's aliases collide with the project's own targets: 1 project (2 project-systems)

**Fixed since.** A `find_package` answer no longer defines an alias without `::`; a link that names one reaches the library's target at the end of the configure, unless the project has a target of that name ([interception.md](../contracts/interception.md), "From the store", step 8).

The zlib entry has `aliases = { zlib = "ZLIB::ZLIB", ... }`, and aliases are defined whenever the package is answered, by `find_package` too ([index.md](../contracts/index.md)). azerothcore makes its own `zlib` target after `find_package(ZLIB)`:

```cmake
cmake_minimum_required(VERSION 3.20)
project(zlibalias C)
find_package(ZLIB REQUIRED)
add_library(zlib SHARED IMPORTED GLOBAL)
```

Reproduced on Linux after `mud add zlib`: "add_library cannot create imported target "zlib" because another target with the same name already exists". Plain CMake creates no `zlib` target.

### N2. RPCS3's `find_package(ZLIB QUIET REQUIRED)` fails without `mud add zlib`: 1 project (3 project-systems)

In `3rdparty/zlib/CMakeLists.txt`, inside `if(USE_SYSTEM_ZLIB)`, with `--release`: the configure stops with "mud: package ZLIB is not a dependency of this build", and `mud` prints no help and no Missing line. Not reduced: the same call alone in a three-line project is named (`mud add zlib`) on Linux and Windows.

**Fixed** (branch `missing-lines`). The difference is RPCS3's own `buildfiles/cmake/FindZLIB.cmake` on `CMAKE_MODULE_PATH`, which takes itself off the path and looks `ZLIB` up again. The hook ran the project's module for the outer lookup and logged it found (a module that lets a `REQUIRED` lookup through decides it), and answered the nested one "not found"; `mud` named only lookups nested in none. Reduced:

```cmake
# CMakeLists.txt
cmake_minimum_required(VERSION 3.20)
project(wrapfind C)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(ZLIB QUIET REQUIRED)
# cmake/FindZLIB.cmake
list(REMOVE_ITEM CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR})
find_package(ZLIB)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR})
```

A lookup nested in another by a file of the project's source now counts as the project's, required when the one around it of the same name is ([wrapped.md](../contracts/wrapped.md), "Lookups answered not found"): ``Missing `ZLIB` (find_package): mud add zlib``, and the help ``mud answered `ZLIB` "not found": mud add zlib``.

### N3. The store's Qt refuses its own Widgets module: 1 project (2 project-systems), and behind others

`find_package(Qt6 COMPONENTS ... Widgets)` reaches the store's `Qt6Config.cmake`, whose nested `find_package(Qt6Widgets)` is answered "mud: package Qt6Widgets is not a dependency of this build", though `lib/cmake/Qt6Widgets/Qt6WidgetsConfig.cmake` is installed. `mud` then says only that the built `qt` "does not satisfy" the components, not which. On Windows kdsingleapplication got past it.

```cmake
cmake_minimum_required(VERSION 3.21)
project(qtwidgets CXX)
find_package(Qt6 REQUIRED COMPONENTS Core Network Widgets)
```

Reproduced on Linux after `mud add qt`. flameshot stops here on Linux and macOS; NotepadNext, QtScrcpy and Dolphin ask for Widgets too, but are counted under the modules the index lacks, which they also need.

*Fixed in `mud` since this run.* Three faults of `mud` met here, and none of them was Qt's. The workarounds that the `qt` entries carried meanwhile are gone.

- What a library's own Find module found on the platform when the library was built was not found again when the library was loaded: `Qt6GuiDependencies.cmake` looks `XKB` up with Qt's `FindXKB.cmake`, which was confined to the store, so Qt6Gui and Qt6Widgets were not found (on macOS, `GSSAPI` for Qt6Network). Such names are now recorded with the entry and searched for as they were then.
- On macOS, Qt's configure writes into its source, and the lookups that had been refused by then were promoted before the build was started again in a copy of the source. The copy now comes first.
- Target discovery read the text of config files to tell whether a package loads what its targets link, and Qt's name their dependencies in lists. CMake is asked instead.

A component that the store's copy lacks is now named with the package's own reason, and with the `mud add` of the package that provides it. The table above keeps the results of the run.

Seen again on 23 December 2026 (sweep run 51205403181, eight projects that use Qt, extra-cmake-modules or Armadillo): none stops at Qt Widgets, Qt Multimedia, Qt5Compat, extra-cmake-modules or Armadillo any more. QtScrcpy builds on Windows; on Linux it needs a header Qt installs only when the XCB development packages are there, which the runner lacks. The others stop later: flameshot and NotepadNext at N5, zeal and PrismLauncher at Qt modules the index does not have (WebEngine and WebChannel, NetworkAuth), Dolphin at nasm (at `PowerShell` on Windows), mlpack at ensmallen, and Serial Studio at mimalloc's `.pc` file on Linux and at a full disk on Windows.

Seen again on 24 December 2026, isolated, before and after a round of fixes (baseline sweep 51439108247; then 51452176731 and 51579487193). No macOS runner was free for the baseline.

| Project | Linux before | Linux after | Windows before | Windows after |
|---|---|---|---|---|
| flameshot | builds | builds | links; the `windeployqt` it then runs cannot read a program with a static Qt | builds, with no other Qt on `PATH`, now that `qt` leaves `windeployqt` out |
| NotepadNext | QSimpleUpdater, added by CPM.cmake in one folder, unknown in another | builds | the same | builds |
| QtScrcpy | a header of Qt's XCB support, which the runner's Qt lacks | the same, and the error says which packages to install | builds | builds (baseline) |
| Dolphin | its own zlib, which its libspng looks up | links Vulkan Memory Allocator twice: its own and the one in the static Qt6Gui | the same as Linux | builds, with nothing added |
| Serial Studio | mimalloc's `.pc` file | the time limit: Qt is built twice, the second time with the zlib the project declares | disk full while `qtdeclarative` is installed | the same |
| PrismLauncher | NetworkAuth | cmark, which the index does not have | NetworkAuth | cmark |
| zeal | WebChannel and WebEngine | WebEngine, not run again | WebChannel and WebEngine | WebEngine, not run again |
| mlpack | ensmallen, which the index does not have | not run again | ensmallen | not run again |

### N4. A FetchContent library answered from the store cannot take the project's settings: 2 projects (3 project-systems)

**Fixed since.** The library is built in the project's own build, as FetchContent builds it, from the pinned source ([wrapped.md](../contracts/wrapped.md), "Built with the project").

The store's targets are imported, and a project that sets private properties on the targets it declared stops: rhubarb's `target_compile_options(gmock PRIVATE ...)` on googletest, shadPS4's spdlog doing the same to `fmt`.

```cmake
cmake_minimum_required(VERSION 3.24)
project(fcprivate CXX)
include(FetchContent)
FetchContent_Declare(googletest GIT_REPOSITORY https://github.com/google/googletest.git GIT_TAG v1.16.0)
FetchContent_MakeAvailable(googletest)
target_compile_options(gtest PRIVATE -w)
```

Reproduced on Linux: "target_compile_options may only set INTERFACE properties on INTERFACE targets".

### N5. A FetchContent library that also builds a shared library is refused: 2 projects (3 project-systems)

**Fixed since**, as N4. A declared library that fails to build in the store is built with the project too: that takes wasm3 past uvwasi's K5 on Windows, because its `UVWASI_BUILD_SHARED OFF` then reaches uvwasi.

wasm3 declares uvwasi, which builds a static and a shared library; `mud` builds it and stops: "`uvwasi` installs a shared library: lib/libuvwasi.so" (Linux, macOS). flameshot's kdsingleapplication on Windows: "installs a shared library: bin/kdsingleapplication-qt6.dll". The help is to find the library's own option. Not reduced beyond those two.

### N6. A failed configure is blamed on a download that was not the cause, and the Missing list is dropped: 1 project (3 project-systems)

arrayfire's configure tries to download a file only to test whether it is online, and goes on without it; it stops later at "FFTW not found" (`fftw3` is in the index). `mud` says the configure failed because it stopped a download, and prints none of the Missing lines, so the user is never told `mud add fftw3`.

```cmake
cmake_minimum_required(VERSION 3.20)
project(downloadprobe C)
file(DOWNLOAD https://github.com/madler/zlib/blob/v1.3.1/README ${CMAKE_BINARY_DIR}/probe STATUS status)
find_package(ZLIB)
if(NOT ZLIB_FOUND)
  message(FATAL_ERROR "zlib is required")
endif()
```

Reproduced on Linux: "configuring `downloadprobe` failed, and mud stopped a download it made", and no `Missing ZLIB` line.

**Fixed** (branch `missing-lines`). The `Missing` lines are shown whatever explains the failure (less the lookup the error itself names), and a stopped `file(DOWNLOAD)` is the error only when the failure follows from it: CMake's error messages name its URL, its destination, its file and line, or a download at all, or there is no CMake error to tell by; a stopped `FetchContent_Populate` always is ([interception.md](../contracts/interception.md), "Downloads during a configure"). The reproduction (run on macOS) now ends ``Missing `ZLIB` (find_package, optional): mud add zlib`` and ``configuring `downloadprobe` failed``, help ``mud answered `ZLIB` "not found": mud add zlib``. arrayfire still stops at its `FetchContent_Populate` of forge (N8), after its `Missing` lines, `FFTW` first.

### N7. pkg-config modules named otherwise than their package are not matched to the index: 1 project (2 project-systems)

notcurses asks pkg-config for `ncursesw` and `tinfo` (and `libavcodec`); the index has `ncurses` and `ffmpeg`, but a module is matched by its own name ([wrapped.md](../contracts/wrapped.md), "Lookups answered not found"), so the Missing lines say to leave them to the machine. An entry has no way to say which modules it provides.

```cmake
cmake_minimum_required(VERSION 3.20)
project(pkgconfigname C)
find_package(PkgConfig REQUIRED)
pkg_check_modules(NCURSES REQUIRED ncursesw)
```

Reproduced on Linux: `Missing ncursesw (pkg-config, optional): if this machine has it, add pkg-config-from-machine = ["ncursesw"]`.

**Fixed** (branch `missing-lines`), with no key in any entry: [registry/installs.txt](../../registry/installs.txt) holds the pkg-config modules and the top-level include names each entry installed in a Library Corpus run ([51031618375](https://github.com/flicksell/mudskipper/actions/runs/51031618375): every entry on Linux, and the entries of two of its six Windows shards; 191 of the 193 entries, all but pybind11, which `mud` does not keep in the store because it looks up Python's development files, and pthreads4w, built on Windows only), written by [tests/corpus/installs.py](../../tests/corpus/installs.py), read like the index and checked against it by `mud_unit` ([index.md](../contracts/index.md), "What entries install"). A module or header one entry alone installs names it, and of the lookups CMake's error names, those the index answers come first: the reproduction gives ``Missing `ncursesw` (pkg-config, optional): mud add ncurses``; `libavcodec` gives `ffmpeg`. `tinfo` stays left to the machine: the index's ncurses is built without a separate terminfo library. (`libdeflate` and `flac++` were matched before; `gnutls` is not in the index.)

### N8. `FetchContent_Populate` downloads are stopped: 2 projects (4 project-systems), fixed

pistache populates RapidJSON, and wasm-micro-runtime populates zycore on Windows, with `FetchContent_Populate`; the offline configure stops them, and `mud` answers only `FetchContent_MakeAvailable`. This is as [wrapped.md](../contracts/wrapped.md) says ("`FetchContent_Populate` and `ExternalProject` are unchanged"), and `mud` names it, but it is not among the problems of wrapped-projects.md, and plain CMake builds them.

```cmake
cmake_minimum_required(VERSION 3.20)
project(populate C)
include(FetchContent)
FetchContent_Declare(rapidjson GIT_REPOSITORY https://github.com/Tencent/rapidjson.git GIT_TAG v1.1.0)
FetchContent_Populate(rapidjson)
```

From the projects' logs; this form was not run on its own.

**Fixed** ([wrapped.md](../contracts/wrapped.md), "FetchContent_Populate"): the declared source is pinned, fetched and handed to the call. The reproduction builds; both projects make the call in this form. pistache's tests also declare googletest at `GIT_TAG origin/main`, which was refused as neither a tag nor a branch and is now read as the branch `main`. The two projects themselves were not built again.

### N9. On Windows, `find_program` does not find what is on `PATH`: 2 projects (2 project-systems)

azerothcore's own `FindGit.cmake` (`find_program(GIT_EXECUTABLE NAMES git git.cmd HINTS ENV PATH)`) and mumble's search for the effect compiler `fxc` find nothing under `mud`; plain CMake on the same runner finds both (checked: "Found git binary : C:/Program Files/Git/ucrt64/bin/git.exe", and mumble's configure goes past its overlay).

```cmake
cmake_minimum_required(VERSION 3.20)
project(findprogrampath C)
find_program(GIT_EXECUTABLE NAMES git git.cmd HINTS ENV PATH)
if(NOT GIT_EXECUTABLE)
  message(FATAL_ERROR "git not found")
endif()
```

Reproduced on Windows, with `git` on `PATH`: "git not found", and a Missing line that says to leave `GIT_EXECUTABLE` to the machine. On Linux `git` is found. [wrapped.md](../contracts/wrapped.md) says the restricted search on Windows reads no `PATH`; `Git` is on the tool allowlist, but a project's own Find module for it searches restricted.

**Fixed** (branch `tools-on-path`, after this run): on Windows `find_program` searches the folders of Visual Studio's environment, then the user's `PATH`, without those of MSYS2 and Cygwin; libraries and headers are still not searched there ([toolchain.md](../contracts/toolchain.md), "Search restrictions"). End-to-end tests with azerothcore's `FindGit.cmake` and with `fxc`, `rc`, `mt` and `midl` pass on Windows. In sweep run [51048011299](https://github.com/flicksell/mudskipper/actions/runs/51048011299) azerothcore builds on Windows, and mumble finds `fxc` and stops at Qt 5, which the index lacks (as on macOS).

### N10. Programs looked up with `find_package` that are not on the tool allowlist are refused as libraries: 2 projects (2 project-systems)

The tool allowlist ([interception.md](../contracts/interception.md), "Allowlists") has `PkgConfig`, `Git`, `Perl`, `FLEX`, `BISON`, the compiler caches and Python. Dolphin on Windows looks up `PowerShell` with its own `FindPowerShell.cmake`, and webview on macOS `Doxygen` (its documentation is on by default): both are "neither a dependency nor in the index", which no installed program can change. `Gettext` is answered "not found" the same way (Cataclysm on Linux, where the image has no gettext either, so it is counted with the tools).

```cmake
cmake_minimum_required(VERSION 3.20)
project(ownfindprogram C)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(PowerShell REQUIRED)
```

with `cmake/FindPowerShell.cmake` a `find_program` and `find_package_handle_standard_args`. Reproduced on Windows.

**Fixed** (branch `tools-on-path`): every Find module CMake ships that finds programs only (27, read from the modules) is a tool, answered from the machine's programs as a bare `find_program` is, and a project's own Find module that only calls `find_program` is recorded as one; a missing one is ``needs `<program>`, which is not installed`` with what installs it ([interception.md](../contracts/interception.md), "Allowlists"). Sweep after it: in run [51048011299](https://github.com/flicksell/mudskipper/actions/runs/51048011299) Dolphin on Windows finds PowerShell and goes on, through 12 adds, to its bundled `fmt`, whose `fmt::fmt` alias collides with the target of the index's `fmt`. webview on macOS was not run again (GitHub had no macOS runner). A dependency's build gets a documentation or binding tool only when it requires it, and searches the user's `PATH` for no other: 16 index entries built on Windows after it (Library Corpus run [51102052083](https://github.com/flicksell/mudskipper/actions/runs/51102052083): Boost, protobuf, gRPC, OpenCV and 12 others) have the keys, the tools and the lookups not found that they had before, but that Boost.Log now finds the Windows SDK's `mc` and builds its event log support.

### N11. `mud` adds its folder to a `CMAKE_MODULE_PATH` the project set to one folder: 1 project (2 project-systems), fixed

stlink sets `CMAKE_MODULE_PATH` before `project()` and then includes `${CMAKE_MODULE_PATH}/get_version.cmake`; once `mud`'s hook adds its folder the variable is a list.

```cmake
cmake_minimum_required(VERSION 3.20)
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
project(modulepath C)
include(${CMAKE_MODULE_PATH}/version.cmake)
```

Reproduced on Linux and Windows: "include requested file is a directory: .../.mud/build/dev/.mud-hook/modules". Checked: plain CMake goes past it, to its own libusb lookup.

**Fixed** ([interception.md](../contracts/interception.md), "Find modules included by name"): the hook leaves `CMAKE_MODULE_PATH` alone in the project's own configure. Test: `test_a_module_path_set_to_one_folder_stays_that_folder`, fixture `wrapped/stlink-shape`.

### N12. A build that fails after a configure that passed shows no Missing list: 1 project (1 project-system)

thrift's optional `find_package(OpenSSL)` is answered not found, the configure passes, and its TLS sources fail to compile ("openssl/ssl.h: No such file or directory"). `mud` lists what it answered "not found" only when the configure fails, so nothing says `mud add openssl`. (Whether thrift builds without OpenSSL at all was not checked: plain CMake in the bare image stops earlier, at Boost.)

```cmake
cmake_minimum_required(VERSION 3.20)
project(compileafter C)
find_package(ZLIB)
add_executable(a a.c)   # a.c includes zlib.h
```

Reproduced on Linux: the compile error, then `error: building ... failed`, and no Missing line.

**Fixed** (branch `missing-lines`). The build's output is kept as it is shown, and after a failed build `mud` reads the headers and libraries the compiler and the linker could not find (GCC, Clang and MSVC; GNU ld, lld, Apple's ld and LINK), and shows the lookups of the last configure whose package installs one of them (by the table of N7, else by the file's name and folder: `openssl/ssl.h` gives `openssl`) or that looked for one by name, in the order the output names them ([wrapped.md](../contracts/wrapped.md), "Lookups answered not found"). The reproduction with OpenSSL (`find_package(OpenSSL)`, and `a.c` including `openssl/ssl.h`; run on macOS, whose SDK has a `zlib.h`) now ends ``Missing `OpenSSL` (find_package, optional): mud add openssl`` and ``building `compileafter` failed``, help ``mud answered `OpenSSL` "not found": mud add openssl``; a build that fails for another reason shows none.

### N13. FetchContent cannot unpack a NuGet package: 1 project (1 project-system)

webview on Windows declares the WebView2 SDK by its `.nupkg` URL (a zip file), which `mud` cannot unpack ("unsupported archive type"); CMake unpacks it.

```cmake
cmake_minimum_required(VERSION 3.24)
project(nupkg C)
include(FetchContent)
FetchContent_Declare(microsoft_web_webview2 URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.1150.38)
FetchContent_MakeAvailable(microsoft_web_webview2)
```

Reproduced on Linux.

**Fixed** (branch `tools-on-path`): what an archive is is read from its first bytes, never its name, for every archive `mud` unpacks ([store.md](../contracts/store.md)). Sweep after it: in run [51048011299](https://github.com/flicksell/mudskipper/actions/runs/51048011299) webview on Windows unpacks the WebView2 SDK and stops at Doxygen, which the runner does not have.

### Already listed in wrapped-projects.md

- **K4, downloads during configure** (problem 4, "a download without a hash is not let through"): shadPS4 downloads a prebuilt FFmpeg in its configure, with no hash (all three).
- **K5, Ninja only** (problem 5): libgit2's library and its command-line program both write `git2.pdb` (LNK1201, Windows); uvwasi's static and shared libraries both write `uvwasi.lib` (wasm3, Windows).
- **Problem 1** shows under N6 (arrayfire's FFTW is in the index and never named) and in a smaller way in the Missing lines themselves: on Windows `mud` says `mud add ncurses` for Cataclysm, and the add then skips `ncurses` because the index builds it on Linux and macOS only.

### After the fixes of N2, N6, N7 and N12

The four projects were built again with the branch, in sweep run [51053800378](https://github.com/flicksell/mudskipper/actions/runs/51053800378), and arrayfire once more in run [51064395897](https://github.com/flicksell/mudskipper/actions/runs/51064395897) after a mistake the first showed (its probe was still blamed, because the output of a sub-build was read as part of CMake's error). The numbers above are those of the first run and are not changed. None of the four builds yet; what each stops at now, on Linux:

- RPCS3: named `zlib`, `sdl3`, `openal-soft` and `libusb`; then the index's `sdl3` does not configure with the static `libusb` beside it. On Windows (`zlib`, `sdl3`, `portaudio`), its prebuilt FFmpeg, downloaded with no hash (K4).
- arrayfire: named `fftw3` first, on Windows too; then its `FetchContent_Populate` downloads (N8).
- thrift: named `openssl` after the failed build; then `npm`, for its JavaScript library, which the image lacks.
- notcurses: named `ncurses`, then `ffmpeg`, whose recipe needs `nasm`, which the image lacks.

## Against the 75 known projects

| | Linux | macOS | Windows |
|---|---:|---:|---:|
| Known projects ([wrapped-projects.md](wrapped-projects.md), Summary) | 40 / 67 (60%) | 38 / 67 (57%) | 31 / 65 (48%) |
| Held out | 10 / 40 (25%) | 10 / 39 (26%) | 6 / 38 (16%) |
| Known, with no manifest | 28 / 67 (42%) | 26 / 67 (39%) | 22 / 65 (34%) |
| Held out, with no manifest | 4 / 40 (10%) | 7 / 39 (18%) | 3 / 38 (8%) |
| Known, failed on a problem in `mud` | 18 / 67 (27%) | 20 / 67 (30%) | 26 / 65 (40%) |
| Held out, failed on a problem in `mud` | 11 / 40 (28%) | 10 / 39 (26%) | 13 / 38 (34%) |
| Known, failed on a library missing from the index | 5 / 67 (7%) | 6 / 67 (9%) | 3 / 65 (5%) |
| Held out, failed on a library missing from the index | 10 / 40 (25%) | 9 / 39 (23%) | 12 / 38 (32%) |

On projects it was never fitted to, wrapped mode builds about one in four on Linux and macOS and one in six on Windows: less than half the share of the known projects, and with no manifest at all, one in ten on Linux and Windows. The known projects' numbers were mostly measured before their fixes, so the gap is not only the fixing: it is the projects. Problems in `mud` stop about the same share as they did on the known list (a quarter to a third), and they are mostly new ones (13 new against 2 already listed), so the known list's problems did not cover what real projects meet next. What differs is the index: a library missing from it stops a quarter to a third of the held-out projects against under a tenth of the known ones, whose libraries were largely added to the index because of them. These are applications (games, emulators, Qt programs), and they need what the index does not have yet (Qt's modules beyond qtbase, ECM, plutovg, Armadillo) or a tool the machine lacks. Fixing every problem in `mud` above, with nothing else behind them, would bring Linux to about half; the rest is the index.
