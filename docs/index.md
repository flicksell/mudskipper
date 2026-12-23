# mud documentation

`mud` (mudskipper) is a build and package tool for C and C++ that drives CMake and Ninja underneath.

You can use it on an existing CMake project without writing a `mud.toml`, or start a new project from `mud.toml` with no `CMakeLists.txt`.

## Start from an existing CMake project

Run `mud build` in the folder that holds `CMakeLists.txt`. `mud` builds it as CMake does on this machine, leaves every project file untouched, and reports what came from the machine:

```mud
$ mud build
 Configuring cmakeapp (dev) as CMake does on this machine
    Building cmakeapp (dev)
[1/2] Building CXX object CMakeFiles/cmakeapp.dir/main.cpp.o
[2/2] Linking CXX executable cmakeapp
       Using 1 package from this machine: mud status lists it, mud init records it
    Finished dev in 0.82s, not isolated
$ mud status
Package  From                                                                                     To move it to mud
ZLIB     this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr, not isolated  mud add zlib
```

From there, `mud add <name>` moves one library at a time into `mud`'s store without editing `CMakeLists.txt`. `mud init` records only the machine packages found today and isolates the rest; `mud init --isolated` requires every library to come from `mud`.

| State | From `mud`'s store (pinned in `mud.lock`) | From this machine |
|---|---|---|
| No `mud.toml` | `FetchContent` declarations `mud` builds (pinned in `.mud/mud.lock`) | Everything else |
| `from-machine = ["*"]` (`mud add`) | `[dependencies]` and `FetchContent` declarations | Everything else |
| `from-machine = ["ZLIB", ...]` (`mud init`) | `[dependencies]` and `FetchContent` declarations | Listed packages, compiler, and platform |
| No `from-machine` (`mud init --isolated`, `mud new`) | Every library | Compiler and platform only |

See [Existing CMake projects](adopting.md) for the full walk-through.

## Start a new project

Create an application, add `fmt` from the index, and run it:

```mud
$ mud new hello
    Creating application `hello`
$ cd hello
$ mud add fmt
    Updating index from https://github.com/flicksell/mudskipper (main, registry)
      Adding fmt 12.2.1 to dependencies
$ mud run
    Fetching fmt 12.2.1
   Resolving fmt 12.2.1
    Trimming fmt 12.2.1: FMT_DOC=OFF, FMT_TEST=OFF
    Building fmt 12.2.1
 Configuring hello v0.1.0 (dev)
    Building hello v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_hello.dir/.../hello/src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished dev in 4.38s
     Running .mud/build/dev/bin/hello
Hello from hello!
```

Dependencies are built once statically into `~/.mud/store/` (`%LOCALAPPDATA%\mud\store\` on Windows), pinned in `mud.lock`, and kept isolated from host libraries. See [Getting started](getting-started.md).

## Guides

- [Getting started](getting-started.md) — install or build `mud`, create applications and libraries, layout conventions, `build.cmake`, editor setup, `AGENTS.md`, shell completions, and `mud doctor`.
- [Examples](examples.md) — small complete projects to read and run: tools, servers, windows, tests, code generation, existing CMake.
- [Existing CMake projects](adopting.md) — build without `mud.toml`, move libraries one at a time with `mud add`, isolate with `mud init` or `mud init --isolated`, keep vcpkg or Conan while migrating, `FetchContent` handling, downloads, `Missing` lines, and wrapped errors.
- [Dependencies](dependencies.md) — search and inspect the index, `mud index update`, add by index, git, archive, or `path`, per-system tables, automatic trimming, `[dev-dependencies]`, `[overrides]`, `mud.lock`, and `mud update`.
- [Adding a library not in the index](adding-libraries.md) — CMake `options`, `targets`, and `deps`, `sources` and `commands` recipes (including Windows), and `mud-package.toml`.
- [Contributing an entry to the index](contributing-to-index.md) — add and test a library entry in `registry/`.

## Reference

- [Manifest reference (`mud.toml`)](manifest.md) — every table and key with examples.
- [Command reference](commands.md) — every command, flag, status line, exit code, and environment variable (also offline via `mud help <topic>`).
- [Library index](../registry/) — all 210 libraries in `registry/`, their build kind, source, TOML entry, and measured status.
- [Platform notes](platforms.md) — macOS, Linux, and Windows behaviour, allowlists, tools on `PATH`, Windows recipes, and limits.
- [Compilers and platforms](compilers.md) — tested compilers and versions, updated weekly.
- [Troubleshooting](troubleshooting.md) — real error messages and warnings, and how to fix them.

## Internals and contributing

- [How it works](how-it-works.md) — the per-user store, build keys, isolation layers, trimming, and leak checks.
- [For contributors](for-contributors.md) — binding contracts, measurement notes, tests, and the site generator.
