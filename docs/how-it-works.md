# How it works

This page explains what `mud` does behind its commands, for a reader who wants to know whether to trust it: where libraries are kept and when one is built again, what isolation keeps out, how the lookups of a CMake project are answered, and what `mud` generates.

## What a build does

1. Read `mud.toml` and bring `mud.lock` in line with it.
2. Fetch the sources that are missing.
3. Build each library that is not in the store yet, dependencies first.
4. Generate a CMake project, or use yours, and configure it.
5. Run Ninja.

When nothing in the project or its libraries has changed, `mud` goes straight to Ninja.

## The store

Everything that projects share is in one folder for each user: `~/.mud`, `%LOCALAPPDATA%\mud` on Windows, or where [`MUD_HOME`](environment.md) says.

| Folder | Holds |
|---|---|
| `store/<name>-<key>/` | A built library: headers, libraries, CMake files |
| `src/<name>-<id>/` | The source of a library, at one commit or archive |
| `build/` | Work folders and the logs of library builds |
| `index/` | The fetched index |
| `tools/` | The CMake and Ninja that `mud` downloads |
| `resolved/`, `pins/`, `downloads/` and others | Caches |

### The build key

The `<key>` in a folder's name is a hash of what the library was built from:

- its source, by commit or by the archive's SHA-256
- its options and settings, and the recipe if it has one
- the compiler: version, file and predefined macros, for C and for C++
- the C++ standard, the build type, whether it has debug information and, on Windows, the C runtime
- the SDK on macOS and Windows, and the CMake version
- on macOS, the oldest release and the processors that the program is built for
- the keys of the libraries it was built against
- on Linux, the system libraries it found

Two projects that need the same build share it. Change any of these and `mud` builds a new entry beside the old one, so going back to the old setting costs nothing.

A library that is a folder on your machine (`path`) has the names, sizes and times of its files in the key instead of a commit.

### Free space

`mud` never deletes a library from the store by itself, except in `mud clean` for libraries given by `path`. You can delete `build/`, `src/` or `store/` at any time; the next build makes again what it needs. Sources are read-only, so on macOS and Linux make them writable first:

```sh
chmod -R u+w ~/.mud/src && rm -rf ~/.mud/src
```

On Windows, in PowerShell, `-Force` is needed for the same reason:

```powershell
Remove-Item -Recurse -Force "$env:LOCALAPPDATA\mud\src"
```

`mud doctor` prints the size of the folder and of its parts.

### Move the folder

