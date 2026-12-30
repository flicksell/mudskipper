# Getting started

This page takes you from nothing to a project with a library and a test. It takes a few minutes.

## Install

`mud` is one program. On macOS and Linux:

```sh
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

On Windows, in PowerShell:

```powershell
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

The script downloads the newest [release](https://github.com/flicksell/mudskipper/releases), checks its SHA-256 and puts `mud` into `~/.local/bin`. It changes no other file and needs no administrator. It prints the line that adds the folder to your `PATH`, when that is needed, and the one that uninstalls `mud`. Run it again to upgrade. `MUD_INSTALL_DIR` names another folder.

Or use a package manager, which installs the same program. With [Homebrew](https://brew.sh), on macOS and Linux:

```sh
brew install flicksell/mud/mud
```

With [Scoop](https://scoop.sh), on Windows:

```powershell
scoop bucket add mud https://github.com/flicksell/scoop-mud
scoop install mud
```

`brew upgrade mud` and `scoop update mud` take a newer version. Use one of the three ways, not two: the `mud` that comes first on your `PATH` is the one that runs.

You also need a C++ compiler and git:

| System | Command |
|---|---|
| macOS | `xcode-select --install` |
| Debian, Ubuntu | `sudo apt install build-essential git curl` |
| Fedora, RHEL, Rocky Linux, AlmaLinux | `sudo dnf install gcc-c++ git` |
| openSUSE | `sudo zypper install gcc-c++ make git curl tar gzip` |
| Arch | `sudo pacman -S base-devel git curl` |
| Alpine | `apk add build-base git curl cmake ninja-build` |
| Windows | Visual Studio with the workload *Desktop development with C++*, or its [Build Tools](platforms.md#install-what-is-missing), and `winget install Git.Git` |

[Supported compilers](compilers.md) lists the versions. `mud` brings its own CMake and Ninja, except [on Alpine and NixOS](platforms.md#linux), where it uses the system's.

### Check the installation

Open a new terminal and let `mud` check the machine:

```mud
$ mud doctor
ok    compiler  AppleClang 21.0.0, /Library/Developer/CommandLineTools/usr/bin/clang++; C++20 needs 12 or newer
ok    xcode     /Library/Developer/CommandLineTools, macOS SDK 27.3
...
ok    git       2.54.0 (Apple Git-157), /usr/bin/git
...
ok    index     built into mud, 382 libraries, as old as this mud binary: today
ok    network   github.com answers
```

A line that starts with `warn` or `fail` says what to install.

### Upgrade and uninstall

Run the script again to upgrade, or `brew upgrade mud` or `scoop update mud`. Your projects and `mud.lock` stay as they are. A new version may build every library once more, and says so.

To uninstall, remove the program and [`mud`'s folder](how-it-works.md#the-store), which holds the libraries and tools of all projects. No package manager removes that folder. On macOS and Linux:

```sh
chmod -R u+w ~/.mud && rm -rf ~/.mud
rm ~/.local/bin/mud         # or: brew uninstall mud
```

On Windows, in PowerShell:

```powershell
Remove-Item -Recurse -Force "$env:LOCALAPPDATA\mud"
Remove-Item "$env:USERPROFILE\.local\bin\mud.exe"    # or: scoop uninstall mud
```

If you have set `MUD_HOME`, delete that folder instead, and the variable. What is left are the `.mud/` folders in your projects, which `mud clean` empties. The folder of the program stays on your `PATH`, where it does no harm.

## Create a project

```mud
$ mud new hello
    Creating application `hello`
$ cd hello
$ mud run
 Downloading ninja 1.13.2
 Downloading cmake 4.5.1
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/2] Building CXX object src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished dev in 18.79s, isolated
     Running .mud/build/dev/bin/hello
Hello from hello!
```

On Windows the program is `hello.exe`, and there is one step more: `mud-no-window.cpp`, a small file of `mud`'s own. With it, a program that fails ends with its message and opens no window.

`mud` uses a CMake and a Ninja of its own, downloaded the first time it builds anything. `isolated` says that the build took nothing from your machine but the compiler and the system's own libraries, so it does not depend on what else is installed. [Projects with their own CMake files](adopting.md) can also take libraries from the machine, and their last line then says so.

`mud new` made these files:

| File | Purpose |
|---|---|
| `mud.toml` | Describes the project |
| `src/main.cpp` | The program |
| `.gitignore` | Keeps `.mud/` and `compile_commands.json` out of git |
| `AGENTS.md` | A short note on how the project is built and changed. `mud new --no-agents` leaves it out |

Everything `mud` generates goes into `.mud/`, but for `compile_commands.json`, which editors read.

## Add a library

`mud search <text>` looks a library up in the [index](index.md#five-words-you-will-meet), the list of libraries that `mud` knows by name, and `mud add` adds it, or several at once:

```mud
$ mud add fmt
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding fmt 12.2.1 to dependencies
```

This wrote one line to `mud.toml`:

```toml
[dependencies]
fmt = "12.2.1"
```

and pinned the exact commit in a new file, `mud.lock`. Now use the library in `src/main.cpp`:

```cpp
#include <fmt/core.h>

int main() {
  fmt::print("hello from fmt {}\n", FMT_VERSION);
}
```

```mud
$ mud run
    Fetching fmt 12.2.1
   Resolving fmt 12.2.1
    Building fmt 12.2.1
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/2] Building CXX object src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished dev in 4.22s, isolated
     Running .mud/build/dev/bin/hello
hello from fmt 120201
```

There are no include paths or link lines to write. `fmt` is built once: the next build does not touch it, and another project with the same compiler and settings uses the same copy.

```mud
$ mud run
    Finished dev in 0.04s, isolated
     Running .mud/build/dev/bin/hello
hello from fmt 120201
```

## Add a test

Move the work of the program into a library that a test can call. Any source file in `src/` other than `main.cpp` is part of the project's library, and its public headers go in `include/`.

`include/hello/greeting.hpp`:

```cpp
#pragma once
#include <string>

std::string greeting(const std::string& name);
```

`src/greeting.cpp`:

```cpp
#include <hello/greeting.hpp>

#include <fmt/format.h>

std::string greeting(const std::string& name) {
  return fmt::format("Hello, {}!", name);
}
```

`src/main.cpp`:

```cpp
#include <fmt/format.h>
#include <hello/greeting.hpp>

int main(int argc, char** argv) {
  fmt::print("{}\n", greeting(argc > 1 ? argv[1] : "world"));
}
```

A file in `tests/` is a test. It passes when it returns 0. `tests/greeting.cpp`:

```cpp
#include <hello/greeting.hpp>

int main() {
  return greeting("Ada") == "Hello, Ada!" ? 0 : 1;
}
```

`mud` finds the new files by itself:

```mud
$ mud test
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/6] Building CXX object src/main.cpp.o
[2/6] Building CXX object tests/greeting.cpp.o
[3/6] Building CXX object src/greeting.cpp.o
[4/6] Linking CXX static library lib/libhello.a
[5/6] Linking CXX executable bin/hello
[6/6] Linking CXX executable bin/test_greeting
    Finished dev in 1.28s, isolated
     Testing 1 test
Test project .../hello/.mud/build/dev
    Start 1: greeting
1/1 Test #1: greeting .........................   Passed    0.30 sec

100% tests passed out of 1

Total Test time (real) =   0.30 sec
$ mud run -- Ada
    Finished dev in 0.02s, isolated
     Running .mud/build/dev/bin/hello
Hello, Ada!
```

What follows `--` goes to your program.

## Build for release

```mud
$ mud build --release
```

The optimised program is `.mud/build/release/bin/hello`. Without `--release`, `mud` builds with debug information and no optimisation.

Commit `mud.toml` and `mud.lock` with your sources. Anyone who clones the project and runs `mud build` gets the same library versions.

## Build `mud` from source

You need a C++23 compiler (GCC 13, Clang 19, Apple Clang 16 or MSVC 19.38, or newer), CMake 3.28 or newer, Ninja and git. On Windows, work in **x64 Native Tools Command Prompt for VS**, whose Visual Studio has *C++ CMake tools for Windows*.

```sh
git clone https://github.com/flicksell/mudskipper
cd mudskipper
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
```

The program is `build/mud` (`build\mud.exe` on Windows). Copy it to a folder on your `PATH`; on macOS, delete an older copy there first, or the system ends the new one with `Killed: 9`.

## Next steps

- [A new project](new-project.md): several programs, test libraries, warnings, editor setup.
- [Dependencies](dependencies.md): options, versions, updates.
- [Existing CMake projects](adopting.md): use `mud` where a `CMakeLists.txt` already is.
