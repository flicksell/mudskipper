# Commands

Every command and flag of `mud`. In your terminal, `mud help <command>` prints the short form.

| Command | What it does |
|---|---|
| [`mud new <name>`](#mud-new) | Makes a project in a new folder |
| [`mud init`](#mud-init) | Makes a project in the folder you are in |
| [`mud build`](#mud-build) | Builds everything |
| [`mud run`](#mud-run) | Builds, then runs your program |
| [`mud test`](#mud-test) | Builds, then runs your tests |
| [`mud compare`](#mud-compare) | Shows what would be different without your CMake files |
| [`mud install`](#mud-install) | Builds, then puts the result into a folder for others |
| [`mud clean`](#mud-clean) | Deletes what `mud` made |
| [`mud add <name>...`](#mud-add) | Adds libraries |
| [`mud remove <name>...`](#mud-remove) | Removes libraries |
| [`mud update`](#mud-update) | Moves libraries to newer versions |
| [`mud status`](#mud-status) | Shows where each library comes from |
| [`mud tree`](#mud-tree) | Shows which library needs which |
| [`mud search <word>...`](#mud-search) | Finds a library |
| [`mud info <name>`](#mud-info) | Shows what is known about a library |
| [`mud index update`](#mud-index-update) | Downloads the newest list of libraries |
| [`mud doctor`](#mud-doctor) | Checks your machine |
| [`mud completions <shell>`](#mud-completions) | Sets up completion in your shell |
| [`mud help`](#mud-help) | Prints help |

## Flags of every command

| Flag | Meaning |
|---|---|
| `-C <dir>` | Work in `<dir>` |
| `-v`, `--verbose` | Show the commands that run and their whole output |
| `-q`, `--quiet` | Print only errors and your program's output |
| `--help` | Show how to use the command |
| `--version` | Print the version of `mud` |

## Make a project

### `mud new`

```text
mud new <name> [--lib] [--no-agents]
```

Makes the folder `<name>` with a small program that builds.

| Flag | Meaning |
|---|---|
| `--lib` | A library with a test, not a program |
| `--no-agents` | Leave out `AGENTS.md` |

### `mud init`

```text
mud init [--lib | --isolated] [-D <name>=<value>]... [--name <name>] [--no-agents]
mud init --pure
```

Does the same in the folder you are in. It doesn't touch files that exist.

In a folder with a `CMakeLists.txt`, it writes a `mud.toml` that lists the libraries your project takes from the machine: see [CMake projects](cmake-projects.md#isolate-the-project-from-the-start).

| Flag | Meaning |
|---|---|
| `--lib` | A library with a test, not a program |
| `--isolated` | For a CMake project: list nothing |
| `-D <name>=<value>` | For a CMake project: an option for CMake, kept in `mud.toml` |
| `--pure` | For a CMake project: write a first version of a [build without CMake files](drop-cmake.md), as `mud.pure.toml` |
| `--name <name>` | The project's name. Default: the name in `project()`, or the folder's |
| `--no-agents` | Leave out `AGENTS.md` |

## Build

`mud build`, `mud run` and `mud test` take these flags:

| Flag | Meaning |
|---|---|
| `--release` | Make a [release build](new-project.md#dev-and-release) |
| `-j <n>`, `--jobs <n>` | Compile this many files at once |
| `--toolchain <file>` | Build [for another system](cross-compile.md) |
| `--pure` | Build from `mud.pure.toml`, [without your CMake files](drop-cmake.md) |
| `-p <member>`, `--package <member>` | In a [workspace](workspaces.md), the member to work on |

### `mud build`

Compiles your libraries if they are new, then your project. The last line tells you where the libraries came from:

| The line ends in | Meaning |
|---|---|
| `isolated` | From `mud`. [Nothing on your machine was used](how-it-works.md#isolation) but the compiler and the system |
| `isolated but for <N>` | The same, except `<N>` that your `mud.toml` [takes from your machine](from-machine.md) |
| `..., with <N> prebuilt` | `<N>` libraries are compiled files that came with the project |
| `no library from this machine` | From `mud`, but a later build could use one from the machine |
| `not isolated` | Some came from your machine. `mud status` shows which |

The last two are for [CMake projects](adopting.md), and for a `build.cmake` that [may look at everything](build-cmake.md#look-something-up-on-your-machine).

### `mud run`

```text
mud run [--bin <name>] [-- <args>...]
```

Builds, then runs your program. What you write after `--` goes to the program. If you have several, choose one with `--bin`.

### `mud test`

```text
mud test [<name>...]
```

Builds, then runs all tests, or the ones you name.

### `mud install`

```text
mud install --prefix <folder> [--profile <name>]
```

Builds, then puts your program or library into a folder [that works without `mud`](ship.md). In a project with its own CMake files, it runs their `install()` commands.

| Flag | Meaning |
|---|---|
| `--prefix <folder>` | The folder. You always have to give one |
| `--profile <name>` | `release` or `dev`. Default: `release` |

It also takes `-j`, `--toolchain` and `-p`, as `mud build` does. If you set `DESTDIR`, everything is written below that folder. In a workspace, libraries of other members come along if they are needed.

### `mud compare`

```text
mud compare [--release] [-j <n>]
```

For a CMake project with a `mud.pure.toml`. Shows [what would be different](drop-cmake.md#2-see-what-is-different) without your CMake files, one line for each difference, and compiles nothing of your project. The exit code is 1 if there is any.

### `mud clean`

Deletes what is in `.mud/`, and `compile_commands.json`. Your libraries stay in [the store](how-it-works.md#the-store), so the next build is quick.

## Libraries

### `mud add`

```text
mud add <name>[@<version>]...
mud add <name> --git <url> [--tag <tag> | --branch <branch> | --rev <commit>]
mud add <name> --url <url> [--sha256 <hash>]
mud add <name> --path <folder>
mud add <name>... --from-machine
```

[Adds libraries](dependencies.md) to `mud.toml`. The next build compiles them.

| Flag | Meaning |
|---|---|
| `--dev` | For your tests only |
| `--profile <name>` | For [`dev` or `release` builds](library-settings.md#only-in-dev-builds) only |
| `--system <name>` | For [one system](cross-platform.md#a-library-on-one-system-only) only: `windows`, `macos`, `linux` or `unix`. Repeat it for more than one |
| `--git <url>` | From a git repository |
| `--tag`, `--branch`, `--rev` | Which version of the repository. `--rev` is a full 40-character commit. Default: its default branch |
| `--url <url>` | From an archive |
| `--sha256 <hash>` | The archive's checksum. Default: `mud` works it out |
| `--path <folder>` | From a folder on your disk |
| `--from-machine` | [Already installed](from-machine.md) on your machine. `mud add <name>` later has `mud` build it |
| `-p <member>` | In a workspace, the member that gets them |

### `mud remove`

```text
mud remove <name>... [-p <member>]
```

Removes libraries from `mud.toml`.

### `mud update`

```text
mud update [<name>[@<version>]...]
```

[Moves your libraries to newer versions](dependencies.md#update), all of them or the ones you name. It doesn't take a release that may break your code, unless you name that version.

### `mud status`

Shows each library and where it comes from, as of the last build. In a CMake project, the last column is the command that moves a library to `mud`.

| `From` | Meaning |
|---|---|
| `mud store <version>, isolated` | Compiled by `mud` |
| `mud store <version>, not built` | Added, but not compiled yet |
| `FetchContent, ...` | Declared in your CMake files |
| `vendored: <folder>` | In your own tree |
| `this workspace: <folder>` | Another member of the workspace |
| `the platform` | Part of the system |
| `this machine: <folder>, not isolated` | Installed on your machine |
| `prebuilt: <folder>` | Compiled files that somebody gave you |
| `not used here: ...` | Your `mud.toml` has it for other systems only |
| `not built here: ...` | Only for other systems |

### `mud tree`

```text
mud tree [--why <name>]
```

Shows which library needs which, as of the last build. `--why` shows how one got into your project. `(*)` means that the rest is shown further up.

## Find a library

### `mud search`

```text
mud search [<word>...]
```

Lists the libraries that have all the words in their name or description, such as `mud search http server`. Without a word, it lists them all.

### `mud info`

```text
mud info <name>
```

Shows a library's versions, licence and settings, and what you have to install first.

### `mud index update`

Downloads the newest list of libraries. You rarely need it: `mud add` and `mud update` do it for you.

## Help

### `mud doctor`

Checks your compiler, git, network and `mud`'s own folder. Each line starts with `ok`, `warn` or `fail`, and tells you what to do.

### `mud completions`

Lets you complete commands and flags with the Tab key. Add the line for your shell to its start-up file:

| Shell | Line |
|---|---|
| bash | `eval "$(mud completions bash)"` |
| zsh | `source <(mud completions zsh)`, after `compinit` |
| fish | `mud completions fish \| source` |
| PowerShell | `mud completions powershell \| Out-String \| Invoke-Expression` |

### `mud help`

```text
mud help [<command> | <topic>]
mud help --all
```

The topics are `manifest`, `dependencies`, `existing-cmake`, `from-machine`, `recipes`, `errors` and `platforms`.

## In scripts

What your program prints goes to standard output, and what `mud` says about its work to standard error. So `mud run > out.txt` keeps only your program's output.

| Exit code | Meaning |
|---|---|
| 0 | It worked |
| 1 | Something failed: your code, a test, a download, a library |
| 2 | The command or `mud.toml` is wrong |
| other | `mud run` only: the exit code of your program |
