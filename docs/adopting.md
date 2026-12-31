# Build a CMake project with `mud`

You don't have to change your CMake files to use `mud`. There are three stops on the way, and each is a fine place to stay:

1. [Build what you have](#1-build-it-unchanged), with no file changed.
2. [Move a library](#2-move-one-library) when you like, one at a time.
3. [Drop the CMake files](#drop-the-cmake-files), if you ever want to.

The example is a program called `viewer` that uses the zlib installed on your machine:

```cmake
cmake_minimum_required(VERSION 3.20)
project(viewer VERSION 1.0 LANGUAGES CXX)

find_package(ZLIB REQUIRED)

add_executable(viewer main.cpp)
target_link_libraries(viewer PRIVATE ZLIB::ZLIB)
```

## 1. Build it unchanged

In the folder of your `CMakeLists.txt`:

```mud
$ mud build
 Configuring viewer (dev) as CMake does on this machine
    Building viewer (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable viewer
       Using 1 package from this machine: mud status lists it, mud init records it
    Finished dev in 1.06s, not isolated
```

Everything `mud` makes goes into `.mud/`. `mud run` runs your program, and `mud test` the tests you registered with `add_test`.

`not isolated` means that the build used a library installed on this machine. On a machine without that library, it fails, as it does with plain CMake. `mud status` shows which ones:

```mud
$ mud status
Package  From                                                                                     To move it to mud
ZLIB     this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr, not isolated  mud add zlib
```

## 2. Move one library

Why move one? `mud` then downloads and compiles it, in the same version for everyone who builds your project, and nobody has to install it.

```mud
$ mud add zlib
    Updating index from https://github.com/flicksell/mudskipper-index (main)
    Creating mud.toml for `viewer`
      Adding zlib 1.4 to dependencies
$ mud build
    Fetching zlib 1.4
   Resolving zlib 1.4
    Building zlib 1.4
 Configuring viewer v0.1.0 (dev) as CMake does on this machine
    Building viewer v0.1.0 (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable viewer
       Using no library from this machine: to keep it so, delete `from-machine = ["*"]` from mud.toml
    Finished dev in 4.27s, no library from this machine
$ mud status
Package  From                     To move it to mud
zlib     mud store 1.4, isolated
```

Your `CMakeLists.txt` is still the same. Its `find_package(ZLIB)` now finds the copy that `mud` built, and so would `pkg_check_modules` or `find_library`. Your other libraries still come from the machine.

`mud add` wrote this `mud.toml`. Commit it, together with `mud.lock`:

```toml
[package]
name = "viewer"
version = "0.1.0"

[cmake]
root = "CMakeLists.txt"
# What [dependencies] does not name still comes from this machine, as CMake finds it:
# `mud status` lists it. Names in place of "*" isolate the build from all others.
from-machine = ["*"]

[dependencies]
zlib = "1.4"
```

## Go back

`mud remove` undoes it, and the project builds as before:

```mud
$ mud remove zlib
    Removing zlib from dependencies
$ mud build
 Configuring viewer v0.1.0 (dev) as CMake does on this machine
    Building viewer v0.1.0 (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable viewer
       Using 1 package from this machine: mud status lists it
    Finished dev in 0.82s, not isolated
```

If a library from `mud` doesn't fit your project, the build stops and tells you which one to remove or what to change. You can leave that library on the machine and move the others.

To stop using `mud`, delete `mud.toml`, `mud.lock` and `.mud/`.

## When every library has moved

The last line of the build then says `no library from this machine`. Delete the `from-machine` line from `mud.toml` to keep it that way:

```mud
$ mud build
 Configuring viewer v0.1.0 (dev)
    Building viewer v0.1.0 (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable viewer
    Finished dev in 0.55s, isolated
```

`isolated` means that the project builds the same way on every machine with a compiler. If somebody adds a `find_package` for a library that isn't in `mud.toml`, the build stops and tells them how to add it.

If a few libraries have to stay on the machine, name them: `from-machine = ["OpenSSL", "Qt6*"]`.

## Drop the CMake files

There is no need to, and no deadline. If you'd rather have one short file:

1. Delete the `[cmake]` table from `mud.toml`, and your `CMakeLists.txt`.
2. If your files aren't in [the folders `mud` looks in](new-project.md#where-files-go), [list them](new-project.md#your-own-folder-names) in `mud.toml`.
3. Put what is left of your CMake code into a [`build.cmake`](build-cmake.md).

## Something doesn't work

If your project builds with `cmake -G Ninja` and not with `mud build`, that is a bug. Please [report it](https://github.com/flicksell/mudskipper/issues) with the output of `mud build -v`.

- [Errors in CMake projects](troubleshooting-cmake.md) explains the messages.
- [More about CMake projects](cmake-projects.md) covers FetchContent, vcpkg and Conan, libraries in your own tree, and what differs from plain CMake.
