# Dependency interception: spike report

Status: spike, 18 December 2026. The code beside this file is throwaway.

## What this is

`docs/contracts/interception.md` describes how `mud` makes a CMake library work from a git URL with no recipe: a CMake *dependency provider* (the "hook") watches the library's `find_package` and `FetchContent` calls during configure, `mud` builds what is missing into a per-user store, and every lookup is answered from that store or refused. The draft had never been run. This spike ran it against 35 real libraries (40 configurations) with throwaway code, to find out what holds, what breaks and what is missing.

**The short version**

- The draft's way of saying "not found" (`CMAKE_DISABLE_FIND_PACKAGE_<Name>`, set from inside the provider) **does not work at all**. The lookup in progress carries on into CMake's built-in search and finds the machine's copy. A stub config file in `CMAKE_FIND_PACKAGE_REDIRECTS_DIR` works in every mode tested. Everything else in this report was run with the stub.
- With that fixed and six further changes to `mud` itself (none of them per-library), **25 of 35 libraries work end to end with no recipe**; 4 of those 25 link a shared library the dependency built although `BUILD_SHARED_LIBS=OFF` was passed, so **21 of 35 work as promised** (static, right target). The other 10 need a recipe field: an option (5), `targets` (4), a source subdirectory (1), a find-time variable (1); one needs two.
- With those recipe fields, **35 of 35 libraries (40 of 40 configurations) work**, in a clean run from an empty store.
- Nothing leaked from Homebrew or `/usr/local` in any sweep. That is the stub's doing, not the leak check's: the leak check as drafted produced 7 hits, all false, and cannot see three kinds of real leak.

## What was run

| | |
|---|---|
| Machine | macOS (Darwin 27.2), arm64, 10 cores |
| CMake | 4.1.2 (Homebrew). `mud`'s own pinned CMake was not used |
| Ninja | 1.13.1 |
| Compiler | Apple clang 21.0.0, from `xcrun --find clang`; Command Line Tools SDK `MacOSX27.3.sdk` |
| Machine state that could leak | Homebrew with about 250 formulae, including zlib, libpng, jpeg-turbo, freetype, curl, brotli, zstd, openssl, abseil, protobuf, re2, boost, fmt, ogg/vorbis/flac/opus, sdl2; a Vulkan SDK in `/usr/local`; `/Library/Frameworks/Python.framework`; `~/vcpkg` on `PATH` |
| Build settings | `Release`, C++20 default, static (`BUILD_SHARED_LIBS=OFF`), `BUILD_TESTING=OFF`, deployment target 15.0 |

Differences from the contracts that matter when reading the numbers: `Release` instead of `RelWithDebInfo`; C++20 instead of the root project's standard; sources fetched by tag archive, not pinned to a commit; no locking; `BUILD_TESTING=OFF` is passed although no contract says so.

### Files

| File | What it is |
|---|---|
| `mud-hook.cmake` | The hook. Reads `mud-known.cmake` and `mud-policy.cmake`, writes `mud-requests.json` |
| `mudspike.py` | The driver: discovery loop, toolchain file, fetch, configure / build / install / rename, leak check, probe, default-target rule, test program |
| `libs.py` | The library table. Every field beyond the URL and tag is a finding |
| `tests/q2` | Ways a provider can answer "not found" |
| `tests/q3` | Ways to answer from one store directory |
| `tests/q4` | 31 libraries taken through `FetchContent`, and the target names a consumer then uses |
| `tests/q5` | What the search restrictions stop and do not stop |
| `tests/pkgconfig`, `tests/populate` | The pkg-config route; downloads that bypass the provider |

### How to run it

```sh
export MUD_SPIKE_WORK=/some/scratch/dir          # must be outside the repository
python3 spikes/interception/mudspike.py run --all                 # everything, with recipe fields
MUD_SPIKE_BARE=1 python3 spikes/interception/mudspike.py run --all # recipe fields removed
python3 spikes/interception/mudspike.py reconf freetype curl --label x -D MUD_NOT_FOUND_MODE=disable
spikes/interception/tests/q5/run.sh "$MUD_SPIKE_WORK"
```

Sources, build folders, the store and all results live under `MUD_SPIKE_WORK`. Nothing is written to the repository.

### The sweeps

| Sweep | Hook and driver | Recipe fields | Result |
|---|---|---|---|
| 1 | Draft as written, except the stub answer and `CMAKE_OSX_SYSROOT` | none | 21 of 38 configurations |
| 2, 3 | Fixes added one at a time (this is where the findings came from) | added one at a time | 34, then 40 of 40 |
| Clean | Final | all | **40 of 40**, from an empty store |
| Bare | Final | removed (name map kept) | 30 of 40 reported; **25 of 35 libraries** after correcting two reuse artefacts (see the table) |

One change was made to the hook after the clean sweep (config files first when substituting a `FetchContent` dependency, question 4). The two configurations that go through that path (box2d-samples, ada-tools) were rebuilt and re-tested afterwards, as was libzmq after its recipe fields were added; the other 37 were not.

## Results

One row per configuration. "Recipe-less" is the bare sweep: final hook and driver, name map only. "yes, shared" means it completed but the test program is linked to a `.dylib` in the store. "Passes" is the number of configure passes of the discovery loop. "Default-target rule picked" is what rules 3 to 5 of the draft chose unaided.

