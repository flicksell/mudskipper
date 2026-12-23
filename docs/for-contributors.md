# For contributors

This page points to the internal specifications, measurement notes, test suites, and site generator for contributors working on `mud` itself.

## Binding contracts

Every module boundary in `src/` is specified by a contract in `docs/contracts/`. Code follows the contract; when behaviour needs to change, update the contract first.

- [Contracts overview and module map](contracts/README.md)
- [Manifest (`mud.toml`)](contracts/manifest.md) — schema, layout conventions, overrides, target model
- [Command line](contracts/cli.md) — commands, flags, status output, exit codes, environment variables
- [Generated CMake](contracts/generated-cmake.md) — `.mud/gen/` layout, `mud-deps.cmake`, regeneration
- [Toolchain and build profile](contracts/toolchain.md) — compiler detection, profile key, toolchain file, search restrictions, build environment, managed tools
- [Store](contracts/store.md) — `~/.mud` layout, sources, submodules, locks, build key, install staging, `.mud-meta.json`
- [Lockfile (`mud.lock`)](contracts/lockfile.md) — format, source strings, upkeep rules
- [Dependency interception](contracts/interception.md) — `mud-hook.cmake`, `find_package` and `FetchContent_MakeAvailable`, allowlists, discovery loop, leak checks, target discovery
- [Built-in index](contracts/index.md) — `registry/` format, shared repositories, URL normalization, name map
- [Build backends](contracts/backends.md) — `sources` and `commands` recipes for libraries without CMake
- [Wrapped mode](contracts/wrapped.md) — driving existing `CMakeLists.txt` projects and `FetchContent` declarations
- [Testing](contracts/testing.md) — unit, golden, end-to-end, and corpus testing rules

See also [`PLAN.md`](../PLAN.md) for the milestone roadmap and architecture overview.

## Measurement notes

Measured results on real libraries and real open-source projects live in `docs/notes/`:

- [Recipe size and cross-platform index results](notes/recipe-size.md) — all 144 indexed libraries on Windows, Linux x86-64 minimal, and macOS (with index entries and bare)
- [Corpus on Linux and macOS](notes/corpus-linux-macos.md) — top 50 C++ libraries across minimal Linux, loaded Linux, Linux arm64, and macOS arm64
- [Wrapped mode measurement](notes/wrapped-projects.md) — 45 real open-source CMake projects in wrapped mode
- [Held-out projects](notes/held-out-projects.md) — 40 projects chosen by a rule and built once, with nothing fixed afterwards
- [Held-out projects, second draw](notes/held-out-2.md) — 40 more, each built with plain CMake and with `mud build` on the same machine
- [Windows port notes](notes/m2-windows.md) — MSVC detection, `vcvarsall.bat` capture, UTF-8, locks, and known Windows defects
- [Acceptance checks](notes/acceptance.md)
- Milestone 1 corpus notes: [part A](notes/m1-corpus-a.md), [part B](notes/m1-corpus-b.md), [part C](notes/m1-corpus-c.md), [part D](notes/m1-corpus-d.md)

## Running the tests

Build `mud` and `mud_unit`, then run unit, golden, and end-to-end tests through CTest:

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Useful test options:

- Run end-to-end tests in parallel: `python3 tests/e2e/run.py --mud build/mud --jobs 0`
- Run one e2e file: `python3 tests/e2e/run.py --mud build/mud --file test_deps.py`
- Update golden test outputs after an intentional `gen` change: `MUD_UPDATE_GOLDEN=1 ./build/mud_unit`
- Run the library corpus runner on selected entries (needs network): `python3 tests/corpus/run.py --mud build/mud --only fmt,zlib`

To add a library to the built-in index, see [Contributing an entry to the index](contributing-to-index.md).

## Building and previewing the documentation site

The static documentation site is generated from `docs/` and `registry/` by a single Python 3 standard-library script ([`site/build.py`](../site/build.py)):

```sh
python3 site/build.py --serve
```

To build into `_site/` and run link and `mud`-session checks without starting a server:

```sh
python3 site/build.py --out _site --check
```
