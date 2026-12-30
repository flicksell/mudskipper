# Supported systems

What `mud` needs on each system, what it takes from the system instead of building it, and what is special there. For compiler versions, see [Supported compilers](compilers.md).

| | macOS | Linux | Windows |
|---|---|---|---|
| Processors | Apple Silicon, Intel | x86-64, arm64 | x86-64 |
| Compiler, unless `CC` and `CXX` are set | Apple Clang, from Xcode or the Command Line Tools | `cc` and `c++` on `PATH` | MSVC, from Visual Studio or its Build Tools |
| Also needed | git, curl | git, curl | git, curl |
| Per-user folder | `~/.mud` | `~/.mud` | `%LOCALAPPDATA%\mud` |

`mud` downloads its own CMake and Ninja on first use, and unpacks archives itself. `mud doctor` checks the machine. CI does not cover Windows on arm64.

## Install what is missing

| System | Command |
|---|---|
| macOS | `xcode-select --install` |
| Debian, Ubuntu | `sudo apt install build-essential git curl` |
| Fedora, RHEL, Rocky Linux, AlmaLinux | `sudo dnf install gcc-c++ git` |
| openSUSE | `sudo zypper install gcc-c++ make git curl tar gzip` |
| Arch | `sudo pacman -S base-devel git curl` |
| Alpine | `apk add build-base git curl cmake ninja-build` |
| NixOS, or Nix | `nix-shell -p gcc gnumake cmake ninja pkg-config zlib expat git curl` |
| Windows | `winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"` and `winget install Git.Git` |

A distribution that derives from one of these takes the same command. A container image that has a compiler, such as `gcc` or `silkeh/clang`, needs `git` and `curl` only. With `apt install --no-install-recommends`, as many images are built, add `ca-certificates`: without it nothing can be downloaded.

When a library needs a program or a package that is missing, the error gives the command for `apt`, `dnf`, `zypper`, `pacman` or `apk`.

## Libraries of the platform

These are part of the system and are never built by `mud`. An isolated build may use them:

| System | Packages, as `find_package` calls them |
|---|---|
| All | `Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, `Backtrace`, `Vulkan` |
| Linux and macOS | `UUID` |
| Linux | `X11`, `Wayland`, `ALSA`, `PulseAudio`, `PipeWire`, `EGL`, `GLX`, `udev`, `DBus1`, `xkbcommon` |
| macOS | `Curses`, `Cups`, `GLUT`, `OpenCL`, `BLAS`, `LAPACK`, and the frameworks of the SDK |

`Vulkan` is looked up with your whole environment, so that `VULKAN_SDK` works. A program that loads Vulkan while it runs needs no SDK to build: `mud add vulkan-headers volk`. The machine it runs on needs a loader and a driver:

| System | Loader and driver |
|---|---|
| Windows | Come with the graphics driver |
| Linux | On Debian and Ubuntu, `libvulkan1` and `mesa-vulkan-drivers`, or the driver of the card's maker |
| macOS | MoltenVK: `mud add moltenvk vulkan-loader` ([its notes](https://github.com/flicksell/mudskipper-index/blob/main/libraries/moltenvk/notes.md)), or the [Vulkan SDK](https://vulkan.lunarg.com). For Homebrew's, link the program with `-Wl,-rpath,/opt/homebrew/lib` |

Everything else that the system ships, such as zlib or curl in the macOS SDK, does not count as part of the platform. An isolated build takes those from the store when the project looks them up with `find_package` or pkg-config.

A project that finds such a library of the macOS SDK with `find_library`, or links it by name (`-lz`), gets the SDK's until you add the library. `mud` does not list it, and still calls the build isolated. `mud add zlib` moves it to the store like any other.

## Programs that a build runs

Code generators and other tools (`bison`, `flex`, `perl`, `python3`, `git`) come from the machine. An isolated build looks for them here:

- **macOS and Linux:** in `/usr/bin` and `/bin`. To use one from Homebrew, name its package in `from-machine` or its variable in `variables-from-machine`. The error tells you the line.
- **Windows:** in Visual Studio's folders, then on your `PATH`, without the folders of MSYS2 and Cygwin.

Some libraries of the index are built by programs you install yourself:

| Library | Needs |
|---|---|
| `openssl`, `libpq` | Perl. On Windows, Strawberry Perl: `winget install StrawberryPerl.StrawberryPerl` |
| `cairo`, `glib`, `libepoxy`, `pixman`; on macOS and Linux also `libsixel` | On macOS and Linux, Python 3.7 or newer as `python3`: when you have no Meson, or one that is too old, as on Debian 12 and RHEL 9, `mud` builds one for itself. On Windows, Meson: `pip install meson` |
| `fontconfig` | On macOS and Linux nothing: `mud` builds `gperf` for itself when you have none. On Windows, `gperf` and Meson |
| `libpq` on Windows | Meson |
| `ffmpeg` | `nasm` |
| `gmp` | `m4` |

## macOS

- An isolated build ignores Homebrew, MacPorts, `/usr/local` and frameworks outside the SDK.
- `/usr/bin/bison` is version 2.3. A project that needs a newer one has to name Homebrew's, as above.
- **Install with the script or with Homebrew, not from a browser.** `mud` is not notarised by Apple. macOS lets you run it when `curl` downloaded it, as both do, and blocks it when a browser did. [Troubleshooting](troubleshooting.md#macos-blocks-mud) says how to allow such a copy.

### Frameworks and Objective-C

In a project without CMake files, a framework is linked and an Objective-C or Objective-C++ file is added in [`build.cmake`](new-project.md#custom-cmake-buildcmake), here for a program called `viewer`:

```cmake
enable_language(OBJCXX)
target_sources(bin_viewer PRIVATE "${MUD_PROJECT_DIR}/src/window.mm")
target_link_libraries(bin_viewer PRIVATE "-framework Cocoa" "-framework Metal")
```

`mud` does not pick up `.m` and `.mm` files by itself. A project with its own CMake files uses both as it always did.

### After an update of Xcode or macOS

The next build notices a new compiler or SDK, says which, and builds the libraries again for it.

### Programs for an older macOS

A program built by `mud` runs on the macOS release you build it on and on newer ones, not on older ones: on macOS 27.2 it needs 27.0. To give it to people with an older Mac, name the oldest release in `mud.toml`:

```toml
[cmake]
options = { CMAKE_OSX_DEPLOYMENT_TARGET = "13.0" }
```

`mud` builds your code and every library for that release. In a project with its own CMake files, `mud` follows what they set. `MACOSX_DEPLOYMENT_TARGET` in the environment counts only for a project that is [not isolated](adopting.md#1-build-it-unchanged).

### Programs for Apple silicon and Intel

A project that sets `CMAKE_OSX_ARCHITECTURES` to `arm64;x86_64`, in its CMake files or under `[cmake] options`, gets libraries for both processors. A library that is built by its own script, such as `openssl` or `ffmpeg`, is built for your machine's processor alone, and `mud` refuses it in such a project.

## Linux

- Libraries that open windows or play sound need the system's development packages: [below](#packages-for-programs-with-windows).
- `drogon` needs the UUID library: `uuid-dev` on Debian and Ubuntu, `libuuid-devel` on Fedora.
- **Alpine and other musl systems:** the CMake and Ninja that `mud` downloads need glibc, so `mud` uses the system's own, from your `PATH`. Alpine's default `ninja` is samurai, which does not work here. `ninja-build` is Ninja itself, and `mud` finds it where that package puts it.
- **RHEL, Rocky Linux and AlmaLinux** keep some packages, such as `meson`, in a repository that is off by default. Turn it on with `sudo dnf install dnf-plugins-core` and `sudo dnf config-manager --set-enabled crb`.
- **NixOS:** `mud` uses the CMake and Ninja on your `PATH`, so run it in a `nix-shell` that has them. An existing CMake project builds there with the libraries of that shell. Libraries built with CMake work in isolated builds too. Those with a configure script or a Meson build do not, because the base tools are not in `/usr/bin` and `/bin`.

### Packages for programs with windows

What `glfw`, `sdl2` and `sdl3` need to open a window with X11 or Wayland:

| System | Command |
|---|---|
| Debian, Ubuntu | `sudo apt install xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev` |
| Fedora, RHEL, Rocky Linux, AlmaLinux | `sudo dnf install libX11-devel libXext-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel wayland-devel libxkbcommon-devel mesa-libGL-devel libglvnd-devel` |
| openSUSE | `sudo zypper install libX11-devel libXext-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel wayland-devel libxkbcommon-devel Mesa-libGL-devel libglvnd-devel` |
| Arch | `sudo pacman -S libx11 libxext libxrandr libxinerama libxcursor libxi wayland libxkbcommon mesa` |
| Alpine | `apk add libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev wayland-dev libxkbcommon-dev mesa-dev` |

## Windows

- `mud` finds Visual Studio by itself, so any terminal works. It uses the newest install with the C++ tools and the newest Windows SDK.
- In the `dev` profile libraries are optimised and built for the debug runtime, because MSVC cannot link code for the debug and the release runtime together. [Dev and release](new-project.md#dev-and-release) says what that costs.
- [`msvc-runtime`](manifest.md#build) chooses between the DLL runtime and the static one.
- `python` from the Microsoft Store's placeholder is skipped. `mud` uses the first other Python on `PATH`, or the one the `py` launcher starts.
- `commands` recipes run without a shell; there is no `sh` or `make`, and no `autotools` build.
- Keep the path of a project under 145 characters. When a path in the store becomes too long, set `MUD_HOME` to a short folder, such as `C:\mud`. See [A path is too long on Windows](troubleshooting.md#a-path-is-too-long-on-windows).

### Windows limits

- The index has libraries that do not build with Visual C++, such as `ffmpeg`, `gmp`, `ncurses` and `readline`. `mud` [leaves them out](cross-platform.md#libraries-that-exist-on-some-systems) there.
- The first build of OpenSSL takes several minutes, because `nmake` compiles one file at a time.
- MinGW-w64 builds projects when `CC` and `CXX` name it, with [limits](compilers.md#known-limits).

## Which libraries work where

CI builds the libraries of the index on Linux, macOS and Windows, each with a small program that uses it. The [library index](../index/libraries/) shows the result for each library and system.
