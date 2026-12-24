# Platform notes

`mud` runs on macOS (Apple Silicon and Intel), Linux (x86-64 and arm64), and Windows (x86-64; arm64 managed tool downloads supported). All three share the same `mud.toml` and `mud.lock` formats. For tested compiler versions, see [Compilers and platforms](compilers.md).

## Cross-platform platform packages (`OpenGL`, `Vulkan`, and tools)

In isolated builds, a small **system allowlist** of platform packages is never built by `mud` and comes from the host platform on all three operating systems: `Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, `Backtrace`, and `Vulkan` (plus `UUID` on Linux and macOS).

- **`OpenGL` and `Vulkan`:** `OpenGL` is found from the macOS SDK, Windows SDK, or Linux graphics drivers. `Vulkan` is searched with search restrictions lifted and your user environment visible (`VULKAN_SDK` included), in both projects and dependencies, because its loader comes from the graphics driver on Linux and the Vulkan SDK (MoltenVK on macOS) elsewhere. A dependency that looks Vulkan up may use any file of that SDK, and is built again when the SDK changes. If `vulkan-headers` is in the store, its headers come from the store; otherwise from the machine. `mud init` and `mud status` treat both `OpenGL` and `Vulkan` as platform packages, not `from-machine`.
- **Build tools (`find_program` and tool modules):** CMake modules that only locate programs (27 modules, including `Git`, `Perl`, `FLEX`, `BISON`, `Doxygen`, `Gettext`, `PkgConfig`, `SWIG`, `Java`, plus `CCache`/`sccache`, pinned `Python3`, and project Find modules that only call `find_program`) are treated as tools, not libraries. In a dependency build, optional lookups of extra tools (`Doxygen`, `LATEX`, `SWIG`, `Java`, `Gettext`) are always answered "not found" so store entries do not vary by machine; required lookups are answered so the build succeeds or prints an install command.

## macOS

Tested on Apple Silicon (`arm64`) and Intel (`x86_64`) with Apple Clang.

- **Store location:** `~/.mud` (override with `MUD_HOME`).
- **Compiler and SDK detection:** when `CC`/`CXX` are unset, `mud` locates `clang` and `clang++` via `xcrun --find` and reads the active SDK via `xcrun --show-sdk-path` and `xcrun --show-sdk-version`. Apple's `/usr/bin` shims are resolved to the real compiler under Xcode or Command Line Tools (`xcode-select --install`).
- **Profile key:** includes `macos_deployment_target` and `macos_sdk` version.
- **Isolation:** `/usr/local`, `/opt/homebrew`, `/opt/local`, and non-SDK frameworks (`/Library/Frameworks`, `~/Library/Frameworks`, `/opt/homebrew/Frameworks`) are ignored in isolated builds; `CMAKE_OSX_SYSROOT` pins compilation to the SDK.
- **System allowlist (macOS additions):** `Curses`, `Cups`, `GLUT`, `OpenCL`, `BLAS`, `LAPACK` (`Accelerate.framework`), and `UUID`.
- **Programs:** isolated builds search `/usr/bin` and `/bin` (the Xcode Command Line Tools' `bison` 2.3, `flex`, `gperf`, `git`, `perl`). A program from Homebrew (such as Bison 3 or Doxygen) is used in an isolated build only when listed under `[cmake] from-machine` or `variables-from-machine`.
- **`pkg-config`:** `mud` supplies a built-in `pkg-config` shim (`~/.mud/pkgconfig/bin/pkg-config`) that reads `.pc` files strictly from the store closure, never Homebrew.
- **Build types:** `dev` builds your project as `Debug` and dependencies as `RelWithDebInfo`; `--release` builds both as `Release`.
- **Measured index status:** **188 of 193** indexed libraries passed in the full 193-entry corpus sweep (run [50779358931](https://github.com/flicksell/mudskipper/actions/runs/50779358931)): `pybind11` fails (no Python dev headers), `jemalloc` does not find SDK `math.h`, `cairo` fails, `liburing` is Linux-only, and `pthreads4w` is Windows-only. (The index now holds 210 entries; the 17 entries added since were checked individually on PRs.)

## Linux

Tested on Ubuntu 24.04 x86-64 (GCC and Clang 19) and arm64 (GCC), plus Arch, Debian, and Alpine containers in the weekly compiler matrix.

- **Store location:** `~/.mud` (override with `MUD_HOME`).
- **Compiler detection:** uses `CC`/`CXX` when set, else `cc` and `c++` on `PATH`.
- **System allowlist (Linux additions):** `X11`, `Wayland`, `ALSA`, `PulseAudio`, `PipeWire`, `EGL`, `GLX`, `udev`, `DBus1`, `xkbcommon`, and `UUID`. Missing required packages print `apt`, `dnf`, or `pacman` install commands in `help`.
- **Libraries that open windows,** such as `sdl3` and `glfw`, are built against the headers of X11 and Wayland, which come from the distribution. Without them the build stops, for `sdl3` with `SDL could not find X11 or Wayland development libraries on your system` and for `glfw` with `Failed to find wayland-scanner`. On Debian and Ubuntu: `sudo apt install xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev`.
- **`UUID`**, which `drogon` requires, is `uuid-dev` on Debian and Ubuntu, `libuuid-devel` on Fedora and part of `util-linux-libs` on Arch.
- **`pkg-config`:** uses `/usr/bin/pkg-config` with `PKG_CONFIG_LIBDIR` restricted to the dependency closure plus `~/.mud/pkgconfig/system/` (symlinks only to allowlisted system `.pc` files and their transitive `Requires`). Where the machine has no `pkg-config`, `mud` gives your project its own once a library comes from the store.
- **Build types:** `dev` builds your project as `Debug` and dependencies as `RelWithDebInfo`; `--release` builds both as `Release`.
- **Known limits on Linux:**
  - Isolated builds use `PATH=/usr/bin:/bin:/usr/sbin:/sbin`, so distributions without base tools under `/usr/bin` and `/bin` (such as NixOS) are not supported yet.
  - Because distribution `-dev` packages share `/usr` with base libraries, a library using bare `find_library` or `check_include_file` can still see `/usr` packages (in top-50 corpus runs, minimal and loaded Ubuntu containers produced the exact same 42 of 50 pass rate).
- **Measured index status:** **191 of 193** indexed libraries passed on minimal Linux x86-64 in the 193-entry sweep (run [50779358931](https://github.com/flicksell/mudskipper/actions/runs/50779358931)): `pybind11` fails and `pthreads4w` is Windows-only. (210 entries in `registry/` today.)

## Windows

Tested on Windows Server 2022 and 2025 x86-64 with Visual Studio (MSVC) and Ninja.

- **Store location:** `%LOCALAPPDATA%\mud` (override with `MUD_HOME`).
- **Compiler detection:** when `CC`/`CXX` are unset, `mud` locates Visual Studio via `vswhere`, captures a clean environment from `vcvarsall.bat`, caches it in `%LOCALAPPDATA%\mud\toolchain\msvc-*.json`, and uses `cl.exe`. Both `cl` and `clang-cl` (and Clang's GNU-style driver targeting MSVC) are supported via `CC`/`CXX`. Install Visual Studio Build Tools with `winget install Microsoft.VisualStudio.2022.BuildTools` (C++ workload).
- **Python:** `mud` passes CMake the first `python.exe` or `python3.exe` on `PATH` (skipping Microsoft Store `WindowsApps` stubs) or the interpreter from `py -3`, and sets `PYTHONUTF8=1` in every Windows build environment so generator scripts read UTF-8 files cleanly.
- **`pkg-config`:** a project that looks libraries up with `pkg_check_modules` needs no `pkg-config` once its libraries come from `mud`: where `PATH` has no `pkg-config.exe` or `pkgconf.exe`, `mud` gives CMake its own, which reads the store's `.pc` files.
- **Programs on `PATH`:** in a project's own configure, `find_program` and tool modules search Visual Studio's environment (including Windows SDK tools `fxc`, `rc`, `mt`, `midl`) and then your `PATH`, skipping MSYS2 and Cygwin folders (including Git for Windows' `usr\bin` and `bin`). Libraries and headers are never searched on `PATH`. In a dependency build, `find_program` searches Visual Studio's folders only, and your `PATH` is consulted for required `find_package` tools and `commands` recipe `tools`. Missing tools report `winget` or `choco` install commands (`WinFlexBison.win_flex_bison`, `NASM.NASM`, `StrawberryPerl.StrawberryPerl`, `mlocati.GetText`, `Git.Git`).
- **Git and archives:** uses `git` on `PATH` (`winget install Git.Git`) and unpacks tar, zip and NuGet `.nupkg` archives itself, telling them apart by their content.
- **Build types and MSVC runtime (`/MD` vs `/MT`):** Debug (`/MDd`) and Release (`/MD`) runtimes cannot be mixed, so `dev` builds both project and dependencies as `Debug` and `--release` builds both as `Release`. Dependencies match your runtime: set `[build] msvc-runtime = "static"` in `mud.toml` for `/MT` (`/MTd` in `dev`), or let `mud` follow a wrapped project's choice read from `compile_commands.json` after configure (the choice is saved in `.mud/state.json`; mixed-runtime targets trigger a warning and build dependencies for the majority runtime).
- **`commands` recipes on Windows:** commands run in Visual Studio's captured environment with no shell and install directly into `{prefix}` (`{destdir}` is empty). Unix `sh`/`make` recipes need a `[windows]` table with a Windows recipe, a `sources` recipe, or `build = "cmake"`. In `registry/`:
  - `openssl`: runs `perl Configure VC-WIN64A ... no-shared no-asm no-makedepend` and `nmake` (needs Strawberry Perl on `PATH`: `winget install StrawberryPerl.StrawberryPerl`; `mud doctor` checks it; no NASM needed). Its `/MT /Zl` static libraries link with both `/MD` and `/MT` runtimes.
  - `luajit`, `libsodium`, `icu`: have Windows `[windows.commands]` recipes (`msvcbuild.bat` / `cl` via `cmd`, or MSBuild/Windows build); `lpeg`, `luafilesystem`, `libusb`, `proxy-libintl` use `[windows]` `sources` recipes; `hwloc` uses `[windows] build = "cmake"`.
  - `pixman`: uses its Meson recipe (`pip install meson`; Ninja comes with Visual Studio).
  - `curl`: uses Windows Schannel by default (`CURL_USE_SCHANNEL`), needing no OpenSSL unless you override it (`options = { CURL_USE_OPENSSL = true, CURL_USE_SCHANNEL = false }`).
- **Index entries restricted by `systems`:** 14 Unix-only entries are marked `systems = ["linux", "macos"]` (`ffmpeg`, `gmp`, `jemalloc`, `libev`, `libexif`, `libffi`, `libgcrypt`, `libgpg-error`, `libmagic`, `libsixel`, `libtermkey`, `libunistring`, `ncurses`, `readline`), 2 are Linux-only (`libevdev`, `liburing`), and 1 is Windows-only (`pthreads4w`). On unsupported systems, `mud` skips entries in `mud.toml` or reports which OS builds them.
- **Paths and UTF-8:** `mud.exe` carries an application manifest enabling UTF-8 active code page and long paths, store folders stay short (`<name>-<key16>`), and dependency builds fall back to `CMAKE_INTERMEDIATE_DIR_STRATEGY=SHORT` when CMake hits object-path length limits.
- **`__cplusplus`:** `mud` does not inject `/Zc:__cplusplus`; code checking the C++ standard under MSVC should read `_MSVC_LANG`.
- **Measured index status:** in the full 193-entry sweep ([notes/m2-windows.md](notes/m2-windows.md), runs [50779358931](https://github.com/flicksell/mudskipper/actions/runs/50779358931) and [50818692680](https://github.com/flicksell/mudskipper/actions/runs/50818692680)), **171 of 193** indexed libraries passed on Windows (13 skipped via `systems` then, 9 failing below). Of the 17 entries added since (now 210 total), `icu` gained a Windows recipe and `libmagic`, `libunistring`, `readline`, and `libevdev` are marked non-Windows.

### Current Windows limits

- **Entries from the 193-entry sweep that still fail on Windows** ([notes/m2-windows.md](notes/m2-windows.md)):
  - `tidy-html5`: `dev` (`Debug`) install references a Visual Studio-generator `.pdb` path; `--release` builds it.
  - `libepoxy`: Meson build declares functions `dllimport` unless `EPOXY_PUBLIC` is defined, which its `.pc` omits.
  - `cairo`, `glib`, `fontconfig`: Meson builds without Windows recipes yet (`glib` needs `libffi`; `cairo` asks for `fontconfig`).
  - `libpq`: PostgreSQL Meson build needs Perl + WinFlexBison and installs `libpq.dll`.
  - `tre`: needs headers installed under `tre/`, which `sources` cannot remap.
  - `check`: always installs `check.dll` alongside its static library.
  - `pybind11`: fails on all three platforms (no Python dev headers).
- **`.pc` system libraries:** generated packages from `.pc` files pass unknown `-l<name>` flags straight to `link.exe`, which ignores them (`LNK4044`); affects `libepoxy`/`cairo` once ported.
- **OpenSSL build speed:** `nmake` compiles one object at a time (about 5 minutes on first build; cached in the store afterwards).
- **Shared library `[lib]` exports:** a `mud.toml` project with `[lib] type = "shared"` does not export symbols automatically on Windows (export symbols explicitly or set `WINDOWS_EXPORT_ALL_SYMBOLS` in `build.cmake`).
- **MinGW-w64:** builds projects in the weekly compiler subset, but is not a full target yet (C runtime not in profile key, runtime DLLs not added to `PATH`, MSYS2 prefix not isolated as a platform root; see [Compilers and platforms](compilers.md#mingw-as-a-full-target-design-not-done)).
