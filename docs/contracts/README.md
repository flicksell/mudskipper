# Contracts

These files are the seams between workstreams. Work on the modules happens in parallel on separate branches; the contracts are what lets it fit together when it is merged.

## Rules

1. **Code follows the contract.** If an implementation needs to differ, the contract changes first, through the integrator. A workstream never edits a contract in its own branch.
2. **Contracts are frozen just in time.** A contract is frozen before the milestone that builds on it, not earlier, so that what we learn in one milestone can shape the next.
3. **A contract describes behaviour that a test can check.** Anything not written here is the owning workstream's decision.

## Status

| File | Covers | Status |
|---|---|---|
| [manifest.md](manifest.md) | `mud.toml` schema, layout conventions, the target model | Frozen for M0 |
| [generated-cmake.md](generated-cmake.md) | What `mud` writes into `.mud/` | Frozen for M0 |
| [toolchain.md](toolchain.md) | Compiler detection, build profile, toolchain file, managed tools | Frozen for M0 |
| [cli.md](cli.md) | Commands, flags, output, exit codes, environment variables | Frozen for M0 |
| [testing.md](testing.md) | Test layers, harness, merge gate | Frozen for M0 |
| [store.md](store.md) | `~/.mud` layout, sources, build key, locking | Draft, frozen at start of M1 |
| [lockfile.md](lockfile.md) | `mud.lock` | Draft, frozen at start of M1 |
| [interception.md](interception.md) | The CMake dependency hook and the discovery loop | Draft, frozen at start of M1 |
| recipe.md | Recipe and registry format | Written at start of M3 |

## Names

The project is called mudskipper and its command is `mud`. Every name derived from that (binary, manifest, lockfile, project folder, home folder, environment prefix) is defined once in `src/util/names.hpp`. Code never spells these as string literals anywhere else, so a rename is one file plus docs and tests.

## Modules and ownership

Each module is one directory under `src/` with one public header named after it. A workstream owns its directory and its tests under `tests/unit/<module>/`.

| Module | Public header | Responsibility |
|---|---|---|
| `util` | `util/*.hpp` | Errors, process spawning, files, hashing, status output, names |
| `manifest` | `manifest/manifest.hpp` | Parse and validate `mud.toml` into `Manifest` |
| `model` | `model/package.hpp` | Apply layout conventions: `Manifest` + files on disk → `Package` (the list of targets) |
| `toolchain` | `toolchain/toolchain.hpp` | Find the compiler, compute the profile, write the toolchain file, provide CMake and Ninja |
| `gen` | `gen/gen.hpp` | `Package` → text of the generated CMake files. A pure function |
| `driver` | `driver/driver.hpp` | Write generated files, run CMake configure and build, run binaries and tests |
| `cli` | `cli/cli.hpp` | Argument parsing, command dispatch, all user-facing text |

Allowed dependencies between modules (an arrow means "may include"):

```
cli → driver → gen → model → manifest → util
              driver → toolchain → util
```

Nothing includes `cli`. `gen` may use the types in `toolchain/toolchain.hpp` but calls none of its functions.

## Code rules

- C++23. The only C++23 library feature relied on is `std::expected`. Must build with GCC 13, Apple Clang 16 and MSVC 19.38 or newer, and with Clang 19 or newer on Linux (earlier Clang cannot use `std::expected` from libstdc++; Clang 17 works with libc++).
- Functions that can fail return `mud::Result<T>` (`util/result.hpp`). No exceptions cross a module boundary; a module that uses a throwing library catches at its edge.
- No global mutable state. Paths are `std::filesystem::path`. Every child process goes through `util/process.hpp`.
- An `Error` carries a one-line `message` and an optional `help` line saying what the user should do. Modules write the text; only `cli` prints it.
- Vendored libraries live in `third_party/`, one folder each with its licence. Adding one is a contract change.
- The bootstrap build globs `src/**/*.cpp` and `tests/unit/**/*.cpp`, so adding a file never touches a shared build file.
