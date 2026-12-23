# Platform notes

`mud` is tested in CI on macOS (Apple Silicon and Intel), Linux (Ubuntu x86-64 and arm64), and Windows (x86-64). All three share the same `mud.toml` and `mud.lock` formats, with platform differences described below. Which compilers a project can be built with on each, in which versions, is in [Compilers and platforms](compilers.md).

## macOS

Tested on Apple Silicon (`arm64`) and Intel (`x86_64`) with Apple Clang.

- **Store location:** `~/.mud` (override with `MUD_HOME`).
- **Compiler and SDK detection:** if `CC`/`CXX` are unset, `mud` locates `clang` and `clang++` via `xcrun --find` and records the active SDK path and version via `xcrun --show-sdk-path` and `xcrun --show-sdk-version`. If `CC` or `CXX` points to Apple's `/usr/bin` shims, `mud` resolves them to the real compiler under Xcode or Command Line Tools. Install tools with `xcode-select --install`.
- **Profile key:** includes both `macos_deployment_target` and `macos_sdk` version, because Apple's SDK ships system libraries and headers.
- **Isolation:** `/usr/local`, `/opt/homebrew`, `/opt/local`, and non-SDK frameworks (`/Library/Frameworks`, `~/Library/Frameworks`, `/opt/homebrew/Frameworks`) are ignored during builds. `CMAKE_OSX_SYSROOT` pins compilation to the SDK.
- **System allowlist (macOS-specific):** `Curses`, `Cups`, `GLUT`, `OpenCL`, `BLAS`, `LAPACK` (SDK frameworks such as `Accelerate.framework`), in addition to the cross-platform allowlist (`Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, `Backtrace`).
- **Programs:** a project's `find_program` and the tool modules (`find_package(Doxygen)`, `Gettext`, `BISON`, every CMake module that finds programs only) see `/usr/bin` and `/bin`: the Xcode command line tools' `bison` (2.3), `flex`, `gperf`, `git` and `perl`. A program from Homebrew is used only when the project leaves it to the machine (`from-machine = ["Doxygen"]`, or `variables-from-machine` for a bare `find_program`); the error for a missing one says so, with its `brew install`.
- **`pkg-config`:** because Homebrew's `pkg-config` is outside the build `PATH`, `mud` supplies its own built-in `pkg-config` shim (`~/.mud/pkgconfig/bin/pkg-config`) that reads `.pc` files strictly from the store closure.
- **Build types:** `dev` builds your project as `Debug` and dependencies as `RelWithDebInfo`. `--release` builds both as `Release`.
- **Measured index status:** 188 of 193 indexed libraries build and link on macOS (library corpus run [50779358931](https://github.com/flicksell/mudskipper/actions/runs/50779358931)): `pybind11` fails because `mud` has no Python development headers package, `jemalloc` does not find the SDK's `math.h`, `cairo` fails, `liburing` is for Linux only (now marked so) and `pthreads4w` for Windows only.

## Linux

Tested on Ubuntu 24.04 x86-64 (GCC and Clang 19) and arm64 (GCC).

- **Store location:** `~/.mud` (override with `MUD_HOME`).
- **Compiler detection:** uses `CC` and `CXX` if set, otherwise `cc` and `c++` on `PATH`. Building `mud` itself requires GCC 13+ or Clang 19+ (earlier Clang cannot use `std::expected` from libstdc++; Clang 17 works with libc++).
- **System allowlist (Linux-specific):** `X11`, `Wayland`, `ALSA`, `PulseAudio`, `PipeWire`, `EGL`, `GLX`, `udev`, `DBus1`, `xkbcommon`. When a build requires one of these and it is missing, `mud` prints the `apt`, `dnf`, or `pacman` install command in `help`.
- **`pkg-config`:** uses `/usr/bin/pkg-config` with `PKG_CONFIG_LIBDIR` restricted to the dependency closure plus `~/.mud/pkgconfig/system/`, which contains symlinks only to `.pc` files for the Linux system allowlist (and their transitive `Requires`).
- **Build types:** `dev` builds your project as `Debug` and dependencies as `RelWithDebInfo`. `--release` builds both as `Release`.
- **Known limits on Linux:**
  - Because base tools are invoked with `PATH=/usr/bin:/bin:/usr/sbin:/sbin`, distributions that do not place standard tools under `/usr/bin` and `/bin` (such as NixOS) are not supported yet.
  - Because distribution `-dev` packages share `/usr` with base system libraries, a library using bare `find_library` or `check_include_file` can still see headers or libraries under `/usr`. (In corpus runs across the top 50 libraries, minimal and loaded Ubuntu containers produced the exact same 42 of 50 pass rate.)
- **Measured index status:** 191 of 193 indexed libraries build and link on minimal Linux x86-64 (run [50779358931](https://github.com/flicksell/mudskipper/actions/runs/50779358931)): `pybind11` fails, and `pthreads4w` is for Windows only.

## Windows

Tested on Windows x86-64 with Visual Studio (MSVC) and Ninja. `arm64` managed tool downloads are supported as well.

- **Store location:** `%LOCALAPPDATA%\mud` (override with `MUD_HOME`).
- **Compiler detection:** if `CC`/`CXX` are unset, `mud` locates Visual Studio via `vswhere`, captures a clean environment from `vcvarsall.bat`, caches it in `%LOCALAPPDATA%\mud\toolchain\msvc-*.json`, and uses `cl.exe`. Both MSVC (`cl`) and `clang-cl` are supported (set `CC` and `CXX` to use `clang-cl`). Install tools with `winget install Microsoft.VisualStudio.2022.BuildTools` (with the C++ workload).
- **Python:** there is no system Python, so `mud` passes CMake the first `python.exe` or `python3.exe` on `PATH`, leaving out `WindowsApps` folders (where those names may be the Microsoft Store's stubs), or else the interpreter the `py` launcher starts. `find_package(Python3)`, `find_package(Python)` and `find_package(PythonInterp)` then work as on Linux and macOS; a Python from the Microsoft Store is not used. Builds run Python in UTF-8 mode (`PYTHONUTF8=1`), as Python 3.15 does by default, so a generator script reads UTF-8 files as it does on Linux and macOS (glad's).
- **Programs:** a project's `find_program`, and every `find_package` of a tool (`Git`, `Doxygen`, `FLEX`, `BISON`, `Gettext`, `Perl`, and a project's own Find module that only calls `find_program`, such as Dolphin's `FindPowerShell.cmake`), searches the folders of Visual Studio's environment (where the Windows SDK's `fxc`, `rc`, `mt` and `midl` are), then the user's `PATH`, as plain CMake in a developer prompt does. Folders of MSYS2 and Cygwin (Git's `usr\bin` and `bin`) are left out. A dependency's build searches Visual Studio's folders only, and your `PATH` for a tool it requires; an optional lookup of a documentation or binding tool (Doxygen, SWIG, Java) is not found in a dependency on any system, so that an entry does not depend on what the machine has. Libraries and headers are still not searched on `PATH`. The folders reach CMake through `MUD_PROGRAM_PATH`, so no build key depends on them. A missing tool's error gives its `winget` or `choco` command: WinFlexBison for `flex` and `bison` (`winget install WinFlexBison.win_flex_bison`), `winget install NASM.NASM`, `choco install gperf`, `winget install mlocati.GetText` for gettext.
- **Git and tar:** `mud` uses `git` on `PATH` (`winget install Git.Git`) for git dependencies and `cmake -E tar` for tar archives, because Windows' own `tar.exe` reads entry names in the system code page rather than UTF-8 (zip archives, NuGet's `.nupkg` among them, are unpacked in-process; an archive's kind is read from its content).
- **Build types and MSVC runtime:** because Debug (`/MDd`) and Release (`/MD`) MSVC runtimes cannot be linked together, `dev` builds both your project and its dependencies as `Debug` (`MDd`), and `--release` builds both as `Release` (`MD`).
- **Static MSVC runtime (`/MT`):** dependencies are built for the runtime library your project links, which is part of every build key. A `mud.toml` project chooses it with `[build] msvc-runtime = "static"` (`/MTd` in `dev`, `/MT` in `--release`; the default `"dll"` is CMake's `/MD`). A wrapped CMake project that sets `CMAKE_MSVC_RUNTIME_LIBRARY`, a target's `MSVC_RUNTIME_LIBRARY` or `/MT` itself is followed: after its configure `mud` reads `compile_commands.json`, and when the project uses another runtime it builds the dependencies again for it (once, on the first build; the choice is kept in `.mud/state.json`). A project whose targets use different runtimes gets the one most of its sources use, with a warning ([toolchain.md](contracts/toolchain.md), "MSVC runtime library").
- **`commands` recipes:** a library built with its own build tools runs them in the Visual Studio environment, with no shell, and installs straight into its store entry (`{destdir}` is empty). A recipe written for `sh` and `make` needs another way to build in the entry's `windows` table: a recipe for Windows, a `sources` list, or the library's CMake build for Windows. In the index:
  - `openssl`: `perl Configure VC-WIN64A no-shared no-asm ...`, then `nmake`, which needs Perl on `PATH` (`winget install StrawberryPerl.StrawberryPerl`; GitHub's Windows runners have it). `mud doctor` reports it. No assembler (NASM) is needed.
  - `luajit`: its own `msvcbuild.bat static`, through `cmd`. `libsodium`: the files and definitions of its own Visual Studio project, compiled with `cl` through `cmd`. Nothing to install for either.
  - `lpeg`, `luafilesystem`, `libusb` and `proxy-libintl`: a `sources` list. `hwloc`: its CMake build for Windows (`contrib/windows-cmake`).
  - `opencv`, `openal-soft`, `cryptopp`: their CMake builds, with three options for Windows (opencv) or a pin past the release that MSVC 14.52 builds (the other two).
  - `glad`: unchanged; its generator needs Python, any version (Strawberry Perl, Python and Meson are what the recipes above need, besides Visual Studio).
  - `pixman`: its Meson recipe unchanged, which needs Meson on `PATH` (`pip install meson`; GitHub's runners do not have it). Ninja comes with Visual Studio.
  - Entries with no build for Visual C++ are marked `systems = ["linux", "macos"]` and Windows says so instead of failing: `ffmpeg`, `gmp`, `icu`, `jemalloc`, `libev`, `libexif`, `libffi`, `libgcrypt`, `libgpg-error`, `libsixel`, `libtermkey`, `ncurses`; `liburing` is Linux only.
- **C++20 modules and `__cplusplus`:** `mud` leaves `CMAKE_CXX_SCAN_FOR_MODULES` enabled with MSVC (which scans with `cl` directly). `mud` does not inject `/Zc:__cplusplus`, so code checking the C++ version under MSVC should check `_MSVC_LANG`.
- **Installing dependencies:** on Windows a dependency is installed straight into its store entry, without `DESTDIR`, because an install script that writes `$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}` would join two drive paths (`C:/stageC:/prefix`). A file an install rule puts outside the entry is reported after it is written.
- **Paths and UTF-8:** `mud.exe` embeds an application manifest enabling UTF-8 active code page and Windows long paths. Store folder names stay short (`<name>-<key16>`) to avoid the 260-character path limit.
- **Measured index status:** 171 of 193 indexed libraries build and link on Windows: 159 in the full corpus run [50779358931](https://github.com/flicksell/mudskipper/actions/runs/50779358931), and 12 more since (run [50818692680](https://github.com/flicksell/mudskipper/actions/runs/50818692680): `cryptopp`, `glad`, `hwloc`, `libsodium`, `libusb`, `lpeg`, `luafilesystem`, `luajit`, `openal-soft`, `opencv`, `pixman`, `proxy-libintl`). 13 are not built on Windows (below), and 9 fail ("Current Windows limits").

### Current Windows limits

- **Index entries that do not build on Windows yet** (each has a build for Visual C++ that the index does not use yet):
  - `tidy-html5`: in a `dev` build (Debug) its install names `<name>.dir/Debug/<name>.pdb`, a file only the Visual Studio generators write; fixed upstream after 5.8.0, in the 5.9 development series only. `--release` builds it.
  - `libepoxy`: builds with Meson, but its headers declare every function `dllimport` under MSVC unless the user defines `EPOXY_PUBLIC`, which its `.pc` file does not say, so nothing links its static library.
  - `cairo`, `glib`, `fontconfig`: Meson builds that support MSVC, not yet given a Windows recipe; `glib` needs `libffi`, which has no build for Visual C++ in the index, and `cairo` names `fontconfig`, which Windows does not need.
  - `libpq`: PostgreSQL builds with Meson on Windows, needs Perl and `winflexbison`, and installs `libpq.dll`; a recipe would have to build and copy its static libraries itself.
  - `tre`: its Visual Studio project needs its headers installed under `tre/`, which a `sources` list cannot place.
  - `check`: its CMake build always builds and installs `check.dll` beside the static library, and `mud` keeps dependencies static.
- **A `.pc` file's system libraries:** in the package `mud` writes from a `.pc` file, a `-l<name>` that the entry does not install is passed on as it is, which `link.exe` ignores (`/lopengl32`, LNK4044). No library that builds on Windows needs it yet; `libepoxy` and `cairo` will.
- **OpenSSL builds one file at a time:** `nmake` has no parallel build and OpenSSL's makefile compiles each object with its own `cl` call; its first build takes several minutes.
- **Shared library `[lib]` exports:** a `mud.toml` project with `[lib] type = "shared"` does not automatically export symbols on Windows (no `.lib` import library is generated unless you export symbols or configure `WINDOWS_EXPORT_ALL_SYMBOLS` in `build.cmake`).
- **`pybind11`** fails on every system: `mud` provides no Python development files.
- **`curl`** uses Windows' own TLS (Schannel), so it needs no OpenSSL; a project can still ask for OpenSSL with `options = { CURL_USE_OPENSSL = true, CURL_USE_SCHANNEL = false }`.
