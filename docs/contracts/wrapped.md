# Wrapped mode

Status: Implemented (M2, macOS and Linux).

Wrapped mode drives a project that has its own `CMakeLists.txt`, unchanged. The project's file stays the true root: everything in it behaves as before. `mud` adds its toolchain file, its dependency hook, and one generated file that is included right after the project's first `project()` call. A project can adopt `mud` in stages and stop at any of them:

1. No manifest: `mud build`, `run`, `test` and `clean` drive the project's CMake.
2. A manifest with `[cmake] root`: options and dependencies; the project's CMake is untouched.
3. Some targets in `mud.toml`, linking targets still defined in CMake, and the reverse.
4. Mostly `mud.toml`, with leftover CMake in `build.cmake`.

Everything not stated here is as in native mode ([generated-cmake.md](generated-cmake.md), [toolchain.md](toolchain.md), [cli.md](cli.md)).

## Choosing the mode

`mud` looks for `mud.toml` from the starting folder (the current folder, or `-C`) upwards, as before. Then the first row that applies:

| Found | Mode | Project root |
|---|---|---|
| `mud.toml` with `cmake.root` | Wrapped, with a manifest | The folder of `mud.toml` |
| `mud.toml` without `cmake.root`, and a file `CMakeLists.txt` beside it | Error, exit 2 (below) | |
| `mud.toml` without `cmake.root` | Native, unchanged | The folder of `mud.toml` |
| No `mud.toml`, and a file `CMakeLists.txt` in the starting folder | Wrapped, without a manifest | The starting folder |
| Neither | The usual "no `mud.toml` found" error, exit 2 | |

- Without a manifest only the starting folder is looked at: run `mud` in the folder of the project's top-level `CMakeLists.txt`. When neither is found, the help mentions `mud init`, `mud new <name>`, and running in a folder with a `CMakeLists.txt`.
- Without a manifest, `mud init` writes a wrapped manifest (`[package]` with `--name`, else the first `project()` call when it is a valid package name, else the folder name; `[cmake] root = "CMakeLists.txt"`) and `.gitignore`, with no starter source files.
- Without a manifest, `mud add` creates the same wrapped manifest, adds the dependency, and prints a `Creating` status line for `mud.toml` before `Adding`. `remove` and `update` still need `mud.toml` and give the usual error.
- The mixed case is an error and not a silent choice, because either guess builds something other than what the user may expect. Message: ``CMakeLists.txt is beside mud.toml, which has no `cmake.root` ``. Help: ``add `root = "CMakeLists.txt"` under [cmake] to build it in wrapped mode, or remove CMakeLists.txt to build from mud.toml alone``.

### Without a manifest

The project behaves as a manifest with only `[package]` and `[cmake] root = "CMakeLists.txt"`, except:

- Its name, in status lines and messages, is the project root's folder name; it has no version. The title of status lines is `<name> (<profile>)`.
- `cpp` is 20, the manifest's default: the toolchain file's `CMAKE_CXX_STANDARD` default, which a project that sets its own keeps.
- No dependencies, no targets of `mud`'s, and no `build.cmake`: a file of that name belongs to the project.

## Manifest

Two keys in `[cmake]` ([manifest.md](manifest.md)):

| Key | Type | Meaning |
|---|---|---|
| `root` | string | The project's top-level `CMakeLists.txt`, a path as every manifest path. Its folder is the CMake source folder. Its file name must be `CMakeLists.txt` |
| `conventions` | boolean, default `false` | Apply the layout conventions in wrapped mode. Only with `root` |

Errors, exit 2:

| Situation | Message |
|---|---|
| `root` whose file name is not `CMakeLists.txt` | ``mud.toml:<line>: `cmake.root` must name a file called CMakeLists.txt: `<path>` `` |
| `conventions` without `root` | ``mud.toml:<line>: `cmake.conventions` needs `cmake.root` `` |
| `root` names no file | ``the file named by `cmake.root` does not exist: `<path>` `` |

Everything else in the manifest means what it means in native mode. `[cmake].options` are passed as `-D` on the project's configure. `[dependencies]` are fetched, built and pinned as usual, and the project's own `find_package` calls for them are answered from the store by the hook, so the project's CMake needs no change and whatever it used before (a submodule, `FetchContent`, a system package) can be removed by its owner.

### Targets