| Library | Tag | Recipe-less | With recipe fields | Passes | Dependencies added | Targets / packages | Default-target rule picked | Linked in the test | What it needed |
|---|---|---|---|---|---|---|---|---|---|
| fmt | 12.2.1 | yes | ok | 1 | - | 3 / 1 | fmt::fmt (rule 4) | fmt::fmt |  |
| spdlog | v1.17.0 | yes | ok | 1 | - | 2 / 1 | spdlog::spdlog (rule 4) | spdlog::spdlog |  |
| spdlog-extfmt | v1.17.0 | n/a | ok | 2 | fmt | 2 / 1 | spdlog::spdlog (rule 4) | spdlog::spdlog | scenario: `SPDLOG_FMT_EXTERNAL=ON` (an option by definition) |
| zlib | v1.3.2 | yes, shared | ok | 1 | - | 1 / 1 | ZLIB::ZLIB (rule 4) | ZLIB::ZLIB | works, but `ZLIB::ZLIB` is the `.dylib`: `ZLIB_BUILD_SHARED=OFF`; then its own config file is broken, so name-map `module_only` |
| libpng | v1.6.59 | yes, shared | ok | 2 | zlib | 2 / 1 | PNG::PNG (rule 4) | PNG::PNG | works, but `PNG::PNG` is the framework/`.dylib`: `PNG_SHARED=OFF`, `PNG_FRAMEWORK=OFF` |
| nlohmann_json | v3.12.0 | yes | ok | 1 | - | 2 / 1 | nlohmann_json::nlohmann_json (rule 4) | nlohmann_json::nlohmann_json |  |
| catch2 | v3.16.1 | yes | ok | 1 | - | 2 / 1 | Catch2::Catch2 (rule 4) | Catch2::Catch2 |  |
| googletest | v1.18.0 | yes | ok | 1 | - | 4 / 1 | GTest::gtest (rule 4) | GTest::gtest |  |
| glfw | 3.5.1 | yes | ok | 1 | - | 1 / 1 | glfw (rule 3) | glfw |  |
| sdl3 | release-3.4.22 | yes | ok | 1 | - | 4 / 1 | SDL3::SDL3 (rule 4) | SDL3::SDL3 |  |
| sdl3_image | release-3.4.10 | yes | ok | 2 | sdl3 | 2 / 1 | SDL3_image::SDL3_image (rule 4) | SDL3_image::SDL3_image |  |
| sdl3_image-png-jpeg | release-3.4.10 | **no** (test program does not run) | ok | 3 | libpng, sdl3 | 2 / 1 | SDL3_image::SDL3_image (rule 4) | SDL3_image::SDL3_image | scenario: root manifest also names libpng, libjpeg-turbo, zlib. Needs `SDLIMAGE_DEPS_SHARED=OFF` (it wants to `dlopen` a shared libpng) |
| freetype | VER-2-15-0 | yes | ok | 1 | - | 2 / 1 | Freetype::Freetype (rule 4) | Freetype::Freetype |  |
| freetype-zlib-png | VER-2-15-0 | **no** (consumer-run; second sweep) | ok | 2 | libpng, zlib | 2 / 1 | Freetype::Freetype (rule 4) | Freetype::Freetype | scenario: root manifest also names zlib, libpng. Fails at run time while libpng is the framework build |
| libjpeg-turbo | 3.2.2 | yes, shared | ok | 1 | - | 3 / 2 | JPEG::JPEG (rule 4) | libjpeg-turbo::jpeg-static | works through CMake's FindJPEG, but links the `.dylib`: `ENABLE_SHARED=OFF`; own package has 4 targets, so `targets` |
| curl | curl-8_24_0 | **no** (required lookup maps to nothing) | ok | 1 | - | 2 / 1 | CURL::libcurl_static (rule 3) | CURL::libcurl_static | `find_package(OpenSSL REQUIRED)`, then `Libpsl REQUIRED`: neither is a CMake project. Options `CURL_ENABLE_SSL=OFF`, `CURL_USE_LIBPSL=OFF` (or recipes for both) |
| yaml-cpp | yaml-cpp-0.9.0 | yes | ok | 1 | - | 2 / 1 | yaml-cpp::yaml-cpp (rule 4) | yaml-cpp::yaml-cpp |  |
| pugixml | v1.16 | yes | ok | 1 | - | 3 / 1 | pugixml::pugixml (rule 4) | pugixml::pugixml |  |
| glm | 1.0.3 | yes | ok | 1 | - | 2 / 1 | glm::glm (rule 4) | glm::glm |  |
| cxxopts | v3.3.1 | yes | ok | 1 | - | 1 / 1 | cxxopts::cxxopts (rule 3) | cxxopts::cxxopts |  |
| tinyxml2 | 11.0.0 | yes | ok | 1 | - | 1 / 1 | tinyxml2::tinyxml2 (rule 3) | tinyxml2::tinyxml2 |  |
| abseil | 20260817.0 | **no** (no default target) | ok | 1 | - | 216 / 1 | none (rule 5) | absl::strings | 216 targets, none named `absl::absl`: `targets` |
| protobuf | v37.0 | **no** (test program does not build) | ok | 2 | abseil | 10 / 2 | utf8_range::utf8_range (rule 4) | protobuf::libprotobuf | rule 4 picks `utf8_range::utf8_range` (a second package in the same prefix) - wrong: `targets` |
| re2 | 2026-12-08 | yes | ok | 2 | abseil | 1 / 1 | re2::re2 (rule 3) | re2::re2 |  |
| cpr | 1.15.1 | **no** (configure error) | ok | 2 | curl | 1 / 1 | cpr::cpr (rule 3) | cpr::cpr | own error "No valid SSL backend" after optional OpenSSL lookups: `CPR_ENABLE_SSL=OFF`; with curl substituted it installs no `cprConfig.cmake`: `CPR_USE_SYSTEM_CURL=ON` |
| ada | v4.1.1 | yes | ok | 1 | - | 1 / 1 | ada::ada (rule 3) | ada::ada |  |
| ada-tools | v4.1.1 | n/a | ok | 3 | cxxopts, fmt | 1 / 1 | ada::ada (rule 3) | ada::ada | scenario: `ADA_TOOLS=ON` switches on its CPM.cmake path |
| libzmq | v4.3.5 | yes, shared | ok | 1 | - | 1 / 1 | libzmq (rule 4) | libzmq-static | works, but rule 4 picks `libzmq`, the shared library: `BUILD_SHARED=OFF`, `targets = ["libzmq-static"]` |
| libsndfile | 1.2.2 | yes | ok | 1 | - | 1 / 1 | SndFile::sndfile (rule 3) | SndFile::sndfile |  |
| raylib | 6.2 | yes | ok | 1 | - | 1 / 1 | raylib (rule 3) | raylib |  |
| gflags | v2.2.2 | yes | ok | 1 | - | 3 / 1 | gflags (rule 4) | gflags |  |
| libogg | v1.3.6 | yes | ok | 1 | - | 1 / 1 | Ogg::ogg (rule 3) | Ogg::ogg |  |
| glog | v0.7.1 | yes | ok | 1 | - | 1 / 1 | glog::glog (rule 3) | glog::glog |  |
| benchmark | v1.10.0 | **no** (configure error) | ok | 1 | - | 2 / 1 | benchmark::benchmark (rule 4) | benchmark::benchmark | wants googletest sources and runs a nested `cmake` for them: `BENCHMARK_ENABLE_TESTING=OFF` |
| zstd | v1.6.0 | **no** (no default target) | ok | 1 | - | 2 / 1 | none (rule 5) | zstd::libzstd_static | 3 targets (`libzstd`, `libzstd_shared`, `libzstd_static`), none matches: `targets`; also `ZSTD_BUILD_SHARED=OFF` |
| expat | R_2_11_0 | **no** (no CMakeLists.txt at the root; first sweep) | ok | 1 | - | 1 / 1 | expat::expat (rule 3) | expat::expat | `CMakeLists.txt` is in `expat/`: recipe field `subdir` |
| box2d | v3.2.0 | **no** (required lookup maps to nothing) | ok | 1 | - | 1 / 1 | box2d::box2d (rule 3) | box2d::box2d | samples are on by default and FetchContent imgui (no CMake build of its own): `BOX2D_SAMPLES=OFF`, or the `vendor` answer (row below) |
| box2d-samples | v3.2.0 | n/a | ok | 5 | glfw | 1 / 1 | box2d::box2d (rule 3) | box2d::box2d | scenario: samples on; unmapped FetchContent requests answered by `vendor` |
| cpp-lazy | v9.0.1 | **no** (installs nothing) | ok | 2 | fmt | 1 / 1 | cpp-lazy::cpp-lazy (rule 3) | cpp-lazy::cpp-lazy | install rules off by default: `CPP_LAZY_INSTALL=ON`; installed config expects a bundled fmt: `CPP_LAZY_USE_INSTALLED_FMT=ON` at build and as a variable at find time |
| boost | boost-1.93.0 | **no** (test program does not build) | ok | 1 | - | 177 / 172 | Boost::boost (rule 4) | Boost::filesystem | 172 packages; rule 4 picks header-only `Boost::boost`: `targets` |

Two cells are not from the bare sweep. The spike's driver caches a finished resolution by the library's own options, so the bare sweep reused the entries for `expat` and `freetype-zlib-png` instead of rebuilding them. Their cells come from the sweeps where they really failed (1 and 2).

Counts over the 35 libraries (the five scenario rows left out): 21 yes, 4 yes but shared, 10 no.

## The twelve questions

### 1. For how many libraries does the recipe-less flow work end to end?

**25 of 35**, of which **21** are also static and link the right target. The table gives the cause and the smallest fix for each of the others. Grouped:

| Cause | Libraries | Smallest fix |
|---|---|---|
| Builds a shared library whatever `BUILD_SHARED_LIBS` says, and the default target is the shared one | zlib, libpng, libjpeg-turbo, libzmq (and zstd) | Recipe option per library (`ZLIB_BUILD_SHARED`, `PNG_SHARED`, `PNG_FRAMEWORK`, `ENABLE_SHARED`, `BUILD_SHARED`, `ZSTD_BUILD_SHARED`). A design change catches it: fail a store entry that contains a `.dylib` / `.so` / `.dll` when the profile says static |
| A required dependency that is not a CMake project | curl (`OpenSSL`, then `Libpsl`, both `REQUIRED`; ran each), cpr (an SSL backend) | Option to switch the feature off, or a recipe for the dependency |
| Default-target rule cannot choose, or chooses wrongly | abseil, zstd (none); protobuf, boost (wrong) | `targets = [...]`. Rule change in question 7 removes the two wrong picks |
| Tests, samples or benchmarks on by default drag in more | benchmark, box2d | Recipe option; or the `vendor` answer for box2d |
| `CMakeLists.txt` not at the repository root | expat | Recipe field `subdir` |
| Install rules off by default | cpp-lazy | Recipe option |
| `FetchContent` substitution changes what the library installs | cpr, cpp-lazy | Recipe option to use the "system" copy (question 4) |

