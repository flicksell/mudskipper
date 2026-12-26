# Command reference

Reference for every `mud` command, flag, status line, exit code, and environment variable. See [`docs/contracts/cli.md`](contracts/cli.md) and [`docs/contracts/wrapped.md`](contracts/wrapped.md) for the specification.

## Synopsis

```text
mud [-C <dir>] [-v | -q] <command> [<arguments>]
```

## Commands

| Command | Summary |
|---|---|
| `mud new <name> [--lib] [--no-agents]` | Create folder `<name>` with `mud.toml`, starter sources, `.gitignore`, and `AGENTS.md`. |
| `mud init [--lib \| --isolated] [--name <name>] [--no-agents]` | Initialize the current folder; with a `CMakeLists.txt`, observe and list machine packages (or isolate with `--isolated`). |
| `mud build [-p <member>]... [--release] [-j <n>]` | Fetch and build missing dependencies, configure when needed, and build every target. |
| `mud run [-p <member>] [--bin <name>] [--release] [-j <n>] [-- <args>...]` | Build, then run an executable from your current directory. |
| `mud test [<name>...] [-p <member>]... [--release] [-j <n>]` | Build, then run all tests or only the named tests. |
| `mud clean` | Empty `.mud/` (keeping `.mud/lock` and `.mud/mud.lock`) and delete root `compile_commands.json`. |
| `mud add <name> [source] [--dev] [-p <member>]` | Add a dependency to `mud.toml` and pin it in `mud.lock`. |
| `mud remove <name>... [-p <member>]` | Remove dependencies from `mud.toml` and `mud.lock`. |
| `mud update [<name>...]` | Re-resolve dependencies and rewrite `mud.lock`. |
| `mud status` | List every dependency and where it comes from. |
| `mud tree [--why <name>]` | Show the dependency graph of the last build, or why a package is in it. |
| `mud search [<text>]` | List index libraries matching `<text>` (or all entries if omitted). |
| `mud info <name>` | Show a library's index entry and its pin in this project. |
| `mud doctor` | Check compiler, SDK/Visual Studio, CMake, Ninja, `git`, Perl (Windows), store, index, and network. |
| `mud completions <shell>` | Print shell completions for `bash`, `zsh`, `fish`, or `powershell`. |
| `mud index update` | Fetch the newest library index into `~/.mud/index/`. |
| `mud help [<command> \| <topic>] [--all]`, `mud --help`, `mud` | Print usage text or a compiled-in help topic. |
| `mud --version` | Print `mud <version> (<commit> <target>)`. |

## Flags

Global flags may appear before or after the command name:

| Flag | Meaning |
|---|---|
| `-C <dir>` | Act as if started in `<dir>`. |
| `-v`, `--verbose` | Show the commands `mud` runs, full compiler command lines, and live dependency build output. |
| `-q`, `--quiet` | Print nothing except errors, failing build/test output, and the program's output during `mud run`. |
| `--help` | Show general usage or command usage (`mud <command> --help`). |
| `--version` | Print `mud <version> (<commit> <target>)` and exit. |

Command-specific flags must follow the command name:

| Flag | Commands | Meaning |
|---|---|---|
| `--release` | `build`, `run`, `test` | Use the `release` profile instead of `dev`. |
| `-j <n>`, `--jobs <n>` | `build`, `run`, `test` | Parallel build jobs (`1` or more), applied to dependency builds too. Default: Ninja's default. |
| `-p <member>`, `--package <member>` | `build`, `run`, `test`, `add`, `remove` | In a [workspace](workspaces.md): the member to work on. May be repeated for `build` and `test`. |
| `--bin <name>` | `run` | Executable to run (target name or file name in wrapped mode). |
| `--lib` | `new`, `init` | Create a library with a test instead of an application. |
| `--isolated` | `init` | In a CMake project, write a strict `mud.toml` with no `from-machine` list and skip observing the machine. |
| `--no-agents` | `new`, `init` | Do not write `AGENTS.md`. |
| `--why <name>` | `tree` | Print every path from the project to `<name>`. |
| `--all` | `help` | Print every compiled-in help topic. |
| `--name <name>` | `init` | Explicit package name (default: `project()` name or folder name). |
| `--dev` | `add` | Add to `[dev-dependencies]` instead of `[dependencies]`. |
| `--git <url>` | `add` | Git repository source. Optional `--tag <t>`, `--branch <b>`, or `--rev <40-hex>` (at most one). |
| `--url <url>` | `add` | Archive source. Optional `--sha256 <64-hex>` (downloaded and hashed if omitted). |
| `--path <folder>` | `add` | Folder on this machine, relative to the current directory. |

