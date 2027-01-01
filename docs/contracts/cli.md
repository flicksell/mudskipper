# Command line

Status: Implemented (M1). What changes in wrapped mode, a project with its own `CMakeLists.txt`, is in [wrapped.md](wrapped.md), "Commands"; what each command does in a workspace is in [workspace.md](workspace.md), "Commands".

## Commands

| Command | Does |
|---|---|
| `mud new <name> [--lib] [--no-agents]` | Creates folder `<name>` with `mud.toml`, a starter source file, `.gitignore` and `AGENTS.md`. |
| `mud init [--lib \| --isolated] [-D <name>=<value>]... [--name <name>] [--no-agents]` | The same, in the current folder. |
| `mud init --pure` | In a CMake project: writes `mud.pure.toml` and `build.pure.cmake`, a first version of a build without its CMake files ([pure.md](pure.md)). |
| `mud build` | Fetches and builds missing dependencies, generates, configures when needed, builds every target. |
| `mud run [--bin <name>] [-- <args>...]` | Builds, then runs an executable with the user's current directory. |
| `mud test [<name>...]` | Builds, then runs tests. Names filter which tests run. |
| `mud install --prefix <folder> [--profile <name>]` | Builds, then installs programs and the library into the folder ([install.md](install.md)). |
| `mud compare` | Says what differs between the build from the CMake files and the one from `mud.pure.toml` ([pure.md](pure.md)). |
| `mud clean` | Empties `.mud/` (keeping the folder, `.mud/lock`, `.mud/mud.lock` and `.mud/.gitignore` when they are files, not links) and removes the root `compile_commands.json`. |
| `mud add <name>... [source] [--dev]` | Adds dependencies to `mud.toml` and pins them in `mud.lock`. |
| `mud remove <name>...` | Removes dependencies from `mud.toml` and `mud.lock`. |
| `mud update [<name>[@<version>]...]` | Resolves dependencies again and rewrites `mud.lock`. |
| `mud status` | Lists every dependency and where it comes from. |
| `mud tree [--why <name>]` | Shows the dependency graph of the last build. |
| `mud doctor` | Checks what building needs on this machine. |
| `mud completions <shell>` | Prints a completion script for `bash`, `zsh`, `fish` or `powershell`. |
| `mud search [<word>...]` | Lists the libraries of the index that match. |
| `mud info <name>[@<version>]` | Shows one library of the index, and what the project pins for it. |
| `mud index update` | Fetches the newest library index ([index.md](index.md), "Where it comes from"). |
| `mud help [<command> \| <topic>]`, `mud help --all`, `mud --help`, `mud` | Usage, and the pages of the reference. |
| `mud --version` | Prints `mud <version> (<commit> <target>)`, such as `mud 0.1.0 (9645c699ca8f x86_64-unknown-linux-musl)`: the commit, the first 12 characters, when it was built from a git checkout or given one; the target it was compiled for. |

### Flags

| Flag | Applies to | Meaning |
|---|---|---|
| `--release` | `build`, `run`, `test`, `compare` | Use the release profile. |
| `--pure` | `init`, `build`, `run`, `test` | For `init`, see above; with no other flag of its own. For the others: build from `mud.pure.toml` and not from the CMake files ([pure.md](pure.md)). Not in a workspace, and not with `--toolchain`. |
| `--prefix <folder>` | `install` | Where to install to, from the current folder. Required. |
| `--profile <name>` | `add`, `install` | For `add`, the profile that gets the library. For `install`, the one profile to install: `release` by default. |
| `-p <member>`, `--package <member>` | `build`, `run`, `test`, `install`, `add`, `remove` | In a workspace: the member it is about ([workspace.md](workspace.md), "Commands"). May be repeated for `build`, `test` and `install`. |
| `-j <n>`, `--jobs <n>` | `build`, `run`, `test`, `install`, `compare` | Parallel build jobs, 1 or more. Default: Ninja's default. |
| `--toolchain <file>` | `build`, `run`, `test`, `install` | Build with this CMake toolchain file, in place of `[cmake] toolchain` and with `mud.toml` unchanged ([toolchain.md](toolchain.md), "A toolchain file that names a target"). A path from the current folder; one that is no file is a usage error. The build has a folder of its own for each file ([generated-cmake.md](generated-cmake.md), "Files in the project"), so going from one to another builds nothing again. In a workspace it is for all of it. |
| `-v`, `--verbose` | all | Show the commands `mud` runs and full compiler command lines. |
| `-q`, `--quiet` | all | Print nothing but errors and the program's own output. |
| `-C <dir>` | all | Act as if started in `<dir>`. |
| `--no-agents` | `new`, `init` | Do not write `AGENTS.md`. |
| `--isolated` | `init` | In a folder with a `CMakeLists.txt`: write a manifest that takes nothing from the machine, without observing a configure ([wrapped.md](wrapped.md), "Open and isolated builds"). Not with `--lib`. |
| `-D <name>=<value>` | `init` | In a folder with a `CMakeLists.txt`: a cache variable for the project's own configure, as `cmake` takes it (`-DNAME=value`, `-DNAME:TYPE=value`, whose type is dropped). May be repeated; the last one of a name counts. |
| `--all` | `help` | Print every help topic's page. |
| `--why <name>` | `tree` | Show the paths from the project to that package. |
| `--dev` | `add` | Add to `[dev-dependencies]`. |
| `--git <url>` | `add` | A git source. With at most one of `--tag <tag>`, `--branch <branch>`, `--rev <commit>`. |
| `--url <url>` | `add` | An archive source. With `--sha256 <hash>`, or without it to have `mud` download the archive once and record its hash. |
| `--path <folder>` | `add` | A folder on this machine, relative to the current folder. |

- `-C`, `-v`, `-q`, `--help` and `--version` are accepted before or after the command name. Other flags come after it. `mud <command> --help` shows that command's usage.
- Long flags accept `--flag value` and `--flag=value`. `-j` accepts `-j 4` and `-j4`.
- `-q` together with `-v` is a usage error.
- For `run`, everything after `--` belongs to the program.
- The format of what `-v` prints is not part of this contract.

### `mud new` and `mud init`

- `<name>` must be a valid package name (see [manifest.md](manifest.md)). It is a name, not a path.
- `mud new` fails if the folder exists.
- `mud init` takes the package name from `--name`, else from the current folder's name. An invalid name is an error whose help suggests `--name`.
- `mud init` never overwrites or edits an existing file. Files that already exist are left alone, `.gitignore` included. When `mud.toml` is one, the line is `Keeping mud.toml, which is there already`; with `--isolated` that is a usage error, whose help says which line of it to take out.
- In a folder that has a `CMakeLists.txt`, `mud init` writes a wrapped manifest ([wrapped.md](wrapped.md)) with `[cmake] root = "CMakeLists.txt"` (taking the package name from `--name`, else the first `project()` call when it is a valid package name, else the folder name when it is one, else the first of the two that can be made into one: lower-cased, each run of characters a package name may not contain (and of `-`) made one `-`, and none left at either end. The name is only a label, and the `Creating` line says what it was made from (``Creating mud.toml for `llama-cpp` (named after `llama.cpp`)``). When neither makes a valid name, and when `--name` is invalid, it is an error whose help suggests `--name`), `.gitignore` and the wrapped form of `AGENTS.md`, and no starter source files. Without a `mud.toml` there, it first observes the project's configure and writes what reproduces today's build: the packages and pkg-config modules found on the machine, the project's own toolchain file, and a table of where each package came from ([wrapped.md](wrapped.md), "What `mud init` writes"). When that configure fails, nothing is written (exit 1), unless plain CMake's passes: then the manifest leaves everything to the machine. With `--isolated` it observes nothing and lists nothing.
- `-D` options are what the observing configure is given, and are written as `options` under `[cmake]`, sorted by name: `ON` and `OFF` as `true` and `false`, any other value as a string. Without a `=`, or with no name before it, with a `mud.toml` that is there already, or without a `CMakeLists.txt`, `-D` is a usage error, and so is a name that `[cmake] options` refuses.
- With `--lib`, the name with every `-` replaced by `_` becomes a C++ namespace, so it must not be a C++ keyword or alternative operator token (`class`, `new`, `and`, `static-cast`). That is a usage error whose help says to choose another name. Without `--lib` such names are fine.

