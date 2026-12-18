# Command line

Status: frozen for M0. `add`, `remove` and `update` are specified at the start of M1.

## Commands

| Command | Does |
|---|---|
| `cx new <name> [--lib]` | Creates folder `<name>` with `cx.toml`, a starter source file and `.gitignore`. Fails if the folder exists. |
| `cx init [--lib]` | The same, in the current folder. Never overwrites an existing file. |
| `cx build` | Generates, configures when needed, builds every target. |
| `cx run [--bin <name>] [-- <args>...]` | Builds, then runs an executable with the user's current directory. |
| `cx test [<name>...]` | Builds, then runs tests. Names filter which tests run. |
| `cx clean` | Deletes `.cx/` and the root `compile_commands.json`. |
| `cx help [<command>]`, `cx --help` | Usage. |
| `cx --version` | Prints `cx <version>`. |

### Flags

| Flag | Applies to | Meaning |
|---|---|---|
| `--release` | `build`, `run`, `test` | Use the release profile. |
| `-j <n>`, `--jobs <n>` | `build`, `run`, `test` | Parallel build jobs. Default: Ninja's default. |
| `-v`, `--verbose` | all | Show the commands `cx` runs and full compiler command lines. |
| `-q`, `--quiet` | all | Print nothing but errors and the program's own output. |
| `-C <dir>` | all | Act as if started in `<dir>`. |

### Starter files

`cx new game` writes:

- `cx.toml` with `name`, `version = "0.1.0"` and `cpp = 20`.
- `src/main.cpp` that prints `Hello from game!` and a newline. With `--lib`: `include/game/game.hpp` and `src/game.cpp` defining `int game::add(int, int)`, and `tests/add.cpp` that checks it.
- `.gitignore` containing `.cx/` and `compile_commands.json`.

### `cx run`

- With one executable, runs it. With several and no `--bin`, it is an error whose help lists them.
- The program's stdin, stdout and stderr are passed through untouched.
- `cx run` exits with the program's exit code.

### `cx test`

Runs CTest in the build directory with output shown for failing tests. Exits 0 when every selected test passes, 1 otherwise. No tests is not an error: it prints a status line and exits 0.

## Output

Everything `cx` itself prints goes to stderr, so stdout carries only the user's program.

- Status lines are a verb right-aligned to 12 columns, a space, then text:

  ```
   Downloading cmake 4.5.1
   Configuring game v0.1.0 (dev)
      Building game v0.1.0 (dev)
      Finished dev in 1.24s
       Running .cx/build/dev/bin/game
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
| other | `cx run` only: the program's own exit code |

## Environment variables

| Variable | Meaning |
|---|---|
| `CX_HOME` | Location of the per-user folder. Default `~/.cx`, `%LOCALAPPDATA%\cx` on Windows. |
| `CX_CMAKE`, `CX_NINJA` | Use these executables instead of the managed ones. |
| `CC`, `CXX` | Choose the compiler. |
| `NO_COLOR` | Disable colour. |
