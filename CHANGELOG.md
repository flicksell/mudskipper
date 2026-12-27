# Changelog

What changed for people who use `mud`, by version. The versions are [releases](https://github.com/flicksell/mudskipper/releases); until 1.0, a new second number may change what a project or a command means, and says so here.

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
- no building for another system on Windows, C++20 modules in a `mud.toml` project, CMake presets, or generators other than Ninja;
- no command to install or package a program;
- no sandbox: building a library runs its build scripts as your user;
- on NixOS isolated builds do not work, and on Alpine it needs the system's own CMake and Ninja.
