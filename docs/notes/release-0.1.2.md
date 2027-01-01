`mud` is a build tool for C and C++ on Linux, macOS and Windows. You list your libraries in a short `mud.toml`, and `mud` downloads them, compiles them with your compiler and links them into your program. If you have a CMake project, `mud build` builds it as it is.

With this version a project needs a line of CMake far less often: tests with arguments, files for one system, assets, a program with windows and the version in your code are all said in `mud.toml`. It is still a preview: expect to find faults, and please report them.

## Install or upgrade

The same command does both. Linux and macOS:

```sh
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

Windows, in PowerShell:

```powershell
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

With Homebrew: `brew install flicksell/mud/mud`, later `brew upgrade mud`. With Scoop: `scoop bucket add mud https://github.com/flicksell/scoop-mud` and `scoop install mud`, later `scoop update mud`. Both have a new version within six hours of its release.

You need a C++ compiler and git; `mud doctor` says what is missing. New here: [Getting started](https://github.com/flicksell/mudskipper/blob/main/docs/getting-started.md).

The programs are not signed. An archive downloaded with a browser is held back by macOS until you run `xattr -d com.apple.quarantine mud`, and Windows may show "Windows protected your PC". The install scripts, Homebrew and Scoop do not run into either.

## What is new

In `mud.toml`, where a `build.cmake` was needed before:

- **What only one system needs.** `[lib.windows]`, `[build.macos]`, `[bin.linux]` and `[test.unix]` hold the files, definitions and system libraries of that system. `links = ["ws2_32"]` or `["-framework Cocoa"]` names libraries of the system ([how](https://github.com/flicksell/mudskipper/blob/main/docs/cross-platform.md#your-own-code)).
- **A program with windows.** `gui = true` in a `[[bin]]`: no console opens on Windows, and on macOS you get an application ([how](https://github.com/flicksell/mudskipper/blob/main/docs/manifest.md#a-program-with-windows)).
- **Files that your program opens.** `files = ["assets"]` in a `[[bin]]` puts them beside it after each build ([how](https://github.com/flicksell/mudskipper/blob/main/docs/new-project.md#files-your-program-opens)).
- **Tests with arguments, in a folder, or that are scripts:** `args`, `folder` and `script` in `[[test]]`. `main = "checks/*.cpp"` is a test for each file ([Tests](https://github.com/flicksell/mudskipper/blob/main/docs/new-project.md#tests)).
- **The version and the commit in your code.** `src/version.h.in` with `@PROJECT_VERSION@` and `@GIT_COMMIT@` in it is filled in ([how](https://github.com/flicksell/mudskipper/blob/main/docs/new-project.md#the-version-in-your-code)).
- **Files left out of a pattern** (`"!src/**/*_bench.cpp"`), **header folders for one part of a project** (`include`, `private-include`) and **compiler flags for your own code** (`flags` in `[build]`).
- **Objective-C, assembly and Windows resource files** are compiled like any source file.

`build.cmake` is still there for whatever `mud.toml` cannot say, so you do not get stuck ([`build.cmake`](https://github.com/flicksell/mudskipper/blob/main/docs/build-cmake.md)).

Libraries:

- **A library for some builds only.** `profiles = ["dev"]` keeps a profiler or a debug overlay out of `mud build --release`, and `systems = ["linux"]` keeps a library to one system ([how](https://github.com/flicksell/mudskipper/blob/main/docs/library-settings.md#only-in-dev-builds)).
- **A library that is already on your machine**, installed or as compiled files from a vendor, without a line of CMake: `openssl = { from-machine = true }`, or `path` with `libs`. It is the exception, and `mud` says at the end of each build which libraries it did not build itself ([how](https://github.com/flicksell/mudskipper/blob/main/docs/from-machine.md)).
- **Shared libraries, and building for another system, for more libraries:** those with a `sources` recipe, a configure script or a Meson build, such as `libusb` and `libffi`.

Commands:

- **`mud install --prefix <folder>`** puts your programs, or your library with its headers, a CMake package and a `.pc` file, where others can use them without `mud` ([how](https://github.com/flicksell/mudskipper/blob/main/docs/ship.md)).
- **From a CMake project to one without CMake files**, if you ever want to. `mud init --pure` writes a first `mud.pure.toml` from what CMake builds, `mud build --pure` builds from it, and `mud compare` lists what is different. Your CMake files go on working until you delete them ([how](https://github.com/flicksell/mudskipper/blob/main/docs/drop-cmake.md)).

## What is fixed

- **Windows: a dev build stopped with errors in a file of `mud`'s own** when the project had a header called `io.h` or `signal.h`.
- **Windows: `mud run` and `mud test` ended with "a DLL that was not found"** for a library taken from this machine, such as OpenSSL in `C:\Program Files`.
- **Windows: a larger project in a folder with a letter outside ASCII did not link** (`LNK1104`).
- **Windows: a second user with the same `MUD_HOME`** got a compiler that could compile nothing.
- **A new version of a vendor's SDK, unpacked over the last one, could go unnoticed** when its files were older than the last build.
- **`mud update` took the libraries that your libraries bring out of `mud.lock`**, and the next build chose their versions again. It keeps them now.
- **A library could be built with a header of the machine** after `mud`'s folder was moved. The folder can be moved now.
- **Behind a proxy that replaces certificates**, downloads failed on Windows though the browser worked, and elsewhere the error did not say what to set. A private archive is fetched with the login in `~/.netrc`.
- **macOS: a debug build with `moltenvk` stopped at the first call of Vulkan.** A project that has it in `mud.lock` needs `mud update moltenvk`.
- **A damaged cache or store** was taken for whole in some cases. It is made again now.
- **Moving a library to `mud` in an existing CMake project**, most of all on Windows with vcpkg: what a static library needs is linked with it, the headers of the library that moved are used, and OpenSSL moves when vcpkg provides it.
- **`mud search http` listed the whole index.**
- **Many errors say what to do now**: a server that refuses, a disk that lets no program run, libraries that belong to another user, a link that fails after `mud remove`, a test without a `main`.

## What behaves differently

- **Every library is built once more.** After the upgrade, the first `dev` and the first `release` build of each project say so in one line. `mud.lock` stays as it is. An existing build folder is also configured once more.
- **A `mud.toml` with one of the new keys is refused by 0.1.1 and older.** Everyone who builds the project needs this version.
- **`#include <x.h>` no longer looks in your `src/`**, except with Visual C++ and `clang-cl`, so a `src/signal.h` does not take the place of the system's. A project that writes `<...>` for its own headers builds as before, and a warning names the first such line ([What `#include` finds](https://github.com/flicksell/mudskipper/blob/main/docs/manifest.md#what-include-finds)).
- **Windows: your own code is compiled with `/utf-8` and `/Zc:__cplusplus`, and without warnings about `fopen` and `strcpy`.** The [reference](https://github.com/flicksell/mudskipper/blob/main/docs/manifest.md#build) says how to undo each.
- **Windows: the libraries of a debug build are optimised**, as they were on Linux and macOS. The first debug build takes longer, and the program runs much faster.
- **Linux and macOS: the checks inside libraries (`assert`) are on in a debug build**, as they are in your own code and on Windows.
- **`debug-dependencies = true` builds libraries without optimisation** on Linux and macOS too, so that a debugger goes through them line by line.

## What does not work

- Libraries are built from source, so the first build takes as long as compiling them: seconds for fmt, half an hour for Qt. There is one version of each in a build.
- `mud init --pure` has been tried on small projects. A large one will need its `build.pure.cmake`, and work by hand.
- An application on macOS gets the identifier `local.<name>`; your own takes one line in `build.cmake`.
- `mud install` copies files. It makes no installer or package, and has no uninstall.
- When you build for another system, libraries with a build system all their own, such as `openssl` and `ffmpeg`, are refused.
- There is no `mud` for Windows on ARM.
- On NixOS, libraries with a configure script or a Meson build do not work in isolated builds.
- `mud` never deletes old builds of libraries: `mud doctor` shows how much they take.

[Limits](https://github.com/flicksell/mudskipper/blob/main/docs/limits.md) has the whole list, and the [changelog](https://github.com/flicksell/mudskipper/blob/main/CHANGELOG.md) every change.

## Report a problem

Open an [issue](https://github.com/flicksell/mudskipper/issues/new/choose). The most useful one is a small project that you could not describe in `mud.toml`, or a CMake project that builds with CMake and not with `mud build`. Report a vulnerability in private, as [SECURITY.md](https://github.com/flicksell/mudskipper/blob/main/SECURITY.md) says.

`mud` is under the MIT licence. Each archive has it, with the licences of the code compiled in.
