# Troubleshooting

Look for your error message here. The line that starts with `help:` below an error usually tells you what to do.

| Your problem | Page |
|---|---|
| A library can't be downloaded or compiled | [Problems with libraries](troubleshooting-libraries.md) |
| You have a `CMakeLists.txt` | [Errors in CMake projects](troubleshooting-cmake.md) |
| Anything else | This page |

To see more, run `mud build -v`, which shows every command and its whole output. `mud doctor` checks your machine. If you're still stuck, [ask us](https://github.com/flicksell/mudskipper/issues).

## Your code

### A header of a known library is not found

```text
/home/ada/p1/src/main.cpp:1:10: fatal error: 'fmt/format.h' file not found
...
error: building `p1` failed
  help: `fmt/format.h` belongs to `fmt`: mud add fmt
```

Run the command in the last line.

### A header of your own is not found

```text
src/count.cpp:3:10: fatal error: 'letters.h' file not found
...
error: building `tally` failed
  help: `extern/letters.h` is in a folder where nothing looks for headers: in mud.toml, `private-include = ["extern"]` under [lib] names it for your library
```

Add that line to `mud.toml`, or move the header into `src/` or `include/`. [What `#include` finds](manifest.md#what-include-finds) lists the folders.

### `was ended by`

```text
error: `.mud/build/dev/bin/app` was ended by SIGSEGV (segmentation fault)
```

On Windows:

```text
error: `.mud/build/dev/bin/app` was ended by an access violation (0xC0000005)
```

Your program crashed. Start it in a debugger, which stops at the line.

### A test has no `main`

```text
/usr/bin/ld: (.text+0x1b): undefined reference to `main'
...
error: building `p1` failed
  help: `test_parse` has no main(): doctest writes one where DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN is defined before its header is included
```

Every file in `tests/` is a program and needs a `main`. Most test libraries bring one: do what `help` says, or run `mud update` if your test library is an older version. If the file isn't a test but code that several tests share, move it into a folder in `src/`.

### Several programs, or none

```text
error: package `calc` has several executables
  help: choose one with `--bin <name>`: one, two
```

Choose one: `mud run --bin one`. If the message is `has no executable to run`, add a `src/main.cpp`.

### Tests that register themselves do not run

The linker leaves out files that nothing refers to. If your tests are in a library that you depend on, refer to something in that file, or link the whole library in [`build.cmake`](build-cmake.md).

### The sanitizer's library is missing

If the linker can't find `libasan` or `libubsan` on Fedora, run `sudo dnf install libasan libubsan`.

## `mud.toml` and your project

### No project found

```text
error: no mud.toml found in `/home/ada/work` or any folder above it
  help: to start a project, run `mud new <name>`, or `mud init` for this folder; to use one you have, go to the folder with its CMakeLists.txt
```

Go to your project's folder, or name it: `mud -C <folder> build`.

### Unknown table or key

```text
error: mud.toml:6: unknown table [dev-dependecies]
  help: did you mean `dev-dependencies`?
```

Correct the spelling. The [`mud.toml` reference](manifest.md) has every key.

### Cannot insert into existing inline table

```text
error: mud.toml:10: invalid TOML: error while parsing table header: cannot insert 'dependencies.mk.windows' into existing inline table
```

The library is written on one line, and has a table of its own further down. Write it as a table too: `[dependencies.mk]`, with one line for each key.

### A pattern that matches no file

```text
error: `sources` of library `p1` matches no source file: `lib/**/*.cpp`
```

Check the path. In a pattern you can use [`*`, `?` and `**`](manifest.md#source-patterns), and `!` at the start to leave files out, but not `{}` or `[]`.

### `CMakeLists.txt` beside `mud.toml`

```text
error: `CMakeLists.txt` is beside mud.toml, which has no `cmake.root`
```

`mud` doesn't know which of the two to use. To build with your CMake file, add this to `mud.toml`, or else delete the CMake file:

```toml
[cmake]
root = "CMakeLists.txt"
```

### A merge conflict in `mud.lock`

```text
error: mud.lock:5: git left a merge conflict here, which is not resolved
  help: take one side whole with `git checkout --ours mud.lock` (or `--theirs`), then build: mud adds the pins it lacks
```

Do that, and commit the `mud.lock` that the build writes. Don't delete the file, or your libraries move to other versions.

### Git tracks files in `.mud/`

```text
error: git tracks files in .mud/ of this project, such as `.mud/lock`: mud uses only what it made there itself
```

Run `git rm -r --cached .mud`, add `.mud/` to `.gitignore`, and commit.

### A `.mud.old/` folder appears

You copied or moved the project together with its `.mud/`. `mud` made a new one and kept your files from the old one here. Take what you need and delete the folder.

### The project builds from old files

Run `mud clean`, and build again.

### The folder's name has a `;`

```text
error: the path of the project has a `;`, at which CMake cuts it in two: /home/ada/a;b/app
  help: give the folder another name
```

Rename the folder. All other characters work.

## Compiler and tools

### No compiler found

```text
error: no C++ compiler found
```

Install one with the command in `help`. On macOS, the error may instead tell you to repair Apple's tools, for example after you deleted Xcode.

### The compiler does not know the C++ standard

Your compiler is too old for the `cpp` in `mud.toml`. Lower the number, or use a [newer compiler](compilers.md#versions).

### macOS blocks `mud`

macOS says that it couldn't verify `mud`, or can't check it for malicious software. This happens when you downloaded `mud` with a browser. [Install it](getting-started.md#install) with the script or Homebrew, or allow the copy you have: `xattr -d com.apple.quarantine mud`.

## Windows

### A file is in use on Windows

```text
error: building `app` failed
  help: `bin\app.exe` is in use: end it if it still runs, and build again
```

```text
error: cannot remove C:\work\app\.mud\build\dev\bin\app.exe: access is denied
  help: a program has it open: end it if it is one that you built and that still runs, close the editor or the terminal that uses the folder, and try again
```

```text
error: cannot write C:\work\app\.mud\build\dev\build.ninja: the process cannot access the file because it is being used by another process
  help: a program has it open: end it if it is one that you built and that still runs, close the editor or the terminal that uses the folder, and try again
```

Windows can't replace a program while it runs. Close your program, or the editor that has the file open, and build again.

### A path is too long on Windows

```text
error: configuring `app` failed
  help: the build folder's path has 195 characters, and the files that CMake makes in it have about 100 more, but Windows' programs stop at 260: use a folder with a shorter path, such as one below C:\src
```

Move the project to a folder with a shorter path. It should have fewer than 145 characters. If the long path is in `%LOCALAPPDATA%\mud`, set `MUD_HOME` to a short folder, such as `C:\mud`.

### A project on a network share

The message is `the project is on a network share: <folder>`. Give the share a drive letter, for example with `net use S: \\server\share`, and build there.

### `LNK2038` or `__imp_` symbols on Windows

Two parts of your program were compiled for different C++ runtimes. Set [`msvc-runtime`](cross-platform.md#programs-that-need-no-visual-c-redistributable) for the whole project. In a CMake project, give all your targets the same runtime.

### `LNK1104` for a library that is there

The message is `LINK : fatal error LNK1104: cannot open file`, and then a path in `mud`'s folder. It happens when your user name has a letter such as `é`. Set `MUD_HOME` to a folder with plain English letters, such as `C:\mud`.

## Warnings

A warning doesn't stop the build.

| The message has | What it means |
|---|---|
| `is damaged and is built again`, `is damaged and is fetched again` | Files were missing from `mud`'s folder, and `mud` has made them again. If this comes back, a cleaning program may be deleting them, or your disk is failing |
| `the clock was set back since the last build` | `mud` built everything again, because it couldn't trust the times of your files |
| `is in [overrides], but nothing in the dependency graph uses it` | Your `[overrides]` entry does nothing. Check the name |
| `outside this project's repository` | A `path` library that isn't on other machines |
| `the project still takes it from this machine` | Your CMake files name the machine's copy in a way that `mud` can't change |
| `nothing in the project's build uses it` | The library is in `mud.toml`, but your CMake files don't use it |
| `keeps files in Git LFS` | Some files of the library are missing. If you need them, use an archive |
| `looked for libraries this machine does not have` | A library was built without a feature that needs those system packages. To have it, install them and build again |
| `before project(), where mud cannot answer it` | Your CMake files look for a library before `project()`. Move the line below it |

`Waiting for another mud process` is not a problem. Another `mud` is working on the same project, and yours goes on when it's done.
