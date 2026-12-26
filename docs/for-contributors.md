# For contributors

Internal specifications, measurement notes, test suites, and site generator for contributors working on `mud`.

## Binding contracts

Every module boundary in `src/` is specified by a contract in `docs/contracts/`. Code follows the contract; update the contract first when behaviour changes.

- [Contracts overview and module map](contracts/README.md)
- [Manifest (`mud.toml`)](contracts/manifest.md) — schema, layout conventions, overrides, and targets
- [Command line](contracts/cli.md) — commands, flags, status output, exit codes, environment variables
- [Generated CMake](contracts/generated-cmake.md) — `.mud/gen/` layout, `mud-deps.cmake`, regeneration
- [Toolchain and build profile](contracts/toolchain.md) — compiler detection, profile key, toolchain file, search restrictions, build environment, managed tools
- [Store](contracts/store.md) — `~/.mud` layout, sources, submodules, locks, build key, install staging, `.mud-meta.json`
- [Lockfile (`mud.lock`)](contracts/lockfile.md) — format, source strings, upkeep rules
- [Dependency interception](contracts/interception.md) — `mud-hook.cmake`, `find_package` and `FetchContent_MakeAvailable`, allowlists, trimming, discovery loop, leak checks, target discovery
- [Built-in index](contracts/index.md) — `registry/` format, shared repositories, URL normalization, name map, `installs.txt`
- [Build backends](contracts/backends.md) — `deps`, `sources`, and `commands` recipes
- [Wrapped mode](contracts/wrapped.md) — open and isolated wrapped builds, adoption, `FetchContent` declarations
- [Testing](contracts/testing.md) — unit, golden, end-to-end, and corpus testing rules

See also [`PLAN.md`](../PLAN.md) for the milestone roadmap and architecture overview.

## Measurement notes

Measured results on real libraries and open-source projects live in `docs/notes/`:

- [Like CMake](notes/like-cmake.md) — open-by-default wrapped builds compared against plain CMake
- [Held-out projects, second draw](notes/held-out-2.md) — 40 unseen CMake projects built with plain CMake and `mud build` across Linux, Windows, and macOS, plus `mud add` trials
- [Held-out projects, third draw](notes/held-out-3.md) — 40 more unseen projects, plain CMake against `mud build`, and whether `mud add` really moves a library in them
- [Held-out projects](notes/held-out-projects.md) — 40 unseen projects built strictly isolated, with findings and fixes
- [Wrapped mode measurement](notes/wrapped-projects.md) — 75 open-source CMake projects in wrapped mode
- [Recipe size and cross-platform index results](notes/recipe-size.md) — 144-entry table, bare-build measurements with and without trimming, and entry sizes
- [Windows port notes](notes/m2-windows.md) — MSVC detection, `vcvarsall.bat` capture, UTF-8, `commands` recipes, 193-entry sweep, and remaining Windows limits
- [Corpus on Linux and macOS](notes/corpus-linux-macos.md) — top 50 C++ libraries across minimal Linux, loaded Linux, Linux arm64, and macOS arm64
- [Workspaces](notes/workspaces.md) — why a workspace is one build, and what its first version leaves out
- [Release packaging](notes/release.md) — release binary builds, installers, and verification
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
- Run the unit tests in parallel: `python3 tests/unit/run.py build/mud_unit`
- Run one e2e file: `python3 tests/e2e/run.py --mud build/mud --file test_deps_cli.py`
- Update golden test outputs after an intentional `gen` change: `MUD_UPDATE_GOLDEN=1 ./build/mud_unit`
- Run the library corpus runner on selected entries (needs network): `python3 tests/corpus/run.py --mud build/mud --only fmt,zlib`

To add a library to the index, see [Contributing an entry to the index](contributing-to-index.md).

## Building and checking the documentation site

The static documentation site is generated from `docs/` and `registry/` by [`site/build.py`](../site/build.py) (Python 3.11+ standard library only). Pages link relative to each other, so a built page can also be opened as a file:

```sh
python3 site/build.py --out _site --check
```

To preview locally in a browser, pass `--serve` instead of `--check`.

Each library of the index has a page, written by [`site/libraries.py`](../site/libraries.py) from its entry, `registry/installs.txt`, its example program in `tests/corpus/`, and two more files:

- **`docs/libraries/<name>.md`**, optional: notes and warnings by hand, shown under "Notes". Keep it short, start headings at `###`, and state only what a note, a run or the entry shows. Links are relative to `docs/libraries/`, where `<other>.md` is the page of another library.
- **`site/status.json`**: what the Library Corpus measured for each library on each system. [`site/status.py`](../site/status.py) writes it from finished runs of the workflow (it needs `gh`), and it is never edited by hand. What each field means is at the top of that program:

```sh
python3 site/status.py <run id> [<run id>...]
```

A run may hold any part of the index: the newest measurement of each library and system stays. A page shows a result only while the entry and its example program are as they were in that run, so after changing either, run the corpus on that library and add the run. `--check` fails when a page says that a library works where the file does not.
