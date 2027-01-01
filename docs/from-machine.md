# Use a library that is already on your machine

Normally `mud` builds each library for your project, and it is the same on every machine. Sometimes you need the one that is already there: it is installed, or its maker gives you only compiled files. You say so in `mud.toml`, and write no CMake.

Two things are different then. Your build depends on this machine: another one may have another version of the library, or none. And the library was not compiled with your compiler and your settings.

To change your mind, run `mud add openssl`: `mud` then builds the library for you. To go back to the one on your machine, run `mud remove openssl`, then `mud add openssl --from-machine`.

You need a `mud` newer than 0.1.1.

## An installed library

```toml
[dependencies]
openssl = { from-machine = true }
```

`mud add openssl --from-machine` writes this line. It works for every library in the [index](../index/libraries/).

On Windows, `mud run` and `mud test` find the library's `.dll`. To start the program yourself, add the folder of the `.dll` to your `PATH`.

## A CMake package

If the library isn't in the index, write what you would write in CMake: the name for `find_package`, and the targets to link.

```toml
[dependencies]
cuda = { from-machine = true, find = ["CUDAToolkit"], targets = ["CUDA::cudart"] }
qt   = { from-machine = true, components = ["Widgets", "Svg"] }
```

If you leave out `targets` and `mud` can't tell which one you mean, the error lists them.

## A pkg-config module

```toml
[dependencies]
gtk = { from-machine = true, pkg-config = ["gtk4"] }
```

## A library of the system

Some libraries have only a name, such as Windows' sockets or Apple's frameworks. List the names for the system that has them:

```toml
[dependencies.sockets]
from-machine = true
windows = { libs = ["ws2_32"] }

[dependencies.graphics]
from-machine = true
macos = { libs = ["Metal", "QuartzCore"] }
```

On the other systems, `mud` leaves the entry out. These libraries are on every machine with that system, so your build is still `isolated`.

## Compiled files from a vendor

An SDK is often a folder with headers and compiled libraries. Name the folder, and the files for each system:

```toml
[dependencies.fmod]
path = "$env{FMOD_SDK}/api/core"     # or a folder of the project: "vendor/fmod"
include = ["inc"]

[dependencies.fmod.windows]
libs = ["lib/x64/fmod_vc.lib", "lib/x64/fmod.dll"]
debug-libs = ["lib/x64/fmodL_vc.lib", "lib/x64/fmodL.dll"]

[dependencies.fmod.macos]
libs = ["lib/libfmod.dylib"]

[dependencies.fmod.linux]
libs = ["lib/x86_64/libfmod.so"]
```

`$env{FMOD_SDK}` is an environment variable. A dev build uses `debug-libs` if there are any. On Windows, `mud` copies the `.dll` beside your programs.

When you get a new version of the SDK, put it in the place of the old one. The next build compiles your code again.

## Everything

```toml
[cmake]
from-machine = ["*"]
```

This opens your whole machine to your [`build.cmake`](build-cmake.md#look-something-up-on-your-machine). The libraries in `[dependencies]` stay as they are.

## See what comes from your machine

```mud
$ mud add openssl --from-machine
      Adding openssl from this machine to dependencies
        Note `mud add openssl` has mud build openssl 4.1.1 for this project instead, which is the same on every machine
$ mud build
...
       Using openssl from this machine: `mud add openssl` has mud build it instead
    Finished dev in 0.87s, isolated but for 1
$ mud status
Package  From                                                                      To move it to mud
openssl  this machine: /opt/homebrew/Cellar/openssl@4/4.1.0 (4.1.0), not isolated  mud add openssl
```

## When two libraries need each other

A library that `mud` builds can't use one from your machine. If `curl` comes from `mud` and needs `openssl`, let `mud` build both, or take both from your machine. The error tells you when this happens.

The [`mud.toml` reference](manifest.md#libraries-that-mud-does-not-build) has all the keys.
