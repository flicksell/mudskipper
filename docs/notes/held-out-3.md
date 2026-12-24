# The same question again: 40 more projects nobody had looked at

[held-out-2.md](held-out-2.md) asked whether `mud build` builds what plain CMake builds, on 40 unseen projects: it did, 67 times of 67. Much has changed under it since (the hardening of every build, and `mud add` reaching every kind of lookup, [moving-over.md](moving-over.md)), so this asks again, on 40 others ([held-out-3.toml](../../tests/sweep/held-out-3.toml)). And it asks what was never asked of unseen projects in any number: does `mud add` then really move a library?

The list, the setups and both measures were committed (54100a8) before anything was run. `mud` is `main` at cd70cf7; nothing in `src/` or `registry/` was changed.

## Result

| | Linux | Windows | macOS |
|---|---:|---:|---:|
| Projects with instructions for the system, or none against it | 40 | 36 | 34 |
| Run | 40 | 36 | 8 |
| Plain CMake builds | 31 | 23 | 5 |
| `mud build` builds, with nothing added | 32 | 23 | 5 |
| Both | 31 | 23 | 5 |
| **CMake yes, `mud` no** | **0** | **0** | **0** |
| CMake no, `mud` yes | 1 | 0 | 0 |

**The claim held again**, in all 59 cases, on 35 projects. The one the other way is ozz-animation on Linux: it asks for CMake 3.30, Ubuntu 24.04 has 3.28, and `mud` brings its own.

**`mud add` works when it builds, and does not build one time in three.** 27 trials in 16 projects, on Linux: 18 build, and none of them only looks done. In 14 the project then uses the store's copy, and in 4 there was nothing of the library to link. The other 9 stop. Of those, 4 are a problem in `mud` or its index that nobody had seen (`glew` twice, `sdl2_mixer`, `libusb`), and one names a remedy that is not enough. See "Moving one library over".

**What 0 of 59 can bear.** Six of the 59 built nothing at all, with either: clipp and etl are headers only at their root (Linux and Windows), vexcl builds only its tests, which are off, and PSS on Windows leaves everything out when it finds no ACE. That leaves 53. With no failure in 53, a true failure rate of up to about one in eighteen (5.5%) would still give this result one time in twenty, and the same project on two systems is not two independent cases. macOS says little: 8 of 34 projects had got a runner.

**Is it the same build?** Ninja ran the same number of steps in both for all but seven. In six of those `mud` has one more, and in QGroundControl on Windows nine more (2122 against 2113), some of them its scan for C++ modules. porla on macOS was not compared. A second `mud build` with nothing changed took 2 s at most, but for Librum on Windows (26 s), whose own build script for MuPDF runs every time.

