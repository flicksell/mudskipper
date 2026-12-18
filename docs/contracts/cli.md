# Command line

Status: frozen for M0. `add`, `remove` and `update` are specified at the start of M1.

## Commands

| Command | Does |
|---|---|
| `mud new <name> [--lib]` | Creates folder `<name>` with `mud.toml`, a starter source file and `.gitignore`. |
| `mud init [--lib] [--name <name>]` | The same, in the current folder. |
| `mud build` | Generates, configures when needed, builds every target. |
| `mud run [--bin <name>] [-- <args>...]` | Builds, then runs an executable with the user's current directory. |
| `mud test [<name>...]` | Builds, then runs tests. Names filter which tests run. |
| `mud clean` | Deletes `.mud/` and the root `compile_commands.json`. |
| `mud help [<command>]`, `mud --help`, `mud` | Usage. |
| `mud --version` | Prints `mud <version>`. |

### Flags

| Flag | Applies to | Meaning |
|---|---|---|
| `--release` | `build`, `run`, `test` | Use the release profile. |
| `-j <n>`, `--jobs <n>` | `build`, `run`, `test` | Parallel build jobs, 1 or more. Default: Ninja's default. |
| `-v`, `--verbose` | all | Show the commands `mud` runs and full compiler command lines. |
| `-q`, `--quiet` | all | Print nothing but errors and the program's own output. |
| `-C <dir>` | all | Act as if started in `<dir>`. |

- `-C`, `-v` and `-q` are accepted before or after the command name. Other flags come after it.
- Long flags accept `--flag value` and `--flag=value`. `-j` accepts `-j 4` and `-j4`.
- `-q` together with `-v` is a usage error.
- For `run`, everything after `--` belongs to the program.
- The format of what `-v` prints is not part of this contract.

### `mud new` and `mud init`

- `<name>` must be a valid package name (see [manifest.md](manifest.md)). It is a name, not a path.
- `mud new` fails if the folder exists.
- `mud init` takes the package name from `--name`, else from the current folder's name. An invalid name is an error whose help suggests `--name`.
- `mud init` never overwrites or edits an existing file. Files that already exist are left alone, `.gitignore` included.

They write:

- `mud.toml` with `name`, `version = "0.1.0"` and `cpp = 20`.
- `src/main.cpp` that prints `Hello from <name>!` and a newline.
- With `--lib` instead: `include/<name>/<name>.hpp` and `src/<name>.cpp` defining `int <ns>::add(int, int)`, and `tests/add.cpp` that checks it. `<ns>` is the name with every `-` replaced by `_`.
- `.gitignore` containing `.mud/` and `compile_commands.json`.

### `mud run`

- With one executable, runs it. `--bin` picks one by name.
- The program's stdin, stdout and stderr are passed through untouched.
- `mud run` exits with the program's exit code.

### `mud test`

- Runs CTest in the build directory with output shown for failing tests.
- Names are matched exactly. A name that matches no test is a usage error whose help lists the tests.
- Exits 0 when every selected test passes, 1 otherwise.
- A package with no tests is not an error: it prints the status line `Testing no tests` and exits 0.
- Each test runs with the project root as its current directory.

### `mud clean`

Needs a project: without a manifest it is a usage error, so it never deletes anything in an unrelated folder. With nothing to delete it succeeds.

## Output

- **stdout** carries what the user asked for: the program's output for `mud run`, the test results for `mud test`, and the text of `--version` and `help`.
- **stderr** carries everything `mud` says about its own work: status lines and errors.
- **Build tools go to stderr.** The output of CMake, Ninja and the compiler is sent to stderr, both streams, so that `mud run prog > out.txt` captures only the program.

Status lines are a verb right-aligned to 12 columns, a space, then text:

```
 Downloading cmake 4.5.1
 Configuring game v0.1.0 (dev)
    Building game v0.1.0 (dev)
    Finished dev in 1.24s
     Running .mud/build/dev/bin/game
```

- Verbs in use: `Creating`, `Downloading`, `Configuring`, `Building`, `Finished`, `Running`, `Testing`, `Removing`.
- During configure, CMake's output is hidden unless configure fails or `-v` is given.
- `-q` hides status lines, and hides build-tool output unless the build fails.
- Colour only when stderr is a terminal and `NO_COLOR` is not in the environment (set to anything, even empty, disables it).

### Errors

```
error: <message>
  help: <what to do>
```

The message is one line, starts lower-case and has no trailing full stop. The help line is omitted when there is nothing useful to say. A suggestion ("did you mean `warnings`?") goes on the help line.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Success |
| 1 | The work failed: a compile or link error, a failing test, a failed download, no compiler found, a file that could not be written |
| 2 | The request or the project is wrong: see below |
| other | `mud run` only: the program's own exit code |

Exit code 2 covers everything the user fixes by changing the command or the project's description:

- an unknown command or flag, a missing or malformed argument, `-q` with `-v`, `-j 0`, `mud help <unknown>`;
- no `mud.toml` found, or `-C` naming a folder that does not exist;
- an invalid manifest, or a layout problem (nothing to build, duplicate target names, a `main` file that does not exist);
- `mud run` with several executables and no `--bin` (the help lists them), an unknown `--bin`, or no executable at all;
- `mud test` with an unknown test name;
- `mud new` on an existing folder, or an invalid package name;
- a manifest with dependencies, until milestone 1.

## Environment variables

| Variable | Meaning |
|---|---|
| `MUD_HOME` | Location of the per-user folder. Default `~/.mud`, `%LOCALAPPDATA%\mud` on Windows. |
| `MUD_CMAKE`, `MUD_NINJA` | Use these executables instead of the managed ones. |
| `CC`, `CXX` | Choose the compiler. |
| `NO_COLOR` | Disable colour. |

A `MUD_*`, `CC` or `CXX` variable set to an empty string counts as unset. One that names something that is not an executable file is an error (exit 1) that names the variable.
