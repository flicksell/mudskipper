# Work on `mud` itself

This page is for people who want to change `mud`. To add a library, see [Add a library to the index](contributing-to-index.md).

## Build it and run the tests

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Some shorter ways:

| To | Run |
|---|---|
| Run the end-to-end tests side by side | `python3 tests/e2e/run.py --mud build/mud --jobs 0` |
| Run one file of them | `python3 tests/e2e/run.py --mud build/mud --file test_deps_cli.py` |
| Run the unit tests side by side | `python3 tests/unit/run.py build/mud_unit` |
| Update the expected CMake files after you changed `gen` | `MUD_UPDATE_GOLDEN=1 ./build/mud_unit` |
| Build some libraries of the index (needs a network) | `python3 tests/corpus/run.py --mud build/mud --only fmt,zlib` |

## The rules

What `mud` does is written down in `docs/contracts/`, and the code follows it. If you change how something behaves, change its contract first.

| Contract | About |
|---|---|
| [Overview](contracts/README.md) | The modules, and the rules for code |
| [Manifest](contracts/manifest.md) | `mud.toml`, folders, targets |
| [Command line](contracts/cli.md) | Commands, output, exit codes, environment variables |
| [Workspaces](contracts/workspace.md) | Several packages in one build |
| [Lockfile](contracts/lockfile.md) | `mud.lock` |
| [Library index](contracts/index.md) | The files of the index, and `mud-package.toml` |
| [Build backends](contracts/backends.md) | Recipes |
| [Store](contracts/store.md) | Where libraries are kept, and when one is built again |
| [Toolchain](contracts/toolchain.md) | Compilers, build settings, environment |
| [Dependency interception](contracts/interception.md) | How `find_package` and the like are answered |
| [Existing CMake projects](contracts/wrapped.md) | CMake projects, `FetchContent`, `mud init` |
| [Generated CMake](contracts/generated-cmake.md) | `.mud/` and the files in it |
| [Testing](contracts/testing.md) | The kinds of tests |

## The documents

They are the files in `docs/`, and the [website](https://mudbuild.github.io/docs/) is made from them. Check your changes with:

```sh
python3 site/build.py --out _site --check
```

`tests/guides/` types the commands of each page and compares what `mud` prints. To play one page:

```sh
python3 tests/guides/play.py --mud build/mud --out transcripts docs/workspaces.md
```

`mud help <topic>` prints the files in `docs/help/`. Change them together with the page they belong to.

`index/` is a copy of the [index's repository](https://github.com/flicksell/mudskipper-index). `python3 tools/refresh-index.py` takes the newest one.

## Notes

[`docs/notes/`](notes/) has design notes and the results of larger test runs, each from its date. [`PLAN.md`](../PLAN.md) has the plans.
