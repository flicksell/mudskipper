# Dependencies

This guide shows how to find a library, add it, change how it is built, update it and remove it. `mud` builds every library from source, as a static library unless you ask for a shared one, once for each compiler and set of options, and keeps it in a store that all projects share.

## Find a library

`mud search` looks for a text in the names, descriptions, CMake package names and repository URLs of the index:

```mud
$ mud search json
cereal         1.3.2   cmake     C++11 serialization to binary, JSON and XML, header-only
cjson          1.7.19  cmake     JSON parser and writer in C
glaze          9.1.0   cmake     JSON and binary serialization for C++23 through reflection, header-only
json-c         0.19    cmake     JSON parser and writer in C, with reference-counted objects
jsoncons       1.10.0  cmake     JSON, CBOR, MessagePack and CSV for C++, with JSONPath and JSON Schema
jsoncpp        1.9.8   cmake     JSON parser and writer for C++ that can keep comments
jwt-cpp        0.7.3   cmake     Creates and verifies JSON Web Tokens, header-only
nlohmann-json  3.12.0  cmake     JSON for C++ with the feel of a standard container, header-only
rapidjson      1.1.0   cmake     JSON parser and writer for C++, header-only
reflect-cpp    0.27.1  cmake     Reads and writes C++20 structs as JSON, YAML, TOML and more
simdjson       5.4.1   cmake     JSON parser for C++ that uses SIMD instructions
yyjson         0.13.0  cmake     JSON parser and writer in C
$ mud info nlohmann-json
nlohmann-json 3.12.0
  about     JSON for C++ with the feel of a standard container, header-only
  licence   MIT
  versions  3.12.0, 3.11.3
  from      ...
  source    git https://github.com/nlohmann/json, tag v3.12.0
  commit    55f93686c01528224f448c19128836e7df245f72
  find      nlohmann-json, nlohmann_json
  targets   chosen from what its build exports (the default-target rule)
  build     cmake
```

`find` lists the names that `find_package` calls the library by, and `targets` the CMake targets that `mud` links. When the index names none, as here, `mud` takes the library's only target, or the one named after it. The [library index](../index/libraries/) has a page for each library with the systems it works on.

## Add a library from the index

```mud
$ mud add fmt
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding fmt 12.2.1 to dependencies
```

This writes a line to `mud.toml` and pins the exact commit in `mud.lock`. The next build fetches and builds the library. You can write the line yourself as well:

```toml
[dependencies]
fmt = "12.2.1"
zlib = "*"
```

`"*"` takes the newest version. For another one than the newest, name it: `mud add fmt@11.2.0`. `mud info fmt` lists the versions there are. When another library has brought fmt into the project already, `mud add fmt` stays with the release line that is in use. `mud add fmt nlohmann-json` adds several at once: all of them, or none when one is not found.

### Which version you get

You get the version you write, or the next higher one when the index does not have it. It can be raised, since a program holds one version of a library: when a library you use needs a higher one, the whole build uses that, and `mud` says so:

```
     Raising zlib 1.3.1 to 1.4, which mylib asks for
```

So each version is the lowest one that works for whoever wrote it, and the highest of them is built. `mud.lock` keeps the result.

