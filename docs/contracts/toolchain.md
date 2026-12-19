# Toolchain and build profile

Status: Implemented (M1, macOS and Linux). The Windows parts are specified here and implemented in M2.

Milestone 1 added: the SDK root, the search restrictions, the build environment, the roots the leak checks use, and the hook on the configure command. The reasons are in [`spikes/interception/REPORT.md`](../../spikes/interception/REPORT.md), question 5.

## Managed tools

`mud` provides CMake and Ninja itself. The user installs neither.

- Pinned versions and the SHA-256 of each platform's archive are compiled into `mud`.
- On first use they are downloaded from the projects' official GitHub releases into `<home>/tools/<tool>-<version>/`, verified, and unpacked. A failed verification deletes the download and is an error.
- Downloads use `curl`. `.tar.*` archives are unpacked with the system `tar`; `.zip` archives are unpacked in-process, because GNU `tar` on Linux cannot read them.
- Platforms: macOS (universal), Linux x86-64, Linux arm64, Windows x86-64, Windows arm64.

Overrides, for tests, offline use and unusual machines:

| Variable | Effect |
|---|---|
| `MUD_CMAKE` | Path to a `cmake` executable to use. Nothing is downloaded for CMake. |
| `MUD_NINJA` | Path to a `ninja` executable to use. Nothing is downloaded for Ninja. |
| `MUD_HOME` | Replaces `~/.mud` (`%LOCALAPPDATA%\mud` on Windows). |
| `MUD_NO_SEED` | When set to anything but the empty string, no configure is seeded with an earlier compiler detection ("Compiler seeds"). |

## Compiler detection

In order:

1. `CXX` and `CC` from the environment, when set. On macOS, a compiler resolved under `/usr/bin` (Apple's launcher shims) is resolved to the real compiler via `xcrun --find <filename>` so the toolchain file names the real compiler and the leak checks allow its folder rather than `/usr`.
2. macOS: `xcrun --find clang++` and `clang`.
3. Linux: `c++` and `cc` on `PATH`.
4. Windows (M2): MSVC through `vswhere`, with the environment captured from `vcvarsall.bat` and cached per Visual Studio install.

Both the C++ and C compilers' identities and versions are read by running them in the clean build environment below (with `SDKROOT` set to the detected SDK on macOS, and working directory set to the compiler's own folder), not guessed from their file names.

**The SDK on macOS.** Detection also records the SDK: its path from `xcrun --show-sdk-path`, with symbolic links resolved, and its version from `xcrun --show-sdk-version`. A compiler without an SDK is "no compiler found". The compiler that `xcrun --find clang` returns has no SDK of its own; unless it is given one it searches `/usr/local/include`, `/usr/local/lib` and `/Library/Frameworks` by itself.

When no compiler is found the error's `help` is the one install command for the platform:

| Platform | Help text |
|---|---|
| macOS | `xcode-select --install` |
| Debian, Ubuntu | `sudo apt install build-essential` |
| Fedora | `sudo dnf install gcc-c++` |
| Arch | `sudo pacman -S base-devel` |
| Windows | `winget install Microsoft.VisualStudio.2022.BuildTools` with the C++ workload |

## Build profile

The profile is the set of facts that decide whether two compiled libraries can be linked together.

```json
{
  "os": "macos | linux | windows",
  "arch": "arm64 | x86_64",
  "compiler": { "id": "AppleClang | Clang | GNU | MSVC", "version": "21.0.0", "frontend": "gnu | msvc" },
  "c_compiler": { "id": "AppleClang | Clang | GNU | MSVC", "version": "21.0.0", "frontend": "gnu | msvc" },
  "stdlib": "libc++ | libstdc++ | msvc",
  "cpp": 23,
  "build_type": "Debug | Release | RelWithDebInfo",
  "link": "static",
  "sanitizers": [],
  "libstdcxx_debug": false,
  "msvc_runtime": "MD | MDd | MT | MTd",
  "macos_deployment_target": "15.0",
  "macos_sdk": "27.3",
  "windows_sdk": "10.0.26100.0",
  "cmake": "4.5.1"
}
```

- Fields that do not apply to the platform are omitted.
- The **profile key** is the SHA-256 of this object serialised as JSON with sorted keys and no whitespace.
- `cpp` is the root project's `package.cpp`. Dependencies are built with the same standard by default, because some libraries change their ABI with the standard. A dependency can override it with its `cpp` setting.
- `macos_sdk` is the SDK's version, not its path: the SDK ships zlib, curl, sqlite and more, and a library may pick those up ([interception.md](interception.md), "Leak checks"), so two SDK versions are two profiles.
- **A dependency's profile** is this object with the build type from the dependency column below and with that dependency's `cpp`. Its key is the `profile` of the build key ([store.md](store.md)).
- **Known gap on Linux:** the profile does not record the C library or the distribution. A store entry is therefore trusted only on the machine that built it.

