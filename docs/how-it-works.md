# How it works

You don't need this page to use `mud`. It explains what happens on your machine: where libraries are kept, what `isolated` means, and what `mud` does with CMake.

## What a build does

1. `mud` reads `mud.toml` and downloads the libraries you don't have yet.
2. It compiles each new library with your compiler, and keeps the result.
3. It writes a CMake project from your `mud.toml`, and builds it with Ninja. If you have a CMake project already, it uses that.

If nothing has changed, it goes straight to the last step.

## The store

Compiled libraries are kept in one folder and shared by all your projects. It is called the store. It is in `~/.mud`, or in `%LOCALAPPDATA%\mud` on Windows:

| Folder | Holds |
|---|---|
| `store/` | Compiled libraries |
| `src/` | Their source code |
| `tools/` | CMake and Ninja |
| `index/` | The list of libraries |
| `build/` | Logs of library builds |

Each library is compiled once for each compiler, version and set of options. When you change one of these, `mud` compiles it again and keeps the old copy too, so going back takes no time.

### Free space

`mud` doesn't delete old libraries by itself. You can delete `build/`, `src/` or `store/` whenever you like, and the next build makes again what it needs. The files are read-only, so make them writable first:

```sh
chmod -R u+w ~/.mud/src && rm -rf ~/.mud/src
```

On Windows, in PowerShell:

```powershell
Remove-Item -Recurse -Force "$env:LOCALAPPDATA\mud\src"
```

`mud doctor` shows how large the folders are.

### Move the folder

To keep it on another disk, move the folder and set the environment variable `MUD_HOME` to the new place. On Windows, in PowerShell:

```powershell
robocopy "$env:LOCALAPPDATA\mud" D:\mud /E /MOVE
[Environment]::SetEnvironmentVariable('MUD_HOME', 'D:\mud', 'User')
```

Then open a new terminal. On macOS, the disk has to be formatted as APFS. A folder on a network, such as `\\server\share\mud`, doesn't work.

## Isolation

Most C++ builds use whatever happens to be installed. That is why a project builds on one machine and not on the next. `mud` keeps the machine out: a build uses your compiler, the system itself and the libraries in `mud.toml`, and nothing else. When a build is like that, its last line says `isolated`. Other tools call this a hermetic build.

This is how it works:

- **Your shell's settings don't count.** Variables such as `CFLAGS` and `PKG_CONFIG_PATH` are left out.
- **CMake looks in the right places only.** A library asks for zlib and gets the one from `mud`, not the one from Homebrew.
- **CMake can't download anything** while it configures.
- **Every library is checked** after it is compiled. If it used a header or a file from elsewhere, `mud` refuses it and names the file.

A project with a `mud.toml` is built this way, unless you tell it to [use a library from your machine](from-machine.md). A [CMake project](adopting.md) starts with the libraries of your machine, and becomes isolated when you want it to.

### What isolation does not cover

- **The compiler and the system.** Two machines with different compilers can still get different results.
- **Programs that a build runs**, such as Python or Perl, come from your machine.
- **On Linux, packages in `/usr`.** A library that looks there without asking CMake can find one.
- **On macOS, the libraries in Apple's SDK**, such as its zlib. A CMake project that links one by name gets it, until you `mud add` your own.
- **Security.** Compiling a library runs its build scripts as you. Only add libraries that you trust.

## How your CMake files find the libraries

CMake lets another program answer `find_package`. `mud` does that: your CMake files stay as they are, and `find_package(ZLIB)` gets zlib from `mud`. FetchContent, pkg-config and `find_library` are answered too.

In an isolated build, a library that isn't in `mud.toml` is "not found". If your project requires it, the build stops and gives you the `mud add` command.

## What is in `.mud/`

Everything that `mud` generates for a project is in its `.mud/` folder. Your programs are in `.mud/build/dev/bin/` and `.mud/build/release/bin/`. You can read the CMake file that `mud` wrote, `.mud/gen/CMakeLists.txt`, but don't edit it, because `mud` writes it again. Your own CMake goes into [`build.cmake`](build-cmake.md).

`mud` doesn't trust a `.mud/` that it didn't make itself, for example one that came with a download. It starts a new one.

The exact rules are written down for [people who work on `mud`](for-contributors.md#the-rules).
