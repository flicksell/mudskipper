# How it works

How `mud` builds dependencies once, keeps isolated builds from seeing host libraries, trims unused library targets, and checks for leaks.

## The per-user store

Every machine has one per-user folder: `~/.mud` on macOS and Linux, `%LOCALAPPDATA%\mud` on Windows, or `MUD_HOME` when set.

```text
~/.mud/
  tools/<tool>-<version>/            managed CMake and Ninja
  index/                             fetched copy of registry/ from GitHub
  downloads/                         cached hashed files fetched during configures
  src/<name>-<source-id>/            unpacked pinned sources (read-only)
  src/<name>-<source-id>.writes      marker for sources whose configure writes into them
  store/<name>-<key16>/              built dependency install prefixes
  build/<name>-<key16>/              scratch build folders (removed on success; kept on failure)
  build/<name>-<key16>.log           CMake and compiler log for that build
  build/<name>-<key16>.source/       writable source copy when a configure writes into its source
  resolved/                          cached dependency-graph and trim resolutions
  pins/                              which pins of a mud.lock their repositories have confirmed
  toolchain/compilers.json           cached compiler file hashes
  toolchain/msvc-<key>.json          cached Visual Studio vcvarsall.bat environment (Windows)
  toolchain/<text-hash16>.cmake      shared toolchain files for dependency builds
  hook/mud-hook-<id>.cmake           embedded CMake dependency provider hook
  locks/                             exclusive file locks for concurrent builds
  pkgconfig/                         empty/system .pc folders and mud's own pkg-config
```

Deleting `build/`, `src/`, or `store/` frees disk space; later builds fetch and rebuild what they need.

### Content-addressed build keys

Every installed dependency lives at `store/<name>-<key16>/`, where `<key16>` is the first 16 hex characters of the SHA-256 of everything affecting the compiled output:

- `mud_abi` (bumped whenever `mud` changes how dependencies are built).
- Package name, source identity (commit SHA + submodules, archive SHA-256, or local `path` fingerprint), and `subdir`.
- Every CMake option passed on the command line (defaults, `options`, and automatically `trimmed` options), plus `find`, `module-only`, `components`, `aliases`, `find-variables`, `deps`, `vendor`, and any `sources`/`commands` recipe (including tool hashes for `commands`, and the build files `mud` writes for `sources`).
- The **profile key**: OS, architecture, C and C++ compiler identities, versions, front ends (`gnu`/`msvc`), hashes of each compiler's predefined macros and binary file, C++ standard library, C++ standard, build type, MSVC runtime and Windows SDK (Windows) or macOS deployment target and SDK version (macOS), and CMake version.
- Full build keys of every dependency (`deps`), and which of their targets are linked.
- What the library's configure took from the machine: on Linux each platform library it found under `/usr`, by the hash of the file, and, when it looks for Vulkan, the value of `VULKAN_SDK` with the hashes of that SDK's header and loader. When an update of the distribution or of the SDK replaces such a library, what was built with it is built again. For a `path` dependency, also the files outside its folder that its CMake build starts from.

A library's own `targets` are excluded from its key because they change only how consumers link an existing entry.

### Atomic staging, read-only sources, and locks

Unpacked sources under `src/` are made read-only so one build cannot corrupt sources shared by another. If a library's configure writes into its own source tree, `mud` detects the write, marks `src/<id>.writes`, copies the source to `build/<name>-<key16>.source/` (`Copying`), and configures there.

A dependency is configured with `CMAKE_INSTALL_PREFIX` set to its final store path (`store/<name>-<key16>`). On macOS and Linux, install runs with `DESTDIR` pointing at a temporary staging folder and moves the result into place. On Windows, install writes directly into the final store path (avoiding double-drive paths from `$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}`), and files outside the prefix are caught via `install_manifest.txt`.