They write:

- `mud.toml` with `name`, `version = "0.1.0"` and `cpp = 20`.
- `src/main.cpp` that prints `Hello from <name>!` and a newline.
- With `--lib` instead: `include/<name>/<name>.hpp` and `src/<name>.cpp` defining `int <ns>::add(int, int)`, and `tests/add.cpp` that checks it. `<ns>` is the name with every `-` replaced by `_`.
- `.gitignore` containing `.mud/` and `compile_commands.json`.
- `AGENTS.md`: a short page for whoever changes the project, a person or a coding assistant, saying how it is built and changed: build, run and test with `mud build`, `mud run` and `mud test`; never run `cmake` directly and never edit anything under `.mud/`; add a library with `mud add <name>` and look for one with `mud search <text>`; settings go in `mud.toml`; `mud.lock` is changed by `mud` only; `mud help <topic>` is the reference; where sources and tests go. A wrapped project's says instead that its own CMake files hold its targets, that `mud` answers their `find_package` and `FetchContent` calls for the libraries it adds, and points at `mud help existing-cmake`. It names the package and no particular assistant. Not written with `--no-agents`, or when the environment variable `MUD_NO_AGENTS` is set (not empty); like every file `init` writes, never over an existing one. Its wording is not part of this contract.

### `mud help`

- `mud`, `mud help` and `mud --help` print the usage: the commands, the options, the environment variables, and the help topics, one line each with its summary.
- `mud help <command>` and `mud <command> --help` print that command's usage.
- `mud help <topic>` prints one page of the reference, plain text compiled into `mud`, so that it works offline and a program can read it by running a command. The pages are the files `docs/help/<topic>.txt` of this repository, embedded byte for byte ([README.md](README.md), "Code rules"); each starts with the line `<topic>: <summary>`. The topics: `manifest` (every table and key of `mud.toml`), `dependencies` (index names, git and archive sources, settings, overrides, the lockfile), `existing-cmake` (wrapped mode), `from-machine` (libraries that `mud` does not build, and what `build.cmake` may look up), `recipes` (a library the index lacks: settings, `sources`, `commands`), `errors` (common errors and what to do), `platforms`.
- `mud help --all` prints every page, sorted by topic, with one empty line between two: the whole reference, for a program to read at once. `--all` with a command or topic is a usage error.
- Everything is printed on stdout with exit code 0. A name that is neither a command nor a topic is a usage error whose help says to run `mud help`.
- A page is 30 to 80 lines of ASCII, at most 80 columns wide. Its wording is not part of this contract; its examples are run by hand when it changes.

### `mud run`

- With one executable, runs it. `--bin` picks one by name.
- The program's stdin, stdout and stderr are passed through untouched.
- **Where the program is**, CMake says, in its File API: `build.cmake` may have given it another name or folder, and one with `gui` is in a bundle on macOS. It is the program in the bundle that is started, not the bundle by `open`, so its output, its arguments and its exit code are as those of any other. The `Running` line names it without `.exe`.
- `mud run` exits with the program's exit code. On Linux and macOS, one that a signal of its own fault or SIGKILL ended has 128 and the signal's number, and an error line says so: ``error: `.mud/build/dev/bin/app` was ended by SIGSEGV (segmentation fault)``. On Windows the line names the fault: `an access violation (0xC0000005)`, `a stack overflow (0xC00000FD)`, `abort(), as after an exception that nothing catches or a failed assert (0xC0000409)`, `a DLL that was not found (0xC0000135)`. In a `mud.toml` project no window opens at an `abort()` ([generated-cmake.md](generated-cmake.md)); one with its own CMake files keeps what the debug runtime does.
- `mud test` on Windows says the same of each test that ended so, after CTest's list, which has only a number or `SEGFAULT` there: ``error: test `parse` was ended by an access violation or a stack overflow``. Elsewhere CTest's own words stand. CTest runs them with `--interactive-debug-mode 0`, so that a program which crashes or does not find a DLL fails, and Windows opens no window that waits for an answer; the tests see `DASHBOARD_TEST_FROM_CTEST` in their environment.

### `mud test`

- Runs CTest in the build directory with output shown for failing tests, and with `-v` for all: the tests of the package, and those its `build.cmake` adds with `add_test`.
- Names are matched exactly. A name that matches no test is a usage error whose help lists the tests. It is found before anything is built, or after building where only CTest knows the tests: with a `build.cmake`, and in wrapped mode.
- Exits 0 when every selected test passes, 1 otherwise.
- A package with no tests is not an error: it prints the status line `Testing no tests` and exits 0.
- Each test runs with the project root as its current directory; in a workspace, with its member's folder.

### `mud clean`

Needs a project: without a manifest, or a `CMakeLists.txt` in the starting folder ([wrapped.md](wrapped.md)), it is a usage error, so it never deletes anything in an unrelated folder. It prints one line: `Removing .mud/ and compile_commands.json`, or the one of them that is there; with nothing to delete it succeeds with `Removing nothing: there are no build files here`. In the per-user folder it deletes only the builds of the project's `path` dependencies, and of what was built against them, with one more line for each ([store.md](store.md), "Path sources"): they are part of what the user works on, and a file beside the folder can have changed unseen. All other built dependencies stay. A symbolic link in `.mud/`, or `.mud` itself as a link, is removed as a link: what it points at is not touched ([generated-cmake.md](generated-cmake.md), "No links").

### Dependencies in `build`, `run` and `test`

Before the project is configured, `mud` makes every dependency exist in the store ([interception.md](interception.md), [store.md](store.md)):

1. It brings `mud.lock` in line with `mud.toml` ([lockfile.md](lockfile.md)).
2. For each dependency, and for each package that one turns out to need: fetch the source if it is not in the store, work out what it depends on, build it if that build is not in the store.
3. It writes `mud.lock` if entries were added.

When `mud.toml`, `mud.lock` and the sources are unchanged and every store entry the last build used still has its `.mud-meta.json`, none of this runs.

- **Network.** Needed to refresh the index when a dependency from it is not pinned yet ([index.md](index.md), "When it is refreshed"; a failure is a warning), to resolve a tag or branch that `mud.lock` does not pin (also one a `FetchContent` declaration of the project names, [wrapped.md](wrapped.md)), and to fetch a source that is not in the store. A project whose lockfile is complete and whose sources are fetched builds without it.
- **`-j`** applies to each dependency's build as well. Dependencies are built one after another.
- **Output.** CMake's and the compiler's output for a dependency is written to a log file and not shown. With `-v` it is streamed to stderr as it arrives and also written to its log file. When a step fails, that step's output is printed to stderr (unless `-v` already showed it), and the error's help names the log file.
- **Two `mud` processes** never build the same thing twice and never work in the same project folder at once: the second waits, prints one `Waiting` line, and carries on when the first is done ([store.md](store.md), "Locks").

### `mud add`

```
mud add <name>[@<version>]...                              from the index
mud add <name> --git <url> [--tag <t> | --branch <b> | --rev <commit>]
mud add <name> --url <url> [--sha256 <hash>]
mud add <name> --path <folder>
mud add <name>... --from-machine                           installed on this machine, not built
```

Each form takes `--dev` and `--profile <name>`.