### User-facing profiles

| `mud` profile | Flag | Project build type | Dependency build type with MSVC | Dependency build type elsewhere |
|---|---|---|---|---|
| `dev` | default | `Debug` | `Debug` | `RelWithDebInfo` |
| `release` | `--release` | `Release` | `Release` | `Release` |

Debug and release are not link-compatible with MSVC, so dependencies must match there. Elsewhere, optimised dependencies make a first debug build faster and debug sessions usable.

## Toolchain file

The project and every dependency are configured with a toolchain file generated by the same function from the same compiler, which is how ABI mismatches are avoided.

| For | Written to |
|---|---|
| The project | `.mud/toolchain/<profile>.cmake` |
| Dependencies built with one dependency profile | `<home>/toolchain/<first 16 characters of that profile's key>.cmake` |

It sets only:

- `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER`, as absolute paths.
- `CMAKE_OBJC_COMPILER` and `CMAKE_OBJCXX_COMPILER` on macOS: the same two compilers, because with `PATH` out of the search CMake cannot find one for a project that enables `OBJC` or `OBJCXX`.
- `CMAKE_CXX_STANDARD` as a default (a library that sets its own keeps it). Not in the toolchain file of a wrapped project whose manifest has no `package.cpp` (or that has no manifest): its own CMake chooses its standard ([wrapped.md](wrapped.md)).
- `CMAKE_CXX_SCAN_FOR_MODULES OFF` as a default (`if(NOT DEFINED CMAKE_CXX_SCAN_FOR_MODULES)`), because scanning C++20 sources for modules needs `clang-scan-deps`, which a plain Clang install lacks.
- `CMAKE_POSITION_INDEPENDENT_CODE ON`.
- `CMAKE_MSVC_RUNTIME_LIBRARY` on Windows.
- `CMAKE_OSX_DEPLOYMENT_TARGET` on macOS.
- `CMAKE_OSX_SYSROOT` on macOS: the SDK path, as a cache entry. CMake 4 leaves it empty otherwise.
- Sanitizer flags, when requested.
- The search restrictions below.

It must be safe to read more than once, because CMake re-reads it for every compiler check.

Not in the toolchain file: the build type, the generator, the Ninja path and `CMAKE_PREFIX_PATH`. Those are passed on the configure command line; `CMAKE_PREFIX_PATH` differs for every dependency.

### Search restrictions

In every toolchain file, on every platform:

| Setting | Value | Stops |
|---|---|---|
| `CMAKE_FIND_USE_PACKAGE_REGISTRY` | `OFF` | The user package registry |
| `CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY` | `OFF` | The system package registry |
| `CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH` | `OFF` | Everything reachable through `PATH` |
| `CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH` | `OFF` | `CMAKE_PREFIX_PATH`, `CMAKE_INCLUDE_PATH`, `CMAKE_LIBRARY_PATH`, `CMAKE_PROGRAM_PATH` and `<Name>_DIR` from the environment |
| `CMAKE_IGNORE_PREFIX_PATH` | `/usr/local;/opt/homebrew;/opt/local;/home/linuxbrew/.linuxbrew` | Homebrew, MacPorts and hand-installed libraries. Called the *ignored prefixes* below |
| `CMAKE_IGNORE_PATH` (macOS only) | `/Library/Frameworks;$ENV{HOME}/Library/Frameworks;/opt/homebrew/Frameworks` | Frameworks outside the SDK, which the row above does not cover |

- `CMAKE_FIND_FRAMEWORK NEVER` is not an option: glfw, SDL and curl look up SDK frameworks with `find_library`.
- With `PATH` out of the search, CMake finds Ninja only because `CMAKE_MAKE_PROGRAM` is given, and finds no program outside `/usr` and `/bin`.
- `/usr` stays visible on Linux: the base system libraries share its folders with every installed development package. What that costs is in [interception.md](interception.md), "Leak checks".
- All of these ran on macOS in the spike. *To be proven on Linux in milestone 1.*

## Build environment

Every CMake process `mud` starts (configure, build and install, for dependencies, for probes and for the project) gets this environment **and nothing else** from the user's:

| Variable | Value |
|---|---|
| `PATH` | `/usr/bin:/bin:/usr/sbin:/sbin` |
| `HOME`, `USER`, `LOGNAME`, `TMPDIR`, `TERM`, `LANG`, `LC_ALL`, `LC_CTYPE` | The user's value, when set |