Seven things had to change in `mud` itself before the count reached 25. None is per-library. The first sweep had only the first two and managed 20 of 35.

| Change | Libraries it unblocked | Where |
|---|---|---|
| "Not found" by stub config, not `CMAKE_DISABLE_FIND_PACKAGE` | all (correctness) | question 2 |
| `CMAKE_OSX_SYSROOT` in the toolchain file | libpng | question 5 |
| A tool allowlist (`PkgConfig`, `Git`, `Perl`, `Python3`, ...) | libzmq | question 12 |
| Discovery also asks for ALIAS targets | sdl3, sdl3_image | question 7 |
| The hook loads the packages of an entry's dependencies before the entry itself | sdl3_image, freetype built against zlib | question 12 |
| The generated project links the default targets of the whole dependency closure | sdl3_image | question 12 |
| Discovery survives a config file that stops with an error | zlib, cpp-lazy | question 7 |

### 2. Does `CMAKE_DISABLE_FIND_PACKAGE_<Name>`, set inside the provider, give "not found"?

**No. It has no effect on the lookup in progress.** CMake checks the variable before it calls the provider. Setting it in the provider only affects *later* lookups of the same name in that scope, and for those the provider is not called at all.

Ran `tests/q2` (no search restrictions, so anything on the machine can be found):

```
$ cmake -S tests/q2 -B <W>/q2/disable -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=tests/q2/provider.cmake -DQ2_MODE=disable
-- [provider] FIND_PACKAGE ZLIB args=[] disabled_before=[]
-- RESULT module optional: ZLIB_FOUND=[TRUE] lib=[<SDK>/usr/lib/libz.tbd]
-- RESULT module quiet (2nd call): ZLIB_FOUND=[TRUE] ...          <- no provider line: it was not called
-- [provider] FIND_PACKAGE absl args=[CONFIG] disabled_before=[]
-- RESULT config optional: absl_FOUND=[1] absl_DIR=[/opt/homebrew/lib/cmake/absl]
-- RESULT config quiet: fmt_FOUND=[1] fmt_DIR=[/opt/homebrew/lib/cmake/fmt]
CMake Error at .../CMakeFindDependencyMacro.cmake:78 (find_package):   <- re2's config asks for absl REQUIRED,
                                                                          which is now "disabled": hard error
```

On real libraries (`mudspike.py reconf ... -D MUD_NOT_FOUND_MODE=disable`), the hook reported every lookup as "not found" while the configure found:

| Library | Search restrictions on | Search restrictions off |
|---|---|---|
| freetype | SDK `libz.tbd`, `libbz2.tbd` | Homebrew `libpng.dylib`, `libbrotlidec.dylib` |
| curl | SDK `libz.tbd`, `libldap.tbd`, `liblber.tbd` | Homebrew brotli, libidn2, libssh2, nghttp2, zstd |
| libsndfile | nothing | Homebrew FLAC, ogg, opus, vorbis, speex, mp3lame (26 cache entries) |

With the stub answer the same six configures found none of these.

Other things tried in `tests/q2`: setting `<Name>_FOUND` to `FALSE` (ignored, the built-in search runs); calling `find_package(... BYPASS_PROVIDER CONFIG NO_DEFAULT_PATH)` and returning (the built-in search runs afterwards anyway).

**What works: a stub config file in `CMAKE_FIND_PACKAGE_REDIRECTS_DIR`.** The provider writes `<Name>Config.cmake` (sets `<Name>_FOUND` to `FALSE` and `<Name>_NOT_FOUND_MESSAGE`) and `<Name>ConfigVersion.cmake` (accepts any version), then returns. CMake consults that directory first in every mode, and a config that reports "not found" ends the lookup.

| Lookup | Stub config only | Stub `Find<Name>.cmake` on `CMAKE_MODULE_PATH` only |
|---|---|---|
| default mode, a Find module ships with CMake (`ZLIB`, `BZip2`) | not found | not found |
| default mode, no Find module (`re2`, `Snappy`) | not found | not found |
| `CONFIG QUIET` (`fmt`) | not found | **found in Homebrew** |
| `CONFIG` with a version | not found | **found** |
| `CONFIG PATHS /opt/homebrew NO_DEFAULT_PATH` | not found | **found** |
| `MODULE` | not found | not found |
| inside a function | not found | not found |
| `REQUIRED`, Module or Config | configure stops, message below | Module: stops. Config: **found** |

```
CMake Error at CMakeLists.txt:38 (find_package):
  Found package configuration file:
    <build>/CMakeFiles/pkgRedirects/OggConfig.cmake
  but it set Ogg_FOUND to FALSE so package "Ogg" is considered to be NOT
  FOUND.  Reason given by package:
  mud: package Ogg is not declared
```

Details that matter:

- CMake empties the redirects directory at the start of every configure (ran: a second configure in the same build folder found the packages again). No stale stubs.
- A lookup with `NAMES a b` needs a stub per name. The hook does this; it was not exercised by any library.
- A non-`QUIET` optional lookup prints a CMake warning ("Found package configuration file ... but it set X_FOUND to FALSE"). Harmless, noisy.
- `<Name>_DIR` is left in the cache pointing at the redirects directory. Harmless: the hook sets a normal variable when the package becomes known.

Not tested: `CMAKE_FIND_PACKAGE_REDIRECTS_DIR` on CMake older than 4.1 (it exists since 3.24, the same release as providers).

### 3. Answering a lookup from the store

Ran `tests/q3` on the store's zlib (static), libpng, libjpeg-turbo, freetype and curl, five ways, with and without the search restrictions.

| Technique | Result |
|---|---|
| `set(<Name>_DIR <config dir>)`, then `find_package(<Name> <original args> BYPASS_PROVIDER)` | **Not enough.** In default mode a Find module that ships with CMake runs first and ignores `<Name>_DIR`. Without restrictions: `ZLIB` from the SDK, `PNG`, `JPEG`, `Freetype` from Homebrew, while `ZLIB_DIR` pointed at the store |
| `set(<Name>_ROOT <prefix>)`, then the same call | **Works**, with or without restrictions, for FindZLIB, FindPNG, FindJPEG, FindFreetype, FindCURL. Classic variables (`PNG_LIBRARIES`, `FREETYPE_INCLUDE_DIRS`) and targets are both set, pointing into the store |
| Both (what the hook does) | Works. `<Name>_DIR` serves `CONFIG` lookups, `<Name>_ROOT` serves Find modules |
| `find_package(<Name> CONFIG BYPASS_PROVIDER PATHS <dir> NO_DEFAULT_PATH)` | Finds only the config. Find-module variables are empty (`PNG_LIBRARIES=[]`, `FREETYPE_LIBRARIES=[]`, `ZLIB_LIBRARIES=[]`), which breaks any library that uses them. zlib's static-only config stops with an error. `JPEG` has no config of that name, so the provider returns unsatisfied and the built-in search finds Homebrew's |
| `CMAKE_FIND_PACKAGE_PREFER_CONFIG` around the call | Same variable loss as above |

Excerpt (`dir`, no restrictions; then `root`, no restrictions):

```
PNG: FOUND=[TRUE] DIR=[<store>/libpng-.../lib/cmake/PNG] PNG_LIBRARIES=[/opt/homebrew/lib/libpng.dylib;<SDK>/usr/lib/libz.tbd]
PNG: FOUND=[TRUE] DIR=[] PNG_LIBRARIES=[<store>/libpng-.../lib/libpng.a;<store>/zlib-.../lib/libz.a] PNG::PNG: IMPORTED_LOCATION=<store>/libpng-.../lib/libpng.a
```