`.mud-meta.json` is written last; an entry counts as complete only when `.mud-meta.json` exists. Exclusive OS file locks under `locks/` prevent concurrent `mud` processes from building the same entry twice or deadlocking (a process releases a package's lock before building its dependencies).

## Open builds vs. isolated builds

In an existing CMake project with no `mud.toml` or `from-machine = ["*"]`, `mud` runs an **open build**: no `mud` toolchain file is forced, your full environment reaches configure and build, and unmapped `find_package` calls fall through to CMake's normal search. Every dependency you move into `[dependencies]` (and `FetchContent` libraries built into the store) still builds with full isolation below.

In a `mud.toml` project (native or isolated wrapped mode), four layers prevent host libraries from leaking in:

1. **Generated toolchain file:** pins the detected compiler, disables CMake package registries and environment search paths, ignores `/usr/local`, `/opt/homebrew`, `/opt/local`, `/home/linuxbrew/.linuxbrew`, and non-SDK macOS frameworks, and sets `CMAKE_OSX_SYSROOT` on macOS.
2. **Clean build environment:** on macOS and Linux, `PATH` is fixed to `/usr/bin:/bin:/usr/sbin:/sbin` with only basic session variables (`HOME`, `USER`, `LOGNAME`, `TMPDIR`, `TERM`, `LANG`, `LC_ALL`, `LC_CTYPE`). Variables like `CPATH`, `LIBRARY_PATH`, `PKG_CONFIG_PATH`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS`, `CMAKE_PREFIX_PATH`, and `<Name>_ROOT` never reach the build (except `[cmake] environment` variables in a wrapped project). On Windows, `mud` uses a clean cached `vcvarsall.bat` environment with `PYTHONUTF8=1` and passes allowed program folders via `MUD_PROGRAM_PATH`.
3. **Offline variables:** `FETCHCONTENT_FULLY_DISCONNECTED=ON`, `CPM_USE_LOCAL_PACKAGES=ON`, `GIT_ALLOW_PROTOCOL=file`, `GIT_CEILING_DIRECTORIES=<home>`, and offline proxy variables stop unpinned downloads. Hashed `file(DOWNLOAD ... EXPECTED_HASH ...)` calls into the build folder are fetched once by `mud` into `~/.mud/downloads/` and verified.
4. **CMake dependency hook (`CMAKE_PROJECT_TOP_LEVEL_INCLUDES`):** registers a CMake dependency provider intercepting `find_package` and `FetchContent_MakeAvailable`:
   - Store packages are answered strictly from their store prefixes, with target paths checked against the closure.
   - Cross-platform system packages (`Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, `Backtrace`, `Vulkan`, plus `UUID` on Linux/macOS and OS-specific lists) pass through (`Vulkan` lifts search restrictions to read `VULKAN_SDK`).
   - Tool modules (27 CMake program-only Find modules, compiler caches, pinned Python, and project Find modules that only call `find_program`) pass through (optional extra tools like `Doxygen`, `SWIG`, `Java`, `Gettext` are answered "not found" in dependencies).
   - Listed `from-machine` packages lift restrictions for that lookup only.
   - Everything else is answered "not found" via `CMAKE_FIND_PACKAGE_REDIRECTS_DIR` stubs. On Linux, a `find_library`/`find_path`/`find_file` hook also limits bare `/usr` lookups during isolated configures.

For `pkg-config`, `PKG_CONFIG_LIBDIR` points only at the closure's `.pc` folders (plus allowlisted system `.pc` symlinks on Linux). The program is `mud`'s own for every library it builds on macOS and Linux, so Homebrew's `.pc` files are never seen and it does not matter whether the machine has a `pkg-config`; for a project's build on macOS, and on Linux or Windows where the machine has none.

### Trimming, discovery loop, and target discovery

When a CMake dependency configures for the first time:

1. **Trimming:** `mud` switches off non-advanced boolean options whose last word matches tests, examples, benchmarks, docs, fuzzers, or CLI tools (respecting negative prefixes like `DISABLE_`, skipping code generators/libraries, and never overriding user or index `options`). It reads them from the library's `CMakeLists.txt` before the first configure and checks them against `CMakeCache.txt` after it; when the two differ, configure restarts clean. `mud build -v` shows them (`Trimming ...`).
2. **Discovery loop:** the hook logs every `find_package` and `FetchContent_MakeAvailable` request. Required lookups matching `mud.toml` or the index are added to the dependency set; optional lookups are satisfied only if present in root `[dependencies]`. `mud` builds newly discovered dependencies recursively, wipes the scratch folder, and reconfigures until stable, caching the result in `resolved/`.
3. **Target discovery:** after install, a short probe discovers exported CMake targets (and component-based packages). If no usable CMake package was installed, `mud` synthesises one from `.pc` files, headers alone, or headers plus one static library.

## The leak checks

Before writing `.mud-meta.json`, `mud` verifies every path against **allowed roots** (store, src, build, hook, toolchain, CMake, Ninja, compiler directory) and **platform roots** (macOS SDK; Linux `/usr`/`/lib*` excluding `/usr/local`; Windows SDK, `SystemRoot`, and MSVC `INCLUDE`/`LIB`/`LIBPATH`). For a dependency that looks Vulkan up, the SDK that `VULKAN_SDK` names counts as platform too:

1. **Cache check** (after configure): inspects every `FILEPATH` and `PATH` in `CMakeCache.txt`.
2. **Header check** (after compile): reads `ninja -t deps` to confirm every opened header came from an allowed or platform root.
3. **Installed-files check** (after install): scans installed `.cmake`, `.pc`, and `.cps` files so no host path leaks to consumers.
4. **Shared-library check:** rejects any `.dylib`, `.so`, `.so.*`, `.dll`, or `.framework` installed by a dependency.

### Honest limits of isolation

- **Linux `/usr`:** distribution `-dev` packages share `/usr` with base libraries, so bare `find_library` or `check_include_file` calls in a dependency can still see `/usr` packages.
- **`commands` recipes:** have no `CMakeCache.txt` or Ninja depfile, so only installed-files and shared-library checks run on them.
- **Store portability:** base tools (`perl`, `awk`) and what a library links from the Linux C library without looking it up are not in the build key, so store entries are local to the machine that built them.
- **Not a kernel sandbox:** offline proxy and git variables block standard download paths, not a script opening raw sockets.
