# Contracts

These files are the seams between workstreams. Work on the modules happens in parallel on separate branches; the contracts are what lets it fit together when it is merged.

## Rules

1. **Code follows the contract.** If an implementation needs to differ, the contract changes first, through the integrator. A workstream never edits a contract in its own branch.
2. **Contracts are frozen just in time.** A contract is frozen before the milestone that builds on it, not earlier, so that what we learn in one milestone can shape the next.
3. **A contract describes behaviour that a test can check.** Anything not written here is the owning workstream's decision.

## Status

| File | Covers | Status |
|---|---|---|
| [manifest.md](manifest.md) | `mud.toml` schema, dependencies, layout conventions, the target model | Implemented (M1) |
| [workspace.md](workspace.md) | `[workspace]`: several packages as one build, its members, one graph, `-p` | Implemented (first version) |
| [generated-cmake.md](generated-cmake.md) | What `mud` writes into `.mud/`, and how dependencies reach the project | Implemented (M1, native mode); wrapped mode in [wrapped.md](wrapped.md) |
| [toolchain.md](toolchain.md) | Compiler detection, build profile, toolchain file, search restrictions, build environment, managed tools | Implemented (M1; the Windows parts in M2) |
| [install.md](install.md) | `mud install`: what goes where, the CMake package and `.pc` file of a library, shared libraries of the store | Implemented (first step) |
| [cli.md](cli.md) | Commands, flags, output, exit codes, environment variables | Implemented (M1) |
| [testing.md](testing.md) | Test layers, harness, fixture libraries, corpus runner, merge gate | Implemented (M1) |
| [store.md](store.md) | `~/.mud` layout, sources, locks, build key, building an entry | Implemented (M1; the Windows parts in M2) |
| [wrapped.md](wrapped.md) | Wrapped mode: driving a project's own `CMakeLists.txt`, with or without a manifest | Implemented (M2) |
| [pure.md](pure.md) | From a CMake project to none: `mud init --pure`, `--pure`, `mud compare` | Implemented |
| [lockfile.md](lockfile.md) | `mud.lock` | Implemented (M1) |
| [interception.md](interception.md) | The CMake dependency hook, the discovery loop, leak checks, target discovery | Implemented (M1) |
| [index.md](index.md) | The built-in library index and the name map | Implemented (M1) |
| [backends.md](backends.md) | Building libraries without a CMake build: `sources` and `commands` | Implemented (M2) |

The milestone 1 contracts were written from the interception spike ([`spikes/interception/REPORT.md`](../../spikes/interception/REPORT.md)). Where they say "to be proven in milestone 1", the spike did not run that rule.

## Names

