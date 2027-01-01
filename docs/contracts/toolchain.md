# Toolchain and build profile

Status: Implemented (M1; the Windows parts in M2), on macOS, Linux and Windows.

Milestone 1 added: the SDK root, the search restrictions, the build environment, the roots the leak checks use, and the hook on the configure command. The reasons are in [`spikes/interception/REPORT.md`](../../spikes/interception/REPORT.md), question 5.

## Managed tools

`mud` provides CMake and Ninja itself. The user installs neither.

- Pinned versions and the SHA-256 of each platform's archive are compiled into `mud`.
- On first use they are downloaded from the projects' official GitHub releases into `<home>/tools/<tool>-<version>/`, verified, and unpacked. A failed verification deletes the download and is an error. A folder that has lost its program is deleted and downloaded again, and so is one with a file beside the program that is gone or has another size than when it was unpacked, with a warning: `.mud-files` in the folder lists those. The other files of CMake, some thousands, are not compared. Both are fetched at the same time. The version of a managed CMake is its archive's; one named by `MUD_CMAKE` is asked, with `--version`, on every run.
- Downloads use `curl`, which gives up on a server that it cannot connect to within 30 seconds, or that has sent nothing for 60 seconds; how long a download takes in all is not limited. The same holds for what `git` fetches over HTTP, but for the time to connect. `mud` unpacks archives in its own process ([store.md](store.md), "Sources").
- A downloaded tool is started once (`--version`) before it is put in its place. One that does not start is not installed, and the error says to name the system's with the variables below. No other program is started while a program is being unpacked (`NoStarts`, `util/process.hpp`): the two tools are installed at the same time, and Linux refuses to run a file that any process, a copy of `mud` included, has open for writing.
- **Systems without glibc.** The official Linux builds are linked with glibc and name its loader by its path (`/lib64/ld-linux-x86-64.so.2`, on arm64 `/lib/ld-linux-aarch64.so.1`). Where that file does not exist (Alpine, NixOS) nothing is downloaded: `mud` takes `cmake` and `ninja` from the user's `PATH`, and asks this CMake its version on every run. When one is missing the error says that the download needs glibc and gives the command that installs it (on Alpine `apk add cmake ninja-build`). Samurai under the name `ninja` is passed over, because it has no `-t deps`, which the header check reads: Alpine's `ninja-build` puts Ninja itself at `/usr/lib/ninja-build/bin/ninja`, and `mud` looks there next. (Its `ninja-is-really-ninja` puts it on `PATH`, and cannot be installed together with `meson`, which needs samurai.)
- Platforms: macOS (universal), Linux x86-64, Linux arm64, Windows x86-64, Windows arm64.

Overrides, for tests, offline use and unusual machines:

| Variable | Effect |
|---|---|
| `MUD_CMAKE` | Path to a `cmake` executable to use. Nothing is downloaded for CMake. The program of the macOS app, `CMake.app/Contents/MacOS/CMake`, opens a window whatever it is told, so it is never run: the app's `Contents/bin/cmake` is used for it, and without that the variable names no executable. |
| `MUD_NINJA` | Path to a `ninja` executable to use. Nothing is downloaded for Ninja. |
| `MUD_HOME` | Replaces `~/.mud` (`%LOCALAPPDATA%\mud` on Windows). |

## Compiler detection

In order:

1. `CXX` and `CC` from the environment, when set: the path or name of an executable file. In an open build ([wrapped.md](wrapped.md)) also a command, as CMake takes them: the compiler is its first word, or the word after `ccache` or `sccache`, and the arguments (`gcc -m32`) reach the project alone, as `CFLAGS` does, not the dependencies `mud` builds. On macOS, a compiler resolved under `/usr/bin` (Apple's launcher shims) is resolved to the real compiler via `xcrun --find <filename>` so the toolchain file names the real compiler and the leak checks allow its folder rather than `/usr`.
2. macOS: `xcrun --find clang++` and `clang`.
3. Linux: `c++` and `cc` on `PATH`.
4. Windows (M2): MSVC through `vswhere`, with the environment captured from `vcvarsall.bat` and cached per Visual Studio install, its version and the set of Windows SDKs installed beside each other (the folders below `Include` of `KitsRoot10`, as the SDK's installer records it, that hold `um/Windows.h`), of which `vcvarsall.bat` takes the newest: one installed later is taken by the next build that detects the compiler, while a build folder that needs no configure keeps the environment it was configured in. It is captured again when the toolset or the Windows SDK it names (`WindowsSdkDir` with `WindowsSDKVersion`) is no longer there: the Visual Studio Installer can replace either and leave the install's version as it was.

Both the C++ and C compilers' identities and versions are read by running them in the clean build environment below (with `SDKROOT` set to the detected SDK on macOS, and working directory set to the compiler's own folder), not guessed from their file names. `mud -v` prints what was detected (the format of that line is not part of this contract).

**Windows.** A compiler is first asked with `cl`'s command line (`cl.exe`, `clang-cl`); one that rejects it is asked the GCC way, as on Linux (MinGW-w64 GCC, Clang's own driver). Then:

- A compiler whose standard library is MSVC's (`cl.exe`, `clang-cl`, and Clang's own driver targeting MSVC) runs in Visual Studio's captured environment. A GCC-style compiler that targets MinGW needs no Visual Studio and runs in the base environment (`windows_base_environment`).
- A GCC-style compiler's own folder is added at the end of `PATH`, because it runs programs and loads DLLs from there.
- With `CXX` naming a GCC-style compiler and `CC` unset, the C compiler is the driver beside it (`gcc.exe` beside `g++.exe`, `clang.exe` beside `clang++.exe`).
- A `cl.exe` that `CXX` or `CC` names inside a Visual Studio install (`<install>\VC\Tools\MSVC\<version>\bin\...`) runs in the environment of that install and toolset (`vcvarsall.bat x64 -vcvars_ver=<version>`, cached separately), so that an older toolset gets its own headers and libraries.

**The SDK on macOS.** Detection also records the SDK: its path from `xcrun --show-sdk-path`, with symbolic links resolved, and its version from `xcrun --show-sdk-version`. A compiler without an SDK is "no compiler found". When `xcrun` answers neither, what it says is part of the error, and the help is not always to install the tools, which may be there: `DEVELOPER_DIR` names a folder without them (unset it), Xcode was deleted while `xcode-select` still selects it (`sudo xcode-select --reset`), or its license was not accepted (`sudo xcodebuild -license`). The compiler that `xcrun --find clang` returns has no SDK of its own; unless it is given one it searches `/usr/local/include`, `/usr/local/lib` and `/Library/Frameworks` by itself.

When no compiler is found the error's `help` gives the one install command for the platform:

| Platform | Help text |
|---|---|
| macOS | ``install one with `xcode-select --install` `` |
| Debian, Ubuntu | ``install one with `sudo apt install build-essential` `` |
| Fedora, RHEL | ``install one with `sudo dnf install gcc-c++` `` |
| openSUSE, SLES | ``install one with `sudo zypper install gcc-c++` `` |
| Arch | ``install one with `sudo pacman -S base-devel` `` |
| Alpine | ``install one with `apk add build-base` `` |
| Windows | ``install one with `winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"` ``: without the part after `--override`, the Build Tools have no compiler |
| Windows, with a Visual Studio that lacks the C++ tools | ``open the Visual Studio Installer, choose Modify, and add the workload `Desktop development with C++` ``: `winget` changes nothing about a package that is there |

