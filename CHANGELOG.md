# Changelog

What changed for people who use `mud`, by version. The versions are [releases](https://github.com/flicksell/mudskipper/releases); until 1.0, a new second number may change what a project or a command means, and says so here.

## Unreleased

- **`mud update` stops before a release that may break your code**, such as fmt 12 after fmt 11, and prints the command that takes it. 0.1.0 took the newest version there was. `mud add` does the same for a library that the project has already ([Breaking releases](docs/dependencies.md#breaking-releases)).
- A version in `mud.toml` no longer means one beyond such a release: `"1.4"` is never met by 2.0. When two libraries, or you and a library, ask for versions on both sides of one, the build stops and says who asks for what. A `mud.lock` that pins a version keeps it.
- **Shared libraries.** `options = { BUILD_SHARED_LIBS = true }` on a library builds it as a `.so`, `.dylib` or `.dll`, and the program that uses it starts from `mud run`, from tests and by hand ([Use a shared library](docs/dependencies.md#use-a-shared-library)). For libraries with a CMake build of their own.
- **Building for another system** with a CMake toolchain file, on Linux, macOS and Windows: every library is built with the file that `[cmake] toolchain` names, and kept apart from builds for other systems ([Cross-platform settings](docs/cross-platform.md#build-for-another-system)). Among them Android, WebAssembly and, from Windows on x64, Windows on ARM.
- `mud build --toolchain <file>`, and the same for `run` and `test`, builds for another system without a change to `mud.toml`, in a folder of its own.
- A library that runs a program while it is built for another system gets one that is built for this machine.
- So does a project that runs its own programs while it is built, such as a code generator or a shader compiler: `mud` builds those for this machine as well, and the project needs no change ([Programs your build runs](docs/cross-platform.md#programs-your-build-runs)).
- `[cmake] toolchain` works in a project without a `CMakeLists.txt` too. A toolchain file that sets another compiler was refused; the libraries are now built with that compiler.
- `mud add fmt nlohmann-json` adds `nlohmann-json` when `fmt` is in `mud.toml` already, and says that `fmt` stays and at which version. It used to stop and add neither. When all are there already, it says so, changes nothing and succeeds.
- `mud add fmt@11.2.0`, when another version of `fmt` is there, now says all that has to be done: change the version in `mud.toml`, then run `mud update fmt@11.2.0`. With the first alone, `mud.lock` kept the higher version.
- `mud add ZLIB`, with a name as `find_package` writes it, says that the library is called `zlib`.
- `fmt = 12` in `mud.toml` is still an error, and says that a version is written in quotes.
- The documentation says how long the path of a project can be on Windows: under 145 characters, also where Windows is set to allow longer ones.
- An isolated build that does not find Python's development files says to add `from-machine = ["Python"]`. It used to say that the machine does not have them, also when it did.
- `mud clean` says so when there is nothing to remove.
- **Less waiting in large CMake projects.** After an edit of a `CMakeLists.txt`, and in `mud status`, `mud` went through the project's folders again for each library the project looks up: up to 25 seconds in ITK on Windows, now about one. A project that downloads files in its configure is no longer configured twice after an edit.
- **macOS: older releases and both processors.** Libraries are built for the deployment target and the architectures of the project. An isolated build no longer replaces the project's deployment target with this Mac's ([Supported systems](docs/platforms.md#programs-for-an-older-macos)).
- An isolated CMake project that uses a library of `mud.toml` without `find_package` gets the library's own header. On macOS it got the SDK's, of another version, for zlib and others.
- An updated compiler or SDK is noticed by the next build, which says why it builds the libraries again.
- `mud doctor` and the error about a missing compiler say what is wrong when Apple's developer tools are installed and do not answer.
- A build that fails because an Objective-C file in `src/` is not compiled names the file.

- **Alpine and NixOS** need no `MUD_CMAKE` and `MUD_NINJA` any more: where the CMake and Ninja that `mud` downloads cannot run, it uses the system's. On Alpine install `ninja-build`, which goes together with `meson`.
- **What to install** is said for openSUSE and Alpine too, in every error and in `mud doctor`; the documents have [a command for each distribution](docs/platforms.md#install-what-is-missing). A missing Meson is the distribution's package first. When a library's build fails that needs packages of the system, the error names them where the index knows them.
- A per-user folder that cannot be written is an error that names `MUD_HOME`, and `mud doctor` finds it before the first build. A machine without certificates is told to install `ca-certificates`.
- On Nix, libraries built with CMake are no longer refused for the headers of glibc, and a new `nix-shell` does not configure an existing project again.
- **A failed `assert` or an exception that nothing catches no longer stops `mud test` and `mud run` on Windows** at a window that waits for an answer, which nobody sees on a build server. The program ends and its message is shown.
- **A build on Windows ends with the reason when another program holds one of its files**, such as a virus scanner. With `build.ninja` held it went on for minutes, and with others it said only that building had failed.
- A project works in a folder whose name has a `&` or a `^` on Windows, such as `R&D`. A `;`, which CMake cannot have in a path, is an error that says so.
- `mud run` says so when your program crashes: `was ended by SIGSEGV (segmentation fault)`, or on Windows `was ended by an access violation (0xC0000005)`. It ended without a word. On Windows `mud test` says it of each test.
- `mud doctor` no longer calls a working MinGW a fault. Without Visual Studio and with a `g++` on `PATH`, the error says how to use that one. With `clang++` and no Visual Studio, it says that this is missing.
- A `cpp` that the compiler does not have is said to be the reason, also in a project with libraries.
- A CMake project whose own `Find<Name>.cmake` declares the library with `FetchContent` gets it from `mud`'s store, and `mud add` moves it over. It failed with targets that exist already. `mud status` no longer says of such a module, or of one that only asks for other packages, that it comes from this machine.
- When a configure fails for another reason than the declared libraries, `mud` no longer says that its copies of them do not fit. When a project turns away the version of the store and then fails, the error says which it asked for.
- `mud list` suggests `mud status`, and `mud add json` says how to see all libraries of that kind. `mud update` no longer says that it removes a library which the next build pins again.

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
