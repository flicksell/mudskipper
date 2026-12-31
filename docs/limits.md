# Limits

What `mud` does not do. Where another page says more, it is linked.

## Libraries

- **No prebuilt binaries from `mud`.** Every library of the index is built from source on your machine, once for each compiler and set of options. You can link [files you have](dependencies.md#prebuilt-files).
- **A library from your machine is yours alone.** `mud` can [use one that is installed or prebuilt](dependencies.md#a-library-that-is-already-on-your-machine), but builds no other library against it, does not pin its version, and does not check that it fits your compiler. A `mud` library that others depend on cannot have one, but for libraries of the system by name, such as `ws2_32`.
- **Libraries are static unless you ask.** [Asking for a shared one](dependencies.md#use-a-shared-library) works for libraries with a CMake build of their own or a `sources` recipe and, on Linux and macOS, for those with an `autotools` or `meson` recipe. Libraries with a `commands` recipe and `mud` libraries are static only.
- **No debug information in libraries**, so a debugger does not step into them, unless you [ask for it](new-project.md#dev-and-release). That is for all libraries at once, and they are then not optimised.
- **A library's own flags stay.** One whose CMake files give its targets `/Od` in a debug build is not optimised in the `dev` profile on Windows.
- **One version of a library in a build.** All parts of a project use the same one.
- **Not every version is in the index.** `mud info <name>` lists those of a library. For another, give its [git tag](dependencies.md#add-a-library-from-somewhere-else).
- **Breaking releases are told by their numbers.** `mud update` [stops before one](dependencies.md#breaking-releases), but a release that breaks code without saying so in its version is taken like any other.
- **A build does not mix versions across a breaking release.** When two libraries ask for fmt 11 and fmt 12, the build stops until [you decide](dependencies.md#which-version-you-get).
- **No upper version limits.** `"12.2.1"` means that version, or a higher one when another library needs it; ranges such as `<13` do not exist. `[overrides]` settles the version of a library that others bring.
- **No optional features of a library as such.** Use its CMake [`options`](dependencies.md#change-how-a-library-is-built).
- **No dependency for one system only.** Settings can differ by system; the list of libraries that `mud` builds cannot. The index leaves out [libraries that a system cannot build](cross-platform.md#libraries-that-exist-on-some-systems).
- **Git LFS files are not fetched.** The build gets the short pointer files. Use an archive that holds the real ones.
- **No Python development files.** Libraries that need them, such as `pybind11`, cannot come from the store.

## Compilers and systems

- **Building for another system** needs a [CMake toolchain file](cross-platform.md#build-for-another-system). A Mac program [for both processors](platforms.md#programs-for-apple-silicon-and-intel) needs none. Libraries with a build system all their own, such as `openssl` and `ffmpeg`, are refused; those with a configure script made by autoconf, or with a Meson build, are not. A program that your project [builds and then runs](cross-platform.md#programs-your-build-runs) while it is built is built for this machine too, and for that every library of the project is; one that runs while CMake configures is not.
- **C and C++ only.** Other sources, such as Objective-C or assembly, are added in `build.cmake`.
- **No C++20 modules in a `mud.toml` project.** Module files are not picked up, and scanning for modules is off.
- **Two profiles, `dev` and `release`.** `[profile.*]` tables do not exist. A library can be [in one of them only](dependencies.md#only-in-dev-builds).
- **Flags reach your code, not your libraries.** A sanitizer set in `build.cmake` does not apply to them.
- **MinGW and NixOS** work in part: see [Supported compilers](compilers.md#known-limits) and [Supported systems](platforms.md#linux).

## Projects

- **`build.cmake` runs last.** It can do what CMake can, but for [three things](new-project.md#what-buildcmake-can-do) that are settled before it.
- **Ninja only.** `mud` generates no Visual Studio solution, Xcode project or makefile, and does not build CMake projects that need one.
- **No packages and no installers.** [`mud install`](new-project.md#install-what-you-built) fills a folder; it makes no archive, `.deb`, app bundle or installer, signs nothing, and has no way to uninstall.
- **Not all that a program needs is installed.** Assets need an `install()` in `build.cmake`. [Libraries of the machine](dependencies.md#a-library-that-is-already-on-your-machine), which `mud install` names, the licences of the libraries inside a program, and the files that a shared library looks for beside itself, such as Qt's plug-ins, are not copied.
- **An installed library links all of its `[dependencies]` for its users**, also those that its headers do not use. Libraries go into `lib`, never `lib64`.
- **A path of your machine can be inside what is installed**: where your code uses `__FILE__`, in the debug information of `--profile dev`, and in every static library that Visual C++ makes.
- **No CMake presets.** `mud` does not apply the configure presets of a CMake project.
- **Workspaces take `mud.toml` packages only.** A project with its own `CMakeLists.txt` cannot be a member.

## Isolation

- **Hermetic for libraries only.** The compiler, the platform's libraries and the programs a build runs come from the machine.
- **Not a sandbox.** Building a library runs its build scripts as your user.
- **On Linux, packages in `/usr` can be found** by a library that searches there without `find_package`.
- **On macOS, the SDK's own zlib, sqlite or curl can be found** [in the same way](platforms.md#libraries-of-the-platform).
- **The store is not for sharing.** It belongs to the user and the machine that built it: each user needs a folder of their own.

[How it works](how-it-works.md#what-isolation-does-not-cover) explains these.

## Disk space

- **The store only grows.** `mud` does not delete old builds. You can [delete them](how-it-works.md#free-space) at any time. A new version of `mud` may build every library once more, beside the old builds.
