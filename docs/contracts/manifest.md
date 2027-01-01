# Manifest: `mud.toml`

Status: Implemented (M1); `[cmake] root` and `conventions` in M2, specified in [wrapped.md](wrapped.md). Keys marked *reserved* are parsed and rejected with "not supported yet" until their milestone.

The manifest lives at the project root. `mud` finds it by walking up from the current directory. Several packages of one repository, each with a manifest, can be one build: [workspace.md](workspace.md).

## Parsing rules

- Unknown tables and unknown keys are errors. The message names the key and, when one is close, suggests the intended spelling.
- A wrong type is an error that names the key, the expected type and the line. Types are named as in "must be a string, found an integer": a string, an integer, a boolean, a float, a date or time, an array of strings, an array of tables, a table.
- When an unknown key is within two edits of a known one, the help line is ``did you mean `<key>`?``. A key of another table (`gui` in `[package]`) and a word that other tools have for one (`exclude`, `arguments`) get a help of their own.
- All paths are relative to the manifest's directory, use `/`, and must stay inside the project (no `..` that escapes, no absolute paths). A `\` in a path is an error on every platform. A dependency's `path` is the one exception to staying inside: it names a folder elsewhere ([Dependencies](#dependencies)).
- `[[bin]]` and `[[test]]` are arrays of tables. Writing `bin = []` or `test = []` is an error.
- The sequence `$<` is an error in any define, in any path written in the manifest (including `subdir`), in any dependency's `targets` or `aliases`, and in the path of any file that becomes part of a target, because CMake would read it as a generator expression. In a define, `$(NAME)`, a line break and a `\` at the end are errors too: they cannot be given to a compiler. Any other text arrives as it is written.
- Option names, in `[cmake].options`, in a dependency's `options`, and in `find-variables`, must match `^[A-Za-z_][A-Za-z0-9_.-]*$`.
- In native mode, a `[cmake].options` entry for a variable that the generated build sets itself ([generated-cmake.md](generated-cmake.md)) is an error, because it would do nothing: `CMAKE_CXX_STANDARD` (the key is `cpp`), `CMAKE_CXX_STANDARD_REQUIRED`, `CMAKE_CXX_EXTENSIONS`, `CMAKE_CXX_SCAN_FOR_MODULES`, with `c` set the same of C, the three `CMAKE_*_OUTPUT_DIRECTORY` and the `MUD_*` variables of `build.cmake`. So it is in `options` of a dependency that is a native `mud` project (exit 1).
- CMake package names in `find` and `module-only`, and component names in `components`, must match `^[A-Za-z0-9_][A-Za-z0-9_.+-]*$`.
- `vendor` request names must match `^[a-z0-9][a-z0-9_.+-]*$`, as in [index.md](index.md): an upper-case letter is an error, not lowered. `FetchContent` compares names without regard to case, so the lower-case spelling answers any.
- Target names in `targets`, and both the alias keys and target values in `aliases`, must match `^[A-Za-z0-9_][A-Za-z0-9_.+-]*(::[A-Za-z0-9_][A-Za-z0-9_.+-]*)*$`.
- Manifest errors exit with code 2.

## Schema

```toml
[package]                       # required
name = "game"                   # required. ^[a-z][a-z0-9_-]{0,63}$
version = "0.1.0"               # required. MAJOR.MINOR.PATCH, optional -prerelease
cpp = 23                        # optional. 11 | 14 | 17 | 20 | 23 | 26. Default 20
c = 17                          # optional. 99 | 11 | 17 | 23. Default: the compiler's default
description = "..."             # optional, not used by the build
license = "MIT"                 # optional, not used by the build
authors = ["..."]               # optional, not used by the build
repository = "https://..."      # optional, not used by the build

[build]                         # optional. Applies to every target of this package
defines = ["NAME", "NAME=VALUE"]  # private compile definitions
links = ["Threads"]             # system libraries of every target. See "System libraries"
flags = ["-O3"]                 # compiler flags, after mud's own; mostly in a table for one system. See "Flags"
warnings = "default"            # "none" | "default" | "all". Default "default"
warnings-as-errors = false
msvc-runtime = "dll"            # "dll" | "static": the MSVC runtime library of the project and its dependencies. Default "dll"
debug-dependencies = false      # true: dependencies of a `dev` build are built to be debugged (toolchain.md, "User-facing profiles")
[build.windows]                 # optional, also .macos, .linux and .unix: `defines`, `links` and `flags`. See "Tables for one system"

[lib]                           # optional. Overrides the library conventions
type = "static"                 # "static" | "shared" | "header-only"
sources = ["src/**/*.cpp"]      # globs. Replaces the default source set. "!src/x/**" leaves files out
include = ["include"]           # public include directories. Replaces the default
private-include = ["third_party/stb"]  # include directories of the library alone, besides src/
defines = ["NAME=VALUE"]        # public definitions, seen by users of the library
links = ["ws2_32"]              # system libraries, linked by users of the library too
[lib.windows]                   # optional, also .macos, .linux and .unix: `sources`, `defines` and `links`

[[bin]]                         # optional, repeatable
name = "tool"                   # required. ^[A-Za-z][A-Za-z0-9_-]{0,63}$
main = "src/tool.cpp"           # required. The file that defines main(), or a pattern: one table for each file
sources = ["tools/*.cpp"]       # optional. Extra sources for this executable only
include = ["third_party/cli"]   # optional. Include directories of this executable only, besides src/
defines = ["NAME=VALUE"]        # optional. Of this executable only
links = ["ws2_32"]              # optional. Of this executable only
files = ["assets", "keys.conf"] # optional. Put beside it. See "Files beside a program"
gui = false                     # optional. true: a program with windows. See "A program with windows"
[bin.windows]                   # optional, as for [lib], and `files`: of the [[bin]] above it

[[test]]                        # optional, repeatable. Same keys as [[bin]], but `files` and `gui`
name = "parse"
main = "tests/parse.cpp"
args = ["--quick"]              # optional. What it is started with. See "Tests"
folder = "tests/data"           # optional. Where it runs. Default: the project's folder

[[test]]
name = "spec"
script = ["python3", "tests/spec.py", "{bin.tool}"]  # a command that is the test, in place of `main`

[dependencies]                  # optional. See "Dependencies"
[dev-dependencies]              # optional. The same form. Linked into tests only
[overrides]                     # optional. The same form. Settles packages of the graph. See "Overrides"

[cmake]
options = { MYAPP_GPU = true }  # CMake cache variables for the project's own configure
script = "build.cmake"          # escape hatch. Default: "build.cmake" if that file exists
root = "CMakeLists.txt"         # wrapped mode: the project's own top-level CMakeLists.txt
conventions = false             # wrapped mode only: apply the layout conventions
from-machine = ["CURL", "Qt6*"] # CMake packages the project's own CMake takes from the machine; ["*"]: all it looks up
pkg-config-from-machine = ["gtk+-3.0"]  # pkg-config modules, the same
variables-from-machine = ["LIBMAD_*"]   # its own find_library/find_path/find_program results
environment = ["XML_CATALOG_FILES"]     # environment variables the project's build reads
toolchain = "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"  # the project's own toolchain file: a package manager's, or one that names what to build for (toolchain.md)
```

The four lists that end in `-from-machine` or are `environment` say what the project's own CMake may take from the machine: its `CMakeLists.txt` with `root`, its `build.cmake` without. They are specified in [wrapped.md](wrapped.md), "Adoption", and, for a project without `root`, in [generated-cmake.md](generated-cmake.md), "What `build.cmake` may do". What the project's own code links from the machine is an entry of `[dependencies]` instead ([Libraries that `mud` does not build](#libraries-that-mud-does-not-build)).

`[workspace]`, with `members` and `exclude`, makes the manifest the root of a workspace, specified in [workspace.md](workspace.md). In such a manifest `[package]` is optional; without it only `[workspace]` and `[overrides]` may be there.

`[profile.*]` is *reserved*.

### Tables for one system

```toml
[lib]
sources = ["src/*.cc"]

[lib.windows]
sources = ["src/*-win32.cc"]
defines = ["NOMINMAX"]
links = ["ws2_32"]

[lib.unix]
sources = ["src/*-posix.cc"]
```

`[build]`, `[lib]`, `[[bin]]` and `[[test]]` take a table for each of `windows`, `macos`, `linux` and `unix`, which is every system but Windows. mud 0.1.1 and older refuse them, as they do `links`, `flags`, and `defines` in `[[bin]]`.

- **What it may hold** is the lists of the table it is in: `defines`, `links` and `flags` in `[build]`; `sources`, `defines` and `links` in the others, and `files` in that of a `[[bin]]`. Everything else is the same on every system. Another key is an error.
- **It adds** to the lists of its table, after them. On macOS both `unix` and `macos` do, in that order wherever they are written, so that the system itself has the last word. (A dependency's table for one system is laid over the entry instead: its keys are settings, not lists of a project's code.) `[lib.windows] sources` adds to the default sources when `[lib]` has none of its own.
- **A source file that it names belongs to that system.** On a system that no table naming the file is for, the file is in no target, whatever other pattern matches it. The `main` of a `[[bin]]` or `[[test]]` is always its own.
- **Every table is checked on every system**: its keys, its definitions, that each pattern matches a file, and that `files` are there. So a mistake in `[lib.windows]` does not wait for somebody with Windows.
- **The system** is the one built for, which a toolchain file may name ([toolchain.md](toolchain.md)). One without a table of its own (Android, the web) has those of `unix`.
- **There is no table for a processor.** Of the sixty projects of a study ([no-cmake.md](../notes/no-cmake.md)) 18 have flags for one, nearly always of single files of a large library: `if(CMAKE_SYSTEM_PROCESSOR ...)` in `build.cmake` says that. A file of assembly tests `__aarch64__` or `__x86_64__` itself.

`include`, `private-include`, `gui`, `args`, `folder` and `script` are the same on every system. A `[[bin]]` or `[[test]]` for one system only has no form either: its file in `src/bin/` or `tests/` may guard its `main`, or be of a kind that one system has ([Source files](#source-files)).

### System libraries

`links` names what the system has and `mud` does not build. An entry is one of:

| Written | Meaning |
|---|---|
| `ws2_32`, `m`, `asound` | The library of that name, for the linker (`-lm`, `ws2_32.lib`). Letters, digits and `_ . + -` |
| `-framework Cocoa` | A framework of macOS |
| `Threads`, `OpenGL`, `OpenMP`, `X11` | What the platform has for it, which differs by system: looked up with CMake's own module, and an error when it is missing. `OpenMP` brings its compiler flag |

- `[build] links` is linked by every target of the package and is private, like its `defines`. It works for a project that is one `src/main.cpp`. `[lib] links` is the library's and of whoever links it, in this package and in others. `[[bin]] links` is that program's.
- The same words, with the same meaning, are the `links` of a `sources` recipe ([backends.md](backends.md)). One place reads and writes them for both: `util/links.hpp`.
- A CMake target (`fmt::fmt`) or a path is an error: the libraries of `[dependencies]` are linked by themselves, and a library file in the project is for `build.cmake`.

### Files beside a program

```toml
[[bin]]
name = "game"
main = "src/main.cpp"
files = ["assets", "config/keys.conf"]

[bin.windows]
files = ["redist/steam_api64.dll"]
```

`files` names files and folders of the project that the program opens while it runs. After every build they are beside it, each by its own name: `assets/`, with all that is in it, and `keys.conf`. 24 of the sixty projects of a study ([no-cmake.md](../notes/no-cmake.md)) put files there. mud 0.1.1 and older refuse the key.

- **The program finds them from its own folder, the same way on every system**, whoever starts it and from where: `mud run`, a person, a test, and what `mud install` installs. Its current folder says nothing of them: `mud run` leaves that where the user is.
- **An entry** is a file or a folder that exists. A pattern is an error, as is `.`: a folder says it. In a folder, hidden files (`.DS_Store`, `.gitkeep`) and hidden folders are left out, and a link is what it leads to, by the rules of "Links" under [What the folders make](#what-the-folders-make).
- **When.** A file is copied when it is new, when it was edited since it was last copied (its size or its time is another), and when it is missing there. In between it is left alone, so what the program itself writes into its configuration file stays until the project's own is edited. What is no longer named, or no longer in the project, is taken away; what `mud` did not put there never is. `mud` does this after Ninja, not by a rule of the build: a folder of thousands of images costs one look at each file, and no program of the build may count on them.
- **One folder.** All programs of a build are in one folder, those of a workspace's members too, so two entries of one name from two places are an error, and so is one with the name of a program or a test. Without regard to case, as for programs. Several programs may name the same file.
- **Where build.cmake has put the program**, they are as well: its `RUNTIME_OUTPUT_DIRECTORY` counts.
- **In a bundle** ([next](#a-program-with-windows)) they are in `Contents/Resources`, where macOS has them and a signature allows them, and beside the program, in `Contents/MacOS`, is a link to each. So a program that looks beside itself finds them, and so does one that asks macOS for its resources (`SDL_GetBasePath()`, `NSBundle`).
- **A test** has no `files`. It runs in the project's folder, or in its `folder`, and opens the project's own. But it is built into the folder that the programs are in, so code that looks beside itself finds there what the programs of its package have, also where those are bundles.
- **In a workspace** they belong to the program: from its member's folder, and installed with its member. A library has none, and brings none to a program of another member: a path that leaves the member's folder is an error.
- **What a build makes** (a compiled shader) is not in the project, and is for `build.cmake` to copy.

### A program with windows

```toml
[[bin]]
name = "Game"
main = "src/main.cpp"
gui = true
files = ["assets"]

[bin.macos]
files = ["art/game.icns"]
```

| | `gui = true` makes |
|---|---|
| Windows | A program without a console: no window of text opens beside its own |
| macOS | An application bundle, `Game.app` |
| Linux and others | Nothing else |

27 of the sixty projects need one of the two. mud 0.1.1 and older refuse the key.

- **`main()` stays.** On Windows such a program starts in `WinMain`, and one that has only a `main` does not link. `mud` has it start where a program with a console does, which calls `main` with its arguments ([generated-cmake.md](generated-cmake.md), "A program with windows"). One that has a `WinMain` keeps it.
- **Its exit code** is `mud run`'s, as of any program. Windows gives it no console, so what it prints is not seen in a terminal; it is where the output goes to a file or another program.
- **The bundle** has an `Info.plist` with the program's name, the version without what follows a `-`, and an identifier, `local.<package>`, or `local.<package>.<program>` when the two have different names, with `-` for `_`. The first `.icns` among `files` is its icon. `build.cmake` can set every property that CMake has for it, the identifier and the whole `Info.plist` too.
- **The icon on Windows** is in a resource file, which is a source like others ([Source files](#source-files)).
- **Only one of the two** has no key: `set_target_properties(bin_Game PROPERTIES MACOSX_BUNDLE OFF)` in `build.cmake` leaves a plain program on macOS.
- Nothing is signed.

### Flags

`[build] flags` are arguments for the compiler, one for each entry, after `mud`'s own, so that they can take one back (`-Wno-unused-parameter`). `mud` does not translate them, so most belong in `[build.unix]` or `[build.windows]`; what GCC and Clang need apart is for `build.cmake`. They go to every C, C++ and Objective-C file of the package, not to an assembler, the resource compiler or the linker, and **never to a dependency**: what is in the store is built with the settings of its entry, and `flags` is in no build key but that of the package itself, when it is a library of another project. Flags for C++ alone in a package that has C files too are `[cmake] options = { CMAKE_CXX_FLAGS = "..." }`.

A flag that has a key is an error that names the key: `-std=` (`cpp`, `c`), `/MD` and `/MT` (`msvc-runtime`), `-l` (`links`). So is an empty one, and one with `$<` or a line break.

What Visual C++ is told without being asked is in [generated-cmake.md](generated-cmake.md), "Visual C++".

### Dependencies

Each entry of `[dependencies]` and `[dev-dependencies]` is `name = <spec>`. The name matches `^[a-z0-9][a-z0-9_.+-]*$`. It is the package's name everywhere: in the lockfile, in the store, in messages.

```toml
[dependencies]
fmt    = "12.2.1"                                              # from the index, at least version 12.2.1
zlib   = "*"                                                   # from the index, the newest version
curl   = { version = "8.20", options = { CURL_ENABLE_SSL = true } }   # from the index, with settings
mylib  = { git = "https://example.com/mylib.git", tag = "v1.2" }
other  = { git = "https://example.com/other.git", branch = "main" }
exact  = { git = "https://example.com/exact.git", rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90" }
arch   = { url = "https://example.com/arch-1.0.tar.gz", sha256 = "<64 hexadecimal characters>" }
near   = { path = "../near" }                                  # a folder on this machine
```

**Where it comes from.** One of:

| Form | Meaning |
|---|---|
| A string, or a table with none of `git`, `url` and `path` | The package of that name in the built-in index ([index.md](index.md)). The string, or the table's optional `version`, is the lowest version the project needs, as [index.md](index.md), "Versions", says it is written, or `"*"` for none in particular. The build uses that version unless something else in it needs a higher one ([index.md](index.md), "Which version a build uses"). There are no ranges and no upper bounds |
| `git` | A git repository. At most one of `tag`, `rev`, `branch`; with none, the default branch. `rev` is the full 40-character commit |
| `url` | An archive: zip (`.zip`, a NuGet `.nupkg`) or tar, plain or compressed with gzip, bzip2, xz or zstd, known by its content, whatever the URL's name. `sha256` is required |
| `path` | A folder on this machine, relative to the folder of the `mud.toml` that names it; it may lie outside the project (`../mylib`). In a workspace, the folder of a member means that member ([workspace.md](workspace.md)). Any other is built where it is, never copied, and rebuilt when a file in it changes ([store.md](store.md), "Path sources"). It is not reproducible: `mud.lock` records only the path ([lockfile.md](lockfile.md)) |

- More than one of `git`, `url`, `path` and `from-machine` (``takes only one of `git`, `url`, `path` and `from-machine` ``), `version` together with any of them, or a `tag`, `rev`, `branch` or `sha256` without its source, is an error.
- A `path` is written with `/`, like every path in the manifest: a `\` is an error, and so is `$<`. An absolute path is allowed, and for a prebuilt library `$env{NAME}` at its start. A folder that does not exist is an error (exit 1) found when the project is built, whose help says what the path is relative to.
- A dependency must have a CMake build with install rules, a `build` setting that says how to build it ([backends.md](backends.md)), or a `mud.toml` of its own: a library that is itself a `mud` project ([below](#a-mud-project-as-a-dependency)).
- A name the index does not have, written without a source, is an error (exit 2) found when the project is built. Its help shows the `git` form.

**Settings.** Valid with any form. Each is optional. An index entry has the same keys with the same meaning, and the manifest's are laid over the index's ([index.md](index.md), "How a manifest entry and an index entry combine"). A library may also carry its own settings in a `mud-package.toml` at the root of its source; those are the lowest layer, under the index's and the manifest's, so a `git` or `url` dependency whose library has that file needs no settings here ([index.md](index.md), "The library's own file").

| Key | Type | Meaning |
|---|---|---|
| `options` | table: string, boolean or integer values, or `{ unset = true }` | CMake cache variables for the dependency's configure. A boolean is passed as `ON` or `OFF`. `{ unset = true }` removes an option the index entry sets ([index.md](index.md), "Settings by system") |
| `targets` | array of strings | Which of its exported targets to link. Default: the rule in [interception.md](interception.md), "Default targets" |
| `cpp` | integer | Build this dependency with another C++ standard than the project's |
| `subdir` | string | The folder that holds its `CMakeLists.txt`, relative to the source root: a relative path with `/` and no empty, `.` or `..` part, and no `$<` (`build/cmake`, not `./build/cmake/`). The same rule as the index's, checked again on the settings merged with the index's. Once the source is fetched, the folder must be inside it with symbolic links followed |
| `find` | array of strings | CMake package names that mean this dependency, besides its own name. A dependency named `glfw` whose package is asked for as `glfw3` needs `find = ["glfw3"]`. When a `find` name differs from the package name only in case, the `find` spelling takes precedence (file names are case-sensitive on Linux) |
| `module-only` | array of strings | Those of its names that are answered by CMake's own Find module, never by its config file. Each must be the dependency's name or in `find` (compared without regard to case; for an index dependency that sets no `find` in `mud.toml`, and for a `path`, checked after merging with the index) |
| `components` | array of strings | The components to look its CMake package up with when the package defines no target unless asked for components and its installed files do not name them ([interception.md](interception.md), "Target discovery"). Default: the components its files name |
| `aliases` | table: string values | Further target names, given whenever its package is answered, by `find_package` or `FetchContent`: alias → exported target. A `find_package` answer defines only those with `::`; a link of one without `::` reaches its target unless the project has a target of that name ([interception.md](interception.md), "From the store", step 8) |
| `find-variables` | table: string, boolean or integer values | Variables set before its package is looked up |
| `vendor` | table of tables | `FetchContent` requests it builds itself, from a source pinned here: lower-case request name → `{ git = "...", rev = "..." }` or `{ url = "...", sha256 = "..." }` |
| `deps` | array of strings | Packages the library's CMake build needs and does not look up by a name `mud` knows ([backends.md](backends.md), "`deps`") |
| `build` | string | `"cmake"` (default), `"sources"`, `"autotools"`, `"meson"` or `"commands"`: how a library without a CMake build is built. With `sources` or `commands`, a table of that name holds the recipe; with `autotools` or `meson`, the `commands` table, which may be left out, holds what differs. See [backends.md](backends.md) |
| `sources`, `commands` | table | The recipe for `build`. Replaces the index's whole |
| `submodules` | `true` or array of strings | The git submodules fetched with its source: the submodules at these paths, or `true` for all of them, recursively. Default: none. Needs a `git` source, its own or the index's. Replaces the index's whole. See [store.md](store.md), "Submodules" |
| `trim` | boolean | `false` keeps the dependency's shared build and its own tests, examples, benchmarks, docs and command-line tools as its defaults have them; by default `mud` switches off those it has options for ([interception.md](interception.md), "Trimming"). An option in `options` wins over trimming without it. Replaces the index's |
| `features`, `default-features` | | *Reserved* (M3) |
| `profiles` | array of strings | The profiles the project has this dependency in: `"dev"`, `"release"`. Default: every one. Not a setting of the library, so not a key of an index entry. See [Dependencies of some profiles](#dependencies-of-some-profiles) |
| `systems` | array of strings | The systems the project has it on: `"windows"`, `"macos"`, `"linux"`, `"unix"`. Default: every one. As `profiles` in all else. See [Dependencies of some systems](#dependencies-of-some-systems) |
| `windows`, `macos`, `linux`, `unix` | table | Settings on that system only (`unix`: on every system but Windows; the system's own table is laid over it), laid over the entry's others there: any key of this table but `find`, `profiles` and `systems` (and no source or version). See [index.md](index.md), "Settings by system" |

```toml
[dependencies.curl]
version = "8"
options = { CURL_USE_LIBPSL = false }

[dependencies.curl.windows]
options = { CURL_USE_OPENSSL = false, CURL_USE_SCHANNEL = true }
```

- An option that `mud` sets itself ([interception.md](interception.md), "Configure command for a dependency") is an error.
- Two dependencies that claim the same CMake package name (own name or `find`, compared without regard to case) is an error.
- A dependency whose URL belongs to an index package of another name is an error (exit 2) found when the project is built ([index.md](index.md), "Name map").

What these do during a build is specified in [interception.md](interception.md). Most dependencies need none of them.

### Libraries that `mud` does not build

The intended way to use a library is that `mud` builds it, from source, for this project. An entry can instead say that the library is there already: installed on this machine, or as prebuilt files. It is the exception, for what has no source (a vendor's SDK) or is not moved yet. It is allowed without a question or a flag; what is lost is said where it counts ("What is said", below). `mud` 0.1.1 and older refuse these keys as unknown.

```toml
[dependencies]
openssl = { from-machine = true }                                         # the index knows its names
cuda    = { from-machine = true, find = ["CUDAToolkit"], targets = ["CUDA::cudart"] }  # a CMake package
gtk     = { from-machine = true, pkg-config = ["gtk4"] }                  # pkg-config modules
sockets = { from-machine = true, windows = { libs = ["ws2_32"] } }        # libraries by name, on one system
fmod    = { path = "vendor/fmod", libs = ["lib/libfmod.so"] }             # prebuilt files
```

`from-machine` is a source, as `version`, `git`, `url` and `path` are: an entry has one. Its only value is `true`. `libs`, `debug-libs` or `include` in an entry with a `path` say that the folder holds a library that is built.

| Key | With | Meaning |
|---|---|---|
| `find` | `from-machine` | The CMake packages that give it, the first that this machine has. Default: the names the index has for the library |
| `components` | `from-machine` | Components to ask those for |
| `targets` | `from-machine` | The CMake targets to link. Default: "Which targets", below |
| `find-variables` | `from-machine` | As for any dependency: variables set before the lookup |
| `pkg-config` | `from-machine` | pkg-config modules, all of them |
| `libs` | `from-machine` | Libraries by name, without `lib` and an ending: `ws2_32`, `Metal`. A framework of the SDK is one. The `include` folder beside the library's `lib` comes with it, where the compiler does not look by itself |
| `libs` | `path` | Files, relative to `path`: `.a`, `.so` (also `.so.<n>`), `.dylib`, `.tbd`, `.lib`, `.dll`, and `.framework` folders. A `.dll` is put beside the programs, everything else is linked |
| `debug-libs` | `path` | The same, in the `dev` profile, in place of `libs`. Default: `libs` |
| `include` | `path` | Header folders, relative to `path`. Default: `include`, when there is one |
| `windows`, `macos`, `linux`, `unix` | both | A table with any of these keys but `find` and `find-variables`, laid over the others on that system |

- `profiles` and `systems` are as for any dependency ([below](#dependencies-of-some-profiles)): a build that is not in one leaves the library out. The rules on one source hold in every profile all the same. On a system that `systems` leaves out they do not, as for an entry whose tables are all for other systems.
- A library that is part of the system (`ws2_32`, a framework) needs no entry: `links` names it ([System libraries](#system-libraries)).
- One of `find`, `pkg-config` and `libs` says where it is; two in one table are an error. A system's table replaces what the top level says.
- **An entry whose `find`, `pkg-config`, `libs` and `include` are all in tables of other systems is not used on this one.** Of an entry with a `path`, `include` at the top level does not count for this rule: headers without a library link nothing. `libs = []` in a system's table says that the headers alone are used there.
- With none of them and no such table, the index says how the library is found. A name the index does not have is then an error (exit 2) whose help gives the lines to write.
- Every other key of a dependency says how `mud` builds a library, and is an error here.
- `path` is as for any dependency, and may also start with `$env{NAME}`, followed by nothing or `/` and a path. Such a value is an error for a dependency that `mud` builds.
- A folder or file that is not there is an error (exit 1), found before anything is configured. So is `$env{NAME}` when `NAME` is not set.
- **A library that changed is noticed** by where its files are, their sizes and their times; of a prebuilt one every header too, unless the project is in its folder. The project's build folder is then made anew: the files of another version have the times their maker gave them, which may be before the last build, and Ninja would leave alone what was built from the last version.
- The names of the entry (its own and `find`) are claimed as those of a dependency are: no other entry may have them.

**One name, one source.** A library of the machine never takes the place of one that `mud` builds, nor the reverse:

- **`mud` builds libraries only against libraries it built.** When one of them requires a package whose entry is `from-machine` or prebuilt, that is an error (exit 2): `` `curl` needs `openssl`, which mud.toml takes from this machine ``. The help names both ways out: have `mud` build `openssl`, or take `curl` from the machine too. An optional lookup of such a package is answered "not found".
- The same holds under another name. An entry whose CMake package, module or library a package of the build has too (`ssl = { from-machine = true, find = ["OpenSSL"] }` beside a `curl` that `mud` builds with its own `openssl`) is an error (exit 2) once the graph is known.
- So nothing of such a library is in the store, in `mud.lock` or in any build key: an entry that is added, changed or removed builds no other library again.
- It cannot be in `[overrides]` (exit 2), which says how `mud` builds a package.
- A `mud` project that is a dependency cannot have one in `[dependencies]`, unless the project that uses it has a dependency of that name that `mud` builds, which then takes its place, or it is a library of the platform by its name (`libs = ["ws2_32"]`), which is passed on by name (exit 1): the store holds nothing of the machine. A member of a workspace can: it is built with the project.

**Which targets.** `targets` when set: each must exist. Else the first of these that the lookup made: the `targets` of the index entry, all of them; with `components`, `<package>::<component>` for each; a target `<X>::<X>` or `<X>`, without regard to case, `<X>` being the entry's name or a name it is found by; the one library target that is so called but for a `lib` in front, a `static` or `shared` behind, and `-`, `_` and `.`, one that says neither first; the only library target. Else an error that lists the targets there are. For a library the index knows by pkg-config modules too, those are asked when CMake finds no package.

**What is said.** An entry of this kind is named and counted, never hidden:

| Where | What |
|---|---|
| The end of `Finished` | `isolated but for <N>`: `<N>` counts the entries whose library was found on the machine, a prebuilt one outside the project's folder included. Not the platform's own (a framework of the SDK, `ws2_32`), which any isolated build has. A prebuilt library inside the project comes with it: `isolated, with <N> prebuilt` |
| After a configure | One `Using` line for each such library that `mud` could build, with the command that switches: ``Using openssl from this machine: `mud add openssl` has mud build it instead``. A library with no source for `mud` to build has none |
| `mud add --from-machine` | The same, as a `Note` |
| `mud status` | A row, with where it was found and the same command |
| `mud tree` | `(from this machine)` or `(prebuilt)` behind the name |

`mud` can build a library when the index has it for this system.

### Dependencies of some profiles

```toml
[dependencies]
fmt = "12.2.1"
tracy = { version = "0.15.1", profiles = ["dev"] }   # in `mud build`, not in `mud build --release`
```

`profiles` keeps apart what is for development and what is shipped: a profiler, validation layers, a debug overlay. A build of a profile that is not in the list **leaves the dependency out**. mud 0.1.1 and older do not know the key and refuse the file (``unknown key `dependencies.tracy.profiles` ``).

- **Where it may stand.** In an entry of `[dependencies]` or `[dev-dependencies]`, a member's of a workspace too. Not in a `[dependencies.<name>.<system>]` table, since which system and which profile a build is for are two questions, and one answer holds on every system; and not in `[overrides]`, whose entries are no dependencies. Both are errors that say where it goes.
- **Its value.** An array with at least one of the profiles there are ([toolchain.md](toolchain.md), "User-facing profiles"). Another name is an error that lists them, and so is an empty array: a dependency of no profile is one to remove. All of them together mean what no `profiles` means.
- **Left out** means: not fetched, not built, not linked, not among `MUD_DEP_TARGETS`, and no answer to a lookup of the project's CMake. The build says so when it makes the dependencies ready: ``Skipping `tracy`, which mud.toml has in the dev profile only``.
- **What else needs the package.** When another dependency of the profile needs a package that is left out, or the project's CMake declares it with `FetchContent`, the package is built after all, as part of the graph, and the entry steers it as one of `[overrides]` would: its source and settings hold, and its version is the lowest one accepted. So one package never has two builds for the reason that two profiles name it in two ways. It is then a package of the graph like any that a dependency pulls in: `mud`'s targets link it as part of that dependency, and a lookup of the project's CMake finds it.
- **`mud.lock`** has one entry for it, for all profiles ([lockfile.md](lockfile.md), "Behaviour").
- **The same in a library.** In the `mud.toml` of a library that is a `mud` project ([below](#a-mud-project-as-a-dependency)), `profiles` goes by the profile of the build it is part of.
- **In a workspace** each member has the dependency in the profiles its own entry says; the graph has it in those of any member. Two members may differ in `profiles` and nothing else. An entry for another member may have `profiles` too, though no settings.
- **In `[dev-dependencies]`** both hold: tests link it, in those profiles. `mud test --release` neither builds nor links one of `profiles = ["dev"]`.

**The code** that uses such a library asks the compiler whether its header is there, which is the same with every compiler `mud` supports, in C and in C++ of every standard:

```cpp
#if __has_include(<tracy/Tracy.hpp>)
#include <tracy/Tracy.hpp>
#else
#define ZoneScoped
#endif
```

`mud` defines no macro of its own. A macro would be a second name to know for each library, would be missing wherever the code is compiled without `mud`, and says nothing that `__has_include` does not. What it cannot tell is a library without a header (a Vulkan layer), or a header that this machine has as well (`/usr/include`). For those, `build.cmake` asks for the target or the file and gives the code a definition: `if(TARGET Tracy::TracyClient)`.

A failed step that lacks a header or a library of a dependency that is left out gets a help that says so, instead of `mud add`: `` `tracy/Tracy.hpp` belongs to `tracy`, which mud.toml has in the dev profile only: ...``. The dependency is known by the package the index says the header is of, by the header's own name, or by the files that the last build of another profile had of it.

**A project's own CMake** ([wrapped.md](wrapped.md)) gets the answer it gets for a package that is not there: `find_package(tracy)` leaves `tracy_FOUND` false, `REQUIRED` fails with CMake's message and `mud`'s help. This holds in an open build too, where the lookup is otherwise the machine's: a release would be shipped with the machine's copy of a library that was kept out of it. (Only `find_package` is so answered: a `find_library` or a pkg-config module in an open build searches the machine as always.)

### Dependencies of some systems

```toml
[dependencies]
dbus = { version = "1", systems = ["linux"] }
glib = { version = "2", systems = ["unix"] }   # every system but Windows
```

A build for a system that is not in the list leaves the dependency out. Everything above about `profiles` holds for `systems`: where it may stand, that it is not empty and names what there is, what "left out" means, what happens when something else needs the package, that `mud.lock` is the same on every system, libraries, workspaces, `[dev-dependencies]`, the guard in the code (`__has_include`, or `#ifdef __linux__`, which here says the same), the help for a forgotten one, and a project's own CMake. mud 0.1.1 and older refuse the key.

- `unix` is every system but Windows. A list that names every system (`["windows", "unix"]`) is as none.
- With both keys, a build has the dependency when both lists allow it.
- The status line is ``Skipping `dbus`, which mud.toml has on linux only``, and with both keys `on linux and in the dev profile only`.
- `systems` in the index ([index.md](index.md), "Systems") says where a library can be built, and this key where the project wants it. A library that the index builds on one system only needs no `systems`, and may have it.

### Credentials

A URL in `mud.toml`, in an index file or in a `mud-package.toml` (`git`, `url`, `repositories`, `vendor`) holds no user name and no password: `https://user:token@host/x.git` and `ssh://git:password@host/x.git` are errors (exit 2), also in `mud add --git` and `--url`. These files are shared, and what they name is written into `mud.lock` and the store's metadata and printed. The user name of an `ssh` URL is no secret and is allowed (`ssh://git@host/x.git`, `git@host:x.git`). `mud` refuses such a URL instead of dropping the password from it: the file with the password would be committed all the same, and the user should know.

`git` takes credentials from its own settings: a credential helper, an `ssh` key, or `git config --global url."https://<token>@host/".insteadOf "https://host/"`, which also serves CI. An archive behind a password can only be given as a file on a `path` or from a host that needs none.

A `FetchContent` declaration of a CMake project is not `mud`'s to refuse: its URL is used, pinned, compared and shown without the credentials, and `git` gets them from its settings as above. So a lockfile never holds any, and one written by an older `mud` that does is read as if it did not and rewritten.

Whatever `mud` prints itself (status lines, warnings and errors, with the output of `git` and `curl` they quote) has them left out of every URL, `MUD_INDEX`'s too. A token in the path or the query of a URL cannot be told from the rest of it: do not put one there.

### What options may do

`options` of a dependency, and `[cmake] options` of the project ([wrapped.md](wrapped.md)), are CMake cache variables, and may name compilers, launchers, scripts and flags. That is the user's choice about their own build: `mud` refuses only the names it sets itself. Building a project runs its CMake code, so its `mud.toml` can do nothing by an option that it could not do anyway. Text recorded in `mud.lock` is held to less: nobody reads that file ([lockfile.md](lockfile.md), "Index entries").

### Overrides

`[overrides]` steers a package that the project does not depend on itself but that its graph contains: one a dependency pulls in, whether the package's index entry, the discovery loop ([interception.md](interception.md)) or a `commands` recipe's `deps` put it there. It plays the part of Cargo's `[patch]`, Go's `replace` and npm's `overrides`; there is no patch-file mechanism.

```toml
[overrides]
openssl = "3.5.4"                                             # as a [dependencies] string
zlib    = { git = "https://github.com/me/zlib", rev = "..." } # a fork
curl    = { options = { CURL_USE_LIBSSH2 = false } }          # settings only
```

- **One form.** An entry is `name = <spec>` with exactly the form, keys, meaning and errors of a `[dependencies]` entry; the messages name the `overrides` table instead. Whatever a dependency entry can say, an override can say, and nothing more. A `path` is valid here too: a local checkout of a package deep in the graph, built in its place wherever the graph needs it.
- **What it does.** Wherever the graph needs the package of that name, however it got there, the override is the package's manifest entry: it is laid over the index entry and the library's own file, or replaces its source, exactly as a `[dependencies]` entry of that name would be. The package is pinned in `mud.lock` and built into the store like any other; its build key, and through the dependency keys the key of everything built against it, follow from the result ([store.md](store.md)), so changing or removing an override builds new entries and leaves the old ones in place. Its CMake package names (own name and `find`) are claimed as a dependency's are, and two entries of any of the three tables that claim the same name is an error.
- **It adds nothing.** An overridden package is not a dependency: it is not linked into the project's targets other than as part of what a dependency was built against ([What links what](#what-links-what)), it does not offer itself to optional lookups (a root does), and it is neither pinned, fetched nor built unless something in the graph needs it. A `FetchContent` declaration of the project's own CMake for that package counts as a use ([wrapped.md](wrapped.md), "FetchContent declarations"): the override wins over the declared source. An override that nothing in the graph uses is a warning that names it, printed once the project's configure has settled, at every build that configures: ``warning: `<name>` is in [overrides], but nothing in the dependency graph uses it``. The rules of an entry are still checked (a name with no source that the index lacks is an error).
- **Not with a dependency.** A name in `[overrides]` and in `[dependencies]` or `[dev-dependencies]` is an error (exit 2): ``mud.toml:<line>: `<name>` is in both [overrides] and [dependencies]``, whose help says to put the settings on the dependency itself.
- **Root only, permanently.** Only the project's own `[overrides]` counts; in a workspace, its root's, which also takes the place of the members' own entries ([workspace.md](workspace.md)). The `[overrides]` table of a dependency's own manifest (a library that is a `mud` project, [below](#a-mud-project-as-a-dependency)) is ignored without a message. This does not change in a later version: a library cannot steer the graph of the project that uses it.
- `mud add` never writes `[overrides]`; `mud add` of an overridden name is an error whose help says to move the entry. `mud remove` and `mud update` treat an overridden package as one the graph needs, not as a dependency ([cli.md](cli.md), [lockfile.md](lockfile.md)).

### A mud project as a dependency

A dependency whose source folder (with `subdir`) holds a `mud.toml` is a `mud` project, and is built as one: as a library, into the store, like any other dependency ([store.md](store.md)). This is how a library written with `mud` is published: `mud add mylib --git <its repository>`. An entry whose `build` setting is `sources` or `commands` keeps its recipe; the `mud.toml` is then not read.

- **Its name.** The dependency's name must be the `[package] name` of its manifest: a dependency `hello` whose source is the package `greet` is an error (exit 1, found once fetched) whose help is the line to write instead.
- **What of its manifest applies.**

  | Of its manifest | When built as a dependency |
  |---|---|
  | `[package]`: `cpp`, `c`, `version` | Apply. The entry's `cpp` setting replaces its `cpp` |
  | `[build]`, `[lib]` with their tables for one system, `[cmake] script` | Apply: the library is built as it is in its own project. A `shared` library is built static, and cannot be asked for as a shared one yet. `[cmake] toolchain` and `msvc-runtime` do not: every dependency is built for the root project's runtime ([toolchain.md](toolchain.md), "MSVC runtime library"). Nor does `debug-dependencies`, which is the root project's to say |
  | `[[bin]]`, `[[test]]`, executables and tests found by the layout conventions | Not built |
  | `[dependencies]` | Join the graph, below: those of the profile and the system that is built for |
  | `[dev-dependencies]` | Ignored, without a message |
  | `[overrides]` | Ignored, without a message, permanently ([Overrides](#overrides)) |
  | `[cmake] options` | Passed to its configure, under `mud`'s defaults ([interception.md](interception.md)) and the entry's `options` |
  | its `mud.lock` | Not read, as in Cargo: the project's lockfile pins the whole graph |

- **Its `[dependencies]` join the graph.** Each of its entries is an entry of the package of that name, as a `[dependencies]` entry of the project would be, with lower priority: the project's own entry of that name (in any of its three tables) takes its place, without a message. They are ordinary packages of the graph: pinned in the project's `mud.lock` ([lockfile.md](lockfile.md)), built once into the store, and in the closure the project links through the library ([What links what](#what-links-what)). They are not dependencies of the project: `mud remove` does not know them and `mud update` drops their lockfile entries as it drops any indirect package's. Two libraries whose entries for one package differ (source, or settings), or a library entry with a source or settings for a package the graph had already built from the index, is an error (exit 1) whose help is to settle the package in the project's `[overrides]`. Lowest index versions never disagree: the highest counts, the project's own entry's included, whatever was built before the library that asks for it ([index.md](index.md), "Which version a build uses"). An index without one that high is the usual error (exit 2). A `path` in its entries is relative to its own folder; only a library that is itself a `path` dependency may have one (the folder must be on this machine), and a fetched library's `path` entry is an error (exit 1) unless the project settles the package in its own tables.
- **Native mode** (no `[cmake] root`): it must have a library. A `mud` project with only executables is an error (exit 1): `` `tool` is a mud project without a library ``, whose help says only a library can be a dependency. `mud` writes the library's build itself, with install rules and an exported CMake package `<name>` defining `<name>::<name>` ([generated-cmake.md](generated-cmake.md), "A package built as a dependency"). The package carries its public include folders, its public definitions, its language standard as a compile feature, and its own dependencies, looked up with `find_dependency` in its config file, so that a project linking `<name>::<name>` links the whole closure.
- **Wrapped mode** (`[cmake] root`): it is a CMake library whose `mud.toml` adds dependencies. Its own `CMakeLists.txt` (the folder of `root`) is configured, built and installed as any CMake dependency's, with the packages of its `[dependencies]` provided to its `find_package` calls from the start. `[cmake] conventions` does not apply: its own install rules are what it installs.

## Layout conventions

With no `[lib]`, `[[bin]]` or `[[test]]` tables, the targets come from the files on disk. In wrapped mode they apply only with `conventions = true`; [wrapped.md](wrapped.md), "Targets", says what holds without it.

Hidden files and folders are skipped. Lists are sorted by path so that output is the same on every machine.

### Source files

| Ending | What it is | Compiled |
|---|---|---|
| `.cpp`, `.cc`, `.cxx`, `.c++`, `.c` | C++, C | Everywhere |
| `.m`, `.mm` | Objective-C, Objective-C++ | On macOS |
| `.S` | Assembly, through the C compiler | On every system but Windows |
| `.asm` | Assembly for Microsoft's assembler, `ml64` or `armasm64` | On Windows, with Visual C++ and `clang-cl` |
| `.rc`, `.manifest` | A resource file, a manifest | On Windows |

- A file is picked up by its ending wherever a `.cpp` is: by the folders below and by every pattern. On a system that its kind means nothing to it is passed over, and a pattern that matches only such files is no error there. mud 0.1.1 and older know the first row alone.
- `.m`, `.mm` and the first row can hold a `main`. A `main` in a table that this system does not compile is an error.
- **Resource files and manifests are the programs'.** The linker takes no resource out of a static library. So those that the library's folder or patterns pick up go into every `[[bin]]` and discovered program, not into tests; into the library itself when it is `shared`, for it is then a DLL. One that a table names in its own `sources` is that target's alone.
- **C++20 module files** (`.cppm`, `.ixx`) are not source files. To compile them, CMake has to scan every file of the target first. That needs GCC 14, Visual Studio 2022 or LLVM's Clang with `clang-scan-deps` beside it; Apple's Clang has none, so the same project would not build on macOS. A library with modules also has to install their sources, and each user has to compile them again with its own flags. With the first two compilers, two lines of `build.cmake` do it for a program ([build-cmake.md](../build-cmake.md)).

### Files to fill in

```c
// src/version.h.in
#define GAME_VERSION "@PROJECT_VERSION@"
#define GAME_COMMIT "@GIT_COMMIT@"
```

`#include "version.h"` finds the file without `.in`, which the build writes. There is no key for it. 36 of the sixty projects of a study ([no-cmake.md](../notes/no-cmake.md)) fill in such files. mud 0.1.1 and older do not.

- **Which files.** One whose name without `.in` is a header (`.h`, `.hh`, `.hpp`, `.hxx`, `.h++`, `.inl`, `.ipp`, `.tpp`, `.inc`) or a [source file](#source-files), in an include directory of a target, `src/` and `tests/` among them, or beside one of its sources. `include = ["."]` holds the whole project: of that only what is beside a source counts. To the folders and the patterns below it is the file without `.in`: `src/version.cpp.in` is a source of the library, and `include/game/version.h.in` makes `include/` a public include directory.
- **Where.** In the build folder, `filled/<path without .in>`. Each include directory of a target that holds such a file has its counterpart there, with the same scope, and so has the folder of each source that is beside one.
- **What is filled in** is each `@NAME@`, as CMake's `configure_file(... @ONLY)` does it. `${NAME}` is as well when the file has one of the names below in that form; else it is the file's own text.

  | Name | Value |
  |---|---|
  | `PROJECT_NAME` | `[package] name` |
  | `PROJECT_VERSION`, and `_MAJOR`, `_MINOR`, `_PATCH` after it | The version without a prerelease, and its parts. `_TWEAK` is empty |
  | `<name>_VERSION` and its parts | The same, with the package's name in any case: `@Game_VERSION_MAJOR@` |
  | `CMAKE_PROJECT_NAME`, `CMAKE_PROJECT_VERSION` and its parts | The same |
  | `MUD_PACKAGE_NAME`, `MUD_PACKAGE_VERSION` | As in `build.cmake`: the version with its prerelease |
  | `GIT_COMMIT` | The commit that is checked out, all of it; `unknown` outside a git checkout |
  | Any other `CMAKE_...` | CMake's variable. One that CMake does not set is an error of the configure |
  | A name of `[cmake] options` | Its value. It comes before the others |

- **The commit** is looked up again by the build, when git's own files say that something has changed, and not by the configure. What includes the file is compiled again only when the commit is another. Git is asked nothing where its files can be read. A library that another project uses has `unknown`: it is built from a copy of its source, and its build key knows no commit.
- **Errors**, each with the line of `build.cmake` that would do it: a name that nothing gives a value, for CMake would leave it out without a word (the help offers the name above that is within two edits of it or ends with it, as `PROJECT_VERSION` for `@VERSION@`); and `#cmakedefine` (or Meson's `#mesondefine`), which asks for a check of the platform. Those stay in `build.cmake`.
- **What stays as it is:** a file without any such name, as of `autoheader` or of a script; one whose result is in the project already (`src/version.h` beside it); one that `build.cmake` names by its file name, which then fills it in; one that an exclusion in `[lib] sources` matches; hidden ones; and all of them with `[cmake] root`, where the project's CMake files fill them in.

### What the folders make

| On disk | Result |
|---|---|
| `src/main.<ext>` | An executable named after the package |
| `src/bin/<name>.<ext>` | An executable named `<name>` |
| Every other source file under `src/` | The library's sources (see below) |
| `include/` holds at least one file | The library's public include directory |
| `tests/<name>.<ext>` | A test named `<name>` |

- **The library's default sources** are every source file under `src/` except `src/main.<ext>`, everything under `src/bin/`, and any file that a `[[bin]]` or `[[test]]` table names as its `main` or matches with its `sources`. Those exclusions apply whether or not discovery of executables is switched off. A file that a `[[bin]]` or `[[test]]` table claims is also left out of an explicit `[lib].sources`, so that a glob such as `src/**/*.cpp` cannot put a `main` into the library.
- **The library exists** when `[lib]` is present, or there is at least one library source, or `include/` holds at least one file. With no sources it is header-only. An empty `include/` folder counts as absent: git does not store empty folders, and a project must build the same from a fresh clone.
- `type = "header-only"` with sources, and `type = "static"` or `"shared"` with none, are errors.
- A header-only library with no executables and no tests is a valid package: building it succeeds and compiles nothing.
- **Explicit tables switch off discovery for their kind only.** Any `[[bin]]` table disables executable discovery; any `[[test]]` table with a `main` disables test discovery; `[lib].sources` and `[lib].include` each replace their own default.
- A package with no library, no executables and no tests is an error, except in wrapped mode.
- A `main` that does not exist, a folder of an `include`, a `private-include` or a `folder` that does not exist, or a `[cmake].script` that is named but does not exist, is an error.
- **Patterns.** An entry of `sources` is a path in which `*` stands for any characters within one part, `?` for one character, and a part that is `**` for any number of folders, none included. There is no other form: `{}` and `[]` are ordinary characters, and `**` beside other characters in a part (`src/**.cpp`) is an error. **Each entry must match at least one source file**, else it is an error that names it and says which forms there are: a misspelt file, a bare folder, or a file `mud` does not compile would otherwise be left out of the build without a word. A file that belongs to an executable or a test counts as matched in `[lib].sources`, though it stays out of the library. `sources = []`, or no `sources` and no source file in the default places, is how a header-only library is written.
- **Exclusions.** An entry that starts with `!` leaves the files it matches out of the list it is in, wherever it stands: `["src/**/*.cpp", "!src/**/*_fuzzer.cpp"]`. It names no other target's files: what `[lib]` leaves out a `[[bin]]` may have. It too must match a file. `sources` of `[lib]` with nothing but exclusions takes them from the default set. In any other list they would leave out nothing, which is an error, but with a pattern in `main` (next). A table for one system stands for itself: it may add what the list without a system leaves out. 26 of the sixty projects take files out of a pattern.
- **A pattern in `main`** of a `[[bin]]` or `[[test]]` stands for a table for each file it matches that can hold a `main()` and is compiled on this system, with all else that the table says. Each is named after its file, so the table has no `name`. Passed over are the `main` of any other table, and what the table's own `sources` name, shared by all of them, or leave out.
- mud 0.1.1 and older take `!` and a pattern in `main` for names of files, and say that there is no such file.
- **Links.** A link to a file is that file. A link to a folder is followed, under the link's name, in `src/`, `include/` and `tests/`, in the folders at the project's root that `main`, `sources` and `[lib].include` start with, and where such a folder is a link itself. It is passed over when the folder it leads to holds the project, or is already found below the same folder of the root (`src/latest -> v2`), so that no file is compiled twice and links that lead round in a circle end. Links elsewhere in the project are not followed.
- Two targets with one name are an error that names the file of each. They have one name when their CMake targets or their program files ([Target model](#target-model)) are called the same, compared without regard to case on every system: `tests/Parse.cc` and `tests/parse.cpp` would be one program on macOS and Windows, where the second replaces the first and `mud test` runs it twice.
- A discovered executable or test takes its name from the file name without the extension. That name may use letters of either case, digits and `_ . + -`; anything else is an error that names the file. A name written in `[[bin]]` or `[[test]]` starts with a letter and goes on with letters of either case, digits, `_` and `-`, 64 at most: a program is called what its project calls it (`SimpleNES`). mud 0.1.1 and older refuse capitals there. The package's own name has none.
- Only direct children count: `tests/sub/x.cpp` is in no target, and `src/sub/main.cpp` is a library source.
- Endings are matched exactly: `.S` is a capital letter, the others are lower case.
- A dependency named in both `[dependencies]` and `[dev-dependencies]` is an error.

## Target model

The names below are fixed. `build.cmake` and wrapped-mode CMake refer to them.

| Kind | CMake target | Output file name | Alias |
|---|---|---|---|
| Library | `<pkg>` | `<pkg>` | `<pkg>::<pkg>` |
| Executable | `bin_<name>` | `<name>`; on macOS with `gui`, `<name>.app/Contents/MacOS/<name>` | none |
| Test | `test_<name>` | `test_<name>` | none |

The prefixes mean an executable, a test and the library can share a name without colliding. What still collides (an executable `test_x` beside a test `x`, a library `bin_tool` beside an executable `tool`) is an error of the layout conventions. A library cannot have a name CMake keeps for itself (`all`, `clean`, `edit_cache`, `help`, `install`, `preinstall`, `rebuild_cache`, `test`; `mud new --lib` and `mud init --lib` refuse it too), nor that of one of the package's dependencies.

### What links what

- The library links every entry in `[dependencies]` publicly (interface-only when header-only).
- Every executable links the library, if there is one, and every entry in `[dependencies]`.
- Every test links the library, every entry in `[dependencies]` and every entry in `[dev-dependencies]`.
- "Links an entry" means: links that dependency's targets, and the default targets of everything it was built against ([generated-cmake.md](generated-cmake.md), "`mud-deps.cmake`").
- When the library is static, the package's own executables and tests link it whole (`$<LINK_LIBRARY:WHOLE_ARCHIVE,...>`), so that self-registering objects are not dropped. Other packages link it normally.
- **A test that includes a source of the library** (`#include "../src/parser.c"`, to reach its `static` functions) has the symbols of that file itself, and would have them twice. It links the library as an ordinary one: of it the linker takes what the test lacks. Such a test is known by the `#include "..."` lines of its sources and of the headers in their folders. All other tests link the library whole, as programs do: a part that registers itself would else be in the program and, without a word, not in its test.

### Include directories

| Target | Without being told | Named in `mud.toml` |
|---|---|---|
| Library | `include/`, public; `src/` | `include` in place of `include/`; `private-include` besides |
| Executable | `src/` | `include` besides |
| Test | `src/` and `tests/` | `include` besides |

- **`src/` and `tests/` are for `#include "x.h"` alone.** `#include <x.h>` finds a header of a library or of the system. Else a `src/getopt.h` or `src/signal.h` would take the place of the system's, in the system's own headers too, and the error would be far from its reason. GCC and Clang have a flag for it (`-iquote`). Visual C++ has none, and `clang-cl` is kept like it: there both forms look in `src/`, so a header in `src/` with the name of a system's is to be avoided.
- **A project that has `<x.h>` for a header of its own is built as mud 0.1.1 built it**, with `src/` and `tests/` for both forms, on every compiler. So the same source builds or fails alike everywhere, and what built before still does. It is told once for each configure, also where the compiler makes no difference, so that it is heard on Windows too:

  ```
  warning: src/app.cpp:3 includes `<util.h>`, which is this project's own `src/util.h`: write `"util.h"`; the same in 2 more places
  ```

  - `mud` reads the lines for the preprocessor in the sources of all targets, and in the headers of `src/`, `tests/`, the include directories and the folders of the sources: `#include`, `__has_include`, and a macro that an `#include` goes by. A line that no compiler sees on this system counts as well. This is done in each build, so a change counts at once.
  - A header that a folder named in `mud.toml` holds (next) is not meant.
  - **A name of the system's.** `<getopt.h>` beside a `src/getopt.h` may mean either. When the project also writes `"getopt.h"`, and Linux and macOS both have a header of that name, the system's is meant, and there is no warning. In every other case the project's was found before and still is: the warning then says `and not the system's`, and what to do if that was meant. The names are listed in `model/own_includes.cpp`.
  - While a project is built so, its other headers with a name of the system's are in the way again. The warning names them: ``Until then `<...>` looks in the project first, and `src/signal.h` may be taken for the system's header of that name``.
  - In a workspace each member is built by what its own files have, and one warning counts for all. A library that another project uses is built by the same rule and says nothing there.
- **The folders that `mud.toml` names are for both forms**, before those of the libraries and the system. So code that is to keep `#include <util/log.h>` for its own `src/util/log.h` has `include = ["src"]` in `[[bin]]` and `[[test]]`, and `private-include = ["src"]` in `[lib]`.
- What only the library needs to be compiled goes into `private-include` and not into `include`, which its users get and `mud install` copies. 41 of the sixty projects have such a folder. mud 0.1.1 and older refuse `private-include`, and `include` in `[[bin]]` and `[[test]]`.

### Tests

```toml
[[test]]
name = "tokens-falcon"
main = "tests/tokens.cpp"
args = ["models/falcon.gguf"]
folder = "tests/data"

[[test]]
name = "spec"
script = ["python3", "tests/spec.py", "--program", "{bin.cmark}"]
```

A test is an executable, or a command, registered with CTest under its plain name. It passes when it exits with 0. It runs with the project root as its current directory, so it can open its data files by relative path.

- **`args`** are the words that the test is started with, each one argument. **`folder`** is where it runs instead; paths in `args` are then from there.
- **`script`** is a command, word by word, that is the test. Nothing is compiled for it, so it goes with `name` and `folder` alone. A first word with a `/` is a file of the project, from the project's folder (`./check.sh` is one in that folder itself); any other is a program of the user's `PATH`, looked up when the tests run; when it is not there, the error says so after the results. On Windows `python3` and `python` are the chosen Python ([toolchain.md](toolchain.md), "Build environment"): the installer of Python makes no `python3.exe`, and the one in `WindowsApps` only opens the Store. No shell reads the words. It has no CMake target and is not in `MUD_TESTS`.
- **`{bin.<name>}`**, in any word of `args` and `script`, is the path of a program of the project. It is built before the tests run. A name that the project does not have is an error. Other braces are text.
- **A table with `script` does not switch off discovery** of the tests in `tests/`: it names no file of theirs.
- Two tests of one name are an error.
- 35 of the sixty projects have tests with arguments, in a folder, or that are scripts. mud 0.1.1 and older refuse the three keys.
