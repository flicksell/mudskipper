# One project for Windows, macOS and Linux

The same `mud.toml` works on all three systems. This page shows how to say what should be different on one of them.

To build for a system you are not on, such as Android, see [Build for another system](cross-compile.md).

## Your own code

Put what only one system needs into a table for that system:

```toml
[lib.windows]
sources = ["src/*_win32.cpp"]
links = ["ws2_32"]

[lib.unix]
sources = ["src/*_posix.cpp"]
```

There are four: `windows`, `macos`, `linux`, and `unix` for every system but Windows. A file that you name in one of them is left out on the others.

A flag or a definition goes into `[build]`:

```toml
[build.windows]
defines = ["NOMINMAX"]

[build.unix]
flags = ["-fno-rtti"]
```

`[[bin]]` and `[[test]]` have such tables too. The [`mud.toml` reference](manifest.md#for-one-system-only) says what each one takes. You need a `mud` newer than 0.1.1.

Some files belong to one system by themselves. `mud` compiles `.mm` files only on a Mac, and `.rc` files only on Windows.

## Libraries of the system

`mud` never compiles the libraries that belong to the system, such as OpenGL, X11 or Apple's frameworks. Name them in `links`:

```toml
[build]
links = ["Threads"]

[build.windows]
links = ["ws2_32"]

[build.macos]
links = ["-framework Cocoa", "-framework Metal"]
```

`Threads`, `OpenGL`, `OpenMP` and `X11` have a different name on each system. `mud` knows them all, so you write only this one.

On Linux you may have to install packages for them. If one is missing, the error gives you the command, and the page of a library in the [index](../index/libraries/) lists what it needs.

## A library on one system only

```mud
$ mud add backward-cpp --system linux
...
      Adding backward-cpp 1.6 to dependencies, on linux only
```

This writes:

```toml
[dependencies]
backward-cpp = { version = "1.6", systems = ["linux"] }
```

On the other systems, `mud` leaves the library out:

```
    Skipping `backward-cpp`, which mud.toml has on linux only
```

Put the code that uses it inside `#ifdef __linux__`, or [ask whether its header is there](library-settings.md#only-in-dev-builds).

## Different library settings

Give the library a table for `windows`, `macos`, `linux` or `unix`:

```toml
[dependencies.fmt]
version = "12"
options = { FMT_OS = false }

[dependencies.fmt.macos]
options = { FMT_OS = true }
```

What the table says counts on that system only. It can change every setting of the library, but not its version or where it comes from.

`mud add` writes a library on one line, such as `fmt = "12.2.1"`. Change that line to the form above first.

## Build a library in another way on one system

A library that you [added with a recipe](adding-libraries.md#a-library-without-cmake) may need another one on Windows, where there is no `make`:

```toml
[dependencies.mk]
git = "https://example.com/mk.git"
tag = "v1.0"
build = "commands"

[dependencies.mk.commands]
tools = ["make"]
build = [["make", "-f", "{source}/Makefile", "SRC={source}"]]
install = [["make", "-f", "{source}/Makefile", "SRC={source}", "PREFIX={prefix}", "install"]]

[dependencies.mk.windows]
build = "sources"

[dependencies.mk.windows.sources]
files = ["mk.c"]
include = ["."]
```

## Libraries that exist on some systems

Some libraries are made for one system. You can add them all the same. `mud` leaves them out elsewhere and tells you:

```mud
$ mud build
    Skipping `pthreads4w`, which the index builds on windows only
 Configuring z v0.1.0 (dev)
...
$ mud status
Package     From                                                 To move it to mud
pthreads4w  not built here: the index builds it on windows only
```

Put the code that uses such a library inside `#ifdef _WIN32` or the like. The [library index](../index/libraries/) shows which systems each library works on.

## Programs that need no Visual C++ Redistributable

On Windows, programs need Microsoft's C++ runtime, which not every machine has. To put it into your program instead:

```toml
[build]
msvc-runtime = "static"
```

This also applies to your libraries. It can't be used together with a [shared library](dependencies.md#use-a-shared-library). In a [CMake project](adopting.md), your CMake files decide, and `mud` follows them.