A Linux distribution is recognised by `ID` in `/etc/os-release`, else by the first known word of `ID_LIKE`, so a derivative (Linux Mint, Rocky Linux, Manjaro) gets the command of what it derives from. Every help line that installs something on Linux (a compiler, git, curl, a tool, a system package) goes by this one rule (`src/util/distribution.hpp`); another distribution gets a sentence without a command.

## Build profile

The profile is the set of facts that decide whether two compiled libraries can be linked together.

```json
{
  "os": "macos | linux | windows",
  "arch": "arm64 | x86_64",
  "compiler": { "id": "AppleClang | Clang | GNU | MSVC", "version": "21.0.0", "frontend": "gnu | msvc", "macros": "<sha256>", "file": "<sha256>" },
  "c_compiler": { "id": "AppleClang | Clang | GNU | MSVC", "version": "21.0.0", "frontend": "gnu | msvc", "macros": "<sha256>", "file": "<sha256>" },
  "stdlib": "libc++ | libstdc++ | msvc",
  "cpp": 23,
  "build_type": "Debug | Release | RelWithDebInfo",
  "debug_info": false,
  "link": "static",
  "sanitizers": [],
  "libstdcxx_debug": false,
  "msvc_runtime": "MD | MDd | MT | MTd",
  "macos_deployment_target": "15.0",
  "macos_sdk": "27.3",
  "macos_architectures": ["arm64", "x86_64"],
  "windows_sdk": "10.0.26100.0",
  "cmake": "4.5.1",
  "target": { "facts": {}, "files": [], "environment": {}, "options": {} }
}
```

- Fields that do not apply to the platform are omitted.
- `target` is there only when the project's toolchain file names one ("A toolchain file that names a target" below). `os` and `arch` stay those of the machine that builds; the compilers are the target's.
- The **profile key** is the SHA-256 of this object serialised as JSON with sorted keys and no whitespace.
- `debug_info` is in a dependency's profile only: whether it is built to be debugged ("User-facing profiles").
- `macos_architectures` is in a dependency's profile only, and only when the project is built for something else than this machine's architecture alone ("macOS target").
- `cpp` is the root project's `package.cpp`. Dependencies are built with the same standard by default, because some libraries change their ABI with the standard. A dependency can override it with its `cpp` setting.
- `macros` and `file` tell apart two compilers that report the same id and version; see "What identifies a compiler" below.
- `macos_sdk` is the SDK's version, not its path: the SDK ships zlib, curl, sqlite and more, and a library may pick those up ([interception.md](interception.md), "Leak checks"), so two SDK versions are two profiles.
- **A dependency's profile** is this object with the build type from the dependency column below and with that dependency's `cpp`. Its key is the `profile` of the build key ([store.md](store.md)).
- **Known gap on Linux:** the profile does not record the C library or the distribution. A store entry is therefore trusted only on the machine that built it. The compiler's macros record the glibc version (`__GLIBC__`, `__GLIBC_MINOR__`), but not which musl.

### What identifies a compiler

The key holds what changes the binaries a compiler makes, and nothing that only says where the compiler is, so that the same compiler installed at another path, or on another machine, gives the same key.

| Fact | In the key as | Why |
|---|---|---|
| Id, version, frontend | `id`, `version`, `frontend` | As before. |
| Target, defaults, flags a wrapper adds | `macros`: the SHA-256 of the macros the compiler predefines (`-dM -E`, with `<cstddef>` included for C++ so the standard library's own macros count; MSVC: the probe file's), one per line, sorted | A wrapper that adds `-march=native`, `-fsanitize=address`, `-O2`, `-fno-exceptions` or a `-D` changes them, and so does another target. The target triple is not added on its own: the macros already name the architecture, the OS and the C library, and Apple's `darwin` triple carries the version of the machine's OS, which would split the key between machines that build the same binaries. |
| The executable itself | `file`: the SHA-256 of the compiler file, after symbolic links are resolved | A wrapper that adds `-fsanitize=undefined`, `-fsanitize=thread`, `-g` or `-stdlib=` leaves the macros unchanged. The same compiler at another path has the same bytes. |
| The SDK | `macos_sdk`, its version | The path of the SDK only locates it. |
| The compiler's path, the SDK's path | not in the key | They locate; the toolchain file, named by its text, records them. |