`mud` does not raise a version past a [breaking release](#breaking-releases). When two parts of a project ask for versions on both sides of one, the build stops and says who asks for what:

```
error: mud.toml asks for `fmt` 11.2.0 and `mylib` for 12.2.1, and code written for one may not work with the other
  help: a build has one version of a library: use versions of the two that go together, or build both with 12.2.1: mud update fmt@12.2.1
```

For a library that only others bring, you can decide it, whatever they ask for, under [`[overrides]`](manifest.md#overrides):

```toml
[overrides]
fmt = "11.2.0"
```

Libraries that a library needs come along by themselves: `libpng` brings `zlib`.

### Libraries for tests only

```mud
$ mud add doctest --dev
```

This goes into `[dev-dependencies]`, which only your tests link. A project that uses your library never builds it.

### Only in dev builds

A profiler, a debug overlay or Vulkan's validation layers help you while you work and have no place in what you ship. Add such a library to one profile:

```mud
$ mud add tracy --profile dev
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding tracy 0.15.1 to dependencies, in the dev profile only
```

The line in `mud.toml` is

```toml
[dependencies]
tracy = { version = "0.15.1", profiles = ["dev"] }
```

`mud build` has the library. `mud build --release` neither fetches, builds nor links it, and says so:

```
    Skipping `tracy`, which mud.toml has in the dev profile only
```

So the code has to do without it there. `__has_include` asks the compiler whether the header is there. It needs nothing from `mud` and works with every compiler that `mud` supports, in C too:

```cpp
#include <cstdio>

#if __has_include(<tracy/Tracy.hpp>)
#include <tracy/Tracy.hpp>
#else
#define ZoneScoped
#endif

int main() {
  ZoneScoped;
  std::puts("a frame");
}
```

Put the `#if` into one header of your own when several files use the library. When you forget it, the release build stops, and the error says why:

```
/home/me/game/src/main.cpp:2:10: fatal error: 'tracy/Tracy.hpp' file not found
error: building `game` failed
  help: `tracy/Tracy.hpp` belongs to `tracy`, which mud.toml has in the dev profile only: put the code that needs it inside `#if __has_include(<tracy/Tracy.hpp>)`, or remove `profiles` from its entry
```

In `build.cmake`, ask for the library's target. Do the same for a library without a header, or one whose header this machine may have as well, and give the code a definition:

```cmake
if(TARGET Tracy::TracyClient)
  target_compile_definitions(bin_game PRIVATE GAME_PROFILER)
endif()
```

- **`mud.lock`** pins the library for both profiles, so that everybody gets the same version. A release build needs no network for it.
- **Another library that needs it** brings it into the release build all the same, with the source and settings of your entry.
- **In `[dev-dependencies]`** it is for the tests of that profile: `mud test --release` leaves it out.
- **In an [existing CMake project](adopting.md)**, `find_package` does not find the library in the other profile, also when this machine has a copy. With `REQUIRED`, the configure stops and says why.
- `mud status` and `mud tree` mark it: `tracy 0.15.1 (dev only)`.

A library for one system works in the same way, with [`systems = ["linux"]`](cross-platform.md#a-library-for-one-system-only).

## Add a library from somewhere else

| Source | Command |
|---|---|
| A git repository | `mud add mylib --git https://example.com/mylib.git --tag v1.2` |
| | with `--branch main`, `--rev <40-character commit>`, or none of them for the default branch |
| An archive | `mud add mylib --url https://example.com/mylib-1.2.tar.gz` |
| A folder on this machine | `mud add mylib --path ../mylib` |

[Libraries outside the index](adding-libraries.md) shows each of these, and what to do when the library does not build at once.

To use a fork of a library in the index, keep the index's name and give your URL. The fork is then built with the index's settings, and it also takes the library's place for other libraries that need it:

```toml
[dependencies]
zlib = { git = "https://github.com/me/zlib", branch = "fix" }
```

## Change how a library is built

Write the entry as a table to give it settings. `options` are the library's own CMake options:

```toml
[dependencies]
sqlite3 = "3"

[dependencies.drogon]
version = "1"
options = { BUILD_ORM = true, BUILD_SQLITE = true, BUILD_MYSQL = false }
```

Your `options` are merged with those of the index entry, and yours win. Changing one builds the library again under the new settings; the old build stays in the store for projects that use it.

A library also finds the optional libraries that your project names. Drogon looks SQLite up as optional, so it gets SQLite because `sqlite3` is in `[dependencies]` here. It looks for MySQL in a way that `mud` cannot answer: on a machine that has MySQL installed, the build would stop and name what it found there. So the option for it is off here.

`mud` turns off a library's shared build and its own tests, examples, benchmarks, documentation and command-line tools. `mud build -v` shows what it turned off. To keep one of them, set its option to `true`; to keep them all, set `trim = false`.

Other settings pick the CMake targets to link (`targets`), another C++ standard for one library (`cpp`), or settings for one system ([Cross-platform settings](cross-platform.md)). The [manifest reference](manifest.md#settings) lists all of them.

### Debug and release

In a debug build (`mud build`), your own code is built for debugging and the libraries are built optimised, on every system. So a game with a physics library, or a tool that decodes images, stays fast enough to work on. Checks inside a library (`assert`) are on, as in your own code, so a wrong call stops where it is made. With `--release` everything is optimised and the checks are off.

Libraries have no debug information, and a debugger steps over their functions. To step into them, set [`debug-dependencies = true`](manifest.md#build) under `[build]`: every library is then built once more, for debugging and without optimisation. More in [Dev and release](new-project.md#dev-and-release).

## Use a shared library

`mud` builds static libraries. For a shared one (`.so`, `.dylib` or `.dll`), set CMake's own option for it on the library:

```toml
[dependencies]
fmt = { version = "12.2.1", options = { BUILD_SHARED_LIBS = true } }
```

You need one when a program loads the library while it runs, or when its licence asks for it (LGPL). `mud` also switches the library's own options for its shared and static builds, whatever they are called. The two builds are kept side by side in the store.

The program starts as before: with `mud run`, in tests, and by hand from the build folder.

- **Linux and macOS:** the program knows the library's folder in the store.
- **Windows:** `mud` copies the DLLs beside your programs.

To take such a program to another machine, take the library along. On Windows, copy the program's folder. On Linux and macOS, put the library beside the program and change where it looks, with `patchelf --set-rpath '$ORIGIN'` or `install_name_tool`.

Not every library can be a shared one:

- A library with a configure script or a Meson build (`autotools` and `meson` recipes), such as `libffi` or `pixman`, can be a shared one on Linux and macOS. On Windows it is static only.
- A library that is built by commands of its own, such as `openssl` or `ffmpeg`, or that is a `mud` project, is static only.
- Some libraries have no shared build. `mud` stops and says so.
- On Windows, some libraries export nothing from their DLL. Add `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true` to the `options`.
- A project with `msvc-runtime = "static"` cannot use one.

When a shared library was built against a static one, that one is inside it. If your program uses the inner library too, it has two copies: ask for the inner one as shared as well.

## A library that is already on your machine

The intended way is that `mud` builds each library from source, for your project. When that is not possible, or not yet, an entry in `mud.toml` can say that the library is there already: installed on this machine, or as files that somebody else built. You write no CMake for it.

What you lose: the build depends on this machine, and another machine, or this one after an update, may give another version or none. And the library is not built with your compiler and settings.

This needs `mud` newer than 0.1.1.

### Installed, and in the index

```toml
[dependencies]
openssl = { from-machine = true }
```

The index knows what the library is called. `mud add openssl --from-machine` writes that line. `mud add openssl` replaces it by the one that `mud` builds.

### A CMake package

Name what `find_package` calls it, and the targets to link:

```toml
[dependencies]
cuda = { from-machine = true, find = ["CUDAToolkit"], targets = ["CUDA::cudart"] }
qt   = { from-machine = true, components = ["Widgets", "Svg"] }
```

Without `targets`, `mud` takes the one that is named after the package, or those of the `components`. When it cannot tell, the error lists the targets there are.

### A pkg-config module

```toml
[dependencies]
gtk = { from-machine = true, pkg-config = ["gtk4"] }
```

### A library with only a name

A library that the compiler finds by itself: one of the system, such as Windows' sockets or a framework of macOS, or one that a distribution installs with no more than a header. `libs` lists the names, here for each system:

```toml
[dependencies.sockets]
from-machine = true
windows = { libs = ["ws2_32"] }

[dependencies.graphics]
from-machine = true
macos = { libs = ["Metal", "QuartzCore"] }
```

An entry that names libraries for some systems only is left out on the others. What belongs to the system itself, like these, is on every machine that has it and does not count as taken from yours.

### Prebuilt files

A vendor's SDK is a folder with headers and libraries. Name the folder with `path`, which may start with an environment variable, and the files in it with `libs`:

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

`debug-libs` are used by `mud build`, `libs` by `mud build --release`, and by both when there are no `debug-libs`. `mud` puts a `.dll` beside your programs.

### Everything

```toml
[cmake]
from-machine = ["*"]
```

The project is then not isolated: it is built in your own environment, and its [`build.cmake`](new-project.md#custom-cmake-buildcmake) finds what CMake finds. `[dependencies]` still says what your code links.

### What `mud` tells you

`mud` counts such libraries at the end of each build, and `mud status` lists them. For one that it could build, it gives the command that switches. For one that nobody but its vendor can build, there is only the count:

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

A library that `mud` builds never uses one of the machine: when `curl` is in `[dependencies]` and `openssl` is the machine's, the build stops and says so. Have `mud` build both, or take both from the machine.

All the keys are in the [manifest reference](manifest.md#libraries-that-mud-does-not-build), and in `mud help from-machine`.

## Change a library that another one brings

`[overrides]` changes the version, source or options of a library that you do not depend on yourself:

```toml
[overrides]
zlib = { git = "https://github.com/me/zlib", branch = "fix" }
curl = { options = { CURL_ENABLE_SSL = false } }
```

It takes the same entries as `[dependencies]`, but adds nothing to your project: when nothing uses the library, `mud` warns and goes on. A name can be in `[dependencies]` or in `[overrides]`, not in both.

## See what a project uses

```mud
$ mud status
Package  From                        To move it to mud
fmt      mud store 12.2.1, isolated
$ mud tree
hello v0.1.0
  fmt 12.2.1
$ mud tree --why fmt
hello v0.1.0 -> fmt 12.2.1
```

`mud tree` shows the graph of the last build, so build once first. `--why` prints every path that leads to a package.

## Update

Nothing changes version until you ask. `mud update` fetches the newest index, looks every tag and branch up again, and rewrites `mud.lock`; `mud update fmt` does that for one library:

```mud
$ mud update
    Updating tinymath cf773844d6 -> 37a2e2132b
$ mud update
    Updating nothing: mud.lock is up to date
```

A library of the index gets the newest version before a [breaking release](#breaking-releases). To go to another, also an older one, name it: `mud update fmt@12.2.1`. It cannot be lower than what `mud.toml` asks for: lower the version there first.

### Breaking releases

A new first number may break code that uses the library, and so may a new second number while the first is 0: 12.0.0 after 11.2.0, or 0.72.0 after 0.71.0. The index knows of libraries that number their releases in another way. `mud update` stops before such a release and says how to take it:

```text
    Updating nothing: mud.lock is up to date
   Available fmt 12.2.1, which may break code written for 11.2.0: `mud update fmt@12.2.1` takes it
```

This goes by the numbers alone, so build and test after every update.

`mud update` changes `mud.lock` only. The next build fetches and builds.

### Withdrawn versions

A version that turned out to be broken or unsafe is withdrawn from the index. Nobody new gets it. A project whose `mud.lock` has it still builds, and `mud` says what is wrong:

```
warning: `greet` 1.3.0 is withdrawn: it writes past the end of its buffer (`mud update greet` takes another version)
```

## Remove

```mud
$ mud remove fmt
    Removing fmt from dependencies
```

This deletes the entry from `mud.toml` and `mud.lock`. The built library stays in the store.

## Work without a network

When `mud.lock` pins every library and their sources are fetched, `mud build` needs no network. Otherwise it needs one to fetch a source, to resolve a tag or branch, and to check once per machine that the commit in `mud.lock` is the one its tag or branch names.

`mud add` and `mud update` refresh the index. Without a network they warn and use the copy on hand; one is built into `mud`. `MUD_INDEX=builtin` uses only that copy.

## Private repositories

`mud` runs `git` with your own git settings, so credential helpers and SSH keys work. A user name with a password or token in a URL is an error, because `mud.toml` and `mud.lock` are shared. To use a token on a build server, let git add it:

```sh
git config --global url."https://<token>@git.example.com/".insteadOf "https://git.example.com/"
```

An archive (`url`) that needs a login is fetched with the one in your `~/.netrc`:

```text
machine files.example.com login ada password <token>
```