[interception.md](interception.md) adds `PKG_CONFIG_LIBDIR` to every one of them (and `PKG_CONFIG`, `mud`'s own pkg-config, on macOS), and the variables that keep dependency builds off the network.

Why nothing else: no CMake setting covers what Find modules and compilers read from the environment by themselves. In the spike `OPENSSL_ROOT_DIR` found Homebrew's OpenSSL with every search restriction on, and `CPATH` and `LIBRARY_PATH` made `check_include_file(png.h)` succeed. The same goes for `CFLAGS`, `CXXFLAGS`, `LDFLAGS`, `SDKROOT`, `MACOSX_DEPLOYMENT_TARGET`, `PKG_CONFIG_PATH`, `CMAKE_*`, `<Name>_ROOT` and `<Name>_DIR`. A list of variables to remove would always miss one.

- The fixed `PATH` means a build script that runs `perl`, `python3`, `git` or `awk` by bare name gets the system's, not Homebrew's.
- **The chosen Python** is the first `python3` in that `PATH`, if there is one ([interception.md](interception.md), "Allowlists").
- `CC` and `CXX` are read by `mud` to choose the compiler and are not passed on.
- A program started by `mud run`, and the tests started by `mud test`, get the user's environment unchanged.
- Windows (M2): the environment captured from `vcvarsall.bat` takes the place of this table.

*To be proven in milestone 1:* the spike ran these one variable at a time and built its 35 libraries in the user's full environment. A machine where the base tools are not under `/usr/bin` and `/bin` (NixOS) will not work with this `PATH`; that is a known limit until someone needs it.

A project whose own `build.cmake` needs a variable from the user's environment has no way to get it in milestone 1. Wrapped mode (M2) decides how a manifest names such variables.

## Roots

Used by the leak checks ([interception.md](interception.md)). A path is under a root when it, or what it resolves to through symbolic links, is.

| | macOS | Linux |
|---|---|---|
| **The compiler's own folders** | The parent of the folder that holds each compiler, with symbolic links resolved (`/Library/Developer/CommandLineTools/usr`, or the toolchain folder inside Xcode), never including `/usr`, `/lib`, `/lib32`, `/lib64`, any ignored prefix, or any platform root | The same (a distribution's compiler under `/usr` and a compiler under an ignored prefix add no compiler root) |
| **Platform roots** | The SDK path | `/usr`, `/lib`, `/lib32` and `/lib64`, except what is under an ignored prefix |

## Configure command

For the project:

```
<cmake> -S .mud/gen -B .mud/build/<profile> -G Ninja
        -DCMAKE_MAKE_PROGRAM=<ninja>
        -DCMAKE_TOOLCHAIN_FILE=.mud/toolchain/<profile>.cmake
        -DCMAKE_BUILD_TYPE=<build type>
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
        -DMUD_PROFILE=<profile>
        -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=<hook file>
        -DMUD_HOOK_DIR=.mud/build/<profile>/.mud-hook
        -DCMAKE_PREFIX_PATH=<prefix>;<prefix>...
        -DPython3_EXECUTABLE=<chosen python> -DPython_EXECUTABLE=... -DPYTHON_EXECUTABLE=...
        --no-warn-unused-cli
        -D<each [cmake].options entry>
```

- The three Python variables are passed only when an interpreter was chosen ("Build environment").
- The hook folder is inside the build folder, so that everything a configure writes stays in the build folder: a project that sets `CMAKE_DISABLE_SOURCE_CHANGES ON` (civetweb, upx) makes CMake refuse any write inside its source folder that is not inside its build folder, and in wrapped mode the source folder is the project root, `.mud/` included.
- The hook is on every project configure, with or without dependencies, so that a `find_package` in `build.cmake` is answered by the same rules as one inside a library: from the project's dependencies, from the allowlists, or "not found".
- `CMAKE_PREFIX_PATH` holds the store prefixes of every package in the project's dependency graph, dependencies first. It is left out when there are none.
- The command for a dependency is in [interception.md](interception.md).

Paths on the real command line are absolute. `--no-warn-unused-cli` is there because a project that never reads `MUD_PROFILE` or one of its own `[cmake].options` would otherwise get a CMake warning the user cannot act on.

## Compiler seeds

The first configure of a build folder makes CMake detect the C and C++ compilers: identify them, then compile and run small programs for their ABI and features (about 0.3 seconds on a fast machine, several times that on a slow one). `mud` makes many fresh build folders: one or more for each dependency, one or two for its probe ([interception.md](interception.md), "Target discovery"), and the project's. A **compiler seed** is CMake's own result of one detection, given to every fresh build folder that would repeat it. CMake still does every detection; `mud` writes no compiler fact itself.

