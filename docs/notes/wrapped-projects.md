# Wrapped Mode Measurement (45 Open-Source Projects)

Platform: macOS arm64 (AppleClang 21.0.0, `MacOSX27.3.sdk`), CMake 4.1.2 (`MUD_CMAKE`), Ninja 1.13.1 (`MUD_NINJA`), one shared private `MUD_HOME`, `MUD_REGISTRY=registry/`.

## Summary

### Original 30 projects (re-run vs. sweep 1)

| Outcome | Sweep 2 | Sweep 1 | Projects (Sweep 2) |
|---|---:|---:|---|
| Built with **no manifest** | **13 / 30** | 13 / 30 | `fastfetch`, `cmark`, `tidy-html5`, `nanomq`, `zopfli`, `libarchive`, `quickjs-ng`, `luau`, `wabt`, `squirrel`, `cppcheck`, `uncrustify`, `HiGHS` |
| Built **with a manifest** | **12 / 30** | 7 / 30 | `ninja`, `btop`, `lighttpd`, `flac`, `exiv2`, `Craft`, `jsonnet`, `civetweb`, `ccache`, `woof`, `angband`, `timg` (1 required a workaround for a `mud`/index bug: `exiv2`; down from 2 in sweep 1) |
| **Total built** | **25 / 30** | 20 / 30 | +5 newly building (`civetweb`, `ccache`, `woof`, `angband`, `timg`); `Craft` and `jsonnet` now build cleanly without workarounds |
| Failed — **problem in `mud`** | **2 / 30** | 4 / 30 | `upx`, `SkyEmu` (both now hit pre-`project()` static checks) |
| Failed — **missing from index** | **3 / 30** | 6 / 30 | `textadept`, `devilutionX`, `neovim` |
| Failed — **project / unavailable** | **0 / 30** | 0 / 30 | — |

### 15 new projects

Chosen to cover Qt-free GUI/graphics stacks (`endless-sky`, `yquake2`, `glslViewer`), network servers/clients using curl/libuv/OpenSSL/Boost.Asio (`mosquitto`, `xmrig`, `i2pd`), heavy `FetchContent`/CPM.cmake users (`tracy`, `slang`, `ada`), projects with pkg-config-only dependencies (`weechat`, `xournalpp`, `znc`), and large codebases over 200 source files (`transmission`, `llama.cpp`, `doxygen`; plus 6 of the earlier categories also exceed 200 source files), all on 2026 release tags:

- **3 / 15** build with **no manifest** (`glslViewer`, `ada` [default library], `znc`).
- **5 / 15** build **with a manifest** (`yquake2`, `xmrig`, `i2pd`, `slang`, `llama.cpp`); 2 of these (`slang`, `llama.cpp`) required manifest workarounds for `mud` bugs. (`ada` also builds its `adaparse` CLI cleanly via CPM local packages with `ADA_TOOLS = true`, then hits a `mud` CPM bug when `ADA_TESTING = true`.)
- **7 / 15** fail to build:
  - **2** blocked by **a problem in `mud`**: `transmission`, `doxygen`.
  - **5** blocked by **a missing library in the index**: `endless-sky`, `mosquitto`, `tracy`, `weechat`, `xournalpp`.
  - **0** failed solely because the project itself is broken or needs something unavailable.

### Combined (45 projects)

- **33 / 45** build (**16** with no manifest, **17** with a manifest; **3** of those 17 needed workarounds for `mud`/index bugs).
- **12 / 45** fail to build (**4** blocked by `mud`, **8** blocked by libraries missing from `registry/`).

Notes on methodology and timings: wall-clock times reflect shared host CPU load (up to 3 builds in parallel) and include cold dependency builds the first time a library enters `MUD_HOME`. Builds were capped at 8 minutes (480s) and `mud test` at 4 minutes (240s). Repositories with `.gitmodules` (`nanomq`, `quickjs-ng`, `wabt`, `upx`, `glslViewer`, `znc`, `transmission`) were shallow-cloned with required submodules (`nanomq`: `nng` and `nanomq_cli/nftp-codec` only; `glslViewer`: nested `deps/vera/deps/lygia` checked out with git-lfs filters disabled). GUI/TUI binaries opened after the interactive-UI rule took effect (`glslViewer`) were not launched (`not run: GUI`).

## Results