- Long flags accept `--flag value` and `--flag=value`. `-j` accepts `-j 4` and `-j4`.
- `-q` and `-v` together is a usage error (exit `2`).
- In `mud run`, everything after `--` is passed untouched to the program.

---

## Command details

### `mud new <name> [--lib] [--no-agents]`

Creates folder `<name>` (fails if it exists or `<name>` does not match `^[a-z][a-z0-9_-]{0,63}$`) with:

- `mud.toml` (`name`, `version = "0.1.0"`, `cpp = 20`).
- `.gitignore` ignoring `.mud/` and `compile_commands.json`.
- Default: `src/main.cpp` printing `Hello from <name>!`.
- With `--lib`: `include/<name>/<name>.hpp`, `src/<name>.cpp` defining `int <ns>::add(int, int)` (`-` turned into `_`), and `tests/add.cpp`. Rejects C++ keywords and alternative operator tokens (`class`, `new`, `and`).
- `AGENTS.md`: a short plain-text note explaining how to build, run, test, and configure the project with `mud`. Skipped with `--no-agents` or when `MUD_NO_AGENTS` is non-empty.

### `mud init [--lib | --isolated] [--name <name>] [--no-agents]`

Initializes the current directory without overwriting any existing file.

- With a `CMakeLists.txt` present: writes a wrapped `mud.toml` (`[cmake] root = "CMakeLists.txt"`, no `cpp`, no starter source files), `.gitignore`, and a wrapped-project `AGENTS.md`. Derives the package name from `--name`, else the first `project()` call or folder name. By default, configures once on this machine to populate `from-machine`, `pkg-config-from-machine`, `variables-from-machine`, `environment`, and `toolchain`, and prints the package table to stdout (writing `from-machine = ["*"]` with a `Note` if a list is not enough). With `--isolated`, skips observation and writes no machine lists. See [Existing CMake projects](adopting.md).
- Without a `CMakeLists.txt`: creates the same starter files as `mud new`, using `--name` or the folder name.

### `mud build [--release] [-j <n>]`

Brings `mud.lock` in line with `mud.toml`, fetches and builds missing dependencies into the store, generates `.mud/gen/` and `.mud/toolchain/`, configures when inputs changed, builds every target, and copies `compile_commands.json` to the project root (when `mud.toml` exists).

In a folder with `CMakeLists.txt` and no `mud.toml`, builds as CMake does on this machine, writes nothing outside `.mud/`, and reports what came from the machine. Wrapped builds end `Finished` with `not isolated`, `isolated but for <n>`, or `isolated`.

### `mud run [--bin <name>] [--release] [-j <n>] [-- <args>...]`

Builds, then runs one executable with your current working directory and unchanged stdin, stdout, stderr, and environment. Exits with the program's exit code.

- With one executable, `--bin` is optional; with several or none, exits `2` and lists choices.
- In wrapped mode, CTest test executables are excluded from the default choice unless every executable is a test; `--bin` matches by target name or file name and builds `EXCLUDE_FROM_ALL` targets on demand.

### `mud test [<name>...] [--release] [-j <n>]`

Builds, then runs CTest in `.mud/build/<profile>/` with `--output-on-failure`.

- Test names match exactly; an unknown name exits `2` and lists available tests.
- Exits `0` if all selected tests pass, `1` if any fails.
- With no tests, prints `Testing no tests` and exits `0`.
- Native tests run in the project root; wrapped tests run in the directory given to `add_test`.

