# Limits

`mud` is a preview. This page lists what it can't do yet, so that you know before you start. `mud.toml` may also still change before version 1.0; the [changelog](../CHANGELOG.md) tells you when it does.

## Your project

- **C++20 modules** aren't picked up in a project with a `mud.toml`. With some compilers you can [add them yourself](build-cmake.md#use-a-c20-module).
- **Packages and installers.** [`mud install`](ship.md) fills a folder, but `mud` doesn't make an archive, a `.deb`, a Mac app or an installer from it, and signs nothing. There is no command to uninstall: delete the folder, or the files listed in `.mud/build/release/install_manifest.txt`.
- **`mud install` leaves some files to you:** the licences of the libraries inside your program, and files that a shared library loads by itself, such as Qt's plug-ins. Libraries go into `lib`, never `lib64`.
- **Your folder names can be inside what you install:** where your code uses `__FILE__`, in debug builds, and in static libraries made by Visual C++.
- **Dev and release are the only two builds.** You can't define more. A sanitizer goes into [`build.cmake`](build-cmake.md). Like your `flags`, it is for your code only, not for your libraries.
- **No Visual Studio solution or Xcode project.** `mud` builds with Ninja. See [Set up your editor](editors.md) for what works.
- **CMake presets** are not used.
- **A CMake project can't be a member of a [workspace](workspaces.md).**
- **A library you write with `mud`** asks whoever [uses it from CMake](ship.md#a-library) for all its `[dependencies]`, even those that its headers don't need.

## Libraries

- **`mud` has nothing precompiled.** Libraries are compiled on your machine, once. That takes seconds for a small one and half an hour for the largest. You can [use compiled files](from-machine.md#compiled-files-from-a-vendor) that you have.
- **A library from your machine** is not checked against your compiler, and `mud.lock` doesn't hold its version. Libraries that `mud` builds [can't use it](from-machine.md#when-two-libraries-need-each-other), and neither can a `mud` library that others depend on.
- **You can't share compiled libraries** between machines or users. Each has its own, though a build server can [keep them between runs](continuous-integration.md#what-to-cache).
- **One version of each library** in a program. If two libraries need versions that don't go together, [you decide](dependencies.md#choose-a-version).
- **You can't set an upper limit** for a version, such as "below 13".
- **A library's optional features** are turned on with its [CMake options](library-settings.md). There is no common way to name them.
- **Old libraries stay on your disk** until you [delete them](how-it-works.md#free-space).
- **Files in Git LFS** are not downloaded. Use an archive that has them.
- **Python modules.** `mud` doesn't have the files for building them. In a CMake project you can take Python from your machine.

## Systems

- **Windows on ARM.** `mud` isn't tested there. You can build programs for it [from an x64 machine](cross-compile.md#windows-on-arm).
- **MinGW and NixOS** work in part: see [Compilers](compilers.md#special-cases) and [Supported systems](platforms.md#linux).
- **For another system**, such as Android, you need its toolchain file, and [a few libraries can't be built](cross-compile.md#libraries-that-cant-be-built-this-way).
- **Isolation has gaps.** [How it works](how-it-works.md#what-isolation-does-not-cover) lists them.

Is something missing here? [Tell us](https://github.com/flicksell/mudskipper/issues).