`<Name>_ROOT` depends on policy CMP0074, which is `OLD` in a library that declares `cmake_minimum_required(VERSION 3.5)`. It still worked (ran `tests/q3` with `cmake_policy(VERSION 3.5)` in the project): the lookup is made from the provider macro, which carries the policies in force where the macro was defined. The hook file must therefore set its own policy version, and does.

**Find modules shipped with CMake, by case:**

| The store package | What answers | Notes |
|---|---|---|
| Has a config file under the same name (`PNG`, `CURL`, `freetype`) | In default mode, CMake's Find module, pointed at the store by `<Name>_ROOT`. FindCURL then loads the config itself (`CURL_DIR` is set and `CURL_LIBRARIES` is `CURL::libcurl`); FindPNG does not | Either way the result is the store's files |
| Has a config under a different name (`libjpeg-turbo`, asked for as `JPEG`) | CMake's FindJPEG with `JPEG_ROOT`; target `JPEG::JPEG` | Needs the name-map entry `JPEG` → `libjpeg-turbo` |
| Has a config that is broken (`ZLIB`, zlib 1.3.2 built static-only: it includes `ZLIB-shared.cmake`, which is not installed) | Must be CMake's FindZLIB. A project that sets `CMAKE_FIND_PACKAGE_PREFER_CONFIG` (SDL_image does) reaches the broken config and the configure stops | New name-map field: "answer this name in Module mode only". The hook strips `CONFIG` and adds `MODULE` |
| Has no config and no Find module ships with CMake | Not met in this set | The `.pc` fallback of the draft was not exercised |

Nested lookups reach the provider too: a `find_package` made from inside a config file (`find_dependency`) or a Find module is intercepted like any other. Observed in the sweeps, for example `ZLIB` asked for while `PNG` was being answered for SDL_image.

### 4. `FetchContent_MakeAvailable` interception

What the provider must do, all of it run:

1. **Stop the download.** If the provider returns without marking the content populated, CMake downloads. For an unknown dependency the hook logs the request and calls `message(FATAL_ERROR)`.
2. **Load the store package globally.** `FetchContent` targets are visible everywhere; imported targets are visible only in the directory that found them. The hook sets `CMAKE_FIND_PACKAGE_TARGETS_GLOBAL` and passes `GLOBAL`.
3. **Load its dependencies first**, for the reason given in question 12.
4. **Use the package's config file first**, then the default lookup. The library's own target names exist only in its config (`PNG::png_static`, `freetype`); a Find module that ships with CMake defines different ones (`PNG::PNG`, `Freetype::Freetype`).
5. **Add the short names.** A subdirectory build defines `fmt` and `fmt::fmt`; the installed package only `fmt::fmt`. For every new imported target `ns::x` the hook adds an alias `x` if none exists.
6. **Call `FetchContent_SetPopulated` with `SOURCE_DIR` set to `mud`'s own source checkout** of that package, so `${catch2_SOURCE_DIR}/extras` and the like keep working.

`tests/q4` declares 31 libraries the way their READMEs show and asks for 81 target names a consumer would then write:

```
configure rc=0; 31 FetchContent requests
answered: {'store-by-url': 30, 'store-by-name': 1}
{'imported': 41, 'alias': 32, 'source_dir ok': 31, 'MISSING': 8}
```

| | Count |
|---|---|
| Names that exist because the installed package exports them | 41 of 81 |
| Names that exist only because of the short-name alias | 32 |
| Names that do not exist | 8: `zlib`, `zlibstatic`, `ZLIB::ZLIBSTATIC`, `png`, `pugixml-static`, `libcurl`, `gflags::gflags`, `absl_strings` |

Before step 4 was added the same test gave 39 / 30 / 12. Without step 5, 40 % of the names a consumer writes would be missing. The last 8 need an explicit alias list per package in the name map (the hook has the field; it was not filled in). `zlib` and `zlibstatic` are the ones that will be met most.

**Mapping by declared URL.** 30 of 31 in `tests/q4`, across `https://...`, `https://....git`, `git@github.com:...`, archive URLs and release-download URLs. The miss was a different host (`gitlab.xiph.org/xiph/ogg` when the map had the GitHub mirror). In the library sweeps 5 of 9 distinct requests mapped by URL (abseil, curl, cxxopts, fmt, glfw); 3 had no package at all (imgui, implot, nativefiledialog-extended).

The ninth is the important one. **cpr declares `FetchContent_Declare(zlib URL https://github.com/zlib-ng/zlib-ng/archive/2.3.3.tar.gz)`.** The URL matched nothing, the draft's "failing that, the name" matched `zlib`, and madler's zlib was substituted for zlib-ng without a word. It happened to work. The name fallback substitutes a different project.

**Substitution can break what the library installs.** Two of the three libraries that reached this path:

| Library | What happened |
|---|---|
| cpr | With curl substituted, it installs `cprTargets.cmake` but no `cprConfig.cmake` (it writes one only in "system curl" mode). Discovery finds no package |
| cpp-lazy | Its installed config points `fmt_DIR` at `lib/cmake/fmt` inside its own prefix, where the bundled fmt would have been installed. Substituted, nothing is there and the config stops with an error |

Both are fixed by the library's own "use the installed copy" option, which is a recipe field. `mud` can detect the condition: a `FetchContent` request was substituted and discovery then finds no package or a broken one.

**Requests that are not packages.** box2d fetches imgui, implot and a file-dialog library for its samples. None has a CMake build `mud` could install. The spike added a third answer, `vendor`: `mud` fetches the declared URL and tag itself and sets `FETCHCONTENT_SOURCE_DIR_<NAME>`, so the library builds its own copy from a source `mud` can pin. box2d with samples built this way in 5 passes.

### 5. Do the search restrictions stop pickup from Homebrew and `/usr/local`?

For CMake's own `find_*` commands, with a clean environment: **yes.** `tests/q5`, draft restrictions (left: none; right: draft):

```
LIB_brotlidec: /opt/homebrew/lib/libbrotlidec.dylib          NOTFOUND
LIB_MoltenVK:  /usr/local/lib/MoltenVK.xcframework           NOTFOUND
INC_png_h:     /opt/homebrew/include                         NOTFOUND
INC_vulkan_h:  /usr/local/include                            NOTFOUND
PKG_fmt:       /opt/homebrew/lib/cmake/fmt                   NOTFOUND
PKG_OpenSSL:   /opt/homebrew/Cellar/openssl@4/.../libssl.dylib  NOTFOUND
PROG_pkgconfig: /opt/homebrew/bin/pkg-config                 NOTFOUND
LIB_z:         <SDK>/usr/lib/libz.tbd                        <SDK>/usr/lib/libz.tbd
FW_Python:     /Library/Frameworks/Python.framework          /Library/Frameworks/Python.framework
PKG_Python3:   /opt/homebrew/Frameworks/Python.framework/... /opt/homebrew/Frameworks/Python.framework/...
```

What else is needed, each one run:

