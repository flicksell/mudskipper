# M1 Corpus A Measurement

Platform: macOS arm64 (AppleClang 21.0.0), CMake 4.1.2 (`MUD_CMAKE`), Ninja 1.13.1 (`MUD_NINJA`).

Summary: **10 of 11** libraries work with the index; **4 of 11** work bare.

## Results

| Library | Works with index | Works bare | Seconds (index / bare) | Pulled in | Linked outside store | What was needed to make it work |
|---|---|---|---|---|---|---|
| `zstd` | yes | no | 16.3s / 34.9s | - | none | Existing index: `options = { ZSTD_BUILD_SHARED = false }` (bare installs `libzstd.1.6.0.dylib`) and `targets = ["zstd::libzstd_static"]` (no default target; exports `zstd::libzstd`, `zstd::libzstd_static`). |
| `lz4` | yes | no | 13.6s / 1.5s | - | none | Existing index: `subdir = "build/cmake"` (bare fails: no root `CMakeLists.txt`), `find = ["LibLZ4"]`. |
| `fmt` | yes | yes | 10.0s / 186.4s | - | none | Worked as-is (163.4s before edit); added `options = { FMT_TEST = false, FMT_DOC = false }` to `registry/fmt.toml` because `FMT_TEST` and `FMT_DOC` ignore `BUILD_TESTING=OFF`, compiling ~30 unit test targets and probing `doxygen`/`mkdocs`. |
| `nlohmann-json` | yes | yes | 11.0s / 364.4s | - | none | Worked as-is (269.7s before edit, with `tools_used`: `git`, `sw_vers`, `uname`); added `options = { JSON_BuildTests = false }` to `registry/nlohmann-json.toml` because `JSON_BuildTests` ignores `BUILD_TESTING=OFF`, compiling the test suite for a header-only library and probing test-only host tools. |
| `zlib` | yes | no | 7.2s / 3.4s | - | none | Existing index re-proved on v1.4: `options = { ZLIB_BUILD_SHARED = false }` (bare installs `libz.1.4.dylib`), `find = ["ZLIB"]`, `module-only = ["ZLIB"]` (v1.4 `ZLIBConfig.cmake` still sets `ZLIB_FOUND` false when built static-only without `COMPONENTS static`), `aliases`. Removed stale v1.3.2 re-proof comment. |
| `xz` | yes | yes | 26.5s / 12.0s | - | none | Worked as-is (optional `Gettext` and `Intl` lookups refused cleanly); index keeps `find = ["LibLZMA"]` and mirror URLs. |
| `expat` | yes | no | 18.3s / 2.5s | - | none | Existing index: `subdir = "expat"` (bare fails: no root `CMakeLists.txt`). |
| `libpng` | yes | no | 8.3s / 3.2s | `zlib` | none | Existing index: `find = ["PNG"]`, `options = { PNG_SHARED = false, PNG_FRAMEWORK = false }`, `aliases`, plus working `zlib` (bare failed when pulled `zlib` installed `libz.1.4.dylib`). Build used host `AWK` (`/usr/bin/awk`). |
| `spdlog` | yes | yes | 18.2s / 7.0s | - | none | Nothing (uses bundled `fmt` by default). |
| `libuv` | yes | no | 8.0s / 3.5s | - | none | Existing index: `options = { LIBUV_BUILD_SHARED = false }` (bare installs `libuv.1.0.0.dylib`). |
| `brotli` | no | no | 19.0s / 9.2s | - | - | Fails with ``error: `brotli` installs no CMake package``; blocked by `mud` limitation #1 below. |

Notes on "Linked outside store": `otool -L` on every passing consumer binary showed only macOS platform libraries (`/usr/lib/libSystem.B.dylib`, `/usr/lib/libc++.1.dylib`), and every built store entry's `system_paths` contained only `CMAKE_OSX_SYSROOT` (`/Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk`). All ten passing libraries linked statically from the store.

## `mud` bugs and limits

1. **Cannot link CMake libraries that install static libraries, headers, and pkg-config files without a CMake package (blocks `brotli`).**
   `google/brotli` v1.2.1 configures, builds, and installs cleanly into the store staging directory (`lib/libbrotlicommon.a`, `lib/libbrotlidec.a`, `lib/libbrotlienc.a`, `include/brotli/*.h`, `lib/pkgconfig/libbrotli{common,dec,enc}.pc`), but its upstream `CMakeLists.txt` has no `install(EXPORT ...)` / `*Config.cmake` and CMake ships no `FindBrotli*.cmake` module. `mud` rejects the package after install.

   Reproduction:
   ```sh
   mkdir repro-brotli && cd repro-brotli
   mud init --name repro-brotli
   mud add brotli
   mud build
   ```
   Observed (exit 1):
   ```text
   error: `brotli` installs no CMake package
     help: mud links a dependency through the CMake package it installs
   ```

2. **Transitive dependency targets are added directly to `MUD_DEP_TARGETS`, causing duplicate static library link arguments and linker warnings (`libpng`).**
   When a project depends only on `libpng`, `mud` generates `set(MUD_DEP_TARGETS "PNG::PNG" "ZLIB::ZLIB")` in `.mud/gen/mud-deps.cmake`. Because `PNG::PNG` already links `ZLIB::ZLIB`, the consumer links `libz.a` twice and emits a linker warning on macOS (and exposes transitive headers directly).

   Reproduction:
   ```sh
   mkdir repro-libpng && cd repro-libpng
   mud init --name repro-libpng
   mud add libpng
   mud build
   ```
   Observed during link (exit 0):
   ```text
   ld: warning: ignoring duplicate libraries: '.../store/zlib-.../lib/libz.a'
   ```

3. **Failed discovery-pass log file is left behind in `MUD_HOME/build/` after a dependency succeeds (`libpng`).**
   During discovery for `libpng`, the initial configure pass fails on `find_package(ZLIB)`, `mud` resolves and builds `zlib`, and then builds `libpng` under its new store key. All temporary build directories and `.hook` directories are cleaned up, but the first pass's `libpng-<initial-key>.log` file remains in `$MUD_HOME/build/`.

   Reproduction:
   ```sh
   mkdir repro-libpng && cd repro-libpng
   MUD_HOME="$PWD/.mud-home" mud init --name repro-libpng
   MUD_HOME="$PWD/.mud-home" mud add libpng
   MUD_HOME="$PWD/.mud-home" mud build
   ls "$PWD/.mud-home/build"
   ```
   Observed: `libpng-<initial-key>.log` remains in `MUD_HOME/build/` after `mud build` exits 0.