**What a seed holds.** For the languages `C` and `CXX`: the files CMake writes into `CMakeFiles/<CMake's version>/` after detecting a compiler, `CMake<LANG>Compiler.cmake`, each with two additions at its top: an `include()` of the check below, and the cache entries detection made (`CMAKE_AR`, `CMAKE_STRIP`, `CMAKE_EXECUTABLE_FORMAT` and the like), which a configure that skips detection would otherwise lack. `CMakeSystem.cmake` is not in the seed: CMake writes it again in every configure, cheaply, with the path of that configure's toolchain file and the running system's version.

**How CMake takes it.** CMake loads `CMake<LANG>Compiler.cmake` from the build folder when it is there, and then neither detects nor tests that compiler. It deletes that folder when the cache lacks `CMAKE_PLATFORM_INFO_INITIALIZED`, which a new build folder's cache does, so a seeded configure also gets `-DCMAKE_PLATFORM_INFO_INITIALIZED:INTERNAL=1`, the value CMake itself stores there. A language the seed does not hold (Objective-C, assembly, RC) is detected as usual.

**The key.** A seed is kept in `<home>/seeds/<first 16 characters of its key>/` ([store.md](store.md)); its key is the SHA-256 of:

- the CMake executable (its path with symbolic links resolved, size and modification time) and its version, the generator and the Ninja executable;
- the C and C++ compilers: each executable as above, and the identity, version, frontend, standard library, SDK path and SDK version of [Compiler detection](#compiler-detection);
- the toolchain file's text;
- the configure's whole environment, except `PKG_CONFIG_LIBDIR` and `PKG_CONFIG_PATH`, which differ between the configures of one profile and are not read by detection;
- the system and architecture, the seed format and the check's text.

The build type is not in it: detection does not read it. The full key is stored in the seed and compared when the seed is read, and a seed is never used under another key.

**The check.** What a project sets before its first `project()` call (`CMAKE_CXX_FLAGS`, `CMAKE_OSX_ARCHITECTURES`, its own toolchain file) and what a configure command adds can change what detection finds. The check, `mud-seed.cmake`, runs when the first seeded language is loaded and compares every variable whose name starts with `CMAKE_` or `_CMAKE_`, from the cache or not, with its value where the seed was made, except the ones that name the build's folders, project, install, build type, prefix path or toolchain file path (`CMAKE_TOOLCHAIN_FILE` and CMake's copies of it; the file's text is in the key), `CMAKE_MATCH_*`, and `CMAKE_WARN_DEPRECATED` and `CMAKE_ERROR_DEPRECATED`, which CMake 4.5 warns about when read. When one differs, or a seeded language is enabled by a later `project()` or `enable_language()` call, the check stops the configure at once and says which variables differ; `mud` removes what that configure wrote (`CMakeCache.txt` and the seeded folder) and runs it again unseeded. A `try_compile()` project reads the same files and is not checked.

**Making a seed.** Making a seed costs about three configures, and pays when more configures with the same key follow it, so only the configure of a dependency makes one: the dependency's probe and the project's configure follow it. A probe or a project's configure that finds no seed is not seeded. When the configure of a dependency finds no seed for its key, `mud` takes the lock `locks/seed-<key16>.lock`, and in `seeds/<key16>.tmp-<pid>/` configures an empty project (`project(mud_detect LANGUAGES C CXX)` and one `try_compile()`) with the same CMake, toolchain file and environment three times:

1. unseeded: CMake detects the compilers. A compiler file that names the folder it was made in is refused.
2. seeded with those files and the check, which records the variables it compares instead of comparing them. The cache entries the first configure has and this one lacks are the ones detection made.
3. seeded with the finished seed. It must detect nothing, and give exactly the first configure's `CMakeCache.txt`, the build folder's path aside.

The seed folder is then renamed into place. A seed that fails a step is recorded as refused, with the reason and CMake's output, and not tried again; a configure under its key is not seeded. Whatever else goes wrong (an unreadable seed, a full disk) costs the seed and nothing else.

**After a seeded configure.** The seeded files of languages the configure did not enable are removed, so that a later configure of that folder detects them. The check stays: CMake read it, and Ninja would configure again were it gone. In a later configure of the same folder it compares nothing, as CMake reuses the detection a build folder holds whatever changed since.

**Where.** The configure of a dependency ([store.md](store.md), "Building an entry", step 2), every probe configure, and the project's configure when its build folder has no `CMakeCache.txt`; the last two only when a seed already exists. A seeded configure gives the same `CMakeCache.txt`, compile commands, store entry key and probe result as an unseeded one; the tests check this with `MUD_NO_SEED`.
