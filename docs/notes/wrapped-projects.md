# Wrapped Mode Measurement (30 Open-Source Projects)

Platform: macOS arm64 (AppleClang 21.0.0, `MacOSX27.3.sdk`), CMake 4.1.2 (`MUD_CMAKE`), Ninja 1.13.1 (`MUD_NINJA`), one shared `MUD_HOME`, `MUD_REGISTRY=registry/`.

Summary across **30** real open-source C/C++ CMake applications and tools:

- **13 / 30** build with **no manifest** (`fastfetch`, `cmark`, `tidy-html5`, `nanomq`, `zopfli`, `libarchive`, `quickjs-ng`, `luau`, `wabt`, `squirrel`, `cppcheck`, `uncrustify`, `HiGHS`).
- **7 / 30** build **with a manifest** (`ninja`, `btop`, `lighttpd`, `flac`, `exiv2`, `Craft`, `jsonnet`); 2 of these (`Craft`, `jsonnet`) failed on standard `mud add <name>` and required manifest workarounds for `mud` bugs.
- **10 / 30** fail to build:
  - **4** blocked by **a problem in `mud`**: `civetweb`, `upx`, `SkyEmu`, `textadept` (`textadept` also has unindexed downstream `FetchContent` deps after UI detection).
  - **6** blocked by **a missing library in the index**: `ccache`, `woof`, `devilutionX`, `neovim`, `angband`, `timg` (`angband` and `timg` also hit `mud`'s unreachable `PkgConfig` on macOS).
  - **0** failed to build solely because the project itself is broken or needs something unavailable (though `angband`'s default X11 frontend is unavailable on macOS before selecting GCU, `flac` needs `INSTALL_MANPAGES = false` in a git checkout without `pandoc`, `libarchive` has 3 upstream zip/lzma test failures without zlib/liblzma, and `Craft`'s GUI binary crashes headless on `mud run`).

Notes on timings: wall-clock times reflect shared host CPU load and include cold dependency builds the first time a library enters the shared `MUD_HOME` store. Builds were capped at 8 minutes (480s) and `mud test` at 240s. Repositories with `.gitmodules` (`nanomq`, `upx`, `quickjs-ng`, `wabt`) were shallow-cloned with submodules (for `nanomq`, `nng` and `nanomq_cli/nftp-codec` only, because optional nested `extern/l8w8jwt/lib/chillbuff` requires `git-lfs`).

## Results

| # | Project & Tag | Category | What was needed | Build | Test | Run | Time | Failure cause & class |
|---|---|---|---|---|---|---|---|---|
| 1 | `fastfetch` (`fastfetch-cli/fastfetch`, `2.73.0`) | CLI tool | Nothing | pass | no tests | pass (`--bin fastfetch -- --version`) | 51.8s | — |
| 2 | `cmark` (`commonmark/cmark`, `0.31.2`) | CLI tool | Nothing | pass | pass (5/5) | pass (`--version`) | 5.6s build, 10.3s test | — |
| 3 | `tidy-html5` (`htacg/tidy-html5`, `5.8.0`) | CLI tool (old `2.8.12`) | Nothing | pass | no tests | pass (`--version`) | 5.8s | — |
| 4 | `nanomq` (`nanomq/nanomq`, `0.25.7`) | Server (old `2.8.12...3.10`, submodules) | Nothing (submodules `nng`, `nftp-codec`) | pass | no tests | pass (`--bin nanomq -- --help`) | 11.1s | — |
| 5 | `zopfli` (`google/zopfli`, `zopfli-1.0.3`) | Compression (old `2.8.11`) | Nothing | pass | no tests | pass (`--bin zopfli -- -h`) | 1.6s | — |
| 6 | `libarchive` (`libarchive/libarchive`, `v3.8.11`) | Compression (large) | Nothing | pass | fail (1134/1137) | pass (`--bin bsdtar -- --version`) | 73.8s build, 198.0s test | **Project / unavailable** (test only): 3 zip/lzma tests (`compat_zip_5`, `compat_zip_7`, `read_format_zip_lzma_alone_large_size`) do not skip when built without zlib/liblzma. |
| 7 | `quickjs-ng` (`quickjs-ng/quickjs`, `v0.18.0`) | Interpreter (submodules) | Nothing | pass | no tests | pass (`--bin qjs_exe -- --help`) | 19.4s | — |
| 8 | `luau` (`luau-lang/luau`, `0.751`) | Interpreter (large) | Nothing | pass | no tests | pass (`--bin Luau.Repl.CLI -- --help`) | 282.8s | — |
| 9 | `wabt` (`WebAssembly/wabt`, `1.0.42`) | Interpreter/VM (submodules) | Nothing | pass | no tests | pass (`--bin wat2wasm -- --version`) | 65.2s | — |
| 10 | `squirrel` (`albertodemichelis/squirrel`, `v3.2`) | Interpreter (old `3.4`) | Nothing | pass | no tests | pass (`--bin sq -- -v`) | 1.8s | — |
| 11 | `cppcheck` (`danmar/cppcheck`, `2.23.1`) | Analysis tool (large) | Nothing | pass | no tests | pass (`--bin cppcheck -- --version`) | 26.4s | — |
| 12 | `uncrustify` (`uncrustify/uncrustify`, `uncrustify-0.84.0`) | Formatter / test suite | Nothing | pass | timeout (2/14 before 240s) | pass (`--version`) | 34.9s build, 240.0s test | Test timeout only: `c-sharp` and `c` passed; `#3: cpp` exceeded 240s debug test cap. |
| 13 | `HiGHS` (`ERGO-Code/HiGHS`, `v1.16.1`) | Solver / benchmark (large) | Nothing | pass | pass (3/3) | pass (`--version`) | 31.1s build, 4.6s test | — |
| 14 | `ninja` (`ninja-build/ninja`, `v1.13.2`) | CLI tool (`FetchContent`) | Manifest: `googletest` | pass (nomani fail) | pass (1/1) | pass (`--bin ninja -- --version`) | 2.3s nomani; 202.5s cold build, 5.0s test | No-manifest fail (**problem in `mud`** #2): `FetchContent_MakeAvailable(googletest)` blocked by hook. Passes with `mud add googletest`. |
| 15 | `btop` (`aristocratos/btop`, `v1.4.8`) | CLI tool (`FetchContent`) | Manifest: `googletest` | pass (nomani fail) | pass (3/3) | pass (`--version`) | 2.5s nomani; 17.7s build (cached gtest), 0.2s test | No-manifest fail (**problem in `mud`** #2): `FetchContent_MakeAvailable(googletest)` blocked by hook. Passes with `mud add googletest`. |
| 16 | `lighttpd` (`lighttpd/lighttpd1.4`, `lighttpd-1.4.85`) | Server | Manifest: `pcre2`, `zlib` | pass (nomani fail) | pass (9/9) | pass (`--bin lighttpd -- -v`) | 14.9s nomani; 49.6s cold build, 6.6s test | No-manifest fail: `pcre2.h couldn't be found`. Passes with `mud add pcre2` and `mud add zlib`. |
| 17 | `flac` (`xiph/flac`, `1.5.0`) | Compression | Manifest: `libogg`; option `INSTALL_MANPAGES = false` | pass (nomani fail) | timeout (8/10 before 240s) | pass (`--bin flac -- --version`) | 1.2s nomani; 11.7s ogg + 5.8s build, 240.0s test | No-manifest fail: `Could NOT find Ogg`. With `libogg`, git checkout needs `INSTALL_MANPAGES = false` (no `pandoc`). Test `#9: streams` exceeded 240s debug cap. |
| 18 | `exiv2` (`Exiv2/exiv2`, `v0.28.9`) | Image tool | Manifest: `zlib`, `expat`, `brotli`; option `EXIV2_ENABLE_INIH = false` | pass (nomani fail) | fail (4/5 suites; 532/533 lens tests) | pass (`--bin exiv2 -- --version`) | 9.3s nomani; 24.0s deps + 180.2s build, 157.4s test | No-manifest fail: `ZLIB` required; `inih` missing from index (disabled via `EXIV2_ENABLE_INIH = false`, causing 1 INI-config test failure in `lensTests`). |
| 19 | `Craft` (`fogleman/Craft`, `v1.0`) | Game (old `2.8`) | Manifest: `curl` with `options = { CURL_DISABLE_LDAP = true }` | pass with workaround (bare `curl` fail; split across 480s cap) | no tests | fail headless (SIGSEGV, rc 139) | 1.3s nomani; 215.1s bare curl fail; 480.0s + 274.5s build | Bare `mud add curl` fails (**problem in `mud`** #6: `curl installs no CMake package` from `find_dependency(LDAP MODULE)` interception). With `CURL_DISABLE_LDAP = true`, cold `curl` + `-O3` `glew.c` exceeded 480s at `[34/36]` and linked on resume; GUI app crashes headless without OpenGL display. |
| 20 | `jsonnet` (`google/jsonnet`, `v0.22.0`) | Interpreter (`FetchContent`) | Manifest: `cpp = 17`, `googletest` with `aliases = { gtest = "GTest::gtest", gmock = "GTest::gmock", gtest_main = "GTest::gtest_main" }` | pass with workarounds (nomani & bare `googletest` fail) | timeout (58/59 before 240s) | pass (`--bin jsonnet -- --version`) | 0.5s nomani; 25.2s + 29.5s failed builds; 185.4s build, 240.0s test | No-manifest fail (**problem in `mud`** #2). Bare `mud add googletest` fails on **problems in `mud`** #7 (missing `gtest` short aliases) and #8 (`CMAKE_CXX_STANDARD 20` default breaks C++17 `char32_t` stream test). Test `#59: regression_test` exceeded 240s cap. |
| 21 | `civetweb` (`civetweb/civetweb`, `v1.16`) | Server (old `3.3.0`) | None possible | fail | — | — | 4.8s | **Problem in `mud`** (#1): `CMakeLists.txt:25` sets `CMAKE_DISABLE_SOURCE_CHANGES ON`; `mud-hook.cmake:307` fails writing `.mud/hook/dev/requests.json` inside source tree. |
| 22 | `upx` (`upx/upx`, `v5.3.1`) | Compression (submodules) | None possible | fail | — | — | 0.3s | **Problem in `mud`** (#1): `misc/cmake/functions.cmake:29` sets `CMAKE_DISABLE_SOURCE_CHANGES ON`; `mud-hook.cmake:25` fails writing `.mud/hook/dev/requests.json` on `project()`. |
| 23 | `SkyEmu` (`skylersaleh/SkyEmu`, `v5`) | Emulator | Tried `CMAKE_OBJC_COMPILER = "/usr/bin/clang"` | fail | — | — | 1.6s nomani; 37.1s with OBJC option | **Problem in `mud`** (#4 then #1): fails at `CMakeLists.txt:10` (`project(SkyEmu OBJC C CXX)`) with `No CMAKE_OBJC_COMPILER could be found`; after setting `CMAKE_OBJC_COMPILER`, hits `CMAKE_DISABLE_SOURCE_CHANGES ON` in `src/openssl/CMakeLists.txt:30`. |
| 24 | `textadept` (`orbitalquark/textadept`, `textadept_13.1`) | Editor (`FetchContent`) | None possible | fail | — | — | 1.2s | **Problem in `mud`** (#5): `CMakeLists.txt:38` (`find_package(Curses)`) is refused by hook despite Apple SDK `libncurses.tbd`, failing with `No suitable UI found.` (Downstream `FetchContent` deps `lua`/`scintilla`/`scinterm`/`lpeg` are also missing from index.) |
| 25 | `ccache` (`ccache/ccache`, `v4.14.4`) | CLI tool (`FetchContent`) | Tried `zstd`, `ENABLE_TESTING = false`, `REDIS_STORAGE_BACKEND = false` | fail | — | — | 17.4s nomani; 51.2s with zstd | **Missing library in the index**: requires `xxhash` (`cmake/Dependencies.cmake:29` -> `FetchContent_MakeAvailable(Xxhash)` blocked by hook); `xxhash` (and optional `doctest`/`hiredis`) are not in `registry/`. |
| 26 | `woof` (`fabiangreffrath/woof`, `woof_16.0.0`) | Game | Tried `sdl3`, `libsndfile` | fail | — | — | 2.0s nomani; 200.4s cold sdl3+sndfile | **Missing library in the index**: `sdl3` and `libsndfile` resolve cleanly from index, then `CMakeLists.txt:121` (`find_package(OpenAL REQUIRED)`) fails because `openal-soft` is not in `registry/`. |
| 27 | `devilutionX` (`diasurgical/devilutionX`, `1.5.5`) | Game (large, `FetchContent`) | — | fail | — | — | 2.0s | **Missing library in the index**: `CMake/Dependencies.cmake:37` (`find_package(SDL2 REQUIRED)`) fails; `SDL2` (plus `SDL2_image`, `bzip2`, `libsodium`, `SDL_audiolib`) are not in `registry/` (only `sdl3` is). |
| 28 | `neovim` (`neovim/neovim`, `v0.13.0`) | Editor (large) | — | fail | — | — | 0.7s | **Missing library in the index**: `CMakeLists.txt:196` fails with `Failed to find a Lua 5.1-compatible interpreter` (`luajit`/Lua 5.1, `lpeg`, `msgpack`, `tree-sitter`, `unibilium`, `utf8proc` are not in `registry/`). |
| 29 | `angband` (`angband/angband`, `4.2.6`) | Game | Tried `SUPPORT_GCU_FRONTEND = true` | fail | — | — | 2.1s nomani; 1.3s with GCU option | **Missing library in the index** + **`mud` macOS `PkgConfig` limit** (#3): default selects `X11` (unavailable on macOS); `SUPPORT_GCU_FRONTEND = true` fails on `find_package(PkgConfig REQUIRED)` (`pkg-config` unreachable under `mud`'s macOS `PATH`) and needs `ncursesw` (not in index; `SDL2` also missing). |
| 30 | `timg` (`hzeller/timg`, `v1.6.3`) | Image tool | — | fail | — | — | 1.4s | **Missing library in the index** + **`mud` macOS `PkgConfig` limit** (#3): `CMakeLists.txt:45` fails with `pkg-config tool not found` under `mud`'s isolated macOS `PATH`, and unconditionally requires `libdeflate` (`src/CMakeLists.txt:31`) plus default optional libraries (`libsixel`, `GraphicsMagick++`, `librsvg`, `poppler`, `ffmpeg`) not in `registry/`. |

## `mud` Problems (Grouped by Cause, Most Frequent First)

### 1. `MUD_HOOK_DIR` is placed inside the source tree (`.mud/hook/<profile>`), breaking `CMAKE_DISABLE_SOURCE_CHANGES ON`

**Affected projects (3 blocked):** `civetweb`, `upx`, `SkyEmu` (after OBJC workaround).

In wrapped mode, `CMAKE_SOURCE_DIR` is the project root and `CMAKE_BINARY_DIR` is `.mud/build/<profile>`. `mud` passes `-DMUD_HOOK_DIR=<project>/.mud/hook/<profile>`, which lies inside `CMAKE_SOURCE_DIR` and outside `CMAKE_BINARY_DIR`. Any project (or subdirectory, as in `SkyEmu`'s bundled `src/openssl`) that sets `CMAKE_DISABLE_SOURCE_CHANGES ON` causes CMake to reject `mud-hook.cmake`'s `file(WRITE "${MUD_HOOK_DIR}/requests.json" ...)` at line 25 (on `project()`) or line 307 (on the first `find_package()`). Because `set(CMAKE_DISABLE_SOURCE_CHANGES ON)` sets a normal variable, `[cmake].options` cannot override it.

Triggering CMake (`civetweb/CMakeLists.txt:25`, `upx/misc/cmake/functions.cmake:29`, `SkyEmu/src/openssl/CMakeLists.txt:30`):

```cmake
cmake_minimum_required(VERSION 3.15)
set(CMAKE_DISABLE_SOURCE_CHANGES ON)
project(repro LANGUAGES C)
add_executable(app main.c)
```

Error (`mud build`, exit 1):

```text
CMake Error at .../mud-home/hook/mud-hook-<id>.cmake:25 (file):
  file attempted to write a file:
  .../repro/.mud/hook/dev/requests.json into a source directory.
Call Stack (most recent call first):
  CMakeLists.txt:3 (project)
```

---

### 2. Un-manifested `FetchContent_MakeAvailable` calls fail immediately in wrapped mode

**Affected projects (3 failed without manifest):** `ninja`, `btop`, `jsonnet` (plus `ccache` after missing `xxhash`).

Even without a `mud.toml`, `mud` attaches its dependency hook and aborts every `FetchContent_MakeAvailable` call with `FATAL_ERROR`. Projects that configure and build out of the box with plain CMake by fetching test frameworks (such as `googletest` in `ninja`, `btop`, and `jsonnet`) therefore fail `mud build` without a manifest. (`ninja` and `btop` pass once `googletest` is added in `mud.toml`; `jsonnet` then hits issues #7 and #8.)

Triggering CMake (`ninja/CMakeLists.txt:260-270`, `btop/tests/CMakeLists.txt:10`, `jsonnet/CMakeLists.txt:308-317`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(googletest GIT_REPOSITORY https://github.com/google/googletest.git GIT_TAG v1.17.0)
FetchContent_MakeAvailable(googletest)
add_executable(app main.cpp)
```

Error (`mud build`, exit 1):

```text
CMake Error at .../mud-home/hook/mud-hook-<id>.cmake:911 (message):
  mud: FetchContent request googletest
  (https://github.com/google/googletest.git) is not a dependency of this build
```

---

### 3. `PkgConfig` is unreachable on macOS despite being on `tool_allowlist` and `mud` setting `PKG_CONFIG_LIBDIR`

**Affected projects (2 hit fatal `FindPkgConfig` errors; 3 fell back silently):** `angband` (`SUPPORT_GCU_FRONTEND = true`), `timg`; silent fallbacks in `flac`, `woof`, `lighttpd`.

`PkgConfig` is in `tool_allowlist`, and `mud` populates `PKG_CONFIG_LIBDIR` with the store's `.pc` directories so packages can be discovered via `pkg-config`. On macOS, however, `mud` runs CMake with `PATH=/usr/bin:/bin:/usr/sbin:/sbin` and `CMAKE_IGNORE_PREFIX_PATH` excluding `/opt/homebrew` and `/usr/local`, where `pkg-config` lives. Every `find_package(PkgConfig REQUIRED)` or `pkg_check_modules(... REQUIRED)` call fails even if the target library is in the store. (Both `angband` and `timg` also depend on libraries missing from the index.)

Triggering CMake (`angband/src/cmake/macros/GCU_Frontend.cmake:2`, `timg/CMakeLists.txt:29,45`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES C)
find_package(PkgConfig REQUIRED)
add_executable(app main.c)
```

Error (`mud build`, exit 1):

```text
CMake Error at .../Modules/FindPackageHandleStandardArgs.cmake:227 (message):
  Could NOT find PkgConfig (missing: PKG_CONFIG_EXECUTABLE)
```

---

### 4. Toolchain file omits `CMAKE_OBJC_COMPILER` (and `CMAKE_OBJCXX_COMPILER`) while disabling `PATH` search

**Affected projects (1):** `SkyEmu`.

`mud`'s generated toolchain sets `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER`, and sets `CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF` and `CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF`, without setting `CMAKE_OBJC_COMPILER` or `CMAKE_OBJCXX_COMPILER`. When a macOS project enables `OBJC` (or `OBJCXX`), CMake's `find_program` cannot locate `clang` and configure aborts.

Triggering CMake (`SkyEmu/CMakeLists.txt:10`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES OBJC C)
add_executable(app main.c)
```

Error (`mud build`, exit 1):

```text
-- The OBJC compiler identification is unknown
CMake Error at CMakeLists.txt:2 (project):
  No CMAKE_OBJC_COMPILER could be found.
```

---

### 5. Platform SDK library `Curses` is missing from `system_allowlist`

**Affected projects (1):** `textadept`.

`system_allowlist` (`src/intercept/intercept.cpp:343`) allows `Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, and `Backtrace`, but not `Curses`. Even though macOS ships `libncurses.tbd` and `<curses.h>` in the Apple SDK, `mud`'s hook intercepts `find_package(Curses)` and writes a stub setting `Curses_FOUND` to `FALSE`.

Triggering CMake (`textadept/CMakeLists.txt:38`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES C)
find_package(Curses REQUIRED)
add_executable(app main.c)
```

Error (`mud build`, exit 1):

```text
CMake Error at CMakeLists.txt:3 (find_package):
  Found package configuration file:
    .../CMakeFiles/pkgRedirects/CursesConfig.cmake
  but it set Curses_FOUND to FALSE so package "Curses" is considered to be NOT FOUND.
  Reason given by package:
  mud: package Curses is not a dependency of this build
```

---

### 6. Index package `curl` (`8.24.0`) fails target probing on `find_dependency(LDAP MODULE)` and misreports `installs no CMake package`

**Affected projects (1):** `Craft` (on bare `mud add curl`; worked around with `CURL_DISABLE_LDAP = true`).

During `curl 8.24.0`'s build on macOS, curl detects Apple SDK `libldap.tbd` and installs `lib/cmake/CURL/CURLConfig.cmake` with `find_dependency(LDAP MODULE)` (line 113) backed by its bundled `lib/cmake/CURL/FindLDAP.cmake`. During `mud`'s post-install target probe:

1. `mud-hook` intercepts `find_dependency(LDAP MODULE)` and writes `LDAPConfig.cmake` (`LDAP_FOUND=FALSE`), shadowing `FindLDAP.cmake`.
2. Because the probe's `find_package(CURL CONFIG)` is non-`REQUIRED`, `CURLConfig.cmake` silently returns `CURL_FOUND=FALSE` with exit 0, leaving both `packages` and `broken` empty.
3. `mud` then falls back to `generate_package("curl", ...)`, writing `lib/cmake/curl/curlConfig.cmake` into the same case-insensitive directory as `lib/cmake/CURL/CURLConfig.cmake` on macOS APFS; re-probing loads `CURLConfig.cmake` again and fails with a misleading error.

Triggering CMake (`Craft/CMakeLists.txt:27`) with `mud.toml` + `mud add curl`:

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES C)
find_package(CURL REQUIRED)
```

Error (`mud build`, exit 1):

```text
    Fetching curl 8.24.0
   Resolving curl 8.24.0
    Building curl 8.24.0
error: `curl` installs no CMake package
  help: mud links a dependency through the CMake package it installs
```

---

### 7. `_mud_fetchcontent` skips un-namespaced target aliases when `mud-deps.cmake` already loaded the package

**Affected projects (1):** `jsonnet` (on bare `mud add googletest`; worked around with explicit `aliases`).

In wrapped mode, `mud-targets.cmake` includes `mud-deps.cmake` immediately after `project()`, which calls `find_package("GTest" CONFIG REQUIRED)` and defines `GTest::gtest`, `GTest::gmock`, and `GTest::gtest_main`. When the project later calls `FetchContent_MakeAvailable(googletest)`, `_mud_fetchcontent` (`src/intercept/mud-hook.cmake:979`) creates short aliases (`x` for `ns::x`) only for targets newly created during that `FetchContent` call—which is empty because `mud-deps.cmake` already loaded them. Targets linked by their un-namespaced FetchContent names (`gtest`, `gmock`, `gtest_main`) then resolve as bare `-lgtest` linker flags with no include paths.

Triggering CMake (`jsonnet/CMakeLists.txt:308-325`) with `mud.toml` + `mud add googletest`:

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(googletest GIT_REPOSITORY https://github.com/google/googletest.git GIT_TAG v1.17.0)
FetchContent_MakeAvailable(googletest)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE gtest gtest_main)
```

Error (`mud build`, exit 1):

```text
main.cpp:1:10: fatal error: 'gtest/gtest.h' file not found
```

---

### 8. Wrapped-mode toolchain forces `CMAKE_CXX_STANDARD 20` by default, breaking C++17 targets

**Affected projects (1):** `jsonnet` (worked around with `cpp = 17` in `[package]`).

Although `docs/contracts/wrapped.md` intends wrapped projects to keep their own C++ standard, `.mud/toolchain/dev.cmake` sets:

```cmake
if(NOT DEFINED CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 20)
endif()
```

Projects that set `CXX_STANDARD 17` per-target (or rely on the compiler's C++17 default) rather than setting `CMAKE_CXX_STANDARD` globally get remaining targets (such as `jsonnet`'s unit test executables) compiled with `-std=gnu++20`, breaking valid C++17 code like `operator<<(std::ostream&, char32_t)`.

Triggering CMake (`jsonnet/CMakeLists.txt:80,324` + `core/unicode_test.cpp:108`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES CXX)
add_executable(app main.cpp) # main.cpp: std::ostringstream{} << char32_t{U'a'};
```

Error (`mud build`, exit 1):

```text
error: overload resolution selected deleted operator '<<'
```