- Of several names, in the order given, all are added or none: any error below, of any of them, leaves every file as it was. A name given twice is added once; at two different versions it is a usage error. A source goes with one name.
- **In a workspace, an index library that another member has is added with that one's settings**, since members have to ask for it in the same way ([workspace.md](workspace.md)): `options`, `targets` and the rest, its tables for one system too, but not `profiles` and `systems`, which are each member's. The line ends in ``, with the settings that `sim` has``.
- **A name that is in either table already is no error**, alone or with others, when what is asked for is what is there: no version and no source, the version it is at (the one `mud.lock` pins, else the one in `mud.toml`), or the source its entry gives. Its entry and its pin stay, the other names are added, and one line at the end names those that stayed: `Keeping fmt 12.2.1 in dependencies, catch2 3.16.0 in dev-dependencies: already in mud.toml`. With nothing to add, no file is changed, the index is not fetched, and the exit status is 0. For one in `[dev-dependencies]` that is asked for without `--dev`, a warning says that it is for tests only and to move its entry. For one with `profiles` that is asked for without `--profile`, a warning names those and says to remove the key.
- Adds one line for each to `[dependencies]`, or to `[dev-dependencies]` with `--dev`:

  | Form | Line written |
  |---|---|
  | index | `<name> = "<version>"`: the newest, or the one named; where the project has the library already, the newest that fits together with that ([index.md](index.md), "Which version a build uses") |
  | git | `<name> = { git = "<url>", tag = "<t>" }`, or with `branch` or `rev`, or with `git` alone |
  | url | `<name> = { url = "<url>", sha256 = "<hash>" }` |
  | path | `<name> = { path = "<folder>" }`, the folder relative to the project's, with `/` |
  | `--from-machine` | `<name> = { from-machine = true }` for a library of the index; `<name> = { from-machine = true, pkg-config = ["<name>"] }` for another that this machine's pkg-config has a module of that name for ([manifest.md](manifest.md), "Libraries that `mud` does not build") |
- With `--profile dev` or `--profile release` the line is a table that ends in `profiles = ["dev"]` ([manifest.md](manifest.md), "Dependencies of some profiles"): `<name> = { version = "<version>", profiles = ["dev"] }`. Both together write no `profiles`, which says the same. What comes along with the library gets the same. The status line ends in `, in the dev profile only`. Without the flag no `profiles` is written, and nothing is said of an entry that has one. `--system <name>`, more than once for more than one, does the same with `systems`: `<name> = { version = "<version>", systems = ["linux"] }`, and `, on linux only`.
- The line goes after the last entry of the table. A missing table is added at the end of the file. **Every other byte of `mud.toml` is left as it was**, comments included. When the table is written in a form `mud` cannot add a line to (an inline table, dotted keys), nothing is changed and the error's help is the line to add by hand.
- Pins the dependency in `mud.lock`. An index package needs no network for that; a tag or branch is resolved with `git ls-remote`; `--url` without `--sha256` downloads the archive to hash it; a folder is pinned by its path alone, with the warning below when it is outside the project's repository.
- Fetches and builds nothing. The next `build` does, and reads the library's own `mud-package.toml` when its source has one ([index.md](index.md), "The library's own file"): a `--git` or `--url` library whose author keeps its settings there needs nothing more in `mud.toml`.
- In a folder with a `CMakeLists.txt` and no `mud.toml`, creates a wrapped manifest with `from-machine = ["*"]` ([wrapped.md](wrapped.md), "Open and isolated builds") before adding the dependency, so that the project builds as before but for that library, and prints a `Creating` line for `mud.toml` before `Adding`. Nothing is written when the command fails.
- `--from-machine` pins nothing and leaves `mud.lock` alone. It prints `Adding <name> from this machine to dependencies` and, when `mud` could build the library, ``Note `mud add <name>` has mud build <name> <version> for this project instead, which is the same on every machine``.
- **A name whose entry is `from-machine`, or prebuilt, is switched to the one `mud` builds** by `mud add <name>` with no source, when the index has it: the entry and its tables are replaced by the line above, in the table they were in. `Adding openssl 4.1.1 to dependencies, in place of this machine's` (or `in place of the prebuilt one`). The reverse is not done: `--from-machine` for a library that `mud` builds is the error of a name that is there already.
- In a CMake project, adds what has to move together with an index package it is given ([wrapped.md](wrapped.md), "Packages that move together").
- In a CMake project, refuses an index package that cannot have the version the project asks CMake for, where the last build shows it ([wrapped.md](wrapped.md), "A version that cannot fit, at the add").
- Prints `Adding <label> to dependencies` (or `to dev-dependencies`) for each, and why, after a colon, for one that came along; then the `Available` line of `mud update` when a newer version lies beyond a breaking release.
- Removes from `[cmake] from-machine` and `pkg-config-from-machine` each entry without `*` that is, ignoring case, the dependency's name, a `find` name it is given, or a `find` name of the index entry of its name, which a dependency with a source of its own takes its settings from too, in the same write and keeping every other byte; prints `Removing <entry> from [cmake] <key>: <name> answers it now` for each. A list written in a form `mud` cannot edit is an error whose help says to edit `mud.toml` by hand, and nothing is changed.

Usage errors (exit 2), with nothing changed:

- no dependency name is given;
- `--profile` or `--system` names no profile or system there is, whose help lists them; or the library is in `mud.toml` already with other `profiles` or `systems` than those asked for, whose help is what to write in its entry;
- the name is already in either table at another version than the one after `@`, or with another source than the one given. The help says to edit `mud.toml`; for a version of the index, also to run `mud update <name>@<version>` then, without which a higher pin stays;
- the name is in `[overrides]`. The help says to move its entry to the table it was added to;
- the name is not a valid dependency name. When the index knows it, as it does `ZLIB`, the help is that of a name the index does not have (below);
- no source is given and the index has no such package. The help is, in this order of preference: the package the name means as a CMake package name (``the package is called `libpng`: mud add libpng``); an index name within two edits (``did you mean `zlib`?``), followed by `` `mud search json` lists more`` when other names of the index contain the one given; otherwise `mud search` and the `--git` form;
- the version after `@` is not one the index has, whose help lists those it has, or is withdrawn, whose message is the reason; or a source is given as well;
- `--git` or `--url` names a URL that belongs to an index package of another name. The help names it;
- `--path` names something that is not a folder;
- `--from-machine` with `--git`, `--url`, `--path` or a version, or for a name that neither the index nor this machine's pkg-config has. The help of the last gives the lines to write: with `find` and `targets`, with `pkg-config`, and with `libs`;
- `--git`, `--url` or `--path` with several names (`` `--git` says where one library comes from, and 2 are named``);
- more than one of `--git`, `--url` and `--path` (``only one of `--git`, `--url` and `--path` may be used``); more than one ref flag among `--tag`, `--branch`, `--rev` (including repeating the same flag); one of them without `--git`; `--sha256` without `--url`; a `--rev` that is not 40 hexadecimal characters; a `--sha256` that is not 64 hexadecimal characters.

### `mud status`

```
mud status
```

