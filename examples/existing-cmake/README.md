# existing-cmake

A CMake project as it is before `mud`: `find_package(ZLIB)` and one `FetchContent` library, `fmt`. The steps below move it to `mud` without changing `CMakeLists.txt`. Run them in a copy of this folder.

**1. Build it as it is.** The machine must have zlib, as for plain CMake:

```mud
$ mud build
 Configuring existing-cmake (dev) as CMake does on this machine
       Using fmt 12.2.1, declared at CMakeLists.txt:10
...
       Using 1 package from this machine: mud status lists it, mud init records it
    Finished dev in 4.79s, not isolated
$ mud -q run -- hello world
3610a686  hello
3a771143  world
```

`mud` wrote nothing outside `.mud/`. If the machine has no zlib, the error says how to go on: with step 3.

**2. See what comes from where:**

```mud
$ mud status
Package  From                                                                                     To move it to mud
fmt      FetchContent, built by mud, isolated
ZLIB     this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr, not isolated  mud add zlib
```

**3. Move zlib over.** This writes a `mud.toml` that still takes everything else from the machine:

```mud
$ mud add zlib
    Updating index from https://github.com/flicksell/mudskipper-index (main)
    Creating mud.toml for `checksum`
      Adding zlib 1.4 to dependencies
$ mud build
...
       Using no library from this machine: to keep it so, delete `from-machine = ["*"]` from mud.toml
    Finished dev in 1.01s, no library from this machine
$ mud status
Package  From                                  To move it to mud
zlib     mud store 1.4, isolated
fmt      FetchContent, built by mud, isolated
```

As the build says, delete the `from-machine` line from `mud.toml` now, and every build from then on is isolated.

**Or isolate it at once.** Instead of step 3, start with nothing from the machine and add what the errors name:

```mud
$ mud init --isolated
    Creating mud.toml for `checksum`
$ mud build
 Configuring checksum v0.1.0 (dev)
error: `checksum` requires the CMake package `ZLIB`, which is in the index
  help: add it with: mud add zlib, or leave it to this machine with `from-machine = ["ZLIB"]` under [cmake]
$ mud add zlib
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding zlib 1.4 to dependencies
$ mud build
...
    Finished dev in 2.78s, isolated
```

Commit `mud.toml` and `mud.lock`. [Existing CMake projects](../../docs/adopting.md) has the rest: vcpkg and Conan, tests, vendored code, and what each message means.