| # | Project & Tag | Category | What was needed | Build | Test | Run | Time | Failure cause & class |
|---|---|---|---|---|---|---|---|---|
| 1 | `fastfetch` (`fastfetch-cli/fastfetch`, `2.73.0`) | CLI tool | Nothing | pass | no tests | pass (`--bin fastfetch -- --version`) | 5.9s | — |
| 2 | `cmark` (`commonmark/cmark`, `0.31.2`) | CLI tool | Nothing | pass | pass (5/5) | pass (`--version`) | 0.9s build, 2.4s test | — |
| 3 | `tidy-html5` (`htacg/tidy-html5`, `5.8.0`) | CLI tool (old `2.8.12`) | Nothing | pass | no tests | pass (`--version`) | 1.9s | — |
| 4 | `nanomq` (`nanomq/nanomq`, `0.25.7`) | Server (old `2.8.12...3.10`, submodules) | Nothing (submodules `nng`, `nftp-codec`) | pass | no tests | pass (`--bin nanomq -- --help`) | 14.6s | — |
| 5 | `zopfli` (`google/zopfli`, `zopfli-1.0.3`) | Compression (old `2.8.11`) | Nothing | pass | no tests | pass (`--bin zopfli -- -h`) | 3.7s | — |
| 6 | `libarchive` (`libarchive/libarchive`, `v3.8.11`) | Compression (large) | Nothing | pass | timeout (227/229 before 240s) | pass (`--bin bsdtar -- --version`) | 82.1s build, 240.0s test | **Project / unavailable** (test only): `compat_zip_5` and `compat_zip_7` fail when built without zlib/liblzma; suite timed out at `#230/1137` under load. |
| 7 | `quickjs-ng` (`quickjs-ng/quickjs`, `v0.18.0`) | Interpreter (submodules) | Nothing | pass | no tests | pass (`--bin qjs_exe -- --help`) | 13.9s | — |
| 8 | `luau` (`luau-lang/luau`, `0.751`) | Interpreter (large) | Nothing | pass | no tests | pass (`--bin Luau.Repl.CLI -- --help`) | 136.6s | — |
| 9 | `wabt` (`WebAssembly/wabt`, `1.0.42`) | Interpreter/VM (submodules) | Nothing | pass | no tests | pass (`--bin wat2wasm -- --version`) | 63.2s | — |
| 10 | `squirrel` (`albertodemichelis/squirrel`, `v3.2`) | Interpreter (old `3.4`) | Nothing | pass | no tests | pass (`--bin sq -- -v`) | 3.0s | — |
| 11 | `cppcheck` (`danmar/cppcheck`, `2.23.1`) | Analysis tool (large) | Nothing | pass | no tests | pass (`--bin cppcheck -- --version`) | 67.4s | — |
| 12 | `uncrustify` (`uncrustify/uncrustify`, `uncrustify-0.84.0`) | Formatter / test suite | Nothing | pass | timeout (2/14 before 240s) | pass (`--version`) | 61.9s build, 240.0s test | Test timeout only: `c-sharp` and `c` passed; `#3: cpp` exceeded 240s debug test cap. |
| 13 | `HiGHS` (`ERGO-Code/HiGHS`, `v1.16.1`) | Solver / benchmark (large) | Nothing | pass | pass (3/3) | pass (`--version`) | 57.0s build, 3.6s test | — |
| 14 | `ninja` (`ninja-build/ninja`, `v1.13.2`) | CLI tool (`FetchContent`) | Manifest: `googletest` | pass (nomani fail) | pass (1/1) | pass (`--bin ninja -- --version`) | 1.9s nomani; 41.1s cold build, 1.4s test | No-manifest fail (**problem in `mud`** #1, intentional): `FetchContent_MakeAvailable(googletest)` refused. Passes cleanly with `mud add googletest`. |
| 15 | `btop` (`aristocratos/btop`, `v1.4.8`) | CLI tool (`FetchContent`) | Manifest: `googletest` | pass (nomani fail) | pass (3/3) | pass (`--version`) | 1.9s nomani; 27.6s build (cached gtest), 0.2s test | No-manifest fail (**problem in `mud`** #1, intentional): `FetchContent_MakeAvailable(googletest)` refused. Passes cleanly with `mud add googletest`. |
| 16 | `lighttpd` (`lighttpd/lighttpd1.4`, `lighttpd-1.4.85`) | Server | Manifest: `pcre2`, `zlib` | pass (nomani fail) | pass (9/9) | pass (`--bin lighttpd -- -v`) | 10.5s nomani; 26.3s cold build, 7.9s test | No-manifest fail: `pcre2.h couldn't be found`. Passes cleanly with `pcre2` and `zlib`. |
| 17 | `flac` (`xiph/flac`, `1.5.0`) | Compression | Manifest: `libogg`; option `INSTALL_MANPAGES = false` | pass (nomani fail) | timeout (8/10 before 240s) | pass (`--bin flac -- --version`) | 1.5s nomani; 9.9s cold ogg + 4.9s build, 240.0s test | No-manifest fail: `Ogg` required (`libogg`). Git checkout needs `INSTALL_MANPAGES = false` (no `pandoc`). Test `#9: streams` exceeded 240s debug cap. |
| 18 | `exiv2` (`Exiv2/exiv2`, `v0.28.9`) | Image tool | Manifest: `zlib`, `expat`, `brotli`; option `EXIV2_ENABLE_INIH = false` | pass with workaround (nomani & `inih` fail) | fail (4/5 suites; 532/533 lens tests) | pass (`--bin exiv2 -- --version`) | 3.2s nomani; 23.6s cold deps (`inih` fail) + 14.3s build, 61.3s test | `inih` is now in the index, but fails (**problem in `mud`** #10: `registry/inih.toml` omits `libINIReader`, so `Findinih.cmake` fails on `inih_inireader_LIBRARY-NOTFOUND`). Disabling `EXIV2_ENABLE_INIH` causes 1 INI-config failure in `lensTests`. |
| 19 | `Craft` (`fogleman/Craft`, `v1.0`) | Game (old `2.8`) | Manifest: `curl` | pass (nomani fail) | no tests | fail headless (SIGSEGV, rc 139) | 1.7s nomani; 220.0s cold build | Bare `mud add curl` now passes cleanly (no workaround; LDAP disabled in `registry/curl.toml`). GUI app crashes headless without OpenGL display. |
| 20 | `jsonnet` (`google/jsonnet`, `v0.22.0`) | Interpreter (`FetchContent`) | Manifest: `googletest` | pass (nomani fail) | timeout (58/59 before 240s) | pass (`--bin jsonnet -- --version`) | 1.2s nomani; 23.4s build (cached gtest), 240.0s test | No-manifest fail (**problem in `mud`** #1, intentional). Bare `mud add googletest` now passes cleanly (no `aliases` or `cpp = 17` workarounds). Test `#59: regression_test` exceeded 240s cap. |
| 21 | `civetweb` (`civetweb/civetweb`, `v1.16`) | Server (old `3.3.0`) | Manifest: option `CIVETWEB_BUILD_TESTING = false` | pass (nomani fail) | no tests | pass (`-- -I`) | 8.5s nomani; 5.8s build | `CMAKE_DISABLE_SOURCE_CHANGES` fixed. No-manifest fails under Ninja (`unittest/CMakeLists.txt` uses `ExternalProject_Add` for `libcheck` without `BUILD_BYPRODUCTS`, and `check` is not indexed). Passes with `CIVETWEB_BUILD_TESTING = false`. |
| 22 | `upx` (`upx/upx`, `v5.3.1`) | Compression (submodules) | None possible | fail | — | — | 0.1s | **Problem in `mud`** (#5): `CMAKE_DISABLE_SOURCE_CHANGES` fixed, but pre-`project()` static check now rejects `find_package(Git)` inside `if(... AND NOT UPX_CONFIG_DISABLE_GITREV)` at `CMakeLists.txt:104` (branch not even taken by default). |
| 23 | `SkyEmu` (`skylersaleh/SkyEmu`, `v5`) | Emulator | None possible | fail | — | — | 0.1s | **Problem in `mud`** (#4): `OBJC` and `CMAKE_DISABLE_SOURCE_CHANGES` fixed, but pre-`project()` static check now rejects `if(MACOS OR IOS) project(...) else() project(...) endif()` at `CMakeLists.txt:9-17` as having no `project()` call. |
| 24 | `textadept` (`orbitalquark/textadept`, `textadept_13.1`) | Editor (`FetchContent`) | — | fail | — | — | 1.4s | **Missing from the index**: `find_package(Curses)` now resolves from the Apple SDK; advances to `FetchContent_MakeAvailable(scintilla scinterm lua lpeg lfs regex cdk termkey)` where `scintilla`, `scinterm`, `luafilesystem`, `tre`, `cdk`, `libtermkey`, `scintillua` are not in `registry/`. |
| 25 | `ccache` (`ccache/ccache`, `v4.14.4`) | CLI tool (`FetchContent`) | Manifest: `zstd`, `xxhash`, `doctest`, `hiredis` | pass (nomani fail) | fail (53/56 passed/skipped) | pass (`--bin ccache -- --version`) | 6.9s nomani; 152.8s cold build, 226.1s test | Passes cleanly with all 4 index deps and no options (`unittest` passes; 3 shell integration tests `test.base`, `test.direct`, `test.hardlink` fail). |
| 26 | `woof` (`fabiangreffrath/woof`, `woof_16.0.0`) | Game | Manifest: `sdl3`, `libsndfile`, `openal-soft` | pass (nomani fail) | no tests | pass (`--bin woof -- -version`) | 1.9s nomani; 274.9s cold build | Passes cleanly with `sdl3`, `libsndfile`, `openal-soft` and no workarounds. |
| 27 | `devilutionX` (`diasurgical/devilutionX`, `1.5.5`) | Game (large, `FetchContent`) | Tried `mud init --name devilutionx` + `zlib`, `bzip2`, `sdl2`, `sdl2_image`, `fmt`, `libsodium`, `googletest` | fail | — | — | 2.4s nomani; 250.3s cold deps + 8.2s cfg | **Missing from the index** (plus **problem in `mud`** #2: `mud add` rejects uppercase `DevilutionX`/`devilutionX`): all 7 index deps resolve cleanly, then `FetchContent_Populate` fails (blocked by `FETCHCONTENT_FULLY_DISCONNECTED`) on unindexed `SDL_audiolib`, `libsmackerdec`, `simpleini`, `libmpq`, standalone `asio`, `libzt`. |
| 28 | `neovim` (`neovim/neovim`, `v0.13.0`) | Editor (large) | Tried `luajit`, `lpeg`, `libuv`, `tree-sitter`, `unibilium`, `utf8proc` | fail | — | — | 1.0s nomani; 90.2s cold deps | **Missing from the index**: all 6 index deps build and LuaJIT is found, then `src/nvim/CMakeLists.txt:27` fails on `find_package(Luv 1.43.0 REQUIRED)` (`luv` not in `registry/`, nor `wasmtime`/`msgpack-c`). |
| 29 | `angband` (`angband/angband`, `4.2.6`) | Game | Manifest: `ncurses`; option `SUPPORT_GCU_FRONTEND = true` | pass (nomani fail) | no tests | pass (`--bin angband -- -h`) | 2.4s nomani; 91.4s cold build | Default selects X11 (unavailable on macOS). With `ncurses` + `SUPPORT_GCU_FRONTEND = true`, `pkg-config` now resolves `ncursesw` cleanly on macOS. |
| 30 | `timg` (`hzeller/timg`, `v1.6.3`) | Image tool (pkg-config) | Manifest: `libdeflate`; 6 optional codecs `OFF` | pass (nomani fail) | no tests | pass (`--help`) | 0.9s nomani; 13.7s libdeflate + 18.8s build | `pkg-config` resolves `libdeflate` cleanly on macOS; builds with bundled STB/QOI after disabling 6 default-ON optional codecs missing from index (`libsixel`, `libexif`, `GraphicsMagick++`, `librsvg`, `cairo`, `poppler`, `ffmpeg`). |
| 31 | `endless-sky` (`endless-sky/endless-sky`, `v0.11.4`) | GUI/game (SDL2, OpenAL; 227 srcs, pkg-config) | Tried `sdl2`, `libpng`, `libjpeg-turbo`, `openal-soft`, `flac`, `zlib` | fail | — | — | 0.6s nomani; 133.1s deps + cfg | **Missing from the index**: `SDL2`, `PNG`, `JPEG` resolve cleanly, then `CMakeLists.txt:86` fails on `find_package(libavif REQUIRED)` (`libavif` and `pkg_check_modules(minizip REQUIRED)` at line 126 are not in `registry/`). |
| 32 | `yquake2` (`yquake2/yquake2`, `QUAKE2_8_70`) | GUI/game (SDL3/SDL2, OpenAL, curl) | Manifest: `sdl3`, `curl`, `openal-soft` | pass (nomani fail) | no tests | pass (`--bin q2ded -- +quit`) | 0.6s nomani; 7.9s warm build | Passes cleanly with `sdl3`, `curl`, `openal-soft` and no options. |
| 33 | `glslViewer` (`patriciogonzalezvivo/glslViewer`, `5.5.0`) | GUI/graphics tool (GLFW, OpenGL; submodules) | Nothing (submodules, git-lfs disabled) | pass | no tests | not run: GUI | 9.8s | — |
| 34 | `mosquitto` (`eclipse-mosquitto/mosquitto`, `v2.1.4`) | Network server/client (OpenSSL; 211 srcs) | — | fail | — | — | 0.9s | **Missing from the index**: `CMakeLists.txt:55` unconditionally calls `find_package(cJSON CONFIG REQUIRED)` (`cjson` is not in `registry/`). |
| 35 | `xmrig` (`xmrig/xmrig`, `v6.27.0`) | Network client (libuv, OpenSSL; 305 srcs) | Manifest: `libuv`, `openssl`; option `WITH_HWLOC = false` | pass (nomani fail) | no tests | pass (`--version`) | 3.8s nomani; 63.5s build | Default requires `HWLOC` (missing from index). With `WITH_HWLOC = false`, `FindUV.cmake` finds `libuv 1.53.0` and `OpenSSL 4.1.1` cleanly. |
| 36 | `i2pd` (`PurpleI2P/i2pd`, `3.0.0`, `build/CMakeLists.txt`) | Network server (Boost.Asio, OpenSSL, zlib) | Manifest (`build/`): `boost`, `openssl`, `zlib` | pass (nomani fail) | no tests | pass (`--version`) | 0.7s nomani; 388.8s cold build (incl. Boost) | Passes cleanly with `boost 1.93.0`, `openssl 4.1.1`, `zlib 1.4`. |
| 37 | `tracy` (`wolfpld/tracy`, `v0.15.1`, `profiler/CMakeLists.txt`) | Heavy CPM.cmake + GLFW GUI | — | fail | — | — | 0.6s | **Missing from the index**: `cmake/vendor.cmake` fetches `capstone` via `CPMAddPackage` (not in `registry/`, along with `PPQSort`, `nativefiledialog-extended`, `md4c`, `aklomp/base64`, `tidy-html5`). |
| 38 | `slang` (`MikePopoloski/slang`, `v12.2`) | Heavy `FetchContent` (217 srcs) | Manifest: `fmt`, `boost`, `mimalloc`, `catch2`, `tomlplusplus`; options `SLANG_USE_SYSTEM_BOOST = true`, `SLANG_USE_SYSTEM_FMT = true` | pass with workaround (nomani & FC `fmt` fail) | pass (18/18) | pass (`--bin slang_driver -- --version`) | 0.6s nomani; 30.9s + 189.7s cfg fails; 209.7s build, 9.3s test | No-manifest fail (**problem in `mud`** #1, intentional). `mimalloc`, `Catch2`, `tomlplusplus` resolve via `FetchContent_MakeAvailable`, but `FetchContent(fmt)` fails (**problem in `mud`** #9: `set_property` on `ALIAS` target `fmt-header-only`). Passes with `SLANG_USE_SYSTEM_FMT = true`. |
| 39 | `ada` (`ada-url/ada`, `v4.1.1`) | Heavy CPM.cmake | Nothing (lib); `fmt`, `cxxopts`, `ADA_TOOLS = true` (CLI) | pass (lib & CLI; `ADA_TESTING = true` fails) | no tests (lib/CLI) | pass (`--bin adaparse -- --help`) | 3.6s nomani; 9.8s CLI; 22.7s tests fail | Default library builds with no manifest; `ADA_TOOLS = true` resolves `fmt`/`cxxopts` locally via CPM. Enabling `ADA_TESTING = true` + `googletest`, `simdjson` hits **problem in `mud`** #8 (`FetchContent_SetPopulated` omits `BINARY_DIR`, crashing `CPM.cmake:1219`). |
| 40 | `weechat` (`weechat/weechat`, `v4.10.6`) | pkg-config-only dep + network client (253 srcs) | — | fail | — | — | 2.9s | **Missing from the index**: `pkg-config` runs cleanly on macOS, then `CMakeLists.txt:234` unconditionally requires `libgcrypt>=1.8.0` via `pkg_check_modules` (plus `gnutls>=3.6.3` at line 239 and `libcjson`), none in `registry/`. |
| 41 | `xournalpp` (`xournalpp/xournalpp`, `v1.3.8`) | pkg-config-only deps + `FetchContent` (376 srcs) | — | fail | — | — | 1.8s | **Missing from the index**: `CMakeLists.txt:125` fetches unindexed `cpptrace`, and line 161 requires `glib-2.0`, `gtk+-3.0`, `poppler-glib`/`poppler-cpp`, `libzip`, `librsvg-2.0` (plus `portaudiocpp`, `gtksourceview-4`) via `pkg_check_modules`. |
| 42 | `znc` (`znc/znc`, `znc-1.10.3`) | pkg-config-only deps + network server (submodules) | Nothing | pass | no tests | pass (`--bin znc -- --version`) | 13.4s | Optional pkg-config-only deps (`libsasl2`, `libargon2`, `icu-uc`) and optional `OpenSSL`/`ZLIB` degrade cleanly with no manifest. |
| 43 | `transmission` (`transmission/transmission`, `4.1.5`) | Large (1020 srcs, curl, OpenSSL, submodules) | Tried `curl` | fail | — | — | 2.7s nomani; 49.1s with curl | **Problem in `mud`** (#3): `CURL` resolves cleanly, then project-local `cmake/FindSmall.cmake`, `FindUtfCpp.cmake`, and `FindWideInteger.cmake` (which omit `<Name>_FOUND`) execute twice under `mud`'s dependency provider and fail on duplicate `add_library(... IMPORTED)`. |
| 44 | `llama.cpp` (`ggml-org/llama.cpp`, `v1.2.0`) | Large (897 srcs, Metal/CPU) | Manifest (`mud init --name llama-cpp`): option `GGML_BLAS = false` | pass with workaround (nomani fail) | timeout (38/78 passed, 0 failed before 240s) | pass (`--bin llama-cli -- --version`) | 8.3s nomani; 170.4s build, 240.1s test | No-manifest fails (**problem in `mud`** #7: macOS Accelerate `BLAS` missing from `system_allowlist`) and `mud init` rejects dotted `llama.cpp` (**problem in `mud`** #2). Passes with `GGML_BLAS = false`. |
| 45 | `doxygen` (`doxygen/doxygen`, `Release_1_18_0`) | Large (261 srcs) | — | fail | — | — | 3.6s | **Problem in `mud`** (#6): `CMakeLists.txt:249,259` call `find_package(FLEX REQUIRED)` and `find_package(BISON REQUIRED)`, which `mud` refuses because `FLEX` and `BISON` are missing from `tool_allowlist` despite `/usr/bin/flex` and `/usr/bin/bison`. |

## Problems in mud

All seven non-intentional problems from sweep 1 are fixed: moving the hook directory into `.mud/build/<profile>`, macOS `PkgConfig` support, `CMAKE_OBJC_COMPILER` / `CMAKE_OBJCXX_COMPILER`, Apple SDK `Curses` (plus `Cups`/`GLUT`/`OpenCL`), googletest short aliases, removing forced `CMAKE_CXX_STANDARD 20`, and disabling LDAP in `registry/curl.toml` (which no longer blocks `Craft` or `yquake2`).

The remaining and newly exposed problems are grouped by cause, most frequent first. Every reproduction below was verified in an isolated scratch folder.

### 1. Un-manifested `FetchContent_MakeAvailable` calls are refused in wrapped mode (intentional)

**Affected projects (4 no-manifest builds with indexed deps):** `ninja`, `btop`, `jsonnet`, `slang` (plus `textadept`, `tracy`, `xournalpp` with unindexed deps).

By design, `mud` attaches its dependency hook even without a `mud.toml` and refuses every un-manifested `FetchContent_MakeAvailable` call with an error naming the index package when known. Projects that fetch test or utility libraries out of the box therefore fail without a manifest and succeed once `mud add <name>` is run.

Minimal `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(googletest GIT_REPOSITORY https://github.com/google/googletest.git GIT_TAG v1.17.0)
FetchContent_MakeAvailable(googletest)
```

Error (`mud build`, exit 1):

```text
 Configuring r1_fc (dev)
error: `r1_fc` fetches `googletest` from https://github.com/google/googletest.git, which is in the index
  help: add it with: mud add googletest
```

---

### 2. `mud add` / `mud init` rejects valid CMake `project()` and folder names containing uppercase letters or dots

**Affected projects (2):** `devilutionX` (`project(DevilutionX)` in folder `devilutionX`), `llama.cpp` (`project("llama.cpp")` in folder `llama.cpp`).

When no `mud.toml` exists yet, `mud build` diagnoses a missing dependency and prints `help: add it with: mud add <pkg>`. Running that exact command fails immediately with exit 2 if both the `project()` name and folder name contain uppercase letters or dots (common in real CMake projects and GitHub repos), instead of normalizing them to a valid lowercase package slug. Users must run `mud init --name <slug>` manually first.

Minimal `CMakeLists.txt` (in a folder named `FooBar` or `foo.bar`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(FooBar LANGUAGES C)
find_package(ZLIB REQUIRED)
```

Error (`mud build` then `mud add zlib`, exit 2):

```text
error: `FooBar` requires the CMake package `ZLIB`, which is in the index
  help: add it with: mud add zlib
$ mud add zlib
error: cannot create mud.toml: invalid package name `FooBar`
  help: run `mud init --name <name>` first: a name starts with a lower-case letter, continues with lower-case letters, digits, `_` or `-`, and has at most 64 characters
```

---

### 3. Project-local `Find<Name>.cmake` modules that omit `<Name>_FOUND` execute twice, failing on duplicate `add_library`

**Affected projects (1 blocked):** `transmission` (`cmake/FindSmall.cmake`, `FindUtfCpp.cmake`, `FindWideInteger.cmake`; 9 other `Find*.cmake` modules in `transmission` also executed twice and logged duplicate `Could NOT find` messages).

When `_mud_find_begin` classifies a `find_package(<Name>)` call as `library` + `own` (a `Find<Name>.cmake` inside the project tree), `_mud_provide_dependency` invokes `find_package(<Name> MODULE BYPASS_PROVIDER)`. If that module defines imported targets without setting `<Name>_FOUND` (a valid pattern in plain CMake, which only runs the module once), or if the module does not find the package, `_mud_find_end` neither sets `<Name>_FOUND` nor writes a redirect stub (`_MUD_FRAME_STUB_UNFOUND` is only set for config-file lookups). Under CMake's dependency-provider contract, returning without `<Name>_FOUND` causes CMake to fall back to its own `find_package(<Name>)` search and execute `Find<Name>.cmake` a second time, crashing on `add_library(... IMPORTED)` because the target already exists.

Minimal repro (`CMakeLists.txt` + `cmake/FindFoo.cmake`; passes with plain `cmake -G Ninja`):

```cmake
# cmake/FindFoo.cmake
add_library(foo::foo INTERFACE IMPORTED)
```

```cmake
# CMakeLists.txt
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES C)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(Foo)
```

Error (`mud build`, exit 1):

```text
CMake Error at cmake/FindFoo.cmake:1 (add_library):
  add_library cannot create imported target "foo::foo" because another target
  with the same name already exists.
Call Stack (most recent call first):
  CMakeLists.txt:4 (find_package)
```

---

### 4. Pre-`project()` static check rejects conditional `project()` calls (`if`/`else`)

**Affected projects (1 blocked):** `SkyEmu` (`CMakeLists.txt:9-17`).

`mud`'s top-level `CMakeLists.txt` pre-check only recognizes `project()` at nesting depth zero. Cross-platform projects that pick `LANGUAGES` conditionally (for example `project(SkyEmu OBJC C CXX)` on Apple vs. `project(SkyEmu C CXX)` elsewhere) fail before CMake is ever invoked.

Minimal `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.15)
if(APPLE)
  project(repro LANGUAGES OBJC C)
else()
  project(repro LANGUAGES C)
endif()
```

Error (`mud build`, exit 2):

```text
error: `CMakeLists.txt` has no project() call
  help: mud adds its targets after the first project() call of the top-level CMakeLists.txt: call project() there
```

---

### 5. Pre-`project()` static check rejects `find_package()` inside `if(...)` blocks before `project()`, including allowlisted build tools

**Affected projects (1 blocked):** `upx` (`CMakeLists.txt:103-104`).

`mud`'s pre-check rejects every `find_package()` before the first top-level `project()`, even inside an `if(...)` branch that is false by default (`UPX_CONFIG_DISABLE_GITREV` defaults to `ON`) and even when the package is a build tool like `Git` rather than a library dependency.

Minimal `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.15)
if(FALSE)
  find_package(Git)
endif()
project(repro LANGUAGES C)
```

Error (`mud build`, exit 2):

```text
error: `CMakeLists.txt:3` calls find_package() before project(), before mud's toolchain and hook are loaded
  help: move the find_package() call after the first project() call
```

---

### 6. `tool_allowlist` omits standard host build tools `FLEX` and `BISON`

**Affected projects (1 blocked):** `doxygen` (`CMakeLists.txt:249,259`).

`tool_allowlist` (`src/intercept/intercept.cpp:410`) allows only `PkgConfig`, `Git`, `Perl`, and `Python*`. Even though `/usr/bin/flex` and `/usr/bin/bison` ship in Xcode Command Line Tools on macOS (and standard toolchains on Linux), `mud` intercepts `find_package(FLEX REQUIRED)` and `find_package(BISON REQUIRED)` and refuses them as missing libraries.

Minimal `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES C)
find_package(FLEX REQUIRED)
```

Error (`mud build`, exit 1; identical for `BISON`):

```text
 Configuring r6_flex (dev)
error: `r6_flex` requires the CMake package `FLEX`, which is neither a dependency nor in the index
  help: add it with: mud add flex --git <url>
```

---

### 7. `system_allowlist` omits macOS Accelerate `BLAS` (and `LAPACK`)

**Affected projects (1 failed without workaround):** `llama.cpp` (`ggml/src/ggml-blas/CMakeLists.txt:9`; worked around with `GGML_BLAS = false`).

On macOS, CMake's `FindBLAS` resolves against `Accelerate.framework` inside the Apple SDK (`MacOSX.sdk/System/Library/Frameworks/Accelerate.framework`). Because `BLAS` is missing from `system_allowlist`, `mud` writes a `BLASConfig.cmake` stub setting `BLAS_FOUND` to `FALSE`.

Minimal `CMakeLists.txt` (passes with plain `cmake -G Ninja` via `Accelerate.framework`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES C)
find_package(BLAS REQUIRED)
```

Error (`mud build`, exit 1):

```text
 Configuring r7_blas (dev)
error: `r7_blas` requires the CMake package `BLAS`, which is neither a dependency nor in the index
  help: add it with: mud add blas --git <url>
```

---

### 8. `_mud_fetchcontent` calls `FetchContent_SetPopulated` without `BINARY_DIR`, crashing `CPM.cmake`

**Affected projects (1 failed with tests enabled):** `ada` (with `ADA_TESTING = true` + `googletest`, `simdjson`: `cmake/CPM.cmake:1219`).

When `CPMAddPackage` falls back from `CPM_USE_LOCAL_PACKAGES` (`find_package`) to `FetchContent_MakeAvailable`—for example when the requested major version differs from the index (`simdjson@3.10.1` vs. index `5.4.1`) or the CPM name differs from the CMake package name—`_mud_fetchcontent` calls `FetchContent_SetPopulated("${name}" SOURCE_DIR "${MUD_PKG_${pkg}_SOURCE}")` without `BINARY_DIR`. That leaves `<lower>_BINARY_DIR` empty, so `CPM.cmake`'s unquoted `cpm_store_fetch_properties(${CPM_ARGS_NAME} ${${lower}_SOURCE_DIR} ${${lower}_BINARY_DIR})` receives 2 arguments instead of 3 and aborts configure.

Minimal `CMakeLists.txt` (with `mud add fmt`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(fmt GIT_REPOSITORY https://github.com/fmtlib/fmt.git GIT_TAG 11.0.2)
FetchContent_MakeAvailable(fmt)
if("${fmt_BINARY_DIR}" STREQUAL "")
  message(FATAL_ERROR "fmt_BINARY_DIR is empty")
endif()
```

Error (`mud build`, exit 1; in `ada`: `cpm_store_fetch_properties Function invoked with incorrect arguments`):

```text
CMake Error at CMakeLists.txt:7 (message):
  fmt_BINARY_DIR is empty
```

---

### 9. `_mud_fetchcontent` creates `ALIAS` targets for un-namespaced names, breaking `set_property` on fetched targets

**Affected projects (1 failed without workaround):** `slang` (`external/CMakeLists.txt:59`; worked around with `SLANG_USE_SYSTEM_FMT = true`).

When `mud` satisfies `FetchContent_MakeAvailable` from the store, it exposes un-namespaced target names (such as `fmt-header-only` for `fmt::fmt-header-only`) as `ALIAS` targets. Projects that configure properties on a fetched target (`set_property`, `set_target_properties`, `target_compile_options`) fail because CMake disallows modifying `ALIAS` targets.

Minimal `CMakeLists.txt` (with `mud add fmt`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(fmt GIT_REPOSITORY https://github.com/fmtlib/fmt.git GIT_TAG 12.2.0)
FetchContent_MakeAvailable(fmt)
set_property(TARGET fmt-header-only PROPERTY INTERFACE_COMPILE_DEFINITIONS)
```

Error (`mud build`, exit 1):

```text
CMake Error at CMakeLists.txt:6 (set_property):
  set_property can not be used on an ALIAS target.
```

---

### 10. Index package `inih` (`registry/inih.toml`) omits the separate `libINIReader` library

**Affected projects (1 failed without workaround):** `exiv2` (`cmake/Findinih.cmake:17,28`; worked around with `EXIV2_ENABLE_INIH = false`, causing 1 `lensTests` failure).

Upstream `inih` (Meson) installs two libraries: `libinih` (C) and `libINIReader` (C++ wrapper). `registry/inih.toml` uses `build = "sources"` to fold both `ini.c` and `cpp/INIReader.cpp` into a single `libinih.a`, so `find_library(... NAMES INIReader)` fails.

Minimal `CMakeLists.txt` (with `mud add inih`):

```cmake
cmake_minimum_required(VERSION 3.15)
project(repro LANGUAGES CXX)
find_library(INIREADER_LIB NAMES INIReader REQUIRED)
```

Error (`mud build`, exit 1):

```text
CMake Error at CMakeLists.txt:3 (find_library):
  Could not find INIREADER_LIB using the following names: INIReader
```

## Missing from the index

### Blocking projects (8 failed builds)

| Library | Projects blocked | Notes |
|---|---|---|
| `cJSON` | `mosquitto` (also optional in `weechat`) | Required via `find_package(cJSON CONFIG REQUIRED)` / `pkg_check_modules(libcjson)`. |
| `luv` | `neovim` | Required via `find_package(Luv 1.43.0 REQUIRED)` (`neovim` may also need `msgpack-c` / `wasmtime` depending on config). |
| `libavif`, `minizip` | `endless-sky` | `libavif` via `find_package`, `minizip` via `pkg_check_modules`. |
| `libgcrypt`, `gnutls` | `weechat` | Required via `pkg_check_modules`. |
| `capstone`, `PPQSort`, `nativefiledialog-extended` (`nfd`), `md4c`, `aklomp/base64`, `tidy-html5` | `tracy` (`profiler`) | Fetched via `CPMAddPackage` (or `pkg-config` for `capstone`). |
| `SDL_audiolib`, `libsmackerdec`, `simpleini`, `libmpq`, standalone `asio`, `libzt` | `devilutionX` | Fetched via `FetchContent_Populate` (or `find_package` for `SDL_audiolib`/`simpleini`). |
| `scintilla`, `scinterm`, `luafilesystem`, `tre`, `cdk`, `libtermkey`, `scintillua` | `textadept` | Fetched via `FetchContent_MakeAvailable` / `FetchContent_Populate`. |
| `cpptrace`, `glib-2.0`, `gtk+-3.0`, `poppler` (`poppler-glib`/`poppler-cpp`), `libzip`, `librsvg`, `portaudio` (`portaudiocpp`), `gtksourceview` | `xournalpp` | `cpptrace` via `FetchContent`; GTK/PDF/SVG/audio stack via `pkg_check_modules`. |

### Optional / default-ON features disabled in passing projects

- `hwloc` — default-ON in `xmrig` (`WITH_HWLOC = false`).
- `libsixel`, `libexif`, `GraphicsMagick++`, `librsvg`, `cairo`, `poppler`, `ffmpeg` (`libavcodec`/`libavformat`/`libavutil`/`libswscale`/`libavdevice`) — 6 default-ON optional codecs in `timg` (all via `pkg-config`).
- `libcheck` — default-ON unit test framework in `civetweb` (`CIVETWEB_BUILD_TESTING = false`; also uses Ninja-incompatible `ExternalProject_Add`).
- `libsasl2`, `libargon2`, `icu` — optional pkg-config-only features in `znc`.
