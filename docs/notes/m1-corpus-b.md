# M1 library corpus — batch B

Measured on macOS (`darwin`, AppleClang 21.0.0, `MacOSX27.3.sdk`) against `build/mud` with `MUD_CMAKE=/opt/homebrew/bin/cmake` and `MUD_NINJA=/opt/homebrew/bin/ninja`.

- With index: **8 of 10** work (`curl`, `libjpeg-turbo`, `freetype`, `sdl3`, `libxml2`, `pcre2`, `libwebp`, `glfw`).
- Bare (no index settings): **4 of 10** work (`freetype`, `sdl3`, `libwebp`, `glfw`).

## Results

| Library | Works with index | Works bare | Seconds (index / bare) | Pulled in | Linked outside the store | What was needed to make it work |
|---|---|---|---|---|---|---|
| `curl` | yes | no | 38.7s / 4.7s | none | none (macOS frameworks only; tool: `/usr/bin/perl`) | Existing index options `CURL_ENABLE_SSL = false, CURL_USE_LIBPSL = false`. Bare fails requiring `OpenSSL`. |
| `libjpeg-turbo` | yes | no | 35.5s / 55.1s | none | none | Existing index settings `find = ["JPEG"]`, `targets = ["libjpeg-turbo::jpeg-static"]`, `options = { ENABLE_SHARED = false }`. Bare fails installing `lib/libjpeg.62.4.0.dylib`. |
| `freetype` | yes | yes | 19.4s / 14.0s | none | `/usr/lib/libhvf.dylib` (flagged by corpus runner; Apple SDK `MacOSX27.3.sdk/usr/lib/libhvf.tbd`) | Nothing; works as-is both with index and bare. |
| `sdl3` | yes | yes | 109.5s / 89.4s | none | none (macOS frameworks only; tool: `/usr/bin/git`) | Nothing; works as-is both with index and bare (index sets `find = ["SDL"]`). |
| `libxml2` | yes | no | 28.3s / 4.2s | none | none | Existing index option `LIBXML2_WITH_ICONV = false`. Bare fails requiring `Iconv`. |
| `pcre2` | yes | no | 15.5s / 24.2s | none | none | Changed `registry/pcre2.toml` from `targets = ["PCRE2::8BIT"]` to `targets = ["pcre2::pcre2-8-static"]` (`mud` misses the `PCRE2::8BIT` `ALIAS` target). Bare fails with no default target (`pcre2::pcre2-8-static`, `pcre2::pcre2-posix-static`). |
| `libtiff` | no | no | 9.2s / 12.0s | none | — | Blocked by `mud` bug #1: unconditionally calls `find_package(CMath REQUIRED)` for its bundled `cmake/FindCMath.cmake` (`libm`). |
| `libwebp` | yes | yes | 19.9s / 22.2s | none | none (`OpenGL.framework` probed at configure time, not linked by `WebP::webp`) | Nothing; works as-is both with index and bare (index sets `find = ["WebP"]`). |
| `rapidjson` | no | no | 3.0s / 9.5s | none | — | Existing index disables docs/examples/tests so install succeeds (bare fails compiling examples under `-Werror`), but blocked by `mud` bug #2: `RapidJSONConfig.cmake` exports only `RAPIDJSON_INCLUDE_DIRS` and no CMake target. |
| `glfw` | yes | yes | 32.7s / 63.1s | none | none (macOS frameworks only) | Nothing; works as-is both with index and bare (index sets `find = ["glfw3"]`). |

## `mud` bugs and limits found

### 1. In-tree and libc `find_package` modules are intercepted and refused (`libtiff` / `CMath`; bare `libxml2` / `Iconv`)

`libtiff/CMakeLists.txt` adds `${CMAKE_CURRENT_LIST_DIR}/cmake` to `CMAKE_MODULE_PATH` and unconditionally calls `find_package(CMath REQUIRED)` (line 171) to run its bundled `cmake/FindCMath.cmake`, which checks standard C `pow` in `<math.h>` and `-lm`. `mud`'s hook intercepts `CMath` via `CMakeFiles/pkgRedirects/CMathConfig.cmake` (`CMath_FOUND = FALSE`) instead of treating `CMath` (or bundled libc probes) as system, and fails with:

```text
error: `libtiff` requires the CMake package `CMath`, which is neither a dependency nor in the index
```

Similarly, in bare mode, `libxml2`'s `find_package(Iconv REQUIRED)` (CMake's built-in `FindIconv.cmake` for POSIX/libc/macOS SDK `iconv`) is refused rather than answered as a system library; `libxml2` only passes with the index because `LIBXML2_WITH_ICONV = false` disables it, whereas `libtiff` has no option to disable `CMath`.

**Minimal reproduction:**

With the index:
```sh
mud new repro-libtiff && cd repro-libtiff && mud add libtiff && mud build
```

Offline fixture (local git repo `lib-cmath`):
- `cmake/FindCMath.cmake`:
  ```cmake
  include(CheckSymbolExists)
  include(FindPackageHandleStandardArgs)
  check_symbol_exists(pow "math.h" CMath_HAVE_LIBC_POW)
  find_package_handle_standard_args(CMath REQUIRED_VARS CMath_HAVE_LIBC_POW)
  ```