- The macros are read when the compiler is identified, which already runs it, so they cost no extra process. On macOS the compiler is run with `MACOSX_DEPLOYMENT_TARGET` set to the profile's deployment target, because libc++ and clang predefine macros that follow it, and the same compiler must give the same macros whatever the shell has set.
- Hashing the compiler file reads it (Apple's clang is over 100 MB). The hash is cached in `<home>/toolchain/compilers.json` by the file's resolved path, size and modification time, and read again only when one of them changes.
- Neither runs on a build whose inputs have not changed: that build does not detect the compiler ([generated-cmake.md](generated-cmake.md), "Regeneration"). A no-op `mud build` therefore costs a few stats more.
- **An updated compiler or SDK** is noticed by the next build, on macOS and Linux. `.mud/state.json` holds (`toolchain`) where the links of each compiler lead, with that file's size and time, and on macOS the same for the SDK as `xcrun` names it (`MacOSX.sdk`, a link that an update of the command line tools moves), its `SDKSettings.json`, and the folder that `xcode-select` selects. When one differs, the compiler is detected again, and what follows is that of another compiler: other keys, so libraries built again, and a build folder started afresh when the toolchain file changed. When a version differs, `mud` says so first: `Using AppleClang 21.0.0 with the macOS SDK 27.4 in place of AppleClang 21.0.0 with the macOS SDK 27.3`. A new value of `DEVELOPER_DIR` is a changed input, as one of `CC` and `CXX` is. So is another compiler under the same name: the file holds what `cc` and `c++`, or the names in `CC` and `CXX`, lead to on `PATH`, which is looked up again (`scl enable gcc-toolset-14`, an environment module). On Windows the environment of Visual Studio stands for all this.
- **Cost of the change:** entries built before the key held `macros` and `file` are not found under the new key, so each dependency is built once more, at the next `mud build` of each project that detects the compiler. The old entries stay in `<home>/store` until the user deletes them.
- **Known gap:** a wrapper that reads an environment variable at each run (for example `ccache` with `CCACHE_*` settings) is identified by its file and macros at detection, not by that variable.

### User-facing profiles

| `mud` profile | Flag | Project | Dependencies with MSVC | Dependencies elsewhere |
|---|---|---|---|---|
| `dev` | default | `Debug` | `Debug`, with `/O2 /Ob2` | `RelWithDebInfo`, with `-O2` |
| `dev` with `debug-dependencies` | default | `Debug` | `Debug` | `Debug` |
| `release` | `--release` | `Release` | `Release` | `Release` |

**The dependencies of a `dev` build are optimised**, on every system: the user debugs their own code, and a game whose physics runs without optimisation cannot be worked on. On a Windows machine of GitHub's, a Jolt step of 512 boxes takes 0.95 ms so, 11.4 ms in a plain `Debug` build and 0.41 ms in `release`; packing a texture of 512x512 with KTX takes 0.27 s, 4.4 s and 0.21 s. The compiler works longer for it: the two libraries together took 116 s to build there, and 55 s without optimisation.

**They are compiled as the project's own code is in all that decides whether the two fit together:**

- **No `NDEBUG`**, in place of the `-DNDEBUG` of CMake's `RelWithDebInfo`. The project's `Debug` code has none, and a header that both compile may give a class other members by it (`#ifndef NDEBUG`), or an inline function another body: a program linked with such a library reads the wrong member. So a library's assertions are on in `dev`, which also tells the user of a wrong call, and off in `release`, where both sides have `NDEBUG`. A library that defines `NDEBUG` for itself keeps it (mimalloc does in every build type but `Debug`, and its headers do not read it).
- **The debug runtime with MSVC** ("MSVC runtime library" below). `/MDd` defines `_DEBUG`, and with it `_ITERATOR_DEBUG_LEVEL` is 2: the containers of the standard library have other members and check each access. Both values are written into every object, and the linker refuses two objects that differ (`LNK2038`). The optimisation is no part of that: `/O2` goes with `/MDd`. `/RTC1` does not go with `/O2` (error D8016) and is left out: CMake has it among the flags of the build type, and under policy CMP0184, for a library that asks for CMake 4 (SDL), in flags of its own. The toolchain file sets `CMAKE_MSVC_RUNTIME_CHECKS` to nothing for the checks of a configure (`try_compile`), and the hook keeps `CMAKE_MSVC_RUNTIME_CHECKS_DEFAULT` empty, without which CMake adds none to any target, those it makes for `import std` included. Containers stay slower than in `release` for their checks.

**Why the build type differs by system.** With MSVC it is `Debug`, because a library's CMake files choose by the build type what goes with the debug runtime (`$<CONFIG:Debug>`: its own `_DEBUG`, the runtime of an `ExternalProject`, the name of the `.lib`). Elsewhere there is no such runtime, and `RelWithDebInfo` keeps away what a library adds to its `Debug` build: KTX adds `-O0` to its targets.

**Dependencies have no debug information**, in either profile and on every system. It is most of what a large library takes on disk (in CI on Linux, protobuf's build took 3.6 GiB at its peak and left 1.4 GiB in the per-user folder; without it, 0.3 and 0.2 GiB), and few users step into a library.

- `[build] debug-dependencies = true` in the project's `mud.toml` ([manifest.md](manifest.md)) is for the user who does: in `dev` every dependency is then CMake's `Debug` build, with debug information and without optimisation. In a workspace one member that asks is enough: all share one set of libraries. A `release` build is the same either way. `debug_info` in the profile says which, so the two are two entries.
- The toolchain file gives CMake the flags of the build type (`CMAKE_<LANG>_FLAGS_RELWITHDEBINFO`, or `CMAKE_C_FLAGS_DEBUG` and `CMAKE_CXX_FLAGS_DEBUG` with MSVC) as cache entries, which CMake's own do not replace. `build_type_flags` (`toolchain/toolchain.hpp`) holds them, for recipes too.
- With MSVC, what a library adds to these two variables to turn the optimisation off (assimp `/Od`, libgit2 `/Od /RTC1`) is taken out by the hook when the library sets them, in every directory. What it sets elsewhere, as a compile option of a target, stays and wins.
- `Debug` with MSVC: `CMAKE_MSVC_DEBUG_INFORMATION_FORMAT` is empty, and `Embedded` (`/Z7`) with `debug-dependencies`, since the `.pdb` file of `/Zi` stays in the build folder, which is deleted. Programs are linked with `/INCREMENTAL:NO` in place of `/debug /INCREMENTAL`, so that no build makes a `.pdb` file. A library that installs one all the same (glew) finds it optional: before the install, `mud` puts `OPTIONAL` into each call of the build's `cmake_install.cmake` files that names a `.pdb` file. The hook gives each target this format as it does the runtime.
- The variables work only with the policies CMP0141 and CMP0091 set to `NEW`. A library that asks for an older CMake sets neither, and its `cmake_minimum_required` comes before the toolchain file is read: so the defaults for both (`CMAKE_POLICY_DEFAULT_CMP0141`, `CMAKE_POLICY_DEFAULT_CMP0091`) are on the configure's command line with MSVC, besides in the toolchain file for the builds that a build starts.
- `sources` and `commands` recipes get the same flags ([backends.md](backends.md)). What a library or a recipe writes into its own flags stays: OpenSSL's own build for Visual C++ always compiles with `/Zi`.

### MSVC runtime library

With `cl` and `clang-cl` every object is compiled for one of four C and C++ runtime libraries: the DLL one (`/MD`, `/MDd` for its debug variant) or the static one (`/MT`, `/MTd`). Objects of two of them never link together (`unresolved external symbol __imp_stricmp`, `LNK2038: mismatch detected for 'RuntimeLibrary'`), so a dependency is built for the runtime the project links, and `msvc_runtime` is in the profile and so in every build key. Elsewhere there is no such choice: the field is omitted and nothing below applies, so the keys of Linux and macOS are what they were.

- **The default** is the DLL runtime, as CMake's: `MDd` in a `Debug` build, `MD` otherwise. With the build types above, a `dev` project's dependencies get `MDd` and a `release` one's `MD`; no dependency of a `dev` project is built with the release runtime unless the project links it.
- **A `mud.toml` project** chooses with `[build] msvc-runtime = "static"` (`"dll"` is the default; [manifest.md](manifest.md)). The debug variant follows the build type. Its toolchain file and its dependencies' then set `CMAKE_MSVC_RUNTIME_LIBRARY` to `MultiThreadedDebug` (`dev`) or `MultiThreaded` (`release`). Dependencies of a dependency follow the root project, never a `mud.toml` of their own.
- **A wrapped project** may choose for itself, in its `CMakeLists.txt` (`CMAKE_MSVC_RUNTIME_LIBRARY`, the target property `MSVC_RUNTIME_LIBRARY`, or `/MT` in its compile flags), so `mud` reads the choice from what CMake made: after each configure of the project it reads the build folder's `compile_commands.json` (written for every project, [generated-cmake.md](generated-cmake.md)) and takes, for each compile command, the last of `/MD`, `/MDd`, `/MT`, `/MTd` (or `-MD` and so on) that it holds, as `cl` does. When that runtime is not the one the dependencies were built for, `mud` says so (`Using the MSVC runtime library /MTd of <project> for its dependencies`), builds them again for it, and configures the project again; this happens at most once per run. The runtime is recorded per profile in `.mud/state.json` (`msvc_runtime`), and the next build starts from it, so only the first build of such a project builds its dependencies twice. The project's own toolchain file keeps the runtime of `mud.toml` (the DLL one by default), as CMake's own default would: `mud` never changes the project's choice.
- **Targets with different runtimes.** A project whose targets differ (one target set to `/MT`, the rest left at the default) gets its dependencies built for the runtime most compile commands use, the first in the order `MD`, `MDd`, `MT`, `MTd` when two are used equally often, with the warning `` `<project>` compiles with more than one MSVC runtime library (/MDd in 1, /MTd in 3 compile commands): its dependencies are built for /MTd, and a target that uses another cannot link them ``. A target of the other runtime that links a dependency fails to link; one that links none (a code generator, a test helper) builds.
- **When the project changes its runtime** and `mud build` finds nothing else changed, the build Ninja starts configures the project again and its link fails; `mud` then reads `compile_commands.json` again, builds the dependencies for the new runtime and builds once more.
- **Limits.** Compile commands are the evidence: a runtime given only in a target's link options, or a target with no C or C++ source, is not seen. A static library that is built with `/Zl` (OpenSSL's) names no runtime and links with any, which is why OpenSSL's Windows build works whichever is chosen.

### macOS target

A program for macOS names the oldest release it runs on, its deployment target, and holds code for one or more architectures. A library built for a newer macOS than the program links with no more than a warning of the linker, and the program then may not start on the older one; a library without one of the program's architectures does not link.

- **The default** is the macOS release that `mud` runs on, without its minor number (`27.0` on 27.2), and this machine's architecture. A project that names neither has both.
- **The project may choose for itself**: `CMAKE_OSX_DEPLOYMENT_TARGET` and `CMAKE_OSX_ARCHITECTURES` in its CMake or in `[cmake] options` (which a `mud.toml` project has too), `MACOSX_DEPLOYMENT_TARGET` in the environment of an open build, or the flags themselves. `mud` reads the choice from what CMake made, as it does the MSVC runtime library above: from the build folder's `compile_commands.json`, after each configure, `mud`'s own or one that Ninja ran. The target is the lowest `-mmacosx-version-min` of all compile commands (the last of each command) when that is below the default, and every `-arch` they name together. So it serves each target of the project.
- When that is not what the dependencies were built for, `mud` says so (``Using macOS 13.0 for the dependencies of `app`, as for itself``; `Using arm64 and x86_64 ...`; `Using macOS 13.0 on arm64 and x86_64 ...`; `Using this machine's macOS and processor ...` when the project goes back to the default), builds them for it, and configures the project again, at most once per run. It is recorded per profile in `.mud/state.json` (`macos_target`), and the next build starts from it. When a dependency does not build, the record is dropped, and the next build starts from the default: the project may have been changed to ask for another target, which only a configure tells, and that comes after the dependencies.
- **With a toolchain file that names a target** (below), the libraries are built with that file, so none of this applies when it is for another system, or itself names other architectures than this machine's or another deployment target than the default: nothing is read from the compile commands and nothing recorded is used. A file that only says that the system is `Darwin`, or names a compiler for it, leaves the choice to the project, which is followed as without a file. A build with `--toolchain` has its own folder and so its own record. What runs on this machine in a build for another system ("Programs that run on this machine") is built for this machine's release and architecture, whatever the project asks for.
- A target above the default changes nothing: a library for an older macOS runs on a newer one.
- A library with a `commands` recipe is refused when the architectures are not this machine's alone: its script asks the machine what to build for.

## Toolchain file

The project and every dependency are configured with a toolchain file generated by the same function from the same compiler, which is how ABI mismatches are avoided.

| For | Written to |
|---|---|
| The project | `.mud/toolchain/<profile>.cmake` |
| Dependencies built with one dependency profile | `<home>/toolchain/<first 16 characters of the SHA-256 of its text>.cmake` |

A dependency's toolchain file is named by its own text, so two compilers that share a profile key (the same compiler at two paths) never rewrite each other's file, and a file is never changed once written. It is written to a temporary file and renamed into place, only when it is absent.

It sets only:

- `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER`, as absolute paths.
- `CMAKE_OBJC_COMPILER` and `CMAKE_OBJCXX_COMPILER` on macOS: the same two compilers, because with `PATH` out of the search CMake cannot find one for a project that enables `OBJC` or `OBJCXX`.
- `CMAKE_CXX_STANDARD` as a default (a library that sets its own keeps it). Not in the toolchain file of a wrapped project whose manifest has no `package.cpp` (or that has no manifest): its own CMake chooses its standard ([wrapped.md](wrapped.md)).
- `CMAKE_CXX_SCAN_FOR_MODULES OFF` as a default (`if(NOT DEFINED CMAKE_CXX_SCAN_FOR_MODULES)`), because scanning C++20 sources for modules needs `clang-scan-deps`, which a plain Clang install lacks. Not with MSVC, which scans with `cl` itself: a library that uses modules there (openal-soft) needs the scan.
- `CMAKE_POSITION_INDEPENDENT_CODE ON`.
- On macOS and Linux, `CMAKE_AR` and `CMAKE_RANLIB`: the archiver and ranlib the real compiler would use. CMake looks for them only beside the compiler it is given, and finds none beside a wrapper script, Homebrew's LLVM and GCC, or GCC in `/usr/local`. `mud` takes CMake's names for them (`llvm-ar` and `llvm-ranlib` for Clang, with its major version first, `llvm-ar` not on macOS; `ar` and `ranlib` otherwise) and looks in the folder Clang reports as `InstalledDir` when identified with `-v` (the real compiler's, which a wrapper script does not change), then beside the compiler file links lead to, then beside the compiler named, then on the build environment's `PATH`. Neither is set when none is found.
- `CMAKE_MSVC_RUNTIME_LIBRARY` on Windows: the profile's runtime ("MSVC runtime library" above), with `CMAKE_POLICY_DEFAULT_CMP0091 NEW` so that a library that asks for a CMake older than 3.15 honours it ("User-facing profiles"). A dependency may set the variable again to a choice of its own (abseil: the DLL runtime, unless `ABSL_MSVC_STATIC_RUNTIME` is on), so the hook gives every target of a dependency's build this runtime (`MSVC_RUNTIME_LIBRARY`) at the end of its configure. A runtime a library writes into its compile options (`target_compile_options(... /MT)`) is not changed.
- A dependency's flags without debug information, or how MSVC writes it ("User-facing profiles").
- `CMAKE_OSX_DEPLOYMENT_TARGET` on macOS: for a dependency always the profile's, for the project a default (`if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)`), so that its own choice stands ("macOS target" above).
- `CMAKE_OSX_ARCHITECTURES` on macOS, for a dependency, when the profile has `macos_architectures`.
- `CMAKE_OSX_SYSROOT` on macOS: the SDK path, as a cache entry. CMake 4 leaves it empty otherwise.
- Sanitizer flags, when requested.
- The search restrictions below.

It must be safe to read more than once, because CMake re-reads it for every compiler check.

Not in the toolchain file: the build type, the generator, the Ninja path and `CMAKE_PREFIX_PATH`. Those are passed on the configure command line; `CMAKE_PREFIX_PATH` differs for every dependency. One line names Ninja for a CMake process that a build starts by itself, which is given none: with the Ninja generator and no `CMAKE_MAKE_PROGRAM`, it sets `CMAKE_MAKE_PROGRAM` from `$ENV{MUD_NINJA}` ("Build environment" below).

### A chained toolchain file

A project may keep its own toolchain file ([manifest.md](manifest.md), `[cmake] toolchain`): vcpkg's, Conan's `conan_toolchain.cmake`, or one of its own. One that names a target is the next section's. Of any other, only the project's toolchain file chains it; a dependency's never does. It is included after the settings above and before the search restrictions, so:

| What | Who wins |
|---|---|
| Anything the file sets that `mud` does not (`CMAKE_PREFIX_PATH`, `CMAKE_FIND_ROOT_PATH`, `VCPKG_*`, flags, `CMAKE_MSVC_RUNTIME_LIBRARY`, `CMAKE_OSX_*`) | The file |
| `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER` | `mud`: the store's entries are built with its compiler. A bare name equal to the file name of `mud`'s compiler, ignoring case and extension (Conan writes `cl`), means `mud`'s and is replaced by its path. A file that sets another names a target (below). One that sets it only while the project is configured stops the configure (outside try-compiles) with ``the toolchain file `<file>` sets the compiler to `<what it set>`, and mud builds with `<mud's>` `` and help ``remove the line that sets the compiler from that file, or choose mud's compiler with the CC and CXX environment variables`` (exit 2), written to `mud-error.txt` as the toolchain check of [wrapped.md](wrapped.md) does |
| The search restrictions below | `mud`: they are set after the file. A package the file's package manager provides reaches the project only through `[cmake] from-machine` ([interception.md](interception.md), "Left to the machine"), which lifts them for that lookup |

While the file is read, `CMAKE_TOOLCHAIN_FILE` and `CMAKE_GENERATOR` are not in the environment; after it they have the values of "Build environment" below again. Those are for the nested builds of the project. What a package manager builds while its toolchain file is read (vcpkg's ports) has toolchain files of its own on its command lines, and CMake 4.5 checks a compiler with the one in the environment all the same.

The path is resolved when the toolchain file is written: `$env{NAME}` at its start is the variable's value then, and a relative path is relative to the project root. A project with a chained toolchain file gets no offline variables in its configure and build: vcpkg's manifest mode installs its packages during the configure. Its dependencies' builds stay offline.

### A toolchain file that names a target

What the project is configured with, its libraries are built with. The reasons and what is left to do are in [cross-building.md](../notes/cross-building.md). The file is the one of `[cmake] toolchain`, or of `--toolchain` ([cli.md](cli.md), "Flags"), which gives it a build of its own ([generated-cmake.md](generated-cmake.md), "Files in the project").

**Which files.** `mud` configures an empty project with the file, before anything is built, in each build that has something to configure. The file names a target when, as CMake first reads it, it sets `CMAKE_SYSTEM_NAME`; or a C or C++ compiler that is neither the path of `mud`'s nor its bare name; or `CMAKE_OSX_ARCHITECTURES` to other than this machine's processor. On Windows two compilers are the same whatever the case and the slashes of their paths. No compiler is looked for before that is known, so a package manager's file costs one short CMake run. An open build without dependencies asks nothing, since nothing is built for it, but of a file given with `--toolchain`, whose target is said; on Windows, where the answer decides the environment; and when CMake itself says that the build is for another system and the build runs programs of its own ("Programs that run on this machine"), which is known after its first configure and remembered.

When it names one, CMake goes on to its compiler checks, with the user's `PATH` after the build environment's. If they fail, or CMake cannot read a file whose text sets `CMAKE_SYSTEM_NAME` (a variable that names the SDK is not set), the error is ``the toolchain file `<file>` does not work: <CMake's first error>``.

**The environment on Windows.** Visual Studio's is set up for one processor, and is of no use to a compiler that is not its own. So there the project is configured twice: once for what the file names, without looking for a compiler, and then in the environment of what it names, which every build for the target also gets:

| The file's compiler | Environment |
|---|---|
| `cl` or `clang-cl`, with a path or without | Visual Studio's, for the processor `CMAKE_SYSTEM_PROCESSOR` names: `vcvarsall.bat x64_arm64` for ARM64 on x64. Without that, for the processor of the `cl.exe` it names (`bin\Hostx64\arm64`), else this machine's. A `cl.exe` inside a Visual Studio install gets that install and toolset |
| None, and the system is Windows | The same, and Visual Studio's `cl.exe` for that processor is the compiler. For this machine's own processor, `mud`'s compiler |
| Another, for Windows, that uses MSVC's library (Clang's own driver) | The same, with the compiler's folder last on `PATH` |
| Any other: MinGW's GCC, the NDK's Clang, `emcc`, a vendor's | The environment `vcvarsall.bat` is run in (`windows_base_environment`), with the compilers' folders and then the user's `PATH` after its own: a compiler may be a script (`emcc`), whose interpreter is installed where only `PATH` says. `find_program` does not search what is added |

`CMAKE_SYSTEM_PROCESSOR` is read as `ARM64`, `aarch64`, `AMD64`, `x86_64`, `x64`, `x86`, `i386`, `i686` or `Win32`, in any case. Each environment is kept as that of this machine is ("Compiler detection"). `mud` asks `cl` and `clang-cl` for their macros itself, as it asks its own compiler. An open build gets Visual Studio's variables, or none of them, by the same table; `CC` and `CXX` are not set for it.

**What is read.** The compilers, their ids, versions and flags; the system, the processor, the pointer size, the library architecture and the target triples; sysroots, deployment target, architectures; the options and definitions the file adds to every target; the emulator; whether the system has shared libraries; and from CMake's File API every file it read but its own. `mud` runs each compiler for its predefined macros, with the target's flags, and for `--version`.

**What it is told.** The text of those files is searched for two things, and the project is configured once more when an included file adds to them:

| | |
|---|---|
| `ENV{NAME}` | The user's value of the variable is in the environment of that project, of every library's configure, build and install, and of an isolated project's. Not `PATH`, `HOME` and the others every build has, nor names that begin with `CMAKE_`, `MUD_`, `PKG_CONFIG`, `LD_` or `DYLD_` |
| A name of `[cmake] options` | Set as a cache entry before the file is included, as `-D` gives it to the project |

**In the key.** `target` in the profile: `facts` (what CMake reported, and the SHA-256 of what each compiler prints for `--version`), `files` (the SHA-256 of each file, sorted, without its path), `environment` and `options` (the two rows above, with their values). The compilers' `id`, `version`, `macros` and `file` are the target's.

**The toolchain file** of the project and of its dependencies is then, in order: a comment that names the target and its hash, so that another target is another text; the settings above without the compilers, their archivers and the SDK, and without `CMAKE_POSITION_INDEPENDENT_CODE` on a system that has no shared libraries; the options; the user's file; and after it

- a compiler that the file names without its folder, by its path. When it names no compiler and no other system, `mud`'s;
- the emulator CMake reported, its program by its path;
- on macOS, `CMAKE_OSX_ARCHITECTURES`, `CMAKE_OSX_SYSROOT` and `CMAKE_OSX_DEPLOYMENT_TARGET` as cache entries, when the file sets them: as ordinary variables they are lost in a library that asks for a CMake older than 3.21 (policy CMP0126). For `Darwin`, the deployment target and the SDK when the file sets none;
- in a dependency's only, `unset` of `CMAKE_PREFIX_PATH`, `CMAKE_INCLUDE_PATH`, `CMAKE_LIBRARY_PATH`, `CMAKE_FRAMEWORK_PATH`, `CMAKE_APPBUNDLE_PATH`, `CMAKE_INSTALL_PREFIX`, `CMAKE_STAGING_PREFIX`, `CMAKE_BUILD_TYPE` and `BUILD_SHARED_LIBS`;
- with a `CMAKE_FIND_ROOT_PATH` or a `CMAKE_SYSROOT`, `CMAKE_FIND_ROOT_PATH_MODE_INCLUDE`, `_LIBRARY` and `_PACKAGE` to `ONLY`, and `_PROGRAM` to `NEVER`, where the file sets none. The hook then adds the store's folders to `CMAKE_FIND_ROOT_PATH`;
- the search restrictions.

An open project is configured with its own file alone, as always.

**Another system than this one** is a target whose `CMAKE_SYSTEM_NAME` is not this machine's, and on Linux and Windows also one with another processor (x86 on x86-64 is not) or a `CMAKE_SYSROOT`. For it:

- the platform roots are its sysroot, `CMAKE_FIND_ROOT_PATH` and the folders the compilers search by themselves, without `/`, a drive's root, `/usr`, `/lib`, the folders in them that hold the machine's own files and the ignored prefixes; with Visual Studio's compiler also the platform roots of its environment (below, "Roots"). Everything below them is the platform's, as the SDK is on macOS;
- the libraries of the platform a configure found are in `machine` ([store.md](store.md));
- the machine's `.pc` files and its Vulkan SDK are not offered;
- what the build runs on this machine is built for this machine (next).

**Programs that run on this machine.** Libraries run programs they have just built, and programs of libraries they use: protobuf's `protoc` writes the sources of everything with `.proto` files. Built for another system, those do not start. After each configure for another system, of a library or of the project, `mud` reads the commands of the build (`ninja -t commands`), but those that copy files, and looks for three kinds:

| The command names | Then |
|---|---|
| A file in a `bin`, `sbin`, `libexec` or `tools` folder of a dependency's entry | The dependency's **ordinary entry for this machine** is built, or found: the same version and settings, with this machine's compiler and its settings by system, under the key it has in a build for this machine. The configure then runs again, and the hook gives each imported executable of the entry, in `IMPORTED_LOCATION` and its variants, the file of that name in the entry for this machine. A `find_program` finds it there too: the target's `bin` is on `CMAKE_IGNORE_PATH`, and this machine's on `CMAKE_PROGRAM_PATH` |
| A program of the library's own build, by its file or by the bare name CMake writes for a target in such a build | The library is configured for this machine as for an entry, and those programs alone are built, into `<home>/build/<name>-<key16>.host`. The commands of the `build.ninja` of the target then name them. Nothing of it is kept but the target's entry. Where the target's programs run here (a file that names this machine's system, macOS for its other processor), nothing is built twice: CMake writes the bare name there too, for every file that sets `CMAKE_SYSTEM_NAME`, and the commands are given the file that the library's own build makes. A command that starts with the emulator of the toolchain file stays as it is: CMake writes `CMAKE_CROSSCOMPILING_EMULATOR` before a target's name, but not before `$<TARGET_FILE:...>` |
| A program of the project's own build, found in the same way | The project is built for this machine too, in `.mud/host/`: those programs alone, and what they need. The commands of the project's `build.ninja` then name them (below) |

- The keys of the entries for this machine whose programs a library's build runs are in its key ([store.md](store.md), `host_programs`), and their names in its recorded resolution. The project's are in `.mud/state.json`.
- What is built for this machine says so: `Building protobuf 37.0 for this machine`, `Building tc-writer of tc-tool 1.0.0 for this machine`. When that fails, the error ends ``; it is built for this machine because the build of `<name>` for <target> runs a program of it``.
- A machine without a compiler of its own builds nothing for itself: the program for the target is started, and the error is that of the table below.
- **Not covered:** a program that a configure runs, and one that only a script knows of.

**Programs of the project's own build.** A generator, a shader compiler, a tool that embeds a file. The usual way in CMake is a second build by hand, for this machine, whose programs the first one imports; `mud` does that by itself, and the project says nothing.

- **The build for this machine** is an ordinary build of the project: its `mud.toml` as it reads on this system, without the toolchain file, with this machine's compiler, in the same profile. Its libraries are their ordinary entries for this machine. Its folder is `.mud/host/` ([generated-cmake.md](generated-cmake.md), "Files in the project"), one for all toolchain files, since nothing in it depends on them. Only the programs that the other build starts are made in it, by the names of their targets, with what those need: a program that is itself compiled from a file another program wrote gets that file from this build. In an open build, `FetchContent` fetches there too, as it does in a project with a toolchain file.
- **Its programs in the other build.** In each custom command of the project's `build.ninja`, the file in `.mud/host/` stands in the place of the target's name or file, and is an input of the command: CMake makes a program an input only when it is started by its file, so without that an edited generator would not run again. The file keeps its time of change, by which `mud` and Ninja tell a configure.
- **When.** At each build, before Ninja builds for the other system, Ninja builds those programs, so that an edit of a generator is one of the build. Which they are is looked up again after a configure. Ninja configures an edited project by itself, and would go on with the commands CMake wrote; so in a build for another system it is asked for that alone first (`ninja build.ninja`).
- **Which.** Those that the commands of `all` start, and those of each program outside it, which `mud run --bin` can name. Not those of a target that only runs something (`add_custom_target(flash COMMAND ...)`) outside `all`.
- The program is built for the other system as well, since it is a target of the project. `mud run` and `mud test` start only what is built for that system, a generator too when it is the one named.
- What is built for this machine says so: `Configuring motto v0.1.0 (dev) for this machine`, `Building bin_embed of motto v0.1.0 for this machine`. `compile_commands.json`, `mud status` and `Finished` are about the other system.
- **A target whose programs run here** (a file that names this machine's system, macOS for its other processor) needs no second build. But CMake writes the bare name of a program for every file that sets `CMAKE_SYSTEM_NAME`, so there the commands are given the file that the build itself makes.
- A build without a toolchain file has none of this: no other folder, no other configure and no more runs of Ninja.

What it cannot build is an error:

| | Message |
|---|---|
| The project does not configure or build for this machine, as when a generator includes what only the other system has | The error of that build, which ends ``; it is built for this machine because the build of `<name>` for <target> runs <programs>`` |
| Its CMake makes the program only when it builds for another system (`if(CMAKE_CROSSCOMPILING)`, `if(ANDROID)`) | `` `<name>` has no program `<program>` in its build for this machine ``, with the same ending |
| Its CMake leaves the program out when it builds for another system, and runs it all the same | The build's error, whose help begins `` `<program>` is no program of the build for <target>, and this machine has none of that name ``. A project that leaves it out and has a setting for where it is (`-DNATIVE_TOOLS=`) needs nothing of `mud` |
| This machine has no compiler of its own | The build's error, whose help begins `the build runs a program that it has just built, for <target>, which this machine cannot start` |

**Settings by system** ([index.md](index.md)) are those of the target's: `linux`, `macos` or `windows`, and for any other system none but the ones at the top. A library whose `systems` leave it out is skipped, or an error where another library requires it, as on a system the index does not build it on.

**Refused** (all name the target):

| | Message |
|---|---|
| A `commands` recipe that runs neither a configure script of autoconf's nor Meson ([backends.md](backends.md), "For another system"), unless its only tools are `cmake` and `ninja`, which read the toolchain file from the environment | `` `<name>` is built by its own build system, which mud cannot aim at <target> yet `` |
| An `autotools` or `meson` recipe with several processors in `CMAKE_OSX_ARCHITECTURES` | `` `<name>` is built by its own build system, which mud can aim at one processor only, and `<file>` names 2 `` |
| Such a recipe whose configure has to run a program, without an emulator that starts it | The configure's error, whose help begins `its configure runs a program that it has just built, for <target>, which this machine cannot start` |
| vcpkg's file with a target (`VCPKG_CHAINLOAD_TOOLCHAIN_FILE`) | ``the toolchain file `<file>` is vcpkg's and also names a target, and what it gives the project cannot be kept from the libraries mud builds`` |
| On Windows, a processor Visual Studio has no compiler for | ``the toolchain file `<file>` does not work: Visual Studio has no compiler for the processor <name>`` |
| On Windows, no install with the tools for the processor | ``the toolchain file `<file>` does not work: no C++ compiler found: no Visual Studio install has the C++ tools for arm64`` |
| A library whose build fails because this machine cannot start a program it built | The build's error, whose help begins `its build runs a program that it has just built, for <target>, which this machine cannot start, and mud could not put one for this machine in its place` |
| `[cmake] toolchain` in a package of a workspace | ``<file>: a package of a workspace cannot have `cmake.toolchain` `` |

**What is said.** ``Using the toolchain file `<as written>`, for <target>`` with each configure and at the start of `mud status`, and `Finished <profile> for <target> in <time>`. `<target>` is CMake's name of the system (`macOS` for `Darwin`) and the processor its compiler compiles for. `mud run` starts the program through `CMAKE_CROSSCOMPILING_EMULATOR`; without one, and when the system cannot start it, the error is `` `<program>` is for <target>, and this machine cannot start it ``.

**What notices a change.** `.mud/state.json` records what each file and each variable was, as it does what the libraries took from the machine: a build with nothing else to do compares them.

### Search restrictions

In every toolchain file, on every platform:

| Setting | Value | Stops |
|---|---|---|
| `CMAKE_FIND_USE_PACKAGE_REGISTRY` | `OFF` | The user package registry |
| `CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY` | `OFF` | The system package registry |
| `CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH` | `OFF` | Everything reachable through `PATH` |
| `CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH` | `OFF` | `CMAKE_PREFIX_PATH`, `CMAKE_INCLUDE_PATH`, `CMAKE_LIBRARY_PATH`, `CMAKE_PROGRAM_PATH` and `<Name>_DIR` from the environment |
| `CMAKE_IGNORE_PREFIX_PATH` | `/usr/local;/opt/homebrew;/opt/local;/home/linuxbrew/.linuxbrew` | Homebrew, MacPorts and hand-installed libraries. Called the *ignored prefixes* below |
| `CMAKE_SYSTEM_PROGRAM_PATH` (macOS and Linux) | `/usr/bin;/bin` | Nothing: it puts back the folders of the build environment's `PATH` for `find_program`, where CMake finds the binary tools other than the archiver and ranlib (`nm`, `strip`, `objcopy`) for a compiler whose folder has none |
| `CMAKE_SYSTEM_PROGRAM_PATH` (Windows) | `$ENV{MUD_PROGRAM_PATH}`, through `file(TO_CMAKE_PATH)` | Nothing: it gives `find_program` the folders of Visual Studio's environment and, in the project's own configure, of the user's `PATH` (below, **Programs on Windows**) |
| `CMAKE_IGNORE_PATH` (macOS only) | `/Library/Frameworks;$ENV{HOME}/Library/Frameworks;/opt/homebrew/Frameworks` | Frameworks outside the SDK, which the row above does not cover |

- `CMAKE_FIND_FRAMEWORK NEVER` is not an option: glfw, SDL and curl look up SDK frameworks with `find_library`.
- With `PATH` out of the search, CMake finds Ninja only because `CMAKE_MAKE_PROGRAM` is given, and on macOS and Linux finds no program outside `/usr` and `/bin`.
- **Programs on Windows.** Windows has no `/usr/bin`: its programs are installed in folders of their own (Git, NASM, WinFlexBison) and found through `PATH`, and the Windows SDK's tools (`fxc`, `rc`, `mt`, `midl`) are in the folders Visual Studio's environment puts on its `PATH`. So in the project's own configure `find_program` searches every folder of the build environment's `PATH` (Visual Studio's), then every folder of the user's `PATH`, each once, without the folders of MSYS2 and Cygwin (a folder holding `msys-2.0.dll` or `cygwin1.dll`, or whose `../usr/bin` holds `msys-2.0.dll`, as Git's `bin` does; not Git's `cmd`, the folder its installer puts on `PATH`, which holds Windows programs only: those programs read paths their own way, as for a `commands` recipe's tools, [backends.md](backends.md)). Only `find_program`: `CMAKE_SYSTEM_PROGRAM_PATH` is not searched by `find_library`, `find_path`, `find_file` or `find_package`, so the libraries and headers beside those programs stay out, and `CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH` stays `OFF`. A program the build runs brings no library into it. azerothcore's `FindGit.cmake` and mumble's search for `fxc` find what plain CMake finds ([held-out-projects.md](../notes/held-out-projects.md), N9).
- **A dependency's `find_program` on Windows** searches Visual Studio's folders, then the folder of the user's `git`, and nothing else of the user's `PATH`: its entry is shared between projects and its build key does not hold the machine's programs. `git` is there because `mud` needs it itself and it tells a dependency nothing ([interception.md](interception.md), "Tools in a dependency's build"), while a library may require it (rapidyaml's `find_program(GIT git REQUIRED)`). It is the first `git` on `PATH` that is no program of MSYS2 or Cygwin, and of Git for Windows always its `cmd` folder; what else that folder holds is found too. A tool it looks up with a `REQUIRED` `find_package` is searched for in the user's `PATH` too ([interception.md](interception.md), "Tools in a dependency's build"); for a bare `find_program`, give the result variable in the entry's `options`.
- **Reproducibility.** The folders are passed in the environment (`MUD_PROGRAM_PATH`, "Build environment" below), not written into the toolchain file, so a toolchain file, which is named by its text, and every build key stay the same whatever `PATH` holds. What a dependency's configure found this way is recorded in its entry's metadata as a tool used ([interception.md](interception.md), "Leak checks"), as `/usr/bin` programs are on Linux: tools are a reproducibility question, not a link-time one, and the build key does not hold them.
- `/usr` stays visible on Linux: the base system libraries share its folders with every installed development package. What that costs is in [interception.md](interception.md), "Leak checks".
- All of these ran on macOS in the spike. *To be proven on Linux in milestone 1.*

## Build environment

Every CMake process `mud` starts (configure, build and install, for dependencies, for probes and for the project) gets this environment **and nothing else** from the user's, except in an open build of a wrapped project (below):

| Variable | Value |
|---|---|
| `PATH` | `/usr/bin:/bin:/usr/sbin:/sbin` |
| `HOME`, `USER`, `LOGNAME`, `TMPDIR`, `TERM`, `LANG`, `LC_ALL`, `LC_CTYPE` | The user's value, when set |

Every configure, build and install of the project or of a dependency also gets what a CMake process that the build starts by itself reads, so that it configures as the one `mud` started: an `ExternalProject_Add` of a folder of the library's own source (transmission builds libevent, miniupnpc and libpsl so), or a nested `cmake` command.

| Variable | Value |
|---|---|
| `CMAKE_GENERATOR` | `Ninja` |
| `CMAKE_TOOLCHAIN_FILE` | The toolchain file of that configure. CMake reads it when its command line and cache name none |
| `MUD_NINJA` | The `ninja` `mud` runs. The toolchain file takes `CMAKE_MAKE_PROGRAM` from it, because with `PATH` out of the search a nested CMake cannot find Ninja |

So a nested configure has the same compiler, search restrictions, generator and Ninja. It does not get the hook or `CMAKE_PREFIX_PATH` unless the project passes them; its lookups are seen by the leak checks only ([interception.md](interception.md), "What the hook cannot see"). The offline variables still stop a nested build that downloads.

[interception.md](interception.md) adds `PKG_CONFIG_LIBDIR` to every one of them (and `PKG_CONFIG`, `mud`'s own pkg-config, on macOS, in a dependency's build on Linux, whose `PATH` has its folder first, too, in a `commands` recipe on Windows, and where a project's machine has none), `PKG_CONFIG_PATH` with the build's own `.pc` folders to a project's, `LDFLAGS` of `mud`'s own to a dependency's build, and the variables that keep dependency builds off the network.

Why nothing else: no CMake setting covers what Find modules and compilers read from the environment by themselves. In the spike `OPENSSL_ROOT_DIR` found Homebrew's OpenSSL with every search restriction on, and `CPATH` and `LIBRARY_PATH` made `check_include_file(png.h)` succeed. The same goes for `CFLAGS`, `CXXFLAGS`, `LDFLAGS`, `SDKROOT`, `MACOSX_DEPLOYMENT_TARGET`, `PKG_CONFIG_PATH`, `CMAKE_*`, `<Name>_ROOT` and `<Name>_DIR`. A list of variables to remove would always miss one.

- The fixed `PATH` means a build script that runs `perl`, `python3`, `git` or `awk` by bare name gets the system's, not Homebrew's.
- **The chosen Python** is the first `python3` in that `PATH`, if there is one ([interception.md](interception.md), "Allowlists"). Windows has no system Python, and the captured environment's `PATH` has none: there it is the first `python.exe` or `python3.exe` in the user's `PATH`, leaving out the `WindowsApps` folders (without the Microsoft Store's Python, the files of those names there only open the Store), and failing that the interpreter that the first Python launcher (`py.exe`) in that `PATH` starts for `py -3`, which finds a Python installed without being put on `PATH`, the installer's default. The build environment's `PATH` is not changed for it: a build script on Windows that runs `python` by bare name does not get the chosen interpreter, as one that uses `Python3_EXECUTABLE` or the `Python3::Interpreter` target does.
- `CC` and `CXX` are read by `mud` to choose the compiler and are not passed on.
- A program started by `mud run`, and the tests started by `mud test`, get the user's environment unchanged.
- Windows (M2): the environment captured from `vcvarsall.bat` takes the place of this table, with `MUD_PROGRAM_PATH` (the folders `find_program` searches, "Search restrictions" above; the build environment's own `PATH` is not changed, so a build step that runs a program by bare name finds only what Visual Studio's environment has) and `PYTHONUTF8=1` added: Python before 3.15 reads and writes text in the ANSI code page there, where Linux and macOS read UTF-8, so a generator script that reads a UTF-8 file failed on Windows only (glad's `gl.xml`, which starts with a byte-order mark). UTF-8 mode is what Python 3.15 does by default.

*To be proven in milestone 1:* the spike ran these one variable at a time and built its 35 libraries in the user's full environment. A machine where the base tools are not under `/usr/bin` and `/bin` (NixOS) will not work with this `PATH`; that is a known limit until someone needs it.

A project with its own `CMakeLists.txt` names the variables of the user's environment that its build reads in `[cmake] environment` ([wrapped.md](wrapped.md), "Manifest"). A `build.cmake` of a project without one has no way to get any.

### The environment of an open build

The configure, build, tests and nested CMake of a project built as CMake builds it on this machine ([wrapped.md](wrapped.md), "Open and isolated builds") get the user's environment, whole, and none of the above but this:

- Windows: `INCLUDE`, `LIB` and `LIBPATH` of the captured `vcvarsall.bat` environment, its folders first on `PATH`, its other variables where the user has none, and `CC` and `CXX` naming `cl` when the user names no compiler: what a Visual Studio prompt with `CC=cl` has, from any prompt.
- The folders of `mud`'s Ninja and CMake last on `PATH`, for a nested build that looks for them. A Ninja or CMake of the user's comes first.
- `CMAKE_POLICY_VERSION_MINIMUM=3.5`, when the user has none.
- With dependencies, the store's folders before the user's own in `CMAKE_PREFIX_PATH` and `PKG_CONFIG_PATH` ([interception.md](interception.md), "An open configure").

No toolchain file of `mud`'s is passed, so no search restriction applies. Dependencies are built as always, with the environment above and `mud`'s toolchain file.

## Roots

Used by the leak checks ([interception.md](interception.md)). A path is under a root when it, or what it resolves to through symbolic links, is.

| | macOS | Linux | Windows |
|---|---|---|---|
| **The compiler's own folders** | The parent of the folder that holds each compiler, with symbolic links resolved (`/Library/Developer/CommandLineTools/usr`, or the toolchain folder inside Xcode), never including `/usr`, `/lib`, `/lib32`, `/lib64`, any ignored prefix, or any platform root; and the folders the compilers list as searched for `#include <...>` when identified with `-v`, except the `include` folder of one of those (`/usr/local/include`) and its multiarch folder, and the SDK's | The same (a distribution's compiler under `/usr` and a compiler under an ignored prefix add no compiler root of the first kind, but GCC in `/usr/local` adds its `/usr/local/lib/gcc/<triple>/<version>/include` and `/usr/local/include/c++/<version>`) | The MSVC toolset (`VCToolsInstallDir` of the captured environment) and its redistributable runtime (`VCToolsRedistDir`, which `InstallRequiredSystemLibraries` caches as `MSVC_REDIST_DIR`), and for a compiler outside it (`clang-cl`) the parent of its folder |
| **Platform roots** | The SDK path | `/usr`, `/lib`, `/lib32` and `/lib64`, except what is under an ignored prefix | The Windows SDK (`WindowsSdkDir`), `SystemRoot`, Visual Studio's DIA SDK (`DIA SDK` in `VSINSTALLDIR`), and every folder in the captured `INCLUDE`, `LIB` and `LIBPATH` that is not under the toolset or an earlier root |

**The DIA SDK** reads and writes `.pdb` files (LLVM and DXC use it). It comes with Visual Studio's C++ tools, in the folder of the install that the compiler is from, so a machine that has the one has the other. `vcvarsall.bat` puts it in no search path: a library that uses it looks for it there. The rest of Visual Studio's folder stays the machine's.

## Configure command

For the project:

```
<cmake> -S .mud/gen -B .mud/build/<profile> -G Ninja
        -DCMAKE_MAKE_PROGRAM=<ninja>
        -DCMAKE_TOOLCHAIN_FILE=.mud/toolchain/<profile>.cmake
        -DCMAKE_BUILD_TYPE=<build type>
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
        -DMUD_PROFILE=<profile>
        -DMUD_INSTALL=<ON for mud install, else OFF; not of a wrapped project>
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
- `CMAKE_PREFIX_PATH` holds the store prefixes of every package in the project's dependency graph, dependencies first. It is left out when there are none, and of an open build, which has them in its environment.
- The command for a dependency is in [interception.md](interception.md).

Paths on the real command line are absolute. `--no-warn-unused-cli` is there because a project that never reads `MUD_PROFILE` or one of its own `[cmake].options` would otherwise get a CMake warning the user cannot act on.
