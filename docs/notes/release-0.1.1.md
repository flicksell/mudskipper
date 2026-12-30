`mud` is a build and package tool for C and C++ on Linux, macOS and Windows. You name a library, and `mud` fetches its source, builds it with your compiler and has it ready to include. It runs CMake, so it also builds the CMake project you already have, with no file changed.

This version fixes faults that a user of 0.1.0 can run into, and adds building for another system and shared libraries. It is still a preview: expect to find more faults, and please report them.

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

You need a C++ compiler and git; `mud doctor` says what is missing. New here: [Getting started](https://github.com/flicksell/mudskipper/blob/main/docs/getting-started.md), or `mud build` in the folder of your `CMakeLists.txt`.

The programs are not signed. An archive downloaded with a browser is held back by macOS until you run `xattr -d com.apple.quarantine mud`, and Windows may show "Windows protected your PC". The install scripts, Homebrew and Scoop do not run into either.

## What is fixed

- **Windows: `mud` ended without a word** when the name of the user or of a folder had a letter outside ASCII, such as `José`.
- **Windows: a failed `assert`, or an exception that nothing catches, stopped `mud test` and `mud run`** at a window that waited for an answer. The test now fails, and both say what ended the program.
- **Windows: a build went on for minutes when another program held one of its files**, such as a virus scanner. It now ends at once and names the file.
- **Alpine and NixOS: nothing could be built** until `MUD_CMAKE` and `MUD_NINJA` were set. `mud` now uses the system's CMake and Ninja where those it downloads cannot run.
- **A build that was interrupted could leave a wrong result.** After Ctrl-C, a killed `mud`, a full disk, a clock that was set back or files that were deleted from `mud`'s folder, the next run now goes on from there, and makes again what was damaged.
- **A version under `[overrides]` was not always the one that was built**, among others in a workspace and when `mud.lock` had a higher one. A pinned version such as `1.1.1w` could be lost when the index no longer had it.
- **Linux: another compiler put first on `PATH` was not used** by a project that had been built before, which still said that all was built. The next build now uses it.
- **macOS: a program for an older macOS, or for both processors, got libraries for this Mac only.** They are now built for the deployment target and the architectures that the project sets.
- **macOS: an isolated CMake project could get the header of the SDK's zlib** with the library of `mud`'s, of another version.
- **An updated compiler or SDK was not noticed** by the next build. It is now, and the build says why it builds the libraries again.
- **An existing CMake project could stop building after `mud add` moved a library**, or build with the header of the machine's copy. The store's headers now come first, and what has to move together moves in one `mud add`.
- **Windows: Ctrl-C did not end a build** while a step paid no heed to it.
- **A download from a server that sends nothing more** waited for ever. It now ends after a minute, with what to do.
- **A program that crashed under `mud run` ended without a word.** `mud` now says what ended it.
- **A zip archive with a symbolic link in it was refused**, and GitHub's archives of many repositories have one.
- **Windows: a project in a folder with `&` or `^` in its name**, such as `R&D`, did not link.
- **A home folder with a space in its path** could have libraries refused for a folder of the name up to the space (`ann lee` beside `ann`).
- **Windows: a file in use or a path that is too long** gave an error of CMake or the linker. `mud` now names the file, or says how long the path is and how long it may be.
- **A merge conflict in `mud.lock`** was reported as a mistake in the file, with the advice to delete it, which moves every library to its newest version. The error now says how to resolve it and keep the pins.
- **macOS: when Apple's developer tools were installed and did not answer**, for example after a system update, errors and `mud doctor` did not say so.
- **Large CMake projects waited for `mud`** after an edit of a `CMakeLists.txt`: up to 25 seconds in ITK on Windows, now about one.
- **`mud add` of several libraries added none** when one of them was in `mud.toml` already. It now adds the others, and says which stays.
- **An isolated build that needs Python's development files** said that the machine does not have them, also when it did. It now says what to add to `mud.toml`.
- **Install advice was missing or wrong on some Linux distributions.** Errors and `mud doctor` now give the command for openSUSE and Alpine too.

## What is new

- **Building for another system** with a CMake toolchain file: Android, WebAssembly, Linux on arm64 and, from Windows on x64, Windows on ARM. `mud` builds the libraries for it too, and builds for this machine the programs that the build itself runs, such as a code generator. Name the file as `toolchain` under `[cmake]`, or give it once with `mud build --toolchain <file>` ([how](https://github.com/flicksell/mudskipper/blob/main/docs/cross-platform.md#build-for-another-system)).
- **Shared libraries.** `options = { BUILD_SHARED_LIBS = true }` on a library builds it as a `.so`, `.dylib` or `.dll`, and your program finds it when it starts ([how](https://github.com/flicksell/mudskipper/blob/main/docs/dependencies.md#use-a-shared-library)).
- **A library that a CMake project patches** when it fetches it (`PATCH_COMMAND`, or CPM's `PATCHES`) is built patched.
- **A command that installs what is missing** for [each Linux distribution](https://github.com/flicksell/mudskipper/blob/main/docs/platforms.md#install-what-is-missing).

## What behaves differently

- **Every library is built once more.** After the upgrade, the first `dev` and the first `release` build of each project say so in one line, and build what is not in the store yet. `mud.lock` stays as it is. The old builds stay in the store until you [delete them](https://github.com/flicksell/mudskipper/blob/main/docs/how-it-works.md#free-space).
- **`mud update` stops before a release that may break your code**, such as fmt 12 after fmt 11, and prints the command that takes it. 0.1.0 took the newest version there was.
- **A version in `mud.toml` no longer means one beyond such a release**: `"1.4"` is never met by 2.0. When two libraries, or you and a library, ask for versions on both sides of one, the build stops and says who asks for what. A `mud.lock` that pins a version keeps it.
- **`mud` keeps up with the library index as it grows.** From this version on, `mud` passes over what a newer index says that it does not know, and says once when it has to be updated to read the index. 0.1.0 does neither: when the index next gains such a line, 0.1.0 keeps working with the libraries and versions it has, gets no new ones, and warns at each `mud add` and `mud update`. Upgrade to 0.1.1.
- **A version under `[overrides]` is used as it stands**, also when `mud.lock` has a higher one. If a project had such a line without effect, its next build changes the version of that library, and `mud.lock` with it.
- **On macOS, the libraries of a project that sets a deployment target or architectures** are built once more, for those.
- **A library of which only pre-releases are left** is an error until your `mud.toml` names one of them. The newest used to be taken unasked.
- **`BUILD_SHARED_LIBS = true` on a library** now gives a shared library. It used to build a static one, or end in an error.

## What does not work

- Libraries are built from source, so the first build takes as long as compiling them: seconds for fmt, half an hour for Qt. There is one version of each in a build.
- When you build for another system, libraries with a build system of their own, such as `openssl` and `ffmpeg`, are refused.
- There is no `mud` for Windows on ARM, and no command to install or package your program.
- On NixOS, libraries with a configure script or a Meson build do not work in isolated builds.
- `mud` knows a release that may break your code by its number alone.
- `mud` never deletes old builds of libraries: `mud doctor` shows how much they take.
- Libraries have no debug information unless you ask for it with `debug-dependencies = true` under `[build]`.

[Limits](https://github.com/flicksell/mudskipper/blob/main/docs/limits.md) has the whole list, and the [changelog](https://github.com/flicksell/mudskipper/blob/main/CHANGELOG.md) every change.

## Report a problem

Open an [issue](https://github.com/flicksell/mudskipper/issues/new/choose). The most useful one is a CMake project that builds with CMake and not with `mud build`. Report a vulnerability in private, as [SECURITY.md](https://github.com/flicksell/mudskipper/blob/main/SECURITY.md) says.

`mud` is under the MIT licence. Each archive has it, with the licences of the code compiled in.
