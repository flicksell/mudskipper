# M1 Corpus Measurement — Slice C

Platform: macOS (`darwin`, arm64, AppleClang 21.0.0).
Libraries tested: `abseil`, `harfbuzz`, `onetbb`, `flatbuffers`, `openjpeg`, `snappy`, `googletest`, `lcms2`, `libevent`, `mbedtls`.

Summary: **10 of 10** work with the index (after fixes to `harfbuzz`, `lcms2`, and `onetbb`); **4 of 10** work bare (`onetbb`, `flatbuffers`, `openjpeg`, `googletest`).

Note on timings: the host ran under heavy concurrent build load during parts of the run, so wall-clock times reflect shared CPU contention.

## Results

| Library | Works (index) | Works (bare) | Seconds (index / bare) | Pulled in | Linked outside store | What was needed to make it work |
|---|---:|---:|---:|---|---|---|
| `abseil` (`20260817.0`) | yes | no | 100.4s / 62.8s | none | none (platform `libc++`, `libSystem` only) | Already worked with index (`find = ["absl"]`, `targets = ["absl::strings"]`). Bare fails: no default target among 216 exported targets. |
| `harfbuzz` (`15.2.0`) | yes | no | 207.2s / 167.7s | none (refused optional `PNG`, `ZLIB`) | none outside platform SDK (`ApplicationServices.framework`, `libc++`, `libSystem`) | Added `options = { CMAKE_INSTALL_INCLUDEDIR = "include", CMAKE_DISABLE_FIND_PACKAGE_Threads = true }` to `registry/harfbuzz.toml`. Works around upstream `CMakeLists.txt` using `CMAKE_INSTALL_INCLUDEDIR` before `include(GNUInstallDirs)` (emitting `INTERFACE_INCLUDE_DIRECTORIES "/harfbuzz"`) and exporting `Threads::Threads` without `find_dependency(Threads)`. Bare fails consumer configure with both errors. |
| `onetbb` (`2023.2.0`) | yes | yes | 18.2s / 475.8s | none (refused optional `HWLOC`) | none (platform `libc++`, `libSystem` only) | Added `options = { TBB_TEST = false }` to `registry/onetbb.toml`. oneTBB ignores `-DBUILD_TESTING=OFF` and compiles a 758-edge test suite (timed out at 300s under load; took 475.8s bare vs 18.2s with `TBB_TEST = false`). |
| `flatbuffers` (`26.12.11`) | yes | yes | 288.6s / 98.7s | none | none (platform `libc++`, `libSystem` only) | Nothing; worked unchanged both with index and bare (note: builds tests/samples by default). |
| `openjpeg` (`2.5.4`) | yes | yes | 8.8s / 14.2s | none (refused optional `LCMS`, `LCMS2`, `TIFF`, `ZLIB`) | none (platform `libSystem`, `libc++` only) | Nothing; worked unchanged both with index and bare. |
| `snappy` (`1.3.1`) | yes | no | 7.0s / 7.9s | none | none (platform `libc++`, `libSystem` only) | Already worked with index (`SNAPPY_BUILD_BENCHMARKS = false`, `SNAPPY_BUILD_TESTS = false`). Bare fails configuring due to missing `third_party/googletest` and `third_party/benchmark` submodules. |
| `googletest` (`1.18.0`) | yes | yes | 8.9s / 23.5s | none | none (platform `libc++`, `libSystem` only) | Nothing; worked unchanged with index (`find = ["GTest"]`) and bare. |
| `lcms2` (`2.20`) | yes | no | 9.9s / 7.5s | none (refused optional `JPEG`, `TIFF`) | none outside platform SDK (`libm.tbd` from SDK, `libSystem`, `libc++`) | Kept `LCMS2_BUILD_SHARED = false` and added `LCMS2_WITH_THREADS = false` to `registry/lcms2.toml`. Works around `lcms2-config.cmake` omitting `find_dependency(Threads)` while `lcms2::lcms2` links `PUBLIC Threads::Threads`. Bare is rejected because it installs `lib/liblcms2.2.20.0.dylib`. |
| `libevent` (`2.1.13`) | yes | no | 20.1s / 34.8s | none (refused optional `ZLIB`; tools: `/usr/bin/git`, `/usr/bin/python3`) | none (platform `libc++`, `libSystem` only) | Already worked with index (`targets = ["libevent::core"]`, `EVENT__DISABLE_OPENSSL = true`, `EVENT__LIBRARY_TYPE = "STATIC"`). Bare fails because `OpenSSL` is required and not in the index. |
| `mbedtls` (`4.3.0`) | yes | no | 9.8s / 2.8s | none | none (platform `libc++`, `libSystem` only) | Already worked with index (release tarball `url`/`sha256`, `ENABLE_PROGRAMS = false`, `ENABLE_TESTING = false`). Bare fails configuring because the git checkout lacks `framework` and `tf-psa-crypto` submodules. |