- Lists on stdout, one row per dependency, `Package`, `From` and `To move it to mud`: `[dependencies]` and `[dev-dependencies]` (`mud store <version>, isolated`), entries pinned for the project's `FetchContent` declarations (`FetchContent, built by mud, isolated`, or `FetchContent, built with the project` for one built in the project's own build, [wrapped.md](wrapped.md), "Built with the project"), and from the last configure of `.mud/build/dev` (else `release`): the platform packages (`the platform`), each package left to the machine (`this machine: <prefix>, not isolated`, `vcpkg, not isolated`, `Conan: <folder>, not isolated`, or `this machine: not found`) with `mud add <package>` when the index has it and `not in the index: mud add <name> --git <url>` when not, and each vendored project (`vendored: <folder>`, [wrapped.md](wrapped.md), "Vendored code"). Entries of `from-machine` no lookup matched say `this machine: not looked up`; pkg-config modules say `pkg-config: <prefix>, not isolated`.
- What `links` names in any table for this system has a row, `the platform`; a framework by its name alone.
- A dependency that no build of the project has built, in either profile, says so: `mud store <version>, not built`.
- A dependency with `profiles` says which has it after its version: `mud store <version>, dev profile only, isolated`. After a build of another profile it is no less so, and no row says that nothing uses it. One with `systems` says `linux only`, and with both `linux, dev profile only`.
- Whether a row is the store's or the machine's is decided by the path of what was found or linked ([wrapped.md](wrapped.md), "Where a package comes from"). A dependency the last build did not take from the store says so: `this machine: <prefix>, not isolated: through <lookup>` (after `mud store <version>, and` when it takes both), or `mud store <version>: nothing in the project's build uses it`.
- Of an open build ([wrapped.md](wrapped.md), "Open and isolated builds") also: one row for each package found through pkg-config or the project's own `find_*` calls, however many ways it is looked up, each library left to `FetchContent` (`FetchContent: <url>`), and each file the configure downloads with no hash (`downloaded at <file>:<line>, with no hash: <url>`).
- A dependency the index builds on other systems only ([index.md](index.md), "Systems") says so: `not built here: the index builds it on windows only`.
- A library that `mud` does not build ([manifest.md](manifest.md), "Libraries that `mud` does not build") has a row with where the last configure found it, its version when it gave one, and `mud add <name>` when `mud` could build it: `this machine: <folder> (<version>), not isolated`; `the platform`; `prebuilt: <folder>`, with `, not isolated` for one outside the project; `not used on linux: mud.toml says how for windows only`. The lookups that `mud` made for it are no rows of their own.
- Before any configure, lists what `mud.toml` says and prints `Note` ``mud build` shows what the project's CMake looks up as well``. With nothing to list, prints `Nothing ...`.
- Builds, fetches and changes nothing. Works in a wrapped project without `mud.toml`.
- It is about the last build: after one with `--toolchain`, that one's, and the first line names the file and the target. So is `mud tree`.

### `mud remove`

- Removes each named dependency from whichever table holds it, and its entry from `mud.lock`. Duplicate names are ignored.
- Removes exactly the lines that define the entry: its `name = ...` line, or its `[dependencies.<name>]` table with the tables below it, from the header to the last key, and the empty lines after it. Every other byte of `mud.toml` is left as it was: a comment between the entry and the next table stays, since it belongs to that table or to the user. Any other form is an error whose help says to edit the file by hand.
- No name given, or a name that is not a dependency, is a usage error (exit 2); nothing is changed, even when other names given were valid. A name in `[overrides]` is not a dependency; the help says to delete its entry there by hand.
- Puts back into `[cmake] from-machine` and `pkg-config-from-machine` what `mud add` of that name took out (`.mud/moved.json` has it, until `mud clean`), each where it was, so that the project builds as before the add; not one the list covers meanwhile (`"*"`). Prints `Adding <entry> to [cmake] <key>: this machine answers it again` for each. One that cannot be put back is a warning that names it.
- Removes with a name what its add had brought along ([wrapped.md](wrapped.md), "Packages that move together") and is still a dependency.
- Prints `Removing <name> from dependencies` (or `from dev-dependencies`) for each, with `: it was added with <name>` for one that came along.
- Deletes nothing from the store, and leaves the lockfile entries of packages that only the removed one needed. `mud update` clears those.

### `mud update`

- Without names: every dependency. With names: those (duplicate names are ignored); a name that is neither a dependency nor in `mud.lock` is a usage error (exit 2). A package named in `[overrides]` is updated as any package only the graph needs.
- What "resolve again" means for each kind of entry is in [lockfile.md](lockfile.md). A library of the index gets the newest version that fits together with the one it has, or the one named after `@`, which may be older than the pinned one, but not lower than what `mud.toml` asks for, nor another than the one its `[overrides]` names. One that only the graph needs moves in the same way, and one that nothing needs any more is taken out of `mud.lock`.
- Prints one line per entry that changed: `Updating <name> <old> -> <new>`, `Updating <name> <new>` (or `Updating <name>` for an archive with no label detail) for an entry that was not pinned before, `Removing <name> from mud.lock: no library of the project needs it any more` for one that was taken out, or ``: mud.toml has it as one that mud does not build`` when its entry is `from-machine` or prebuilt files by now. When a tag moved to a new commit while keeping its name (so old and new labels would match), `<old>` and `<new>` are the first ten characters of the old and new commits; for an archive whose hash changed, the first ten characters of the old and new SHA-256. One of the same version and source whose index entry changed: `Updating <name> <version>: the index builds or links it in another way now`. When nothing changed: `Updating nothing: mud.lock is up to date`.
- After them, one line for each library of the index that was updated without a version named and has a newer one beyond a breaking release ([index.md](index.md), "Which versions fit together"), whether its entry changed or not: ``Available <name> <newest>, which may break code written for <version>: `mud update <name>@<newest>` takes it``. Not for one whose version `[overrides]` settles.
- Fetches and builds nothing.

### `mud index update`

- Needs no project. Fetches the index from its source now, whatever the age of the local copy, and prints `Updating index from <source>`, then `Finished index at <commit, 10 characters>, <n> libraries`.
- A failed fetch, a fetched index that does not load with this `mud`, or one that needs a newer `mud` ([index.md](index.md), "How the format grows"), is an error (exit 1); the copy in use stays.
- With `MUD_REGISTRY` set, or `MUD_INDEX=builtin`, there is nothing to fetch: a usage error (exit 2) whose help says which variable to unset.
- `mud index` without `update`, or with another word, is a usage error.

### `mud tree`

Which package depends on which is learned by configuring each library and is not in `mud.lock` ([lockfile.md](lockfile.md)): it is recorded per build in the store. Each entry's `.mud-meta.json` lists, in `deps`, the entries it was built against ([store.md](store.md)), and `.mud/state.json` lists the entries the last build of each profile used ([generated-cmake.md](generated-cmake.md)). `mud tree` reads those records: the dev profile's, else the release profile's. **It fetches, resolves and builds nothing and needs no network**, so it answers at once; before a build, only what `mud.toml` and the lockfile say is known.

It needs a project, found as for `build` (wrapped mode with and without a manifest included), and prints on stdout:

```
game v0.1.0
  sdl3-image 3.4.10
    sdl3 3.2.20
    zlib 1.3.2 (override)
  mylib 4f1c2ab3d0
  googletest 52eb8108c5 (FetchContent)
[dev-dependencies]
  catch2 3.16.1
