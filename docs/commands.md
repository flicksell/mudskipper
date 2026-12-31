# Command reference

Every command and flag of `mud`, what it prints and how it exits. `mud help <command>` prints the short form in your terminal.

```text
mud [-C <dir>] [-v | -q] <command> [<arguments>]
```

| Command | Does |
|---|---|
| [`mud new <name>`](#mud-new) | Create a project in a new folder |
| [`mud init`](#mud-init) | Create a project in the current folder |
| [`mud build`](#mud-build) | Build everything |
| [`mud run`](#mud-run) | Build, then run a program |
| [`mud test`](#mud-test) | Build, then run the tests |
| [`mud install`](#mud-install) | Build, then put the result into a folder |
| [`mud clean`](#mud-clean) | Delete what `mud` generated |
| [`mud add <name>...`](#mud-add) | Add libraries |
| [`mud remove <name>`](#mud-remove) | Remove a library |
| [`mud update`](#mud-update) | Resolve libraries again and rewrite `mud.lock` |
| [`mud status`](#mud-status) | List the libraries and where each comes from |
| [`mud tree`](#mud-tree) | Show which library needs which |
| [`mud search <word>...`](#mud-search) | Search the index |
| [`mud info <name>`](#mud-info) | Show a library of the index |
| [`mud index update`](#mud-index-update) | Fetch the newest index |
| [`mud doctor`](#mud-doctor) | Check the machine |
| [`mud completions <shell>`](#mud-completions) | Print a shell completion script |
| [`mud help`](#mud-help) | Print help |

## Flags of every command

| Flag | Meaning |
|---|---|
| `-C <dir>` | Act as if started in `<dir>` |
| `-v`, `--verbose` | Show the commands `mud` runs and the whole output of the build tools |
| `-q`, `--quiet` | Print only errors and your program's output. Not together with `-v` |
| `--help` | Show the usage of the command |
| `--version` | Print the version, the commit and the target `mud` was built for |

These may stand before or after the command; all other flags follow it. A long flag takes its value as `--flag value` or `--flag=value`.

## Create

### `mud new`

```text
mud new <name> [--lib] [--no-agents]
```

Creates the folder `<name>` with `mud.toml`, `src/main.cpp`, `.gitignore` and `AGENTS.md`. The folder must not exist.

| Flag | Meaning |
|---|---|
| `--lib` | A library with a test in place of an application |
| `--no-agents` | No `AGENTS.md` |

### `mud init`

```text
mud init [--lib | --isolated] [-D <name>=<value>]... [--name <name>] [--no-agents]
```

Does the same in the current folder, and leaves files that exist alone.

In a folder with a `CMakeLists.txt` it writes no source files. It configures the project once, lists what the project found on this machine in `mud.toml`, and prints a table of it. When the project does not configure, it writes nothing. [Existing CMake projects](adopting.md#start-isolated-instead) explains the result.

| Flag | Meaning |
|---|---|
| `--lib` | A library with a test in place of an application |
| `--isolated` | With a `CMakeLists.txt`: look at nothing and list nothing |
| `-D <name>=<value>` | With a `CMakeLists.txt`: an option of the project's CMake, as `cmake` takes it. It is kept in `mud.toml`. May be repeated |
| `--name <name>` | The package name. Default: the name in `project()`, or the folder's |
| `--no-agents` | No `AGENTS.md` |

## Build

`mud build`, `mud run` and `mud test` take these flags:

| Flag | Meaning |
|---|---|
| `--release` | Optimised build, in `.mud/build/release/` |
| `-j <n>`, `--jobs <n>` | Parallel jobs, for libraries as well. Default: Ninja's |
| `--toolchain <file>` | Build with this CMake toolchain file, [for another system](cross-platform.md#build-for-another-system), in `.mud/targets/<name of the file>/` |
| `-p <member>`, `--package <member>` | In a [workspace](workspaces.md), the member to work on. `build` and `test` take several |

### `mud build`

Builds the missing libraries, then every target of the project, and writes `compile_commands.json`. In a folder with a `CMakeLists.txt` and no `mud.toml`, builds the project as CMake does on this machine.

The last line says where the libraries came from:

| `Finished dev in 1.06s, ...` | Meaning |
|---|---|
| `isolated` | Nothing came from this machine but the compiler and the platform, and nothing else can. Every project without its own CMake files is built so, unless its `mud.toml` says otherwise |
| `isolated but for <N>` | The same, but for `<N>` that `mud.toml` takes from this machine: [libraries](dependencies.md#a-library-that-is-already-on-your-machine), and names listed under `[cmake]` |
| `..., with <N> prebuilt` | `<N>` libraries are prebuilt files that come with the project |
| `no library from this machine` | None came from this machine this time, but a later build may take one. To rule that out, delete `from-machine = ["*"]` from `mud.toml`, or run `mud init --isolated` when there is no `mud.toml` |
| `not isolated` | Something came from this machine, or was downloaded with no hash: `mud status` lists it |

[Existing CMake projects](adopting.md) has an example of each.

### `mud run`

```text
mud run [--bin <name>] [-- <args>...]
```

Builds, then runs a program in your current folder. What follows `--` is passed to it, and `mud` exits with its exit code. `--bin` picks one when there are several. In a project with its own CMake files, `--bin` takes a target name or a file name, and tests do not count as programs unless there is nothing else.

### `mud test`

```text
mud test [<name>...]
```

Builds, then runs all tests, or those named. Names match exactly. It exits with 1 when a test fails, and with 0 when there are none.

### `mud install`

```text
mud install --prefix <folder> [--profile <name>] [-j <n>] [--toolchain <file>] [-p <member>]...
```

Builds, then installs the programs, or the library with its headers, a CMake package and a `.pc` file. [Install what you built](new-project.md#install-what-you-built) says what goes where. It prints a line for each file, or for each folder of headers and the like; `-v` lists every file.

| Flag | Meaning |
|---|---|
| `--prefix <folder>` | Where to, from the current folder. Needed: there is no default |
| `--profile <name>` | `release`, unless you say `dev` |

`-j`, `--toolchain` and `-p` are those of `mud build`. When `DESTDIR` is set, everything is written below that folder. In a workspace, a member's library is installed too when what you install needs it. In a project with its own CMake files, it runs the `install()` commands of those and adds nothing.

### `mud clean`

Deletes what is in `.mud/`, but for its lock file and its `.gitignore`, and `compile_commands.json`. From the store it deletes only libraries that this project names by `path`, and what was built against them. The pins of a CMake project without `mud.toml` (`.mud/mud.lock`) are kept.

## Libraries

### `mud add`

```text
mud add <name>[@<version>]...
mud add <name> --git <url> [--tag <tag> | --branch <branch> | --rev <commit>]
mud add <name> --url <url> [--sha256 <hash>]
mud add <name> --path <folder>
mud add <name>... --from-machine
```

Writes an entry for each library to `mud.toml` and pins it in `mud.lock`. It leaves the rest of `mud.toml` as it was, comments included, and builds nothing. Of several names, all are added or, when one cannot be, none. One that is in `mud.toml` already stays as it is, and `mud` says so. A source (`--git`, `--url` or `--path`) goes with one name.

| Flag | Meaning |
|---|---|
| `--dev` | For tests only: write to `[dev-dependencies]` |
| `--profile <name>` | [Only in builds of this profile](dependencies.md#only-in-dev-builds), `dev` or `release`: write `profiles` |
| `--git <url>` | From a git repository. Without `--tag`, `--branch` or `--rev`, its default branch |
| `--rev <commit>` | A full 40-character commit |
| `--url <url>` | From an archive. Without `--sha256`, `mud` downloads it once to compute the hash |
| `--path <folder>` | From a folder, relative to the current one |
| `--from-machine` | Installed on this machine, and [not built](dependencies.md#a-library-that-is-already-on-your-machine). `mud add <name>` later has `mud` build it |
| `-p <member>` | In a workspace, the member that gets them |

In a CMake project without `mud.toml` it creates one that leaves everything else to the machine. When the library is listed under `from-machine`, it is taken off that list. What has to move together with it is added too, with the reason: see [Move one library](adopting.md#2-move-one-library).

### `mud remove`

```text
mud remove <name>... [-p <member>]
```

Deletes the entries from `mud.toml` and `mud.lock`. What `mud add` brought along with one goes with it, and names that `mud add` took off `from-machine` go back there. It does not touch `[overrides]`.

### `mud update`

```text
mud update [<name>[@<version>]...]
```

Fetches the newest index, looks tags and branches up again, and rewrites `mud.lock`, for all libraries or those named. It builds nothing. A library of the index gets the newest version before a [breaking release](dependencies.md#breaking-releases). When there is a newer one beyond it, `mud` prints the command that takes it, `mud update <name>@<version>`. [Lockfile](lockfile.md#when-it-changes) has the details.

### `mud status`

Lists each library and where it comes from, as of the last configure. For one that comes from this machine, the last column is the command that moves it to `mud`.

| `From` | Meaning |
|---|---|
| `mud store <version>, isolated` | Built by `mud` |
| `mud store <version>, not built` | Added, and not built yet |
| `FetchContent, built by mud, isolated` | Declared by the project's CMake files, built by `mud` |
| `FetchContent, built with the project` | Declared by the project's CMake files, pinned by `mud`, built in the project's own build |
| `vendored: <folder>` | In the project's own tree |
| `this workspace: <folder>` | Another member |
| `the platform` | Part of the system |
| `this machine: <folder>, not isolated` | Installed on this machine. A version in brackets is what it says of itself |
| `prebuilt: <folder>` | Files that somebody else built; `not isolated` when they are outside the project |
| `not used here: ...` | `mud.toml` names it for other systems only |
| `not built here: ...` | The index builds it on other systems only |

### `mud tree`

```text
mud tree [--why <name>]
```

Shows the graph of the last build. `--why` prints every path from the project to `<name>`. Marks: `(override)`, `(FetchContent)`, `(member)`, `(from this machine)`, `(prebuilt)`, `(not built)`, and `(*)` for a library whose own dependencies are shown further up.

## The index

### `mud search`

```text
mud search [<word>...]
```

Lists the libraries that have every `<word>` in their name, description, CMake package names or repository, or all libraries: name, version, how it is built, and what it is. `mud search http server` finds what has both words.

### `mud info`

```text
mud info <name>
```

Shows the index entry of a library and, in a project, what `mud.lock` pins for it.

### `mud index update`

Fetches the newest index. The other commands fetch it when they need to: `mud add` and `mud update` each time, and a build when a library is not pinned yet and the local copy is a day old or lacks it, or when a library asks for a version of another that the copy lacks.

An older `mud` goes on working with a newer index. When the index gains something that it cannot read, it keeps the copy it has and says once how to get a newer `mud`; `mud doctor` says it too.

## The tool

### `mud doctor`

Checks the compiler, the SDK, CMake, Ninja, git, the per-user folder, the index and the network. It downloads nothing. Each line starts with `ok`, `warn` or `fail`, and says what to do. It exits with 1 when a check fails.

### `mud completions`

```text
mud completions <bash | zsh | fish | powershell>
```

Prints a completion script. [Shell completion](new-project.md#shell-completion) says how to load it.

### `mud help`

```text
mud help [<command> | <topic>]
mud help --all
```

The topics are `manifest`, `dependencies`, `existing-cmake`, `from-machine`, `recipes`, `errors` and `platforms`. `--all` prints every topic.

## Output

Your program's output, test results and the text of `status`, `tree`, `search`, `info`, `doctor`, `help` and `completions` go to standard output. Everything `mud` says about its work, and the output of compilers, goes to standard error. So `mud run > out.txt` holds only what your program prints.

Errors look like this:

```text
error: `zlb` is not in the index
  help: did you mean `zlib`?
```

Warnings start with `warning:` and never change the exit code.

`mud` prints colours only to a terminal, and not when [`NO_COLOR`](environment.md) is set.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Success |
| 1 | The work failed: a compile error, a failing test, a download, a missing compiler, a library that does not build |
| 2 | The command or the project is wrong: an unknown flag or name, no project, an invalid `mud.toml` or `mud.lock`, nothing to build |
| other | `mud run` only: the exit code of your program |
