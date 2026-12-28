# Changelog

What changed for people who use `mud`, by version. The versions are [releases](https://github.com/flicksell/mudskipper/releases); until 1.0, a new second number may change what a project or a command means, and says so here.

## Unreleased

- **Building for another system** with a CMake toolchain file, on Linux and macOS: every library is built with the file that `[cmake] toolchain` names, and kept apart from builds for other systems ([Cross-platform settings](docs/cross-platform.md#build-for-another-system)).
- `[cmake] toolchain` works in a project without a `CMakeLists.txt` too. A toolchain file that sets another compiler was refused; the libraries are now built with that compiler.
- `mud add fmt nlohmann-json` adds `nlohmann-json` when `fmt` is in `mud.toml` already, and says that `fmt` stays and at which version. It used to stop and add neither. When all are there already, it says so, changes nothing and succeeds.
- `mud add fmt@11.2.0`, when another version of `fmt` is there, now says all that has to be done: change the version in `mud.toml`, then run `mud update fmt@11.2.0`. With the first alone, `mud.lock` kept the higher version.
- `mud add ZLIB`, with a name as `find_package` writes it, says that the library is called `zlib`.
- `fmt = 12` in `mud.toml` is still an error, and says that a version is written in quotes.
- The documentation says how long the path of a project can be on Windows: under 145 characters, also where Windows is set to allow longer ones.
- An isolated build that does not find Python's development files says to add `from-machine = ["Python"]`. It used to say that the machine does not have them, also when it did.
- `mud clean` says so when there is nothing to remove.

## 0.1.0

The first version, a preview.

What it does:

- **New projects.** `mud new`, `mud build`, `mud run` and `mud test` build a C or C++ project from a short `mud.toml`. `mud` runs CMake and Ninja and brings both.
- **Libraries by name.** `mud add fmt` takes a library from an [index](https://github.com/flicksell/mudskipper-index) of 381, pins its commit in `mud.lock`, builds it from source with your compiler and keeps it for all your projects. Libraries also come from git, an archive or a folder.
- **Existing CMake projects.** `mud build` builds one with no file changed. `mud add` moves one library at a time from the machine to `mud`, and `mud remove` moves it back.
- **Isolated builds.** A project built from `mud.toml` takes no library from the machine, and every build says at its end whether it did.
- **Workspaces**, tests, continuous integration, and completions for bash, zsh, fish and PowerShell.
- Linux (x86-64, arm64), macOS (Apple Silicon, Intel) and Windows (x86-64), with GCC, Clang, Apple Clang and MSVC.

What it does not do, in short ([Limits](docs/limits.md) has all of it):

- no prebuilt libraries, and no shared ones: each is built from source once, as a static library;
- one version of a library in a build, and no upper limits on versions. `mud update` takes the newest version, also across a major release, and says so;
- no cross-compilation, C++20 modules in a `mud.toml` project, CMake presets, or generators other than Ninja;
- no command to install or package a program;
- no sandbox: building a library runs its build scripts as your user;
- on NixOS isolated builds do not work, and on Alpine it needs the system's own CMake and Ninja.
