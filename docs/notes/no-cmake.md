# How far a project gets without writing CMake, 2026-12-31

`mud` has two kinds of project. One keeps its own CMake files, and `mud` builds it and takes over its libraries one at a time: that is a permanent feature, and nothing here argues against it. The other has a `mud.toml`, and a `build.cmake` for what `mud.toml` has no key for. The aim for the second kind is that people need no CMake, or a `build.cmake` in extreme cases. This note measures how far that is: what sixty real projects ask of their CMake, how much of it `mud.toml` can say, how much needs `build.cmake`, and what cannot be done.

`mud` is `main` at 2e7baeec, the index at 107ae26d.

## Result

Could the project be a pure `mud.toml` project today, building and running its tests on the desktop systems it supports, with its default options?

| | Small (20) | Medium (20) | Large or unusual (20) | All (60) |
|---|---:|---:|---:|---:|
| **Yes, with `mud.toml` alone** | 5 | 0 | 0 | **5** |
| **Yes, with a `build.cmake`** of 2 to about 110 lines | 14 | 12 | 5 | **31** |
| **No** | 1 | 8 | 15 | **24** |

- **Most real projects cannot do without CMake today.** One in twelve can. Half need a `build.cmake`, mostly for the same few things.
- **What stands in the way, largest first:** something said for one system only (sources, definitions, system libraries: 27 of the 31 with a `build.cmake`), compiler flags (20), include folders of one program and files taken out of a pattern (17), tests with arguments, a folder or a script (16), a header or source filled in with the version (15), and resource, Objective-C and assembly files (13).
- **The 24 that cannot:** 4 wait only for libraries taken from the machine, which is being added. The other 20 would have a `build.cmake` of more than about 150 lines, or are something `mud.toml` is not for: they are better served as CMake projects that `mud` builds.
- **With the first eight steps of ["What to build next"](#what-to-build-next)**, 20 of the 60 need `mud.toml` alone, and most of the others a `build.cmake` for one thing: checks of the platform, generated code, or flags of one file.
- **Nobody can ship from a pure project.** 55 of the 60 have install rules, and `mud` has no command for that. The table above does not count it; counted, the first row is 0.

How sure the numbers are: 19 of the 20 small projects were ported, all but timg, and 18 of them build. In the medium and large sets four were ported (ccache, uncrustify, JoltPhysics without its GPU backends and the CPU part of llama.cpp); the other verdicts and line counts come from reading the CMake files against what the ports needed, and are estimates.

**Ported, and run on GitHub's machines** ([53016528419](https://github.com/flicksell/mudskipper/actions/runs/53016528419), [53021739036](https://github.com/flicksell/mudskipper/actions/runs/53021739036)), each beside a build with its own CMake files:

- The six of ["Six projects ported"](#six-projects-ported) build on Linux and Windows and pass every test that passes with their own CMake.
- Of the 17 other small ones, 16 build on Linux. The seven that have tests to run pass them; ctre's only have to compile. SimpleNES does not link: SFML 2, built static from its own repository, does not say that it needs X11. A few lines of `build.cmake` should do, not tried.
- On Windows 11 of the 13 tried build. fineftp-server fails one of its 40 tests with both builds. SimpleNES stops because SFML 2 does not accept the index's OpenAL. spdlog stops at a fault in `mud`: Catch2 cannot be stored in a release build (``cannot write ...\share/pkgconfig\catch2-with-main.pc: access is denied``). Not tried there: btop, slop and Craft, which are not for Visual C++, and wasm3, where the script that ran the builds failed.

## The sixty

Twenty small ones have one to five targets of their own; twenty medium ones are applications; twenty are large or unusual. 16 are in no other list of this repository (md4c, tinyrenderer, lz4, yaml-cpp, cJSON, spdlog, FTXUI, ctre, raylib-game-template, chocolate-doom, WickedEngine, obs-studio, krita, Hyprland, OpenBLAS, colmap). Only the CMake files were read, at the commits of 2026-12-31, without those of vendored libraries, by a script with one expression for each feature. The hits that could mean something else were then read and corrected by hand; the small projects' files were read whole, and of the others the parts that decide a verdict. So a count can be off by one or two.

"Lines" is the size of the `build.cmake` without comments and empty lines. **Bold**: ported, with the real number. Others: estimated.

| Small | | Lines | What the `build.cmake` holds |
|---|---|---:|---|
| zopfli, md4c, lz4, spdlog, tabulate | alone | **0** | |
| FTXUI | yes | **9** | Fuzzers and benchmarks that lie among the sources, flags for Windows |
| cmark | yes | **17** | A version header, an export header, a debug definition, four tests in Python |
| ninja | yes | **38** | Sources by system, a script embedded in the program, a check for `ppoll`, MSVC flags, a manifest |
| btop | yes | **15** | Sources by system, two frameworks, the commit in a header |
| slop | yes | **3** | X11 and OpenGL |
| Craft | yes | **5** | OpenGL, `ws2_32` |
| SimpleNES | yes | 8 | A file beside the program, system libraries. The port does not link yet, see above |
| tinyrenderer | yes | **4** | OpenMP |
| wasm3 | yes | **8** | A flag for MSVC, the stack size on Windows, `m` |
| yaml-cpp | yes | **2** | Include folders of the test, another C++ standard for it |
| cJSON | yes | **6** | The folder the tests start in, their include folders, not linking the whole library |
| fineftp-server | yes | **15** | Sources by system, `ws2_32`, a version header, an export header |
| raylib-game-template | yes | **2** | The resources beside the program |
| ctre | yes | **9** | Tests that only have to compile |
| timg | no | | poppler, librsvg and GraphicsMagick from the machine. Then about 35 |

| Medium | | Lines | Mainly |
|---|---|---:|---|
| ccache | yes | **51** | `config.h` with 40 checks, sources by system, the version from git, 52 tests in shell |
| uncrustify | yes | **60** | `config.h`, five files written by Python scripts, 14 tests in Python |
| stlink | yes | 30 | Version header, checks, definitions of single files. Without its GTK program |
| cppcheck | yes | 40 | Data beside the program, a resource file, tests with arguments |
| endless-sky | yes | 40 | Resource file, a program without a console, frameworks, tests that run the game |
| julius | yes | 45 | `version.c` from a template, icon and bundle, resource file |
| supertux | yes | 60 | `config.h`, version from git, precompiled header, icon |
| wabt | yes | 60 | `config.h`, sources written by a CMake script, a second library, a shared one |
| flameshot | yes | 70 | Qt's code generators, translations, bundle |
| chocolate-doom | yes | 70 | Five games with the same function names, so five libraries; resource files |
| libgit2 | yes | 90 | About 40 checks, sources by system, the test list written by Python |
| OpenRCT2 | yes | 110 | Graphics packed by its own program, Objective-C++, flags of single files |
| xournalpp | no | | GTK, poppler and gtksourceview from the machine. Then about 100 |
| keepassxc | no | | Botan, PC/SC and QRencode from the machine. Then about 120 |
| fastfetch | no | | Over 20 optional libraries of the machine, and over 300 lines |
| transmission | no | | GTK from the machine; a Mac application with its own interface files |
| mosquitto, neovim, mgba, doxygen | no | | Size: a dozen plugins; Lua run to write C files; five front ends and three consoles; twenty scanners and parsers |

| Large or unusual | | Lines | Mainly |
|---|---|---:|---|
| JoltPhysics | yes | **22** | Instruction sets, precompiled header, flags. Without its GPU backends |
| llama.cpp | yes | **81** | Sources and flags by processor, version headers, tests with a model file. The CPU part only |
| DirectXTex | yes | 45 | Shaders compiled to headers, resource files |
| lvgl | yes | 50 | Assembly, flags of single files, test programs written by a Ruby script |
| WickedEngine | yes | 100 | Copied folders and DLLs, precompiled headers, two versions of Dear ImGui |
| Hyprland | no | | Its `hypr*` libraries, libinput and others from the machine. Then about 70 |
| colmap | no | | Ceres, METIS and CUDA from the machine, then over 150 |
| ogre, dolphin, ppsspp, obs-studio, krita, qgroundcontrol, mumble, opencv, dealii, gromacs, OpenBLAS, pico-sdk, bitcoin | no | | See "Better as a CMake project" |

### Better as a CMake project

For these the answer is the first kind of project, not a missing key:

- **CMake is what they give their users.** A user of `pico-sdk` writes `pico_add_extra_outputs()`, one of `deal.II` `deal_ii_setup_target()`; Krita's and OBS's plugins are built with the functions of their CMake files.
- **A library that others take with `find_package`, `FetchContent` or `add_subdirectory`** loses those users with its `CMakeLists.txt`: opencv, ogre, OpenBLAS, and just as much libgit2, lvgl, JoltPhysics, spdlog, yaml-cpp and cJSON, which could be pure projects as far as building goes. 27 of the 60 export a CMake package. Until a `mud` library can be used from plain CMake, a public library should keep its CMake files.
- **Another program drives CMake:** Gradle for Android and Xcode for iOS, in ppsspp, dolphin, qgroundcontrol, krita, and the phone versions of supertux, OpenRCT2 and julius.
- **The build is a program of its own:** OpenBLAS compiles each file many times under other names for each processor; gromacs, opencv and llama.cpp's GPU backends choose code by accelerator; mumble makes about forty plugins from a loop; bitcoin has about fifteen libraries with an order that matters.

Such a project loses nothing by staying: it gets pinned libraries, isolation and one command in stages 1 and 2 ([adopting.md](../adopting.md)).

## What projects ask, and what `mud` does with it

**A**: a key or a convention in `mud.toml` covers it. **B**: `build.cmake` covers it, in that many lines. **C**: not possible in a pure project; the failure is [below](#not-possible-today). Each was tried on a project of a few files unless it says otherwise. "Documented" says whether the user documents show it.

| Feature | Of 60 | Small, medium, large | | How, and is it documented |
|---|---:|---|---|---|
| Options of the project | 58 | 18, 20, 20 | B | 1 line each in `build.cmake` and a value in `[cmake] options`; documented. Not from the command line (C). The sixty have 1314 options |
| Sources by list, by pattern | 57, 46 | 17/9, 20/18, 20/19 | A | `sources`, or the folders. No exclusions in a pattern; 26 projects take files out of one |
| Include folders | 57 | 17, 20, 20 | A | Public ones, and `src/`. Another private one (41 projects): B, 1 line each |
| Definitions | 57 | 17, 20, 20 | A | `[build] defines`, `[lib] defines`. For one program, one profile or one system (49 projects): B, 1 to 3 lines |
| Warning flags | 55 | 15, 20, 20 | A | Three levels. Single flags: B, 3 lines |
| Install rules | 55 | 17, 19, 19 | C | `install()` in `build.cmake` works, but only CMake can run it |
| Libraries found on the machine | 55 | 15, 20, 20 | A | From the index. One it lacks, from its source, with a recipe. From the machine: C, being added |
| Other compiler flags | 48 | 10, 18, 20 | B | 2 lines, or none: `[cmake] options = { CMAKE_CXX_FLAGS = "-fno-rtti" }` works, not documented |
| Linker flags | 48 | 8, 20, 20 | B | 1 line; documented for sanitizers |
| A system library or framework | 46 | 13, 17, 16 | B | 1 to 3 lines; documented for macOS |
| Tests | 45 | 9, 18, 18 | A | One program each. With arguments, another folder or a script (35 projects): B, 1 to 3 lines each, not documented |
| An option that switches a library on or off | 45 | 11, 18, 16 | C | A dependency is always there |
| Settings for debug or release | 44 | 9, 15, 20 | A | Two profiles. Others, such as `RelWithDebInfo`: C |
| Shared library | 44 | 13, 13, 18 | A | `type = "shared"`. `SOVERSION` (24 projects) and an export header (32 for symbols): B, 1 and 3 lines, not documented |
| More than one program | 43 | 5, 19, 19 | A | |
| Custom targets | 42 | 8, 16, 18 | C | They can be written, but `mud` cannot run one |
| Sources of one system only | 41 | 5, 20, 16 | B | 2 to 8 lines; not documented |
| Checks for a header, function or flag | 36 | 4, 16, 16 | B | As many lines as before |
| Generated header with version or settings | 33 | 4, 15, 14 | B | 2 lines; documented |
| More than one library | 32 | 4, 12, 16 | A | As one library, or as workspace members with a folder each. Two from one folder: B, 5 lines |
| Flags of one file | 32 | 2, 12, 18 | B | 1 line |
| Resource file or manifest (Windows) | 32 | 2, 17, 13 | B | 3 lines; not documented |
| Sanitizers | 31 | 5, 14, 12 | B | 6 lines; documented |
| Libraries in the project's own tree | 30 | 3, 13, 14 | A | `path = "third_party/x"` |
| Link-time optimisation | 29 | 3, 11, 15 | A | `[cmake] options = { CMAKE_INTERPROCEDURAL_OPTIMIZATION = true }`, in both profiles; not documented. Release only: B, 1 line |
| Version from git | 29 | 2, 15, 12 | B | 2 lines. After a commit without an edit it is the old one, as in plain CMake |
| Fetched libraries | 28 | 6, 9, 13 | A | `git` or `url` |
| A library for one system only | 28 | 2, 13, 13 | C | Built and linked everywhere, unless the index says otherwise |
| Generated sources | 28 | 2, 10, 16 | B | 5 to 8 lines each kind; documented |
| CMake package for others | 27 | 11, 3, 13 | C | An `install(EXPORT)` writes the folder of the source on this machine into the package |
| Documentation | 28 | 5, 15, 8 | C | As custom targets |
| Installer or archive | 26 | 5, 13, 8 | C | `include(CPack)` works, but only CPack can run it |
| Coverage | 26 | 2, 12, 12 | B | As sanitizers |
| Signing, and copying in the libraries of a program | 25 | 0, 11, 14 | C | Belongs to installing |
| Oldest macOS | 24 | 0, 11, 13 | A | Documented |
| Files beside the program | 24 | 3, 9, 12 | B | 2 lines; not documented. An edited file is copied again only when the program is linked again |
| Run paths | 24 | 3, 8, 13 | B | 1 line |
| `.pc` file | 23 | 8, 4, 11 | B | 2 lines and a template |
| Mac application bundle | 21 | 0, 10, 11 | B | 1 line builds it; `mud run` then fails (C) |
| Windows program without a console | 21 | 0, 11, 10 | B | 1 line; not documented |
| Phones, consoles, the web | 22 | 3, 9, 10 | A | A program for the web or for Android's shell, with `toolchain`. A phone application: C |
| Clang-Tidy, formatting | 19 | 5, 10, 4 | C | As custom targets |
| Flags for a processor | 18 | 1, 2, 15 | B | 3 to 10 lines |
| Qt | 16 | 0, 6, 10 | B | 3 to 5 lines, not documented; tried with Qt 6.12 from the index on Linux: `AUTOMOC`, `AUTOUIC` and `AUTORCC` on the program, its headers and `.qrc` in `target_sources`. The program linked, and stopped at the start because the static Qt has no `offscreen` plugin unless asked: no window was seen. With the three on every target and the `.ui` file listed: `ninja: error: multiple rules generate src/ui_form.h` |
| Objective-C | 16 | 0, 5, 11 | B | 2 lines; documented |
| Precompiled header | 14 | 1, 3, 10 | B | 1 line; not documented |
| Translations | 14 | 0, 8, 6 | B | 5 lines |
| Protobuf, flex and bison, Wayland's scanner | 13 | 0, 4, 9 | B | 1 to 7 lines; documented for Protobuf |
| Plugins loaded at run time | 11 | 0, 3, 8 | B | 2 lines each |
| Files embedded in the program | 11 | 2, 4, 5 | B | 5 lines each kind |
| CMake presets | 11 | 0, 3, 8 | C | |
| Tests found in the test program | 10 | 3, 4, 3 | B | 2 lines. The program is then run once more as a whole |
| Assembly | 8 | 0, 2, 6 | B | 2 lines |
| A module for Python or Java | 7 | 0, 1, 6 | B | Not tried |
| Unity build | 5 | 0, 0, 5 | A | `[cmake] options = { CMAKE_UNITY_BUILD = true }`; not documented |
| Shaders | 5 | 0, 0, 5 | B | 8 lines; documented |
| CUDA, HIP, SYCL | 4 | 0, 0, 4 | B | Not tried: no such compiler on the machines used |
| C++20 modules | 4 | 3, 0, 1 | B | 2 lines, with GCC 14 on Linux and Visual Studio 2022; not documented. A `.cppm` file in `src/` is passed over without a word |
| Fortran | 3 | 0, 0, 3 | B | 2 lines, tried on Linux; not documented |

16 projects have a toolchain file of their own, which `[cmake] toolchain` takes (A).

The lines for the ones marked B that no document shows, for a program `tool` and the library `app`:

```cmake
# Sources of one system: out on the others although src/ holds them
if(NOT WIN32)
  set_source_files_properties("${MUD_PROJECT_DIR}/src/pipe_win32.cpp" PROPERTIES HEADER_FILE_ONLY ON)
endif()

# System libraries and packages of the platform
find_package(OpenGL REQUIRED)
target_link_libraries(app PUBLIC OpenGL::GL $<$<BOOL:${WIN32}>:ws2_32>)

# A test with arguments, and one that is a script
add_test(NAME falcon COMMAND test_tokenizer "${MUD_PROJECT_DIR}/models/falcon.gguf" WORKING_DIRECTORY "${MUD_PROJECT_DIR}/tests")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME spec COMMAND Python3::Interpreter "${MUD_PROJECT_DIR}/test/spec.py" --program "$<TARGET_FILE:bin_tool>")

# Resource file, manifest, no console
if(WIN32)
  target_sources(bin_tool PRIVATE "${MUD_PROJECT_DIR}/res/tool.rc" "${MUD_PROJECT_DIR}/res/tool.manifest")
  set_target_properties(bin_tool PROPERTIES WIN32_EXECUTABLE ON)
endif()

# Checks and a configured header
include(CheckSymbolExists)
check_symbol_exists(poll poll.h HAVE_POLL)
configure_file("${MUD_PROJECT_DIR}/src/config.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen/config.h")
target_include_directories(app PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/gen")

# The commit
execute_process(COMMAND git describe --tags --always --dirty WORKING_DIRECTORY "${MUD_PROJECT_DIR}"
  OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE)
target_compile_definitions(bin_tool PRIVATE COMMIT="${commit}")

# Precompiled header; flags of one file; link-time optimisation in release builds; names of the shared library
target_precompile_headers(app PRIVATE "${MUD_PROJECT_DIR}/src/pch.h")
set_source_files_properties("${MUD_PROJECT_DIR}/src/crc32_sse42.cpp" PROPERTIES COMPILE_OPTIONS -msse4.2 SKIP_PRECOMPILE_HEADERS ON)
set_target_properties(${MUD_TARGETS} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
set_target_properties(app PROPERTIES SOVERSION 1 VERSION 1.2.3)

# Files beside the program; a plugin
add_custom_command(TARGET bin_tool POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_directory
  "${MUD_PROJECT_DIR}/assets" "$<TARGET_FILE_DIR:bin_tool>/assets")
add_library(gif MODULE "${MUD_PROJECT_DIR}/plugins/gif.cpp")
target_link_libraries(gif PRIVATE app)
```

### Not possible today

| What | What happens |
|---|---|
| A library from the machine | ``error: mud.toml:5: `cmake.from-machine` needs `cmake.root` ``. The lookup's own error suggests exactly that line: ``add it with: mud add zlib, or leave it to this machine with `from-machine = ["ZLIB"]` under [cmake]`` |
| A library for one system, or behind an option | ``error: mud.toml:8: unknown key `systems` in [dependencies.zlib]``. `[dependencies]` is read before CMake runs, so `build.cmake` is too late |
| Install, or make an archive | No such command. `cmake --install .mud/build/release --prefix out` does it with the CMake in `mud`'s own folder |
| A CMake package that works elsewhere | The exported file holds `INTERFACE_INCLUDE_DIRECTORIES "/home/me/a/include"`, and links `fmt::fmt` without a `find_dependency`. The first can be put right in `build.cmake`, the second by hand |
| Run a target of the user's own (documents, formatting) | No such command. `cmake --build .mud/build/dev --target docs` does it |
| Run a program in a bundle, or with a name `mud.toml` does not take (`SimpleNES`) | `error: cannot run /home/me/a/.mud/build/dev/bin/a: No such file or directory` |
| Set an option for one build | ``error: `-D` cannot be used with `mud build` `` |
| `RelWithDebInfo` | ``error: mud.toml:5: `cmake.options.CMAKE_BUILD_TYPE` is reserved by mud and cannot be set`` |
| Two members with sources in one folder | ``error: a/mud.toml:5: `lib.sources` must stay inside the project: `../src/*.c` `` |
| A `tests/` folder whose files are not programs | Each is linked and fails. `test = []` is ``error: mud.toml:1: `test` must be an array of tables, found an empty array`` |

## Six projects ported

Two small, two medium and two large ones, at fixed commits. For each, one job built the project with its own CMake files and Ninja, ran its tests, removed every `CMakeLists.txt`, put a `mud.toml` and a `build.cmake` in, ran `mud test --release`, and compared what the two builds compile. Linux is Ubuntu 24.04, Windows is Server 2022 with Visual Studio 2022, the Mac has an Intel processor and macOS 15.

| | CMake before | `mud.toml` | `build.cmake` | CMake kept | Tests, Linux: CMake / `mud` | Windows: CMake / `mud` | Build, Linux: CMake / `mud` |
|---|---:|---:|---:|---:|---|---|---|
| cmark | 297 | 15 | 17 | 0 | 5 of 5 / 5 of 5 | 5 of 5 / 5 of 5 | 2 s / 2 s |
| ninja | 263 | 39 | 38 | 0 | 1 of 1 / 1 of 1 | 1 of 1 / 1 of 1 | 36 s / 43 s |
| uncrustify | 1048 | 10 | 60 | 74 | 14 of 14 / 14 of 14 | 14 of 14 / 14 of 14 | 25 s / 27 s |
| ccache | 1428 | 34 | 51 | 95 | 24 of 53 / the same 24 | unit tests 1 of 1 / 1 of 1 | 77 s / 101 s, with its libraries |
| JoltPhysics | 2302 | 34 | 22 | 0 | 1 of 1 / 1 of 1 | 1 of 1 / 1 of 1 | 145 s / 104 s |
| llama.cpp, CPU part | about 3000 of 7857 | 278 | 81 | 0 | 60 of 62 / 61 of 62 | 60 of 62 / 61 of 62 | 369 s / 489 s |

- **ccache**: 21 of its suites skip themselves on that machine (they need Clang, CUDA and others) and 8 fail, with both builds alike.
- **llama.cpp**: with the server off, its own CMake cannot compile two of the 62 tests. The port leaves those two out and has two others that only macOS can run, one of them registered as a test and switched off. `mud` took longer because the project compiles 275 files in a unity build and the port one by one; `CMAKE_UNITY_BUILD` was not tried.
- **The Mac with an Intel processor**: one job got a machine in time, with an early state of two ports. JoltPhysics did not link there, with its own CMake files or with the port, because `CoreFoundation` is not linked when its Metal backend is off; the port needs that one line. llama.cpp was not yet right in that run. The other four were built and passed their tests on a Mac with Apple silicon (cmark, ninja), or were built there but not all of their tests run (uncrustify: 2 of the 3 tried pass, the third in a debug build does not; llama.cpp: built, tests not run; ccache: compiled in part). So the Mac is not proven.

"CMake before" are the lines of the project's own CMake files without comments and empty lines, those of install rules, packages and options that nobody used here among them. The libraries come from the index: googletest for ninja; blake3, fmt, tl-expected, xxHash, zstd and doctest for ccache, which has copies of three of them and downloads the others.

What was left out: the install rules and packages of all six; ninja's `re2c`, whose output is in its repository; JoltPhysics's GPU backends, samples and viewer; of llama.cpp everything but the CPU backend, the tools and the tests: no server (and so not the two tests that need it), no web page, no CUDA, Metal, Vulkan or the twelve other backends. A port of all of llama.cpp was given up before it was begun: its backends are CMake projects of their own, one with a code generator built for the host. OpenRCT2 and wabt were looked at and not ported, for time.

### Where they had to work around `mud`

| | Where | What |
|---|---|---|
| 1 | ninja, ccache, llama.cpp, fineftp-server, btop | Sources of one system or processor. A pattern takes them all; the others are marked `HEADER_FILE_ONLY` again in `build.cmake`, one by one |
| 2 | ninja | `src/` is on every include path. `#include <getopt.h>` found `src/getopt.h`: `error: conflicting types for 'getopt'`. The include folders of every target are emptied in `build.cmake` |
| 3 | cJSON | The library is linked whole into every test. The tests include `cJSON.c`, so each symbol was there twice. `LINK_LIBRARIES` is set again |
| 4 | cJSON, yaml-cpp, JoltPhysics | No include folder for one test |
| 5 | cmark, uncrustify, ccache, llama.cpp | Tests that are scripts or take arguments. For llama.cpp, eight programs had to become `[[bin]]`, because a `[[test]]` is also run without arguments |
| 6 | ccache | Its `cmake/GenerateConfigurationFile.cmake` could be used as it is, after `CMAKE_SOURCE_DIR` and `CMAKE_BINARY_DIR` were set to what they were: in `build.cmake` they mean `.mud/gen` and `.mud/build` |
| 7 | uncrustify | The same for a test that looks for the program at the top of the build folder |
| 8 | llama.cpp | With `c` or `cpp` set, extensions of the compiler are off, and no key turns them on |
| 9 | ctre, tabulate | A folder `tests/` whose files have no `main()`; a table for each of thirty tests in `test/` |
| 10 | wasm3 | A library that always builds a shared copy too is refused. A `sources` recipe of four lines in `mud.toml` took its place: no CMake needed |
| 11 | llama.cpp | A program or test that only one system can compile. `EXCLUDE_FROM_ALL` and `DISABLED` in `build.cmake` |
| 12 | llama.cpp | Sixteen libraries as one: two tests need another order of the include folders. And each of its 78 programs holds the whole library: 3.9 GB in the `dev` profile |
| 13 | ccache | The unit tests refuse to start in the project's folder, where `mud` starts every test. `WORKING_DIRECTORY` is set |
| 14 | ccache | Its test script reads the names of its suites from `test/CMakeLists.txt`. That line of the script was changed |

### Their `mud.toml` files

**cmark**

```toml
[package]
name = "cmark"
version = "0.31.2"
c = 23

[lib]
sources = ["src/*.c"]
include = ["src"]
defines = ["CMARK_STATIC_DEFINE"]

[[bin]]
name = "cmark"
main = "src/main.c"

[[test]]
name = "api_test"
main = "api_test/main.c"
sources = ["api_test/harness.c", "api_test/cplusplus.cpp"]
```

**ninja**

```toml
[package]
name = "ninja"
version = "1.14.0"
cpp = 17

[build]
msvc-runtime = "static"

[lib]
sources = ["src/*.cc"]
include = []

[[bin]]
name = "ninja"
main = "src/ninja.cc"

[[bin]]
name = "build_log_perftest"
main = "src/build_log_perftest.cc"

[[bin]]
name = "canon_perftest"
main = "src/canon_perftest.cc"

[[bin]]
name = "clparser_perftest"
main = "src/clparser_perftest.cc"

[[bin]]
name = "depfile_parser_perftest"
main = "src/depfile_parser_perftest.cc"

[[bin]]
name = "elide_middle_perftest"
main = "src/elide_middle_perftest.cc"

[[bin]]
name = "hash_collision_bench"
main = "src/hash_collision_bench.cc"

[[bin]]
name = "manifest_parser_perftest"
main = "src/manifest_parser_perftest.cc"

[[test]]
name = "ninja_test"
main = "src/ninja_test.cc"
sources = ["src/*_test.cc", "src/test.cc"]

[dev-dependencies]
googletest = "1"
```

**uncrustify**

```toml
[package]
name = "uncrustify"
version = "0.84.0"
cpp = 17

[build]
msvc-runtime = "static"

[[bin]]
name = "uncrustify"
main = "src/uncrustify.cpp"
sources = ["src/**/*.cpp"]
```

**ccache**

```toml
[package]
name = "ccache"
version = "4.14.0"
c = 99

[build]
msvc-runtime = "static"

[lib]
sources = ["src/ccache/**/*.cpp", "src/third_party/cxxurl/cxxurl/url.cpp"]
include = ["src", "src/third_party/cxxurl", "src/third_party/win32-compat"]
defines = ["XXH_STATIC_LINKING_ONLY"]

[[bin]]
name = "ccache"
main = "src/ccache/main.cpp"

[[bin]]
name = "test-lockfile"
main = "src/ccache/test_lockfile.cpp"

[[bin]]
name = "ccache-storage-test"
main = "test/storage/helper/main.cpp"

[[bin]]
name = "storage-test-client"
main = "test/storage/client/main.cpp"

[[test]]
name = "unittest"
main = "unittest/main.cpp"
sources = ["unittest/*.cpp"]

[dependencies]
blake3 = "1"
fmt = "12"
tl-expected = "1"
xxhash = "0.8"
zstd = "1"

[dev-dependencies]
doctest = "2"
```

**JoltPhysics**

```toml
[package]
name = "jolt"
version = "5.7.0"
cpp = 17

[build]
msvc-runtime = "static"

[lib]
sources = [
  "Jolt/RegisterTypes.cpp",
  "Jolt/AABBTree/*.cpp",
  "Jolt/Compute/*.cpp",
  "Jolt/Compute/CPU/*.cpp",
  "Jolt/Core/*.cpp",
  "Jolt/Geometry/*.cpp",
  "Jolt/Math/*.cpp",
  "Jolt/ObjectStream/*.cpp",
  "Jolt/Physics/**/*.cpp",
  "Jolt/Renderer/*.cpp",
  "Jolt/Shaders/*.cpp",
  "Jolt/Skeleton/*.cpp",
  "Jolt/TriangleSplitter/*.cpp",
]
include = ["."]
defines = ["JPH_OBJECT_LAYER_BITS=16", "JPH_OBJECT_STREAM", "JPH_DEBUG_RENDERER", "JPH_PROFILE_ENABLED", "JPH_USE_CPU_COMPUTE"]

[[bin]]
name = "hello-world"
main = "HelloWorld/HelloWorld.cpp"

[[bin]]
name = "performance-test"
main = "PerformanceTest/PerformanceTest.cpp"

[[test]]
name = "unit-tests"
main = "UnitTests/UnitTestFramework.cpp"
sources = ["UnitTests/**/*.cpp"]
```

**llama.cpp**, the CPU part

```toml
[package]
name = "llama-cpp"
version = "1.4.0"
c = 11
cpp = 17

[build]
warnings = "none"
defines = ["GGML_SCHED_MAX_COPIES=4"]

[lib]
sources = [
  "common/**/*.cpp",
  "src/*.cpp",
  "ggml/src/*.cpp",
  "ggml/src/*.c",
  "tools/mtmd/*.cpp",
  "tools/mtmd/models/*.cpp",
  "src/models/*.cpp",
  "vendor/hash/**/*.cpp",
  "vendor/hash/**/*.c",
  "ggml/src/ggml-cpu/*.cpp",
  "ggml/src/ggml-cpu/*.c",
  "ggml/src/ggml-cpu/amx/*.cpp",
  "ggml/src/ggml-cpu/tiled/*.cpp",
  "ggml/src/ggml-cpu/arch/arm/*.c",
  "ggml/src/ggml-cpu/arch/arm/*.cpp",
  "ggml/src/ggml-cpu/arch/x86/*.c",
  "ggml/src/ggml-cpu/arch/x86/*.cpp",
  "ggml/src/ggml-cpu/llamafile/sgemm.cpp",
  "tools/batched-bench/batched-bench.cpp",
  "tools/completion/completion.cpp",
  "tools/fit-params/fit-params.cpp",
  "tools/llama-bench/llama-bench.cpp",
  "tools/perplexity/perplexity.cpp",
  "tools/quantize/quantize.cpp",
  "vendor/cpp-httplib/httplib.cpp",
  "vendor/wuffs/wuffs-image.c",
  "vendor/wuffs/wuffs-v0.4-impl.c",
]
include = ["common", "ggml", "ggml/include", "ggml/src", "ggml/src/ggml-cpu", "include", "src", "tools/batched-bench", "tools/completion", "tools/fit-params", "tools/llama-bench", "tools/mtmd", "tools/perplexity", "tools/quantize", "tools/server", "vendor", "vendor/hash"]
defines = ["GGML_USE_CPU", "LLAMA_SUBPROCESS"]
```

and 78 tables of three lines, each with a name and the file with `main()`: 36 programs and 42 tests. 4 of them have `sources` too:

```toml
[[test]]
name = "test-backend-ops"
main = "tests/test-backend-ops/main.cpp"
sources = ["tests/test-backend-ops/*.cpp"]

[[test]]
name = "test-chat-peg-parser"
main = "tests/test-chat-peg-parser.cpp"
sources = ["tests/peg-parser/simple-tokenize.cpp"]

[[bin]]
name = "test-llama-context"
main = "tests/test-llama-context.cpp"
sources = ["tests/llama-context/*.cpp"]

[[test]]
name = "test-peg-parser"
main = "tests/test-peg-parser.cpp"
sources = ["tests/peg-parser/*.cpp"]
```

## What to build next
Two lists: what would let more projects do with `mud.toml` alone, and what would make possible what is not. Each entry is the smallest thing that would do it: a convention where one is enough, then a key. "Of 60" counts the projects whose CMake does this; "of 31" those with a `build.cmake` above that need it; the last column, how many of the sixty need `mud.toml` alone once this and everything above it exists. Today that is 5.

| | What | Of 60 | Of 31 | Then alone |
|---|---|---:|---:|---:|
| 1 | A table for one system in the project's own tables | 56 | 27 | 8 |
| 2 | Resource, Objective-C and assembly files picked up like any source | 36 | 13 | 8 |
| 3 | A `flags` key, better defaults for MSVC, and what already works written down | 49 | 20 | 9 |
| 4 | `*.in` files filled in | 36 | 15 | 11 |
| 5 | `args`, `folder` and `script` for a test | 35 | 16 | 13 |
| 6 | `include` for one program or test, exclusions in a pattern, `src/` only where it is needed | 41 | 17 | 16 |
| 7 | Files beside the program | 24 | 9 | 18 |
| 8 | A program with windows | 27 | 8 | 20 |
| 9 | Qt's code generators on by themselves | 16 | 3 | 21 |
| 10 | A key for the precompiled header | 14 | 6 | 21 |

**1. A table for one system.** Dependencies have it already (`[dependencies.curl.windows]`), and so do `sources` recipes, with `links` for system libraries. The project's own tables do not:

```toml
[lib]
links = ["Threads"]

[lib.windows]
sources = ["src/*-win32.cc", "src/getopt.c"]
defines = ["NOMINMAX"]
links = ["ws2_32"]
flags = ["/Zc:preprocessor"]

[lib.macos]
links = ["-framework Cocoa"]
```

A file that such a table names belongs to that system, and is left out on the others even where `[lib] sources` matches it. That is also a part of what exclusions are wanted for. `links` takes a system library, a framework or a package of the platform (`OpenGL`, `X11`, `OpenMP`). `unix` stands for all but Windows. With it goes a dependency for some systems only, in the form that is coming for profiles: `dbus = { version = "1", systems = ["linux"] }`. File names alone would not do as a convention: of the 928 files that 35 projects compile on one system only, 58 in 100 say so in their name, and only 5 projects do it throughout.

**2. More kinds of source.** `.m` and `.mm` on macOS, `.rc` and `.manifest` on Windows, `.S` everywhere and `.asm` with MSVC, wherever a pattern or the folders pick up a `.cpp`, and skipped on the other systems. No key. An icon and a version are what most Windows programs start with. C++20 modules (`.cppm`, `.ixx`) belong here too, for 4 projects.

**3. Flags.** `flags = ["-fno-rtti"]` in `[build]`, and in its tables for one system, where most of them belong: 48 projects pass some. Fewer would need it with better defaults: 31 projects silence `_CRT_SECURE_NO_WARNINGS`, 19 pass `/utf-8`, 13 `/Zc:__cplusplus`, 16 define `NOMINMAX`. `mud` could pass the first three itself, which changes no meaning, only warnings and what `__cplusplus` says. And the documents should show what `[cmake] options` already does without a `build.cmake`: `CMAKE_INTERPROCEDURAL_OPTIMIZATION`, `CMAKE_UNITY_BUILD`, `CMAKE_CXX_FLAGS`, `CMAKE_CXX_VISIBILITY_PRESET`. That costs a page, and covers link-time optimisation (29 projects) and unity builds (5) today.

**4. Files to fill in.** A `src/version.h.in` or `include/app/version.h.in` becomes `version.h` in the build folder, on the include path, with CMake's own `@PROJECT_VERSION@` names, so that the templates of a CMake project work as they are, and with the commit, looked up again in each build. A convention, no key. `#cmakedefine HAVE_X` stays in the escape hatch with the check that answers it.

**5. Tests.** Five of the six ported projects with more than one test needed this:

```toml
[[test]]
name = "spec"
script = ["python3", "test/spec_tests.py", "--spec", "test/spec.txt", "--program", "{bin.cmark}"]

[[test]]
name = "tokenizer-falcon"
bin = "test-tokenizer"
args = ["models/falcon.gguf"]
folder = "tests"
```

Also here: a pattern in `[[test]] main` (`main = "test/*.cpp"`) for a test per file in a folder that is not called `tests/`. tabulate needs 90 lines for thirty of them, cJSON 84 for twenty-one. And link the library whole only into programs that ask for it: cJSON's tests include `cJSON.c` itself, and fail with every symbol twice.

**6. Include folders and exclusions.** `"!src/**/*_fuzzer.cpp"` in `sources`: 26 projects take files out of a pattern. FTXUI keeps its tests, fuzzers and benchmarks beside its sources, ninja too, and spdlog's `mud.toml` lists 29 test files because of two that need systemd. `include` in `[[bin]]` and `[[test]]`, and `private-include` or the like in `[lib]`. And `mud` adds `src/` to every include path, which no key turns off: ninja has a `src/getopt.h`, and every `<getopt.h>` of the system became that one.

**7. Files beside the program.** `[[bin]] files = ["assets", "keybindings.conf"]`: beside the program after every build, copied again when edited, and what `mud install` takes along later.

**8. A program with windows.** `[[bin]] gui = true`: no console on Windows, a bundle on macOS, and `mud run` starts it. The same change should let `mud run` ask CMake where the program is, so that a changed name works, and allow capitals in the name of a `[[bin]]`.

**9 and 10** only if the first eight have landed. Qt needs no key: when a program links it, `mud` can switch on the three properties of CMake. A precompiled header is one line of `build.cmake`, and the documents could simply show it.

### From not possible to possible

| | What | Of 60 | Smallest thing |
|---|---|---:|---|
| 1 | Libraries from the machine | 9 | Being added. 4 projects (timg, xournalpp, keepassxc, Hyprland) go from "no" to a `build.cmake`; 5 more need it besides other things. Until then the error should not suggest a line that is then refused |
| 2 | Ship what was built | 55 | `mud install --prefix <folder>`: programs, `files`, the library with its public headers, its `.pc` file and a CMake package with its dependencies. No keys. `mud package` for an archive can come after. The package also removes the main reason to keep a library's CMake files |
| 3 | A library for some systems only | 28 | `systems`, as in 1 above |
| 4 | Run a target of `build.cmake` | 42 | `mud build docs`, any target by its name |
| 5 | A folder `tests/` that holds no programs | 1 | Take `test = []` for "none" |

### What should stay in `build.cmake`

- **Checks of the platform** (36 projects). `HAVE_POLL` is a question about one header of one system; `__has_include` answers most of them in the code. No key would be shorter than the check.
- **Generated code** (28). Twenty-eight projects have twenty-eight generators. One command, its inputs and its output are 5 lines of CMake that people can look up anywhere. Only Qt's own is the same everywhere.
- **Flags of one file, and flags by processor** (32 and 18). They belong to one file of one library, and a mistake in them is an illegal instruction on another machine: they should look like the exception they are.
- **Fortran, CUDA, HIP, SYCL; modules for Python and Java; plugins** (3 to 11 each).
- **Options that switch parts of the project on and off.** 58 projects have them, 1314 in all, and 45 switch a library with one. None of the 31 needed it: the usual reason is that the library may be missing on the machine, which `[dependencies]` ends, or a packager's wish. `[cmake] options` and an `if` is enough.
- **Warnings one by one, sanitizers, coverage.** Documented, short, and different in every project.
- **Phone applications**, which Gradle and Xcode build, and the CMake that a project gives its users.

## From a CMake project to none

A project can be at three stages: (1) a CMake project that `mud` builds unchanged; (2) the same, with its libraries moved to `mud` one at a time; (3) no CMake files. Stages 1 and 2 are documented ([adopting.md](../adopting.md)) and can last for ever. The step from 2 to 3 is an effort that a project makes if it wants to, once, and it has no guide and no help today. This is what it took for the six.

### What a person does today, in order

1. **Decide whether to.** "Better as a CMake project" above. And count what `mud status` still shows from the machine: a pure project cannot take it.
2. **Move the libraries first**, in stage 2, until the build ends with `isolated`. The `[dependencies]` table is then right, and stays as it is.
3. **Write the targets.** One `[lib]` from all the project's libraries, a `[[bin]]` or `[[test]]` for each program. Several libraries can become one: llama.cpp's sixteen did, and nothing was lost by it. This is most of `mud.toml` and none of the difficulty.
4. **Write `build.cmake`**, in the order in which the compiler asks for it: generated headers, definitions, sources of the other system, flags, tests.
5. **Move `CMakeLists.txt` away**, because `mud.toml` without `root` beside one is an error, and build. Then the same on the other systems, where other branches of the old files counted: one round for each.
6. **Find out what is missing.** That the project compiles does not show it. Three of the six compiled and passed their tests on one system while something was missing or different; see the next part.
7. **Delete the CMake files**, those of vendored libraries and the modules in `cmake/` too, unless `build.cmake` still includes one, as ccache's does.

### How they know that both builds build the same

They do not, unless they compare. For the six, a script of 60 lines read the `compile_commands.json` of both builds and listed, for each source file, what only one of them has: the file itself, definitions, include folders, the language standard, other flags. It found what no compiler had complained about:

| Project | The first port that compiled had | Found by |
|---|---|---|
| cmark | no `CMARK_DEBUG_NODES` in debug builds, so its checks of the tree were off and all five tests passed | the comparison |
| ccache | no `XXH_STATIC_LINKING_ONLY`, set by the project's own `FindXxhash.cmake` | the comparison |
| ninja | nothing missing; `src/` on the include path as well, which broke `<getopt.h>` | the compiler |
| uncrustify; JoltPhysics on Linux | nothing: the same 140 and 236 files, the same definitions | |
| llama.cpp | no `ggml-version.h`, a generated header; and `sha1.c`, which its CMake compiles as C++, as C | the compiler. `compile_commands.json` does not name headers, and the script did not look at the language until then |
| llama.cpp | none of 275 files that its CMake compiles in a unity build | the linker. The comparison had shown thirteen files called `unity_0_cxx.cxx` and the like, which say nothing |
| uncrustify on Windows | no resource file, so the program had no version | the comparison |
| JoltPhysics on Windows | AVX2, which its CMake files leave out with Ninja without saying so: they ask for a variable that only Visual Studio's generator sets | a test, which failed by a rounding, and then the comparison |

One of the small ports had the same: cJSON passed its 21 tests without `ENABLE_LOCALES`.

So a comparison has to hold more than that file: the language of each file, the real sources behind a unity build, the generated files that are opened, the libraries each program is linked with, and the list of tests with their arguments. And the CMake build is not always what the project meant, as JoltPhysics's shows.

### What `mud` knows at stage 2

`mud` already asks CMake for its description of the project (the File API's `codemodel-v2`, to find the programs) and for the list of tests. In that same reply, unread today, are for each target its kind, its sources, which of them are generated, its definitions, include folders, flags and language standard, what it links, and the names of its files. The hook's log has every lookup; Ninja's record has every header that was opened, those in the build folder among them.

To see how far that goes, a script of about 90 lines wrote a first `mud.toml` for each of the six from that reply and the tests alone. It reads no CMake file:

| | Sources placed | Programs and tests | `mud.toml` it wrote | Left over, for a person |
|---|---|---|---:|---|
| cmark | 23 of 23 | 2 of 2 | 17 lines | 4 tests that are scripts |
| ninja | 67 of 67 | 9 of 9 | 69 | Two definitions of one program |
| uncrustify | 138 of 140, the other two generated | 1 of 1 | 9 | 2 generated sources, 14 tests that are scripts |
| ccache | 116 of 118, the other two generated or downloaded | 5 of 5 | 60 | 52 tests that are scripts, and definitions that every target has |
| JoltPhysics | 235 of 235 | 3 of 3 | 32 | Nothing on the system it ran on |
| llama.cpp, CPU part | 516 of 517 | 80 of 80 | 274 | One generated source, 21 tests with arguments or a script |

The drafts are close to what was written by hand, and llama.cpp's `mud.toml` is that draft, corrected: nobody would write 80 tables. What the reply cannot give:

- **The other systems.** One configure sees one system. A draft from Linux has `subprocess-posix.cc` and no trace of `subprocess-win32.cc`. Run on each system, or on GitHub's machines, the drafts can be laid over each other, and what differs is exactly what goes into the tables for one system.
- **How a generated file is made.** The command is in the build files, with the paths of this machine in it.
- **What one configure hides.** Sixteen libraries put into one share their include folders: llama.cpp has two `unicode.h` and two `models.h`, and two tests got the wrong one.
- **Why.** That `USE_PPOLL=1` came from a check, or `NDEBUG` from the profile.

### The smallest help

In the order in which each is useful without the next:

1. **`mud compare`**: build, or only configure, the project from its CMake files and from `mud.toml` alone, each in a build folder of its own, and list the differences: files, generated files, definitions, include folders, standard, linked libraries, tests. Ends with 0 when there are none. It needs a way to have both at once, since `mud.toml` beside `CMakeLists.txt` means "build that". The least is a file of another name, `mud.pure.toml`, that `mud compare` and `mud build --pure` read. This helps whoever ports by hand, and it is the only thing that makes deleting the old files safe.
2. **`mud init --pure`**, in a project at stage 2: writes that `mud.pure.toml` from what CMake said, with the `[dependencies]` that are there, folders as patterns where every file of a folder is used, and a `build.cmake` that holds what `mud.toml` could not express: per target, the definitions and include folders that only it has, tests with arguments, and for each generated file a comment that names it and the command that makes it. Every line it is not sure of has a comment that says so. It promises a draft, not a build.
3. **The same on a second system** adds to the file what differs there, once `mud.toml` has tables for one system. Before that, it goes into `if(WIN32)` in `build.cmake`.
4. **A page in the documents**, "Do without CMake files", with the seven steps above. It could be written now, with the comparison by hand.

When `mud compare` is quiet on every system, the user renames the file and deletes the CMake files. `mud` should name them, and delete nothing.
