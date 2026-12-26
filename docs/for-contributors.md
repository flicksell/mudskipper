# For contributors

How to work on `mud` itself: the specification, the tests, the documentation site and the notes. To add a library to the index, see [Index entries](contributing-to-index.md).

## Contracts

The specification of `mud` is in `docs/contracts/`. The code follows it: when behaviour changes, change the contract first.

| Contract | Specifies |
|---|---|
| [Overview](contracts/README.md) | The modules and the rules for code |
| [Manifest](contracts/manifest.md) | `mud.toml`, folder layout, targets |
| [Command line](contracts/cli.md) | Commands, output, exit codes, environment variables |
| [Workspaces](contracts/workspace.md) | Several packages in one build |
| [Lockfile](contracts/lockfile.md) | `mud.lock` and what is checked in it |
| [Library index](contracts/index.md) | `registry/`, how layers of settings combine, `mud-package.toml` |
| [Build backends](contracts/backends.md) | `sources` and `commands` recipes |
| [Store](contracts/store.md) | The per-user folder, sources, build keys, locks |
| [Toolchain](contracts/toolchain.md) | Compiler detection, build profile, environment |
| [Dependency interception](contracts/interception.md) | How lookups are answered, trimming, leak checks |
| [Existing CMake projects](contracts/wrapped.md) | Open and isolated builds, `FetchContent`, `mud init` |
| [Generated CMake](contracts/generated-cmake.md) | `.mud/` and the files in it |
| [Testing](contracts/testing.md) | The kinds of tests and their rules |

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

## Notes

[`docs/notes/`](notes/) holds design notes and the records of larger runs, each as of its date. The contracts say what holds.

[`PLAN.md`](../PLAN.md) has the roadmap.