- `CMakeLists.txt`:
  ```cmake
  cmake_minimum_required(VERSION 3.18)
  project(needm LANGUAGES C)
  list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")
  find_package(CMath REQUIRED)
  add_library(needm STATIC a.c)
  install(TARGETS needm EXPORT needmTargets ARCHIVE DESTINATION lib)
  install(EXPORT needmTargets NAMESPACE needm:: FILE needmConfig.cmake DESTINATION lib/cmake/needm)
  ```
- Add `needm = { git = "file://<path>/lib-cmath", rev = "<rev>" }` to `mud.toml` and run `mud build`. Fails with ``error: `needm` requires the CMake package `CMath`, which is neither a dependency nor in the index``.

### 2. Variable-only CMake config packages with zero exported targets cannot be linked (`rapidjson`), with misleading help

`rapidjson` 1.1.0 is header-only and installs `include/rapidjson/`, `lib/pkgconfig/RapidJSON.pc`, and `lib/cmake/RapidJSON/RapidJSONConfig.cmake`, which only sets `RAPIDJSON_INCLUDE_DIRS` and defines no `INTERFACE` or `IMPORTED` target. `mud` builds and installs the package cleanly into the store (`"targets": []` in `.mud-meta.json`), then fails during the consumer build:

```text
error: `rapidjson` has no default target to link; it exports no library target
  help: choose in mud.toml: rapidjson = { ..., targets = ["<target>"] }
```

Two issues: `mud` has no mechanism to consume a CMake config package that only exports `*_INCLUDE_DIRS` (or `include/` headers) without an exported CMake target, and the help message still directs the user to set `targets = ["<target>"]` when no target exists.

**Minimal reproduction:**

With the index:
```sh
mud new repro-rapidjson && cd repro-rapidjson && mud add rapidjson && mud build
```

Offline fixture (local git repo `lib-varonly`):
- `include/varonly.h`: `#define VARONLY_OK 1`
- `CMakeLists.txt`:
  ```cmake
  cmake_minimum_required(VERSION 3.18)
  project(varonly LANGUAGES NONE)
  install(DIRECTORY include/ DESTINATION include)
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/varonlyConfig.cmake"
    "set(VARONLY_INCLUDE_DIRS \"\${CMAKE_INSTALL_PREFIX}/include\")\n")
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/varonlyConfig.cmake" DESTINATION lib/cmake/varonly)
  ```
- Add `varonly = { git = "file://<path>/lib-varonly", rev = "<rev>" }` to `mud.toml` and run `mud build`. Fails with ``error: `varonly` has no default target to link; it exports no library target`` and ``help: choose in mud.toml: varonly = { ..., targets = ["<target>"] }``.

### 3. Target inspection misses `ALIAS` targets defined in `*Config.cmake` (`pcre2`, `curl`)

`pcre2-config.cmake` defines `add_library(PCRE2::8BIT ALIAS pcre2::pcre2-8-static)` (and `CURLConfig.cmake` defines `add_library(CURL::libcurl ALIAS CURL::libcurl_static)`). `mud`'s target probe records only the underlying `IMPORTED` targets (`pcre2::pcre2-8-static`, `pcre2::pcre2-posix-static`, `CURL::libcurl_static`) and misses `ALIAS` targets whose names do not match `<Pkg>::<Pkg>` (unlike `SDL3::SDL3`, which was discovered as `alias_of: SDL3::SDL3-static`). Naming those valid documented aliases in `targets` is rejected even though `find_package` defines them.

**Minimal reproduction:**

With the index (`curl`):
- In `mud.toml`: `curl = { targets = ["CURL::libcurl"] }`
- Run `mud build`. Fails with:
  ```text
  error: `curl` does not export the target `CURL::libcurl`; it exports CURL::libcurl_static
  ```

Offline fixture (local git repo `lib-alias`):
- `foo.c`: `int foo_fn(void) { return 42; }`
- `CMakeLists.txt`:
  ```cmake
  cmake_minimum_required(VERSION 3.18)
  project(foo LANGUAGES C)
  add_library(foo_static STATIC foo.c)
  install(TARGETS foo_static EXPORT fooTargets ARCHIVE DESTINATION lib)
  install(EXPORT fooTargets NAMESPACE foo:: FILE fooTargets.cmake DESTINATION lib/cmake/foo)
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/fooConfig.cmake"
    "include(\"\${CMAKE_CURRENT_LIST_DIR}/fooTargets.cmake\")\n"
    "add_library(foo::bar ALIAS foo::foo_static)\n")
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/fooConfig.cmake" DESTINATION lib/cmake/foo)
  ```
- In `mud.toml`: `foo = { git = "file://<path>/lib-alias", rev = "<rev>", targets = ["foo::bar"] }`
- Run `mud build`. Fails with ``error: `foo` does not export the target `foo::bar`; it exports foo::foo_static``.