| Hole | Evidence | Fix |
|---|---|---|
| **The compiler and linker search `/usr/local` themselves** when no SDK is given. CMake 4 leaves `CMAKE_OSX_SYSROOT` empty, and `xcrun --find clang` returns a compiler with no default SDK flag | `clang -fsyntax-only` on `#include <vulkan/vulkan.h>` succeeds (header is in `/usr/local/include`); `cc main.c -lMoltenVK` links (`/usr/local/lib`). Both fail with `-isysroot <SDK>`. Without it the header search list also contains `/Library/Frameworks` | `CMAKE_OSX_SYSROOT` in the toolchain file. Also fixes libpng, whose build runs the preprocessor by hand and failed with `'sys/types.h' file not found` |
| **Environment variables CMake reads**: `CMAKE_PREFIX_PATH`, `CMAKE_INCLUDE_PATH`, `CMAKE_LIBRARY_PATH`, `CMAKE_PROGRAM_PATH`, `<Name>_DIR` | With them set, the draft restrictions find Homebrew's brotli, png, fmt, pkg-config again | `CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF` (ran: closes all of them) |
| **Environment variables Find modules read themselves**: `OPENSSL_ROOT_DIR`, and every `<Name>_ROOT` | `OPENSSL_ROOT_DIR` still found Homebrew's OpenSSL with every CMake switch off | Run CMake with a scrubbed environment. No CMake variable covers this |
| **Environment variables the compiler reads**: `CPATH`, `LIBRARY_PATH` (and `C_INCLUDE_PATH`, `CPLUS_INCLUDE_PATH`) | `check_include_file(png.h)` and `check_library_exists(png ...)` succeed with them set, under every restriction | Scrub the environment |
| **Frameworks outside the SDK**: `/Library/Frameworks`, `~/Library/Frameworks`, `/opt/homebrew/Frameworks` | `find_library(Python)` returns `/Library/Frameworks/Python.framework` under the draft restrictions. `CMAKE_IGNORE_PREFIX_PATH` does not cover it | `CMAKE_IGNORE_PATH` with those three folders (ran: not found any more). `CMAKE_FIND_FRAMEWORK NEVER` is not an option: glfw, SDL and curl look up SDK frameworks with `find_library` |
| **FindPython** | `find_package(Python3)` returns Homebrew's interpreter under every restriction tried, including the row above. Seen in the ada build | Do not pass `Python3` through; set `Python3_EXECUTABLE` to a chosen interpreter |
| **pkg-config**, once the tool is reachable | See below | `PKG_CONFIG_LIBDIR`, and unset `PKG_CONFIG_PATH` |
| **The SDK itself** ships zlib, bzip2, curl, LDAP, sqlite, libxml2, expat | A bare `find_library(z)` finds `<SDK>/usr/lib/libz.tbd`. freetype 2.15 finds `<SDK>/usr/lib/libhvf.tbd` this way | Accepted by the draft ("the platform SDK needs no lookup"). It is the reason question 2 matters: a lookup that is not refused finds these |

Not needed on this machine: `CMAKE_SYSTEM_PREFIX_PATH`, `CMAKE_FIND_ROOT_PATH`, `CMAKE_SYSTEM_IGNORE_PREFIX_PATH`. `CMAKE_IGNORE_PREFIX_PATH` was enough for prefixes.

A side effect to know about: `CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF` hides every program on `PATH` that is not under `/usr` or `/bin`, including Ninja (CMake stops with "unable to find a build program" unless `CMAKE_MAKE_PROGRAM` is given, which `mud` does) and any Homebrew build tool (`pkg-config`, `nasm`).

**pkg-config** (`tests/pkgconfig`):

| Setup | libpng | zlib | freetype2 | vulkan |
|---|---|---|---|---|
| Restrictions only | tool not found; nothing can be looked up, store packages included | | | |
| Tool given, no `PKG_CONFIG_LIBDIR` | Homebrew | SDK | Homebrew | `/usr/local` |
| `PKG_CONFIG_LIBDIR` = libpng's prefix only | **not found** (`Requires: zlib` cannot be resolved) | | | |
| `PKG_CONFIG_LIBDIR` = the three prefixes | store | store | store | not found |
| The same, with `PKG_CONFIG_PATH` set by the user | **Homebrew** | store | not found | `/usr/local` |

So the draft's answer is right but incomplete: the list must be the transitive closure, `PKG_CONFIG_PATH` must be unset, and on macOS `mud` has to supply a pkg-config or the route is simply closed. No library in the set needed the route to succeed; libzmq and SDL3 call `pkg_check_modules` only for features that are off or absent on macOS.

### 6. The leak check

Draft rule, clean sweep, 40 configurations: **7 hits, 7 false, 0 real.**

| Cache entry | Value | Configurations |
|---|---|---|
| `GIT_EXECUTABLE` | `/usr/bin/git` | nlohmann_json, sdl3, benchmark |
| `AWK` | `/usr/bin/awk` | libpng |
| `PERL_EXECUTABLE` | `/usr/bin/perl` | curl |
| `SW_VERS_COMMAND`, `UNAME_COMMAND` | `/usr/bin/sw_vers`, `/usr/bin/uname` | nlohmann_json |

More false hits appeared in other runs, from `mud`'s own inputs:

| Cache entry | When |
|---|---|
| `FETCHCONTENT_SOURCE_DIR_<NAME>` | the `vendor` answer, until `mud`'s source folder was added to the allowed roots |
| `CMAKE_TOOLCHAIN_FILE`, `CMAKE_INSTALL_NAME_TOOL` (`/usr/bin/install_name_tool`), `PKG_CONFIG_EXECUTABLE` | experiments with a toolchain file outside the allowed roots |

**Rule that removes all of them and hides no real leak seen:**

1. Add to the allowed roots: `mud`'s `src/` folder, the toolchain file, the hook, the state folder.
2. Ignore an entry whose value is an executable regular file that is not a library (no `.a`, `.dylib`, `.so`, `.tbd`, `.lib`, `.dll` suffix). Report these separately as "tools this build used"; they are a reproducibility question, not a link-time one.

**Did it catch a real leak?** In the sweeps there was none to catch. In the deliberate experiments of question 2 with the restrictions off it caught all of them (`PNG_LIBRARY_RELEASE=/opt/homebrew/lib/libpng.dylib`, `BROTLIDEC_LIBRARIES`, `NGHTTP2_LIBRARY`, ...).

**What it cannot see**, each one observed:

| Blind spot | Example |
|---|---|
| Pickup from the SDK, which is an allowed root | freetype with the draft's "not found": `ZLIB_LIBRARY_RELEASE=<SDK>/usr/lib/libz.tbd`. No hit, yet the entry was built against a zlib `mud` knows nothing about |
| Entries of type `INTERNAL`, `STRING` or untyped | `_Python3_EXECUTABLE:INTERNAL=/opt/homebrew/Frameworks/.../python3.14` (ada). pkg-config results are `INTERNAL` too |
| Anything the compiler found by itself | `/usr/local/include`, `CPATH` (question 5). Not in the cache at all |

Two cheap checks cover the last two. The driver runs both; neither found anything in the clean sweep.

- After the build, `ninja -t deps` lists every header each object file read. Any path outside the allowed roots is a leak, however it got there.
- After the install, search the prefix's text files for paths outside the allowed roots (catches a leaked path exported in a config or `.pc` file).

### 7. Target discovery and the default-target rule

Discovery by probe project works, with four additions:

- **ALIAS targets are not in `IMPORTED_TARGETS`** and cannot be enumerated. `SDL3::SDL3` and `SDL3_image::SDL3_image` are aliases; without them the rule found no default for SDL3. The probe now tests the candidate names the rule would want (`X::X`, `X`, in three casings) with `if(TARGET)`.
- **Attribution.** A config's `find_dependency` calls create their dependencies' targets too. The hook records the `IMPORTED_TARGETS` difference around every lookup it answers and subtracts nested lookups, so each target is assigned to one package. This also removes the need for a before/after comparison in the probe project.
- **One config that stops with an error takes the whole probe down** (zlib static-only, cpp-lazy). The probe retries one package per run and records the broken ones.
- **Packages reachable only through a Find module** (`ZLIB` after the above, `JPEG`) are probed in Module mode from the name map.

Probing in the temporary folder gave the same packages and targets as probing after the rename, for all 40. The order in `store.md` (probe, write metadata, rename) therefore holds.

Boost: 172 packages, 177 targets, one probe configure of 0.7 seconds.

The rule's picks over the 35 libraries (third-last column of the table):

| Outcome | Count | Libraries |
|---|---|---|
| Right | 27 | |
| Right library, but the shared variant | 4 | zlib, libpng, libjpeg-turbo (as `JPEG::JPEG`), libzmq |
| **Wrong, silently** | 2 | protobuf → `utf8_range::utf8_range`; boost → `Boost::boost` (headers only) |
| None (rule 5) | 2 | abseil (216 targets), zstd (3) |

