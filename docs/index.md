# mud documentation

`mud` (mudskipper) is a command-line build and package tool for C and C++ that drives CMake and Ninja underneath. It builds projects described by a `mud.toml` manifest: their dependencies are pinned in `mud.lock`, built statically into a shared per-user store, and isolated from libraries installed on your machine. It also builds an existing CMake project unchanged: with no `mud.toml`, `mud build` does what CMake does on your machine, says so, and `mud add` moves one library at a time to `mud`.

## Quick example

```mud
$ mud new hello
    Creating application `hello`
$ cd hello
$ mud add fmt
      Adding fmt 12.2.1 to dependencies
$ mud run
    Fetching fmt 12.2.1
   Resolving fmt 12.2.1
    Building fmt 12.2.1
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_hello.dir/.../hello/src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished dev in 3.62s
     Running .mud/build/dev/bin/hello
Hello from hello!
```

## Guides

- [Getting started](getting-started.md) — build `mud` from source, create your first application or library, project layout conventions, `build.cmake`, and editor setup.
- [Dependencies](dependencies.md) — add libraries by index name, git URL, or archive URL; tune settings; use `[dev-dependencies]`, `[overrides]`, `mud.lock`, and `mud update`.
- [Adopting mud in an existing project](adopting.md) — `mud build` builds it as it is, with today's system, vcpkg and Conan libraries; `mud add` moves them one at a time.
- [Existing CMake projects](existing-cmake.md) — what a build uses and what is reproducible in each state, how `FetchContent` declarations work, when to add `mud.toml`, and errors.
- [Adding a library not in the index](adding-libraries.md) — step-by-step tutorial for CMake libraries, libraries that need `options` and `targets`, `sources` recipes for libraries with no build system, `commands` recipes, and the `mud-package.toml` a library's author can keep in its repository.
- [Contributing an entry to the index](contributing-to-index.md) — add and test a library entry in `registry/`.

## Reference

- [Manifest reference (`mud.toml`)](manifest.md) — every table and key with a one-line example.
- [Command reference](commands.md) — every command, flag, status line, exit code, and environment variable.
- [Library index](../registry/) — all 144 libraries in the built-in index, their build kind, source, TOML entry, and tested systems.
- [Platform notes](platforms.md) — macOS, Linux, and Windows behaviour and current limits.
- [Compilers and platforms](compilers.md) — which compilers, in which versions, a project can be built with, tested weekly.
- [Troubleshooting](troubleshooting.md) — error messages and warnings you may meet, and what to do.

## Internals and contributing

- [How it works](how-it-works.md) — the per-user store, why builds do not see the machine's libraries, and the leak checks.
- [For contributors](for-contributors.md) — binding contracts, corpus and wrapped-project notes, and running tests.
