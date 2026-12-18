# Manifest: `mud.toml`

Status: frozen for M0. Keys marked *reserved* are parsed and rejected with "not supported yet" until their milestone.

The manifest lives at the project root. `mud` finds it by walking up from the current directory.

## Parsing rules

- Unknown tables and unknown keys are errors. The message names the key and, when one is close, suggests the intended spelling.
- A wrong type is an error that names the key, the expected type and the line. Types are called `string`, `integer`, `boolean`, `array` and `table`.
- When an unknown key is within two edits of a known one, the help line is ``did you mean `<key>`?``.
- All paths are relative to the manifest's directory, use `/`, and must stay inside the project (no `..` that escapes, no absolute paths), except `path` dependencies. A `\` in a path is an error on every platform.
- `[[bin]]` and `[[test]]` are arrays of tables. Writing `bin = []` or `test = []` is an error.
- The sequence `$<` is an error in any define, in any path written in the manifest, and in the path of any file that becomes part of a target, because CMake would read it as a generator expression.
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
warnings = "default"            # "none" | "default" | "all". Default "default"
warnings-as-errors = false

[lib]                           # optional. Overrides the library conventions
type = "static"                 # "static" | "shared" | "header-only"
sources = ["src/**/*.cpp"]      # globs. Replaces the default source set
include = ["include"]           # public include directories. Replaces the default
defines = ["NAME=VALUE"]        # public definitions, seen by users of the library

[[bin]]                         # optional, repeatable
name = "tool"                   # required. Same pattern as package.name
main = "src/tool.cpp"           # required. The file that defines main()
sources = ["tools/*.cpp"]       # optional. Extra sources for this executable only

[[test]]                        # optional, repeatable. Same keys as [[bin]]
name = "parse"
main = "tests/parse.cpp"

[dependencies]                  # parsed and validated now; building with any is an error until M1
[dev-dependencies]              # the same. Linked into tests only

[cmake]
options = { MYAPP_GPU = true }  # CMake cache variables for the project's own configure
script = "build.cmake"          # escape hatch. Default: "build.cmake" if that file exists
root = "CMakeLists.txt"         # reserved (M2): wrapped mode
```

`[profile.*]` and `[overrides]` are *reserved*.

### Dependencies (M1)

Each entry is `name = <spec>`. The name matches `^[a-z0-9][a-z0-9_.+-]*$`.

```toml
fmt    = { git = "https://github.com/fmtlib/fmt", tag = "11.2.0" }
mylib  = { git = "https://example.com/mylib.git", rev = "4f1c2ab..." }
other  = { git = "https://example.com/other.git", branch = "main" }
zlib   = { url = "https://zlib.net/zlib-1.3.1.tar.gz", sha256 = "..." }
local  = { path = "../local" }
sdl3   = "3.2"                  # reserved (M3): a registry dependency
```

- A `git` source takes at most one of `tag`, `rev`, `branch`. With none, it means the default branch.
- A `url` source requires `sha256`.
- Keys valid with any source:

| Key | Meaning |
|---|---|
| `options = { KEY = value }` | CMake cache variables passed to that dependency's configure. Values are strings, booleans or integers. |
| `targets = ["fmt::fmt"]` | Which of its exported targets to link. Default: the rule in [interception.md](interception.md). |
| `cpp = 17` | Build this dependency with a different standard from the project's. |
| `features`, `default-features` | *Reserved* (M3). |

## Layout conventions

With no `[lib]`, `[[bin]]` or `[[test]]` tables, the targets come from the files on disk.

Source files are those ending in `.cpp`, `.cc`, `.cxx`, `.c++` (C++) or `.c` (C). Hidden files and folders are skipped. Lists are sorted by path so that output is the same on every machine.

| On disk | Result |
|---|---|
| `src/main.<ext>` | An executable named after the package |
| `src/bin/<name>.<ext>` | An executable named `<name>` |
| Every other source file under `src/` | The library's sources (see below) |
| `include/` holds at least one file | The library's public include directory |
| `tests/<name>.<ext>` | A test named `<name>` |

- **The library's default sources** are every source file under `src/` except `src/main.<ext>`, everything under `src/bin/`, and any file that a `[[bin]]` or `[[test]]` table names as its `main` or matches with its `sources`. Those exclusions apply whether or not discovery of executables is switched off.
- **The library exists** when `[lib]` is present, or there is at least one library source, or `include/` holds at least one file. With no sources it is header-only. An empty `include/` folder counts as absent: git does not store empty folders, and a project must build the same from a fresh clone.
- `type = "header-only"` with sources, and `type = "static"` or `"shared"` with none, are errors.
- A header-only library with no executables and no tests is a valid package: building it succeeds and compiles nothing.
- **Explicit tables switch off discovery for their kind only.** Any `[[bin]]` table disables executable discovery; any `[[test]]` table disables test discovery; `[lib].sources` and `[lib].include` each replace their own default.
- A package with no library, no executables and no tests is an error.
- A `main` that does not exist, or a `[cmake].script` that is named but does not exist, is an error.
- Two targets of the same kind with the same name is an error.
- A discovered executable or test takes its name from the file name without the extension. That name may use letters of either case, digits and `_ . + -`; anything else is an error that names the file. Names written in `[[bin]]` and `[[test]]` follow the stricter package-name pattern.
- Only direct children count: `tests/sub/x.cpp` is in no target, and `src/sub/main.cpp` is a library source.
- Extensions are matched exactly and in lower case.
- A dependency named in both `[dependencies]` and `[dev-dependencies]` is an error.

## Target model

The names below are fixed. `build.cmake` and wrapped-mode CMake refer to them.

| Kind | CMake target | Output file name | Alias |
|---|---|---|---|
| Library | `<pkg>` | `<pkg>` | `<pkg>::<pkg>` |
| Executable | `bin_<name>` | `<name>` | none |
| Test | `test_<name>` | `test_<name>` | none |

The prefixes mean an executable, a test and the library can share a name without colliding.

### What links what

- The library links every entry in `[dependencies]` publicly (interface-only when header-only).
- Every executable links the library, if there is one, and every entry in `[dependencies]`.
- Every test links the library, every entry in `[dependencies]` and every entry in `[dev-dependencies]`.
- When the library is static, the package's own executables and tests link it whole (`$<LINK_LIBRARY:WHOLE_ARCHIVE,...>`), so that self-registering objects are not dropped. Other packages link it normally.

### Include directories

- Library: `include/` public, `src/` private.
- Executables: `src/` private.
- Tests: `src/` and `tests/` private.

### Tests

A test is an executable registered with CTest under its plain name. It passes when it exits with 0. It runs with the project root as its current directory, so it can open its data files by relative path.
