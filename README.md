# mudskipper

[![CI](https://github.com/flicksell/mudskipper/actions/workflows/ci.yml/badge.svg)](https://github.com/flicksell/mudskipper/actions/workflows/ci.yml)

**Build C and C++ without writing CMake.**

`mud` is a build tool for C and C++. You list your libraries in a short `mud.toml`, and `mud` downloads them, compiles them with your compiler and links them into your program. The same project builds on Windows, macOS and Linux.

## Install

Linux and macOS:

```sh
curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
```

Windows, in PowerShell:

```powershell
irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
```

This puts one program, `mud`, into `~/.local/bin`. You can also use a package manager:

- Homebrew, on macOS and Linux: `brew install flicksell/mud/mud`
- Scoop, on Windows: `scoop bucket add mud https://github.com/flicksell/scoop-mud`, then `scoop install mud`

You also need a C++ compiler and git. Run `mud doctor` to see if anything is missing.

## A first project

```mud
$ mud new hello
    Creating application `hello`
$ cd hello
$ mud add fmt
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding fmt 12.2.1 to dependencies
```

Put this in `src/main.cpp`:

```cpp
#include <fmt/core.h>

int main() {
  fmt::print("hello from fmt {}\n", FMT_VERSION);
}
```

```mud
$ mud run
 Downloading ninja 1.13.2
 Downloading cmake 4.5.1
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

`mud add` wrote one line, `fmt = "12.2.1"`, into `mud.toml`. That is all the setup there is.

## What you get

- **It works on every machine.** Your laptop and your build server compile the same library sources, whatever else is installed on them. `mud` prints `isolated` when a build used nothing from the machine but the compiler and the system itself.
- **Each library is compiled once.** Your next project uses the copy that is already there.
- **Tests need no setup.** Each file in `tests/` is a test, and `mud test` runs them all.
- **You don't get stuck.** When `mud.toml` has no setting for what you need, write it in a [`build.cmake`](docs/build-cmake.md) beside it. That file is plain CMake.

## Already have a CMake project?

Run `mud build` beside your `CMakeLists.txt`. The project builds as it is, with no file changed. Go further only if you want to:

1. **Build what you have.** You can stop here.
2. **Move a library when you like.** `mud add zlib` makes your `find_package(ZLIB)` find the copy that `mud` built, and `mud remove zlib` goes back.
3. **Drop the CMake files**, if you ever want to.

The [guide for CMake projects](docs/adopting.md) shows each step.

## Is it finished?

No, this is a preview. You can build programs, libraries and tests with it today, and `mud.toml` may still change before 1.0. [Limits](docs/limits.md) lists what is missing, and the [changelog](CHANGELOG.md) what is new.

## Read on

- [Getting started](docs/getting-started.md): from nothing to a program with a library and a test
- [Examples](docs/examples.md): small complete projects to copy from
- [All documents](docs/index.md)
- `mud help` shows the commands in your terminal

## Contributing

You can [add a library](docs/contributing-to-index.md) or [work on `mud` itself](docs/for-contributors.md). To report a bug or a vulnerability, see [CONTRIBUTING.md](CONTRIBUTING.md) and [SECURITY.md](SECURITY.md).

## Licence

MIT: see [LICENSE](LICENSE). The sources of other projects that are compiled into `mud` keep their own licences, listed in [third_party](third_party/README.md).