### `mud clean`

Empties `.mud/` (keeping `.mud/`, `.mud/.gitignore`, `.mud/lock`, and `.mud/mud.lock`) and deletes root `compile_commands.json`. Requires a `mud.toml` or a `CMakeLists.txt` in the starting folder. In `~/.mud/` (`%LOCALAPPDATA%\mud`) it deletes only the builds of this project's `path` dependencies, and of what was built against them; every other built dependency stays.

### `mud add <name> [source] [--dev]`

```text
mud add <name> [--dev]
mud add <name> --git <url> [--tag <tag> | --branch <branch> | --rev <commit>] [--dev]
mud add <name> --url <url> [--sha256 <hash>] [--dev]
mud add <name> --path <folder> [--dev]
```

Appends one entry to `[dependencies]` (or `[dev-dependencies]` with `--dev`) in `mud.toml`, preserving existing formatting, and pins it in `mud.lock`. Does not fetch or build the library source.

- Without `--git`, `--url`, or `--path`: updates the index first (warning on fetch failure) and looks up `<name>`.
- With `--git`: resolves `--tag`, `--branch`, or default branch via `git ls-remote`, or records `--rev`.
- With `--url`: records `--sha256`, or downloads the archive once to hash it.
- With `--path`: writes `{ path = "..." }` relative to the project and warns if outside the project's git repository.
- In a folder with `CMakeLists.txt` and no `mud.toml`: creates `mud.toml` with `from-machine = ["*"]` and moves `.mud/mud.lock` to `mud.lock` if present.
- Removes matching names from `[cmake] from-machine` and `pkg-config-from-machine`, printing a `Removing` line for each.

### `mud status`

Lists every dependency and where it came from (`mud store`, `FetchContent`, `FetchContent, built with the project`, vendored folders with `project()`, `the platform`, or `this machine` / `pkg-config`, not isolated), along with the command to move machine packages to `mud`. Reads the last configure; builds nothing.

### `mud remove <name>...`

Removes each named dependency from `[dependencies]` or `[dev-dependencies]` in `mud.toml` and deletes its entry from `mud.lock`. Leaves `~/.mud/` and transitive lockfile entries untouched; never edits `[overrides]`.

### `mud update [<name>...]`

Re-resolves dependencies and rewrites `mud.lock` without fetching or building library sources.

- Without names: refreshes the index, re-resolves every `git` tag/branch/default branch in `mud.toml` and `declared = true` entries, updates embedded index entries, and drops transitive/overridden entries for the next build to re-pin.
- With names: updates only those packages (dropping named transitive/overridden entries).

### `mud index update`

Fetches the library index from `MUD_INDEX` into `~/.mud/index/` and prints the commit and library count. Fails with an error if the fetch fails (keeping the previous copy). With `MUD_REGISTRY` set or `MUD_INDEX=builtin`, exits `2`.

### `mud tree [--why <name>]`

Prints `[dependencies]` and `[dev-dependencies]` as an indented tree from the last build (builds nothing), marking `(override)`, `(FetchContent)`, `(FetchContent, built with the project)`, `(not built)`, and `(windows only)` or the like for one the index builds on other systems only. `--why <name>` prints every path from the project to `<name>`.

### `mud search [<text>]`

Lists index libraries whose name, CMake package names, or repository URL contain `<text>` (case-insensitive), or all entries when `<text>` is omitted: name, version, build kind, source. No match prints a warning and exits `0`.

### `mud info <name>`

Prints a library's index entry (source, pin, `find` names, targets, build settings) and, inside a project, its pin in `mud.lock`. Exits `2` on an unknown name with spelling suggestions.

### `mud doctor`

Checks the compiler and version, Xcode Command Line Tools (macOS) or Visual Studio and Windows SDK (Windows), Perl (Windows, needed for OpenSSL), CMake and Ninja, `git`, the per-user folder (writable, size, how to free space), the index, and GitHub reachability. Prints one line per check (`ok`, `warn`, or `fail`, with a fix). Downloads and builds nothing. Exits `1` only if a required check fails.

