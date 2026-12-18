# Acceptance checks

Platform: macOS arm64 (`AppleClang 21.0.0`, Command Line Tools `/Library/Developer/CommandLineTools`, `MacOSX27.3.sdk`, no full Xcode installed), CMake `4.1.2` (`MUD_CMAKE`), Ninja `1.13.1` (`MUD_NINJA`).
Tested commit: `e38ac0a` (`main`), built once in release mode:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
```

Each check ran with a fresh `MUD_HOME` outside the repository and `MUD_REGISTRY=<repo>/registry`. The host ran concurrent background load during measurements, so wall-clock times reflect a shared machine.

## Summary

| Check | Result | Key evidence |
|---|---|---|
| 1. Seven libraries in one project | **PASS** | Cold `dev` build `347.59s` (8 store entries incl. transitive `zlib`), no-op rebuild `0.03s`, `mud run` and `mud test` pass, `--release` build `313.41s`. |
| 2. Homebrew isolation & hostile env | **PASS** | Homebrew has `fmt 12.1.0`, `libpng 1.6.58`, `zlib 1.3.2`. `otool -L` and `.mud-meta.json` show zero Homebrew links/paths; hostile-env rebuild produced identical store keys, metadata, and `otool -L`. |
| 3. Two concurrent builds (3 trials) | **PASS** | All 3 trials exited `0` for both copies, built each of the 8 libraries once, left 8 complete store entries and an empty `MUD_HOME/build/`. |
| 4. Previously failing libraries | **3/4 PASS** (`qt` **FAIL**) | `libtiff` (`59.89s`), `brotli` (`95.09s`), and `rapidjson` (`11.83s`) built, linked, and ran cleanly. `qt` failed on CLT-only macOS (`Can't determine Xcode version`); bypassing that hit missing `Cups::Cups` at generate time after 8 speculative promotion passes (`784.7s`). |
| 5. `mud` builds itself | **PASS** | Wrapped `mud build` with no manifest built all 89 targets (`122.20s`), `mud run -- --version` ran `.mud/build/dev/mud`, and `env -u MUD_REGISTRY mud test unit` passed all 500 unit test cases (`163.27s`). |

---

## Check 1: Seven libraries in one project

### Commands

```sh
export MUD="$REPO/build/mud"
export MUD_HOME=/private/tmp/mud-acc/check1/home
export MUD_REGISTRY="$REPO/registry"
export MUD_CMAKE=$(which cmake)
export MUD_NINJA=$(which ninja)

mud new game && cd game
mud add fmt
mud add spdlog
mud add sdl3
mud add glfw
mud add nlohmann-json
mud add catch2 --dev
mud add libpng
```

Resulting `mud.toml` (unedited):

```toml
[package]
name = "game"
version = "0.1.0"
cpp = 20

[dependencies]
fmt = "12.2.1"
spdlog = "1.17.0"
sdl3 = "3.4.22"
glfw = "3.5.1"
nlohmann-json = "3.12.0"
libpng = "1.6.59"

[dev-dependencies]
catch2 = "3.16.1"
```

`src/main.cpp` exercises `sdl3` (`SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy")` + `SDL_Init(SDL_INIT_VIDEO)` + `SDL_GetVersion()` + `SDL_GetCurrentVideoDriver()`), `glfw` (`glfwGetVersion` + `glfwGetVersionString`), `libpng` (2x2 RGBA PNG encoded to a memory buffer via `png_set_write_fn` with PNG signature verification and `PNG_LIBPNG_VER_STRING`), `nlohmann-json` (serializing the report), `fmt` (`fmt::format`, `fmt::print`), and `spdlog` (`spdlog::info`).