- **Without `conventions = true`, nothing is discovered**: only `[lib]`, `[[bin]]` and `[[test]]` tables make targets, so a project's existing `src/`, `include/` and `tests/` folders are never turned into targets by surprise. `[lib]` then has no default sources and no default include folder: `[lib].sources` and `[lib].include` say what it has, and a `[lib]` with neither is a header-only library with no include folder.
- **With `conventions = true`**, the layout conventions of [manifest.md](manifest.md) apply exactly as in native mode.
- A wrapped project with no targets of `mud`'s is valid: `mud.toml` then holds only options and dependencies.
- Names, kinds and what links what are the target model of [manifest.md](manifest.md): library `<pkg>` with alias `<pkg>::<pkg>`, executables `bin_<name>`, tests `test_<name>`.
- A `mud.toml` target links a target of the project's CMake, and the reverse, with `target_link_libraries`, in `build.cmake` or in the project's CMake. `mud`'s targets exist from the first `project()` call on, before the project's own; a target name that is not defined yet may be linked, because CMake resolves names at generate time. A name used by both is CMake's own error.

## Generated files

```
.mud/gen/mud-targets.cmake   always, in wrapped mode
.mud/gen/mud-deps.cmake      when the manifest has dependencies, as in native mode
```

There is no `.mud/gen/CMakeLists.txt`. `gen` stays a pure function; the rules for generated text in [generated-cmake.md](generated-cmake.md) (header line, no absolute paths, quoting, order) apply.

### `mud-targets.cmake`

Included through `CMAKE_PROJECT_INCLUDE`, which CMake includes at the end of every `project()` call. In this order:

1. Header line.
2. A guard: `return()` unless `PROJECT_IS_TOP_LEVEL`, and `return()` when the global property `MUD_WRAPPED_INCLUDED` is set; then it is set. The rest therefore runs once, after the first `project()` call of the top-level `CMakeLists.txt`.
3. `MUD_PROJECT_DIR`, computed as in native mode.
4. The toolchain check (below).
5. `MUD_PACKAGE_NAME` and `MUD_PACKAGE_VERSION`.
6. `enable_language(CXX)` when a target of `mud`'s has a C++ source, `enable_language(C)` when one has a C source.
7. `include("${CMAKE_CURRENT_LIST_DIR}/mud-deps.cmake")` when the manifest has dependencies.
8. The targets, exactly as in native mode (library, executables, tests).
9. `enable_testing()` and the `add_test` lines, when there are tests.
10. `MUD_LIB`, `MUD_BINS`, `MUD_TESTS`, `MUD_TARGETS`.
11. When there are targets: the `[build]` settings loop of native mode, which also sets on each target, as target properties, the language standard (`CXX_STANDARD`, `CXX_STANDARD_REQUIRED ON`, `CXX_EXTENSIONS OFF`, and the `C_*` three when `package.c` is set) and the output folders of native mode (`${CMAKE_BINARY_DIR}/bin` for programs, `${CMAKE_BINARY_DIR}/lib` for libraries), so that `bin_<name>`, whose file is called `<name>`, cannot collide with a target of the project called `<name>`.
12. When the escape-hatch script exists: `cmake_language(DEFER CALL include "${MUD_PROJECT_DIR}/<script>")`, so that it runs at the end of the project's top-level `CMakeLists.txt` and sees the project's targets as well as `mud`'s.

What native mode sets for the whole project is **not** set: no `CMAKE_CXX_STANDARD`, no `CMAKE_*_OUTPUT_DIRECTORY`, no `CMAKE_CXX_SCAN_FOR_MODULES`. The project's own settings are left as they are.

The variables of [generated-cmake.md](generated-cmake.md), "Variables available to `build.cmake`", are set in the top-level directory, so the project's CMake can use them after its first `project()` call too.

### The toolchain check

A project that replaces `mud`'s toolchain file loses the compiler, the search restrictions and the ABI match. The generated file compares `CMAKE_TOOLCHAIN_FILE` with `${MUD_PROJECT_DIR}/.mud/toolchain/${MUD_PROFILE}.cmake`, both with symbolic links resolved. When they differ it writes the error to `.mud/build/<profile>/mud-error.txt` (the message on the first line, the help on the second) and stops with `message(FATAL_ERROR)`. `mud` deletes that file before each configure; when a configure fails and the file exists, the error is that file's, exit 2:

- message: ``the project replaced mud's toolchain file with `<path>` ``
- help: ``remove the line that sets CMAKE_TOOLCHAIN_FILE, or guard it with `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`: mud's toolchain file chooses the compiler and where packages are found``

## Checks before configuring

