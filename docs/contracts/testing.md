# Testing

Status: Implemented (M1).

The tests decide whether a change is correct. A workstream is not done until its tests exist and pass.

## Layers

| Layer | Where | Written in | Tests |
|---|---|---|---|
| Unit | `tests/unit/<module>/*.cpp` | C++ with doctest | One module through its public header |
| Golden | `tests/golden/<case>/` | Data files, run by a unit test | `gen` output, byte for byte |
| End to end | `tests/e2e/test_*.py` | Python 3 standard library `unittest` | The real `mud` binary on fixture projects and fixture libraries |
| Library corpus | `tests/corpus/run.py` | Python 3 standard library | Real libraries from `corpus/libraries.toml`. Not part of `ctest`; needs the network |
| Adoption | `tests/adoption/projects.py` | Python 3 standard library | Real projects moved to `mud` a step at a time, beside plain CMake ("Adoption workflow", below). Not part of `ctest`; needs the network |
| Guides | `tests/guides/play.py` | Python 3 standard library | The pages of the documents, played as their readers play them ("The pages", below). Those that need no network are part of the end-to-end tests (`test_guides.py`); the rest is `guides.yml`, started by hand |
| Another system | `tests/e2e/test_cross.py` | Python 3 standard library `unittest` | fmt and zlib built with a toolchain file for Linux arm64 and for Emscripten, and run; and projects that run programs of their own (`tests/fixtures/generators/`). Skipped unless `MUD_TEST_CROSS` names the case, as `.github/workflows/cross.yml` does, started by hand: it installs the compilers. `test_toolchain_target.py` tests the same rules in every CI run, with a file that names this machine's system |
| Project corpus | `tests/sweep/run.py` | Python 3 standard library | Real CMake projects from `tests/sweep/projects.toml` in wrapped mode, beside plain CMake. Not part of `ctest`; needs the network |
| Speed | `tests/sweep/speed.py` | Python 3 standard library | What `mud` adds to the configure and the builds of a few of those projects, timed beside plain CMake (`speed.yml`, started by hand). Not part of `ctest`; needs the network. That a cost stays gone is a matter of the other suites, which count what it was made of (files read, folders gone through, configures) and time nothing |

## Running

```
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

CTest runs two tests: `unit` (the `mud_unit` binary) and `e2e` (`python3 tests/e2e/run.py --mud <path to mud>`).

`tests/e2e/run.py` accepts `-j <n>` / `--jobs <n>` (default `1`; `0` uses the machine's CPU count) to run `test_*.py` modules in parallel subprocesses, scheduling larger files first; it also accepts `--file <name>` and `-k <pattern>`. CI runs the end-to-end suite with `--jobs 0` (and still runs it if unit tests fail).

`tests/unit/run.py <mud_unit>` runs the unit tests a dozen at a time in as many processes as the machine has processors, checks that every test case ran, and lists the slowest. CI uses it: the tests mostly wait for programs they start.

In CI, `.github/actions/build-mud` builds `mud` for every workflow but the release and the compiler matrix, through ccache with the cache kept between runs. ccache takes an object only when the compiler, its arguments and the content of the source and of each header are the same, so an old cache costs time and never a wrong binary. A push to `main` fills the caches that all branches start from; a branch adds its own, which only that branch reads, and a pull request adds none. Windows is built in one job, whose binaries the test jobs take.

Both need `git` on the machine from milestone 1 on, as `mud` itself does for a git dependency.

## The pages

`tests/guides/play.py` takes `README.md`, a page of `docs/` or the `README.md` of an example, types its commands in order in a new folder with a new home folder, writes the files it shows, and compares what `mud` prints with what the page shows. It reads the code blocks with the function that the site's own check uses (`code_blocks` in `site/build.py`).

- **Nothing on a page is changed for the test.** What a page takes as given is made by `pages.py`: a library at `https://example.com`, a project that is there already, the situation of an error.
- **Every line counts.** Where a page has `...`, some lines or a part of one are left out. What differs from day to day and from machine to machine (times, versions, paths, hashes, the names of files on Windows, the order of what runs side by side) is allowed for by the rules at the top of `guide.py`, which hold for every line of every page. A line that differs is no reason for a new rule: the page is wrong, or `mud` is.
- **Every block has a fate.** One that `pages.py` does not know is a problem, and so is an entry of [Troubleshooting](../troubleshooting.md) without its situation: whoever adds one says how to play it. A block that is not played has its reason in the report.
- A command that a page gives in its text (`told`) has to be there word for word.