```

- The first line is the project: `<name> v<version>`, or the folder's name for a wrapped project without `mud.toml`. Then the entries of `[dependencies]` and the packages the lockfile pins for a `FetchContent` declaration of the project's CMake that `mud.toml` does not name, then a line `[dev-dependencies]` and that table's entries (when it has any); each sorted by name, indented two spaces, and below each package what it was built against, two more spaces per level.
- A package is shown as its name and, from the lockfile, its version; without one, the first ten characters of its commit; for an archive, nothing. Marks follow: `(override)` for a package an `[overrides]` entry steers, `(FetchContent)` for one pinned for a declaration of the project's CMake (`(FetchContent, built with the project)` for one built in the project's own build, which has no store entry and so is never `(not built)`; `(FetchContent, not mud's copy)` when that build left the declared libraries to `FetchContent` ([wrapped.md](wrapped.md), "Open and isolated builds"): the pin stays in the lockfile and the build does not use it), `(dev only)`, `(linux only)` or `(linux, dev only)` for a dependency with `profiles` or `systems` where a project or member names it ([manifest.md](manifest.md), "Dependencies of some profiles"), which is not `(not built)` when the recorded build is of another profile or this is another system, `(not built)` for a package the record holds no entry for, `(<systems> only)` in place of `(not built)` for one the index builds on other systems only ([index.md](index.md), "Systems"), which no build here includes and no warning names, `(from this machine)` or `(prebuilt)` for a library `mud` does not build, which is never `(not built)`, and `(*)` after a package whose dependencies are already shown above.
- **Nothing built yet.** With no record, the dependencies of `mud.toml` and the declared packages are shown marked `(not built)`, with the warning ``nothing has been built yet, so only the direct dependencies are known: run `mud build` to work out what they depend on``. When the record lacks a package `mud.toml` names or one pinned for a declaration (one was added since the last build), other than those built in the project's own build or left to `FetchContent`, the warning is ``the last build did not include `<name>` [and <n> more]: run `mud build` ...``. The exit code is 0.
- `--why <name>` prints instead one line per path from the project to that package, as the labels joined by ` -> ` (`game v0.1.0 -> sdl3-image 3.4.10 -> zlib 1.3.2 (override)`); a path through `[dev-dependencies]` starts with `game v0.1.0 [dev-dependencies]`. At most 100 paths, then `... and <n> more paths`. A name on no path is a usage error (exit 2), ``` `<name>` is not in the dependency graph of `<project>` ```, whose help is the warning above when a package is not built, else that no dependency was built against it.

### `mud doctor`

Checks what a build needs on this machine and prints, on stdout, one line per check: its status padded to six columns (`ok`, `warn` or `fail`), its name padded to ten, what it found, and for `warn` and `fail` `; fix: <what to do>`:

```
ok    compiler  AppleClang 21.0.0, /Library/Developer/CommandLineTools/usr/bin/clang++; C++20 needs 12 or newer
ok    xcode     /Library/Developer/CommandLineTools, macOS SDK 27.3
ok    cmake     4.5.1, managed, /Users/me/.mud/tools/cmake-4.5.1/...
ok    ninja     1.13.2, managed: downloaded by the first build
warn  git       not found: needed for libraries with a git source; fix: xcode-select --install
ok    home      /Users/me/.mud, writable, 2.1 GB (store/ 1.4 GB, src/ 412.6 MB, tools/ 256.1 MB, build/ 0 bytes); deleting its build/, src/ or store/ frees space, and builds make again what they need
ok    index     built into mud, 144 libraries, as old as this mud binary: 12 days ago
ok    network   github.com answers
```

| Check | What it looks at | `fail` when |
|---|---|---|
| `compiler` | The compiler detection of [toolchain.md](toolchain.md) (`CC` and `CXX` included): its identity, version and path, against the oldest version with C++20, `mud`'s default standard (Apple Clang 12, Clang 10, GCC 8, MSVC 19.29; older is `warn`) | No compiler is found; the fix is the detection error's help. A `CC` or `CXX` that holds a command (`ccache cc`, `gcc -m32`), which an open build takes and an isolated one refuses, is `warn` and says so |
| `xcode` (macOS) | `xcode-select -p`, and the SDK version | The command line tools are not installed; fix `xcode-select --install`. Or the folder that is selected does not exist, as after Xcode was deleted; the fix is that of [toolchain.md](toolchain.md), "The SDK on macOS" |
| `msvc` (Windows) | The Visual Studio install of the detected compiler (`VSINSTALLDIR`) and the Windows SDK | No Windows SDK. Without a compiler the row is left out: `compiler` says why. So it is with one that needs neither, such as MinGW's |
| `cmake`, `ninja` | `MUD_CMAKE`, `MUD_NINJA`, or the managed tool: its version and path, or that the first build downloads it; on a system without glibc the system's own ([toolchain.md](toolchain.md), "Managed tools"). Nothing is downloaded | The system has none, where the download cannot run. The variable names no executable file, or a program whose `--version` does not answer like the tool; a `MUD_CMAKE` older than 3.28 |
| `git` | `git` on `PATH` and its version | Never: missing is `warn`, with the install command of [store.md](store.md), and so is one that does not run (macOS' `/usr/bin/git` without the developer tools) |
| `perl` (Windows) | `perl` on `PATH`, which OpenSSL's build and other `commands` recipes run there ([backends.md](backends.md)) | Never: missing is `warn`, with `winget install StrawberryPerl.StrawberryPerl` |
| `home` | The per-user folder: whether it exists, is writable, and its size on disk with that of its `store/`, `src/`, `tools/` and `build/`, and how to free space (deleting `build/`, `src/` or `store/` there, [store.md](store.md), "Layout"; `mud` never deletes store entries itself) | A file cannot be written in it, or, before it exists, in the folder it would be made in. Something in it, down to an entry of `store/` or `src/`, belongs to another user. On macOS, its disk is one where the system keeps a file `._<name>` beside each file (exFAT), which CMake would read |
| `index` | The index, loaded as every command loads it: where it comes from (the copy fetched from `MUD_INDEX`'s source with its commit, built in, or the folder `MUD_REGISTRY` names), how many libraries, and its age (when it was fetched, the `mud` binary's, or the newest file's in that folder). Nothing is fetched | It does not load. A fetched copy that does not load, in whose place the built-in index answers, is `warn` |
| `network` | Whether `https://github.com` answers `curl` within 5 seconds, with a certificate it trusts, or else what `curl` says; and whether git reads the repository of the index there: git has a proxy, certificates and rewritten addresses of its own | Never: no answer is `warn` |

- Nothing is written but a probe file in the per-user folder, or in the nearest folder above it that exists, which is deleted at once, and what compiler detection caches there under `toolchain/` ([toolchain.md](toolchain.md)); the `home` check looks at the folder before that. Nothing is downloaded or built. No project is needed.
- When a check fails, the last line is the error ``building is not possible until the checks marked `fail` are fixed`` on stderr, and the exit code is 1. Otherwise it is 0, `warn` included.
- The wording after the check's name is not part of this contract.

### `mud completions`

`mud completions <shell>` prints on stdout a script that completes `mud`'s command names, the flags of each command and of every command, the commands and help topics after `mud help`, and the shells after `mud completions`. It is generated from the same table of commands and flags the parser uses, so it cannot fall behind it; where nothing is known (a file, `-C`'s folder), the shell's own completion of file names applies.

| Shell | Loaded with |
|---|---|
| `bash` (3.2 or newer) | `eval "$(mud completions bash)"`. Not `source <(...)`: in bash 3.2, which macOS has, that reads nothing |
| `zsh` | `source <(mud completions zsh)` after `compinit`, or saved as `_mud` in a folder of `fpath` |
| `fish` | `mud completions fish \| source`, or saved as `~/.config/fish/completions/mud.fish` |
| `powershell` | `mud completions powershell \| Out-String \| Invoke-Expression`, for example in `$PROFILE` |

No shell, or another one, is a usage error whose help lists these four. The script's text is not part of this contract.

### `mud search` and `mud info`

Both read the index through the function every command loads it with ([index.md](index.md)): the fetched copy, or `MUD_REGISTRY`'s folder, or the built-in one. They never fetch it. They need no network and no project, write nothing, and print on stdout.

`mud search [<word>...]` lists every library of the index that has each `<word>` in its name, title, description, one of its `find` names, or its source or `repositories` URL, case ignored; without a word, every library. The words need not be in the same place, and several in quotes are the same as several. Of a URL, only what follows the host counts, unless the word has a `/`: `http`, `git` and `com` are in nearly every URL and say nothing of a library. One line each, sorted by name, in aligned columns: name, newest version, how it is built (`cmake`, `sources`, `autotools`, `meson` or `commands`), and the description, after `<title>: ` when the library has a title other than its name. One without a description shows its source URL there:

```
nlohmann-json  3.12.0  cmake     JSON for C++ with the feel of a standard container, header-only
```

When nothing matches, stdout is empty, a warning says so (``no library in the index matches `<words>` ``), and the exit code is 0.

`mud info <name>` prints the library at its newest version, and `mud info <name>@<version>` at that one: a first line `<name> <version>`, with the title in parentheses when it has one other than its name, then one `<label>  <value>` line each, indented two spaces with the label padded to ten columns: `about`, `licence`, `homepage` and `docs` (what its `library.toml` says, each when it is given), `needs` (what to install on this system first, with the package manager in parentheses, a line for each), `versions` (when the index has more than one: all, newest first, a withdrawn one marked `(withdrawn)`), `withdrawn` (the reason, when the version shown is), `from` (the index fetched from its source, with the commit; the index built into `mud`; or the folder `MUD_REGISTRY` names), `source` (`git <url>, tag <tag>` or `url <url>`), `commit` or `sha256`, `also` for each further repository URL, `find` (its own name and its `find` names: what `find_package` calls it by), `targets` (the index's `targets`, else that the default-target rule chooses them when it is built), `build`, and each other setting the entry sets. In a project (found as for `build`, wrapped mode included) that names the package in `mud.toml` or pins it in its lockfile, a section `In this project (<root>):` follows: `table` (the table of `mud.toml` that names it), `pinned` (the version when it has one, and the lockfile's path; or that the next build pins it), and the pinned `source` and `commit` or `sha256` (for a `path` dependency `folder <path>`, as `mud.toml` writes it, which nothing pins further). A name the index lacks that the project pins is shown with `from  not in the index` and that section. A name neither has is a usage error (exit 2), ``` `<name>` is not in the index ```, whose help is the package the name means as a CMake package name (``the package is called `libpng`: mud info libpng``), else an index name within two edits, else `mud search`. A project whose `mud.toml` or lockfile does not load is ignored, not an error.

## Output

- **stdout** carries what the user asked for: the program's output for `mud run`, the test results for `mud test`, the text of `--version`, `help`, `tree`, `search`, `info`, `doctor` and `completions`, the lines of `mud compare`, and the tables of `mud status` and of `mud init` in a CMake project.
- **stderr** carries everything `mud` says about its own work: status lines and errors.
- **Build tools go to stderr.** The output of CMake, Ninja and the compiler is sent to stderr, both streams, so that `mud run prog > out.txt` captures only the program. The project is built by Ninja, which `mud` runs itself in the build folder; what it prints is also kept, for what a failure says it could not find ([wrapped.md](wrapped.md), "Lookups answered not found"). `mud` shows of it:
  - The steps (`[3/10] Building CXX object src/a.cpp.o`), without the `CMakeFiles/<target>.dir/` and the project's path that CMake puts before a source's name. On a terminal each is written over the one before, shortened in the middle to its width. `CLICOLOR_FORCE=1` is set when colour is on.
  - What a step prints, as it comes.
  - Of a step that fails, `FAILED: <name>` and its output. Its command is shown only when it printed nothing, and with `-v`. When Ninja ran CMake again and that failed, what CMake printed is all that is shown: the step's name would be every file CMake writes.
  - Neither `ninja: no work to do.` nor `ninja: build stopped`. The `Building` line comes with the first step, or once Ninja has been at work for 0.3 seconds: a build with nothing to do prints `Finished` alone.
  - With `-v`, everything Ninja prints, with each full command.
- **A terminal.** On Linux and macOS, when stderr is a terminal, Ninja is given one of its own, so that a step is shown when it starts and not when it ends. On Windows it is not, and the step shown is the last that ended.
- **Input.** Ninja has `mud`'s standard input, for a step that asks something (one with `USES_TERMINAL`). A question without a line end is shown at once. Every other program `mud` runs for itself has none.

Status lines are a verb right-aligned to 12 columns, a space, then text:

```
 Downloading cmake 4.5.1
    Fetching fmt 12.2.1
   Resolving sdl3-image 3.4.10
    Building fmt 12.2.1
 Configuring game v0.1.0 (dev)
    Building game v0.1.0 (dev)
    Finished dev in 1.24s, isolated
     Running .mud/build/dev/bin/game
```

- **Progress.** On a terminal, and with neither `-q` nor `-v`, one more line is written over and gone before the next: how much of a download has arrived (`cmake-4.5.1-linux-x86_64.tar.gz: 21 of 64 MB`, and before the first byte `cmake-4.5.1-linux-x86_64.tar.gz: waiting for github.com`), that an archive is unpacked, which step a dependency's build is at, and that a pin is checked with its repository ([lockfile.md](lockfile.md), "What the repository is asked"). Elsewhere nothing of it is written.
- **Interrupts.** On Ctrl-C the running program ends first (Ninja deletes what it had half made), then `mud` ends by the same signal, with no error of its own. The next run goes on from there. On Windows, `mud` itself ends what still runs of a tool after two seconds, and at a second Ctrl-C at once: a Ninja of the machine's own (`MUD_NINJA`) may not pass the interrupt on. When `mud` is stopped in another way, what it runs is ended too ([store.md](store.md), "Locks").
- Verbs in use: `Creating`, `Keeping`, `Downloading`, `Using`, `Fetching`, `Resolving`, `Trimming`, `Waiting`, `Copying`, `Configuring`, `Building`, `Finished`, `Running`, `Testing`, `Adding`, `Updating`, `Removing`, `Observing`, `Note`, `Nothing`, `Missing`, `Skipping`, `Moving`.
- A dependency's **label** is its name followed by: the version, when `mud.lock` has one; else the tag it was asked for by; else the first 10 characters of its commit; else, for a `path` dependency, its path in parentheses (`greet (../greet)`); else nothing (an archive).
- `Finished` ends with which kind of build it was: `, isolated` for every project without its own CMake, whose builds always are, and for one with it `, isolated`, `, isolated but for <N>`, `, no library from this machine` or `, not isolated`, with a `Using ...` line before it about what comes from this machine when the project was configured since that was last said ([wrapped.md](wrapped.md), "What is said"). An open build's `Configuring` line ends in `as CMake does on this machine`.
- `Using FetchContent for the libraries the project declares, as CMake does: mud's copies do not fit (<why>)`: once, when an open build leaves them to it. After a configure that failed with them, it is said when the one without them goes through; where that fails too, `mud`'s copies are tried again at the next build.
- `Using <label>, declared at <file>:<line>`: once per package pinned for a new or changed `FetchContent` declaration of the project's CMake ([wrapped.md](wrapped.md), "FetchContent declarations").
- `Using <label> in the project's build (<why>)`: once, when a declared package is first built in the project's own build because the store's copy cannot stand in for it (`it installs a shared library`, ``CMakeLists.txt:12 changes its target `gtest` ``; [wrapped.md](wrapped.md), "Built with the project").
- ``Using the `commands` recipe of `<name>`'s own mud-package.toml``: before the `Building` line of an entry whose `commands` recipe comes from the library's own file, which runs commands on this machine ([index.md](index.md), "The library's own file"). ``Using the `commands` recipe of `<library>`'s mud.toml for `<name>` `` when it comes from the `[dependencies]` of a library that is a `mud` project.
- `Fetching <label>`: once per source that is actually fetched (`Fetching <vendored> (for <name>)` for a `vendor` source). `Resolving <label>`: once per package whose dependencies have to be worked out by configuring it. With `-v`, `Trimming <label>: <option>=<value>, ...`: after `Resolving`, when trimming switched options of that package ([interception.md](interception.md), "Trimming"). `Building <label>`: once per store entry that is actually built. A dependency that is already in the store prints nothing.
- `Waiting for <label>, which another mud process is building` (or `is fetching`), and `Waiting for another mud process to finish with this project`.
- `Finished <profile> in <time>, <kind>`: the time includes downloading CMake and Ninja, everything done for dependencies and what is looked at after the build for the lines before this one, and not the wait for another `mud` process.
- During configure, CMake's output is hidden unless configure fails or `-v` is given.
- `-q` hides status lines, and hides build-tool output unless the build fails.
- Colour only when stderr is a terminal and `NO_COLOR` is not in the environment (set to anything, even empty, disables it). A console of Windows shows escape sequences as text until it is asked to read them, so `mud` asks; one that cannot gets no colour.
- **The code page of a console on Windows** is UTF-8 while `mud` works, and what it was before when `mud` ends or is interrupted, and for the programs of `mud run` and `mud test`. The compiler writes in the console's code page, and Ninja keeps the paths of headers as the compiler writes them: in another one, no header in a folder such as `José` would be found again.
- A fault of `mud`'s own (an exception that no module caught) is an error like any other, with where to report it as its help, and exit code 1.

### What reaches the terminal

Names, versions, URLs, paths and messages come from files that others wrote (`mud.toml`, `mud.lock`, an index entry, a library's `mud-package.toml`) and from tools that read such files. None of it may move the cursor, change the title, hide text or rewrite a line that is already shown.

- **What `mud` says itself**, on stderr and in its tables on stdout, is plain text. Every control character in it but the newline and the tab is written out: `\x1b`, `\x07`, `\u202e`. That is all of C0 and C1, DEL, Unicode's line separators and the marks that override the direction of text. A user name and password in a URL are left out, as before.
- **The steps of a build and `FAILED: <name>`**, and the progress line, are lines of `mud`'s own that hold the name of a file or a target: the rule above is theirs. What a step prints is a tool's, below.
- **The output of tools that `mud` runs** (CMake, Ninja, the compiler, the build of a `commands` recipe), when `mud` prints it, loses the same characters and every escape sequence, but for those that set colours (`ESC [ ... m`; not the one that conceals text). A carriage return alone ends the line. A colour that the output leaves on is switched off after it.
- **With `-v` on a terminal** that output goes there as it is: the user asked to see what the tools print. Into a file or a pipe it is treated as without `-v`.
- **The user's own programs** print what they like: `mud run`'s program, and CTest with the tests it runs, have stdout and stderr to themselves.
- The log file of a dependency's build holds the output as it was.

One module does this (`util/log.hpp`); a unit test finds any other place that prints.

### Errors

```
error: <message>
  help: <what to do>
```

The message is one line, starts lower-case and has no trailing full stop. The help line is omitted when there is nothing useful to say. A suggestion ("did you mean `warnings`?") goes on the help line: for a mistyped key, command, flag, help topic or dependency, the known name within two edits of it.

- `mud.toml` and `mud.lock` are named from the current folder when they are in it or below (`mud.toml:7: ...`), else by their whole path.
- When a download, a fetch or a check with a repository fails because the network cannot be reached, the help is `check the network connection; if you use a proxy, check HTTPS_PROXY too`, unless the error has another. So a certificate that is not trusted has one that names `CURL_CA_BUNDLE` and git's `http.sslCAInfo`, and the answers 401, 403 and 429, a proxy that asks for a password (407) and a connection that broke off have theirs (`network_help` in `src/util/fetch.cpp`). On Windows, whose `curl` reads certificates from Windows alone, the first names Windows' store and git's `schannel`. A `curl` that fails there because no list of revoked certificates can be had is run once more with `--ssl-revoke-best-effort`, which is how git asks. For a failure over ssh, the reason ends in what ssh said.
- When a native package does not build because a header or a library is not found, and a library of the index has it that is no dependency yet, the help is ``` `fmt/format.h` belongs to `fmt`: mud add fmt ```, with `--dev` when only tests include it. Before that come the headers of the project itself: one in a folder where nobody looks (the help gives the line for `mud.toml`), one that is included without its folder, one that a template in the wrong folder would make, and one of another member (``mud add engine -p game``). On Windows, where `<x.h>` looks in `src/` too, a name that is not declared gets a help that names the files there which are called as a header of the system. When only the link fails, for symbols that are not there, and the source that the linker names has an `#include <...>` of such a library, whose header is then the system's own or the project's: ``` `zlib.h`, which `src/main.cpp` includes, belongs to `zlib`, and the build does not link that: mud add zlib ```.
- When a program or a test of a native package does not link because nothing in it has a `main`, the help names it and says where one comes from: doctest's definition, for one that has `doctest`; else that each file in `src/bin/` and `tests/` is a program of its own.

### Warnings

```
warning: <message>
```

On stderr, one line, same style as an error message. Hidden by `-q`. A warning never changes the exit code. Those of `build`, `run` and `test` are said together, before `Finished` or the error, so that a long build does not scroll them away; with `-v`, when they arise. They are:

| When | The message names |
|---|---|
| The discovery loop promoted an optional lookup after a failed configure ([interception.md](interception.md)) | The dependency, the package it was given, and that this is a guess |
| A dependency looked for a package that is in the graph only because another package requires it, and was not given it | Both dependencies and the name to add to `[dependencies]` |
| An optional cycle was cut | The package built without the other |
| A refresh of the index failed (outside `mud index update`) | The source's URL and git's reason, or that the fetched index does not load; or, once, that it needs a newer `mud` and how to get it ([index.md](index.md), "How the format grows") |
| The fetched copy of the index does not load with this `mud` | That the built-in index is used, and why |
| A `path` dependency is pinned (by a build or `mud add`) whose folder is outside the project's repository ([lockfile.md](lockfile.md), "Source strings") | The dependency, its path, and that `mud.lock` records only the path |
| The top-level `CMakeLists.txt` of a wrapped project looks a package up, optionally, before `project()` ([wrapped.md](wrapped.md), "Checks before configuring"), at each configure | The file and line, the package, and that it is not found there |

### Dependency errors

Every one of these names the dependency in back-ticks. Tests match on the parts listed.

| Situation | The message also contains | The help | Exit |
|---|---|---|---|
| No source given and not in the index | `not in the index` | The name in the index it is near, and the `git` form | 2 |
| The manifest asks for a higher version than the index has | Both versions | | 2 |
| A URL that belongs to an index package of another name | That package's name | | 2 |
| `mud.lock` is invalid or too new | `mud.lock` | Delete it, or upgrade `mud` | 2 |
| `git` is not installed | `git` | The platform's install command | 1 |
| A tag or branch does not exist | The tag or branch | Up to ten that do | 1 |
| A fetch failed, or an archive's hash is wrong | The dependency name and the URL | | 1 |
| No `CMakeLists.txt` | `no CMakeLists.txt` | `subdir`; or a `build` recipe, in `mud.toml` or the library's own `mud-package.toml` | 1 |
| The library's own `mud-package.toml` is invalid, sets a key it may not, or does not combine with the index and `mud.toml` | `mud-package.toml` and the key | Where the key may be set | 1 |
| A `mud` project dependency whose package has another name | `is the mud package <name>` | The entry to write under that name | 1 |
| A `mud` project dependency without a library | `is a mud project without a library` | Only a library can be a dependency | 1 |
| Two `mud` libraries ask for one package differently, or one asks with its own source or settings for a package already built from the index | `ask for <package> in different ways`, or `has it already` | Settle it in the project's `[overrides]` | 1 |
| A `path` dependency's folder does not exist | `the folder <path> (<absolute folder>) does not exist` | A `path` is relative to the folder of the `mud.toml` that names it | 1 |
| A fetched `mud` library depends on a package by `path` | `depends on <package> by path` | Give the package a source in the project's `[overrides]` | 1 |
| A `mud` library's dependency exports no library to link | `has no library to link` | | 1 |
| A required lookup maps to nothing | The lookup's name, and its URL for `FetchContent` | Declare it with a `git` URL, switch the feature off with `options`, or (for `FetchContent`) `vendor` | 1 |
| A required lookup the store's copy does not satisfy | The version and required components asked for, and the package's own reason | For a wrapped project, the `mud add` of the packages that provide the components it lacks | 1 |
| A required cycle | The packages of the cycle | | 1 |
| Configure, build or install failed | `configuring`, `building` or `installing` | The log file. That the disk is full, when the output of the step says so. Which submodule was not fetched and how to fetch it, when the output points at one ([store.md](store.md), "Submodules") | 1 |
| A leak | The path picked up | Declare the package, or switch the feature off | 1 |
| A source or header of a library that is a link out of the library's folder | The path, and what it leads to | Move what the link leads to into the library's folder | 1 |
| It installs a shared library | The file | Set the library's option that switches its shared build off, or ask for the shared one with `BUILD_SHARED_LIBS` | 1 |
| It is asked for as a shared library and cannot be one ([interception.md](interception.md), "Shared libraries") | `is asked for as a shared library`, and why | What to set instead, or to remove `BUILD_SHARED_LIBS` | 1 |
| Its DLL exports nothing | The file, and `exports nothing that a program could link` | `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS` | 1 |
| It installs nothing | `installs nothing` | No install rules, or behind an option | 1 |
| It installs a file outside its prefix | `installs <file>, outside its prefix` | Absolute destination in an install rule | 1 |
| A required allowlisted system package is missing | `a system package that is not installed` | The distribution's install command, or switch the feature off | 1 |
| A wrapped project's required lookup of an allowlisted tool finds nothing | `needs <program>, which is not installed` (`flex` for `FLEX`, `pkg-config` for `PkgConfig`); with components required, `needs <program> with <components>, which this machine does not have` | The platform's install command. On macOS `xcode-select --install`, and not Homebrew: the lookup sees only the build environment's `PATH` (`/usr/bin`, `/bin`), where the Xcode command line tools put `git`, `perl`, `flex`, `bison` and `python3` | 1 |
| The same for `Python` or `Python3` with a `Development` component, which may be installed where an isolated build does not look | `needs Python's development files, which an isolated build did not find` | ``add `from-machine = ["Python"]` under [cmake], which lets it search this machine for Python``; on Linux then what installs them | 1 |
| It installs no CMake package (and no `.pc` file, headers alone, or headers plus one static library to generate one from) | `installs no CMake package`, or `defines no target` | What headers and static libraries it installed, and what `mud` generates a package from | 1 |
| Every installed CMake package failed to load or is broken | `installs no usable CMake package` | Set the library's option that leaves the broken part out, or name the components its package needs in `components` | 1 |
| The same, and a package looked up Python's development files (pybind11) | `installs no usable CMake package: <package> looks up Python's development files, which mud does not provide` | Build a Python module with Python's own build tools (pip with scikit-build-core or setuptools) | 1 |
| A chosen or default target belongs to a broken package | `cannot link <target>: its CMake package <find> is broken` | Choose another target, install the missing platform package, set an option, or add the missing dependency | 1 |
| No default target, or an unknown name in `targets` | Its exported library targets | The `targets = [...]` line, for `mud.toml` and for the library's own `mud-package.toml` | 1 |

## The project's folder

A command that works on a project takes the nearest `mud.toml` from the starting folder (the current one, or `-C`) upwards, and works on the workspace that project is a member of, when there is one ([workspace.md](workspace.md)). On Windows the starting folder is taken in the case it has on disk, as CMake takes it, so a project is the same one from `d:\app` and `D:\App`; links and short names stay as they are given.

- The `mud.toml` in the starting folder is used whoever it belongs to: that folder was chosen.
- Above it, the folder and its `mud.toml` must belong to the user who runs `mud` or to the owner of the starting folder. The search ends at the first that does not: `/tmp/mud.toml` is not the project of whoever builds in `/tmp/x`. A `mud.toml` passed over is named in the error, exit 2. Two owners count because a container often runs as root on a folder of the host.
- Nothing else ends it: not a `.git`, because a library in a submodule belongs to the project around it, and not a file system boundary, because a mounted folder does too. `cargo` searches the same way without looking at owners; `git` looks at owners and stops at both.
- On Windows the owner is the one of the folder's and the file's security information, a link's own. What belongs to the Administrators group, the system account or the Windows installer counts as the user's: they may change the user's files anyway, and what an administrator makes from an elevated prompt belongs to the group. The check is needed there too: a folder made directly on a drive (`C:\work`) lets every user of the machine add files. An owner that cannot be read counts as another user's.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Success |
| 1 | The work failed: a compile or link error, a failing test, a failed download, no compiler found, a file that could not be written |
| 2 | The request or the project is wrong: see below |
| other | `mud run` only: the program's own exit code |

Exit code 2 covers everything the user fixes by changing the command or the project's description:

- an unknown command or flag, a missing or malformed argument, `-q` with `-v`, `-j 0`, `mud help <unknown>`, `mud help --all <name>`;
- no `mud.toml` found (for `build`, `run`, `test`, `clean`, `add` and `tree`: nor a `CMakeLists.txt` in the starting folder; the help mentions `mud init`, `mud new` and `CMakeLists.txt`), or `-C` naming a folder that does not exist;
- the wrapped-mode errors of [wrapped.md](wrapped.md) marked exit 2;
- an invalid manifest, or a layout problem (nothing to build, duplicate target names, a `main` file that does not exist);
- `mud run` with several executables and no `--bin` (the help lists them), an unknown `--bin`, or no executable at all;
- `mud test` with an unknown test name;
- `mud completions` without a shell or with an unknown one; `mud info` of a name that is neither in the index nor in the project, `mud tree --why` of a name that is not in the graph;
- `mud new` on an existing folder, or an invalid package name;
- the usage errors of `add`, `remove` and `update`;
- a dependency problem that is found before anything is fetched or built: the rows marked 2 under "Dependency errors".

A dependency problem that is found by fetching or building is exit code 1, even when the fix is a line in `mud.toml`.

## Environment variables

| Variable | Meaning |
|---|---|
| `MUD_HOME` | Location of the per-user folder. Default `~/.mud`, `%LOCALAPPDATA%\mud` on Windows. |
| `MUD_CMAKE`, `MUD_NINJA` | Use these executables instead of the managed ones. |
| `MUD_REGISTRY` | A folder of index files to use instead of the index; nothing is fetched ([index.md](index.md)). |
| `MUD_INDEX` | Where the index is fetched from: `<git repository>[#[<branch>][:<folder>]]`, or `builtin` for the copy inside `mud` only. Default `https://github.com/flicksell/mudskipper-index#main` ([index.md](index.md)). |
| `MUD_NO_PACKAGE_COMMANDS` | Refuse a `commands` recipe that comes from neither the index nor the project's `mud.toml`: from a library's own `mud-package.toml`, or from the `mud.toml` of a library that is a `mud` project, for one of its dependencies ([index.md](index.md), "The library's own file"). |
| `MUD_UNPACK_LIMITS` | `off`: unpack an archive however much it holds. Any other value is ignored ([store.md](store.md), "Unpacking"). |
| `CC`, `CXX` | Choose the compiler. |
| `NO_COLOR` | Disable colour. |
| `MUD_NO_AGENTS` | `mud new` and `mud init` write no `AGENTS.md`, as with `--no-agents`. |

A `MUD_*`, `CC` or `CXX` variable set to an empty string counts as unset. One of `MUD_CMAKE`, `MUD_NINJA`, `CC` and `CXX` that names something that is not an executable file, or a `MUD_REGISTRY` that is not a folder, is an error (exit 1) that starts lower-case and names the variable. In an open build `CC` and `CXX` may hold arguments too ([toolchain.md](toolchain.md), "Compiler detection").

No other variable of the user's environment reaches CMake or the compiler in the build of a dependency or in a native or isolated project ([toolchain.md](toolchain.md), "Build environment"), but for those that `[cmake] environment` names and those a lookup left to the machine reads ([wrapped.md](wrapped.md), "Adoption"). An open build gets the user's environment whole ([toolchain.md](toolchain.md), "The environment of an open build").