### `mud completions <shell>`

Prints a completion script for `bash`, `zsh`, `fish`, or `powershell`.

### `mud help [<command> | <topic>] [--all]`, `mud --help`, `mud --version`

Prints general usage, command usage, compiled-in reference topics (`manifest`, `dependencies`, `existing-cmake`, `recipes`, `errors`, `platforms`), or `mud <version> (<commit> <target>)`.

---

## Output streams and status lines

- **stdout:** program output (`mud run`), CTest output (`mud test`), `help`, `--version`, `status`, `init`'s package table, `tree`, `search`, `info`, `doctor`, and `completions`.
- **stderr:** all `mud` status lines, warnings, errors, and CMake, Ninja, and compiler output. Redirecting `mud run > out.txt` captures only the program's stdout.

Status lines right-align a verb to 12 columns:

```text
 Downloading cmake 4.5.1
    Fetching fmt 12.2.1
   Resolving fmt 12.2.1
    Building fmt 12.2.1
 Configuring game v0.1.0 (dev)
    Building game v0.1.0 (dev)
    Finished dev in 1.24s
     Running .mud/build/dev/bin/game
```

Verbs in use: `Creating`, `Keeping`, `Downloading`, `Using`, `Fetching`, `Resolving`, `Trimming`, `Copying`, `Skipping`, `Waiting`, `Observing`, `Configuring`, `Building`, `Finished`, `Running`, `Testing`, `Adding`, `Updating`, `Removing`, `Missing`, `Note`, `Nothing`.

Colour is emitted only when stderr is a terminal and `NO_COLOR` is unset.

---

## Exit codes

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | Build or runtime failure: compile/link error, failing test, missing compiler or `git`, failed download or fetch, dependency build/install/check failure, bad `MUD_CMAKE`/`MUD_NINJA`/`MUD_REGISTRY`/`CC`/`CXX`, I/O error, a `mud doctor` check marked `fail` |
| `2` | Usage or project error: unknown command or flag, missing `mud.toml` (and no `CMakeLists.txt`), invalid manifest or `mud.lock`, wrapped-mode pre-check failure, nothing to build, ambiguous `--bin`, unknown test name, `add`/`remove`/`update` usage error, unknown index name or version mismatch, unknown help topic or shell, `mud info` of an unknown name, `mud tree --why` of a package not in the graph |
| other | `mud run` only: the program's own exit code |

---

## Environment variables

| Variable | Meaning |
|---|---|
| `MUD_HOME` | Per-user store folder. Default: `~/.mud` (macOS/Linux), `%LOCALAPPDATA%\mud` (Windows). |
| `MUD_CMAKE` | Path to a `cmake` executable instead of the managed download (`ctest` expected beside it). For the CMake app on macOS, `CMake.app/Contents/bin/cmake`; given the app's window program (`Contents/MacOS/CMake`), `mud` uses that one. |
| `MUD_NINJA` | Path to a `ninja` executable instead of the managed download. |
| `MUD_REGISTRY` | Directory of `<name>.toml` files to use instead of the index; nothing is fetched. |
| `MUD_INDEX` | Index source: `<git repository>[#<branch>:<folder>]`. Default `https://github.com/flicksell/mudskipper-index#main:registry`. `builtin` uses only the copy inside `mud`. |
| `MUD_NO_PACKAGE_COMMANDS` | Set to anything: refuse `commands` recipes that come from a library: from its own `mud-package.toml`, or from its `mud.toml` for one of its dependencies. |
| `CC`, `CXX` | C and C++ compiler executables. |
| `MUD_NO_AGENTS` | When non-empty, `mud new` and `mud init` do not write `AGENTS.md`. |
| `NO_COLOR` | Disable ANSI colour on stderr (when set to anything, even empty). |

Setting `MUD_*`, `CC`, or `CXX` to an empty string counts as unset. In isolated builds, no other shell variables reach CMake or the compiler unless listed in `[cmake] environment`.
