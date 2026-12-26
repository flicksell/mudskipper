# Recipe size

How much of an index entry a library needs, measured on Windows, Linux and macOS: every library with both an index entry and a consumer program (144), through `tests/corpus/run.py --with-consumer`, with its index entry (part 1) and with no entry at all (`--bare`, part 2).

Runs of `.github/workflows/corpus.yml` on branch `corpus-windows`, standard runners only:

- [50503946644](https://github.com/flicksell/mudskipper/actions/runs/50503946644): Windows only, 11 libraries, both modes; checked that the runner works there.
- [50505456011](https://github.com/flicksell/mudskipper/actions/runs/50505456011): all 144 libraries, with the index and bare, on the three systems, 10 shards each.
- [50512844069](https://github.com/flicksell/mudskipper/actions/runs/50512844069): the libraries whose entry, consumer or mud changed after that, with the index on the three systems, and on Windows with `tests/corpus/windows-overrides.toml` (part d).
- [50514837683](https://github.com/flicksell/mudskipper/actions/runs/50514837683): the same libraries bare, after fixing the order in which the runner tries settings.
- [50516744071](https://github.com/flicksell/mudskipper/actions/runs/50516744071): Qt with the index on the three systems.

A later run's result replaces an earlier one for the libraries it ran. The machines:

- Windows: `windows-latest` with Visual Studio 2026 (MSVC 19.52) and Ninja.
- Linux x86-64 minimal: an `ubuntu:24.04` container with the toolchain only.
- macOS: `macos-15` arm64 with its Homebrew.

## A library in its folder

`python3 tests/corpus/entry_size.py`, at the index in `index/` on 2026-12-26 (381 libraries). It counts the lines of `library.toml` and of the newest version's `source.toml` together, blank lines and comments left out; a multi-line array or table is as many lines as it takes. The first number is all of it, with the name, the description, the licence and the categories. The second is `source.toml` alone, which is what another version costs.

| Build | Libraries | Lines | Of these, for a version | Beyond description and source | Of those, none | Settings (without `repositories`) | Of those, none |
|---|---:|---|---|---|---:|---|---:|
| cmake | 273 | 9.8 / 9 / 13 / 24 | 3.0 / 3 / 3 / 7 | 1.9 / 1 / 5 / 16 | 91 | 1.6 / 1 / 4 / 16 | 100 |
| sources | 75 | 12.4 / 12 / 15 / 22 | 2.7 / 3 / 3 / 3 | 4.6 / 4 / 7 / 15 | 0 | 4.5 / 4 / 6 / 14 | 0 |
| autotools | 22 | 17.5 / 15 / 28 / 46 | 3.0 / 3 / 3 / 3 | 10.5 / 8 / 21 / 37 | 0 | 9.8 / 7 / 20 / 33 | 0 |
| meson | 5 | 22.4 / 21 / 33 / 33 | 3.0 / 3 / 3 / 3 | 14.6 / 13 / 26 / 26 | 0 | 13.8 / 13 / 24 / 24 | 0 |
| commands | 6 | 26.2 / 27 / 30 / 30 | 2.8 / 3 / 3 / 3 | 18.3 / 19 / 21 / 21 | 0 | 17.7 / 18.5 / 21 / 21 | 0 |
| all | 381 | 11.2 / 10 / 15 / 46 | 3.0 / 3 / 3 / 7 | 3.3 / 2 / 7 / 37 | 91 | 3.1 / 2 / 7 / 33 | 100 |

Lines are mean / median / 90th percentile / max per library.

Before a library had a folder, the same 381 entries were one file each of 7 lines (median) and 12 (90th percentile), without the description, the licence and the categories, which stood in the header of the library's note. The three lines more are those; nothing about how a library is built got longer. "Beyond description and source" counts what says how it is built: nothing for 91 libraries, two lines at the median.

The parts below were measured with one file per library, in `registry/`.

## What a recipe never needs

For someone writing an entry. Start from the name, the version and the source; a library with a CMake build often needs nothing else. Add a line only when the build says that it is missing.

Never written, because `mud` does it for every library:

- **The switch for a shared build** (`FOO_SHARED = false`, `BUILD_SHARED = false`, `FOO_STATIC = true`), and for tests, examples, benchmarks, docs, fuzzers, tools, `-Werror`, ccache and CPack. Trimming finds these options by the last word of their name. One it misses is worth a line: a name that ends otherwise, an option marked advanced, or one that is not a boolean.
- **An option at the value it has by default.** Read the library's `option()` line first.
- **A program the library builds beside itself**, when it builds: it costs a few seconds and does no harm.
- **`find` for a difference in case.** `find_package(cJSON)` means `cjson`. The exception is a library that CMake's own Find module answers for (`ZLIB`, `OpenSSL`): that name is a file name.
- **`targets` for a target named after the library**, with `lib` or `static` added or left out: `zstd::libzstd_static`, `CURL::libcurl_static`, `Qt6::Svg`.
- **`m`, `pthread` and `dl` on Linux**, in a `sources` recipe.
- **`include = ["include"]`**, or `["."]` where the source has no folder `include`; and `headers` when all the headers there are wanted.
- **`--prefix`, `--disable-shared`, `--with-pic`, `--disable-docs`, `make` and `make install`** for a library with a configure script, and the same for one with Meson: `build = "autotools"` or `build = "meson"`.

Worth a line, because only the library can say it: what it needs that the index lacks (switched off), a name that is not its own, which of many targets is the usual one, an install that is off by default (`ENTT_INSTALL = true`), a definition that depends on the build type (joltphysics).

## Summary

- **119 of 144** entries work unchanged on all three systems.
- Of the 124 CMake libraries, 117 were tried bare on Linux and macOS and 115 on Windows; the other 7 are the slow ones, and curl and cpr need OpenSSL on Windows. **44% to 48%** need no settings: Windows 51 of 115, Linux 53 of 117, macOS 56 of 117.
- **51% to 56%** need at most one line (a target or a find name): Windows 59, Linux 63, macOS 66.
- Libraries that work on Linux and macOS but not on Windows:
  - 14 can't build there because they are, or depend on, a `commands` recipe: openssl, libsodium, ncurses, check, hwloc, libexif, libgpg-error, libsixel, lpeg, luafilesystem, luajit and tre, plus curl and cpr through openssl.
  - 7 fail:

| Library | Cause | Why |
|---|---|---|
| trantor, drogon | entry, per platform | The entry's `CMAKE_CXX_FLAGS = "-Wno-error=unused-result"` is for GCC, where trantor builds with `-Werror`. Given to cl it replaces CMake's default flags and is not a valid option. Works without it (part d). |
| enet | entry, per platform | enet installs a static library and no CMake package. The package mud writes links nothing else, and on Windows enet needs `ws2_32` and `winmm`. Works as a `sources` recipe with `[sources.windows] links` (part d). |
| catch2 | mud | Its install script writes `"$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/..."`. On Windows that joins two drive paths (`C:/stage-tmpC:/prefix/...`). mud installs with `DESTDIR`; see "mud" below. |
| openal-soft | library and compiler | MSVC 19.52 rejects a `std::ranges::for_each`/`views::transform` call in `alc/alc.cpp:1783` (C3889). |
| tidy-html5 | library | With MSVC it installs `${PROJECT_BINARY_DIR}/${name}.dir/Debug/${name}.pdb`, a path only the Visual Studio generators produce, so install fails with Ninja. |
| bullet3 | library | With MSVC it installs 11 static libraries named `*_Debug.lib`, with no CMake targets and no `.pc` file, so mud has nothing to build a package from. |
| opencv | library | Its root `OpenCVConfig.cmake` picks the `x64/vcNN` folder from the MSVC version and knows versions up to 19.4x (vc17). With 19.5x it finds nothing, so the package does not load. |

pybind11 fails on all three systems: its CMake package looks up Python's development files, and mud has no Python package. On Linux minimal there are no Python headers; on macOS it finds Xcode's Python, outside the store; on Windows there is none.

## (a) With the index entry

| | Works | Fails | Not on Windows: commands recipe |
|---|---:|---:|---:|
| Windows | 121 | 9 | 14 |
| Linux x86-64 minimal | 141 | 3 | - |
| macOS | 143 | 1 | - |

- Windows fails 9: the 7 above, pybind11 and opencv.
- Linux minimal fails 3:
  - pybind11.
  - assimp: its `.pc` file holds a CMake list (`-loptimized;<zlib>;debug;<zlib>`), which mud reads as a path outside the store. A library problem.
  - sfml: its static package loads only `SFML::Audio` and `SFML::System` here, not the `SFML::Window` the entry names. Before this, its `.pc` leak hid the problem; not investigated further.
- macOS fails 1: pybind11.

Fixed on the way, in entries, consumers and mud:

| Library | System | What failed | Fix |
|---|---|---|---|
| zlib, libpng | Windows | FindZLIB does not look for MSVC's `libzs.lib`/`libzsd.lib` | entry: `find-variables = { ZLIB_USE_STATIC_LIBS = true }` |
| qt | Windows | picked up the runner's PostgreSQL; its SBOM install script joins `DESTDIR` and the prefix | entry: `FEATURE_sql = false`, `QT_GENERATE_SBOM = false` |
| openjpeg | Windows | picked up the MSVC redistributable folder | mud: that folder is part of the compiler; entry: `CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP = true` |
| openal-soft | Windows | C++20 modules were not scanned | mud: module scanning stays on with MSVC (it now fails later, above) |
| sdl3-ttf, sdl3_image | Windows | their vendored libraries are on by default with MSVC | entry: `SDLTTF_VENDORED = false`, `SDLIMAGE_VENDORED = false` |
| boost, arrow, crow | Windows | mud crashed (0xC0000409) unpacking Boost | mud: see below |
| c-ares | all | no default target | entry: `targets = ["c-ares::cares"]` |
| luv | Linux | FindLua's `find_library(m)` | lua entry: `find-variables = { LUA_MATH_LIBRARY = "m" }` |
| minizip | Linux | its compat layer picked up `/usr/include/zlib.h` | entry: `MZ_COMPAT = false` |
| nativefiledialog-extended | Linux | the Wayland backend needs a submodule | entry: `submodules = ["3ps/wayland-protocols"]` |
| openal-soft | Linux | the OSS backend picked up `/usr/include` | entry: `ALSOFT_BACKEND_OSS = false` |
| sfml | Linux | its `.pc` files name `-lsfml-audio` for `libsfml-audio-s.a` | entry: `SFML_INSTALL_PKGCONFIG_FILES = false` |
| nghttp2, cpp-lazy, drogon | some | consumer program errors (`ssize_t` with MSVC, a header that does not exist, `std::string` compared to `nullptr`) | consumers |

### mud

- **Changed**:
  - With MSVC the toolchain file no longer turns `CMAKE_CXX_SCAN_FOR_MODULES` off: openal-soft uses C++20 modules there.
  - `VCToolsRedistDir` counts as part of the compiler, like `VCToolsInstallDir`.
  - Archive entry names are checked byte by byte. Windows' `tar.exe` lists names in the system code page. Boost has `libs/wave/test/testwave/testfiles/utf8-test-ßµ™∃/`, and building a `std::filesystem::path` from those bytes threw. The exception was not caught, so mud stopped with 0xC0000409.
- **Not fixed: install scripts that join `DESTDIR` and the prefix** (catch2; Qt's SBOM, now turned off). mud installs into a staging folder with `DESTDIR`. On Windows, CMake's own `install()` drops the prefix's drive before adding `DESTDIR`, but a hand-written `install(CODE)` that writes `$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}` gets `C:/stageC:/prefix`. Minimal reproduction:

```cmake
cmake_minimum_required(VERSION 3.20)
project(destdir_join NONE)
install(CODE [[file(WRITE "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/x.txt" "x")]])
```

  `cmake -S . -B b -G Ninja -DCMAKE_INSTALL_PREFIX=C:/p`, then `set DESTDIR=C:/stage` and `cmake --install b`: `file failed to create directory: C:/stageC:/p`. Fixing this means installing on Windows without `DESTDIR`, for example straight into a staging prefix that is then checked and moved. That is not small.

  Fixed afterwards on branch `windows-install`: on Windows mud installs straight into the entry, without `DESTDIR` (store.md, "Building an entry"), and Qt's SBOM is on again. catch2 and Qt then pass on Windows with the index: [50527211795](https://github.com/flicksell/mudskipper/actions/runs/50527211795). Tar archives are now unpacked on Windows with `cmake -E tar`, which keeps Boost's UTF-8 folder name ([50535337652](https://github.com/flicksell/mudskipper/actions/runs/50535337652)).

## (b) Bare: no index entry

`--bare` points `MUD_REGISTRY` at a copy of the index in which every entry keeps only `name`, `version` and its source: `git`, `tag`, `branch` and `rev`, or `url` and `sha256`. The library under test is added by that source alone, so nothing of its entry is left, not even a find name. Its dependencies are found only under their own names.

- **Left out**: the 7 slow libraries (arrow, boost, folly, grpc, opencv, protobuf, qt) and every entry that is not a CMake build (8 `sources`, 12 `commands`).
- **On Windows**: curl and cpr need OpenSSL (`commands`), so they are not counted there.

When a library fails bare, the runner adds settings back, one rebuild each:

1. Its entry's `targets`. When mud says it cannot choose a target, the consumer's target instead. That is "builds, but the user must name a target".
2. All its entry's settings: first as written, then with that target. Then each kind of setting is removed in turn; the kinds whose removal breaks the build are the ones needed.
3. The same with the whole index except its own entry, so that its dependencies have their settings.

| Outcome | Windows | Linux x86-64 minimal | macOS |
|---|---:|---:|---:|
| No settings needed | 51 | 53 | 56 |
| One line: a target or a find name | 8 | 10 | 10 |
| Options needed (with a target or find name at most) | 33 | 31 | 31 |
| Does not work without more | 23 | 23 | 20 |
| … other settings of its own (subdir, find-variables, submodules, vendor) | 4 | 5 | 4 |
| … its dependencies' entries | 12 | 15 | 15 |
| … fails even with its entry | 7 | 3 | 1 |
| Tried | 115 | 117 | 117 |

Nearly all of the "one line" row is "builds, but the user must name a target": 7 libraries on Windows and 9 on Linux and macOS. They are xz, abseil, brotli, libwebp, onetbb and googletest everywhere, plus nlohmann-json, pcre2 and hdf5 on Linux and macOS, and sdl2 on Windows. The other one is libtiff on each system, which needs its find name `TIFF`: FindTIFF provides the `TIFF::TIFF` its users link, which its own package does not.

"Fails even with its entry" is the part 1 failures on that system, except opencv, which is not tried bare:

- Windows: pybind11, catch2, bullet3, drogon, enet, openal-soft and tidy-html5.
- Linux: pybind11, assimp and sfml.
- macOS: pybind11.

How often each kind of setting was needed, among the libraries that needed something:

| Kind of setting | Windows | Linux x86-64 minimal | macOS |
|---|---:|---:|---:|
| options | 42 | 43 | 42 |
| dependencies | 12 | 15 | 15 |
| targets | 13 | 13 | 14 |
| find | 4 | 4 | 3 |
| subdir | 3 | 3 | 3 |
| find-variables | 3 | 1 | 2 |
| vendor | 0 | 1 | 1 |
| submodules | 0 | 1 | 0 |

"dependencies" counts the libraries that built only once their dependencies had their own entries back. In each of these, a dependency found under its bare name was built with its defaults (tests on, its own vendored copies, a shared library), and the build then failed or leaked. Options are needed most often: mostly to turn off tests, examples, tools and docs, and features that look for a library the index lacks. Then come targets, then dependencies.

The systems differ in a few places:

- fmt and libxml2 need options only on Windows. fmt's tests don't build with MSVC, and libxml2 looks for Iconv, which Windows doesn't have.
- nlohmann-json, pcre2 and hdf5 need only a target on Linux and macOS; on Windows they need options too.
- The others that differ, by one kind of setting each, are sdl3, rapidjson, gflags, raylib, nativefiledialog-extended, cpptrace, range-v3 and sdl3_image. In each, a feature that is on by default finds something on one machine and not on another.

### Per library

The entry's kinds of settings, and on each system what bare needed: `none`, the kinds of settings needed, or `fails` and the error. `-` means not tried.

| Library | Entry's settings | Windows | Linux x86-64 minimal | macOS |
|---|---|---|---|---|
| zstd | options, targets | options, targets | options, targets | options, targets |
| curl | options, targets | - | dependencies, options, targets | dependencies, options, targets |
| lz4 | find, options, subdir | subdir | subdir | subdir |
| fmt | options | options | none | none |
| nlohmann-json | find, options | find, options | targets | targets |
| libjpeg-turbo | find, options, targets | options | options | options |
| zlib | aliases, find, find-variables, options | find-variables, options | find, options | options |
| xz | find, options | targets | targets | targets |
| expat | options, subdir | subdir | subdir | subdir |
| libpng | aliases, find, options | dependencies, find, options | dependencies, find, options | dependencies, find, options |
| freetype | none | none | none | none |
| spdlog | options | none | none | none |
| libuv | options | options | options | options |
| abseil | find, options, targets | targets | targets | targets |
| brotli | find, targets | targets | targets | targets |
| sdl3 | find, options | none | options | none |
| libxml2 | options | options | none | none |
| pcre2 | options, targets | options, targets | targets | targets |
| libtiff | find, options | find | find | find |
| libwebp | find, options | targets | targets | targets |
| rapidjson | options | none | options | options |
| harfbuzz | options | none | none | none |
| glfw | find, options | none | none | none |
| onetbb | find, options | targets | targets | targets |
| flatbuffers | options | none | none | none |
| openjpeg | options | options | none | none |
| snappy | options | options | options | options |
| googletest | aliases, find | targets | targets | targets |
| lcms2 | options | options | options | options |
| libevent | options, targets | options, targets | options, targets | options, targets |
| mbedtls | options | none | none | none |
| openexr | options | none | none | none |
| eigen | find, options | options | options | options |
| opus | options | none | none | none |
| zeromq | options, targets | options | options | options |
| pugixml | aliases | none | none | none |
| pybind11 | options | fails: error: `pybind11` installs no usable CMake package: pybind11: CMake Error at C:/ | fails: error: `pybind11` installs no usable CMake package: pybind11: CMake Error at /tm | fails: error: `pybind11` installs no usable CMake package: pybind11: the store's copy o |
| glog | options | none | none | none |
| tinyxml2 | none | none | none | none |
| xxhash | options, subdir | subdir | subdir | subdir |
| hdf5 | options, targets | options, targets | targets | targets |
| yaml-cpp | options | none | none | none |
| cpp-httplib | find, options | none | none | none |
| fftw3 | find, options | none | none | none |
| libogg | find, options | none | none | none |
| jsoncpp | options | none | none | none |
| libvorbis | find | dependencies, find | dependencies, find | dependencies, find |
| re2 | none | dependencies | dependencies | dependencies |
| assimp | options | none | fails: error: `assimp` picked up -loptimized;/tmp/tmp.TPiZBwF4n4/mud-corpus-sd04nkc6/mu | dependencies |
| glm | none | none | none | none |
| ms-gsl | find, options | options | options | options |
| c-ares | find, options, targets | options, targets | options, targets | options, targets |
| libdeflate | find, options | options | options | options |
| mimalloc | options | options | options | options |
| nghttp2 | find, options | options | options | options |
| libsndfile | find, options | none | none | none |
| json-c | options | none | none | none |
| gflags | options | none | options | options |
| tesseract | find, options | dependencies | options | options |
| catch2 | options, targets | fails: error: installing `catch2` failed | none | none |
| simdjson | options | none | none | none |
| imath | options | none | none | none |
| fast-float | find, options | none | none | none |
| leptonica | find, options | options | none | none |
| ada | none | none | none | none |
| argparse | options | none | none | none |
| base64 | options | none | none | none |
| benchmark | options | options | options | options |
| box2d | options | options | options | options |
| bullet3 | find, options | fails: error: the CMake package of `bullet3` defines no target (Bullet) | options | options |
| capstone | options | none | none | none |
| cereal | options | options | options | options |
| cjson | find, options | none | none | none |
| cli11 | find, options | none | none | none |
| cpp-lazy | find-variables, options | dependencies, find-variables, options | find-variables, options | find-variables, options |
| cpptrace | options, vendor | none | dependencies, vendor | dependencies, vendor |
| cpr | options | - | dependencies, options | dependencies, options |
| crow | find, options | options | options | options |
| cxxopts | options | none | none | none |
| doctest | options | none | none | none |
| drogon | find, options | fails: error: configuring `trantor` failed | dependencies, options | dependencies, options |
| enet | none | fails: error: building `corpus-enet` failed | none | none |
| entt | find, options | options | options | options |
| flac | find, options | dependencies, options | dependencies, options | dependencies, options |
| ftxui | options | none | none | none |
| hiredis | options | none | none | none |
| libavif | aliases, options | options | options | options |
| libzip | options | dependencies | dependencies | dependencies |
| luv | options, submodules | dependencies, options | dependencies, options | dependencies, options |
| magic-enum | find, options | none | none | none |
| md4c | options | none | none | none |
| minizip | find, options | options | options | options |
| msgpack-c | options | none | none | none |
| msgpack-cxx | options | options | none | none |
| nanobench | options | none | none | none |
| nativefiledialog-extended | find, options, submodules | none | options, submodules | none |
| openal-soft | find, options | fails: error: building `openal-soft` failed | options | options |
| portaudio | options | options | options | options |
| range-v3 | options | options | none | options |
| raylib | options | none | options | none |
| sdl2 | find, options, targets | targets | none | none |
| sdl2_image | find, options | dependencies, options | dependencies, options | dependencies, options |
| sdl2_mixer | find, options | dependencies, options | dependencies, options | dependencies, options |
| sdl2_ttf | find, options | dependencies, options | dependencies, options | dependencies, options |
| sdl3-ttf | find, options | options | dependencies, options | options |
| sdl3_image | options | options | dependencies | none |
| sfml | find, find-variables, options, targets, vendor | dependencies, find-variables, options, targets | fails: error: `sfml` does not export the target `SFML::Window`; it exports SFML::Audio, | dependencies, find-variables, options, targets |
| simpleini | find | none | none | none |
| tidy-html5 | find, options | fails: error: installing `tidy-html5` failed | options | options |
| tl-expected | options | none | none | none |
| tomlplusplus | options | none | none | none |
| trantor | find, options | none | none | none |
| tree-sitter | options | none | none | none |
| unibilium | options | none | none | none |
| uriparser | find, options | options | options | options |
| utf8proc | options | none | none | none |
| xsimd | options | none | none | none |


## (c) Size of the index entries

`python3 tests/corpus/entry_size.py` counts the non-blank, non-comment lines of each entry in `registry/`; a multi-line array or table is as many lines as it takes. "Beyond name, version, source" leaves out `name`, `version`, and `git`, `tag`, `branch` and `rev`, or `url` and `sha256`. "Settings" also leaves out `repositories`, which only names other places the source is published.

| Build | Entries | Lines | Beyond name, version, source | Of those, none | Settings (without `repositories`) | Of those, none |
|---|---:|---|---|---:|---|---:|
| cmake | 124 | 9.5 / 8 / 22 | 4.5 / 3 / 17 | 5 | 4.1 / 2.5 / 17 | 6 |
| sources | 8 | 17.8 / 11.5 / 51 | 13.1 / 7 / 47 | 0 | 12.9 / 6.5 / 46 | 0 |
| commands | 12 | 17.5 / 17 / 24 | 13.2 / 12.5 / 20 | 0 | 13.0 / 12 / 20 | 0 |
| all | 144 | 10.6 / 9.5 / 51 | 5.7 / 5 / 47 | 5 | 5.4 / 4 / 46 | 6 |

Lines are mean / median / max per entry.

| Key | Entries that set it | Lines in all entries |
|---|---:|---:|
| `options` | 111 | 423 |
| `find` | 57 | 57 |
| `repositories` | 31 | 50 |
| `targets` | 22 | 22 |
| `build` | 20 | 20 |
| `commands` | 12 | 137 |
| `sources` | 8 | 89 |
| `aliases` | 5 | 5 |
| `subdir` | 5 | 5 |
| `find-variables` | 4 | 4 |
| `submodules` | 3 | 3 |
| `module-only` | 2 | 2 |
| `vendor` | 2 | 6 |

A typical CMake entry is 3 lines beyond its identity and source, and most of those are options. `sources` and `commands` entries are three times that: they list files or write the build itself.

## (d) Settings needed on one platform only

When this was measured the index had no way to give a CMake entry a setting for one platform: only a `sources` recipe had per-platform tables. It has since: an entry's `[linux]`, `[macos]` and `[windows]` tables hold settings for that system alone ([index.md](../contracts/index.md), "Settings by system"), and the entries of `trantor`, `curl` and `enet` now have one for what follows. Where an entry needed a setting on one system only, these are the exact lines. `tests/corpus/windows-overrides.toml` held the Windows ones; with it, all five libraries worked on Windows (run 50512844069): trantor, drogon, curl, cpr and enet.

**trantor** (and drogon, which needs it). Linux, where trantor builds with `-Werror` under GCC, needs this under `[options]`:

```toml
CMAKE_CXX_FLAGS = "-Wno-error=unused-result"
```

Windows must not have it. With cl it replaces CMake's default flags (`/EHsc` among them) and is not a valid option. trantor works on Windows without it, bare too.

**curl** (and cpr, which needs it). Windows has no OpenSSL, which is a `commands` recipe. Instead of `CURL_USE_OPENSSL = true`, Windows needs these under `[options]`:

```toml
CURL_USE_OPENSSL = false
CURL_USE_SCHANNEL = true
```

**enet**. On Windows its static library needs `ws2_32` and `winmm`, and enet installs no CMake package that would say so. There is no `links` setting for a CMake entry, so the only way to say it is to replace the CMake build with a recipe, which its `[windows]` table does now:

```toml
build = "sources"

[sources]
files = ["*.c"]
include = ["include"]

[sources.windows]
links = ["ws2_32", "winmm"]
```

That recipe also builds on macOS (checked locally), so it could replace the CMake build everywhere. The other systems keep the CMake build.

Several other settings were written for one platform but are harmless on the others, so the entries now hold them for all three:

- Windows only:
  - zlib's `ZLIB_USE_STATIC_LIBS`;
  - sdl3-ttf's `SDLTTF_VENDORED = false` and sdl3_image's `SDLIMAGE_VENDORED = false`, which are on by default only with MSVC;
  - openjpeg's `CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP`;
  - Qt's `FEATURE_sql` and `QT_GENERATE_SBOM`.
- Linux only:
  - lua's `LUA_MATH_LIBRARY`;
  - minizip's `MZ_COMPAT`;
  - openal-soft's `ALSOFT_BACKEND_OSS`;
  - nativefiledialog-extended's Wayland submodule;
  - sfml's `SFML_INSTALL_PKGCONFIG_FILES`.

## (a) Table: with the index entry, per library

| Rank | Library | Build | Windows | Linux x86-64 minimal | macOS |
|---:|---|---|---|---|---|
| 1 | openssl | commands | not on Windows: commands recipe | pass (64s) | pass (78s) |
| 2 | zstd | cmake | pass (21s) | pass (14s) | pass (12s) |
| 3 | curl | cmake | not on Windows: commands recipe | pass (17s) | pass (28s) |
| 4 | sqlite3 | sources | pass (26s) | pass (24s) | pass (19s) |
| 5 | protobuf | cmake | pass (861s) | pass (495s) | pass (498s) |
| 6 | lz4 | cmake | pass (6s) | pass (4s) | pass (6s) |
| 7 | fmt | cmake | pass (9s) | pass (7s) | pass (11s) |
| 8 | nlohmann-json | cmake | pass (31s) | pass (8s) | pass (14s) |
| 9 | libjpeg-turbo | cmake | pass (56s) | pass (17s) | pass (16s) |
| 10 | zlib | cmake | pass (5s) | pass (2s) | pass (5s) |
| 12 | xz | cmake | pass (15s) | pass (7s) | pass (17s) |
| 14 | opencv | cmake | fail (build): error: `opencv` installs no CMake package | pass (805s) | pass (539s) |
| 15 | expat | cmake | pass (15s) | pass (6s) | pass (11s) |
| 16 | libpng | cmake | pass (22s) | pass (5s) | pass (9s) |
| 17 | freetype | cmake | pass (8s) | pass (9s) | pass (10s) |
| 18 | spdlog | cmake | pass (13s) | pass (10s) | pass (11s) |
| 19 | libuv | cmake | pass (17s) | pass (5s) | pass (8s) |
| 20 | abseil | cmake | pass (121s) | pass (52s) | pass (153s) |
| 21 | boost | cmake | pass (454s) | pass (238s) | pass (241s) |
| 22 | brotli | cmake | pass (17s) | pass (12s) | pass (11s) |
| 23 | bzip2 | sources | pass (6s) | pass (2s) | pass (4s) |
| 24 | sdl3 | cmake | pass (31s) | pass (36s) | pass (58s) |
| 26 | libxml2 | cmake | pass (12s) | pass (11s) | pass (10s) |
| 27 | pcre2 | cmake | pass (14s) | pass (7s) | pass (10s) |
| 29 | libtiff | cmake | pass (13s) | pass (6s) | pass (11s) |
| 31 | libwebp | cmake | pass (15s) | pass (9s) | pass (11s) |
| 32 | rapidjson | cmake | pass (8s) | pass (2s) | pass (5s) |
| 34 | harfbuzz | cmake | pass (126s) | pass (149s) | pass (124s) |
| 35 | stb | sources | pass (7s) | pass (2s) | pass (4s) |
| 37 | glfw | cmake | pass (7s) | pass (4s) | pass (7s) |
| 38 | qt | cmake | pass (1608s) | pass (1253s) | pass (928s) |
| 39 | grpc | cmake | pass (2574s) | pass (2243s) | pass (2102s) |
| 40 | imgui | sources | pass (8s) | pass (9s) | pass (8s) |
| 41 | onetbb | cmake | pass (32s) | pass (21s) | pass (19s) |
| 42 | flatbuffers | cmake | pass (34s) | pass (15s) | pass (16s) |
| 43 | openjpeg | cmake | pass (27s) | pass (11s) | pass (18s) |
| 44 | snappy | cmake | pass (28s) | pass (4s) | pass (7s) |
| 46 | googletest | cmake | pass (20s) | pass (14s) | pass (14s) |
| 47 | lcms2 | cmake | pass (9s) | pass (4s) | pass (6s) |
| 48 | libsodium | commands | not on Windows: commands recipe | pass (16s) | pass (36s) |
| 49 | libevent | cmake | pass (39s) | pass (11s) | pass (30s) |
| 50 | mbedtls | cmake | pass (31s) | pass (10s) | pass (16s) |
| 51 | openexr | cmake | pass (99s) | pass (85s) | pass (63s) |
| 52 | asio | sources | pass (13s) | pass (4s) | pass (5s) |
| 53 | eigen | cmake | pass (9s) | pass (3s) | pass (6s) |
| 55 | opus | cmake | pass (18s) | pass (7s) | pass (13s) |
| 56 | zeromq | cmake | pass (20s) | pass (26s) | pass (37s) |
| 57 | pugixml | cmake | pass (7s) | pass (6s) | pass (6s) |
| 59 | pybind11 | cmake | fail (build): error: `pybind11` installs no usable CMake package: pybind11: CMake Error at C:/mc/mud-corpus-2uvd62kj/mud-... | fail (build): error: `pybind11` installs no usable CMake package: pybind11: CMake Error at /tmp/tmp.RxBO9x0sBE/mud-corpus... | fail (build): error: `pybind11` installs no usable CMake package: pybind11: the store's copy of pybind11 does not provide... |
| 60 | glog | cmake | pass (15s) | pass (10s) | pass (11s) |
| 61 | tinyxml2 | cmake | pass (6s) | pass (2s) | pass (4s) |
| 62 | xxhash | cmake | pass (5s) | pass (2s) | pass (4s) |
| 63 | hdf5 | cmake | pass (82s) | pass (60s) | pass (60s) |
| 64 | yaml-cpp | cmake | pass (24s) | pass (12s) | pass (14s) |
| 66 | ncurses | commands | not on Windows: commands recipe | pass (22s) | pass (35s) |
| 67 | cpp-httplib | cmake | pass (13s) | pass (7s) | pass (10s) |
| 68 | fftw3 | cmake | pass (23s) | pass (13s) | pass (22s) |
| 70 | libogg | cmake | pass (13s) | pass (2s) | pass (7s) |
| 71 | jsoncpp | cmake | pass (9s) | pass (8s) | pass (11s) |
| 72 | libvorbis | cmake | pass (19s) | pass (6s) | pass (11s) |
| 74 | re2 | cmake | pass (43s) | pass (67s) | pass (133s) |
| 75 | assimp | cmake | pass (109s) | fail (build): error: `assimp` picked up -loptimized;/tmp/tmp.o0P4SlhAtI/mud-corpus-k1t_rhho/mud-home/store/zlib-e2804155c... | pass (120s) |
| 76 | glm | cmake | pass (7s) | pass (5s) | pass (7s) |
| 77 | lua | sources | pass (6s) | pass (6s) | pass (6s) |
| 78 | ms-gsl | cmake | pass (6s) | pass (5s) | pass (10s) |
| 79 | c-ares | cmake | pass (57s) | pass (10s) | pass (30s) |
| 80 | libdeflate | cmake | pass (24s) | pass (4s) | pass (7s) |
| 81 | mimalloc | cmake | pass (29s) | pass (8s) | pass (6s) |
| 83 | folly | cmake | pass (451s) | pass (280s) | pass (986s) |
| 84 | nghttp2 | cmake | pass (12s) | pass (5s) | pass (11s) |
| 85 | libsndfile | cmake | pass (26s) | pass (11s) | pass (15s) |
| 86 | json-c | cmake | pass (15s) | pass (4s) | pass (11s) |
| 87 | gflags | cmake | pass (11s) | pass (5s) | pass (7s) |
| 88 | tesseract | cmake | pass (69s) | pass (101s) | pass (94s) |
| 90 | catch2 | cmake | fail (build): error: installing `catch2` failed | pass (30s) | pass (33s) |
| 91 | arrow | cmake | pass (704s) | pass (310s) | pass (187s) |
| 92 | simdjson | cmake | pass (12s) | pass (31s) | pass (14s) |
| 94 | imath | cmake | pass (7s) | pass (1s) | pass (1s) |
| 96 | fast-float | cmake | pass (8s) | pass (2s) | pass (3s) |
| 99 | leptonica | cmake | pass (18s) | pass (17s) | pass (17s) |
| 101 | ada | cmake | pass (9s) | pass (16s) | pass (12s) |
| 102 | argon2 | sources | pass (7s) | pass (1s) | pass (2s) |
| 103 | argparse | cmake | pass (7s) | pass (3s) | pass (6s) |
| 104 | base64 | cmake | pass (5s) | pass (2s) | pass (3s) |
| 105 | benchmark | cmake | pass (16s) | pass (14s) | pass (21s) |
| 106 | box2d | cmake | pass (7s) | pass (7s) | pass (5s) |
| 107 | bullet3 | cmake | fail (build): error: the CMake package of `bullet3` defines no target (Bullet) | pass (49s) | pass (36s) |
| 108 | capstone | cmake | pass (14s) | pass (12s) | pass (9s) |
| 109 | cereal | cmake | pass (5s) | pass (2s) | pass (3s) |
| 110 | check | commands | not on Windows: commands recipe | pass (7s) | pass (17s) |
| 111 | cjson | cmake | pass (8s) | pass (2s) | pass (3s) |
| 112 | cli11 | cmake | pass (7s) | pass (4s) | pass (7s) |
| 113 | cpp-lazy | cmake | pass (7s) | pass (7s) | pass (12s) |
| 114 | cpptrace | cmake | pass (23s) | pass (33s) | pass (27s) |
| 115 | cpr | cmake | not on Windows: commands recipe | pass (86s) | pass (89s) |
| 116 | crow | cmake | pass (351s) | pass (277s) | pass (257s) |
| 117 | cxxopts | cmake | pass (14s) | pass (4s) | pass (4s) |
| 118 | doctest | cmake | pass (7s) | pass (6s) | pass (5s) |
| 119 | drogon | cmake | fail (build): error: configuring `trantor` failed | pass (113s) | pass (129s) |
| 120 | enet | cmake | fail (build): error: building `corpus-enet` failed | pass (2s) | pass (5s) |
| 121 | entt | cmake | pass (8s) | pass (3s) | pass (6s) |
| 122 | flac | cmake | pass (27s) | pass (6s) | pass (13s) |
| 123 | ftxui | cmake | pass (47s) | pass (32s) | pass (28s) |
| 124 | hiredis | cmake | pass (6s) | pass (3s) | pass (6s) |
| 125 | hwloc | commands | not on Windows: commands recipe | pass (14s) | pass (32s) |
| 126 | inih | sources | pass (11s) | pass (2s) | pass (3s) |
| 127 | libavif | cmake | pass (7s) | pass (4s) | pass (8s) |
| 128 | libexif | commands | not on Windows: commands recipe | pass (4s) | pass (14s) |
| 129 | libgpg-error | commands | not on Windows: commands recipe | pass (12s) | pass (38s) |
| 130 | libsixel | commands | not on Windows: commands recipe | pass (6s) | pass (9s) |
| 131 | libzip | cmake | pass (62s) | pass (9s) | pass (22s) |
| 132 | lpeg | commands | not on Windows: commands recipe | pass (6s) | pass (11s) |
| 133 | luafilesystem | commands | not on Windows: commands recipe | pass (6s) | pass (8s) |
| 134 | luajit | commands | not on Windows: commands recipe | pass (7s) | pass (6s) |
| 135 | luv | cmake | pass (38s) | pass (8s) | pass (14s) |
| 136 | magic-enum | cmake | pass (7s) | pass (1s) | pass (4s) |
| 137 | md4c | cmake | pass (5s) | pass (3s) | pass (5s) |
| 138 | minizip | cmake | pass (11s) | pass (3s) | pass (8s) |
| 139 | msgpack-c | cmake | pass (6s) | pass (1s) | pass (2s) |
| 140 | msgpack-cxx | cmake | pass (32s) | pass (2s) | pass (12s) |
| 141 | nanobench | cmake | pass (7s) | pass (7s) | pass (6s) |
| 142 | nativefiledialog-extended | cmake | pass (8s) | pass (4s) | pass (7s) |
| 143 | openal-soft | cmake | fail (build): error: building `openal-soft` failed | pass (84s) | pass (73s) |
| 144 | portaudio | cmake | pass (6s) | pass (2s) | pass (4s) |
| 145 | range-v3 | cmake | pass (12s) | pass (4s) | pass (7s) |
| 146 | raylib | cmake | pass (11s) | pass (17s) | pass (18s) |
| 147 | sdl2 | cmake | pass (44s) | pass (32s) | pass (32s) |
| 148 | sdl2_image | cmake | pass (68s) | pass (38s) | pass (53s) |
| 149 | sdl2_mixer | cmake | pass (37s) | pass (38s) | pass (49s) |
| 150 | sdl2_ttf | cmake | pass (60s) | pass (44s) | pass (44s) |
| 151 | sdl3-ttf | cmake | pass (40s) | pass (56s) | pass (69s) |
| 152 | sdl3_image | cmake | pass (45s) | pass (47s) | pass (56s) |
| 153 | sfml | cmake | pass (68s) | fail (build): error: `sfml` does not export the target `SFML::Window`; it exports SFML::Audio, SFML::System | pass (89s) |
| 154 | simpleini | cmake | pass (6s) | pass (2s) | pass (4s) |
| 155 | tidy-html5 | cmake | fail (build): error: installing `tidy-html5` failed | pass (5s) | pass (6s) |
| 156 | tl-expected | cmake | pass (6s) | pass (1s) | pass (2s) |
| 157 | tomlplusplus | cmake | pass (6s) | pass (3s) | pass (6s) |
| 158 | trantor | cmake | fail (build): error: configuring `trantor` failed | pass (0s) | pass (1s) |
| 159 | tre | commands | not on Windows: commands recipe | pass (4s) | pass (9s) |
| 160 | tree-sitter | cmake | pass (7s) | pass (3s) | pass (6s) |
| 161 | unibilium | cmake | pass (7s) | pass (1s) | pass (4s) |
| 162 | uriparser | cmake | pass (8s) | pass (3s) | pass (5s) |
| 163 | utf8proc | cmake | pass (5s) | pass (2s) | pass (2s) |
| 164 | xsimd | cmake | pass (7s) | pass (2s) | pass (3s) |


## (e) Bare, with trimming

Trimming ([interception.md](../contracts/interception.md), "Trimming") switches off each dependency's own tests, examples, benchmarks, docs, fuzzers and tools after its first configure pass. The bare measurement of part (b) again, with the same libraries and the same way of counting, on branch `quiet-defaults`: run [50527236650](https://github.com/flicksell/mudskipper/actions/runs/50527236650) (`select = with-consumer`, `mode = bare`, `platforms = minimal,macos,windows`, `shards = 10`).

| Outcome | Windows | Linux x86-64 minimal | macOS |
|---|---:|---:|---:|
| No settings needed | 51 → **59** | 53 → **64** | 56 → **65** |
| One line: a target or a find name | 8 → 10 | 10 → 10 | 10 → 10 |
| Options needed (with a target or find name at most) | 33 → **23** | 31 → **22** | 31 → **22** |
| Does not work without more | 23 → 23 | 23 → 21 | 20 → 20 |
| … other settings of its own | 4 → 5 | 5 → 5 | 4 → 4 |
| … its dependencies' entries | 12 → 11 | 15 → 13 | 15 → 15 |
| … fails even with its entry | 7 → 7 | 3 → 3 | 1 → 1 |
| Tried | 115 | 117 | 117 |

No library moved to a worse row on any system, and the libraries that fail even with their entry are the same.

Moved:

- Windows: benchmark, box2d, fmt, ms-gsl, msgpack-cxx, range-v3, snappy and uriparser now need nothing; nlohmann-json and pcre2 only a target; cpp-lazy no longer needs its dependencies' entries.
- Linux: benchmark, box2d, ms-gsl, rapidjson, raylib, sdl3, snappy, tesseract and uriparser now need nothing, and so do sdl3-ttf and sdl3_image, which needed their dependencies' entries (SDL3's tests).
- macOS: benchmark, box2d, ms-gsl, range-v3, rapidjson, sdl3-ttf, snappy, tesseract and uriparser now need nothing.
- In the same row, flac (everywhere) and sdl2_ttf (Linux, macOS) no longer need options of their own once their dependencies have their entries.

What the "options needed" row still holds, on Linux (22): a library-specific switch for its shared build in 12 (`ZLIB_BUILD_SHARED`, `LIBDEFLATE_BUILD_SHARED_LIB`, `MI_BUILD_SHARED`, zstd, libuv, c-ares, lcms2, libjpeg-turbo, portaudio, zeromq, tidy-html5, and eigen's BLAS), OpenSSL behind a feature in 2 (libevent, nghttp2), and one each of a build error (bullet3, cereal), an install switch (entt's `ENTT_INSTALL`), a missing codec (libavif) and a header from the machine (openal-soft). Windows is similar, with 9 shared-build switches.

Of the 414 `options` lines of the CMake entries in `registry/`, 198 (in 94 entries) are what the rule itself would pass: the same option at the same value. For 118 of them the library's default is on (or on when it is the top-level project), so trimming is what makes them redundant; 58 were already the default, and for 22 the default is set through a macro or the library is one of the slow ones not fetched for this count. They were left in the index during that measurement and removed in part (f).

## (f) Index entries after removing redundant options

With the index grown to 187 entries (146 CMake, 15 `sources`, 26 `commands`), every option in `registry/*.toml` matched by `mud::deps::trim_value` at the same boolean value (232 options in 112 entries) was checked against the library's own `CMakeLists.txt` and included `.cmake` files at the pinned revision.

- **224 options removed** across **110 entries**, dropping **180 non-blank TOML lines** (including **34** `[options]` tables or inline `options = { ... }` lines that became empty).
- **8 matching options kept** across **5 entries** because trimming does not reach them:
  - `assimp` (`ASSIMP_BUILD_ASSIMP_TOOLS`) and `expat` (`EXPAT_BUILD_TOOLS`): both end in `TOOLS` and their helpstrings contain `"library"`, which matches the `librar` tool guard.
  - `cpptrace` (`CPPTRACE_BUILD_BENCHMARKING`, `CPPTRACE_BUILD_TESTING`, `CPPTRACE_BUILD_TOOLS`) and `physfs` (`PHYSFS_BUILD_TEST`): marked advanced via `mark_as_advanced` (and two of `cpptrace`'s options also have empty helpstrings).
  - `cunit` (`CUNIT_DISABLE_EXAMPLES`, `CUNIT_DISABLE_TESTS`): declared as `CACHE INTERNAL`, not `BOOL`.

`python3 tests/corpus/entry_size.py` before (`integration`) and after (`index-slim`):

| Build | Entries | Lines (mean / median / max) | Beyond name, version, source | Of those, none | Settings (without `repositories`) | Of those, none |
|---|---:|---|---|---:|---|---:|
| cmake | 146 | 9.6 / 8 / 26 → **8.4 / 7 / 22** | 4.6 / 3 / 21 → **3.4 / 2 / 17** | 4 → **18** | 4.3 / 3 / 21 → **3.1 / 2 / 17** | 4 → **21** |
| sources | 15 | 17.5 / 12 / 51 | 12.7 / 7 / 47 | 0 | 12.5 / 7 / 46 | 0 |
| commands | 26 | 18.7 / 18 / 28 | 14.3 / 13 / 24 | 0 | 13.7 / 12.5 / 20 | 0 |
| all | 187 | 11.5 / 10 / 51 → **10.5 / 8 / 51** | 6.6 / 5 / 47 → **5.7 / 3 / 47** | 4 → **18** | 6.3 / 5 / 46 → **5.3 / 3 / 46** | 4 → **21** |

Entries setting `options` fell from **132 to 98**, and lines belonging to `options` from **485 to 305**.

Verified with `.github/workflows/corpus.yml` (`mode = default`, `platforms = minimal,macos,windows`) on all 110 changed entries:

- [50659725493](https://github.com/flicksell/mudskipper/actions/runs/50659725493): all 110 changed entries on branch `index-slim` (10 shards per system).
- [50670628987](https://github.com/flicksell/mudskipper/actions/runs/50670628987): baseline run on `integration` for the 8 entries that did not pass on at least one system (`arrow`, `crow`, `libjpeg-turbo`, `opencv`, `pcre2`, `qt`, `sdl2_image`, `tesseract`).
- [50672833014](https://github.com/flicksell/mudskipper/actions/runs/50672833014): `arrow` and `crow` on `index-slim` after merging `integration` (which fixed `FindBoost` under `CMP0167`), passing on all three systems.

No changed entry regressed on any system; every remaining failure matched the baseline on `integration` identically (`pybind11` on all systems, `openal-soft` and `opencv` on Windows, and the pre-existing nested-cache `/usr/local` `CMAKE_INSTALL_PREFIX` check failure on Linux/macOS).

## (g) What many entries repeated, taught to mud

The index had grown to 381 entries (271 CMake, 73 `sources`, 37 `commands`). Every entry was read, and what it says was compared with what the library's own files say at the pinned revision.

| Lines per entry | Before | Now |
|---|---:|---:|
| Median | 8 | 7 |
| 90th percentile | 17 | 12 |
| Longest | 51 | 41 |
| All entries | 3743 | 3129 |

| Key | Entries before | Entries now | Lines before | Lines now |
|---|---:|---:|---:|---:|
| `options` | 143 | 88 | 383 | 194 |
| `find` | 136 | 95 | 154 | 113 |
| `targets` | 68 | 35 | 75 | 42 |
| `sources` | 73 | 75 | 387 | 236 |
| `commands` | 37 | 30 | 416 | 221 |
| `windows` | 34 | 32 | 177 | 172 |

The 389 options set before, those of the system tables included, said:

| What | Entries | Options |
|---|---:|---:|
| A shared build off, or a static one on | 52 | 69 |
| Tools off | 19 | 27 |
| Its dependencies from outside and not its own copies | 18 | 27 |
| Tests off | 15 | 16 |
| Installing on | 15 | 16 |
| Packaging off | 11 | 11 |
| Examples off | 8 | 8 |
| Docs off | 5 | 5 |
| ccache off | 4 | 5 |
| Benchmarks off | 3 | 4 |
| `-Werror` off | 3 | 3 |
| Fuzzers off | 1 | 1 |
| Compiler flags | 4 | 5 |
| A feature of the library's | 86 | 192 |

Of the 136 entries with `find`, 41 named only their own name in another case for a config file that states it. Of the 68 with `targets`, 33 named the one that carries the library's name. 34 entries have a `[windows]` table, 20 of them with a recipe of its own and 14 with settings; 3 have a `[linux]` and 2 a `[macos]` table.

### The rules

| Rule | Entries it made shorter |
|---|---:|
| Trimming switches off the shared build, `-Werror`, ccache and CPack ([interception.md](../contracts/interception.md), "Trimming") | 45 |
| A default target is found by its spelling ("Default targets", rule 4) | 33 |
| A `sources` recipe has a default `include`, and links `m`, `pthread` and `dl` on Linux ([backends.md](../contracts/backends.md)) | 49 |
| `build = "autotools"` and `build = "meson"`, with `args` for what differs ([backends.md](../contracts/backends.md)) | 27 |
| No rule: options that were never needed | 56 |
| No rule: `find` in another case | 41 |

`args` in the `commands` table is the one new key. It stands for the configure, build and install lines of 27 entries. `commands` recipes also get the include folders of their `deps` in `CPPFLAGS`, and on macOS the SDK in `SDKROOT`, which the recipes of libgcrypt, libgpg-error, ncurses, readline, glib and luajit worked around with a shell script each.

### Before and after

Three entries in full, one of each kind.

**physfs**, a CMake library (11 lines before, 6 now). Before:

```toml
name = "physfs"
version = "3.2.0"

git = "https://github.com/icculus/physfs"
tag = "release-3.2.0"
rev = "eb3383b532c5f74bfeb42ec306ba2cf80eed988c"

find = ["PhysFS"]
targets = ["PhysFS::PhysFS-static"]

[options]
PHYSFS_BUILD_SHARED = false
PHYSFS_BUILD_STATIC = true
PHYSFS_BUILD_TEST = false
```

Now:

```toml
name = "physfs"
version = "3.2.0"

git = "https://github.com/icculus/physfs"
tag = "release-3.2.0"
rev = "eb3383b532c5f74bfeb42ec306ba2cf80eed988c"

options = { PHYSFS_BUILD_TEST = false }
```

**argon2**, a `sources` recipe (19 lines before, 8 now). Before:

```toml
name = "argon2"
version = "20190702"

git = "https://github.com/P-H-C/phc-winner-argon2"
tag = "20190702"
rev = "62358ba2123abd17fccf2a108a301d4b52c01a7c"

build = "sources"

[sources]
files = [
  "src/argon2.c",
  "src/blake2/blake2b.c",
  "src/core.c",
  "src/encoding.c",
  "src/ref.c",
  "src/thread.c",
]
include = ["include"]
headers = ["include/argon2.h"]

[sources.linux]
links = ["pthread"]
```

Now:

```toml
name = "argon2"
version = "20190702"

git = "https://github.com/P-H-C/phc-winner-argon2"
tag = "20190702"
rev = "62358ba2123abd17fccf2a108a301d4b52c01a7c"

build = "sources"

[sources]
files = ["src/argon2.c", "src/blake2/*.c", "src/core.c", "src/encoding.c", "src/ref.c", "src/thread.c"]
```

**libmagic**, a configure script, with `build = "autotools"` and `args` (18 lines before, 12 now). Before:

```toml
name = "libmagic"
version = "5.48"

url = "https://fossies.org/linux/misc/file-5.48.tar.gz"
sha256 = "ed14656883b23a364b4057c05595d93252da9bc473d30106519519d0da141283"

repositories = ["https://github.com/file/file"]

# Not on Windows: no build for Visual C++.
systems = ["linux", "macos"]

find = ["Magic"]

build = "commands"

[commands]
tools = ["sh", "make"]
configure = [[
  "sh", "{source}/configure", "--prefix={prefix}",
  "--disable-shared", "--enable-static", "--with-pic",
  "--disable-dependency-tracking", "--disable-zlib", "--disable-bzlib",
  "--disable-xzlib", "--disable-zstdlib", "--disable-lzlib",
]]
build = [["make", "-j{jobs}"]]
install = [["make", "install", "DESTDIR={destdir}"]]
```

Now:

```toml
name = "libmagic"
version = "5.48"

url = "https://fossies.org/linux/misc/file-5.48.tar.gz"
sha256 = "ed14656883b23a364b4057c05595d93252da9bc473d30106519519d0da141283"

repositories = ["https://github.com/file/file"]

# Not on Windows: no build for Visual C++.
systems = ["linux", "macos"]

find = ["Magic"]

build = "autotools"

[commands]
args = [
  "--disable-zlib", "--disable-bzlib", "--disable-xzlib", "--disable-zstdlib", "--disable-lzlib",
]
```

A library that needs nothing beyond the usual commands says `build = "autotools"` and no more: libexif went from 16 lines to 6 so.

### The longest thirty

| Library | Before | Now | What is left |
|---|---:|---:|---|
| lua | 51 | 19 | Its files, without its two programs, and a definition for each Unix |
| basis_universal | 46 | 16 | Its files: upstream builds them into a program only |
| cairo | 39 | 29 | Five dependencies and the features to turn on; on Windows a `.pc` file that libpng lacks there |
| libpq | 37 | 41 | PostgreSQL has no build of its client library alone: five `make` steps, and its archives merged into one, OpenSSL's with them (42 lines when that came, between the two counts) |
| glib | 35 | 30 | On macOS and Windows its `.pc` file has to name the package of its libintl |
| libmicrohttpd | 33 | 25 | On Windows the file list of its own Visual Studio project |
| fontconfig | 32 | 22 | Its build without its programs and tests: which folders to build and install; a second build for Windows |
| icu | 30 | 27 | On Windows a build with `cl`: its own needs Cygwin or MSBuild |
| hwloc | 28 | 21 | The devices it would look for, and linker flags of macOS that its `.pc` file leaves out |
| spirv-tools | 26 | 26 | Its CMake build always installs a shared library: the static ones are built by name |
| ffmpeg | 25 | 24 | A configure script of its own kind, and its six targets |
| libusb | 25 | 16 | On Windows the file list of its own Visual Studio project |
| openssl | 25 | 25 | A real choice: what OpenSSL is built with, on Unix and on Windows |
| tre | 25 | 18 | Its `.pc` file holds the flags of the build, which are taken out; a build with `cl` for Windows |
| check | 24 | 15 | On Windows its CMake build makes a DLL too: one target is built and copied |
| mariadb-connector-c | 24 | 24 | Its CMake build always makes a shared library, and its plugins are built in one by one |
| libepoxy | 23 | 18 | A definition that Visual C++ needs in its headers, written before and after the build |
| luajit | 23 | 23 | Its Makefile builds in the source folder and takes the compiler and flags by names of its own |
| bullet3 | 22 | 21 | On Windows it installs no package: its folders are compiled by `mud` |
| bzip2 | 21 | 11 | CMake's own FindBZip2 answers for it, which three lines say |
| grpc | 21 | 15 | Where each of six dependencies comes from, and two submodules |
| libsixel | 21 | 9 | Nothing but the two programs it leaves out |
| lpeg | 21 | 10 | Nothing but its files |
| luafilesystem | 21 | 11 | Nothing but its file |
| joltphysics | 20 | 19 | Options that are on for its own samples and that change its headers or need a graphics SDK |
| libffi | 20 | 13 | On Windows a build with `cl` and `ml64`: its own needs a shell |
| libsodium | 20 | 12 | On Windows what its own Visual Studio project does |
| proxy-libintl | 20 | 20 | glib looks for the library file `intl` and the module `proxy-libintl`, which a `sources` recipe cannot give |
| argon2 | 19 | 8 | Its files: the others are programs and a second implementation |
| libtermkey | 19 | 19 | Projects look for `termkey`, which a `sources` recipe of this name cannot give; its Makefile needs GNU libtool |

Lines, not only words: lua and basis_universal name their files by patterns now, but argon2, bzip2 and soloud, and a few lists of arguments, are partly shorter because a list is written several to a line. Without lua and basis_universal the longest entry before had 39 lines.

lpeg no longer installs its `re.lua` on Linux and macOS, as it did not on Windows: a `sources` recipe installs headers only.

### By build

Before:

| Build | Entries | Lines | Beyond name, version, source | Of those, none | Settings (without `repositories`) | Of those, none |
|---|---:|---|---|---:|---|---:|
| cmake | 271 | 7.7 / 7 / 11 / 22 | 2.8 / 2 / 6 / 17 | 55 | 2.5 / 2 / 6 / 17 | 58 |
| sources | 73 | 11.5 / 10 / 14 / 51 | 6.8 / 5 / 9 / 47 | 0 | 6.7 / 5 / 9 / 46 | 0 |
| commands | 37 | 22.0 / 21 / 33 / 39 | 17.8 / 16 / 29 / 34 | 0 | 17.1 / 15 / 27 / 34 | 0 |
| all | 381 | 9.8 / 8 / 17 / 51 | 5.0 / 3 / 12 / 47 | 55 | 4.7 / 3 / 12 / 46 | 58 |

Now:

| Build | Entries | Lines | Beyond name, version, source | Of those, none | Settings (without `repositories`) | Of those, none |
|---|---:|---|---|---:|---|---:|
| cmake | 271 | 6.8 / 6 / 10 / 21 | 1.9 / 1 / 5 / 16 | 91 | 1.6 / 1 / 4 / 16 | 99 |
| sources | 75 | 9.3 / 9 / 12 / 19 | 4.6 / 4 / 7 / 15 | 0 | 4.5 / 4 / 6 / 14 | 0 |
| autotools | 22 | 14.5 / 12 / 25 / 41 | 10.5 / 8 / 21 / 37 | 0 | 9.8 / 7 / 20 / 33 | 0 |
| meson | 5 | 19.4 / 18 / 30 / 30 | 14.6 / 13 / 26 / 26 | 0 | 13.8 / 13 / 24 / 24 | 0 |
| commands | 8 | 22.0 / 23.5 / 26 / 26 | 17.5 / 19 / 21 / 21 | 0 | 17.0 / 18 / 21 / 21 | 0 |
| all | 381 | 8.2 / 7 / 12 / 41 | 3.4 / 2 / 8 / 37 | 91 | 3.1 / 2 / 7 / 33 | 99 |

Lines are mean / median / 90th percentile / max per entry.

### Found and not done

- Five entries (hdf5, openjpeg, fluidsynth, mongo-c-driver, mongo-cxx-driver) guard against CMake's `InstallRequiredSystemLibraries`, which installs Visual C++'s DLLs. `CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP=ON` for every dependency would do; it serves fewer than ten entries.
- About 30 `find` names are the package's name without `lib`, or with other separators (`libogg` and `Ogg`, `magic-enum` and `magic_enum`). The name map could imply them; the hook would have to do the same.
- spirv-tools and mariadb-connector-c have CMake builds that always make a shared library too. An entry cannot say which targets of a CMake build are wanted, so both are `commands` recipes.
- A `sources` recipe cannot give its library file another name or write a `.pc` file for one library: libtermkey and proxy-libintl are looked for as `termkey` and `intl`.
- A part of a `sources` recipe for one system cannot have `deps`: usockets says its recipe twice, for libuv on Windows.

### Runs

Library Corpus runs on branch `small-recipes`, `ubuntu:24.04`, `windows-latest` and `macos-15`. A later run's result replaces an earlier one's; every entry changed passed in its last run on every system it is built on, except as said below.

- Recipes: [51679023573](https://github.com/flicksell/mudskipper/actions/runs/51679023573) (Linux, Windows), [51679039163](https://github.com/flicksell/mudskipper/actions/runs/51679039163) (macOS).
- `sources`: [51682558850](https://github.com/flicksell/mudskipper/actions/runs/51682558850), [51682572404](https://github.com/flicksell/mudskipper/actions/runs/51682572404) (Linux, Windows), [51803399342](https://github.com/flicksell/mudskipper/actions/runs/51803399342) (macOS, with the recipes rewritten since).
- CMake: [51686703342](https://github.com/flicksell/mudskipper/actions/runs/51686703342), [51686728011](https://github.com/flicksell/mudskipper/actions/runs/51686728011), [51803361633](https://github.com/flicksell/mudskipper/actions/runs/51803361633), [51803374598](https://github.com/flicksell/mudskipper/actions/runs/51803374598), [51807506869](https://github.com/flicksell/mudskipper/actions/runs/51807506869), [51807629819](https://github.com/flicksell/mudskipper/actions/runs/51807629819) (Linux, Windows), [51823825266](https://github.com/flicksell/mudskipper/actions/runs/51823825266), [51823838287](https://github.com/flicksell/mudskipper/actions/runs/51823838287) (macOS).
- The large ones: [51808961776](https://github.com/flicksell/mudskipper/actions/runs/51808961776), [51824117874](https://github.com/flicksell/mudskipper/actions/runs/51824117874), [51825167465](https://github.com/flicksell/mudskipper/actions/runs/51825167465) (Linux, Windows), [51833144355](https://github.com/flicksell/mudskipper/actions/runs/51833144355) (macOS).
- Qt: [51825153866](https://github.com/flicksell/mudskipper/actions/runs/51825153866) (Linux), [51808975867](https://github.com/flicksell/mudskipper/actions/runs/51808975867), [51832970326](https://github.com/flicksell/mudskipper/actions/runs/51832970326) (Windows), [51839711266](https://github.com/flicksell/mudskipper/actions/runs/51839711266) (macOS).

libpq was built again after it came with OpenSSL, with curl: [51850888348](https://github.com/flicksell/mudskipper/actions/runs/51850888348) (Linux, Windows), [51850903371](https://github.com/flicksell/mudskipper/actions/runs/51850903371) (macOS).

A program that links libpq, which holds OpenSSL's objects, and OpenSSL itself: [51934616796](https://github.com/flicksell/mudskipper/actions/runs/51934616796) (Linux, Windows), [51936453690](https://github.com/flicksell/mudskipper/actions/runs/51936453690) (macOS). It links and runs on all three.

qttools, once `main` had repaired what its example program needs: [51934640286](https://github.com/flicksell/mudskipper/actions/runs/51934640286) (Linux, Windows); on macOS in the Qt run above.

Failing as before: cairo and jemalloc on macOS, and qtdeclarative on Windows, whose build fills the runner's disk (qtgraphs, which is built on it, passes there).
