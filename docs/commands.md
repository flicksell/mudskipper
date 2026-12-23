# Command reference

This reference is generated from [`docs/contracts/cli.md`](contracts/cli.md) and [`docs/contracts/wrapped.md`](contracts/wrapped.md).

## Synopsis

```text
mud [-C <dir>] [-v | -q] <command> [<arguments>]
```

## Commands

| Command | Summary |
|---|---|
| `mud new <name> [--lib]` | Create folder `<name>` with `mud.toml`, starter source files, `.gitignore`, and `AGENTS.md`. |
| `mud init [--lib \| --isolated] [--name <name>]` | Initialize the current folder; with a `CMakeLists.txt`, list what the project takes from this machine. |
| `mud build [--release] [-j <n>]` | Fetch and build missing dependencies, generate, configure when needed, and build every target. |
| `mud run [--bin <name>] [--release] [-j <n>] [-- <args>...]` | Build, then run an executable from your current directory. |
| `mud test [<name>...] [--release] [-j <n>]` | Build, then run all tests or only the named tests. |
| `mud clean` | Empty `.mud/` (keeping `.mud/lock` and `.mud/mud.lock`) and remove root `compile_commands.json`. |
| `mud add <name> [source] [--dev]` | Add a dependency to `mud.toml` and pin it in `mud.lock`. |
| `mud remove <name>...` | Remove dependencies from `mud.toml` and `mud.lock`. |
| `mud update [<name>...]` | Re-resolve dependencies and rewrite `mud.lock`. |
| `mud status` | List every dependency and where it comes from. |
| `mud tree [--why <name>]` | Show the dependency tree, or why a package is in it. |
| `mud search <text>` | Find libraries in the index. |
| `mud info <name>` | Show a library's index entry and its pin in this project. |
| `mud doctor` | Check what building needs on this machine. |
| `mud completions <shell>` | Print a completion script for `bash`, `zsh`, `fish`, or `powershell`. |
| `mud index update` | Fetch the newest library index. |
| `mud help [<command> \| <topic>] [--all]`, `mud --help`, `mud` | Print usage text or a help topic. |
| `mud --version` | Print `mud <version> (<commit> <target>)`. |

## Flags

Global flags are accepted before or after the command name:

| Flag | Meaning |
|---|---|
| `-C <dir>` | Act as if started in `<dir>`. |
| `-v`, `--verbose` | Show the commands `mud` runs, full compiler command lines, and live dependency build output. |
| `-q`, `--quiet` | Print nothing but errors, failing build/test output, and the program's output during `mud run`. |
| `--help` | Show general usage or command usage (`mud <command> --help`). |
| `--version` | Print `mud <version> (<commit> <target>)` and exit. |

Command-specific flags must follow the command name:

| Flag | Commands | Meaning |
|---|---|---|
| `--release` | `build`, `run`, `test` | Use the `release` profile instead of `dev`. |
| `-j <n>`, `--jobs <n>` | `build`, `run`, `test` | Parallel build jobs (`1` or more), applied to dependency builds too. Default: Ninja's default. |
| `--bin <name>` | `run` | Executable to run (target name or file name in wrapped mode). |
| `--lib` | `new`, `init` | Create a library with a test instead of an application. |
| `--no-agents` | `new`, `init` | Do not write `AGENTS.md`. |
| `--why <name>` | `tree` | Print every path from the project to `<name>`. |
| `--all` | `help` | Print every help topic. |
| `--name <name>` | `init` | Explicit package name (default: `project()` name or folder name). |
| `--dev` | `add` | Add to `[dev-dependencies]` instead of `[dependencies]`. |
| `--git <url>` | `add` | Git repository source. Optional `--tag <t>`, `--branch <b>`, or `--rev <40-char commit>` (at most one). |
| `--url <url>` | `add` | Archive source. Optional `--sha256 <64-char hash>` (downloaded and hashed if omitted). |
| `--path <folder>` | `add` | A folder on this machine, relative to the current folder. |

- Long flags accept both `--flag value` and `--flag=value`. `-j` accepts `-j 4` and `-j4`.
- `-q` and `-v` together is a usage error (exit `2`).
- In `mud run`, everything after `--` is passed untouched to the program.

---

## Command details

### `mud new <name> [--lib]`

Creates a new directory `<name>` (fails if it exists or `<name>` is not a valid package name matching `^[a-z][a-z0-9_-]{0,63}$`).

Writes:

- `mud.toml` with `name`, `version = "0.1.0"`, and `cpp = 20`.
- `.gitignore` ignoring `.mud/` and `compile_commands.json`.
- Default (application): `src/main.cpp` printing `Hello from <name>!`.
- With `--lib`: `include/<name>/<name>.hpp`, `src/<name>.cpp` defining `int <ns>::add(int, int)` (`-` replaced by `_`), and `tests/add.cpp`. Rejects C++ keywords and alternative operator tokens (such as `class`, `new`, `and`).
- `AGENTS.md`: a short note for coding assistants on building with `mud` and where settings go. Skipped with `--no-agents` or when `MUD_NO_AGENTS` is set to a non-empty value.

