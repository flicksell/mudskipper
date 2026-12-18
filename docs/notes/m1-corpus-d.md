# M1 Corpus Measurement — Group D (`protobuf`, `grpc`, `boost`, `opencv`, `qt`)

Measured on macOS arm64 (AppleClang 21.0.0, CMake 4.1.2, Ninja) with `tests/corpus/run.py --mud build/mud --only <name>`.

## Summary

| Library | Works | Seconds | Pulled in | Linked outside store | What was needed / what blocks it |
|---|---:|---:|---|---|---|
| `protobuf` (37.0) | yes | 483.3s | `abseil` | none | Worked as-is (`protobuf_BUILD_TESTS` is already `OFF` by default). |
| `grpc` (1.86.1) | no | 727.1s | `abseil`, `c-ares`, `protobuf`, `re2` | none | Blocked on configure pass 5: `gRPC_SSL_PROVIDER="package"` calls `find_package(OpenSSL REQUIRED)`, and OpenSSL has no CMake build / M1 index entry. gRPC has no option to disable SSL, and `gRPC_SSL_PROVIDER="module"` requires the unfetched `third_party/boringssl-with-bazel` git submodule (no release archive with submodules exists for v1.86.1). |
| `boost` (1.93.0) | yes | 144.9s | none | none | Worked as-is via the CMake release archive (`126` config packages probed, `0` broken). |
| `opencv` (5.1.0) | yes | 359.9s | none | none | Worked as-is in 1149.0s (650.0s unloaded), but compiled tests, perf tests, and utility apps because OpenCV ignores `BUILD_TESTING`. Added `BUILD_TESTS = false`, `BUILD_PERF_TESTS = false`, `BUILD_opencv_apps = false`, `BUILD_JAVA = false` to `registry/opencv.toml`, cutting the build to 359.9s. Built vendored `3rdparty/` libs (`zlib`, `libpng`, `libjpeg-turbo`, `libtiff`, `libwebp`, `libopenjp2`, `libharfbuzz`, `libprotobuf`, `flatbuffers`, `ittnotify`, `tegra_hal`) and linked Apple SDK `Accelerate`/`OpenCL`/`Cocoa`/`AVFoundation`. |
| `qt` (6.12.1) | no | 16.8s | none | none | Blocked immediately on macOS by uncanonicalized `MUD_HOME` paths (`/var` -> `/private/var` symlink fails `qt_internal_check_if_path_has_symlinks` at `CMakeLists.txt:17`). Bypassing that check with `QT_ALLOW_SYMLINK_IN_PATHS=ON` immediately hits a deeper blocker at `cmake/QtBaseHelpers.cmake:125`: `mud`'s hook shadows `qtbase`'s own in-tree `find_package(QtBuildInternals)` (and its 64 in-tree `FindWrap*.cmake` modules), failing on line 218 with `Unknown CMake command "qt_internal_project_setup"`. |

`3 of 5` libraries work (`protobuf`, `boost`, `opencv`); `2 of 5` are blocked by `mud` bugs and M1 design limits (`grpc`, `qt`).

## `mud` Bugs and Design Limits Found

Listed most important first.

### 1. Hook shadows in-tree `find_package` packages and `Find*.cmake` modules (design limit / interception bug)

**Impact:** Unconditionally blocks `qt` (`qtbase` 6.12.1) and any CMake project that loads helper packages or wrapper Find modules from inside its own source tree.

**Cause:** `mud`'s dependency provider intercepts every `find_package(<Name> ...)` and writes a stub `<Name>Config.cmake` setting `<Name>_FOUND = FALSE` into `CMAKE_FIND_PACKAGE_REDIRECTS_DIR` whenever `<Name>` is not in the store or the system/tool allowlists. Because CMake searches `CMAKE_FIND_PACKAGE_REDIRECTS_DIR` before `CMAKE_PREFIX_PATH` and `CMAKE_MODULE_PATH` in every mode (both Config and `MODULE`), it blocks:

