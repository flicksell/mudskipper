# Wrapped mode on real projects

72 open-source CMake projects built with `mud` in wrapped mode, with their `CMakeLists.txt` unchanged, on Linux x86-64, macOS arm64 and Windows, by [tests/sweep/run.py](../../tests/sweep/run.py) in GitHub Actions ([sweep.yml](../../.github/workflows/sweep.yml)).

**Which `mud`.** The sweep, run [50532069534](https://github.com/flicksell/mudskipper/actions/runs/50532069534), built `mud` from 33dec79: `main` at 9645c69 plus the sweep's own files. `main` has moved a great deal since (FetchContent with MD5 and SHA1 hashes, per-system settings that made curl, cpr, trantor, drogon and enet work on Windows, 37 more libraries in the index, path dependencies, a library's own recipe file). The failures one of those changes could have fixed were run again on `main` at e274433, in run [50637064493](https://github.com/flicksell/mudskipper/actions/runs/50637064493): Craft, transmission and yquake2 on Windows (curl), endless-sky on all three (GLEW), and three runner or image cases. Their rows below are that run's. Of the index entries the other failures name, only curl changed on `main`, and every reproduction below was checked with `mud` built from `main` at e274433: no failure counted as open here is known to be fixed. Since then problem 2 and the version checks of problem 3 are fixed on the `windows-python` branch, and the seven Windows projects they blocked that finish quickly were run again with its `mud` in run [50653430620](https://github.com/flicksell/mudskipper/actions/runs/50653430620): z3, shaderc, luau, wabt, uncrustify, i2pd and ccache. Their Windows rows below are that run's; LLVM, DuckDB, glslViewer, doxygen and slang were not run again. The Windows rows of ccache and i2pd are from the `windows-commands` branch (`commands` recipes on Windows and the project's MSVC runtime for its dependencies): run [50666416291](https://github.com/flicksell/mudskipper/actions/runs/50666416291) for ccache and run [50671119799](https://github.com/flicksell/mudskipper/actions/runs/50671119799), the first sweep with the index built into the `mud` swept rather than `main`'s, for i2pd; transmission there still fails as before.

## How it is measured

- **Machines.** Standard GitHub runners, 4 cores (3 on macOS). Linux in a bare `ubuntu:24.04` image with GCC 13, git, Python, `flex`, `bison`, `pkg-config` and the development packages of the Linux system allowlist (OpenGL, EGL, GLES, X11 and its extensions, Wayland, ALSA, PulseAudio, udev, D-Bus, xkbcommon), and no other library: the runner's own image has the headers of dozens of libraries in `/usr/include`, which the compiler finds whatever `mud`'s search restrictions say (lighttpd built there only because `pcre2.h` was on the machine). macOS 15 (`macos-15`) with Apple Clang and the Xcode command line tools. Windows (`windows-latest`) with MSVC, outside a developer prompt (`mud` finds MSVC). `mud` downloads its own CMake 4.5.1 and Ninja. `mud` is built once per system and shared with the jobs; each job has its own `MUD_HOME`.
- **Projects** ([tests/sweep/projects.toml](../../tests/sweep/projects.toml)): the 45 of the two hand sweeps at their tags, and 27 more: 11 large projects with few external libraries (LLVM with clang, DuckDB, CMake, Bitcoin Core, shaderc with glslang and SPIRV-Tools, Jolt Physics, OpenCV, protobuf, gRPC, z3, binaryen), 11 game and graphics projects (raylib's examples, SDL's test programs, Dear ImGui's GLFW+Vulkan example, Sascha Willems' Vulkan examples, TIC-80, Ogre, Box2D with its samples, mGBA, dhewm3, ioquake3, OpenRCT2) and 5 Windows-first projects (DirectXTex, DirectXMesh, UVAtlas, Tera Term, Notepad++). Godot (SCons) and Unreal Engine (its own build tool) do not build with CMake and are not in the list. A project is run only on the systems it supports with that system's usual compiler (72 on Linux and macOS less the five Windows-first ones, 65 on Windows).
- **Per project:** a shallow clone at the tag; `mud build` with no manifest; while it fails with mud's `help: add it with: mud add <name>`, that `mud add` and `mud build` again. Eight projects whose own build instructions set options (LLVM, shaderc, Jolt, OpenCV, protobuf, binaryen, raylib's examples, SDL's tests) get a manifest with those `[cmake] options` and nothing else before the first build ("builds with options"). Then a second `mud build` with nothing changed (timed), `mud test` (15-minute cap; skipped for the large and the GUI projects), and the project's `--version` or `--help`; a GUI program or game is never started, and "builds" is the result. Caps: 25 minutes for a small project, 45 for a medium one, 150 for a large one, 300 for LLVM. Dev profile (Debug), except LLVM (Release).
- **Classification.** `run.py` classifies a failure from its log; the rows it leaves unclassified, and the problem groups below, are by hand from the logs.

To repeat: `gh workflow run sweep.yml -f projects=<names, or name@system>` once `sweep.yml` is on `main`, then `gh run download <id> -p 'sweep-*'` into a folder and `python3 tests/sweep/run.py --merge <folder> [<later folder>...] --out <dir>` for the table (a later folder's result of a project and system wins).

## Summary

| | Linux | macOS | Windows |
|---|---:|---:|---:|
| **Built** | **40 / 67** | **38 / 67** | **31 / 65** |
| with no manifest | 28 | 26 | 22 |
| with the project's own options | 8 | 8 | 7 |
| after `mud add` (adds) | 4 (9) | 4 (9) | 2 (6) |
| Failed: problem in mud | 18 | 20 | 26 |
| Failed: missing from the index | 5 | 6 | 3 |
| Failed: not on this system, or needs what no build tool provides | 4 | 3 | 5 |
| Failed: time cap or runner | 0 | 0 | 0 |

The 45 projects of the hand sweeps, against the second hand sweep on a Mac (33 of 45 built, 16 with no manifest, 17 with a manifest written by hand, some with options or workarounds):

| | Linux | macOS | Windows | Mac, sweep 2 by hand |
|---|---:|---:|---:|---:|
| Built | 26 / 45 | 26 / 45 | 17 / 38 | 33 / 45 |
| with no manifest | 24 | 22 | 16 | 16 |
| after `mud add` (adds) | 2 (6) | 4 (9) | 1 (4) | 17 (a manifest by hand) |

The automated loop adds only what an error names. The hand sweep also read the projects' CMake, set options and added libraries no error named; that is most of the difference, and it is problem 1 below. With no manifest, more projects build than in sweep 2 (24 and 22 against 16): FetchContent declarations are now built automatically (ninja, btop, jsonnet), capitals in project names, BLAS, FLEX and BISON and the narrowed checks (upx, SkyEmu) all show.

Every second `mud build` with nothing changed took under 3 s, except DuckDB on Linux (43 s: its own generators run again). Of the projects with tests, these fail some: libarchive 1134 of 1137 on Linux and macOS (it times out at 15 minutes on Windows), ccache 48 of 56 on Linux and 49 of 56 on Windows, uncrustify 13 of 14 on macOS. mGBA builds on Linux without its SDL front end, so there is no `mgba` to run (problem 1). Notepad++ and the other Windows GUI programs are never started.

## Large projects

`mud build` wall time with every dependency built from nothing, and a second `mud build` with nothing changed; the project's program was run after each (`clang --version`, `duckdb --version`, `protoc --version` and so on) and passed.

| Project | Linux | again | macOS | again | Windows | again |
|---|---:|---:|---:|---:|---:|---:|
| LLVM 23.1.8, clang only, Release | 70m52s | 0.6s | 40m19s | 0.6s | failed: no Python (2, fixed since; not run again) | |
| DuckDB 2.0.1 | 37m16s | 43.1s | 19m40s | 2.8s | failed: no Python (2, fixed since; not run again) | |
| gRPC 1.86.1, with its own abseil, protobuf, re2, c-ares, BoringSSL | 24m54s | 0.4s | 23m42s | 0.6s | fails: abseil needs C++17, which MSVC does not default to | |
| z3 5.5.0 | 14m18s | 0.1s | 9m27s | 0.2s | 18m00s | 0.2s |
| protobuf 37.1 | 9m05s | 0.1s | 7m26s | 0.1s | 9m48s | 0.2s |
| OpenCV 5.1.0, no tests | 6m30s | 0.1s | 6m21s | 0.2s | 15m51s | 0.5s |
| binaryen 134 | 5m58s | 0.1s | 4m16s | 0.1s | 12m21s | 1.6s |
| shaderc 2026.5 with glslang and SPIRV-Tools | 5m12s | 0.1s | 4m52s | 0.4s | 7m34s | 0.5s |
| llama.cpp 1.2.0 | 4m33s | 0.1s | 3m08s | 0.3s | 2m51s | 0.2s |
| Sascha Willems' Vulkan examples | fails: Vulkan | | fails: Vulkan | | 4m11s | 0.3s |
| Jolt Physics 5.7.0, samples off | 55s | 0.0s | 58s | 0.1s | 1m19s | 0.2s |
| Bitcoin Core 32.1 | fails: Cap'n Proto | | fails: Cap'n Proto | | 11m14s after `mud add boost sqlite3` | 0.5s |
| CMake 4.5.2 | fails (1) | | fails (1) | | fails (1) | |
| Ogre 14.6.4 | fails (7) | | fails (7) | | fails (7) | |
| OpenRCT2 0.5.8 | fails (5) | | fails (5) | | fails (5) | |

Size by itself broke nothing: every large project that failed did so on a lookup or a check in its first minute, and the largest (LLVM, 3 931 build steps) built and rebuilt like a small one. Windows is slower per project (OpenCV 2.5 times, binaryen 2 times) with Defender's scanning turned off.

## drogon and userver

Two web frameworks from their own repositories, swept on branch `frameworks` (sweep runs [50666296603](https://github.com/flicksell/mudskipper/actions/runs/50666296603), [50670942025](https://github.com/flicksell/mudskipper/actions/runs/50670942025), [50676389944](https://github.com/flicksell/mudskipper/actions/runs/50676389944), [50683215862](https://github.com/flicksell/mudskipper/actions/runs/50683215862), [50779815865](https://github.com/flicksell/mudskipper/actions/runs/50779815865), [50787494955](https://github.com/flicksell/mudskipper/actions/runs/50787494955), [50796312159](https://github.com/flicksell/mudskipper/actions/runs/50796312159), [50799871509](https://github.com/flicksell/mudskipper/actions/runs/50799871509), [50803558404](https://github.com/flicksell/mudskipper/actions/runs/50803558404), [50808910825](https://github.com/flicksell/mudskipper/actions/runs/50808910825), with the branch's own index).

**drogon 1.9.14, whole.** What a user types, as its instructions install the libraries (`apt install libjsoncpp-dev uuid-dev zlib1g-dev libssl-dev libpq-dev libsqlite3-dev libhiredis-dev libbrotli-dev libc-ares-dev libyaml-cpp-dev`):

```
mud add openssl sqlite3 libpq hiredis brotli c-ares yaml-cpp   # Linux and macOS; Windows without libpq
mud build                                                      # asks for jsoncpp, then zlib
mud add jsoncpp
mud add zlib
mud build
```

No options. `drogon_ctl version` then reports PostgreSQL (pipeline mode), SQLite, OpenSSL, brotli, hiredis, c-ares and yaml-cpp on Linux and macOS, and all of them but PostgreSQL on Windows, where libpq's recipe is a Unix one ([50787494955](https://github.com/flicksell/mudskipper/actions/runs/50787494955): hiredis's Debug build is `hiredisd.lib`, which the confined search now finds, and OpenSSL has a Windows recipe). MariaDB is not in the index.

| | Linux | macOS | Windows |
|---|---:|---:|---:|
| drogon, after the last `mud add` (its dependencies built from nothing) | 3m51s | 5m41s | 13m47s |
| of which drogon itself | 1m21s | 2m14s | 5m08s |
| again, nothing changed | 0.0s | 0.1s | 0.2s |

What it needed in `mud`:

- drogon looks jsoncpp up with `find_package(jsoncpp CONFIG)` and links `jsoncpp_lib`, the target of jsoncpp's shared build. The store builds jsoncpp static, whose target is `jsoncpp_static`, so `jsoncpp_lib` was a plain `-l` name and the include folder never reached the compile (`json/json.h: No such file or directory`). drogon's own `FindJsoncpp.cmake` was never involved: it is the fallback for when the config file is not found. The index entry now names the alias (`jsoncpp_lib = "jsoncpp_static"`), and an entry's `aliases` are defined when `find_package` answers it ([interception.md](../contracts/interception.md), "From the store"). As a dependency from the index, drogon had `USE_STATIC_LIBS_ONLY = true`, which links `jsoncpp_static`; that is why it built there.
- The index's libpq recipe did not build PostgreSQL 19: `src/common` includes `catalog/pg_tablespace_d.h`, which `genbki.pl` writes; the recipe now runs `make -C src/include/catalog generated-headers` first.
- trantor builds with `-Werror` under GCC and calls `X509_check_ip_asc`, which OpenSSL 4.1 deprecates. The index's OpenSSL is now configured with `--api=3.0`: everything is built, but a consumer sees 3.0's deprecations, the API projects are written against.
- The sweep can now `mud add` what a project's instructions install before its first build (`add` in [projects.toml](../../tests/sweep/projects.toml)), and sweeps with the branch's own index.

Left: PostgreSQL on Windows. Windows takes longer since OpenSSL is built there too (8 of its 14 minutes are the dependencies).

**userver 3.3, core alone** (`userver-core`: every driver off, as in [projects.toml](../../tests/sweep/projects.toml)), Linux. userver looks each library up and, when it is not found, downloads it with CPM.cmake. `mud` builds each such declaration itself (cctz, crypto++ through cryptopp-cmake, fmt, base64, googletest, benchmark, re2), with no line in `mud.toml`; what userver looks up `REQUIRED`, and the declarations `mud` cannot build, are added. What a user does, once, outside `mud`, as userver's instructions say (Ubuntu 24.04; `--break-system-packages` is Debian's guard for the user's own Python):

```
sudo apt install python3-venv python3-pip python3-dev
python3 -m pip install --user --break-system-packages -r scripts/chaotic/requirements.txt \
  -r testsuite/requirements.txt -r testsuite/requirements-testsuite.txt \
  -r testsuite/requirements-internal-tests.txt -r scripts/pylint/requirements.txt
```

(the last four lists only for its tests; the first alone is Jinja2, PyYAML, pydantic and transliterate)

and then, in the project:

```
mud add boost openssl yaml-cpp zstd jemalloc zlib libev nghttp2 liburing c-ares curl
```

with these lines of `mud.toml`, besides the drivers switched off:

```toml
[cmake]
options = { USERVER_PIP_USE_SYSTEM_PACKAGES = true, USERVER_CHAOTIC_FORMAT = false, USERVER_CHECK_PACKAGE_VERSIONS = false }
```

and, for a program to run, `USERVER_BUILD_TESTS = true, USERVER_FEATURE_TESTSUITE = true` besides.

`USERVER_PIP_USE_SYSTEM_PACKAGES` is userver's own switch: the virtual environment its code generators run in sees the packages of the Python `mud` chose (the first `python3` on `/usr/bin:/bin`, with the user's `HOME`, so the user's site-packages too). pip still asks PyPI whether newer versions exist; the offline proxy refuses it, pip retries a few seconds and keeps what is installed, so `USERVER_PIP_OPTIONS = "--no-index"` is not needed. `USERVER_CHAOTIC_FORMAT = false` because the formatting of generated code needs `clang-format`; with it installed, `variables-from-machine = ["CLANG_FORMAT_BIN"]` under `[cmake]` instead. Why each library is added:

- boost: its declaration patches Boost.Locale's CMake file, which `mud` does not apply (below); the index's Boost answers userver's `find_package(Boost)`.
- curl: userver's fallback pins curl 7.81, which does not build with OpenSSL 4 (`ASN1_INTEGER` is opaque there); the index's curl 8.24 answers `find_package(CURL)`.
- openssl: userver's fallback builds OpenSSL itself, in the fetched folder, at build time.
- the rest: looked up `REQUIRED` (yaml-cpp, zstd, jemalloc, zlib, libev, nghttp2, liburing) or asked for by `mud` (c-ares).

`USERVER_CHECK_PACKAGE_VERSIONS = false` is userver's switch too, which its own message suggests: userver reads a library's version from `dpkg`, else from its pkg-config file, and re2's says `10.0.0` (re2 numbers its `.pc` file by ABI, `Version: @SONAME@.0.0` in its own `re2.pc.in`, not `mud`), below the `20180101` userver asks for; crypto++ through cryptopp-cmake installs no `libcrypto++.pc` at all. With the check on, userver ignores the store's copy and falls back to its CPM declaration, which on this path cannot work with any `mud` (below, "Left").

**The core builds, and a service of its own runs** ([50863791249](https://github.com/flicksell/mudskipper/actions/runs/50863791249)): with its tests, 1749 build steps and 31 programs (its unit tests, benchmarks and the services of its functional tests) in 38m30s with every dependency built from nothing; `mud build` again 0.4s; `mud run --bin userver-core-tests-dynamic-configs -- --help` prints the service's usage. The libraries alone, without the tests, are 866 steps in 14m40s ([50828140154](https://github.com/flicksell/mudskipper/actions/runs/50828140154)). userver defines no program of its own without its tests, and builds its samples only with them; its tests need its testsuite on (without it, `core/functional_tests/static_service` sets properties on a test that does not exist) and the Python packages above.

**Next wall: the samples do not link** ([50855051653](https://github.com/flicksell/mudskipper/actions/runs/50855051653)): `userver-samples-config_service` and `userver-samples-testsuite-support` stop at `cannot find -lnghttp2`, right after the store's `libcurl.a` on their link line, with no `-L` for nghttp2's folder; the core's own services, in folders below `core/`, link. The plain `nghttp2` is what curl's installed `FindNGHTTP2.cmake` makes `CURL::nghttp2` link, with nghttp2's library folder as its link directory; `samples/` is a sibling of `core/`, where userver looks curl up. The same layout (curl looked up in one folder, a program linking through it in a sibling) links on macOS, so the cause, on Linux, is still open.

What it needed in `mud`:

- Boost: userver's `find_package(Boost)` is optional, because `USERVER_DOWNLOAD_PACKAGES` is on by default; on a machine with Boost installed it is found, under `mud` nothing answers it until Boost is a dependency, so userver declares Boost 1.89 through CPM, with a patch for `libs/locale/CMakeLists.txt`. The `source_group` error is Boost 1.89's own with CMake 4.5 (the patch is upstream PR 273), not the `.source` copy. `mud` does not apply a declaration's `PATCH_COMMAND`; it now says so when it announces the package, and the failed build's help says so too and ends with `mud add boost`, after which the index's Boost answers userver's `find_package` (or the CPM request) and the patch is not needed.
- The discovery loop guessed five dependencies for that error, one 50-second configure each, because Boost had looked them up optionally before failing. It now guesses only a lookup that the configure's `CMake Error` text names, so an error no dependency fixes is shown at once.
- The help of that error suggested submodules for a source that is an archive; it now does so only for a git source.
- crypto++: cryptopp-cmake fetches the library's sources with `FetchContent`. A new index entry `cryptopp` builds cryptopp-cmake and pins those sources with `vendor`; userver's declaration of cryptopp-cmake maps to it by URL.
- New index entries for what userver requires and the index lacked: `libev`, `jemalloc` (checked on Linux; on macOS its build does not find the SDK's `math.h`), `liburing` (Linux).
- Declarations made from a function (CPM's), which no `FetchContent_Declare` in the project's files spells out, were forgotten from one configure to the next within a build: the hook was told only the last configure's declarations, so an earlier one was declared again and stopped the build ("its configure did not take what mud built"). Every declaration a build took is now told to the hook; the error, when it still happens, says why the hook did not take the request and names the index's package.

- curl 7 caches `/dev/urandom` as `RANDOM_FILE`, a `FILEPATH` entry, which the cache check took for something picked up from the machine. A device is the kernel's, and is now left out of the check.
- curl's own `FindZstd` and `FindNGHTTP2`, answered from the store, make `CURL::zstd` and `CURL::nghttp2`, which link the plain names `zstd` and `nghttp2`. Since those targets count among the lookup's, the hook made `zstd` a name for `CURL::zstd`: a cycle, in which curl's own walk of its link graph (`curl_collect_target_link_options`) ran out of recursion depth. A short name is now never the target that links it.
- A Find module of the project's that turned `<Name>_FOUND` off after `find_package_handle_standard_args` had set it and `<NAME>_FOUND` on (userver's `Findre2` for the version) was answered with `<Name>_FOUND` set back on: the hook took `<NAME>_FOUND` for the answer and filled `<Name>_FOUND` in. CMake leaves it off, and userver then goes on to its own copy; the hook now fills it in only when the module left it undefined. That is why the CPM path left no `re2::re2`: userver never reached it.
- On that path, CPM.cmake writes `re2-config.cmake` into CMake's redirects folder before it fetches, a file that defines no target and names the subdirectory CPM is about to add. The hook answered the declaration from the store, but its own lookup of the store's config file found CPM's first and made nothing. Before it answers a name, the hook now removes that spelling as it removes its own stubs. A plain `FetchContent_Declare` writes no such file, which is why it gave `re2::re2`.
- The sweep can run setup commands per project and system (`setup` in [projects.toml](../../tests/sweep/projects.toml)), for what a project's instructions install outside `mud`, and reads `mud add` from a help line that offers another way after it.

**Left on userver's CPM path**, which `USERVER_CHECK_PACKAGE_VERSIONS = false` avoids, and which are decisions about `mud` rather than fixes:

- `mud` configures every project with `CPM_USE_LOCAL_PACKAGES=ON` ([interception.md](../contracts/interception.md), "Configure command for a dependency"), so that CPM.cmake first looks a package up with `find_package`, which the hook answers. CPM passes the declaration's `VERSION` to it, and re2's, `2023-03-01`, is no version to CMake: `find_package called with invalid argument "2023-03-01"`, an error that fails the configure, where a user's own CPM, with the variable off, goes straight to the download. Dropping the variable costs the answer for CPM older than 0.40, which never reaches `FetchContent_MakeAvailable`.
- After `CPMAddPackage`, userver marks the targets of the added subdirectory as system ones, reading `get_property(DIRECTORY "${re2_SOURCE_DIR}" SUBDIRECTORIES)`. Answered from the store, `re2_SOURCE_DIR` is the store's source folder, which CMake never added, and the read is an error. FetchContent's contract is that the source folder was added; `mud` gives the folder and adds nothing.

**userver with drivers** (`userver`: the core, and SQLite, Redis, RabbitMQ and ClickHouse; `mud add sqlite3 hiredis` besides the core's), Linux. RabbitMQ's amqp-cpp and ClickHouse's abseil build from userver's declarations; **the next wall is clickhouse-cpp**, which userver declares with CPM and `mud` builds, but whose install holds no CMake package, and several static libraries (its own and the ones it bundles), so `mud` cannot write one either ("installs no CMake package"). It needs an index entry with the settings that make it install a usable package, or the four lines of `mud.toml` the error asks for. PostgreSQL is out of reach: userver links `libldap`, GSSAPI and the server's internal headers, or a shared `libpq`.

**macOS, core:** userver's own Find modules ask Homebrew for each package's version (`brew list --versions`) and stop without `brew`, which `mud` keeps out of a build: not cheap.

## Problems in mud

Grouped by cause, the cause that blocks most projects first. Each has the smallest `CMakeLists.txt` that reproduces it, taken from a failing project; "checked" means it was run with `mud` built from `main` at e274433 in an empty folder on a Mac and fails the same way.

### 1. A lookup of an index library that mud answers "not found" without naming it: 9 projects (17 project-systems)

When a lookup is optional, or is not a `find_package` at all, `mud` answers it "not found" and says nothing, the project stops with its own message, and the error names nothing to `mud add`. The library is in the index every time.

- optional `find_package`: CMake (OpenSSL in its curl, zlib in its libarchive; all three systems), i2pd (`ZLIB::ZLIB`; all three systems), transmission (a crypto library; Windows), textadept (Curses; Linux), mGBA (on Linux SDL, so that it builds without its front end; on macOS probably PNG, so that its bundled libpng is used and fails with `fp.h`);
- `pkg_check_modules`: timg (`libsixel`), endless-sky (`flac++`, macOS);
- `find_library`: endless-sky (`openal`; Linux, Windows, after GLEW on today's `main`);
- `check_include_file`: lighttpd (`pcre2.h`, macOS);
- `find_program`: neovim (a Lua interpreter, which `mud add luajit` provides; all three).

```cmake
cmake_minimum_required(VERSION 3.20)
project(optional C)
find_package(ZLIB)
if(NOT ZLIB_FOUND)
  message(FATAL_ERROR "zlib is required")
endif()
```

Checked: "zlib is required", `error: configuring `optional` failed`, and no `mud add zlib`; CMake's own output has "mud: package ZLIB is not a dependency of this build". Checked the same way: `pkg_check_modules(DEFLATE REQUIRED IMPORTED_TARGET libdeflate)` ("The following required packages were not found: libdeflate") and `check_include_file(pcre2.h HAVE_PCRE2_H)` followed by a fatal error.

### 2. mud finds no Python on Windows: 10 projects (fixed)

`internal::find_python` (`src/toolchain/tools.cpp`) split `PATH` at `:` and looked for a file called `python3`. Windows separates `PATH` with `;`, has a `:` in every entry (`C:\...`) and calls the program `python.exe`, so no interpreter was ever chosen; then `Python`, `Python3` and `PythonInterp` were not on the tool allowlist and every lookup of them was refused as a library that is "neither a dependency nor in the index", and one before `project()` by the static check. It blocked on Windows: LLVM, shaderc, z3, DuckDB (before `project()`), luau, glslViewer, doxygen, uncrustify, wabt, slang.

```cmake
cmake_minimum_required(VERSION 3.20)
project(py C)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
```

**Fixed** on the `windows-python` branch: on Windows `mud` takes the first `python.exe` or `python3.exe` in the user's `PATH`, leaving out the `WindowsApps` folders (without the Microsoft Store's Python, the files of those names there only open the Store), and failing that the interpreter the `py` launcher starts; the path goes to CMake with `/` separators. The three names are then on the tool allowlist as on Linux and macOS, before `project()` too ([toolchain.md](../contracts/toolchain.md), "Build environment"). The end-to-end test `test_python_generates_a_source_file_while_a_wrapped_project_builds` builds a project that looks Python up before `project()` and under all three names, and generates a source file with it, on all three systems, and checks that each Find module and the build used the interpreter `mud` chose, not a decoy earlier on `PATH`. In run [50653430620](https://github.com/flicksell/mudskipper/actions/runs/50653430620) z3, shaderc, luau, wabt and uncrustify build on Windows (uncrustify's tests reach the 15-minute cap there). LLVM, DuckDB, glslViewer, doxygen and slang were not run again: LLVM and DuckDB take too long for that; slang fails at Boost's `regex` on Linux and macOS (problem 3).

### 3. Index entries that do not build or do not answer: 10 projects (19 project-systems)

- **Fixed** (by a rule, no entry line): `curl` is answered from its own config file, which does not set FindCURL's `CURL_INCLUDE_DIR`; projects that use the variable compiled without curl's headers: yquake2 (Linux, Windows) and Craft (Windows), "`curl/curl.h`: No such file or directory". (On macOS the SDK's `curl.h` hid it.) A `find_package` answered from the store now sets the result variables of CMake's Find modules that the answer left unset, from the package's linked targets ([interception.md](../contracts/interception.md), "Result variables"): `CURL_INCLUDE_DIR` and `CURL_LIBRARY` for curl. See "Find-module variables" below.
- **Fixed** (corpus runs [50644641490](https://github.com/flicksell/mudskipper/actions/runs/50644641490), [50648838639](https://github.com/flicksell/mudskipper/actions/runs/50648838639)): `libsodium` now answers `sodium` (with alias `sodium -> libsodium::libsodium`; Linux and macOS, skipped on Windows as a `commands` recipe), and `libuv` now answers `UV` (with aliases `uv` and `libuv::libuv -> libuv::uv_a`; all three systems). An entry's `aliases` were made for `FetchContent` only; they are now made for a plain `find_package` too, so `find_package(sodium)` gives `sodium` and `find_package(PThreads4W)` gives `PThreads4W::PThreads4W`.
- `inih` has no `INIReader` library: exiv2 (all three; its `Findinih.cmake` looks for both). Checked: with `mud add inih`, `find_library(INIREADER_LIB NAMES INIReader REQUIRED)` fails.
- Boost's `regex` component ("`boost_regex` installs nothing", slang on Linux and macOS): not a fault in `registry/boost.toml`. `boost`'s superproject installs `boost_regex` and the other header-only components (`boost::regex` verified in corpus run [50644641490](https://github.com/flicksell/mudskipper/actions/runs/50644641490) on all three systems). Slang instead declares standalone `MikePopoloski/regex` with `FetchContent_Declare(... SOURCE_SUBDIR _no_build_)`, which has no `install()` rules outside Boost (same FetchContent class as problem 6).
- `openal-soft` does not compile with this MSVC (`alc.cpp(1784): error C3889`, a ranges call): dhewm3 and woof on Windows.
- `hwloc` is built with `commands`, which Windows does not support yet: xmrig on Windows. Since the `windows-commands` branch `commands` recipes run on Windows, but hwloc's is written for `sh` and `make` and has none for Windows; hwloc ships a CMake build for Windows (`contrib/windows-cmake`), which an index entry cannot choose on one system while the others use a recipe ([index.md](../contracts/index.md), "A recipe on one system").
- A version check the store's copy fails, on Windows only (**fixed**, run [50653430620](https://github.com/flicksell/mudskipper/actions/runs/50653430620)): i2pd ("requires `boost_atomic` version 1.93.0, which the store's copy does not satisfy"), ccache ("requires `Zstd` version 1.3.4, which the built `zstd` does not satisfy"). No version was the cause: `mud` says "version" whenever the refused call names one. i2pd sets `Boost_USE_STATIC_LIBS OFF` on Windows only, and the version file of each of Boost's static libraries refuses itself then; `registry/boost.toml` now sets it `ON` as a find-variable, as the store's Boost is static. Behind that, i2pd's `find_package(Boost COMPONENTS ...)` read CMake's own FindBoost through the hook's folder of Find modules, which under the hook's policies (`CMP0167`) stops with an error, on every system; that folder now leaves out the modules a policy removes. ccache's own `FindZstd` looks for a library called `zstd`, and with MSVC zstd names its static library `zstd_static.lib`; the next one, `FindHiredis`, looks for `hiredis`, and hiredis built for the dev profile, Debug on Windows, is `hiredisd.lib`. A search confined to the store now also takes `<name>_static.lib`, `<name>d.lib` and `<name>_staticd.lib` on Windows ([interception.md](../contracts/interception.md), "From the store", step 5). Both now stop later: i2pd at OpenSSL, which is built with `commands` (not on Windows yet; **fixed** on the `windows-commands` branch, where OpenSSL builds with Perl and `nmake` and i2pd stops at its optional `ZLIB`, as on Linux and macOS, in run [50671119799](https://github.com/flicksell/mudskipper/actions/runs/50671119799)), and ccache at its link, because it links MSVC's static runtime on Windows (`CMAKE_MSVC_RUNTIME_LIBRARY` `MultiThreaded`) and the store's libraries use the DLL runtime (`hiredisd.lib(async.c.obj) : error LNK2019: unresolved external symbol __imp_stricmp`). **Fixed** on the `windows-commands` branch: dependencies are built for the runtime the project's compile commands use ([toolchain.md](../contracts/toolchain.md), "MSVC runtime library"), and ccache builds and runs on Windows in run [50666416291](https://github.com/flicksell/mudskipper/actions/runs/50666416291) (49 of its 56 tests pass, 48 on Linux).
- **Fixed** (corpus run [50644641490](https://github.com/flicksell/mudskipper/actions/runs/50644641490)): static `sdl2` on macOS now builds with `-fmodules`, embedding Mach-O framework autolink records into `libSDL2.a` so projects whose own `FindSDL2.cmake` links the archive directly (dhewm3) still pick up CoreHaptics, GameController, Metal, CoreVideo, ForceFeedback and the other frameworks. Verified on all three systems with `SDL_Init(0)`.

### Find-module variables

Many projects read the variables of CMake's old Find modules instead of linking targets. Which of them a store answer gives was measured with CMake 4.1.2 on macOS: a wrapped project that names each library of the index that one of CMake's own Find modules is for, looks each up as `find_package(<Name>)`, and prints every result variable the module documents and its `_INCLUDE_DIR` and `_LIBRARY` cache entries, once with the rule and once without it. Where a Find module of CMake's answers itself, it sets its own variables and the rule adds nothing to them; the rule fills what an answer from the library's config file leaves out, and never changes a variable already set (FindPNG's `PNG_LIBRARIES` is the same with and without it).

| Name | Answered by | Documented, unset without the rule | Unset with it |
|---|---|---|---|
| CURL | curl's `CURLConfig.cmake`, through `FindCURL` | `CURL_INCLUDE_DIR`, `CURL_LIBRARY` (read from its config file; curl is too large to build here) | none |
| ZLIB, BZip2 | `FindZLIB`, `FindBZip2` (Module-only) | none | none |
| PNG | `FindPNG` | `PNG_DEFINITIONS` | `PNG_DEFINITIONS`: set by the module for a shared libpng only, empty in plain CMake too |
| JPEG, Freetype, EXPAT, LibLZMA, SQLite3 | the module | none | none |
| GTest | GTest's config, through `FindGTest` | `GTEST_INCLUDE_DIRS` | none |
| LibXml2 | `FindLibXml2` | not measured: the store answer is rejected on macOS, because the module's `find_program` finds `/usr/bin/xmllint` outside the store | `LIBXML2_DEFINITIONS` is empty without pkg-config, as in plain CMake |
| TIFF | Tiff's config, through `FindTIFF` | not measured: the answer is rejected on macOS, because `FindTIFF` copies the SDK's `libm.tbd` from the target into `TIFF_LIBRARIES` | — |
| OpenSSL | `FindOpenSSL` | not measured (too large to build here); the module answers itself | — |

No variable is left that a rule could know and an entry has to name, so there is no new key: a constant one (`GTEST_BOTH_LIBRARIES`, which `FindGTest` sets) could be given with `find-variables`, which are set before the lookup and so never replace what the package's files set. The two rejected answers are faults of their own, open: a store answer that reaches the SDK's `libm.tbd` or a program in `/usr/bin` is refused, though neither is a library the store should have built.

### 4. Downloads during configure: 2 projects (6 project-systems), fixed

The offline configure stops `file(DOWNLOAD)` by design, and the error does not say why. Ogre downloads pugixml, zlib, freetype and SDL in its configure; tracy declares PPQSort through CPM, and PPQSort's own CMake downloads `CPM.cmake` (all three systems). OpenCV's downloads of IPP and ADE fail the same way, but OpenCV goes on without them.

```cmake
cmake_minimum_required(VERSION 3.20)
project(download C)
file(DOWNLOAD https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz
     ${CMAKE_BINARY_DIR}/pugixml.tar.gz STATUS status)
list(GET status 0 code)
if(NOT code EQUAL 0)
  message(FATAL_ERROR "Downloading pugixml failed: ${status}")
endif()
```

Checked: `Downloading pugixml failed: 7;"Couldn't connect to server"`, `error: configuring `download` failed`.

**Fixed.** After a configure fails, `mud` runs it again with CMake's trace when the source mentions a download ([interception.md](../contracts/interception.md), "Downloads during a configure"). A `file(DOWNLOAD)` with a hash into the build folder is fetched once into `~/.mud/downloads/` and given to the configure, which then finds it and goes on: PPQSort's `CPM.cmake` is fetched that way. Any other is named in the error with the line that asked and what to do: ``configuring `download` failed, and mud stopped a download it made: https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz, at CMakeLists.txt:3``; for Ogre the way out is `OGRE_BUILD_DEPENDENCIES = false` and `mud add` of what it then looks up. A download without a hash is not let through, even with a setting: nothing can check what it gives. Tests: [test_downloads.py](../../tests/e2e/test_downloads.py). Still open for tracy: after `CPM.cmake`, PPQSort adds `PackageProject.cmake` with CPM 0.38, which uses `FetchContent_Populate`; that is now named in the error (with `vendor` as the way out) rather than answered.

### 5. Ninja only: 4 projects (6 project-systems)

`mud` always generates for Ninja, and some projects build only with another generator. Tera Term requires a Visual Studio generator ("CMAKE_GENERATOR_PLATFORM must be Win32, x64, or ARM64"); jsonnet's static and shared libraries both write `jsonnet.lib` ("multiple rules generate jsonnet.lib") and tidy-html5's two libraries the same `tidyd.pdb` (LNK1201, twice), which only Ninja minds; civetweb's unit tests build `libcheck` with `ExternalProject_Add` and no `BUILD_BYPRODUCTS`, which Ninja cannot schedule (all three systems). Arguably the projects', but every Windows developer meets them through `mud`.

```cmake
cmake_minimum_required(VERSION 3.20)
project(ninjaonly C)
if(NOT CMAKE_GENERATOR_PLATFORM MATCHES "^(Win32|x64|ARM64)$")
  message(FATAL_ERROR "CMAKE_GENERATOR_PLATFORM must be Win32, x64, or ARM64")
endif()
```

Checked (Tera Term's check, which fails on every system under `mud`).

### 6. FetchContent declarations mud cannot take: 2 projects (5 project-systems), fixed

- A declared library with no `CMakeLists.txt` is an error, where FetchContent only downloads it and the project compiles its files: Box2D's samples declare `implot` (all three).
- A declaration whose name is an index package's, from another source, is an error: textadept declares `lua` from lua.org (macOS, Windows).

```cmake
cmake_minimum_required(VERSION 3.24)
project(fcnocmake CXX)
include(FetchContent)
FetchContent_Declare(implot GIT_REPOSITORY https://github.com/epezent/implot.git GIT_TAG v0.16)
FetchContent_MakeAvailable(implot)
```

Checked: "`implot` has no CMakeLists.txt". Checked too: `FetchContent_Declare(lua URL https://www.lua.org/ftp/lua-5.4.7.tar.gz)` with `FetchContent_MakeAvailable(lua)` gives "has the name of the index package `lua`, whose source is another".

**Fixed** ([wrapped.md](../contracts/wrapped.md), "FetchContent declarations"). A declared library that `FetchContent` would not build, because it has no `CMakeLists.txt` or the index builds it from a recipe, is fetched, pinned in the lockfile and populated (`<name>_SOURCE_DIR`, `<name>_BINARY_DIR`, `<name>_POPULATED`), with no target and no store entry: implot, and Box2D's `imgui`, which the index builds from a recipe and which Box2D's samples compile as their own `imgui` target. A declaration named like an index package from another source takes that package's place, built from the declared source without the index entry's settings, unless `mud.toml` names the package: textadept's `lua`, which has no CMake build either, is then only fetched. Tests: `FetchContentSourceOnly` and `FetchContentAnotherSource` in [test_fetchcontent_declared.py](../../tests/e2e/test_fetchcontent_declared.py).

### 7. A nested CMake cannot find mud's Ninja: 2 projects (4 project-systems)

`ExternalProject_Add` configures its sub-build with the parent's generator, Ninja, without `CMAKE_MAKE_PROGRAM`, and `mud`'s Ninja is not on the build's `PATH`: "CMake was unable to find a build program corresponding to "Ninja"". A machine with its own `ninja` hides it (it built on the first Linux attempt, whose image had one). ioquake3 (its QVM tools) and transmission, on Linux and macOS. ioquake3 built on Windows, probably because that runner has a `ninja` on `PATH`.

```cmake
cmake_minimum_required(VERSION 3.20)
project(ep C)
include(ExternalProject)
ExternalProject_Add(tool SOURCE_DIR ${CMAKE_SOURCE_DIR}/tool INSTALL_COMMAND "")
```

with `tool/CMakeLists.txt` a one-file executable. Checked, with `PATH=/usr/bin:/bin` and `MUD_NINJA` set.

### 8. `find_package` of a tool before `project()`: 1 project (3 project-systems), fixed

The static check refuses every `find_package` before the first `project()` but the allowlisted tools, also inside an `if` that is on by default. OpenRCT2 looks for `CCache` first, so that `project()` can use it.

```cmake
cmake_minimum_required(VERSION 3.20)
option(USE_CCACHE "" ON)
if(USE_CCACHE)
  find_package(CCache)
endif()
project(preproj C)
```

Checked: "`CMakeLists.txt:4` calls find_package() before project(), before mud's toolchain and hook are loaded". The same file with `Python3` builds on the Mac (DuckDB's case, which fails on Windows only, through problem 2).

**Fixed** ([wrapped.md](../contracts/wrapped.md), "Checks before configuring"). `CCache`, `ccache` and `sccache` are on the tool allowlist, and `find_program` of `ccache` or `sccache` is let through before `project()`. Any other optional `find_package` before `project()` is let through too and answered "not found" (with `CMAKE_DISABLE_FIND_PACKAGE_<Name>`, which the hook switches off when it loads, so that later lookups of the name are answered from the store), with a warning; only a `REQUIRED` one is still refused. Test: `test_an_optional_lookup_before_project_is_not_found_there_and_answered_after` in [test_wrapped_errors.py](../../tests/e2e/test_wrapped_errors.py), with the fixture `wrapped/openrct2-shape`.

## Missing from the index

Most wanted first.

| Library | Blocks | Asked for as | On today's `main` |
|---|---|---|---|
| Vulkan loader (and `Vulkan` as a name) | Dear ImGui's GLFW+Vulkan example (all three), Sascha Willems' Vulkan examples (Linux; MoltenVK on macOS) | `find_package(Vulkan)`, `find_library(vulkan)` | Open: the loader belongs to the machine's graphics driver or SDK, like OpenGL, and is to be taken from there rather than built |
| GTK 3, poppler (and GLib) | xournalpp (Linux, macOS), textadept's GTK front end | pkg-config | GLib is in; GTK and poppler are not |
| Cap'n Proto | Bitcoin Core (Linux, macOS: its IPC is on by default) | `find_package(CapnProto)` | **Added** (`capnproto`, with `capnp` and `capnpc-c++` tools; Linux, macOS and Windows pass in corpus run [50644641490](https://github.com/flicksell/mudskipper/actions/runs/50644641490)) |
| libgcrypt, gnutls | weechat (Linux, macOS) | pkg-config | `gnutls` not added (requires Nettle/GMP plus a large autotools build); `libgcrypt` left to its own change |
| CUnit, PThreads4W | mosquitto (its tests on macOS; its threads on Windows) | `find_package` | **Added** (`cunit` passes on all three systems; `pthreads4w` passes on Windows in corpus run [50644641490](https://github.com/flicksell/mudskipper/actions/runs/50644641490)). Its entry now says `systems = ["windows"]`: elsewhere a project that names it builds without it, and the corpus skips it there without a setting of its own |
| implot, ImGuizmo | Box2D's samples (`implot`), projects with an ImGui editor | `FetchContent`, a copy of their files | **Added**: both are a few source files built against imgui, written as `sources` recipes with `deps = ["imgui"]` |
| libepoxy | mGBA on Windows | its own module | **Added** (`libepoxy`, Meson `commands` recipe; macOS passes in [50644641490](https://github.com/flicksell/mudskipper/actions/runs/50644641490), Linux passes in [50648838639](https://github.com/flicksell/mudskipper/actions/runs/50648838639); skipped on Windows as a `commands` recipe) |
| GLEW | endless-sky (all three) | `find_package(GLEW)` | in since; endless-sky now stops at problem 1 |

## Not on this system, or needs what no build tool provides

- flac needs `pandoc` for its man pages, on by default from a git checkout (all three).
- btop needs `std::ranges::to`, which GCC 13 lacks.
- doxygen needs bison 2.7; the Xcode tools have 2.3.
- angband's default front end is X11, which macOS lacks; on Windows it needs `pkg-config`.
- gRPC on Windows needs `-DCMAKE_CXX_STANDARD=17`, as its build instructions say: MSVC defaults to C++14, and wrapped mode leaves the project's standard alone (a manifest with `cpp = 17` would set it).
- Tic-80 compiles with warnings as errors, which this MSVC trips (C2220).
- Notepad++'s CMake expects a Scintilla library built beforehand (`find_library(SCINTILLA_STATIC_LIBRARY)`).
- mosquitto's man pages need `xsltproc` (Linux).
- Craft's bundled GLEW needs GLU (`GL/glu.h`), which is neither in the image nor on the system allowlist (Linux).

## Results

Every project on every system, as `run.py --merge` prints it from both runs. "Class" is the classifier's and "unclassified" rows are classified by hand above.

| Project | Ref | System | Outcome | Adds | Build | Again | Test | Run | Class | First error |
|---|---|---|---|---|---:|---:|---|---|---|---|
| ada | v4.1.1 | linux | builds with no manifest |  | 4.5s | 0.0s | no tests | builds is the result |  |  |
| ada | v4.1.1 | macos | builds with no manifest |  | 4.6s | 0.0s | no tests | builds is the result |  |  |
| ada | v4.1.1 | windows | builds with no manifest |  | 6.1s | 0.2s | no tests | builds is the result |  |  |
| angband | 4.2.6 | linux | builds with no manifest |  | 6.4s | 0.1s | skipped | builds is the result |  |  |
| angband | 4.2.6 | macos | fails |  | 0.8s |  |  |  | unclassified: | CMake Error at src/cmake/macros/X11_Frontend.cmake:11 (message):   Support for X11 front end - Failed |
| angband | 4.2.6 | windows | fails |  | 1.1s |  |  |  | not on this system: tool pkg-config | error: `angband` needs `pkg-config`, which is not installed |
| binaryen | version_134 | linux | builds with options |  | 5m58s | 0.1s | skipped | pass |  |  |
| binaryen | version_134 | macos | builds with options |  | 4m15s | 0.1s | skipped | pass |  |  |
| binaryen | version_134 | windows | builds with options |  | 12m21s | 1.6s | skipped | pass |  |  |
| bitcoin | v32.1 | linux | fails | boost, sqlite3 | 3m54s |  |  |  | unclassified: | CMake Error at src/ipc/libmultiprocess/CMakeLists.txt:18 (message):   Cap'n Proto is required but was not found.    To resolve, choose one of the following:      - Install Cap'n Proto (version 1.0+ recommended)     - For Bitcoin Core compilation build with -DENABLE_IPC=OFF to disable multiprocess su |
| bitcoin | v32.1 | macos | fails | boost, sqlite3 | 4m55s |  |  |  | unclassified: | CMake Error at src/ipc/libmultiprocess/CMakeLists.txt:18 (message):   Cap'n Proto is required but was not found.    To resolve, choose one of the following:      - Install Cap'n Proto (version 1.0+ recommended)     - For Bitcoin Core compilation build with -DENABLE_IPC=OFF to disable multiprocess su |
| bitcoin | v32.1 | windows | builds after adds | boost, sqlite3 | 11m14s | 0.5s | skipped | pass |  |  |
| box2d | v3.2.0 | linux | fails |  | 17.9s |  |  |  | unclassified: | error: `implot` has no CMakeLists.txt |
| box2d | v3.2.0 | macos | fails |  | 16.5s |  |  |  | unclassified: | error: `implot` has no CMakeLists.txt |
| box2d | v3.2.0 | windows | fails |  | 14.9s |  |  |  | unclassified: | error: `implot` has no CMakeLists.txt |
| btop | v1.4.8 | linux | fails |  | 0.6s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:127 (message):   The compiler doesn't support std::ranges::to |
| btop | v1.4.8 | macos | builds with no manifest |  | 30.1s | 0.1s | pass (3) | pass |  |  |
| ccache | v4.14.4 | linux | builds after adds | xxhash, zstd, doctest, hiredis | 1m31s | 0.0s | fail 48/56 | pass |  |  |
| ccache | v4.14.4 | macos | builds after adds | xxhash, zstd, doctest, hiredis | 1m09s | 0.1s | pass (56) | pass |  |  |
| ccache | v4.14.4 | windows | builds after adds | xxhash, zstd, doctest, hiredis | 2m25s | 0.2s | fail 49/56 | pass |  |  |
| civetweb | v1.16 | linux | fails |  | 1.1s |  |  |  | unclassified: | ninja: error: 'third_party/lib/libcheck.a', needed by 'unittest/main-c-unit-test', missing and no known rule to make it |
| civetweb | v1.16 | macos | fails |  | 6.1s |  |  |  | unclassified: | ninja: error: 'third_party/lib/libcheck.a', needed by 'unittest/main-c-unit-test', missing and no known rule to make it |
| civetweb | v1.16 | windows | fails |  | 9.1s |  |  |  | unclassified: | ninja: error: 'third_party/lib/check.lib', needed by 'unittest/main-c-unit-test.exe', missing and no known rule to make it |
| cmake | v4.5.2 | linux | fails |  | 5.7s |  |  |  | unclassified: | CMake Error at Utilities/cmcurl/CMakeLists.txt:1007 (message):   Could not find OpenSSL.  Install an OpenSSL development package or   configure CMake with -DCMAKE_USE_OPENSSL=OFF to build without OpenSSL. |
| cmake | v4.5.2 | macos | fails |  | 14.4s |  |  |  | unclassified: | CMake Error at Source/Modules/CMakeBuildUtilities.cmake:116 (message):   CMAKE_USE_SYSTEM_ZLIB is ON but a zlib is not found! |
| cmake | v4.5.2 | windows | fails |  | 46.8s |  |  |  | unclassified: | CMake Error at Utilities/cmlibarchive/CMakeLists.txt:556 (MESSAGE):   CMake requires zlib to be available to libarchive |
| cmark | 0.31.2 | linux | builds with no manifest |  | 1.2s | 0.0s | pass (5) | pass |  |  |
| cmark | 0.31.2 | macos | builds with no manifest |  | 2.9s | 0.0s | pass (5) | pass |  |  |
| cmark | 0.31.2 | windows | builds with no manifest |  | 3.7s | 0.2s | pass (1) | pass |  |  |
| cppcheck | 2.23.1 | linux | builds with no manifest |  | 1m20s | 0.4s | no tests | pass |  |  |
| cppcheck | 2.23.1 | macos | builds with no manifest |  | 55.2s | 3.4s | no tests | pass |  |  |
| cppcheck | 2.23.1 | windows | builds with no manifest |  | 57.8s | 3.7s | no tests | pass |  |  |
| Craft | v1.0 | linux | fails | curl | 1m39s |  |  |  | unclassified: header GL/glu.h not found | /s/w/Craft/Craft/deps/glew/include/GL/glew.h:1186:14: fatal error: GL/glu.h: No such file or directory |
| Craft | v1.0 | macos | builds after adds | curl | 29.7s | 0.1s | skipped | builds is the result |  |  |
| Craft | v1.0 | windows | fails | curl | 4.8s |  |  |  | unclassified: header curl/curl.h not found | C:\s\w\Craft\Craft\src\auth.c(1): fatal error C1083: Cannot open include file: 'curl/curl.h': No such file or directory |
| devilutionX | 1.5.5 | linux | fails | sdl2 | 42.4s |  |  |  | missing from the index: sodium | error: `devilutionx` requires the CMake package `sodium`, which is neither a dependency nor in the index |
| devilutionX | 1.5.5 | macos | fails | sdl2 | 37.4s |  |  |  | missing from the index: sodium | error: `devilutionx` requires the CMake package `sodium`, which is neither a dependency nor in the index |
| devilutionX | 1.5.5 | windows | fails | sdl2 | 48.2s |  |  |  | missing from the index: sodium | error: `devilutionx` requires the CMake package `sodium`, which is neither a dependency nor in the index |
| dhewm3 | 1.5.5 | linux | builds after adds | openal-soft, sdl2 | 1m00s | 0.0s | skipped | builds is the result |  |  |
| dhewm3 | 1.5.5 | macos | fails | openal-soft, sdl2 | 1m13s |  |  |  | unclassified: | Undefined symbols for architecture arm64: |
| dhewm3 | 1.5.5 | windows | fails | openal-soft | 2m01s |  |  |  | problem in mud: index package `openal-soft` fails at building | C:\s\h\src\openal-soft-8a6f3f1e8e4317ef\alc\alc.cpp(1784): error C3889: call to object of class type 'std::ranges::views::_Transform_fn': no matching call operator found |
| DirectXMesh | dec2026 | windows | builds with no manifest |  | 7.8s | 0.2s | skipped | pass |  |  |
| DirectXTex | dec2026 | windows | builds with no manifest |  | 32.5s | 0.2s | skipped | pass |  |  |
| doxygen | Release_1_18_0 | linux | builds with no manifest |  | 2m28s | 0.1s | skipped | pass |  |  |
| doxygen | Release_1_18_0 | macos | fails |  | 3.2s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:261 (message):   Doxygen requires at least bison version 2.7 (installed: 2.3) |
| doxygen | Release_1_18_0 | windows | fails |  | 2.7s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python` is refused | error: `doxygen` requires the CMake package `Python`, which is neither a dependency nor in the index |
| duckdb | v2.0.1 | linux | builds with no manifest |  | 37m15s | 43.1s | skipped | pass |  |  |
| duckdb | v2.0.1 | macos | builds with no manifest |  | 19m40s | 2.8s | skipped | pass |  |  |
| duckdb | v2.0.1 | windows | fails |  | 18.5s |  |  |  | problem in mud: `CMakeLists.txt:4` calls find_package() before project(), before mud's toolchain and hook are loaded | error: `CMakeLists.txt:4` calls find_package() before project(), before mud's toolchain and hook are loaded |
| endless-sky | v0.11.4 | linux | fails | sdl2, libpng, libjpeg-turbo, libavif, glew | 1m23s |  |  |  | unclassified: | CMake Error at /s/h/hook/mud-hook-83e1eaa7e892c0d1.cmake:1724:EVAL:8:EVAL:1 (_find_library):   Could not find OPENAL using the following names: openal |
| endless-sky | v0.11.4 | macos | fails | sdl2, libpng, libjpeg-turbo, libavif | 1m21s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - flac++ |
| endless-sky | v0.11.4 | windows | fails | sdl2, libpng, libjpeg-turbo, libavif, glew | 1m44s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:94 (find_library):   Could not find OPENAL using the following names: openal |
| exiv2 | v0.28.9 | linux | fails | zlib, brotli, expat | 21.7s |  |  |  | unclassified: | CMake Error at cmake/Findinih.cmake:28 (message):   inih library not found |
| exiv2 | v0.28.9 | macos | fails | zlib, brotli, expat | 32.3s |  |  |  | unclassified: | CMake Error at cmake/Findinih.cmake:28 (message):   inih library not found |
| exiv2 | v0.28.9 | windows | fails | zlib, brotli, expat | 45.8s |  |  |  | unclassified: | CMake Error at cmake/Findinih.cmake:28 (message):   inih library not found |
| fastfetch | 2.73.0 | linux | builds with no manifest |  | 13.0s | 0.1s | no tests | pass |  |  |
| fastfetch | 2.73.0 | macos | builds with no manifest |  | 12.5s | 0.1s | no tests | pass |  |  |
| flac | 1.5.0 | linux | fails | libogg | 4.3s |  |  |  | not on this system: tool pandoc | CMake Error at CMakeLists.txt:312 (message):   Pandoc nor prebuild manpages are found.  Cannot install manpages.  Set   INSTALL_MANPAGES to OFF to build without man pages |
| flac | 1.5.0 | macos | fails | libogg | 8.8s |  |  |  | not on this system: tool pandoc | CMake Error at CMakeLists.txt:312 (message):   Pandoc nor prebuild manpages are found.  Cannot install manpages.  Set   INSTALL_MANPAGES to OFF to build without man pages |
| flac | 1.5.0 | windows | fails | libogg | 16.9s |  |  |  | not on this system: tool pandoc | CMake Error at CMakeLists.txt:312 (message):   Pandoc nor prebuild manpages are found.  Cannot install manpages.  Set   INSTALL_MANPAGES to OFF to build without man pages |
| glslViewer | 5.5.0 | linux | builds with no manifest |  | 33.6s | 0.1s | skipped | builds is the result |  |  |
| glslViewer | 5.5.0 | macos | builds with no manifest |  | 35.8s | 0.1s | skipped | builds is the result |  |  |
| glslViewer | 5.5.0 | windows | fails |  | 2.0s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python3` is refused | error: `glslViewer` requires the CMake package `Python3`, which is neither a dependency nor in the index |
| grpc | v1.86.1 | linux | builds with no manifest |  | 24m53s | 0.4s | skipped | pass |  |  |
| grpc | v1.86.1 | macos | builds with no manifest |  | 23m42s | 0.6s | skipped | pass |  |  |
| grpc | v1.86.1 | windows | fails |  | 21.9s |  |  |  | unclassified: | CMake Error at third_party/abseil-cpp/CMake/AbseilDll.cmake:758 (message):   The compiler defaults to or is configured for C++ < 17.  C++ >= 17 is   required and Abseil and all libraries that use Abseil must use the same C++   language standard |
| HiGHS | v1.16.1 | linux | builds with no manifest |  | 1m28s | 0.0s | pass (3) | pass |  |  |
| HiGHS | v1.16.1 | macos | builds with no manifest |  | 40.7s | 0.0s | pass (3) | pass |  |  |
| HiGHS | v1.16.1 | windows | builds with no manifest |  | 2m24s | 0.2s | pass (3) | pass |  |  |
| i2pd | 3.0.0 | linux | fails | boost, openssl | 7m43s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:392 (target_link_libraries):   Target "libi2pd" links to:      ZLIB::ZLIB    but the target was not found.  Possible reasons include:      * There is a typo in the target name.     * A find_package call is missing for an IMPORTED target.     * An ALIAS target is missing |
| i2pd | 3.0.0 | macos | fails | boost, openssl | 6m51s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:392 (target_link_libraries):   Target "libi2pd" links to:      ZLIB::ZLIB    but the target was not found.  Possible reasons include:      * There is a typo in the target name.     * A find_package call is missing for an IMPORTED target.     * An ALIAS target is missing |
| i2pd | 3.0.0 | windows | fails | boost, openssl | 18m27s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:392 (target_link_libraries):   Target "libi2pd" links to:      ZLIB::ZLIB    but the target was not found.  Possible reasons include:      * There is a typo in the target name.     * A find_package call is missing for an IMPORTED target.     * An ALIAS target is missing |
| imgui-glfw-vulkan | v1.93.1 | linux | fails |  | 0.7s |  |  |  | missing from the index: Vulkan | error: `example_glfw_vulkan` requires the CMake package `Vulkan`, which is neither a dependency nor in the index |
| imgui-glfw-vulkan | v1.93.1 | macos | fails |  | 1.1s |  |  |  | missing from the index: Vulkan | error: `example_glfw_vulkan` requires the CMake package `Vulkan`, which is neither a dependency nor in the index |
| imgui-glfw-vulkan | v1.93.1 | windows | fails |  | 2.0s |  |  |  | missing from the index: Vulkan | error: `example_glfw_vulkan` requires the CMake package `Vulkan`, which is neither a dependency nor in the index |
| ioquake3 | 2d3151f65e23f5959020ba030d68db546b6729f5 | linux | fails | sdl2 | 30.3s |  |  |  | problem in mud: a nested CMake (ExternalProject) cannot find mud's Ninja | CMake Error: CMake was unable to find a build program corresponding to "Ninja".  CMAKE_MAKE_PROGRAM is not set.  You probably need to select a different build tool. |
| ioquake3 | 2d3151f65e23f5959020ba030d68db546b6729f5 | macos | fails |  | 1.9s |  |  |  | problem in mud: a nested CMake (ExternalProject) cannot find mud's Ninja | CMake Error: CMake was unable to find a build program corresponding to "Ninja".  CMAKE_MAKE_PROGRAM is not set.  You probably need to select a different build tool. |
| ioquake3 | 2d3151f65e23f5959020ba030d68db546b6729f5 | windows | builds with no manifest |  | 26.7s | 0.3s | skipped | builds is the result |  |  |
| jolt | v5.7.0 | linux | builds with options |  | 55.3s | 0.0s | skipped | pass |  |  |
| jolt | v5.7.0 | macos | builds with options |  | 57.6s | 0.1s | skipped | pass |  |  |
| jolt | v5.7.0 | windows | builds with options |  | 1m18s | 0.2s | skipped | pass |  |  |
| jsonnet | v0.22.0 | linux | builds with no manifest |  | 28.5s | 0.1s | pass (57) | pass |  |  |
| jsonnet | v0.22.0 | macos | builds with no manifest |  | 23.5s | 0.1s | pass (57) | pass |  |  |
| jsonnet | v0.22.0 | windows | fails |  | 18.3s |  |  |  | unclassified: | ninja: error: build.ninja:412: multiple rules generate jsonnet.lib |
| libarchive | v3.8.11 | linux | builds with no manifest |  | 29.0s | 0.1s | fail 1134/1137 | pass |  |  |
| libarchive | v3.8.11 | macos | builds with no manifest |  | 59.5s | 0.1s | fail 1134/1137 | pass |  |  |
| libarchive | v3.8.11 | windows | builds with no manifest |  | 3m07s | 0.2s | timeout (1137) | pass |  |  |
| lighttpd | lighttpd-1.4.85 | linux | builds with no manifest |  | 8.6s | 0.0s | pass (9) | pass |  |  |
| lighttpd | lighttpd-1.4.85 | macos | fails |  | 9.7s |  |  |  | unclassified: | CMake Error at src/CMakeLists.txt:601 (message):   pcre2.h couldn't be found |
| llama.cpp | v1.2.0 | linux | builds with no manifest |  | 4m33s | 0.1s | skipped | pass |  |  |
| llama.cpp | v1.2.0 | macos | builds with no manifest |  | 3m07s | 0.3s | skipped | pass |  |  |
| llama.cpp | v1.2.0 | windows | builds with no manifest |  | 2m50s | 0.2s | skipped | pass |  |  |
| llvm-clang | llvmorg-23.1.8 | linux | builds with options |  | 1h10m | 0.6s | skipped | pass |  |  |
| llvm-clang | llvmorg-23.1.8 | macos | builds with options |  | 40m19s | 0.6s | skipped | pass |  |  |
| llvm-clang | llvmorg-23.1.8 | windows | fails |  | 23.0s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python3` is refused | error: `llvm-clang` requires the CMake package `Python3`, which is neither a dependency nor in the index |
| luau | 0.751 | linux | builds with no manifest |  | 3m23s | 0.0s | no tests | pass |  |  |
| luau | 0.751 | macos | builds with no manifest |  | 2m54s | 0.1s | no tests | pass |  |  |
| luau | 0.751 | windows | builds with no manifest |  | 4m32s | 0.5s | no tests | pass |  |  |
| mgba | 0.10.5 | linux | builds after adds | zlib | 23.8s | 0.1s | skipped | fail (exit 2) |  |  |
| mgba | 0.10.5 | macos | fails | zlib | 16.2s |  |  |  | unclassified: header fp.h not found | /Users/runner/work/_temp/s/w/mgba/mgba/src/third-party/libpng/scripts/../pngpriv.h:527:16: fatal error: 'fp.h' file not found |
| mgba | 0.10.5 | windows | fails | zlib | 18.8s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:747 (message):   Windows requires epoxy module! |
| mosquitto | v2.1.4 | linux | fails | cjson, openssl, sqlite3 | 2m01s |  |  |  | missing from the index: libmicrohttpd (pkg-config) | CMake Error at man/CMakeLists.txt:56 (message):   xsltproc not found: manpages cannot be built |
| mosquitto | v2.1.4 | macos | fails | cjson, openssl, sqlite3, googletest | 1m28s |  |  |  | missing from the index: CUnit | error: `mosquitto` requires the CMake package `CUnit`, which is neither a dependency nor in the index |
| mosquitto | v2.1.4 | windows | fails | cjson | 9.6s |  |  |  | missing from the index: PThreads4W | error: `mosquitto` requires the CMake package `PThreads4W`, which is neither a dependency nor in the index |
| nanomq | 0.25.7 | linux | builds with no manifest |  | 18.2s | 0.1s | no tests | pass |  |  |
| nanomq | 0.25.7 | macos | builds with no manifest |  | 19.5s | 0.1s | no tests | pass |  |  |
| nanomq | 0.25.7 | windows | builds with no manifest |  | 46.3s | 0.3s | no tests | pass |  |  |
| neovim | v0.13.0 | linux | fails |  | 0.2s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:196 (message):   Failed to find a Lua 5.1-compatible interpreter |
| neovim | v0.13.0 | macos | fails |  | 0.7s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:196 (message):   Failed to find a Lua 5.1-compatible interpreter |
| neovim | v0.13.0 | windows | fails |  | 1.2s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:196 (message):   Failed to find a Lua 5.1-compatible interpreter |
| ninja | v1.13.2 | linux | builds with no manifest |  | 31.0s | 0.0s | pass (1) | pass |  |  |
| ninja | v1.13.2 | macos | builds with no manifest |  | 38.2s | 0.1s | pass (1) | pass |  |  |
| ninja | v1.13.2 | windows | builds with no manifest |  | 1m03s | 0.2s | pass (1) | pass |  |  |
| notepad-plus-plus | v8.9.9.1 | windows | fails |  | 1.9s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:405 (find_library):   Could not find SCINTILLA_STATIC_LIBRARY using the following names:   libscintilla |
| ogre | v14.6.4 | linux | fails |  | 3.7s |  |  |  | problem in mud: downloads during configure, which mud blocks | CMake Error at CMake/Dependencies.cmake:118 (message):   Downloading   https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz   failed: "Could not connect to server" |
| ogre | v14.6.4 | macos | fails |  | 9.4s |  |  |  | problem in mud: downloads during configure, which mud blocks | CMake Error at CMake/Dependencies.cmake:118 (message):   Downloading   https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz   failed: "Couldn't connect to server" |
| ogre | v14.6.4 | windows | fails |  | 29.7s |  |  |  | problem in mud: downloads during configure, which mud blocks | CMake Error at CMake/Dependencies.cmake:118 (message):   Downloading   https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz   failed: "Could not connect to server" |
| opencv | 5.1.0 | linux | builds with options |  | 6m29s | 0.1s | skipped | pass |  |  |
| opencv | 5.1.0 | macos | builds with options |  | 6m21s | 0.2s | skipped | pass |  |  |
| opencv | 5.1.0 | windows | builds with options |  | 15m50s | 0.5s | skipped | pass |  |  |
| openrct2 | v0.5.8 | linux | fails |  | 3.7s |  |  |  | problem in mud: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded | error: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded |
| openrct2 | v0.5.8 | macos | fails |  | 4.3s |  |  |  | problem in mud: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded | error: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded |
| openrct2 | v0.5.8 | windows | fails |  | 21.7s |  |  |  | problem in mud: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded | error: `CMakeLists.txt:19` calls find_package() before project(), before mud's toolchain and hook are loaded |
| protobuf | v37.1 | linux | builds with options |  | 9m05s | 0.1s | skipped | pass |  |  |
| protobuf | v37.1 | macos | builds with options |  | 7m26s | 0.1s | skipped | pass |  |  |
| protobuf | v37.1 | windows | builds with options |  | 9m48s | 0.2s | skipped | pass |  |  |
| quickjs-ng | v0.18.0 | linux | builds with no manifest |  | 10.5s | 0.0s | no tests | pass |  |  |
| quickjs-ng | v0.18.0 | macos | builds with no manifest |  | 4.9s | 0.0s | no tests | pass |  |  |
| quickjs-ng | v0.18.0 | windows | builds with no manifest |  | 12.7s | 0.1s | no tests | pass |  |  |
| raylib-examples | 6.2 | linux | builds with options |  | 12.6s | 0.0s | skipped | builds is the result |  |  |
| raylib-examples | 6.2 | macos | builds with options |  | 35.5s | 0.1s | skipped | builds is the result |  |  |
| raylib-examples | 6.2 | windows | builds with options |  | 52.8s | 0.2s | skipped | builds is the result |  |  |
| sdl-tests | release-3.4.22 | linux | builds with options |  | 38.4s | 0.1s | skipped | builds is the result |  |  |
| sdl-tests | release-3.4.22 | macos | builds with options |  | 48.7s | 0.1s | skipped | builds is the result |  |  |
| sdl-tests | release-3.4.22 | windows | builds with options |  | 38.0s | 0.3s | skipped | builds is the result |  |  |
| shaderc | v2026.5 | linux | builds with options |  | 5m11s | 0.1s | skipped | pass |  |  |
| shaderc | v2026.5 | macos | builds with options |  | 4m52s | 0.4s | skipped | pass |  |  |
| shaderc | v2026.5 | windows | builds with options |  | 7m34s | 0.5s | skipped | pass |  |  |
| SkyEmu | v5 | linux | builds with no manifest |  | 1m35s | 0.1s | skipped | builds is the result |  |  |
| SkyEmu | v5 | macos | builds with no manifest |  | 2m27s | 0.4s | skipped | builds is the result |  |  |
| SkyEmu | v5 | windows | builds with no manifest |  | 2m00s | 0.3s | skipped | builds is the result |  |  |
| slang | v12.2 | linux | fails |  | 1.9s |  |  |  | problem in mud: index package `boost_regex`: installs nothing | error: `boost_regex` installs nothing |
| slang | v12.2 | macos | fails |  | 2.8s |  |  |  | problem in mud: index package `boost_regex`: installs nothing | error: `boost_regex` installs nothing |
| slang | v12.2 | windows | fails |  | 1.1s |  |  |  | problem in mud: mud chose no Python interpreter, so `Python` is refused | error: `slang` requires the CMake package `Python`, which is neither a dependency nor in the index |
| squirrel | v3.2 | linux | builds with no manifest |  | 2.6s | 0.0s | no tests | pass |  |  |
| squirrel | v3.2 | macos | builds with no manifest |  | 1.8s | 0.0s | no tests | pass |  |  |
| squirrel | v3.2 | windows | builds with no manifest |  | 5.5s | 0.2s | no tests | timeout (exit 1) |  |  |
| teraterm | v5.7.2 | windows | fails |  | 1.6s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:12 (message):   CMAKE_GENERATOR_PLATFORM must be Win32, x64, or ARM64   (CMAKE_GENERATOR_PLATFORM=) |
| textadept | textadept_13.1 | linux | fails |  | 0.4s |  |  |  | missing from the index: gtk+-3.0 (pkg-config) | CMake Error at CMakeLists.txt:44 (message):   No suitable UI found. |
| textadept | textadept_13.1 | macos | fails |  | 1.5s |  |  |  | problem in mud: a FetchContent declaration named `lua` from another source | error: `lua`, declared from https://lua.org/ftp/lua-5.5.1.tar.gz, has the name of the index package `lua`, whose source is another |
| textadept | textadept_13.1 | windows | fails |  | 1.8s |  |  |  | problem in mud: a FetchContent declaration named `lua` from another source | error: `lua`, declared from https://lua.org/ftp/lua-5.5.1.tar.gz, has the name of the index package `lua`, whose source is another |
| tic-80 | v1.4.1 | linux | builds with no manifest |  | 10.2s | 0.1s | skipped | builds is the result |  |  |
| tic-80 | v1.4.1 | macos | builds with no manifest |  | 13.9s | 0.1s | skipped | builds is the result |  |  |
| tic-80 | v1.4.1 | windows | fails |  | 40.3s |  |  |  | unclassified: | C:\s\w\tic-80\tic-80\src\studio\studio.c(2082): error C2220: the following warning is treated as an error |
| tidy-html5 | 5.8.0 | linux | builds with no manifest |  | 2.5s | 0.0s | no tests | pass |  |  |
| tidy-html5 | 5.8.0 | macos | builds with no manifest |  | 2.3s | 0.1s | no tests | pass |  |  |
| tidy-html5 | 5.8.0 | windows | fails |  | 3.6s |  |  |  | unclassified: | LINK : fatal error LNK1201: error writing to program database 'C:\s\w\tidy-html5\tidy-html5\.mud\build\dev\tidyd.pdb'; check for insufficient disk space, invalid path, or insufficient privilege |
| timg | v1.6.3 | linux | fails |  | 0.2s |  |  |  | missing from the index: libdeflate (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libsixel |
| timg | v1.6.3 | macos | fails |  | 0.3s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libsixel |
| tracy | v0.15.1 | linux | fails |  | 36.8s |  |  |  | problem in mud: index package `ppqsort` fails at configuring | CMake Error at cmake/CPM.cmake:19 (file):   file DOWNLOAD cannot compute hash on failed download      from url: "https://github.com/cpm-cmake/CPM.cmake/releases/download/v0.38.7/CPM.cmake"     status: [7;"Could not connect to server"] |
| tracy | v0.15.1 | macos | fails |  | 37.3s |  |  |  | problem in mud: index package `ppqsort` fails at configuring | CMake Error at cmake/CPM.cmake:19 (file):   file DOWNLOAD cannot compute hash on failed download      from url: "https://github.com/cpm-cmake/CPM.cmake/releases/download/v0.38.7/CPM.cmake"     status: [7;"Couldn't connect to server"] |
| tracy | v0.15.1 | windows | fails |  | 50.2s |  |  |  | problem in mud: index package `ppqsort` fails at configuring | CMake Error at cmake/CPM.cmake:19 (file):   file DOWNLOAD cannot compute hash on failed download      from url: "https://github.com/cpm-cmake/CPM.cmake/releases/download/v0.38.7/CPM.cmake"     status: [7;"Could not connect to server"] |
| transmission | 4.1.5 | linux | fails | curl | 1m18s |  |  |  | problem in mud: a nested CMake (ExternalProject) cannot find mud's Ninja | CMake Error: CMake was unable to find a build program corresponding to "Ninja".  CMAKE_MAKE_PROGRAM is not set.  You probably need to select a different build tool. |
| transmission | 4.1.5 | macos | fails | curl | 1m59s |  |  |  | problem in mud: a nested CMake (ExternalProject) cannot find mud's Ninja | CMake Error: CMake was unable to find a build program corresponding to "Ninja".  CMAKE_MAKE_PROGRAM is not set.  You probably need to select a different build tool. |
| transmission | 4.1.5 | windows | fails | curl | 56.2s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:300 (message):   Unable to find any supported crypto library. |
| uncrustify | uncrustify-0.84.0 | linux | builds with no manifest |  | 27.4s | 0.1s | pass (14) | pass |  |  |
| uncrustify | uncrustify-0.84.0 | macos | builds with no manifest |  | 32.3s | 0.1s | fail 13/14 | pass |  |  |
| uncrustify | uncrustify-0.84.0 | windows | builds with no manifest |  | 1m12s | 0.2s | timeout (14) | pass |  |  |
| upx | v5.3.1 | linux | builds with no manifest |  | 18.5s | 0.0s | pass (1500) | pass |  |  |
| upx | v5.3.1 | macos | builds with no manifest |  | 21.3s | 0.1s | fail 9/1500 | pass |  |  |
| upx | v5.3.1 | windows | builds with no manifest |  | 24.2s | 0.2s | pass (1599) | pass |  |  |
| UVAtlas | oct2025 | windows | builds with no manifest |  | 7.1s | 0.2s | skipped | fail (exit 2) |  |  |
| vulkan-examples | 4415c09b08f3042d12c018944cc6641e1cca07d3 | linux | fails |  | 3.4s |  |  |  | unclassified: | CMake Error at /s/h/hook/mud-hook-bdbc794bce7386b2.cmake:1724:EVAL:8:EVAL:1 (_find_library):   Could not find Vulkan_LIBRARY using the following names: vulkan |
| vulkan-examples | 4415c09b08f3042d12c018944cc6641e1cca07d3 | macos | fails |  | 6.2s |  |  |  | unclassified: | CMake Error at CMakeLists.txt:111 (find_library):   Could not find Vulkan_LIBRARY using the following names: MoltenVK |
| vulkan-examples | 4415c09b08f3042d12c018944cc6641e1cca07d3 | windows | builds with no manifest |  | 4m11s | 0.3s | skipped | builds is the result |  |  |
| wabt | 1.0.42 | linux | builds with no manifest |  | 1m10s | 0.2s | no tests | pass |  |  |
| wabt | 1.0.42 | macos | builds with no manifest |  | 1m03s | 0.5s | no tests | pass |  |  |
| wabt | 1.0.42 | windows | builds with no manifest |  | 1m19s | 0.7s | no tests | pass |  |  |
| weechat | v4.10.6 | linux | fails |  | 0.7s |  |  |  | missing from the index: libgcrypt (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libgcrypt>=1.8.0 |
| weechat | v4.10.6 | macos | fails |  | 2.2s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - libgcrypt>=1.8.0 |
| woof | woof_16.0.0 | linux | builds after adds | sdl3, openal-soft | 1m58s | 0.0s | skipped | builds is the result |  |  |
| woof | woof_16.0.0 | macos | builds after adds | sdl3, openal-soft | 1m28s | 0.0s | skipped | builds is the result |  |  |
| woof | woof_16.0.0 | windows | fails | sdl3, openal-soft | 2m08s |  |  |  | problem in mud: index package `openal-soft` fails at building | C:\s\h\src\openal-soft-8a6f3f1e8e4317ef\alc\alc.cpp(1784): error C3889: call to object of class type 'std::ranges::views::_Transform_fn': no matching call operator found |
| xmrig | v6.27.0 | linux | fails | hwloc | 13.0s |  |  |  | missing from the index: UV | error: `xmrig` requires the CMake package `UV`, which is neither a dependency nor in the index |
| xmrig | v6.27.0 | macos | fails | hwloc | 41.6s |  |  |  | missing from the index: UV | error: `xmrig` requires the CMake package `UV`, which is neither a dependency nor in the index |
| xmrig | v6.27.0 | windows | fails | hwloc | 3.0s |  |  |  | problem in mud: index package `hwloc` is built with `commands`, not on Windows | error: `hwloc` is built with `commands`, which Windows does not support yet |
| xournalpp | v1.3.8 | linux | fails |  | 40.6s |  |  |  | missing from the index: glib-2.0 (pkg-config) | CMake Error at /s/h/tools/cmake-4.5.1/cmake-4.5.1-linux-x86_64/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - glib-2.0 >= 2.32.0    - gtk+-3.0 >= 3.18.9    - poppler-glib >= 0.41.0    - gthread-2.0 >= 2.4.0    - libxml-2.0 >= 2.0.0 |
| xournalpp | v1.3.8 | macos | fails |  | 25.6s |  |  |  | unclassified: | CMake Error at /Users/runner/work/_temp/s/h/tools/cmake-4.5.1/cmake-4.5.1-macos-universal/CMake.app/Contents/share/cmake-4.5/Modules/FindPkgConfig.cmake:1250 (message):   The following required packages were not found:     - glib-2.0 >= 2.32.0    - gtk+-3.0 >= 3.18.9    - poppler-glib >= 0.41.0    - |
| yquake2 | QUAKE2_8_70 | linux | fails | sdl3, curl | 2m50s |  |  |  | unclassified: header curl/curl.h not found | /s/w/yquake2/yquake2/src/client/header/../curl/header/download.h:35:10: fatal error: curl/curl.h: No such file or directory |
| yquake2 | QUAKE2_8_70 | macos | builds after adds | sdl3, curl | 1m59s | 0.1s | skipped | builds is the result |  |  |
| yquake2 | QUAKE2_8_70 | windows | fails | sdl3, curl | 1m18s |  |  |  | unclassified: header curl/curl.h not found | C:\s\w\yquake2\yquake2\src\client\header\../curl/header/download.h(35): fatal error C1083: Cannot open include file: 'curl/curl.h': No such file or directory |
| z3 | z3-5.5.0 | linux | builds with no manifest |  | 14m17s | 0.1s | skipped | pass |  |  |
| z3 | z3-5.5.0 | macos | builds with no manifest |  | 9m27s | 0.2s | skipped | pass |  |  |
| z3 | z3-5.5.0 | windows | builds with no manifest |  | 18m00s | 0.2s | skipped | pass |  |  |
| znc | znc-1.10.3 | linux | builds with no manifest |  | 41.9s | 0.0s | no tests | pass |  |  |
| znc | znc-1.10.3 | macos | builds with no manifest |  | 33.1s | 0.1s | no tests | pass |  |  |
| zopfli | zopfli-1.0.3 | linux | builds with no manifest |  | 1.5s | 0.0s | no tests | pass |  |  |
| zopfli | zopfli-1.0.3 | macos | builds with no manifest |  | 1.3s | 0.0s | no tests | pass |  |  |
| zopfli | zopfli-1.0.3 | windows | builds with no manifest |  | 4.0s | 0.2s | no tests | pass |  |  |