| Run | What |
|---|---|
| [51428759427](https://github.com/flicksell/mudskipper/actions/runs/51428759427) | Linux and Windows, all, each project in a job of its own |
| [51428766510](https://github.com/flicksell/mudskipper/actions/runs/51428766510) | macOS. Cancelled by GitHub after three hours without a runner and started again a day later; 8 projects done when this was written, the others still queued |
| [51453957795](https://github.com/flicksell/mudskipper/actions/runs/51453957795), [51559661465](https://github.com/flicksell/mudskipper/actions/runs/51559661465), [51570722801](https://github.com/flicksell/mudskipper/actions/runs/51570722801) | The corrected setups below, only those jobs |
| [51454011111](https://github.com/flicksell/mudskipper/actions/runs/51454011111), [51559661275](https://github.com/flicksell/mudskipper/actions/runs/51559661275), [51570713912](https://github.com/flicksell/mudskipper/actions/runs/51570713912) | The `mud add` trials; the last also the reproductions ([held-out-check.yml](../../.github/workflows/held-out-check.yml)) |
| [51570718505](https://github.com/flicksell/mudskipper/actions/runs/51570718505) | The two Qt trials, doing what each message says ([held-out-3-adds.toml](../../tests/sweep/held-out-3-adds.toml)) |

No result was run again to change what `mud` did.

## Moving one library over: `mud add`

The rule, in the list before anything ran: every project that `mud build` builds on Linux and for which `mud status` then offers a `mud add`; the first and the last by name of the libraries it offers, each on its own. [moved.py](../../tests/sweep/moved.py) builds, adds, builds again, and reads what is linked from the link lines and the programs, not from what `mud` says.

Of the 32 projects `mud` builds on Linux, 16 have such an offer. Nine take nothing from the machine and were not run. For seven `mud` offers nothing: amrex, fineftp-server, furnace, nemo-speech, odas and sogen take only libraries the index does not have or `mud` has no name for, and cli takes none.

| Project | From the machine | Added | Builds | Links the store's copy | Then from the machine |
|---|---:|---|---|---|---:|
| 86box | 16 | `freetype` | yes | yes | 15 |
| 86box | 16 | `sdl2` | yes | yes | 15 |
| amgcl | 3 | `boost` | yes | yes | 2 |
| amgcl | 3 | `hwloc` | yes | nothing to link: looked up, used only with PaStiX | 2 |
| apkstudio | 1 | `qt` | **no**: names `mud add qtsvg` | - | - |
| datoviz | 3 | `fontconfig` | **no**: needs `gperf` | - | - |
| datoviz | 3 | `zlib` | yes | yes | 2 |
| fluentui | 4 | `qt` | **no**: names `mud add qtdeclarative` | - | - |
| hotspot | 10 | `extra-cmake-modules` | yes | nothing to link: it is CMake files | 9 |
| hotspot | 10 | `zstd` | yes | yes | 9 |
| julius | 3 | `libpng` | yes | yes | 2 |
| julius | 3 | `sdl2_mixer` | **no**: its header is not found | - | - |
| libvncserver | 2 | `glib` | **no**: needs `meson` | - | - |
| libvncserver | 2 | `zlib` | yes | yes | 1 |
| porla | 8 | `boost` | yes | yes | 7 |
| porla | 8 | `zlib` | yes | yes | 7 |
| qgroundcontrol | 23 | `libusb` | **no**: SDL3 wants a shared one | - | - |
| qgroundcontrol | 23 | `zstd` | yes | nothing to link: the program links the zstd in its own tree | 22 |
| simplenes | 1 | `sfml` | **no**: asks for SFML 2, the index has 3 | - | - |
| slop | 5 | `glew` | **no**: "mixed with a copy from elsewhere" | - | - |
| slop | 5 | `glm` | yes | yes, its headers | 4 |
| supertux | 14 | `curl` | yes | yes | 13 |
| supertux | 14 | `zlib` | yes | yes | 13 |
| triton | 3 | `capstone` | yes | yes | 2 |
| vexcl | 4 | `boost` | yes | nothing to link: it builds nothing | 2 |
| widelands | 10 | `glew` | **no**: "mixed with a copy from elsewhere" | - | - |
| widelands | 10 | `zlib` | yes | yes | 9 |

No trial that built linked the machine's copy of what was added, and of three of the four with nothing to link `mud status` said so; the fourth, extra-cmake-modules, has no library.

### New: `mud add glew` never works on Linux

slop and Widelands. The smallest project that uses GLEW stops the same way, with `libopengl-dev` installed and without it (then it names `libGL.so`):

```cmake
cmake_minimum_required(VERSION 3.20)
project(g C)
find_package(GLEW REQUIRED)
add_executable(g main.c)
target_link_libraries(g PRIVATE GLEW::GLEW)
```

```
error: `g` requires `glew`, which was mixed with a copy from elsewhere
  help: the store's copy of glew does not provide glew: GLEW::glew_s uses /usr/lib/x86_64-linux-gnu/libOpenGL.so, which is outside the store
```

The store's GLEW uses the machine's OpenGL, as it must: `mud status` itself lists OpenGL as "the platform" (sogen). The check that looks for a mixture does not make that exception. The message gives nothing to do.

### New: `mud add sdl2_mixer` does not reach a project that finds it with a module of its own

julius. Its `FindSDL2_mixer.cmake` looks for the header with `find_path(... SDL_mixer.h PATH_SUFFIXES include include/SDL2)`. After the add the configure passes, and the compiler does not find the header:

```cmake
# cmake/FindSDL2_mixer.cmake
find_path(SDL2_MIXER_INCLUDE_DIR SDL_mixer.h PATH_SUFFIXES include include/SDL2)
find_library(SDL2_MIXER_LIBRARY NAMES SDL2_mixer)
set(SDL2_MIXER_LIBRARIES ${SDL2_MIXER_LIBRARY})
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(SDL2_mixer REQUIRED_VARS SDL2_MIXER_LIBRARIES)
```

```cmake
cmake_minimum_required(VERSION 3.20)
project(m C)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
find_package(SDL2 REQUIRED)
find_package(SDL2_mixer REQUIRED)
add_executable(m main.c)
target_include_directories(m PRIVATE ${SDL2_INCLUDE_DIRS} ${SDL2_MIXER_INCLUDE_DIR})
target_link_libraries(m PRIVATE ${SDL2_MIXER_LIBRARY} ${SDL2_LIBRARIES})
```

With the machine's copy it builds. With the store's, the compile line has `sdl2_mixer-.../include`, and not the `include/SDL2` in it where the header is: `fatal error: SDL_mixer.h: No such file or directory`, with no word from `mud` that the library just added is the reason. What the module's own variable held was not seen.

### New: the store's static library where a build wants a shared one

QGroundControl brings SDL3 in its build, and SDL3 loads libusb at run time, so its CMake asks for a shared file. After `mud add libusb` it is given `libusb-1.0.a` and stops: `"libusb-1.0.a" is not a .so shared library`. SDL 3.4.0 with `FetchContent` and `mud add libusb` is enough to show it. This may be right to refuse, but `mud` does not name libusb: its help lists liburing, an optional library that has nothing to do with it.

### New: the remedy for `glib` is not enough on Ubuntu 24.04

`mud add glib` (libvncserver) says `glib` needs `meson` and gives `sudo apt install meson`. That installs 1.3.2, and the index's glib 2.90.3 wants 1.4: `ERROR: Meson version is 1.3.2 but project requires >= 1.4.0`. The message should name the version.

### New, small: `mud` counts a project's own library as the machine's

fineftp-server's sample asks for the project's own library with `find_package(fineftp)`, answered by an empty module in its tree. `mud build` ends with "Using 1 package from this machine", and `mud status` says `fineftp  this machine, not isolated`, with no path. Reproduced with a `Findown.cmake` that only sets `own_FOUND`. So fineftp-server's 1 in the table below is 0.

Smaller still: `mud status` says "its headers, the build links no library of it" of a library nothing used at all (hwloc, zstd in QGroundControl, fontconfig in datoviz).

### Known, or as meant

- **Qt is several packages.** `mud add qt` in apkstudio stops after 24 minutes of building and names `mud add qtsvg`; with that it builds. In FluentUI it names `mud add qtdeclarative`, and the sweep's 45 minutes ended while that was building, so whether it is enough is not known. The messages are right; that the missing part is known only after Qt is built is dear. What the program links was not read in these two, which are outside the rule.
- **A version the index does not have**: SimpleNES asks for SFML 2, and the message says that `mud` has one version of each package ([moving-over.md](moving-over.md), "What is left").
- **`fontconfig` needs `gperf`**, known from Sapphire. With it datoviz builds. Nothing links fontconfig there.

### After the fixes

The same 27 trials with the branch `move-over-2`, by the same rule and the same check of what is linked: run 51586125709, and for slop and Widelands run 51599285548: in the first a mistake in the change still refused GLEW. The numbers above stay as they were measured.

| | Before | After |
|---|---:|---:|
| Build | 18 | 21 |
| of those, link the store's copy or use its headers | 14 | 17 |
| of those, nothing to link | 4 | 4 |
| Stop | 9 | 6 |
| of those, name the library as the cause and `mud remove <name>` | 0 | 6 |
| of those, build again after `mud remove <name>` | not tried | 6 |

The nine that stopped:

| Trial | Now | What the user gets |
|---|---|---|
| slop, `glew` | builds, links the store's copy | a build that works |
| widelands, `glew` | builds, links the store's copy | a build that works |
| julius, `sdl2_mixer` | builds, links the store's copy | a build that works |
| libvncserver, `glib` | stops | `` `glib` needs `meson` 1.4.0 or newer, and /usr/bin/meson is 1.3.2 ``, how to get one, and the way back |
| qgroundcontrol, `libusb` | stops | `` `libusb` cannot come from mud, which builds static libraries, while this project needs it as a shared one ``, and the way back. No word of liburing |
| datoviz, `fontconfig` | stops | `sudo apt install gperf`, and the way back |
| simplenes, `sfml` | stops | that the index has another version than the SFML 2 it asks for, and the way back |
| apkstudio, `qt` | stops | `mud add qtsvg`, and the way back |
| fluentui, `qt` | stops | `mud add qtdeclarative`, and the way back |

The causes, and what was changed:

- **GLEW.** An open build did not know what the platform is: the lists of its libraries were dropped, since it refuses nothing the project finds. They now stay for judging what a store library names, which is the judgement the library was installed by. The same stopped any library whose CMake package names a platform library by its path, on macOS too with CMake 4, which leaves `CMAKE_OSX_SYSROOT` empty. All 195 entries for Linux but the 14 largest (Qt, OpenCV, gRPC and others) were then moved into an empty project ([platform_pairs.py](../../tests/sweep/platform_pairs.py), run 51599285548): nine name a library of the platform (abseil, glew, glfw, lcms2, libtiff, nativefiledialog-extended, physfs, portaudio, raylib), and none is refused. 194 build; pybind11 wants Python's development files, as before.
- **SDL2_mixer.** The project's own Find module never ran. SDL2_mixer's config file sets `CMAKE_FIND_PACKAGE_PREFER_CONFIG`, and `mud` loads every dependency in the project before its own CMake starts. What a package loaded so sets of CMake's own variables no longer reaches the project.
- **libusb and liburing.** Every optional lookup that had found nothing was listed under a configure that failed. Now, when a library was moved, only those CMake's error names are.
- **glib.** The least Meson is read from the library's own `meson.build`. Of the index's libraries that Meson builds on Linux only glib asks for more than Ubuntu 24.04 has.
- **The project's own library.** A Find module of the project that looks for nothing found nothing on the machine. Shown by a test with such a module; fineftp-server itself was not run again.

## The projects

The number is how many packages the build took from the machine, by `mud`'s own count at its end; 0 is "nothing from this machine but its platform". "-" is a system the project's instructions rule out, "no runner" a macOS job that had not run when this was written, "neither" a project that plain CMake does not build there, and `mud` neither.

| Project | Version | Linux | Windows | macOS |
|---|---|---|---|---|
| *Command-line tools* | | | | |
| cli | v2.3.0 | both, 0 | both, 0 | no runner |
| clipp | v1.5.0 | both, 0 | both, 0 | no runner |
| evihcra | v0.1.4 | both, 0 | both, 0 | no runner |
| xtd | v0.1.3-beta | neither | neither | neither |
| slop | v7.7 | both, 5 | - | - |
| *Games* | | | | |
| julius | v1.8.0 | both, 3 | both, 0 | no runner |
| ozz-animation | 0.17.0 | `mud` only | both, 0 | no runner |
| supertux | v0.7.0.1 | both, 14 | both, 13 | no runner |
| widelands | v1.3.1 | both, 10 | neither | neither |
| fallout1-ce | v1.1.0 | neither | both, 0 | no runner |
| *Emulators* | | | | |
| simplenes | v2 | both, 1 | both, 1 | both, 1 |
| 86box | v6.0 | both, 16 | neither | no runner |
| triton | c1e57f0 | both, 3 | neither | no runner |
| furnace | v0.6.8.3 | both, 13 | both, 0 | no runner |
| sogen | 24f4b40 | both, 10 | neither | no runner |
| *GUI applications* | | | | |
| librum | v.0.12.2 | neither | both, 1 | - |
| hotspot | v1.6.0 | both, 10 | - | - |
| qgroundcontrol | v5.1.5 | both, 23 | both, 2 | both, 9 |
| apkstudio | v7.0.1 | both, 1 | both, 1 | no runner |
| fluentui | 1.7.7 | both, 4 | both, 1 | no runner |
| *Servers* | | | | |
| fineftp-server | v1.6.0 | both, 1 | both, 1 | no runner |
| nemo-speech | v0.3.1 | both, 1 | both, 3 | no runner |
| porla | v0.55.2 | both, 8 | neither | both, 11 (by its log) |
| lru-cache | 13f30ad | neither | neither | no runner |
| pss | cb6dac5 | neither | both, 0 | - |
| *Scientific* | | | | |
| amgcl | 1.5.1 | both, 3 | both, 1 | both, 1 |
| amrex | 26.12 | both, 1 | both, 1 | no runner |
| datoviz | v0.4.0rc3 | both, 3 | both, 7 | no runner |
| avogadrolibs | 2.1.0 | neither | neither | no runner |
| vexcl | db0bc97 | both, 4 | neither | no runner |
| *Libraries* | | | | |
| bdwgc | v8.2.12 | both, 0 | both, 0 | no runner |
| rttr | 7edbd58 | neither | neither | neither |
| indicators | 3872f37 | both, 0 | neither | both, 0 |
| etl | 20.49.0 | both, 0 | both, 0 | no runner |
| contour | v0.8.0.9335 | neither | neither | no runner |
| *Embedded-style C* | | | | |
| libvncserver | LibVNCServer-0.9.15 | both, 2 | both, 1 | no runner |
| cmsis-dsp | v1.18.0 | both, 0 | both, 0 | no runner |
| odas | 004cb82 | both, 4 | - | - |
| berry | 9f6fbc9 | both, 0 | neither | no runner |
| nanomodbus | v1.24.1 | both, 0 | - | - |

porla on macOS built with both, and again with nothing to do; the sweep's own script then failed on a file it may not delete, so its result says "runner" and the row is from the log.

macOS was not waited for, and no setup was corrected there.

## Where plain CMake does not build

Nothing is measured there. `mud build` builds none of them either.

| Project | System | Why |
|---|---|---|
| 86Box | Windows | Its instructions are for MSYS2's GCC: no setup written |
| avogadrolibs | Linux, Windows | Linux: JKQTPlotter, which its page does not name. Windows: Eigen, for which the page gives no way to install it |
| berry | Windows | Arrays of a length that is not constant, which MSVC does not have |
| contour | Linux, Windows | Linux: its own dependency script leaves out Qt's private headers. Windows: the Qt 6.5 its page uses is older than the code |
| fallout1-ce | Linux | SDL2's headers; its README names only the library to run it |
| indicators | Windows | Does not compile with this MSVC |
| librum | Linux | libjpeg's headers, which its list does not name |
| lru-cache | Linux, Windows | Linux: does not compile with GCC 13. Windows: tests MSVC for GCC's `-std=` and gives up |
| porla | Windows | `pkg-config`; its page says nothing of Windows |
| PSS | Linux | Its CMake file looks for ACE in `/root/Tools/ACE_wrappers`, which its page does not say |
| rttr | Linux, Windows, macOS | Linux: its old Catch does not compile with today's glibc. Windows: a warning taken as an error. macOS: refused by CMake 4 |
| sogen | Windows | An object file too large without `/bigobj` |
| Triton | Windows | A Debug build wants a Debug Python |
| vexcl | Windows | OpenCL, which its page does not say how to install |
| Widelands | Windows, macOS | Windows: a missing `<chrono>` in its code. macOS: Homebrew's ICU, which is not on CMake's path |
| xtd | Linux, Windows, macOS | wxWidgets, which only its own install script builds |

## Setups corrected

By the rule of the second run: where plain CMake stopped on something the project's page names and my setup got wrong or left out, the setup was corrected and that job alone was run again. No other result was run again.

| Project | System | What was wrong |
|---|---|---|
| hotspot | Linux | KDDockWidgets, which its page says to build from source, went by that library's own default into a folder CMake does not search. Now into `/usr/local` |
| 86Box | Linux | Its page builds with Qt 6 and lists Qt 6's packages; v6.0 asks for Qt 5 unless told `USE_QT6=ON` |
| PSS | Linux | ACE was built, as its page says, and its `make install` failed. Without the install step PSS does not find ACE either: its CMake file names a folder its page does not. Left there |
| AMReX | Windows | The two MPI packages I named are not on Chocolatey. MPI now comes from Microsoft's installers |
| datoviz | Windows | vcpkg, which its page names, was left out, and CMake found another Python than the one with the packages its page names |
| NeMo-Speech.cpp | Windows | SentencePiece, which its page names, was left out; then corrected a second time, as CMake took the release library for a Debug build |
| bdwgc | Windows | libatomic_ops, which its page says to clone where the compiler has no atomic intrinsics, was left out |
| SimpleNES | Windows | Its page asks for SFML 2; vcpkg now gives SFML 3. Now the 2.6.2 it links to, from SFML's releases on GitHub: its own site did not answer the runner |
| Widelands | Windows | Its page asks for GLEW or glbinding and uses GLEW unless told; its own vcpkg list has only glbinding |

Not corrected, because the page does not say it: a list that lacks a package (librum, contour and avogadrolibs on Linux, fallout1-ce), or no way to install one on Windows (avogadrolibs, porla, vexcl).

## The draw

The same eight searches, on 2026-12-23, down the same order (stars), past every project taken or left out in the first two runs; the reasons given there still hold. The rules are those of [held-out-projects.md](held-out-projects.md), rule 4 read as in the second run. No project was left out by rule 5. No candidate was tried first. Versions by the same rule: the newest release, or the head of the default branch where that is more than three years old or there is none (Triton, sogen, lru-cache, PSS, vexcl, rttr, indicators, odas, berry).

Left out, in the order met, without those the first two runs name:

| Kind | In the lists or the index | No `CMakeLists.txt` at the root | Rule 4 |
|---|---|---|---|
| `cli` | CLIUtils/CLI11, tukaani-project/xz, Exiv2/exiv2 | tenox7/ttyplot, emersion/slurp, OleksandrChekhovskyi/hax, zpl-c/zpl, mempodippy/vlany, eafer/rdrview, ecubus/EcuBus-Pro | |
| `game` | | tomlooman/EpicSurvivalGame | |
| `emulator` | mgba-emu/mgba | xemu-project/xemu | imxieyi/Kernarium (iOS only) |
| `qt` | | pbek/QOwnNotes | |
| `server` | | HerikLyma/CPPWebFramework, matrix-construct/construct, namjaejeon/ksmbd, kashimAstro/SimpleNetwork, jwcpp/jwEngine, CZ-NIC/knot, hongliuliao/ehttp, liu-jianhao/chatRoom, 0xdead4ead/BeastHttp | |
| `scientific-computing` | | | |
| `library` | p-ranav/argparse | unikraft/unikraft, fragglet/c-algorithms | |
| `embedded`, C | raysan5/raylib | Softmotions/ejdb, ImpulseAdventure/GUIslice, rauc/rauc, rusefi/rusefi, majianjia/nnom, theEmbeddedGeorge/theEmbeddedNewTestament.github.io, korginc/logue-sdk, feaser/openblt | QuantumLeaps/qpc (for microcontrollers; its README names no build for a computer), GhostESP-Revival/GhostESP (ESP32 firmware) |

**Setups** are from each project's README or the page it names. Where a page did not settle a version, I chose: KDDockWidgets 2.1.0 (hotspot), ACE 8.0.2 (PSS), capstone 5.0.6 (Triton; Ubuntu's is older than the 5.0 it asks for), Qt 6.5.3 (FluentUI), SDL2 2.32.8 and SDL2_mixer 2.8.1 (julius on Windows). avogadrolibs is a part of a larger build, which its page prefers; it was built alone, which the page allows. 86Box's list names libsdl3-dev, which Ubuntu 24.04 does not have. 86Box (MSYS2's GCC only) and porla have no setup for Windows.

## Against the earlier runs

| `mud build` against plain CMake, of the projects run | Linux | Windows | macOS |
|---|---:|---:|---:|
| First run, nothing installed, `mud` hiding the machine: `mud` builds | 10 / 40 | 6 / 38 | 10 / 39 |
| First run: stopped by a problem in `mud` | 11 | 13 | 10 |
| Second run: plain CMake, `mud` | 27, 27 of 40 | 21, 21 of 31 | 19, 19 of 27 |
| This run: plain CMake, `mud` | 31, 32 of 40 | 23, 23 of 36 | 5, 5 of 8 |
| CMake yes, `mud` no, second and this run | 0, 0 | 0, 0 | 0, 0 |

| `mud add`, on Linux | Trials | Build | Of those, only looked done |
|---|---:|---:|---:|
| Second run (unseen) | 6 | 6, one after installing a tool | 1 |
| [moving-over.md](moving-over.md) (a development set) | 18 | 14 (78%) | 0 |
| This run (unseen) | 27 | 18 (67%) | 0 |

**What can be concluded**

- If plain CMake builds an open-source project on Ubuntu 24.04 or with Visual Studio 2022, `mud build` very likely builds it too: 126 of 126 in the two samples, macOS included. Nine of those had nothing to compile (six here, and CGAL on three systems before). The hardening since the second run cost nothing that this can see.
- An add that builds has moved the library, or there was nothing to link. The silent failure of the second run did not come back in 18.
- `mud add` on a new project stops about one time in three. With 27 trials the true rate is anywhere from about 17% to 54%. Problems of `mud` and its index are about half of that, and each showed itself in a very small project.

**What cannot**

- **That no project fails.** A rate of a few in a hundred would not show in samples of this size. Both samples are of well-known projects at one version, built once, in Debug, on fresh machines.
- **macOS**, where 8 of 34 projects ran.
- **`mud add` on Windows and macOS**: moved.py reads only Linux programs.
- **Moving a whole project over.** Each trial moved one library, the first or the last by name, so `zlib` comes up often and the middle of the alphabet not at all.
- **That the programs work.** Only libvncserver's tests were run (they pass on Linux and Windows); the others were built.