### `mud init [--lib | --isolated] [--name <name>]`

Creates the same starter files in the current directory without overwriting or editing any existing file (`.gitignore` included).

- If a `CMakeLists.txt` exists in the current directory, `mud init` writes a wrapped manifest (`[cmake] root = "CMakeLists.txt"`, no `cpp`, no starter source files) and `.gitignore`. It derives the package name from `--name`, else the first `project()` call or the folder name (normalizing uppercase letters and punctuation into `-` when needed). Without a `mud.toml` there it first configures the project once and records what it finds on this machine (`[cmake] from-machine`, `pkg-config-from-machine`, and the project's own toolchain file), then prints a table of where each package came from. When a list would not be enough, it writes `from-machine = ["*"]` and says why. `--isolated` configures nothing and lists nothing: the build uses nothing of this machine but its compiler and platform. See [Adopting mud](adopting.md).
- Otherwise, it takes the package name from `--name` or the folder name.
- Writes `AGENTS.md` as `mud new` does (a variant for wrapped CMake projects), unless one exists.

### `mud build [--release] [-j <n>]`

Brings `mud.lock` in line with `mud.toml`, fetches and builds missing dependencies into the store, generates `.mud/gen/` and `.mud/toolchain/`, configures when inputs changed, builds every target, and copies `compile_commands.json` to the project root.

In a folder with a top-level `CMakeLists.txt` and no `mud.toml`, builds the project as CMake does on this machine, writes nothing outside `.mud/`, and says what came from the machine. For a project with its own CMake, `Finished` ends with `not isolated`, `isolated but for <n>` or `isolated` ([Existing CMake projects](existing-cmake.md#what-is-reproducible)). When nothing changed and every store entry still has `.mud-meta.json`, skips dependency resolution and configure.

### `mud run [--bin <name>] [--release] [-j <n>] [-- <args>...]`

Builds, then runs one executable with your current working directory and unchanged stdin, stdout, stderr, and environment. Exits with the program's exit code.

- With one executable, `--bin` is optional. With several (or none), exits with code `2` and lists the choices.
- In wrapped mode, CTest test executables are excluded from the default choice unless every executable is a test; `--bin` matches any executable by target name or file name and builds `EXCLUDE_FROM_ALL` targets on demand.

### `mud test [<name>...] [--release] [-j <n>]`

Builds, then runs CTest in `.mud/build/<profile>/` with `--output-on-failure`.

- Test names match exactly; an unknown name exits with code `2` and lists available tests.
- Exits `0` if every selected test passes, `1` if any fails.
- With no tests at all, prints `Testing no tests` and exits `0`.
- Native tests run in the project root; wrapped CMake tests run in the directory given to their `add_test`.

### `mud clean`

Empties `.mud/` (keeping `.mud/`, `.mud/.gitignore`, `.mud/lock`, and `.mud/mud.lock`) and deletes root `compile_commands.json`. Requires a `mud.toml` or a `CMakeLists.txt` in the starting folder. Deletes nothing in `~/.mud/` (or `%LOCALAPPDATA%\mud`).

### `mud add <name> [source] [--dev]`

```text
mud add <name> [--dev]
mud add <name> --git <url> [--tag <tag> | --branch <branch> | --rev <commit>] [--dev]
mud add <name> --url <url> [--sha256 <hash>] [--dev]
mud add <name> --path <folder> [--dev]
```

Appends one entry to `[dependencies]` (or `[dev-dependencies]` with `--dev`) in `mud.toml`, leaving all other bytes and comments untouched, and pins it in `mud.lock`. Fetches and builds nothing.

- Without `--git`, `--url` or `--path`, fetches the index first (a failed fetch is a warning) and looks up `<name>` in it.
- With `--git`, resolves `--tag`, `--branch`, or default branch via `git ls-remote`, or records `--rev`.
- With `--url`, uses `--sha256` if provided, or downloads the archive once to hash it.
- With `--path`, writes `{ path = "..." }` relative to the project, and warns when the folder is outside the project's git repository.
- In a folder with `CMakeLists.txt` and no `mud.toml`, creates a `mud.toml` first that leaves everything else to this machine (`from-machine = ["*"]`), and moves `.mud/mud.lock` to `mud.lock` if present.
- Takes the names the dependency answers to off `[cmake] from-machine` and `pkg-config-from-machine` in the same step, printing a `Removing` line for each.

### `mud status`

Lists every dependency and where it comes from: the `mud` store, the project's `FetchContent` declarations, vendored folders with their own `project()`, the platform, and this machine (not isolated), with what moving each machine package to `mud` takes. Reads the last build's configure; builds nothing.

### `mud remove <name>...`

Removes each named dependency from `[dependencies]` or `[dev-dependencies]` in `mud.toml` and deletes its entry from `mud.lock`. Duplicate names are ignored. Leaves `~/.mud/` and transitive lockfile entries untouched (run `mud update` to drop unused transitive entries). Does not edit `[overrides]`.

### `mud update [<name>...]`

Re-resolves dependencies and rewrites `mud.lock`. Fetches and builds nothing.

- Without names: updates every dependency in `mud.toml` and every `declared = true` entry, and drops all other entries (transitive and overridden) so the next build re-pins only what is still needed.
- With names: updates only those packages (dropping named transitive/overridden entries).

### `mud index update`

Fetches the library index from its source (`MUD_INDEX`) into `~/.mud/index/` now, and prints the commit and the number of libraries. A failed fetch is an error here; the copy in use stays. With `MUD_REGISTRY` set or `MUD_INDEX=builtin`, there is nothing to fetch (exit 2).

### `mud tree [--why <name>]`

Prints `[dependencies]` and `[dev-dependencies]` as an indented tree with each package's version (or commit), marking `(override)`, `(FetchContent)` for packages a wrapped project declares, and `(not built)`. What each dependency depends on comes from the last `mud build`; `mud tree` builds nothing, and before the first build it shows the direct dependencies with a warning. `--why <name>` prints each path from the project to `<name>`, one per line (`app v0.1.0 -> curl 8.17.0 -> zlib 1.3.1`).

### `mud search <text>`

Lists the index libraries whose name, CMake package names, or repository URL contain `<text>` (ignoring case), one per line: name, version, build kind, source. No match is a warning, not an error.

### `mud info <name>`

Prints a library's index entry (source, pin, CMake package names, targets, build settings) and, inside a project, its pin in `mud.lock`. An unknown name exits with code `2` and suggests the closest name.

### `mud doctor`

Checks the compiler and its version, Xcode command line tools (macOS) or Visual Studio and the Windows SDK (Windows), CMake and Ninja, `git`, the per-user folder (writable, size, how to free space), the index, and the network, one line per check (`ok`, `warn`, or `fail`, with a fix). Downloads and builds nothing. Exits `1` only when a check that makes building impossible fails.

### `mud completions <shell>`

Prints a completion script for `bash`, `zsh`, `fish`, or `powershell`. To load it: `source <(mud completions bash)` (bash, zsh) in your shell's startup file, `mud completions fish | source` (fish), or `mud completions powershell | Out-String | Invoke-Expression` in `$PROFILE`.

### `mud help [<command> | <topic>] [--all]`, `mud --help`, `mud --version`

Prints general help, command-specific help, or `mud <version> (<commit> <target>)` to stdout: the commit `mud` was built from (when known) and the target it was compiled for, such as `mud 0.0.1 (9645c699ca8f aarch64-apple-darwin)`. `mud help <topic>` prints a page built into `mud`: `manifest`, `dependencies`, `existing-cmake`, `recipes`, `errors`, `platforms`. `mud help --all` prints every page.

---

## Output streams and status lines

- **stdout:** program output (`mud run`), CTest output (`mud test`), `help`, and `--version`.
- **stderr:** all `mud` status lines, warnings, errors, and all CMake, Ninja, and compiler output. Redirecting `mud run > out.txt` captures only the program's stdout.

Status lines right-align a verb to 12 columns:

```text
 Downloading cmake 4.5.1
    Fetching fmt 12.2.1
   Resolving sdl3-image 3.4.10
    Building fmt 12.2.1
 Configuring game v0.1.0 (dev)
    Building game v0.1.0 (dev)
    Finished dev in 1.24s
     Running .mud/build/dev/bin/game
```

Verbs: `Creating`, `Downloading`, `Using`, `Fetching`, `Resolving`, `Waiting`, `Configuring`, `Building`, `Finished`, `Running`, `Testing`, `Adding`, `Updating`, `Removing`.

Colour is used only when stderr is a terminal and `NO_COLOR` is unset.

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
| `MUD_CMAKE` | Path to a `cmake` executable to use instead of the managed download (`ctest` expected beside it). |
| `MUD_NINJA` | Path to a `ninja` executable to use instead of the managed download. |
| `MUD_REGISTRY` | Directory of `<name>.toml` files to use instead of the index; nothing is fetched. |
| `MUD_INDEX` | Where the index is fetched from: `<git repository>[#<branch>:<folder>]`. Default `https://github.com/flicksell/mudskipper#main:registry`. `builtin` uses only the copy inside `mud`. |
| `MUD_NO_PACKAGE_COMMANDS` | Set to anything: refuse a `commands` recipe that comes from a library: from its own `mud-package.toml`, or from its `mud.toml` for one of its dependencies. |
| `CC`, `CXX` | C and C++ compiler executables. |
| `MUD_NO_AGENTS` | When non-empty, `mud new` and `mud init` do not write `AGENTS.md`. |
| `NO_COLOR` | Disable ANSI colour on stderr (when set to anything, even empty). |

Setting `MUD_*`, `CC`, or `CXX` to an empty string counts as unset. No other environment variables from your shell reach CMake or the compiler during builds.