`tests/basic.cpp` uses Catch2 (`TEST_CASE` / `REQUIRE`) with `Catch::Session().run(argc, argv)` (see note #5 under Problems found: `mud` defaults `catch2` to `Catch2::Catch2` rather than `Catch2::Catch2WithMain`).

### Output (shortened)

```text
$ /usr/bin/time -p "$MUD" build
    Fetching catch2 3.16.1
   Resolving catch2 3.16.1
    Building catch2 3.16.1
    Fetching fmt 12.2.1
    ...
    Fetching libpng 1.6.59
   Resolving libpng 1.6.59
    Fetching zlib 1.4
   Resolving zlib 1.4
    Building zlib 1.4
    Building libpng 1.6.59
    ...
    Fetching spdlog 1.17.0
   Resolving spdlog 1.17.0
    Building spdlog 1.17.0
 Configuring game v0.1.0 (dev)
    Building game v0.1.0 (dev)
[1/4] Building CXX object CMakeFiles/test_basic.dir/.../tests/basic.cpp.o
[2/4] Linking CXX executable bin/test_basic
[3/4] Building CXX object CMakeFiles/bin_game.dir/.../src/main.cpp.o
[4/4] Linking CXX executable bin/game
    Finished dev in 347.59s
real 347.61

$ /usr/bin/time -p "$MUD" build
    Building game v0.1.0 (dev)
ninja: no work to do.
    Finished dev in 0.03s
real 0.05

$ "$MUD" run
     Running .mud/build/dev/bin/game
{"fmt":120201,"glfw":"3.5.1","glfw_string":"3.5.1 Cocoa NSGL Null EGL OSMesa monotonic","libpng":"1.6.59","png_bytes":82,"sdl3":"3.4.22","sdl_driver":"dummy"}
[2026-12-19 02:58:24.423] [info] all six runtime libraries ok (png=82 bytes)

$ "$MUD" test
     Testing 1 test
1/1 Test #1: basic ............................   Passed    0.29 sec
100% tests passed, 0 tests failed out of 1

$ /usr/bin/time -p "$MUD" build --release
   Resolving catch2 3.16.1
    Building catch2 3.16.1
    ...
 Configuring game v0.1.0 (release)
    Building game v0.1.0 (release)
    Finished release in 313.41s
real 313.43
```

- First build (`dev`, cold `MUD_HOME`): `347.59s` (`real 347.61s`).
- Second build (`dev`, nothing changed): `0.03s` (`real 0.05s`).
- Release build (`--release`): `313.41s` (`real 313.43s`; reused fetched sources in `MUD_HOME/src/`, built 8 separate `Release`-profile store entries). `mud run --release` and `mud test --release` both passed.
- `mud.lock` gained transitive `zlib 1.4`. `MUD_HOME/build/` was empty after both builds.

---

## Check 2: Homebrew isolation and hostile environment

### Homebrew packages present on the machine

```sh
$ brew list --versions | grep -E '^(fmt|spdlog|sdl|glfw|nlohmann|catch|libpng|zlib)'
fmt 12.1.0
libpng 1.6.58
sdl2 2.32.10
zlib 1.3.2
zlib-ng-compat 2.3.3_1
```

Of the seven libraries plus `zlib`, Homebrew has `fmt` (`12.1.0`, linked in `/opt/homebrew/{include,lib}`), `libpng` (`1.6.58`, linked in `/opt/homebrew/{include,lib}`), and `zlib` (`1.3.2`, keg-only under `/opt/homebrew/opt/zlib/{include,lib}`, plus `zlib-ng-compat`). Homebrew also has `git 2.56.1` and `libusb 1.0.30` installed. Homebrew does not have `spdlog`, `sdl3`, `glfw`, `nlohmann-json`, or `catch2`.

### Clean build binary linkage and store metadata

`otool -L` on `.mud/build/dev/bin/game` (identical library set for `bin/test_basic` and `release/bin/game`):

```text
/usr/lib/libSystem.B.dylib
/usr/lib/libc++.1.dylib
/usr/lib/libobjc.A.dylib
/System/Library/Frameworks/{AppKit,AudioToolbox,AVFoundation,Carbon,Cocoa,CoreAudio,CoreFoundation,CoreGraphics,CoreHaptics,CoreMedia,CoreServices,CoreVideo,ForceFeedback,Foundation,GameController,IOKit,Metal,QuartzCore,UniformTypeIdentifiers}.framework
```

Zero `/opt/homebrew` or `/usr/local` dylibs appear. Every dev store entry's `.mud-meta.json`:

| Store entry | `deps` | `tools_used` | `system_paths` | `optional_not_found` |
|---|---|---|---|---|
| `catch2-e624ffd856f3b980` | — | — | `MacOSX27.3.sdk` | — |
| `fmt-e93a916365da5761` | — | — | `MacOSX27.3.sdk` | — |
| `glfw-f095a88985e71b4c` | — | — | `MacOSX27.3.sdk` | — |
| `libpng-af74edb5755adc41` | `zlib` | `AWK: /usr/bin/awk` | `MacOSX27.3.sdk` | — |
| `nlohmann-json-e4f5fa490526dadd` | — | — | `MacOSX27.3.sdk` | — |
| `sdl3-397403d9319ac974` | — | `GIT_EXECUTABLE: /usr/bin/git` | `MacOSX27.3.sdk` + 3 SDK frameworks | `LibUSB` |
| `spdlog-e129824fc800a69f` | `fmt` | — | `MacOSX27.3.sdk` | — |
| `zlib-03941b31e79877e6` | — | — | `MacOSX27.3.sdk` | — |

`sdl3` used `/usr/bin/git` (not Homebrew's `/opt/homebrew/bin/git`) and refused Homebrew's `libusb`.

### Hostile environment rebuild

Copied `mud.toml`, `mud.lock`, `src/main.cpp`, and `tests/basic.cpp` to a fresh directory with a fresh `MUD_HOME` and set:

```sh
BREW=$(brew --prefix)
export CMAKE_PREFIX_PATH="$BREW:$BREW/opt/zlib"
export CPATH="$BREW/include:$BREW/opt/zlib/include"
export LIBRARY_PATH="$BREW/lib:$BREW/opt/zlib/lib"
export PKG_CONFIG_PATH="$BREW/lib/pkgconfig:$BREW/share/pkgconfig:$BREW/opt/zlib/lib/pkgconfig"
"$MUD" build && "$MUD" run && "$MUD" test
```

Result: `Finished dev in 432.98s`, `mud run` and `mud test` passed. Verification against Check 1 `dev`:

```text
Count: clean=8, hostile=8, exact_match=True
  catch2        : clean=catch2-e624ffd856f3b980 hostile=catch2-e624ffd856f3b980 full_key_match=True meta_match=True
  fmt           : clean=fmt-e93a916365da5761 hostile=fmt-e93a916365da5761 full_key_match=True meta_match=True
  glfw          : clean=glfw-f095a88985e71b4c hostile=glfw-f095a88985e71b4c full_key_match=True meta_match=True
  libpng        : clean=libpng-af74edb5755adc41 hostile=libpng-af74edb5755adc41 full_key_match=True meta_match=True
  nlohmann-json : clean=nlohmann-json-e4f5fa490526dadd hostile=nlohmann-json-e4f5fa490526dadd full_key_match=True meta_match=True
  sdl3          : clean=sdl3-397403d9319ac974 hostile=sdl3-397403d9319ac974 full_key_match=True meta_match=True
  spdlog        : clean=spdlog-e129824fc800a69f hostile=spdlog-e129824fc800a69f full_key_match=True meta_match=True
  zlib          : clean=zlib-03941b31e79877e6 hostile=zlib-03941b31e79877e6 full_key_match=True meta_match=True
otool -L bin/game IDENTICAL
otool -L bin/test_basic IDENTICAL
```

---

## Check 3: Two concurrent builds (three trials)

Each trial created a fresh `MUD_HOME` and two clean copies (`game-a`, `game-b`) of the pre-build `game` project (`mud.toml`, `mud.lock` without `zlib`, `src/main.cpp`, `tests/basic.cpp`), started `mud build` in both simultaneously, and verified exit codes, `Building <lib>` counts across both logs, store contents, absence of partial/staging artifacts, and `mud run` + `mud test` in both copies.

| Trial | Exit A / B | Time A / B | Built by A / B | Total builds per lib | Store entries (missing meta) | `MUD_HOME/build` | `run` & `test` (A, B) |
|---|---|---|---|---|---|---|---|
| 1 | `0` / `0` | `133.22s` / `164.39s` | 2 (`sdl3`, `spdlog`) / 6 | `1` for all 8 | `8` (`0`) | empty (`0`) | pass / pass |
| 2 | `0` / `0` | `306.05s` / `306.05s` | 3 (`catch2`, `fmt`, `glfw`) / 5 | `1` for all 8 | `8` (`0`) | empty (`0`) | pass / pass |
| 3 | `0` / `0` | `168.17s` / `185.53s` | 8 / 0 | `1` for all 8 | `8` (`0`) | empty (`0`) | pass / pass |

In all 3 trials, the 8 store directory names matched Checks 1 and 2, `MUD_HOME/src` held 8 directories, `MUD_HOME/resolved` held 8 files, and zero `.tmp`/`.staging` files remained anywhere under `MUD_HOME`.

Excerpt from Trial 1 (`game-a`):

```text
    Fetching fmt 12.2.1
     Waiting for fmt 12.2.1, which another mud process is fetching
     Waiting for fmt 12.2.1, which another mud process is building
   Resolving fmt 12.2.1
    ...
    Fetching sdl3 3.4.22
     Waiting for sdl3 3.4.22, which another mud process is fetching
   Resolving sdl3 3.4.22
    Building sdl3 3.4.22
```

(See Problem #4 below: waiting processes still execute a redundant CMake configure on `Resolving` after the lock clears, and print `Fetching` before acquiring the fetch lock.)

---

## Check 4: Previously failing libraries (`libtiff`, `brotli`, `rapidjson`, `qt`)

Each library was tested in its own scratch project and fresh `MUD_HOME` (`mud new try-<name> && mud add <name>`) with a consumer `src/main.cpp` calling the library's API.

| Library | Version | Result | Time | Notes |
|---|---|---|---|---|
| `libtiff` | `4.7.2` | **PASS** | `59.89s` | In-tree `FindCMath.cmake` now works. Linked `TIFF::tiff`; printed `LIBTIFF, Version 4.7.2`; `otool -L` only `libSystem` + `libc++`. |
| `brotli` | `1.2.1` | **PASS** | `95.09s` | Generated `lib/cmake/mud-generated` from `.pc` files (`brotli::libbrotli{common,dec,enc}`). Roundtrip encode/decode passed (`enc=1002001 dec=1002001`); `otool -L` only `libSystem` + `libc++`. |
| `rapidjson` | `1.1.0` | **PASS** | `11.83s` | Generated `rapidjson-mud` (`rapidjson::RapidJSON` `INTERFACE_LIBRARY`) from `RapidJSON.pc` alongside target-less `RapidJSONConfig.cmake`. Parsed JSON (`rapidjson ok=42`); `otool -L` only `libc++` + `libSystem`. |
| `qt` | `6.12.1` | **FAIL** | `44.3s` (default) / `784.7s` (diagnostic) | Previous symlinked `MUD_HOME` and `QtBuildInternals` blockers are fixed. Default fails at `QtPublicAppleHelpers.cmake:1100` (Xcode check on CLT-only macOS). With `QT_NO_XCODE_MIN_VERSION_CHECK = true`, fails at CMake generate on `Cups::Cups` after 8 speculative promotion passes. |

### `libtiff`, `brotli`, `rapidjson` output (shortened)

```text
# libtiff
    Finished dev in 59.89s
     Running .mud/build/dev/bin/try-libtiff
LIBTIFF, Version 4.7.2

# brotli
    Finished dev in 95.09s
     Running .mud/build/dev/bin/try-brotli
enc=1002001 dec=1002001 roundtrip=hello brotli via mudskipper!

# rapidjson
    Finished dev in 11.83s
     Running .mud/build/dev/bin/try-rapidjson
rapidjson ok=42
```

### `qt` failure details

1. **Default (`mud add qt && mud build`):** `mud` canonicalized even a symlinked `MUD_HOME=/tmp/...` to `/private/tmp/...` and passed `QtBuildInternals` setup, then failed in `44.3s`:

```text
CMake Error at cmake/QtPublicAppleHelpers.cmake:1100 (message):
  Can't determine Xcode version.  Is Xcode installed? Error details:
Call Stack (most recent call first):
  cmake/QtBuildHelpers.cmake:500 (_qt_internal_check_apple_sdk_and_xcode_versions)
  ...
  CMakeLists.txt:36 (qt_internal_qtbase_build_repo)
error: configuring `qt` failed
```

This host has `/Library/Developer/CommandLineTools` only (`xcodebuild -version` errors because full `Xcode.app` is not installed).

2. **Diagnostic follow-up (`qt = { version = "6.12.1", options = { QT_NO_XCODE_MIN_VERSION_CHECK = true } }`):**
   Qt completed CMake configure (`Qt is now configured for building`, `CUPS ... no`) and failed during CMake generation on every pass with:

```text
CMake Warning at cmake/QtFindPackageHelpers.cmake:168 (find_package):
  Found package configuration file:
    .../CMakeFiles/pkgRedirects/CupsConfig.cmake
  but it set Cups_FOUND to FALSE ...
  mud: package Cups is not a dependency of this build
...
CMake Error at cmake/QtTargetHelpers.cmake:196 (target_link_libraries):
  Target "PrintSupport" links to:
    Cups::Cups
  but the target was not found.
Call Stack (most recent call first):
  src/printsupport/CMakeLists.txt:53 (qt_internal_extend_target)
```

Before failing, `mud`'s discovery loop ran 8 passes over `784.7s`, printing `warning: guessing that qt needs <pkg>` and fetching/building 8 unrelated packages (`libpng`, `zlib`, `libjpeg-turbo`, `harfbuzz`, `freetype`, `brotli`, `pcre2`, `zstd`) while hitting the exact same `Cups::Cups` error on every pass.

---

## Check 5: `mud` builds itself

### Commands and output (shortened)

```sh
git clone "$REPO" /private/tmp/mud-acc/check5/mudskipper
cd /private/tmp/mud-acc/check5/mudskipper

$ "$MUD" build
 Configuring mudskipper (dev)
    Building mudskipper (dev)
[1/89] Building C object CMakeFiles/mud_miniz.dir/third_party/miniz/miniz.c.o
...
[76/89] Linking CXX executable mud
[88/89] Linking CXX executable mud_unit
    Finished dev in 122.20s

$ "$MUD" test unit   # with MUD_REGISTRY exported in environment
1/1 Test #1: unit .............................***Failed  110.97 sec
.../tests/unit/index/builtin_test.cpp:11: FATAL ERROR: REQUIRE_FALSE( mud::get_env("MUD_REGISTRY").has_value() ) is NOT correct!
[doctest] test cases:   500 |   499 passed | 1 failed | 0 skipped

$ env -u MUD_REGISTRY "$MUD" test unit
1/1 Test #1: unit .............................   Passed  163.27 sec
100% tests passed, 0 tests failed out of 1

$ "$MUD" run -- --version
     Running .mud/build/dev/mud
mud 0.0.1
```

No changes to `CMakeLists.txt` and no root `mud.toml` are needed: `mud` drives the repository's existing `CMakeLists.txt` unmodified in wrapped mode, builds `mud` and `mud_unit`, selects `.mud/build/dev/mud` for `mud run`, and passes all 500 unit test cases when `MUD_REGISTRY` is unset. The single failure under `MUD_REGISTRY=<repo>/registry` comes from `tests/unit/index/builtin_test.cpp:11`, which intentionally asserts that `MUD_REGISTRY` is unset when testing the compiled-in index.

---

## Problems found in `mud`

Listed most important first.

### 1. Discovery loop speculatively builds every refused optional index dependency on unrelated configure/generate failures

In `src/deps/discovery.cpp:195-215`, whenever CMake fails (`input.configure_failed`) and no `REQUIRED` lookup failed, `decide_pass` walks backwards over refused optional lookups and promotes the first matching index package, rebuilding and re-configuring one optional dependency per pass. On `qt` (with `QT_NO_XCODE_MIN_VERSION_CHECK = true`), an unrelated CMake generate error (`Target "PrintSupport" links to: Cups::Cups`) caused `mud` to spend `784.7s` fetching and building 8 unrelated packages (`libpng`, `zlib`, `libjpeg-turbo`, `harfbuzz`, `freetype`, `brotli`, `pcre2`, `zstd`) across 8 passes while repeating the identical error every time.

**Reproduction:** Create a local git dependency whose `CMakeLists.txt` runs `find_package(fmt QUIET)`, `find_package(ZLIB QUIET)`, and then `message(FATAL_ERROR "unrelated failure")` (or links a nonexistent target `Missing::Target`), add it to `mud.toml`, and run `mud build`. `mud` fetches and builds both `zlib` and `fmt` before surfacing `"unrelated failure"`.

### 2. `Cups` is missing from macOS `system_allowlist`, blocking `qt` `PrintSupport`

`src/intercept/intercept.cpp:343` allowlists `{"Threads", "OpenGL", "OpenMP", "Iconv", "Intl", "Backtrace"}` on macOS, omitting `Cups` even though `libcups.tbd` ships in the macOS SDK (`/Library/Developer/CommandLineTools/SDKs/MacOSX*.sdk/usr/lib/libcups.tbd`) and CMake ships `FindCups.cmake`. `mud`'s hook writes a `CupsConfig.cmake` stub setting `Cups_FOUND = FALSE`, so Qt's `PrintSupport` (which links `Cups::Cups` unconditionally under `CONDITION MACOS` at `src/printsupport/CMakeLists.txt:53`) fails CMake generation.

**Reproduction:** Add a dependency calling `find_package(Cups REQUIRED)` (or `qt` with `options = { QT_NO_XCODE_MIN_VERSION_CHECK = true }`) on macOS and run `mud build`.

### 3. `registry/qt.toml` fails on Command-Line-Tools-only macOS hosts

On macOS machines with Command Line Tools (`/Library/Developer/CommandLineTools`) and no full `Xcode.app`, `mud add qt && mud build` fails in `44.3s` at `cmake/QtPublicAppleHelpers.cmake:1100` (`Can't determine Xcode version. Is Xcode installed?`).

**Reproduction:** On a CLT-only macOS machine, run `mud new try-qt && cd try-qt && mud add qt && mud build`.

### 4. Concurrent waiting processes run a redundant CMake configure after the entry lock clears (and print `Fetching` before locking)

In `src/deps/engine.cpp:452-585`, when process B waits in `lock_entry` while process A builds a library, process B does not re-check `resolved/` or `read_entry` after acquiring the lock; it runs `reset_entry` and a full `cmake` configure (`Resolving <lib>`), only to find `*existing` at line 579 and discard the build directory (adding ~31s on `sdl3` in Trial 1). Separately, `src/deps/engine.cpp:334-339` prints `Fetching <lib>` before calling `ensure_source`, so waiters emit `Fetching <lib>` immediately before `Waiting for <lib>, which another mud process is fetching`.

**Reproduction:** Start two `mud build` processes simultaneously against a fresh `MUD_HOME` for a project depending on `sdl3`; observe the waiting process printing `Fetching sdl3`, `Waiting for sdl3 ...`, and then running a full `Resolving sdl3` configure after the first process finishes building `sdl3`.

### 5. `catch2` default target omits `main` (`Catch2::Catch2` instead of `Catch2::Catch2WithMain`)

`registry/catch2.toml` sets no `targets`, so `mud` selects `Catch2::Catch2` as the default target. A standard Catch2 v3 test file with `TEST_CASE(...)` and no custom `main()` fails linking with `Undefined symbols: _main` unless the user either adds `targets = ["Catch2::Catch2WithMain"]` in `mud.toml` or writes a custom `Catch::Session().run(argc, argv)` `main()`.

**Reproduction:** `mud new t && cd t && mud add catch2 --dev`, create `tests/basic.cpp` with `#include <catch2/catch_test_macros.hpp>` and `TEST_CASE("a") { REQUIRE(1 == 1); }`, and run `mud test`.

### 6. Minor observations

- **Transitive `ZLIB::ZLIB` in `MUD_DEP_TARGETS`:** In Check 1, `.mud/gen/mud-deps.cmake` still includes `"ZLIB::ZLIB"` directly in `MUD_DEP_TARGETS` even though `zlib` is only a transitive dependency of `libpng`, exposing transitive headers/targets to the consumer.
- **`--release` rebuilds all dependencies on macOS:** `mud` builds dependencies as `RelWithDebInfo` for `dev` and `Release` for `--release` (matching `docs/guide.md`, differing from `PLAN.md`'s note that non-MSVC dependencies use `RelWithDebInfo` for both to avoid building twice).
- **`libtiff` `system_paths` records SDK `liblzma.tbd`:** `libtiff`'s `.mud-meta.json` lists `liblzma` in `optional_not_found` while `system_paths` records `LIBLZMA_LIBRARY_RELEASE` pointing to `MacOSX27.3.sdk/usr/lib/liblzma.tbd` (not linked into the consumer binary).
- **`tests/unit/index/builtin_test.cpp:11`:** Fails when `MUD_REGISTRY` is set in the caller's environment because `mud test` passes the caller's environment to test binaries and the test asserts `!mud::get_env("MUD_REGISTRY").has_value()`.