- **In-tree Config packages:** `qtbase` prepends `${CMAKE_CURRENT_SOURCE_DIR}/cmake` to `CMAKE_PREFIX_PATH` and calls `find_package(QtBuildInternals CMAKE_FIND_ROOT_PATH_BOTH)` (`cmake/QtBaseHelpers.cmake:125`) to load `cmake/QtBuildInternals/QtBuildInternalsConfig.cmake`. The redirect stub forces `QtBuildInternals_FOUND = FALSE`, causing `Unknown CMake command "qt_internal_project_setup"` on line 218.
- **In-tree wrapper `Find*.cmake` modules:** `qtbase` ships 64 in-tree modules under `cmake/` (such as `FindWrapAtomic.cmake`, `FindWrapPCRE2.cmake`, and `FindWrapZLIB.cmake`), invoked via `find_package(WrapAtomic MODULE)` / `find_package(WrapZLIB MODULE)`. Even explicit `MODULE` calls are overridden by `CMAKE_FIND_PACKAGE_REDIRECTS_DIR`, preventing in-tree compiler probes (`FindWrapAtomic`) and bundled-vs-system wrappers (`FindWrapZLIB`, `FindWrapPCRE2`) from ever running.

**Smallest reproduction:**

Create a dependency with two files:

- `cmake/MyInternalConfig.cmake`: `function(my_internal_setup) endfunction()`
- `CMakeLists.txt`:
  ```cmake
  cmake_minimum_required(VERSION 3.28)
  project(in_tree_repro LANGUAGES NONE)
  list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
  find_package(MyInternal)
  my_internal_setup()
  ```
  (Or `cmake/FindMyWrap.cmake` on `CMAKE_MODULE_PATH` called with `find_package(MyWrap MODULE REQUIRED)`.)

Add it as a git dependency in a `mud` project and run `mud build`. The hook redirects `MyInternal` to `CMakeFiles/pkgRedirects/MyInternalConfig.cmake` with `MyInternal_FOUND = FALSE`, and configure fails with `Unknown CMake command "my_internal_setup"`.

### 2. `mud` passes uncanonicalized paths containing symlinks to CMake (bug)

**Impact:** Breaks `qt` (`qtbase`) immediately on macOS whenever `MUD_HOME` is under `/var/folders/...` (as created by `tempfile.mkdtemp()` in `tests/corpus/run.py` and `tests/e2e/mudtest.py`, since `/var` is a symlink to `/private/var`) or `/tmp/...` (`/tmp` -> `/private/tmp`).

**Cause:** `mud` does not canonicalize (`realpath` / `weakly_canonical`) `MUD_HOME` before constructing `-S`, `-B`, and `-DCMAKE_INSTALL_PREFIX` arguments for CMake. `qtbase`'s `CMakeLists.txt:17` calls `qt_internal_check_if_path_has_symlinks("${CMAKE_BINARY_DIR}")`, which aborts configure before `project()`.

**Smallest reproduction:**

On macOS:
```sh
MUD_HOME=/tmp/mud-symlink-repro mud build
```
with `qt` (or any dependency whose `CMakeLists.txt` checks that `get_filename_component(r "${CMAKE_BINARY_DIR}" REALPATH)` equals `${CMAKE_BINARY_DIR}`). `mud` invokes CMake with `-B /tmp/mud-symlink-repro/build/...` rather than `/private/tmp/...`.

### 3. No M1 support for non-CMake dependencies (OpenSSL) or git submodules (design limit)

**Impact:** Unconditionally blocks `grpc` (1.86.1).

**Cause:** `grpc` requires TLS/SSL unconditionally with no CMake option to disable it (`cmake/ssl.cmake` supports only `gRPC_SSL_PROVIDER="package"` and `"module"`).
- `"package"` calls `find_package(OpenSSL REQUIRED)`, which fails because OpenSSL does not have a CMake build and has no M1 index entry.
- `"module"` expects `third_party/boringssl-with-bazel/CMakeLists.txt`, which is an unfetched git submodule (`mud` does not fetch git submodules, and gRPC v1.86.1 publishes no release archive containing submodules).

**Smallest reproduction:**

```sh
mud init --name repro-grpc
mud add grpc
mud build
```
Fails on pass 5 at `cmake/ssl.cmake:64` with ``error: `grpc` requires the CMake package `OpenSSL`, which is neither a dependency nor in the index``.

### 4. Discovery loop keeps pass-1 refused optional lookups in `.mud-meta.json` and `resolved/*.json` after a later pass satisfies them (bug)