## `mud` bugs and limits found

### 1. Consumer CMake generation does not provide `Threads::Threads` for dependencies whose `*Config.cmake` omits `find_dependency(Threads)`

Two of the ten libraries (`harfbuzz 15.2.0` and `lcms2 2.20`) link `PUBLIC Threads::Threads` in their CMake build and export it in `INTERFACE_LINK_LIBRARIES`, while omitting `find_dependency(Threads)` from their installed `*Config.cmake`. Because `mud` generates `.mud/gen/mud-deps.cmake` with only `find_package("<Pkg>" CONFIG REQUIRED)` and offers no way in `mud.toml` or `registry/<name>.toml` to run `find_package(Threads)` (nor auto-emits `find_package(Threads)` when an inspected target references `Threads::Threads`), consumer configure fails at CMake generate time. Workarounds in `registry/` require disabling thread discovery (`LCMS2_WITH_THREADS = false` disables `HasTHREADS` in `lcms2`; `CMAKE_DISABLE_FIND_PACKAGE_Threads = true` in `harfbuzz`).

**Reproduction (also reproduces #2 and #3 offline):**

```sh
mkdir -p /tmp/mud-repro/lib /tmp/mud-repro/app /tmp/mud-repro/home
cat <<'EOF' > /tmp/mud-repro/lib/CMakeLists.txt
cmake_minimum_required(VERSION 3.20)
project(badpkg LANGUAGES C)
find_package(Threads REQUIRED)
add_library(badpkg STATIC foo.c)
target_link_libraries(badpkg PUBLIC Threads::Threads)
target_include_directories(badpkg PUBLIC "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/badpkg>")
include(GNUInstallDirs)
install(FILES foo.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/badpkg)
install(TARGETS badpkg EXPORT badpkgConfig ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(EXPORT badpkgConfig NAMESPACE badpkg:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/badpkg)
EOF
echo 'int foo(void) { return 0; }' > /tmp/mud-repro/lib/foo.c
echo 'int foo(void);' > /tmp/mud-repro/lib/foo.h
git -C /tmp/mud-repro/lib init -q && git -C /tmp/mud-repro/lib add . && git -C /tmp/mud-repro/lib commit -q -m init
REV=$(git -C /tmp/mud-repro/lib rev-parse HEAD)

MUD_HOME=/tmp/mud-repro/home build/mud -C /tmp/mud-repro/app init --name repro-app
MUD_HOME=/tmp/mud-repro/home build/mud -C /tmp/mud-repro/app add badpkg --git "file:///tmp/mud-repro/lib" --rev "$REV"
MUD_HOME=/tmp/mud-repro/home build/mud -C /tmp/mud-repro/app build
```

Observed failure:

```text
CMake Error at .../badpkgConfig.cmake:61 (set_target_properties):
  The link interface of target "badpkg::badpkg" contains:

    Threads::Threads

  but the target was not found.
error: configuring `repro-app` failed
```

(Also reproduces directly with `lcms2`: add `lcms2 = { git = "https://github.com/mm2/Little-CMS", rev = "7717fce0d85447ef3b2df0cca2e99207c15eeecd", options = { LCMS2_BUILD_SHARED = false } }` and run `mud build`.)

### 2. Post-install config inspection and leak checks miss out-of-store/non-existent `INTERFACE_INCLUDE_DIRECTORIES` and unresolved `INTERFACE_LINK_LIBRARIES`

In the same reproduction above (and with `harfbuzz 15.2.0` without options), the installed `*Config.cmake` exports both:
- `INTERFACE_INCLUDE_DIRECTORIES "/badpkg"` (or `"/harfbuzz"`), an absolute path outside the store and SDK that does not exist; and
- `INTERFACE_LINK_LIBRARIES "Threads::Threads"`, an undefined imported target.

`mud` nevertheless accepts and caches the entry in `$MUD_HOME/store/<pkg>-<hash>/` with `"broken_configs": []` and no leak error; the error is only caught later when configuring the consumer project during CMake generation.

**Reproduction:** Run the script in #1 above and inspect `/tmp/mud-repro/home/store/badpkg-*/.mud-meta.json`: `"broken_configs"` is `[]` and `default_targets` is `["badpkg::badpkg"]`, even though consumer generation immediately fails on `"/badpkg"` and `Threads::Threads`.

### 3. Dependency configure passes `-DCMAKE_INSTALL_LIBDIR=lib` but omits `-DCMAKE_INSTALL_INCLUDEDIR=include`

`mud` passes `-DCMAKE_INSTALL_LIBDIR=lib` when configuring dependencies, but leaves `CMAKE_INSTALL_INCLUDEDIR` unset. Upstream projects that expand `${CMAKE_INSTALL_INCLUDEDIR}` before calling `include(GNUInstallDirs)` (as `harfbuzz 15.2.0` does at `CMakeLists.txt:625` vs `1134`) export broken root-anchored include paths such as `"/harfbuzz"`. Passing `-DCMAKE_INSTALL_INCLUDEDIR=include` alongside `-DCMAKE_INSTALL_LIBDIR=lib` avoids this without per-library overrides.

**Reproduction:** Same script as #1 (or `harfbuzz 15.2.0` with `options = { CMAKE_DISABLE_FIND_PACKAGE_Threads = true }`): `mud build` fails with:

```text
CMake Error in CMakeLists.txt:
  Imported target "badpkg::badpkg" includes non-existent path

    "/badpkg"

  in its INTERFACE_INCLUDE_DIRECTORIES.
```

Adding `options = { CMAKE_INSTALL_INCLUDEDIR = "include" }` resolves the path to `${_IMPORT_PREFIX}/include/badpkg`.

### 4. Corpus runner bug (`tests/corpus/run.py`): default `<repo>/registry` is not exported as `MUD_REGISTRY` to `mud`

`tests/corpus/run.py --help` documents `--registry REGISTRY` as defaulting to `$MUD_REGISTRY or <repo>/registry`. When invoked without `--registry` and with `MUD_REGISTRY` unset, `run.py` reads `<repo>/registry` itself but invokes `mud` without setting `MUD_REGISTRY`, so `mud` silently uses its compile-time embedded index rather than edited files in `registry/`.

**Reproduction:** With `build/mud` built before editing `registry/lcms2.toml` (adding `LCMS2_WITH_THREADS = false`):

```sh
env -u MUD_REGISTRY python3 tests/corpus/run.py --mud build/mud --only lcms2 --out /tmp/repro-no-flag
# Fails: uses stale embedded registry without LCMS2_WITH_THREADS=false

env -u MUD_REGISTRY python3 tests/corpus/run.py --mud build/mud --registry "$(pwd)/registry" --only lcms2 --out /tmp/repro-with-flag
# Passes: forwards MUD_REGISTRY to mud
```
