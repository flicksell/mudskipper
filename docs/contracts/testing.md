# Testing

Status: frozen for M0.

Agents merge without a human reading every diff, so the tests decide whether a change is correct. A workstream is not done until its tests exist and pass.

## Layers

| Layer | Where | Written in | Tests |
|---|---|---|---|
| Unit | `tests/unit/<module>/*.cpp` | C++ with doctest | One module through its public header |
| Golden | `tests/golden/<case>/` | Data files, run by a unit test | `gen` output, byte for byte |
| End to end | `tests/e2e/test_*.py` | Python 3 standard library `unittest` | The real `mud` binary on fixture projects |
| Library corpus | M3 | | Every registry recipe |
| Project corpus | M2 | | Real CMake projects in wrapped mode |

## Running

```
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

CTest runs two tests: `unit` (the `mud_unit` binary) and `e2e` (`python3 tests/e2e/run.py --mud <path to mud>`).

## Golden tests

Each case is a folder:

```
tests/golden/<case>/
  project/            a mud.toml and the files that layout conventions look at (may be empty files)
  expected/           the files gen must produce, e.g. CMakeLists.txt
```

One unit test walks every case, runs `manifest` → `model` → `gen`, and compares bytes. Running the unit binary with `MUD_UPDATE_GOLDEN=1` rewrites `expected/`; the diff is then reviewed like code.

A case whose `project/` must be rejected has `expected/error.txt` containing a substring of the expected error message.

## End-to-end tests

`tests/e2e/mudtest.py` provides a `MudTestCase` base class:

- `self.project(fixture)` copies `tests/fixtures/<fixture>/` to a fresh temporary folder and returns its path.
- `self.mud(*args, cwd=...)` runs the binary and returns exit code, stdout and stderr.
- Each test gets its own `MUD_HOME` in a temporary folder. The real `~/.mud` is never touched.
- `MUD_CMAKE` and `MUD_NINJA` are set from the machine's own tools when present, so tests do not download anything. Tests that exercise downloading are marked with `@network` and skipped unless `MUD_TEST_NETWORK=1`.

Fixtures are small, each exercising one thing, and each checks behaviour by running what was built, not by inspecting generated files.

## Rules

- No test depends on another test or on run order.
- No test needs the network unless marked.
- No test writes outside its temporary folder.
- Tests assert on exit codes and on stable substrings of messages, never on timing.
- A bug fix comes with a test that fails without it.

## Merge gate

A change merges into the integration branch when the bootstrap build has no warnings-as-errors failures and `ctest` passes on every platform in the matrix for the current milestone:

| Milestone | Matrix |
|---|---|
| M0, M1 | macOS (Apple Clang), Linux (GCC), Linux (Clang) |
| M2 onward | plus Windows (MSVC), Windows (clang-cl) |