**Impact:** Misreports satisfied dependencies as refused (`optional_not_found`) in store metadata and corpus reports, and pollutes `resolved/*.json` with a stale `refused` record alongside the final `answered` record (which causes false cache invalidation when another project names that dependency in `[dependencies]`).

**Cause:** In `protobuf` 37.0, pass 1 of the discovery loop saw optional `find_package(absl)` (`not-found`, `refused`), followed by required `FetchContent_MakeAvailable(absl)` (`github.com/abseil/abseil-cpp`, which added `abseil`). Pass 2 then satisfied `find_package(absl)` from the store (`store`, `answered`) and built `protobuf` against `abseil`. However, `mud` merged lookups across passes rather than recording only the final pass (or clearing packages subsequently added to `deps`):
- `store/protobuf-*/.mud-meta.json` has `"deps": {"abseil": "..."}` AND `"optional_not_found": ["ZLIB", "absl"]`.
- `resolved/protobuf-*.json` contains both `{"answer": "not-found", "decision": "refused", "kind": "find_package", "name": "absl", "package": "abseil", "required": false}` (pass 1) and `{"answer": "store", "decision": "answered", "kind": "find_package", "name": "absl", "package": "abseil", "required": false}` (pass 2).

**Smallest reproduction:**

Build a project depending only on `protobuf` (`mud init && mud add protobuf && mud build`), or any dependency that tries optional `find_package(Foo QUIET)` and falls back to `FetchContent_MakeAvailable(Foo)` for an index package `foo`. Inspect `<MUD_HOME>/store/protobuf-*/.mud-meta.json` and `<MUD_HOME>/resolved/protobuf-*.json`: `absl` appears in `optional_not_found` and as `decision: "refused"` in the recorded resolution despite being in `deps`.

### 5. One-dependency-per-pass discovery builds large dependencies before discovering a later unresolvable lookup (design limit)

**Impact:** Severe failure latency on deep dependency graphs. `grpc` spent 727.1s (~12 minutes) fetching and compiling `abseil`, `c-ares`, `protobuf` (including `protoc`), and `re2` across passes 1–4 before pass 5 reached `find_package(OpenSSL REQUIRED)` and failed immediately.

**Cause:** Because `mud` stops configure on the first missing `REQUIRED` lookup and builds that dependency before re-configuring, any unresolvable required lookup ordered later in `CMakeLists.txt` is only discovered after every preceding dependency has been built in full.

**Smallest reproduction:**

A dependency with:
```cmake
cmake_minimum_required(VERSION 3.28)
project(late_fail LANGUAGES CXX)
find_package(Protobuf REQUIRED)
find_package(NonExistentPackage REQUIRED)
```
Running `mud build` fetches and builds `abseil` and `protobuf` completely before failing on `NonExistentPackage`.

### 6. Minor issues: `PythonInterp` in tool allowlist on CMake 4; `tests/corpus/run.py` default registry behavior

- **`PythonInterp` on CMake 4 (`opencv`):** `mud` puts `PythonInterp` on the tool allowlist and passes it through with `BYPASS_PROVIDER`, but CMake 4 removed `FindPythonInterp.cmake` (`CMP0148`). When `opencv` calls `find_package(PythonInterp)`, CMake emits a `By not providing "FindPythonInterp.cmake" in CMAKE_MODULE_PATH...` warning attributing the call to `mud-hook-*.cmake:557` and falls back to Config-mode search. Reproduction: a `CMakeLists.txt` calling `find_package(PythonInterp)` configured under `mud` with CMake 4.x.
- **`tests/corpus/run.py` default `--registry`:** `run.py --help` documents `--registry REGISTRY` as `(default: $MUD_REGISTRY or <repo>/registry)`, yet in default (non-`--bare`) mode when neither `--registry` nor `$MUD_REGISTRY` is explicitly passed, `run.py` does not export `MUD_REGISTRY` to `mud`, so `mud` silently uses its compiled-in embedded index instead of `<repo>/registry`. Reproduction: edit an option in `registry/opencv.toml` without rebuilding `mud`, then run `python3 tests/corpus/run.py --mud build/mud --only opencv --dry-run` (`MUD_REGISTRY` is not set; the store key stays unchanged unless `--registry registry` is passed or `mud` is rebuilt).
