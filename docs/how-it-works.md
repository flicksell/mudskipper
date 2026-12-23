# How it works

This page explains how `mud` builds dependencies once, keeps them isolated from whatever is installed on your machine, and verifies that nothing leaked in.

## The per-user store

Every machine has one per-user folder: `~/.mud` on macOS and Linux, `%LOCALAPPDATA%\mud` on Windows, or `MUD_HOME` when set.

```text
~/.mud/
  tools/<tool>-<version>/          managed CMake and Ninja
  src/<name>-<source-id>/          unpacked pinned sources (read-only once unpacked)
  store/<name>-<key16>/            built dependency install prefixes
  build/<name>-<key16>/            scratch build folders (removed on success; kept on failure)
  build/<name>-<key16>.log         CMake and compiler log for that build
  resolved/                        cached dependency-graph resolutions
  toolchain/<profile-key16>.cmake  shared toolchain files for dependency builds
  hook/mud-hook-<id>.cmake         embedded CMake dependency provider hook
  locks/                           exclusive file locks for concurrent builds
  pkgconfig/                       empty/system .pc folders (and macOS pkg-config shim)
```

### Content-addressed build keys

Every installed dependency lives at `store/<name>-<key16>/`, where `<key16>` is the first 16 hex characters of the SHA-256 of everything that affects the compiled output:

