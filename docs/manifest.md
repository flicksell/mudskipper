# Manifest reference (`mud.toml`)

`mud.toml` lives at the project root. `mud` walks upward from the current directory (or `-C <dir>`) to find it.

## General rules

- **Strict validation:** unknown tables and unknown keys are errors (exit code `2`). When an unknown key is within two edits of a known one, `mud` suggests the spelling (`did you mean ...?`).
- **Types:** wrong types report the key, expected type, found type, and line number. For example, `cpp = 20` is an integer, not `"20"`.
- **Names:** `package.name`, `[[bin]].name`, and `[[test]].name` must match `^[a-z][a-z0-9_-]{0,63}$`. Dependency and override names must match `^[a-z0-9][a-z0-9_.+-]*$`.
- **Paths:** relative to the folder holding `mud.toml`, using `/` separators on every platform (`\` is an error). Absolute paths and `..` escaping the project are rejected.
- **No generator expressions:** `$<` is rejected in defines, paths (including `subdir`), `targets`, `aliases`, and paths of files belonging to a target.
- **Identifiers:**
  - Option names (`[cmake].options`, dependency `options`, `find-variables`) match `^[A-Za-z_][A-Za-z0-9_.-]*$`.
  - CMake package names (`find`, `module-only`), `components`, and `vendor` request names match `^[A-Za-z0-9_][A-Za-z0-9_.+-]*$` (`vendor` keys are lower-cased and must not collide).
  - Target names (`targets`, `aliases` keys and values) match `^[A-Za-z0-9_][A-Za-z0-9_.+-]*(::[A-Za-z0-9_][A-Za-z0-9_.+-]*)*$`.
- **Array tables:** `[[bin]]` and `[[test]]` are arrays of tables; writing `bin = []` or `test = []` is an error.

---

## `[package]` (required)

Describes the project. Every `mud.toml` must contain `[package]`.

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `name` | string | yes | — | Package name (`^[a-z][a-z0-9_-]{0,63}$`). | `name = "game"` |
| `version` | string | yes | — | `MAJOR.MINOR.PATCH` with optional `-prerelease`. | `version = "0.1.0-rc.1"` |
| `cpp` | integer | no | `20` | C++ standard: `11`, `14`, `17`, `20`, `23`, or `26`. | `cpp = 23` |
| `c` | integer | no | compiler default | C standard: `99`, `11`, `17`, or `23`. | `c = 17` |
| `description` | string | no | — | Metadata only (not used by the build). | `description = "Physics engine"` |
| `license` | string | no | — | Metadata only. | `license = "MIT"` |
| `authors` | array of strings | no | — | Metadata only. | `authors = ["Ada Lovelace"]` |
| `repository` | string | no | — | Metadata only. | `repository = "https://example.com/game"` |

In wrapped mode (`[cmake] root`), omitting `cpp` leaves the project's CMake in control of its own C++ standard (dependencies still default to C++20).

---

## `[build]` (optional)

Applied privately (`PRIVATE`) to every target in this package that compiles source files. Skipped for a header-only library.

| Key | Type | Default | Meaning | Example |
|---|---|---|---|---|
| `defines` | array of strings | `[]` | Private compile definitions (`NAME` or `NAME=VALUE`). | `defines = ["APP_DEBUG=1", "USE_FAST_PATH"]` |
| `warnings` | string | `"default"` | Warning level: `"none"`, `"default"`, or `"all"`. | `warnings = "all"` |
| `warnings-as-errors` | boolean | `false` | Treat compiler warnings as errors. | `warnings-as-errors = true` |
| `msvc-runtime` | string | `"dll"` | With MSVC and clang-cl, the C and C++ runtime library the project and every dependency link: `"dll"` (`/MD`, `/MDd` in `dev`, CMake's default) or `"static"` (`/MT`, `/MTd` in `dev`). Dependencies are built for it. Changes nothing on Linux and macOS. A wrapped project's own choice in its `CMakeLists.txt` is followed without this key. | `msvc-runtime = "static"` |

Warning flags passed to the compiler:

| Setting | GCC, Clang, Apple Clang | MSVC, clang-cl |
|---|---|---|
| `warnings = "none"` | `-w` | `/w` |
| `warnings = "default"` | `-Wall -Wextra` | `/W3` |
| `warnings = "all"` | `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` | `/W4` |
| `warnings-as-errors = true` | `-Werror` | `/WX` |

---

## `[lib]` (optional)

Overrides automatic library discovery. In native mode, omitting `[lib]` still creates a library if there are library sources under `src/` or files under `include/`.

| Key | Type | Default | Meaning | Example |
|---|---|---|---|---|
| `type` | string | `"static"` (or `"header-only"` with no sources) | `"static"`, `"shared"`, or `"header-only"`. `"header-only"` with sources, or `"static"`/`"shared"` without sources, is an error. | `type = "static"` |
| `sources` | array of strings | all `src/**` not claimed by executables or tests | Source globs (`*`, `?`, `**`). Replaces default source discovery; files claimed by `[[bin]]`/`[[test]]` are still excluded. | `sources = ["core/**/*.cpp"]` |
| `include` | array of strings | `["include"]` (when non-empty) | Public (`INTERFACE` when header-only) include directories. Replaces the default. | `include = ["include", "public"]` |
| `defines` | array of strings | `[]` | Public (`INTERFACE` when header-only) compile definitions seen by users of the library. | `defines = ["MYLIB_API_V2=1"]` |

---

## `[[bin]]` (optional, repeatable)

Declares an executable. Writing any `[[bin]]` table disables automatic executable discovery (`src/main.*` and `src/bin/*`).

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `name` | string | yes | — | Executable name (`^[a-z][a-z0-9_-]{0,63}$`). CMake target is `bin_<name>`, output file is `<name>`. | `name = "tool"` |
| `main` | string | yes | — | Relative path to the existing C or C++ source file defining `main()`. | `main = "src/tool.cpp"` |
| `sources` | array of strings | no | `[]` | Extra source globs compiled into this executable only. | `sources = ["tools/*.cpp"]` |

---

## `[[test]]` (optional, repeatable)

Declares a test executable registered with CTest. Writing any `[[test]]` table disables automatic test discovery (`tests/*`).

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `name` | string | yes | — | Test name (`^[a-z][a-z0-9_-]{0,63}$`), used by `mud test <name>`. CMake target is `test_<name>`. | `name = "parse"` |
| `main` | string | yes | — | Relative path to the existing C or C++ test file. | `main = "tests/parse.cpp"` |
| `sources` | array of strings | no | `[]` | Extra source globs compiled into this test only. | `sources = ["tests/helpers/*.cpp"]` |

---

## `[cmake]` (optional)

Controls CMake options, escape-hatch scripts, and wrapped mode.

| Key | Type | Default | Meaning | Example |
|---|---|---|---|---|
| `options` | table (string, boolean, or integer values) | `{}` | CMake cache variables (`-D<KEY>=<VALUE>`) for the project's own configure. Booleans become `ON`/`OFF`. | `options = { MYAPP_GPU = true }` |
| `script` | string | `"build.cmake"` if that file exists | CMake file included at the end of the generated `CMakeLists.txt` (or deferred to the end of the top-level `CMakeLists.txt` in wrapped mode). Naming a missing file is an error. | `script = "cmake/extra.cmake"` |
| `root` | string | — | Wrapped mode: relative path to the project's top-level `CMakeLists.txt`. Its file name must be `CMakeLists.txt` and it must exist. | `root = "CMakeLists.txt"` |
| `conventions` | boolean | `false` | Wrapped mode only (requires `root`): enable automatic target discovery from `src/`, `include/`, and `tests/`. | `conventions = true` |

---

## `[dependencies]` and `[dev-dependencies]` (optional)

Entries in `[dependencies]` are linked into the library (`PUBLIC`/`INTERFACE`), every executable, and every test. Entries in `[dev-dependencies]` are linked into tests only. A package cannot appear in both tables.

### Source forms

Each entry is `<name> = "<version>"` or `<name> = { ... }`:

| Form / Key | Type | Meaning | Example |
|---|---|---|---|
| string shorthand | string | Built-in index package at or above this version (`"*"` or 1–4 dot-separated numbers). | `fmt = "12"` |
| `version` | string | Same as the string shorthand, inside a table alongside settings. Cannot combine with `git`, `url` or `path`. | `curl = { version = "8.20", options = { CURL_ENABLE_SSL = true } }` |
| `git` | string | Git repository URL. Uses the default branch if none of `tag`, `branch`, `rev` is given. | `mylib = { git = "https://example.com/mylib.git" }` |
| `tag` | string | Git tag (requires `git`; at most one of `tag`, `branch`, `rev`). | `mylib = { git = "https://example.com/mylib.git", tag = "v1.2" }` |
| `branch` | string | Git branch (requires `git`). | `other = { git = "https://example.com/other.git", branch = "main" }` |
| `rev` | string | Exact 40-character hexadecimal git commit (requires `git`). | `exact = { git = "https://example.com/exact.git", rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90" }` |
| `url` | string | Archive URL (`.tar.gz`, `.tgz`, `.tar.xz`, `.tar.bz2`, `.tar`, `.zip`). Requires `sha256`. | `arch = { url = "https://example.com/arch-1.0.tar.gz", sha256 = "3fd5fff0..." }` |
| `sha256` | string | Exact 64-character hexadecimal SHA-256 of the archive (requires `url`). | `sha256 = "3fd5fff0b150e9bd8b88c19fed2a07bf70df19394c19aa003f13f55ab5389179"` |
| `path` | string | A folder on this machine, relative to this `mud.toml`, with `/`. Only one of `git`, `url` and `path`; not inside a `[linux]`, `[macos]` or `[windows]` table. See [From a folder](dependencies.md#from-a-folder-path). | `near = { path = "../near" }` |

### Per-dependency settings

Valid with any source form. When a package is also in the built-in index, tables (`options`, `aliases`, `find-variables`, `vendor`) merge key by key with `mud.toml` winning, and other non-empty settings replace the index's value (including `sources`, `commands`, `components`, and `submodules`).

| Key | Type | Meaning | Example |
|---|---|---|---|
| `options` | table (string, boolean, or integer) | CMake cache variables for configuring this dependency. Reserved `mud` variables are rejected. | `options = { ZLIB_BUILD_SHARED = false }` |
| `targets` | array of strings | Exported CMake targets to link instead of the default target rule. Changing `targets` rebuilds nothing. | `targets = ["absl::strings", "absl::flat_hash_map"]` |
| `cpp` | integer | Build this dependency with a different C++ standard (`11`–`26`) than `package.cpp`. | `cpp = 17` |
| `subdir` | string | Subfolder holding the dependency's `CMakeLists.txt` (or recipe root), relative to source root. | `subdir = "build/cmake"` |
| `find` | array of strings | CMake package names that refer to this dependency besides its own name. | `find = ["glfw3"]` |
| `module-only` | array of strings | Names answered by CMake's Find module rather than a config file. Each must be the package name or in `find`. | `module-only = ["ZLIB"]` |
| `components` | array of strings | Components to pass to `find_package` when the package defines no target without them and its files do not name them. | `components = ["System", "Window"]` |
| `deps` | array of strings | Packages the library's CMake build needs but does not look up by a name `mud` knows. Built first, and found by it. | `deps = ["openblas"]` |
| `aliases` | table (string values) | Extra target aliases (`alias = "exported::target"`) exposed when another library pulls this one via `FetchContent`. | `aliases = { zlibstatic = "ZLIB::ZLIB" }` |
| `find-variables` | table (string, boolean, or integer) | CMake variables set before looking this package up. | `find-variables = { ZLIB_USE_STATIC_LIBS = true }` |
| `vendor` | table of tables | `FetchContent` requests built internally by the library from a pinned source (`{ git, rev }` or `{ url, sha256 }`). | `vendor = { imgui = { git = "https://github.com/ocornut/imgui", rev = "4f1c2ab3..." } }` |
| `submodules` | `true` or array of strings | Git submodules fetched with a `git` source: listed paths (non-recursive) or `true` (all, recursively). Default: none. | `submodules = ["third_party/grpc-proto"]` |
| `build` | string | Build backend: `"cmake"` (default), `"sources"`, or `"commands"`. | `build = "sources"` |
| `sources` | table | Recipe table required when `build = "sources"`. Replaces the index's table whole. | See `[dependencies.<name>.sources]` below |
| `commands` | table | Recipe table required when `build = "commands"`. Replaces the index's table whole. | See `[dependencies.<name>.commands]` below |

### `[dependencies.<name>.sources]`

Required when `build = "sources"` (and an error otherwise). Generates a CMake static (or header-only) library and installs it with target `<name>::<name>`.

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `files` | array of strings | yes | — | Globs of C/C++ files to compile (empty `[]` for a header-only library). Every glob must match at least one file. | `files = ["sqlite3.c"]` |
| `include` | array of strings | yes | — | Public include folders (at least one). | `include = ["."]` |
| `headers` | array of strings | no | all headers under `include` | Globs of headers (`.h`, `.hh`, `.hpp`, `.hxx`, `.inl`, `.ipp`) to install. Each must lie under an `include` folder. | `headers = ["sqlite3.h", "sqlite3ext.h"]` |
| `defines` | array of strings | no | `[]` | Public compile definitions (`NAME` or `NAME=VALUE`). | `defines = ["SQLITE_ENABLE_FTS5"]` |
| `links` | array of strings | no | `[]` | System libraries users link. | `links = ["m", "dl", "pthread"]` |

Platform subtables `[dependencies.<name>.sources.linux]`, `[dependencies.<name>.sources.macos]`, and `[dependencies.<name>.sources.windows]` add entries on that platform and accept `files`, `defines`, and `links` only:

```toml
[dependencies.sqlite3.sources.linux]
links = ["m", "dl", "pthread"]
```

### `[dependencies.<name>.commands]`

Required when `build = "commands"` (and an error otherwise). Cannot be combined with `options` or `vendor`. On Windows the commands run in Visual Studio's environment, with no shell: a recipe for Windows goes in the dependency's `windows` table and names Windows programs (`perl`, `nmake`); its install writes straight into `{prefix}`, and `{destdir}` is empty there.

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `tools` | array of strings | no | `[]` | Programs looked up by name (`PATH`) and allowed as command executables. | `tools = ["perl", "make"]` |
| `deps` | array of strings | no | `[]` | Other packages (by `mud` name) built first and exposed via `PKG_CONFIG_LIBDIR` and `{deps.<name>}`. | `deps = ["zlib"]` |
| `configure` | array of string arrays | no | `[]` | Commands run in `{build}` to configure (no shell). | `configure = [["perl", "{source}/Configure", "--prefix={prefix}", "no-shared"]]` |
| `build` | array of string arrays | yes | — | Commands run in `{build}` to compile (no shell). | `build = [["make", "-j{jobs}"]]` |
| `install` | array of string arrays | yes | — | Commands run in `{build}` to install with `DESTDIR` set (no shell; on Windows without `DESTDIR`, into `{prefix}`). | `install = [["make", "install_sw", "DESTDIR={destdir}"]]` |

Each command's first argument must be listed in `tools` or start with `{source}/` or `{build}/`. Placeholders supported in arguments: `{prefix}`, `{destdir}`, `{source}`, `{build}`, `{jobs}`, `{cc}`, `{cxx}`, `{cflags}`, `{cxxflags}`, `{ldflags}`, `{deps.<name>}`, and `{{` / `}}` for literal braces.

---

## `[overrides]` (optional)

Steers a package that your project does not depend on directly, but that something in your dependency graph pulls in.

- Entries use the exact same syntax, keys, and validation as `[dependencies]`.
- A package cannot appear in both `[overrides]` and `[dependencies]` or `[dev-dependencies]`.
- An override never links the package directly into your targets and never fetches or builds it unless something in the graph needs it. Unused overrides print a warning.
- Only the root project's `[overrides]` applies.

Examples:

```toml
[overrides]
openssl = "3.5.4"
zlib    = { git = "https://github.com/me/zlib", rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90" }
curl    = { options = { CURL_USE_LIBSSH2 = false } }
```

---

## Reserved keys (not supported yet)

These keys are recognised by the parser and rejected with `"is not supported yet"`:

- `features` and `default-features` inside a dependency or override table.
- `[profile.*]` top-level tables.

---

## Complete example

```toml
[package]
name = "game"
version = "0.1.0"
cpp = 23
c = 17
license = "MIT"

[build]
defines = ["GAME_INTERNAL=1"]
warnings = "all"
warnings-as-errors = true

[lib]
type = "static"
sources = ["src/engine/**/*.cpp"]
include = ["include"]
defines = ["GAME_API_VERSION=1"]

[[bin]]
name = "game"
main = "src/main.cpp"

[[test]]
name = "physics"
main = "tests/physics.cpp"

[cmake]
options = { GAME_ENABLE_TRACE = false }
script = "build.cmake"

[dependencies]
fmt = "12"
zlib = "*"

[dev-dependencies]
doctest = "2"

[overrides]
curl = { options = { CURL_ENABLE_SSL = false } }
```