## Unit tests that run CMake

The hook is CMake code, and target discovery is a CMake project, so their tests have to run CMake. They are unit tests of `intercept` and `inspect`:

- The bootstrap build passes the `cmake` and `ninja` it was configured with to the unit binary, as the definitions `MUD_TEST_CMAKE` and `MUD_TEST_NINJA`. These tests use those and nothing from `PATH`.
- A hook case is a folder `tests/unit/intercept/cases/<case>/` holding a small `CMakeLists.txt`. The test writes the hook's input with `write_hook_state`, configures the case with the hook, and checks `read_requests` and what the project printed. Cases declare `LANGUAGES NONE` wherever they can, so that a case costs a fraction of a second.
- Stand-in packages for these cases are config files written by the test into a temporary prefix. Nothing is built or downloaded.
- One case per row of "Answering `find_package`" and per step of "Answering `FetchContent_MakeAvailable`" in [interception.md](interception.md), one per line of the URL normalisation table in [index.md](index.md), and the proofs that contract lists for the hook: a lookup with `NAMES`, a version the store's copy does not satisfy, a Module-only name under `CMAKE_FIND_PACKAGE_PREFER_CONFIG`, a nested lookup from a config file, a declared URL that matches nothing while the name matches a known package.
- One case proves the thing the first draft got wrong: with a decoy package reachable by CMake's own search, an optional lookup of a name that is not known must end with `<Name>_FOUND` false.

Checked on the pinned CMake as well: at least one CI job configures the bootstrap build with the CMake version `mud` pins (4.5.1), so that these tests run on it and not only on the machine's.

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
- `MUD_INDEX` is `builtin`, so that nothing fetches the index; a test of fetching sets it to a local git repository (`test_index_fetch.py`). The unit tests run with `MUD_INDEX=builtin` too.
- `MUD_CMAKE` and `MUD_NINJA` are set from the machine's own tools when present, so tests do not download anything. Tests that exercise downloading are marked with `@network` and skipped unless `MUD_TEST_NETWORK=1`.

Fixtures are small, each exercising one thing, and each checks behaviour by running what was built, not by inspecting generated files.

## Testing dependencies without the network

Nothing in `ctest` fetches a real library. Dependency behaviour is tested with **fixture libraries**: tiny CMake projects under `tests/fixtures/libs/<lib>/`, each written to show one behaviour (a config package, a `find_package` of another fixture, a `FetchContent` of another fixture, a shared build that ignores `BUILD_SHARED_LIBS`, no install rules, and so on). Each one's function returns a known value, so a test proves which copy was linked by running the program.

`MudTestCase` gains:

| Helper | Does |
|---|---|
| `self.lib_repo(lib, tag="v1", branch="main")` | Copies `tests/fixtures/libs/<lib>/` into `<tmp>/libs/<lib>`, makes it a git repository with one commit, a tag and a branch, and returns its `file://` URL and the commit. In every text file of the copy, `@LIBS@` is replaced by the `file://` URL of `<tmp>/libs`, which is how one fixture names another's repository |
| `self.lib_commit(lib, files)` | Takes a dictionary of relative path to text, writes those files into the repository `lib_repo` made, adds a commit (moving the branch while leaving the tag), and returns the new commit |
| `self.lib_archive(lib)` | Packs the fixture into `<tmp>/archives/<lib>.tar.gz` and returns its `file://` URL and SHA-256 |
| `self.registry(entries)` | Takes a dictionary mapping each package name to a dictionary of its entry's keys ([index.md](index.md)), or to a list of them, one for each version, fills in `name`, writes them as the folders of an index into `<tmp>/registry/` (`patches` and `files` are paths and texts), and makes `self.env()` set `MUD_REGISTRY` to that folder (replacing any earlier call). Returns the folder |
| `self.entries(name)` | Returns the store entries of `name` in this test's `MUD_HOME`, sorted by folder name, as objects with `.path` (the entry folder) and `.meta` (its parsed `.mud-meta.json`). Folders without `.mud-meta.json` are excluded |

The repositories are created at test time because a commit is content: checked-in `.git` folders are not an option, and fixed commits are not needed.

### What must be covered

Each line is at least one end-to-end test. Together they are the offline form of the milestone's exit test.

