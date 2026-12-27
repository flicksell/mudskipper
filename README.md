# mudskipper

[![CI](https://github.com/flicksell/mudskipper/actions/workflows/ci.yml/badge.svg)](https://github.com/flicksell/mudskipper/actions/workflows/ci.yml)

Adding a C++ library shouldn't be a project of its own.

`mud` is a build and package tool for C and C++, on Linux, macOS and Windows. You name a library, and `mud` fetches its source, builds it with your compiler and has it ready to include. The exact source is pinned in `mud.lock`, and each library is built once for all your projects.

**`mud` does not replace CMake: it runs it.** An existing project keeps its `CMakeLists.txt`, builds with no file changed, and can move one library at a time. A new project needs only a short `mud.toml`.

## A first session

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

## In an existing CMake project

Run `mud build` in the folder of the `CMakeLists.txt`. It builds the project as CMake does on your machine and changes none of its files. z3 and llama.cpp build this way on Linux, macOS and Windows; so do OpenCV and LLVM with Clang, with their CMake options set in a `mud.toml`.

`mud add zlib` then takes zlib from `mud` instead of the machine, and `mud remove zlib` goes back. [Existing CMake projects](docs/adopting.md) shows each step.

## Building it from source

There is no released binary; you build `mud` with CMake. You need a C++23 compiler (GCC 13, Clang 19, Apple Clang 16 or MSVC 19.38, or newer), CMake 3.28 or newer, Ninja and git.

```sh
git clone https://github.com/flicksell/mudskipper
cd mudskipper
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mud
```

The program is `build/mud` (`build\mud.exe` on Windows). Copy it to a folder on your `PATH` and run `mud doctor`, which checks that your machine has what building needs. [Getting started](docs/getting-started.md) has the commands for each system.

## Documentation

- [Getting started](docs/getting-started.md): install, a first project, a library, a test
- [Guides and reference](docs/index.md): the map of all pages
- [Examples](docs/examples.md): small complete projects
- [Limits](docs/limits.md): what `mud` does not do
- `mud help` and `mud help <topic>`: the reference in your terminal

## Contributing

To add a library to the index, see [Adding libraries to the index](docs/contributing-to-index.md). To work on `mud` itself, see [For contributors](docs/for-contributors.md).

## Licence

MIT: see [LICENSE](LICENSE). The sources of other projects that are compiled into `mud` keep their own licences, listed in [third_party](third_party/README.md).