To keep the folder on another disk, move it and set [`MUD_HOME`](environment.md) to the new place, in the start-up file of your shell. Nothing is downloaded or built again. A program with a [shared library](dependencies.md#use-a-shared-library) starts again after the next `mud build`. On macOS the disk has to have the format APFS; exFAT does not work, but a project may be on such a disk.

On Windows, in PowerShell, `robocopy` also moves the read-only files to another drive:

```powershell
robocopy "$env:LOCALAPPDATA\mud" D:\mud /E /MOVE
[Environment]::SetEnvironmentVariable('MUD_HOME', 'D:\mud', 'User')
```

Then open a new terminal. A network drive with a letter works, but slowly, since the folder holds thousands of small files; a path such as `\\server\share\mud` does not work.

## How a library is built

- **Its source is checked.** A git source has to be the pinned commit, and an archive has to have the pinned SHA-256. Your git settings, such as line-end conversion and filters, do not change what is checked out.
- **It is configured on its own**, as a static library unless you [ask for a shared one](dependencies.md#use-a-shared-library), without its tests, examples, benchmarks, documentation and tools, and without `-Werror`. `mud` turns those off by the names of the library's options. `mud build -v` shows which.
- **Its dependencies are found by watching it.** `mud` records what the library's CMake looks up. A required package comes from your `mud.toml` or the index, is built first, and the library is configured again. An optional package is given only when your project names it, so the result does not depend on chance.
- **It is installed and read.** `mud` loads the installed CMake package and lists its targets. For a library that installs no CMake package, `mud` writes one from its `.pc` files or, without those, from its headers and its single static library.
- **It is checked for leaks**, described below, and only then becomes visible in the store. A build that fails or is interrupted leaves no entry.

You can stop `mud` at any moment and run it again: it goes on from there, and there is nothing to clean up. An entry that loses a file later is built again when it is needed.

Two `mud` processes never build the same library twice at once: the second waits for the first.

## Isolation

`mud` calls a build isolated when it can take no library from your machine. Other tools call this a hermetic build. In `mud` it holds for the libraries, not for the compiler: each library is built from pinned source, with the compiler you have installed.

An isolated build takes nothing from your machine but the compiler, the [platform's own libraries](platforms.md#libraries-of-the-platform) and [programs](platforms.md#programs-that-a-build-runs) that the build runs. Every library in the store is built this way, and so is every project with a `mud.toml`, unless that [takes a library from this machine](dependencies.md#a-library-that-is-already-on-your-machine) or lists something in `from-machine`. No library in the store is ever built against one of those.

Four things keep the machine out:

1. **A clean environment.** `CFLAGS`, `CPATH`, `PKG_CONFIG_PATH` and all other variables of your shell are left out, but for [a few harmless ones](environment.md#variables-your-build-does-not-see).
2. **A toolchain file.** It names the compiler, turns off CMake's package registries and environment lookups, and makes CMake ignore Homebrew, MacPorts and `/usr/local`.
3. **No network.** A configure cannot download. A `file(DOWNLOAD)` with a hash is the exception: `mud` fetches the file itself and checks it.
4. **Answered lookups.** `find_package` finds the store and the platform, and nothing else.

### Leak checks

After building a library, `mud` looks for anything that came from elsewhere, and refuses the library if it finds something:

- paths in the CMake cache
- every header the compiler opened
- paths in the installed CMake and pkg-config files
- shared libraries among the installed files that you did not ask for, and what a shared library loads (Linux)

The error names the file that was picked up.

### What isolation does not cover

- **Linux system packages.** `/usr` holds the system and every `-dev` package you install. A library that searches there without `find_package` can find one, and then builds differently on another machine.
- **Libraries of the macOS SDK.** A project that finds the SDK's zlib, sqlite or curl without `find_package` and pkg-config uses it, and `mud` does not list it. [Add the library](platforms.md#libraries-of-the-platform) to take it from the store.
- **`commands` recipes.** Only their installed files are checked, because there is no CMake cache to read.
- **Your own project.** The leak checks run on libraries, not on your code.
- **Hostile code.** Building a library runs its build scripts as your user. Isolation prevents accidents; it is not a security sandbox. A script that opens a network connection by itself is not stopped.
- **The programs a build runs.** Their versions are recorded, not pinned.
- **Other Linux machines.** The key does not hold the distribution or its C library, so a store belongs to the machine that built it.

## How lookups in a CMake project are answered

`mud` gives CMake a small file to load at the first `project()` call. The file registers itself as CMake's dependency provider, a documented feature of CMake that is asked first for every `find_package` and `FetchContent_MakeAvailable`. Your CMake files stay as they are.

For each lookup, the first of these that applies answers it:

| The package is | Answered by |
|---|---|
| In `[dependencies]`, or needed by one of those | The store |
| Declared with `FetchContent_Declare` | The store, from the declared source |
| Part of the platform, or a program | CMake's own search |
| Listed in `from-machine`, or taken from this machine in `[dependencies]` | CMake's own search, with your environment |
| Anything else, in a build that is not isolated | CMake's own search |
| Anything else, in an isolated build | "Not found". If it is required, the build stops and says how to add it |

A project that looks its libraries up in other ways is served too:

- **pkg-config** gets the `.pc` files of the store first. For a library that installs none, `mud` writes one.
- **`find_library` and `find_path`** search the store's folders first.
- **Old variables** such as `ZLIB_LIBRARIES` and `CURL_INCLUDE_DIRS` are filled in from the library's targets.

After a build that is not isolated, `mud` reads what CMake recorded and what was linked. That is where the count in `Using 2 packages from this machine` and the rows of `mud status` come from: the path of a file decides whose it is, not the command that found it. With none, the build ends in `no library from this machine`. It is still not called isolated: your environment and the network were open to it, and a library you install tomorrow may be found. When a library from `mud.toml` was not used after all, `mud` warns.

## What `mud` generates

Everything is in `.mud/`, in your project:

| Path | Holds |
|---|---|
| `.mud/gen/` | The generated CMake files |
| `.mud/toolchain/` | The toolchain file |
| `.mud/build/dev/`, `.mud/build/release/` | The build folders, with CMake's and Ninja's files |
| `.mud/targets/<name>/` | The same three for a build with [`--toolchain`](cross-platform.md#build-for-another-system) |
| `.mud/host/` | The same three for [programs that a build for another system runs](cross-platform.md#programs-your-build-runs) |

For a project with only a `mud.toml`, `.mud/gen/CMakeLists.txt` is an ordinary CMake file you can read:

```cmake
add_executable(bin_tool
  "${MUD_PROJECT_DIR}/src/main.cpp"
)
set_target_properties(bin_tool PROPERTIES OUTPUT_NAME "tool")
target_include_directories(bin_tool PRIVATE "${MUD_PROJECT_DIR}/src")
target_link_libraries(bin_tool PRIVATE tool)
```

Do not edit it: `mud` writes it again. [`build.cmake`](new-project.md#custom-cmake-buildcmake) is the place for your own CMake code. A project with its own `CMakeLists.txt` gets no generated one.

`mud` uses only a `.mud/` that it made itself, on this machine, in this folder. One that came with a clone or a copy is not used: `mud` makes it again, and moves files in it that are not its own to `.mud.old/`. So a repository cannot bring build files that you did not see.

Outside `.mud/`, `mud` writes `mud.toml` (only `new`, `init`, `add` and `remove`), `mud.lock` and `compile_commands.json`.

## The full specification

The rules behind this page are written down in the [contracts](for-contributors.md#contracts) for people who work on `mud`.