- `mud_abi` (bumped whenever `mud` changes how dependencies are built).
- The package name and source identity (commit SHA + fetched submodules, or archive SHA-256).
- Every CMake option passed on the command line (defaults plus the package's `options`), and its other settings: `subdir`, `find`, `module-only`, `components`, `aliases`, `find-variables`, `deps`, `vendor`, and any `sources`/`commands` recipe, with the tools a `commands` recipe runs and the files `mud` writes for a `sources` one.
- The **profile key**: OS, architecture, C and C++ compiler identities and versions, C++ standard library, C++ standard, build type, MSVC runtime or macOS deployment target and SDK version, and CMake version.
- The full build keys of every dependency the library was built against (`deps`), and which of their targets are linked.
- What its configure took from the machine: on Linux the platform libraries it found under `/usr`, by the hash of each file, and `VULKAN_SDK` when it looks for Vulkan. After an update of the distribution replaced one, the libraries built with it are built again.

A package's own `targets` are **not** in its key, because they only change how an existing entry is linked.

Two projects on the same machine that need the same build share one store entry. Changing a compiler, an option, a C++ standard, or an `[overrides]` entry produces a new key without touching the old entry.

### Atomic staging and locks

A dependency is configured with `CMAKE_INSTALL_PREFIX` set to its final store path (`store/<name>-<key16>`), then installed with `DESTDIR` pointing at a temporary staging folder. Configuring for the final prefix keeps paths inside installed `.cmake` and `.pc` files valid, while `DESTDIR` prevents an install rule from writing outside the staging directory. On Windows the install goes straight to the final store path, without `DESTDIR`, because there an install script joining `DESTDIR` and the prefix gets a path with two drives; files outside the prefix are found in CMake's `install_manifest.txt`.

After staging, `mud` moves the prefix into place (on Windows it is already there), runs its checks and target discovery, and writes `.mud-meta.json` last. An entry counts as complete **only** if `.mud-meta.json` is present; a crashed build leaves no usable entry and is cleaned up on the next attempt. Exclusive OS file locks under `locks/` ensure that two concurrent `mud` processes never build the same entry twice and never deadlock (a process releases a package's lock before building any of its dependencies).

## Why builds do not see the machine's libraries

A plain CMake configure picks up whatever happens to be in Homebrew, `/usr/local`, environment variables, or the CMake package registry. `mud` closes those paths with four layers:

1. **A generated toolchain file.** Every project and dependency configure uses a toolchain file generated from the same detected compiler. It disables package registries (`CMAKE_FIND_USE_PACKAGE_REGISTRY=OFF`, `CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF`), disables environment search paths (`CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH=OFF`, `CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH=OFF`), sets `CMAKE_IGNORE_PREFIX_PATH` to `/usr/local;/opt/homebrew;/opt/local;/home/linuxbrew/.linuxbrew`, ignores non-SDK frameworks on macOS, and pins `CMAKE_OSX_SYSROOT` to the detected macOS SDK.
2. **A clean build environment.** On macOS and Linux, every CMake, Ninja, and compiler process runs with a fixed `PATH` (`/usr/bin:/bin:/usr/sbin:/sbin`) and only basic session variables (`HOME`, `USER`, `LOGNAME`, `TMPDIR`, `TERM`, `LANG`, `LC_ALL`, `LC_CTYPE`). Variables such as `CPATH`, `LIBRARY_PATH`, `PKG_CONFIG_PATH`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS`, `CMAKE_PREFIX_PATH`, and `<Name>_ROOT` never reach the build. On Windows, `mud` captures a clean `vcvarsall.bat` environment from Visual Studio and caches it under `toolchain/`.
3. **Offline build settings.** Every configure sets `FETCHCONTENT_FULLY_DISCONNECTED=ON`, `CPM_USE_LOCAL_PACKAGES=ON`, `GIT_ALLOW_PROTOCOL=file`, `GIT_CEILING_DIRECTORIES=<home>`, and `HTTP_PROXY`/`HTTPS_PROXY`/`ALL_PROXY=http://mud-offline.invalid:9` so nested `file(DOWNLOAD)`, `ExternalProject`, and `git clone` calls fail instead of fetching unpinned code.
4. **The CMake dependency hook.** Passed via `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `mud`'s hook registers a CMake dependency provider that intercepts every `find_package` and `FetchContent_MakeAvailable`:
   - Known store packages are answered strictly from their store prefix (confining `CMAKE_FIND_ROOT_PATH` to the entry and its dependencies, and rejecting any imported target whose paths escape the store).
   - Platform libraries on the **system allowlist** (`Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, `Backtrace`, plus OS-specific platform libraries) and build tools on the **tool allowlist** (`PkgConfig`, `Git`, `Perl`, `FLEX`, `BISON`, pinned `Python3`) pass through to CMake's search.
   - A library's own `Find*.cmake` or config files inside its source or build tree pass through.
   - Everything else is answered "not found" by writing stubs into `CMAKE_FIND_PACKAGE_REDIRECTS_DIR`, so CMake never falls through to host libraries.

For `pkg-config`, `mud` sets `PKG_CONFIG_LIBDIR` to the `.pc` folders of the dependency closure only (plus, on Linux, a folder of symlinks to allowlisted system `.pc` files). On macOS, `mud` provides a small built-in `pkg-config` shim so `pkg_check_modules` reads only store `.pc` files and never sees Homebrew.

### The discovery loop and target discovery

When a dependency `D` configures for the first time, its dependency set starts empty. The hook records every `find_package` and `FetchContent_MakeAvailable` request in a log file. After configure finishes (or fails):

- Any required lookup that maps to a package in `mud.toml` or the index is added to `D`'s dependency set.
- Optional lookups are satisfied only when the package is in your root `[dependencies]` (so libraries do not pull in arbitrary optional extras silently, and resolution never depends on build order).
- `mud` builds any newly discovered dependency recursively, wipes `D`'s scratch build folder, and re-configures `D` until the set stabilizes. The final resolution is cached under `~/.mud/resolved/` so later builds skip probing.

After `D` installs, `mud` runs a short probe configure against its install prefix to discover every exported CMake target (including `ALIAS` targets and component-based packages such as SFML). If a library installs no usable CMake package, `mud` generates one automatically when the prefix contains `.pc` files, headers alone, or headers plus one static library.

## The leak checks

Before committing any dependency entry to the store, `mud` checks that nothing from the machine slipped past the search restrictions (for example through a bare `find_library` or compiler include path).

Every path is classified against two sets of roots:

- **Allowed roots:** `~/.mud/store`, `~/.mud/src`, the entry's build and hook folders, `mud`'s toolchain, hook, CMake, Ninja, and the compiler's own toolchain directory.
- **Platform roots:** the macOS SDK; `/usr`, `/lib`, `/lib32`, `/lib64` on Linux (excluding ignored prefixes like `/usr/local`); the Windows SDK, `SystemRoot`, and MSVC's captured `INCLUDE`/`LIB`/`LIBPATH` on Windows.

Three checks run on every CMake (and `sources`) dependency build:

1. **Cache check** (after configure): inspects every `FILEPATH` and `PATH` entry in `CMakeCache.txt`. Paths under allowed roots pass; non-library executables are recorded as `tools_used`; paths under platform roots are recorded as `system_paths`; anything else fails the build as a leak.
2. **Header check** (after compile): reads Ninja's dependency log (`ninja -t deps`) and verifies that every header the compiler actually opened lies under an allowed or platform root.
3. **Installed-files check** (after install): scans installed `.cmake`, `.pc`, and `.cps` files (skipping search hints in `find_*` and verbatim copies from the source tree) so no leaked machine path is exported to consumers. On Linux, `.pc` `-l` flags are also checked against the closure and platform libraries.

In addition, a **shared-library check** rejects any dependency that installs `.dylib`, `.so`, `.so.*`, `.dll`, or `.framework` files.

### Honest limits of isolation

- **Linux `/usr`:** on Linux, distribution `-dev` packages install into `/usr/include` and `/usr/lib`, the same platform root as base system libraries. The hook blocks `find_package` and `pkg-config`, and corpus testing of the top 50 libraries on minimal vs. loaded Ubuntu containers showed zero differences in which libraries pass; however, a bare `find_library` or `check_include_file` inside a library can still find a `/usr` package on one Linux machine and not another.
- **`commands` recipes:** `commands` builds have no `CMakeCache.txt` or Ninja depfile, so the cache and header checks do not run on them (only the installed-files and shared-library checks do).
- **Store portability:** build tools like `perl` and `awk` and the Linux C library are not yet part of the build key, so store entries are trusted only on the machine that built them.
- **Not a kernel sandbox:** the offline proxy and git variables stop standard download mechanisms, not a build script that opens a raw socket directly.
