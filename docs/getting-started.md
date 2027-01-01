# Getting started

In a few minutes you'll have `mud` installed, and a C++ program that uses a library and has a test.

## Install

On macOS and Linux:

```sh
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

On Windows, in PowerShell:

```powershell
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

This puts one program, `mud`, into `~/.local/bin`. If you prefer Homebrew or Scoop, see [Install](install.md#with-a-package-manager).

You also need a C++ compiler and git:

| System | Command |
|---|---|
| macOS | `xcode-select --install` |
| Debian, Ubuntu | `sudo apt install build-essential git curl` |
| Fedora, RHEL, Rocky Linux, AlmaLinux | `sudo dnf install gcc-c++ git` |
| openSUSE | `sudo zypper install gcc-c++ make git curl tar gzip` |
| Arch | `sudo pacman -S base-devel git curl` |
| Alpine | `apk add build-base git curl cmake ninja-build` |
| Windows | Visual Studio with *Desktop development with C++*, or its [Build Tools](platforms.md#install-what-is-missing), and `winget install Git.Git` |

### Check the installation

Open a new terminal and run:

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

If a line starts with `warn` or `fail`, it tells you what to install.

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

The program is `src/main.cpp`. The project is described in `mud.toml`:

```toml
[package]
name = "hello"
version = "0.1.0"
cpp = 20
```

`isolated` means that the build used nothing from your machine but the compiler and the system itself. So the project builds the same way on a colleague's laptop and on a build server, whatever is installed there.

The first build downloaded CMake and Ninja, which `mud` uses behind the scenes. You don't have to install or know either.

## Add a library

```mud
$ mud add fmt
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding fmt 12.2.1 to dependencies
```

fmt is a library that formats text. `mud add` wrote it into `mud.toml`:

```toml
[dependencies]
fmt = "12.2.1"
```

Now use it in `src/main.cpp`:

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

There are no include paths or linker flags to set. fmt is compiled once, and the next build starts at once:

```mud
$ mud run
    Finished dev in 0.04s, isolated
     Running .mud/build/dev/bin/hello
hello from fmt 120201
```

To find other libraries, type `mud search json`, or browse the [library index](../index/libraries/).

## Add a test

Tests can't call into `main.cpp`, so put the code you want to test into a file of its own. This takes three files.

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

`tests/greeting.cpp`:

```cpp
#include <hello/greeting.hpp>

int main() {
  return greeting("Ada") == "Hello, Ada!" ? 0 : 1;
}
```

Every file in `tests/` is a test, and it passes when it returns 0. `mud` finds new files by itself:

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
```

Your program can include `hello/greeting.hpp` too.

## Build it for others

```mud
$ mud build --release
```

This makes an optimised program, `.mud/build/release/bin/hello`. To put it into a folder that you can give away, use [`mud install`](ship.md).

To share the project, commit `mud.toml`, `mud.lock` and your sources. `mud.lock` holds the exact version of every library, so anyone who clones the project and runs `mud build` gets the same ones.

## Read on

- [A new project](new-project.md): several programs, your own folders, warnings
- [Add libraries](dependencies.md): versions, updates, libraries for tests
- [Set up your editor](editors.md)
- [Build a CMake project with `mud`](adopting.md), if you already have one
