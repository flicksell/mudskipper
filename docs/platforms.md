# Platform notes

`mud` is tested in CI on macOS (Apple Silicon and Intel), Linux (Ubuntu x86-64 and arm64), and Windows (x86-64). All three share the same `mud.toml` and `mud.lock` formats, with platform differences described below. Which compilers a project can be built with on each, in which versions, is in [Compilers and platforms](compilers.md).

## macOS

Tested on Apple Silicon (`arm64`) and Intel (`x86_64`) with Apple Clang.

- **Store location:** `~/.mud` (override with `MUD_HOME`).
- **Compiler and SDK detection:** if `CC`/`CXX` are unset, `mud` locates `clang` and `clang++` via `xcrun --find` and records the active SDK path and version via `xcrun --show-sdk-path` and `xcrun --show-sdk-version`. If `CC` or `CXX` points to Apple's `/usr/bin` shims, `mud` resolves them to the real compiler under Xcode or Command Line Tools. Install tools with `xcode-select --install`.
- **Profile key:** includes both `macos_deployment_target` and `macos_sdk` version, because Apple's SDK ships system libraries and headers.
- **Isolation:** `/usr/local`, `/opt/homebrew`, `/opt/local`, and non-SDK frameworks (`/Library/Frameworks`, `~/Library/Frameworks`, `/opt/homebrew/Frameworks`) are ignored during builds. `CMAKE_OSX_SYSROOT` pins compilation to the SDK.
- **System allowlist (macOS-specific):** `Curses`, `Cups`, `GLUT`, `OpenCL`, `BLAS`, `LAPACK` (SDK frameworks such as `Accelerate.framework`), in addition to the cross-platform allowlist (`Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, `Backtrace`).
- **`pkg-config`:** because Homebrew's `pkg-config` is outside the build `PATH`, `mud` supplies its own built-in `pkg-config` shim (`~/.mud/pkgconfig/bin/pkg-config`) that reads `.pc` files strictly from the store closure.
- **Build types:** `dev` builds your project as `Debug` and dependencies as `RelWithDebInfo`. `--release` builds both as `Release`.
- **Measured index status:** 143 of 144 indexed libraries build and link on macOS (only `pybind11` fails because `mud` has no Python development headers package).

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
- **Measured index status:** 141 of 144 indexed libraries build and link on minimal Linux x86-64 (`pybind11`, `assimp`, and `sfml` currently fail on minimal Linux).

## Windows

Tested on Windows x86-64 with Visual Studio (MSVC) and Ninja. `arm64` managed tool downloads are supported as well.

- **Store location:** `%LOCALAPPDATA%\mud` (override with `MUD_HOME`).
- **Compiler detection:** if `CC`/`CXX` are unset, `mud` locates Visual Studio via `vswhere`, captures a clean environment from `vcvarsall.bat`, caches it in `%LOCALAPPDATA%\mud\toolchain\msvc-*.json`, and uses `cl.exe`. Both MSVC (`cl`) and `clang-cl` are supported (set `CC` and `CXX` to use `clang-cl`). Install tools with `winget install Microsoft.VisualStudio.2022.BuildTools` (with the C++ workload).
- **Git and tar:** `mud` uses `git` on `PATH` (`winget install Git.Git`) for git dependencies and `%SystemRoot%\System32\tar.exe` (Windows `bsdtar`) for `.tar.*` archives (`.zip` archives are unpacked in-process).
- **Build types and MSVC runtime:** because Debug (`/MDd`) and Release (`/MD`) MSVC runtimes cannot be linked together, `dev` builds both your project and its dependencies as `Debug` (`MDd`), and `--release` builds both as `Release` (`MD`).
- **C++20 modules and `__cplusplus`:** `mud` leaves `CMAKE_CXX_SCAN_FOR_MODULES` enabled with MSVC (which scans with `cl` directly). `mud` does not inject `/Zc:__cplusplus`, so code checking the C++ version under MSVC should check `_MSVC_LANG`.
- **Paths and UTF-8:** `mud.exe` embeds an application manifest enabling UTF-8 active code page and Windows long paths. Store folder names stay short (`<name>-<key16>`) to avoid the 260-character path limit.
- **Measured index status:** 121 of 144 indexed libraries build and link on Windows (119 of 144 pass unchanged on all three operating systems).

### Current Windows limits

- **No `commands` recipes:** libraries built with `build = "commands"` (such as `configure` and `make` builds) are refused on Windows (`is built with commands, which Windows does not support yet`). This excludes 14 of the 144 indexed entries: `openssl`, `libsodium`, `ncurses`, `check`, `hwloc`, `libexif`, `libgpg-error`, `libsixel`, `lpeg`, `luafilesystem`, `luajit`, `tre`, plus `curl` and `cpr` (which depend on `openssl` by default; `curl` works on Windows if overridden with `options = { CURL_USE_OPENSSL = false, CURL_USE_SCHANNEL = true }`).
- **No per-platform index settings for CMake entries yet:** a few indexed CMake libraries pass GCC flags or omit Windows system libraries in their single cross-platform index entry (`trantor`, `drogon`, `enet`). You can override them in `[dependencies]` or `[overrides]` on Windows.
- **Install scripts that concatenate `DESTDIR` and `CMAKE_INSTALL_PREFIX`:** `mud` stages installs with `DESTDIR`. CMake's built-in `install()` handles Windows drive letters properly, but a library with a custom `install(CODE ...)` writing `"$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}"` produces an invalid path like `C:/stageC:/prefix` (this currently breaks `catch2` on Windows).
- **Shared library `[lib]` exports:** a `mud.toml` project with `[lib] type = "shared"` does not automatically export symbols on Windows (no `.lib` import library is generated unless you export symbols or configure `WINDOWS_EXPORT_ALL_SYMBOLS` in `build.cmake`).
- **Backslashes in `find_package` arguments:** inside a project using a CMake policy older than `CMP0219`, passing a Windows backslash path directly to `find_package` (such as `PATHS $ENV{SOME_SDK}`) can fail inside `mud`'s macro dependency provider with an invalid escape error. Convert paths to forward slashes (`file(TO_CMAKE_PATH ...)`) before calling `find_package`.
- **Non-ASCII archive entry names:** `System32\tar.exe` reads tar header names using the system code page rather than UTF-8, so non-ASCII filenames inside a `.tar.*` archive may unpack under mangled names.
- **Library-specific MSVC issues in the current corpus:** `openal-soft` (MSVC 19.52 ranges error), `tidy-html5` (Visual Studio generator `.pdb` install path under Ninja), `bullet3` (installs multiple `*_Debug.lib` with no CMake targets or `.pc` file), `opencv` (config script checks MSVC versions up to 19.4x), and `pybind11` (missing Python development headers).