| Behaviour | The test shows |
|---|---|
| A git dependency by tag, by branch, by `rev`, and with no ref | It builds, links and runs; `mud.lock` holds the commit. Moving the branch changes nothing until `mud update` |
| An archive dependency | It builds; a wrong `sha256` is an error and leaves nothing in the store |
| An index dependency by name | `mud add <name>` writes the manifest line and the lockfile entry without the network; the build uses the index's settings |
| A required `find_package` of another library | The other library is found through the index, built, added to `mud.lock`, and linked although the manifest does not name it |
| An optional `find_package` | Not satisfied when the root manifest does not name the package; satisfied, with a different store entry, when it does. The warning for "in the graph but not named" |
| A `FetchContent` of another library | Answered from the store by URL: the program proves the store's copy was linked. A URL that matches nothing is an error even when the name matches a known package |
| A required lookup that maps to nothing | Exit 1; the message names the dependency and the lookup |
| An optional lookup followed by the library's own fatal error | Promoted, with a warning; the build succeeds |
| `vendor` | A `FetchContent` of something that is no package builds from the pinned source |
| A library that builds a shared library whatever `BUILD_SHARED_LIBS` says | Rejected; accepted with its option set |
| A library asked for as a shared one (`test_shared_libraries.py`) | The program starts from `mud run`, from `mud test` and by hand, with the library linked by target, by file, by name, and loaded while it runs; what cannot be shared is refused |
| `subdir`, `find`, `module-only`, `targets`, `aliases`, `find-variables` | One fixture each that fails without the setting and works with it |
| No install rules; no CMake package; no default target | The errors of [cli.md](cli.md) |
| A leak | A fixture that finds a decoy library outside the allowed roots by a bare `find_library` fails, and the message names the path. The same for a decoy header and for a path exported in a config file |
| The build environment | With `CPATH`, `LIBRARY_PATH`, `CMAKE_PREFIX_PATH`, `PKG_CONFIG_PATH`, `<Name>_ROOT` and `<Name>_DIR` all pointing at a decoy copy that returns another value, the program still prints the store copy's value |
| No downloads inside a dependency build | A fixture that calls `file(DOWNLOAD)` and `FetchContent_Populate` against an HTTP server the test runs on `127.0.0.1` fails, and the server received no request |
| `[dev-dependencies]` | Linked into tests and into nothing else |
| Reuse | A second project with the same dependency prints no `Building` line for it |
| Two processes | Two `mud build` runs started together on two projects that share a dependency both exit 0, and exactly one of them printed `Building` for it. Two started together in one project both exit 0 |
| Recovery | A store entry folder without `.mud-meta.json` is rebuilt. A deleted store entry is rebuilt by the next `mud build` although nothing in the project changed |
| `add`, `remove`, `update` | Every byte of `mud.toml` outside the changed lines is unchanged, comments included; the usage errors of [cli.md](cli.md) |
| A source with `.gitmodules` whose build fails | The help says to list the submodules it needs in `submodules` |
| `submodules`: a listed path, `true`, a path that is not a submodule | Only the listed one at its gitlink; all, recursively, as another source and entry; an error naming the path |

Tests that are *network-marked* (`@network`, skipped unless `MUD_TEST_NETWORK=1`): downloading the managed tools; one smoke test that adds a real library from the built-in index by name, builds it and runs a program that uses it; one that resolves a tag on a real remote. Everything else that touches real libraries is the corpus runner.

### What may not be trusted

What a cloned project, an archive, a lockfile, a library or another user may make `mud` do is stated in the contracts named below, and each rule has a test that breaks it as an attacker would. One file holds the tests of one thing that comes from outside:

| What comes from outside | Tests |
|---|---|
| `mud.lock` ([lockfile.md](lockfile.md), "What an entry may do") | `test_lock_entries.py` |
| The project's folder: a `.mud/` and links in it, the repository around it, a `mud.toml` above it ([generated-cmake.md](generated-cmake.md), "The `.mud` folder") | `test_project_dir.py` |
| Every command twice in a project with a library moved to `mud`: what one leaves in `.mud/`, the next takes. A test of a feature that writes in `.mud/` runs a second command too | `test_second_run.py` |
| An archive, and the files of a git source ([store.md](store.md), "Unpacking") | `test_archives.py`, `tests/unit/util/fetch_test.cpp` |
| Programs with the name of one `mud` starts, and the settings of git ([store.md](store.md), "Running git") | `test_programs.py` |
| The per-user folder: other builds, root, other users, containers, read-only and `noexec` disks ([store.md](store.md)) | `test_deps_trust.py` |
| A library's own `mud-package.toml` ([index.md](index.md), "Trust") | `test_deps_own_file.py` |
| What a build depends on and its key does not say ([store.md](store.md), "Build key") | `test_build_key.py` |
| A pull request, for this repository's own workflows | `test_workflows.py` |
| A console window of Windows, and folders whose names are not ASCII ([cli.md](cli.md), "Output"); `windows_screen.py` reads what such a window shows | `test_windows_console.py` |

