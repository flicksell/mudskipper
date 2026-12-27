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

| System | Compiler | git |
|---|---|---|
| macOS | `xcode-select --install` | the same |
| Debian, Ubuntu | `sudo apt install build-essential` | `sudo apt install git` |
| Fedora | `sudo dnf install gcc-c++` | `sudo dnf install git` |
| Arch | `sudo pacman -S base-devel` | `sudo pacman -S git` |
| Windows | `winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"` | `winget install Git.Git` |

## Libraries of the platform

These are part of the system and are never built by `mud`. An isolated build may use them:

| System | Packages, as `find_package` calls them |
|---|---|
| All | `Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, `Backtrace`, `Vulkan` |
| Linux and macOS | `UUID` |
| Linux | `X11`, `Wayland`, `ALSA`, `PulseAudio`, `PipeWire`, `EGL`, `GLX`, `udev`, `DBus1`, `xkbcommon` |
| macOS | `Curses`, `Cups`, `GLUT`, `OpenCL`, `BLAS`, `LAPACK`, and the frameworks of the SDK |

`Vulkan` is looked up with your whole environment, so that `VULKAN_SDK` works.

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
| `cairo`, `glib`, `libepoxy`, `pixman`; on macOS and Linux also `libsixel`; on Windows also `fontconfig` and `libpq` | Meson, from your package manager or with `pip install meson` |
| `fontconfig` | `gperf` |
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

- Libraries that open windows or play sound need the system's development packages. On Debian and Ubuntu: `sudo apt install xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev`. When a required package is missing, the error gives the command for `apt`, `dnf` or `pacman`.
- `drogon` needs the UUID library: `uuid-dev` on Debian and Ubuntu, `libuuid-devel` on Fedora.
- **Alpine and other musl systems:** the CMake and Ninja that `mud` downloads need glibc. Set `MUD_CMAKE` and `MUD_NINJA` to the system's own. Alpine's default `ninja` is samurai, which does not work here; install `ninja-is-really-ninja`.
- **NixOS:** isolated builds do not work, because the base tools are not in `/usr/bin` and `/bin`.

## Windows

- `mud` finds Visual Studio by itself, so any terminal works. It uses the newest install with the C++ tools and the newest Windows SDK.
- Libraries are built without optimisation and for the debug runtime in the `dev` profile, because MSVC cannot link debug and release code together.
- [`msvc-runtime`](manifest.md#build) chooses between the DLL runtime and the static one.
- `python` from the Microsoft Store's placeholder is skipped. `mud` uses the first other Python on `PATH`, or the one the `py` launcher starts.
- `commands` recipes run without a shell; there is no `sh` or `make`, and no `autotools` build.
- When a path becomes too long, set `MUD_HOME` to a short one, such as `C:\mud`.

### Windows limits

- The index has libraries that do not build with Visual C++, such as `ffmpeg`, `gmp`, `ncurses` and `readline`. `mud` [leaves them out](cross-platform.md#libraries-that-exist-on-some-systems) there.
- The first build of OpenSSL takes several minutes, because `nmake` compiles one file at a time.
- MinGW-w64 builds projects, with [limits](compilers.md#known-limits).

## Which libraries work where

CI builds the libraries of the index on Linux, macOS and Windows, each with a small program that uses it. The [library index](../index/libraries/) shows the result for each library and system.