The project is called mudskipper and its command is `mud`. Every name derived from that (binary, manifest, lockfile, project folder, home folder, environment prefix, the hook's file and variable names, the metadata file of a store entry) is defined once in `src/util/names.hpp`. Code never spells these as string literals anywhere else, so a rename is one file plus docs and tests.

## Modules and ownership

Each module is one directory under `src/` with one public header named after it. A workstream owns its directory and its tests under `tests/unit/<module>/`.

| Module | Public header | Responsibility |
|---|---|---|
| `util` | `util/*.hpp` | Errors, process spawning, files, hashing, status output, names, file locks, embedded files |
| `spec` | `spec/spec.hpp` | The shared words for a dependency: a pinned source, per-package settings, versions |
| `manifest` | `manifest/manifest.hpp` | Parse and validate `mud.toml` into `Manifest`; add and remove a dependency line in its text |
| `model` | `model/package.hpp` | Apply layout conventions: `Manifest` + files on disk → `Package` (the list of targets) |
| `index` | `index/index.hpp` | The built-in index, the name map, URL normalisation |
| `lockfile` | `lockfile/lockfile.hpp` | Read and write `mud.lock` |
| `store` | `store/store.hpp` | Layout of the per-user folder, the build key, entry metadata, the steps that make an entry exist whole or not at all |
| `source` | `source/source.hpp` | Resolve a tag or branch to a commit; fetch a pinned source |
| `toolchain` | `toolchain/toolchain.hpp` | Find the compiler and SDK, compute the profile, write the toolchain file, the build environment, provide CMake and Ninja |
| `intercept` | `intercept/intercept.hpp` | The hook (`mud-hook.cmake`), what it is told and what it reports, the allowlists |
| `inspect` | `inspect/inspect.hpp` | Target discovery, target selection (`default_targets`, `select_targets`), the leak checks |
| `gen` | `gen/gen.hpp` | `Package` + what its dependencies export → text of the generated CMake files. A pure function |
| `deps` | `deps/deps.hpp`, `deps/unbuilt.hpp` | The dependency engine: lockfile upkeep, the discovery loop, building entries; `add`, `remove`, `update`. And the libraries of `mud.toml` that are not built: how each is found, and what is said of it |
| `driver` | `driver/driver.hpp` | Write generated files, run CMake configure and build, run binaries and tests |
| `cli` | `cli/cli.hpp` | Argument parsing, command dispatch, all user-facing text |

Allowed dependencies between modules. A module may include the public headers of the modules in its row, and of everything those may include:

| Module | May include |
|---|---|
| `util` | nothing |
| `spec`, `toolchain` | `util` |
| `manifest`, `index`, `lockfile`, `store` | `spec` |
| `model` | `manifest` |
| `source` | `store` |
| `intercept` | `toolchain` |
| `inspect` | `intercept`, `store` |
| `gen` | `model`, and the types of `toolchain` |
| `deps` | `manifest`, `index`, `lockfile`, `source`, `inspect`, `gen` (to write the build of a library that is a `mud` project) |
| `driver` | `deps`, `gen` |
| `cli` | `driver` |

```
cli → driver → deps → inspect → intercept → toolchain → util
                      inspect → store → spec → util
               deps → source → store
               deps → index, lockfile, manifest → spec
               deps → gen
      driver → gen → model → manifest
```

Nothing includes `cli`. `gen` may use the types in `toolchain/toolchain.hpp` but calls none of its functions. `store` starts no process; `index`, `lockfile` and `spec` touch no file except through `load_*` and `save_*`. Only `deps` and `driver` start CMake builds; `inspect` starts CMake for its probe and `source` starts `git`.

## Code rules

- C++23. The only C++23 library feature relied on is `std::expected`. Must build with GCC 13, Apple Clang 16 and MSVC 19.38 or newer, and with Clang 19 or newer on Linux (earlier Clang cannot use `std::expected` from libstdc++; Clang 17 works with libc++).
- Functions that can fail return `mud::Result<T>` (`util/result.hpp`). No exceptions cross a module boundary; a module that uses a throwing library catches at its edge.
- No global mutable state. Paths are `std::filesystem::path`. Every child process goes through `util/process.hpp`.
- An `Error` carries a one-line `message` and an optional `help` line saying what the user should do. Modules write the text; only `cli` prints it.
- Vendored libraries live in `third_party/`, one folder each with its licence. Adding one is a contract change. TOML is read with toml++, JSON with nlohmann/json, zip and gzip with miniz, and bzip2, xz and zstd with their own decoders, so that `mud` unpacks archives without another program ([store.md](store.md), "Sources"). `third_party/README.md` says where each comes from.
- The bootstrap build globs `src/**/*.cpp` and `tests/unit/**/*.cpp`, so adding a file never touches a shared build file.
- **Embedded files.** The bootstrap build compiles the files of `index/` that `mud` reads ([index.md](index.md), "Layout"), every `*.cmake` file under `src/` and every `*.txt` file under `docs/help/` (the pages of `mud help <topic>`, [cli.md](cli.md)) into the binary, byte for byte, each under its path relative to the repository root with `/` separators. Code reads them through `util/embedded.hpp`. The sets are globbed, so adding an index file, a CMake file or a help page touches no shared build file either.
- The bootstrap build gives the unit binary the `cmake` and `ninja` it was configured with, as `MUD_TEST_CMAKE` and `MUD_TEST_NINJA` ([testing.md](testing.md)).
- Canonical JSON, wherever a hash is taken of it (profile key, build key): object keys sorted, no whitespace, UTF-8.