`mud` reads the top-level `CMakeLists.txt` before the first configure and whenever it changes. It reads commands, skipping comments, quoted and bracket arguments, and the bodies of `function` and `macro`. Each check below fails with exit 2 unless stated, before anything is fetched or configured. `<file>` is the root's path relative to the project root.

| Check | Message | Help |
|---|---|---|
| No `project()` command in the file | ``<file> has no project() call`` | ``mud adds its targets after the first project() call of the top-level CMakeLists.txt: call project() there`` |
| Before the first `project()`, outside any `if`, `foreach` or `while` block: `set(CMAKE_TOOLCHAIN_FILE ...)` | ``<file> sets CMAKE_TOOLCHAIN_FILE before project(), which would replace mud's toolchain file`` | The toolchain check's help |
| The same for `CMAKE_C_COMPILER` or `CMAKE_CXX_COMPILER` | ``<file> sets <variable> before project(), which would replace mud's compiler`` | ``remove the line: mud chooses the compiler, and the CC and CXX environment variables choose another`` |
| The first `cmake_minimum_required(VERSION <min>[...<max>])` asks for a `<min>` newer than `mud`'s CMake. Exit 1 | ``<file> requires CMake <min> or newer, and mud's CMake is <version>`` | ``set MUD_CMAKE to a newer cmake`` |

A conditional `set` is left to the toolchain check, which sees what really happened: `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)` around it, as vcpkg users write, is fine because `mud`'s is always defined.

## Configure command

As in [toolchain.md](toolchain.md), "Configure command", with these differences:

```
<cmake> -S <folder of cmake.root> -B .mud/build/<profile> -G Ninja
        ... every argument of native mode up to --no-warn-unused-cli ...
        -DCMAKE_PROJECT_INCLUDE=.mud/gen/mud-targets.cmake
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5
        --no-warn-unused-cli
        -D<each [cmake].options entry>
```

- `CMAKE_POLICY_VERSION_MINIMUM` is there for the reason it is on dependency configures: many projects declare a minimum that CMake 4 has dropped. It changes nothing for a project that declares 3.5 or newer.
- Before configuring, `mud` writes an empty file `.mud/build/<profile>/.cmake/api/v1/query/client-mud/codemodel-v2`, its CMake File API query. A build directory whose reply is missing is configured again.
- A build directory configured for another source folder (switching between native and wrapped, or changing `root`) is started afresh, as after a move.
- The input hash of [generated-cmake.md](generated-cmake.md), "Regeneration", also covers the bytes of the top-level `CMakeLists.txt`. Changes to the project's other CMake files are noticed by CMake itself, which re-runs its configure during the build.
- When a wrapped configure fails because a required `find_package` or `FetchContent_MakeAvailable` lookup was not provided, `mud` reads the hook's request log and replaces CMake's output with a one-line error (exit 1): when the name or declared URL maps to a library in the index, the error names it and gives `mud add <name>`; when it maps to nothing, the error says so and suggests `mud add <name> --git <url>` (or `--url <url>` for an archive). When a `FetchContent` dependency has already been added, the hook answers it from the store without downloading.

## Commands

**`mud build`** configures when needed, builds every target of the default `all`, and copies `compile_commands.json` to the project root, as in native mode.

**`mud run`** builds, then runs one executable of the project, `mud`'s or the project's own:

- The executables are read from the File API reply: every target of type `EXECUTABLE`, each with its target name and its file.
- Without `--bin`, the choice is among those whose file is not the program of a CTest test (test programs and `mud.toml` tests are not what `run` means), or among all of them when that leaves none. With one, it runs; with several, or none, it is the usual usage error of [cli.md](cli.md) (exit 2), whose help lists the target names of that choice, sorted.
- `--bin <name>` picks any executable, a test's program included, by target name, else by file name. An unknown name is the usual usage error, whose help lists every executable.
- These errors are found after building, because the targets are known only then.
- An executable the default build skipped (`EXCLUDE_FROM_ALL`) is built before it is run.
- The program runs from the user's current folder, as in native mode; `Running` names its path relative to the project root.

**`mud test`** builds, then runs CTest in the build directory as in native mode. The tests are what CTest lists: the project's and those of `mud.toml`. Names are matched exactly against them, after building; an unknown name is the usual usage error. With no tests at all it prints `Testing no tests` and exits 0. The project's tests run in the folder their `add_test` gives; `mud`'s in the project root.

**`mud clean`** works without a manifest too: it empties `.mud/` and removes the root `compile_commands.json`, as in native mode.