Need an explicit `targets = [...]`: **abseil, protobuf, boost, zstd**; libzmq and libjpeg-turbo for a static link; googletest for anyone who wants `GTest::gtest_main`; Catch2 for `Catch2::Catch2WithMain`.

Both wrong picks come from rule 4 accepting the name of *any* package in the prefix. protobuf installs a second package, `utf8_range`; Boost installs an umbrella. Restricting rule 4 to the `mud` package name and its name-map names turns both into rule 5 errors, which is the correct result. A third clause would have chosen correctly for zstd and protobuf: `<X>::lib<X>` (`zstd::libzstd`, `protobuf::libprotobuf`). It was not run as a rule, only checked against the recorded target lists.

### 8. The discovery loop

Passes per configuration, clean sweep: **1 pass: 29; 2: 8; 3: 2; 5: 1.**

A pass is usually under a second (median 0.6 s over 56 passes), but not always: SDL3 20 s, curl 13 s (38 s under load), libsndfile 13 s, benchmark 5 s. "Configure is cheap" is false for libraries with autoconf-style feature checks. A build folder per pass (which `store.md` implies, since the key changes with the dependency set) repeats all of it.

- **One pass per missing required dependency.** A required lookup stops the configure, so the next one is not seen until the first is built. box2d with samples: 5 passes for 4 `FetchContent` dependencies. Not tried: letting the configure continue to collect more requests per pass.
- **"Optional lookups are satisfied only for packages the root manifest names"** behaved sensibly. freetype alone: zlib, png, bzip2, brotli all refused, and it built with its internal zlib. freetype with zlib and libpng in the root manifest: both picked up in the second pass. SDL_image the same with libpng. Nothing in Homebrew changed either result.
- **An optional lookup the library treats as required.** cpr looks curl up without `REQUIRED` and then stops with its own `message(FATAL_ERROR "Curl not found on this system")`. The draft's loop sees a failed configure and no required request, and cannot proceed. The spike adds: when the configure failed and no required lookup explains it, promote the *last* optional lookup that was refused and maps to a package, and retry. That resolved cpr in one extra pass. It is a guess and should be reported to the user as one.
- **Order.** Nothing depended on build order: every decision is made from the request log of one library and the root manifest. One thing does depend on the *root manifest*: the same library resolves to different dependency sets, and so different store entries, in two projects. That is intended, but a cached resolution must be keyed by the subset of root names that matched an optional lookup. (The spike's own cache keys on less and produced the two artefacts noted under the table.)
- **Cannot converge:** a required lookup that maps to nothing (curl → OpenSSL), and any failure after the last lookup. Both end with an error, as the draft says.
- Cycles (freetype and HarfBuzz) were not run.

### 9. Configure for the final path, install with `--prefix <temporary>`, rename

Usable afterwards in 39 of 40. Every config file was relocatable (the probe gave identical results in the temporary folder and after the rename). `.pc` files written at configure time carry the final path, as `store.md` says.

**The exception: Catch2 writes its `.pc` files at install time**, from an `install(CODE ...)` script that uses `CMAKE_INSTALL_PREFIX`, which `--prefix` replaces:

```
$ cat <store>/catch2-d5b24a4fd0462ceb/share/pkgconfig/catch2.pc
prefix=<W>/store/catch2-d5b24a4fd0462ceb.tmp-80039
```

The folder named there no longer exists. Any install-time script has the same problem.

**Fix, run on Catch2:** stage with `DESTDIR` instead of `--prefix`. The prefix every script sees stays the final one.

```
$ cmake --install <build> --prefix <tmp>         ->  prefix=<tmp>
$ DESTDIR=<stage> cmake --install <build>        ->  prefix=<final>     (files land in <stage>/<final>)
```

`DESTDIR` does not work on Windows when the prefix has a drive letter. There the fallback is to replace the temporary path with the final one in the installed text files; `mud` knows both strings. That was not run.

Other baked paths found by searching every installed text file, all harmless: the build folder and source folder inside executables (`pngfix`, `cjpeg`, `protoc-gen-upb`, `zstd`: debug strings), and `/usr/local` in documentation and a shell-completion script.

No install step wrote outside the temporary folder.

### 10. `CMAKE_POLICY_VERSION_MINIMUM`

Needed by **3 of 35** with CMake 4.1.2:

| Library | Declares |
|---|---|
| gflags 2.2.2 | `cmake_minimum_required (VERSION 3.0.2 FATAL_ERROR)` |
| libzmq 4.3.5 | `VERSION 2.8.12` |
| libsndfile 1.2.2 | `VERSION 3.1..3.18` (two dots: a typo for a range, read as 3.1) |

The other old-looking ones declare a range (`3.5...3.19`) and are fine.

Setting it to 3.5 globally: all 40 configure (ran `mudspike.py reconf --all --policy-min`; 39 succeeded, and the fortieth failed for a reason of the experiment's own, a missing vendored source). **Only the configure step was run with the global setting.** The three that need it were also built and linked with it.

### 11. Name map

**CMake package name → library**, used to answer a lookup in at least one sweep:

| Name | Library | Asked by |
|---|---|---|
| `fmt` | fmt | spdlog, cpp-lazy, ada (CPM) |
| `ZLIB` | zlib | libpng, freetype, curl, cpr, boost, protobuf |
| `PNG` | libpng | freetype, SDL_image |
| `SDL3` | sdl3 | SDL_image |
| `absl` | abseil | protobuf, re2 |
| `CURL` | curl | cpr |
| `cxxopts` | cxxopts | ada (CPM) |
| `glfw3` | glfw | box2d |

Recognised but left unanswered because the lookup was optional and the root manifest did not name the library: `GTest` → googletest, `gflags` → gflags (glog); `Ogg` → libogg (libsndfile); `Zstd` / `zstd` → zstd (curl, boost).

In the table but not asked for by any library: `JPEG` → libjpeg-turbo (used by discovery and `tests/q3`), `SndFile` → libsndfile, `ZeroMQ` → libzmq.

Only `PNG`, `absl`, `GTest`, `Ogg`, `JPEG`, `glfw3`, `SndFile`, `ZeroMQ` are real entries. The rest match the library's own name once case is ignored, which the draft already allows.

**Repository URL → library**, from the sweeps: `github.com/abseil/abseil-cpp` → abseil; `github.com/fmtlib/fmt` → fmt; `github.com/jarro2783/cxxopts` → cxxopts; `github.com/glfw/glfw` → glfw; `github.com/curl/curl` → curl. `tests/q4` used 30 more, all `github.com/<owner>/<repo>` of the library itself. URLs are compared after normalising: lower case, scheme and user removed, `host:path` turned into `host/path`, cut to `host/owner/repo`, `.git` removed. That one rule covered git URLs, archive URLs and release downloads.

**Two fields the name map needs that the draft does not have:**

| Field | Entry | Why |
|---|---|---|
| Answer in Module mode only | `ZLIB` | Its own config is unusable when built static-only |
| Extra target aliases for `FetchContent` consumers | `zlib=ZLIB::ZLIB`, `zlibstatic=ZLIB::ZLIB`, `pugixml-static=...`, `gflags::gflags=gflags` | Question 4 |

**Names refused in the sweeps** (nothing maps): ALSA, AsciiDoc, BoostPrettyPrinters, Brotli, BrotliDec, BZip2, Doxygen, FFmpeg, FLAC, Iconv, ICU, LDAP, libavif, Libidn2, LibLZMA, Libpsl, Libssh2, LibUSB, MbedTLS, mp3lame, mpg123, NGHTTP2, OpenSSL, Opus, Speex, SQLite3, Unwind, Vorbis, webp, WolfSSL. Tools, passed through after the allowlist was extended: Git, Perl, PkgConfig, Python3.

### 12. What the draft does not anticipate

In rough order of how much they change the design.

1. **The "not found" mechanism is wrong** (question 2).

2. **Dependencies build shared libraries anyway.** 5 of 35 ignore `BUILD_SHARED_LIBS` because they have their own switch, and for 4 the conventional target name is the shared one (`ZLIB::ZLIB`, `PNG::PNG`, `JPEG::JPEG`, `libzmq`). Nothing fails: CMake adds a build-tree `rpath`, so the test program runs until it is moved. With libpng's framework build it failed at run time (`Library not loaded: .../png.framework/Versions/1.6.59/png`). `mud` should refuse a store entry that contains a shared library when the profile is static.

3. **Installed packages of static libraries do not carry their dependencies.** `SDL3_image::SDL3_image-static` names `SDL3::Headers`, and freetype's config names `ZLIB::ZLIB`, without calling `find_dependency`. A project that names only SDL_image fails at generate time ("target was not found"), and once that is fixed, at link time (`_SDL_BlitSurface` undefined: `SDL3::Headers` is not the library). Two rules fix both: the hook loads the packages of an entry's dependencies before the entry; and the generated project links the default targets of the whole dependency closure, not only of what the manifest names.

4. **"Packages" that are tools.** `find_package(PkgConfig)`, `Git`, `Perl`, `Python3`, `Doxygen`. Refusing `PkgConfig` leaves `pkg_check_modules` undefined, and libzmq calls it unconditionally: `Unknown CMake command "pkg_check_modules"`. These need their own allowlist, separate from system libraries, and (question 5) Python needs pinning rather than passing through.

5. **`FetchContent` substitution has consequences after the build** (question 4): the name fallback substitutes a different project; libraries install differently when their dependency is not bundled; and some requests are not packages at all.

6. **Downloads that never reach the provider.** Ran `tests/populate`: `FetchContent_Populate` (the pre-3.14 pattern; CPM.cmake uses it on CMake older than 3.30.3 and for `DOWNLOAD_ONLY` packages, read in the source of CPM 0.42) and `file(DOWNLOAD)` both fetched from the network with the hook installed, and the request log stayed empty. `FETCHCONTENT_FULLY_DISCONNECTED=ON` stopped the first and not the second. Google Benchmark starts a nested `cmake` with `execute_process` to fetch googletest; the child has neither the hook nor the toolchain file. Only blocking the network for dependency configures closes all of these (a dead proxy in the environment made the first fail, which stopped that run before the second; a sandbox would be the real answer).

7. **CPM.cmake.** With CMake 4.1 and CPM 0.42 the draft's `CPM_USE_LOCAL_PACKAGES=ON` works: CPM calls `find_package` (refused), then `FetchContent_MakeAvailable`, which the hook sees and maps by URL. ada with its tools: 3 passes, cxxopts and fmt from the store. CPM asked for fmt 11.0.2 and accepted the store's 12.2.1 without comment. On older CMake or CPM the second step is `FetchContent_Populate` and would download (not run); `CPM_LOCAL_PACKAGES_ONLY=ON` would turn that into an error and is the safer setting (not run).

8. **Tests and examples are on by default, because every dependency is built as the top-level project.** `BUILD_TESTING=OFF` was passed and nlohmann_json still built 184 targets in 71 seconds for a header-only library; fmt 77; box2d fetches four more projects for its samples. This is the largest avoidable cost in the sweep and each library has its own switch.

9. **Projects that set `CMAKE_FIND_PACKAGE_PREFER_CONFIG`** (SDL_image) change which of two possible answers a lookup gets (question 3).

10. **A config file can need a variable from its consumer.** cpp-lazy's installed config reads `CPP_LAZY_USE_INSTALLED_FMT` at find time. A recipe needs a field for variables to set before the lookup.

11. **`CMAKE_PREFIX_PATH` cannot live in the per-profile toolchain file**, since it differs per dependency, and it must hold the transitive closure, not "this dependency's own dependencies" (configs call `find_dependency`; `.pc` files have `Requires`).

12. **`mud-policy.cmake` does not need the root manifest's names.** The hook never used them: which optional lookups to satisfy is decided by `mud` between passes.

13. **`mud-requests.json` must be written after every request**, not at the end: most informative passes end in a fatal error.

14. **The provider must be a macro, and macros are re-entered.** Nested lookups (a config's `find_dependency`, the hook's own preloading) overwrite every variable the macro set. The spike had this bug once. Anything needed after an inner `find_package` has to be recomputed or derived from the macro's arguments.

15. **The toolchain file needs `CMAKE_OSX_SYSROOT`** (question 5). `toolchain.md` lists what the file sets "only"; this is missing from the list.

## Changes recommended to docs/contracts/interception.md and store.md

### interception.md

| Section | Verdict | Replacement |
|---|---|---|
| The hook: registers a provider through `CMAKE_PROJECT_TOP_LEVEL_INCLUDES` for `find_package` and `FetchContent_MakeAvailable` | **Confirmed** | Add: "The hook file sets its own policy version, so lookups it makes behave the same in a library that declares an old minimum. The provider is a macro; it must not rely on any variable it set before an inner `find_package`." |
| `mud-known.cmake` | **Missing something** | "For each package available to this build: its CMake package names; for each name, the config directory if it has a usable one, and the install prefix; the package's source folder; the CMake package names of everything it was built against, dependencies first; name-map flags (Module mode only; extra aliases); any variables its config needs set." |
| `mud-policy.cmake`: allowlist and root manifest names | **Wrong** (second half) | "The system allowlist, the tool allowlist, and the source folders of `FetchContent` requests to be vendored." Drop the root manifest names. |
| `mud-requests.json` | **Missing something** | Add: "It is rewritten after every lookup, because a pass usually ends in an error. Each entry also records the mode (Config, Module, default), the version asked for, the file that asked, and the imported targets the answer created." |
| `<Name>` known → "Found, from the store, with the built-in search restricted to that one directory" | **Missing something** | "The hook first loads the packages the entry was built against. It then sets `<Name>_ROOT` to the entry's prefix and, if the entry has a usable config for that name, `<Name>_DIR` to its directory, and repeats the lookup with the original arguments and `BYPASS_PROVIDER`. `<Name>_DIR` alone is not enough: a Find module that ships with CMake ignores it. If the name map marks the name Module-only, `CONFIG` is replaced by `MODULE`. If the store copy is not accepted (version, components), the hook answers 'not found' as below; it never lets the built-in search continue." |
| Allowlisted → passed through | **Missing something** | Add a second list: "**Tools**: `PkgConfig`, `Git`, `Perl`, `Python3`, `Python`, `PythonInterp`. Passed through like system packages. `Python3_EXECUTABLE` is set by `mud`; FindPython does not honour the search restrictions." |
| Anything else → "sets `CMAKE_DISABLE_FIND_PACKAGE_<Name>` and lets the built-in search report it missing" | **Wrong** | "The hook writes `<Name>Config.cmake` and `<Name>ConfigVersion.cmake` into `CMAKE_FIND_PACKAGE_REDIRECTS_DIR` (one pair per entry of `NAMES`, if given) and returns. The config sets `<Name>_FOUND` to `FALSE` and `<Name>_NOT_FOUND_MESSAGE` to the help text; the version file accepts any version. CMake looks in that directory first in every mode and stops there. A `REQUIRED` lookup then fails with that message. `CMAKE_DISABLE_FIND_PACKAGE_<Name>` must not be used: set inside a provider it does not affect the lookup in progress." The same correction applies to the fourth bullet of PLAN.md "Dependency interception". |
| `FetchContent`: "maps the declared repository URL (or, failing that, the name)" | **Wrong** (the fallback) | "The hook maps the declared URL. The name is used only when the request declares no URL. A URL that maps to nothing is never answered by name." |
| `FetchContent`: "satisfies the request from the store" | **Missing something** | "It loads the entry's dependencies and then the entry with `GLOBAL`, config file first; adds an alias `x` for each imported target `ns::x` that has none, plus the aliases the name map lists; and calls `FetchContent_SetPopulated` with `SOURCE_DIR` set to `mud`'s source folder for that package." |
| `FetchContent`: unknown → "recorded as a required request and the configure is stopped" | **Confirmed**, and **missing** a third answer | Add: "**Vendored.** When a recipe says so, `mud` fetches the declared URL and revision itself, pins it in the lockfile, and the hook sets `FETCHCONTENT_SOURCE_DIR_<NAME>`. The library builds its own copy. For requests that are not installable packages." |
| Discovery loop, steps 1 to 4 | **Confirmed** | Loop terminated in 1 to 5 passes for all 40. |
| Discovery loop | **Missing something** | Add to step 2: "**The configure failed and no required lookup explains it:** promote the last optional lookup that was refused and maps to a package, warn, and go back to step 1." Add: "After a substituted `FetchContent` request, if target discovery finds no package or a broken one, stop and say that the library needs its 'use the installed copy' option." |
| "Configure is cheap compared with a build, so repeated passes cost little" | **Wrong** for some | "Usually under a second. Libraries with many feature checks take 10 to 40 seconds a pass (SDL3, curl, libsndfile)." |
| "Why optional lookups only see what the root manifest names" | **Confirmed** | Add: "A cached resolution is keyed by the root names that matched one of the library's optional lookups." |
| Name map | **Missing something** | Add two fields per entry: Module-only; target aliases. Add the URL normalisation rule from question 11. |
| What the hook cannot see: pkg-config | **Missing something** | "`PKG_CONFIG_LIBDIR` is the `lib/pkgconfig` and `share/pkgconfig` folders of the transitive closure, plus the generated allowlist folder. `PKG_CONFIG_PATH` is unset. On macOS and Windows no pkg-config is reachable once the search restrictions are on; `mud` either provides one or documents that the route is closed there." |
| What the hook cannot see: CPM | **Missing something** | "`CPM_USE_LOCAL_PACKAGES=ON` works when CPM reaches `FetchContent_MakeAvailable` (CMake 3.30.3 or newer, CPM 0.40 or newer). `CPM_LOCAL_PACKAGES_ONLY=ON` is set as well so that older combinations fail instead of downloading." (Second sentence not run.) |
| What the hook cannot see: bare `find_library`, `ExternalProject`, vendored copies | **Missing something** | Add rows: `FetchContent_Populate`, `file(DOWNLOAD)`, nested `cmake` processes. Answer: "Not interceptable. Dependency configures run with `FETCHCONTENT_FULLY_DISCONNECTED=ON` and without network access." |
| Search restrictions | **Missing something** | Add: `CMAKE_OSX_SYSROOT` set to the SDK path; `CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF`; `CMAKE_IGNORE_PATH` = `/Library/Frameworks;~/Library/Frameworks;/opt/homebrew/Frameworks`; "CMake runs with a scrubbed environment: no `CPATH`, `C_INCLUDE_PATH`, `CPLUS_INCLUDE_PATH`, `LIBRARY_PATH`, `PKG_CONFIG_PATH`, `CMAKE_*_PATH`, `*_ROOT`, `*_DIR`". Change "`CMAKE_PREFIX_PATH` set to the store prefixes of this dependency's own dependencies" to "...of everything this dependency was built against, transitively; passed on the command line, not in the toolchain file". |
| Leak check | **Missing something** | Replace the rule with: "An entry of type `FILEPATH` or `PATH` is a leak when its value exists, is outside the allowed roots, and is not an executable program. Allowed roots also include `mud`'s source folder, the toolchain file, the hook and the state folder. Programs are listed in the entry's metadata as tools used." Add two checks: "After the build, every header in Ninja's dependency log must be inside the allowed roots. After the install, no text file in the prefix may name a path outside them." Add a known limit: "Pickup from the platform SDK is not detected." |
| System allowlist | **Confirmed** for `Threads`, `OpenGL` (the only ones met) | `OpenMP` not met. Linux list not tested. |
| Target discovery, steps 1 to 4 | **Missing something** | Step 2 becomes: "For each, run a probe project that calls `find_package` through the hook; the hook reports the imported targets each lookup created, with nested lookups subtracted. The probe also tests the names `<X>::<X>` and `<X>` for ALIAS targets, which `IMPORTED_TARGETS` does not list. If the probe fails, each package is probed alone and the broken ones are recorded." Add: "Names the name map gives the package that have no usable config are probed in Module mode." Add: "A store entry that contains a shared library is rejected when the profile is static." Step 3 (`.pc` only) was not exercised. |
| Default targets, rule 3 | **Confirmed** | 14 right picks. Count library targets only (protobuf exports executables). |
| Default targets, rule 4 | **Wrong** as worded | "A target named `<X>::<X>` or `<X>`, where `<X>` is the `mud` package name or one of its name-map names, ignoring case." Not "the CMake package name": a prefix can hold several packages (protobuf, Boost). Optional addition, not run as a rule: `<X>::lib<X>`. |
| Default targets, rule 5 | **Confirmed** | |
| (new) | **Missing** | "The generated project links the default targets of the root dependencies and of everything they were built against." |

### store.md

| Section | Verdict | Replacement |
|---|---|---|
| Build key | **Confirmed** as far as tested | The spike used it unchanged. `options` must include the options `mud` passes by default. |
| Building an entry, step 2: configure in `build/<name>-<key>/` | **Confirmed**, with a cost | Each pass of the discovery loop has a different key and so a fresh folder; see the timing note above. |
| Step 4: "Install into `store/<name>-<key>.tmp-<pid>/` with `cmake --install --prefix`" | **Wrong** for files written at install time | "Install with `DESTDIR=<staging folder> cmake --install <build>` and no `--prefix`, so that install scripts see the final prefix; the entry is then `<staging folder>/<final path>`. On Windows, where `DESTDIR` cannot be combined with a drive letter, install with `--prefix <temporary>` and replace the temporary path with the final one in installed text files." (First half run on Catch2; second half not run.) |
| Step 5 before step 6: metadata, then rename | **Confirmed** | Target discovery gave identical results in the temporary folder for all 40. |
| "Configuring for the final path while installing into a temporary one matters: files that record their own location at configure time, such as `.pc` files, then point at the final path." | **Confirmed**, and **missing** the other half | Add: "Files written at install time record the install-time prefix. Catch2's `.pc` files are written that way." |
| Entry metadata | **Missing something** | Add to the example: the source folder (the hook needs it for `FetchContent`); per package, whether it is answered in Config or Module mode; `tools_used`; `vendored`. `default_targets` may be empty. |

### toolchain.md

| Section | Verdict | Replacement |
|---|---|---|
| Toolchain file: "It sets only: ..." | **Missing something** | Add "`CMAKE_OSX_SYSROOT` on macOS, as the SDK path from `xcrun --show-sdk-path`." CMake 4 leaves it empty, the compiler from `xcrun --find clang` then searches `/usr/local`, and libpng's build fails. The SDK version belongs in the profile. |

## Not done

- **Linux and Windows.** Everything ran on one macOS arm64 machine. The draft says the leak check is "the real guard on Linux"; that claim is untested, and question 6 suggests it is weaker than hoped, because `/usr` there plays the part the SDK played here.
- The M1 target is 50 libraries; this is 35. Not tried: Qt, gRPC, OpenSSL, ffmpeg, ICU, HarfBuzz, SFML.
- The freetype / HarfBuzz cycle, and the cycle rule.
- Generating targets from `.pc` files (no library in the set installs only `.pc` files).
- A global `CMAKE_POLICY_VERSION_MINIMUM` through a full build (configure only).
- `CPM_LOCAL_PACKAGES_ONLY`, and CPM on a CMake older than 3.30.3.
- Collecting more than one missing required dependency per pass.
- The text-rewrite fallback for Windows installs.
- Version constraints on lookups. One was observed (CPM asked for fmt 11.0.2, got 12.2.1, accepted); the "store copy rejected" path of the hook never fired.
- `mud`'s pinned CMake, `RelWithDebInfo`, the root project's C++ standard, commit pinning, locks.
- The hook on the user's own project (Wrapped mode). Only dependencies and generated test programs were configured with it.
