# Command line

Status: frozen for M0. `add`, `remove` and `update` are specified at the start of M1.

## Commands

| Command | Does |
|---|---|
| `mud new <name> [--lib]` | Creates folder `<name>` with `mud.toml`, a starter source file and `.gitignore`. Fails if the folder exists. |
| `mud init [--lib]` | The same, in the current folder. Never overwrites an existing file. |
| `mud build` | Generates, configures when needed, builds every target. |
| `mud run [--bin <name>] [-- <args>...]` | Builds, then runs an executable with the user's current directory. |
| `mud test [<name>...]` | Builds, then runs tests. Names filter which tests run. |
| `mud clean` | Deletes `.mud/` and the root `compile_commands.json`. |
| `mud help [<command>]`, `mud --help` | Usage. |
| `mud --version` | Prints `mud <version>`. |

### Flags

| Flag | Applies to | Meaning |
|---|---|---|
| `--release` | `build`, `run`, `test` | Use the release profile. |
| `-j <n>`, `--jobs <n>` | `build`, `run`, `test` | Parallel build jobs. Default: Ninja's default. |
| `-v`, `--verbose` | all | Show the commands `mud` runs and full compiler command lines. |
| `-q`, `--quiet` | all | Print nothing but errors and the program's own output. |
| `-C <dir>` | all | Act as if started in `<dir>`. |

### Starter files

`mud new game` writes:

- `mud.toml` with `name`, `version = "0.1.0"` and `cpp = 20`.
- `src/main.cpp` that prints `Hello from game!` and a newline. With `--lib`: `include/game/game.hpp` and `src/game.cpp` defining `int game::add(int, int)`, and `tests/add.cpp` that checks it.
- `.gitignore` containing `.mud/` and `compile_commands.json`.

### `mud run`

- With one executable, runs it. With several and no `--bin`, it is an error whose help lists them.
- The program's stdin, stdout and stderr are passed through untouched.
- `mud run` exits with the program's exit code.

### `mud test`

Runs CTest in the build directory with output shown for failing tests. Exits 0 when every selected test passes, 1 otherwise. No tests is not an error: it prints a status line and exits 0.

## Output

Everything `mud` itself prints goes to stderr, so stdout carries only the user's program.

- Status lines are a verb right-aligned to 12 columns, a space, then text:

  ```
   Downloading cmake 4.5.1
   Configuring game v0.1.0 (dev)
      Building game v0.1.0 (dev)
      Finished dev in 1.24s
       Running .mud/build/dev/bin/game
  ```

- Verbs in use: `Creating`, `Downloading`, `Configuring`, `Building`, `Finished`, `Running`, `Testing`, `Removing`.
- Compiler and CMake output is passed through. During configure, CMake's output is hidden unless configure fails or `-v` is given.
- Colour only when stderr is a terminal and `NO_COLOR` is unset.

### Errors

```
error: <message>
  help: <what to do>
```

The message is one line, starts lower-case and has no trailing full stop. The help line is omitted when there is nothing useful to say.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Success |
| 1 | The build failed, a test failed, or an operation failed |
| 2 | Bad usage or an invalid manifest |
| other | `mud run` only: the program's own exit code |

## Environment variables

| Variable | Meaning |
|---|---|
| `MUD_HOME` | Location of the per-user folder. Default `~/.mud`, `%LOCALAPPDATA%\mud` on Windows. |
| `MUD_CMAKE`, `MUD_NINJA` | Use these executables instead of the managed ones. |
| `CC`, `CXX` | Choose the compiler. |
| `NO_COLOR` | Disable colour. |