A test that needs what only one system has (junctions, device names, containers) is skipped elsewhere with the reason beside it. A test that needs to change the machine (another user's file, a container, a library in `/usr`) runs only on the CI's machines. A rule that does not hold yet is an expected failure with the cause in a comment.

## Library corpus runner

`tests/corpus/run.py` measures the promise the plan rests on: how many of the most-used libraries work. It is not part of `ctest` and does not gate a merge.

```
python3 tests/corpus/run.py --mud build/mud [--top 50 | --all | --only zlib,fmt@11.2.0] [--bare] [--shard I/N] [--out <folder>]
python3 tests/corpus/run.py [selection] [--shard I/N] --list
python3 tests/corpus/run.py --merge <path>... --out <folder>
```

It is the runner of the index's own repository, `index/tools/corpus.py`, on the copy in `index/`, with one selection more: `--top` takes the libraries of ranks 1 to N of `corpus/libraries.toml` that the index has. A name is the newest version of a library, `<name>@<version>` another. `--list` prints the selection and stops. For each:

1. Make a project in a temporary folder with that one dependency and the library's example ([index.md](index.md), "Layout"): a few lines that include a header and call a function, exiting 0. An example with a `CMakeLists.txt` and a `mud.toml` is a CMake project of its own and is built in wrapped mode: extra-cmake-modules, which has nothing to link, and `qttools`, a Qt Widgets application with translations and an SVG that takes its components from three packages. `example.toml` beside it may name more libraries it needs (`deps`), a longer `timeout`, and the `target` a program links.
2. Run `mud add`, `mud build`, then `mud run` (retrying transient network errors up to three times on `add` and `build`). **The library works when all exit 0.**
3. Record, from the project's `mud.lock` and the store: the other packages it pulled in, the `tools_used` and `system_paths` of every entry built, and any shared library the program is linked to outside the platform (`otool -L`, `ldd` kept to the program's own `NEEDED` entries, so that what a platform library loads in turn (libXdmcp's libbsd) is not counted, the import table of the `.exe` on Windows, where a DLL outside `System32` and the compiler's runtime is outside the platform). Each entry built also records what it installed that a project may ask for by name (`installs`: its pkg-config modules and the names directly under its `include` folder) and its default `targets`, which the index's workflows write into its `measured/` ([index.md](index.md), "What versions install"). `results.json` also names the `compiler` that `mud doctor` detects and the `image` of the machine: GitHub's (`ImageOS`, `ImageVersion`), or in a container the distribution.

Rules:

- One `MUD_HOME` per run, in a temporary folder, shared by all libraries of the run so that common dependencies build once. Never the user's.
- The runner exports `MUD_REGISTRY` pointing at `--registry`, else the caller's `MUD_REGISTRY`, else `index/`.
- `--shard I/N` runs 1-based shard `I` of `N` over the selected libraries: slowest first (Qt, gRPC and the others timed in `KNOWN_SECONDS`, a library not attempted counting as nothing), each library goes to the shard with the least work so far. `--merge` combines shard `results.json` files (and any shard `logs/` folders) into one `results.json`, `results.md` and `logs/` under `--out`.
- `--bare` measures the no-recipe case: `MUD_REGISTRY` points at a copy of the index in which every library keeps only its name and the version and source of its newest version, so a dependency is found only under its own name or URL, and the library under test is written with its source and no settings. Libraries with no CMake build, and the slow ones (`BARE_SLOW`: Qt, gRPC, Boost, OpenCV, protobuf, Arrow, Folly), are not attempted. When a library fails, the runner finds which settings of its entry it needs, each step a rebuild with its manifest entry changed: its `targets` (or its example's `target` when mud says it cannot choose one), then all its settings, and then each kind of setting removed in turn, then all its settings with the whole index. The record's `settings` holds the outcome (`none`, `target`, `own_entry`, `dependencies` or `fails`), the kinds needed, and every trial.
- An entry built on some systems only (its `systems`, [index.md](index.md), "Systems") is reported on the others as "skipped (other platform)".
- `--timeout` (default 1800 seconds) bounds each command; a library's `timeout` in its `example.toml` raises it for that library (Qt, gRPC).
- Output: `results.json` and `results.md` in `--out` (one record per library: result, the stage that failed and the first lines of the error, seconds, the disk it took at most and kept, and the facts of step 3), and on stdout a Markdown table followed by one line: `<n> of <total> work`.
- Exit code 0 when the run finished, whatever the count. 1 when the runner itself could not run.

The manual corpus workflow (`.github/workflows/corpus.yml`) takes the libraries (`only`, else `select`: ranks 1 to 50 or all), the modes (`mode`: `default`, `bare` or `both`), the machine kinds (`platforms`) and the number of shards per machine kind and mode (`shards`). The Linux ones run in `ubuntu:24.04` containers:

- `minimal` (`ubuntu-24.04`, x86-64): build toolchain and allowlisted platform development packages only;
- `loaded` (`ubuntu-24.04`, x86-64): the same, plus the distribution `-dev` packages of the corpus libraries installed in `/usr`;
- `minimal-arm` (`ubuntu-24.04-arm`, arm64): the minimal package set on arm64;
- `macos` (`macos-15`, arm64): the runner as it is, with the many libraries its Homebrew holds, which a build must not pick up;
- `windows` (`windows-latest`, x86-64): MSVC as the runner's Visual Studio has it, which `mud` finds itself; the workspace is `C:/mc`, to keep paths short.

Its `compare` job merges each machine kind's and mode's shards (`tests/corpus/run.py --merge`) into `merged/<kind>-<mode>/` of the `corpus-merged` artifact, and, when both were run, runs `tests/corpus/compare.py` on `minimal` against `loaded` to report any library that worked in one run and not the other and every difference in `system_paths` or non-platform linked shared libraries.

Before milestone 1 was called done, results were recorded in `docs/notes/m1-corpus-*.md`. The spike's figures, for comparison: 25 of 35 libraries worked with no settings (21 of them linked statically and to the right target), 35 of 35 with settings, on macOS only.

### The copy of the index

`index/` holds the libraries of the index's repository at the commit in `INDEX_REF`. The **Copy of the index** job of `ci.yml` runs `tools/refresh-index.py --check`, which fails when a file differs from that commit, or, on `main`, when the commit is not one of the index's `main`. Libraries are built, checked and measured by the workflows of the index's own repository.

## Adoption workflow

`.github/workflows/adoption.yml` (Linux and Windows) and `adoption-macos.yml` run `tests/adoption/projects.py` on eight real projects and one each on vcpkg and Conan, on each system they are tried on, with what the project's own instructions install: plain CMake, then `mud init` and `mud build`, and where the entry has `add`, `mud add` of that library and a build. The summary of the job "Is mud worse than CMake?" has a row for each.

- **Red means `mud` did worse**: plain CMake builds the project and `mud build` does not, or a move fails and `mud` names no way back that works. A move that stops with a `mud remove` that restores the build is a result, not a fault. A job of a project is red only when the script itself broke.
- **A project that plain CMake does not build there measures nothing**, and neither does one whose setup fails: the row says why. A command that takes more than 20 minutes is stopped and counts as failed; one that failed on a download is tried once more, and the row says so.
- **Plain CMake is remembered.** The projects are pinned, so on the same image of the machine it is built once, and the row names the run that did. It is built again whenever `mud` fails.
- Built once per system: `mud` itself. Kept between runs for each project: ccache's objects (Linux) and vcpkg's packages.

## Rules

- No test depends on another test or on run order.
- No test needs the network unless marked. `file://` URLs and servers on `127.0.0.1` are not the network.
- No test writes outside its temporary folder.
- Tests assert on exit codes and on stable substrings of messages, never on timing.
- A bug fix comes with a test that fails without it.

## Merge gate

A change merges into the integration branch when the bootstrap build has no warnings-as-errors failures and `ctest` passes on every platform in the matrix for the current milestone:

| Milestone | Matrix |
|---|---|
| M0, M1 | macOS arm64 and Intel (Apple Clang), Linux x86-64 (GCC, Clang), Linux arm64 (GCC) |
| M2 onward | plus Windows (MSVC), Windows (clang-cl) |
