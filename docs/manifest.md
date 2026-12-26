# Manifest reference (`mud.toml`)

`mud.toml` sits at the project root. `mud` walks upward from the current directory (or `-C <dir>`) to find it.

## General rules

- **Strict validation:** unknown tables and keys are errors (exit code `2`). When an unknown key is within two edits of a known one, `mud` suggests the spelling (`did you mean ...?`).
- **Types:** wrong types report the key, expected type, found type, and line number (for example `cpp = 20`, not `"20"`).
- **Names:** `package.name`, `[[bin]].name`, and `[[test]].name` match `^[a-z][a-z0-9_-]{0,63}$`. Dependency, override, and `vendor` names match `^[a-z0-9][a-z0-9_.+-]*$`.
- **Paths:** relative to the folder holding `mud.toml`, using `/` on every platform (`\` is an error). Absolute paths and `..` escaping the project are rejected, except for `[dependencies]` / `[overrides]` `path` dependencies (which may use `..` to point to a sibling folder) and `[cmake] toolchain` (which may start with `$env{NAME}`).
- **Defines:** any text in a value reaches the compiler as you wrote it (`#`, `;`, `$`, quotes, spaces). `$<`, `$(NAME)`, a line break and a `\` at the end are rejected.
- **No generator expressions:** `$<` is rejected in defines, paths (including `subdir`), `targets`, `aliases`, and files belonging to a target.
- **Identifiers:**
  - Option names (`[cmake].options`, dependency `options`, `find-variables`) match `^[A-Za-z_][A-Za-z0-9_.-]*$`.
  - CMake package names (`find`, `module-only`) and `components` match `^[A-Za-z0-9_][A-Za-z0-9_.+-]*$`.
  - Target names (`targets`, `aliases` keys and values) match `^[A-Za-z0-9_][A-Za-z0-9_.+-]*(::[A-Za-z0-9_][A-Za-z0-9_.+-]*)*$`.
- **Array tables:** `[[bin]]` and `[[test]]` are arrays of tables; `bin = []` or `test = []` is an error.

---

## `[package]` (required)

Every `mud.toml` must contain `[package]`, but for the root of a [workspace](#workspace-optional), where it is optional.

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `name` | string | yes | — | Package name (`^[a-z][a-z0-9_-]{0,63}$`). A library cannot be called `all`, `clean`, `help`, `install` or `test`, which CMake keeps for itself, or have the name of one of its dependencies. | `name = "game"` |
| `version` | string | yes | — | `MAJOR.MINOR.PATCH` with optional `-prerelease`. | `version = "0.1.0-rc.1"` |
| `cpp` | integer | no | `20` | C++ standard: `11`, `14`, `17`, `20`, `23`, or `26`. | `cpp = 23` |
| `c` | integer | no | compiler default | C standard: `99`, `11`, `17`, or `23`. | `c = 17` |
| `description` | string | no | — | Metadata only (not used by the build). | `description = "Physics engine"` |
| `license` | string | no | — | Metadata only. | `license = "MIT"` |
| `authors` | array of strings | no | — | Metadata only. | `authors = ["Ada Lovelace"]` |
| `repository` | string | no | — | Metadata only. | `repository = "https://example.com/game"` |

In wrapped mode (`[cmake] root`), omitting `cpp` leaves the project's `CMakeLists.txt` in control of its C++ standard (dependencies still default to C++20).

---

## `[build]` (optional)

Applied privately (`PRIVATE`) to every target in this package that compiles source files. Skipped for a header-only library.

| Key | Type | Default | Meaning | Example |
|---|---|---|---|---|
| `defines` | array of strings | `[]` | Private compile definitions (`NAME` or `NAME=VALUE`). | `defines = ["APP_DEBUG=1", "USE_FAST_PATH"]` |
| `warnings` | string | `"default"` | Warning level: `"none"`, `"default"`, or `"all"`. | `warnings = "all"` |
| `warnings-as-errors` | boolean | `false` | Treat compiler warnings as errors. | `warnings-as-errors = true` |
| `msvc-runtime` | string | `"dll"` | With MSVC and `clang-cl`, the C/C++ runtime library linked by the project and every dependency: `"dll"` (`/MD`, `/MDd` in `dev`) or `"static"` (`/MT`, `/MTd` in `dev`). No effect on Linux or macOS. A wrapped project's own choice in `CMakeLists.txt` is followed without this key. | `msvc-runtime = "static"` |

Warning flags passed to the compiler:

| Setting | GCC, Clang, Apple Clang | MSVC, `clang-cl` |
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
| `sources` | array of strings | all source files under `src/`, except `src/main.*`, everything in `src/bin/`, and files claimed by `[[bin]]`/`[[test]]` | [Source patterns](#source-patterns). Replaces default discovery; files claimed by `[[bin]]`/`[[test]]` stay excluded. `[]` makes the library header-only. | `sources = ["core/**/*.cpp"]` |
| `include` | array of strings | `["include"]` (when non-empty) | Public (`INTERFACE` when header-only) include directories, which must exist. Replaces the default. | `include = ["include", "public"]` |
| `defines` | array of strings | `[]` | Public (`INTERFACE` when header-only) compile definitions seen by users of the library. | `defines = ["MYLIB_API_V2=1"]` |

`src/main.*` and `src/bin/*` are never default library sources, even when a `[[bin]]` table switches off their discovery and nothing else claims them. To compile them into the library, name them in `sources`.

### Source patterns

Each entry of `sources`, here and in `[[bin]]` and `[[test]]`, is a path or a pattern:

| In a pattern | Matches |
|---|---|
| `*` | any characters within one file or folder name |
| `?` | one character |
| `**` | any number of folders; it must be a whole part of the path, as in `src/**/*.cpp` |

There are no exclusions (`!`), braces (`{a,b}`) or character sets (`[ab]`), and a folder alone is not a pattern: write `src/**` for all source files in it. Only source files match (`.cpp`, `.cc`, `.cxx`, `.c++`, `.c`), and upper and lower case differ. Every entry must match at least one source file; one that matches none is an error that names it.

---

## `[[bin]]` (optional, repeatable)

Declares an executable. Any `[[bin]]` table disables automatic executable discovery (`src/main.*` and `src/bin/*`).

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `name` | string | yes | — | Executable name (`^[a-z][a-z0-9_-]{0,63}$`). CMake target `bin_<name>`, output file `<name>`. | `name = "tool"` |
| `main` | string | yes | — | Relative path to the existing C or C++ file defining `main()`. | `main = "src/tool.cpp"` |
| `sources` | array of strings | no | `[]` | Extra [source patterns](#source-patterns) compiled into this executable only. | `sources = ["tools/*.cpp"]` |

---

## `[[test]]` (optional, repeatable)

Declares a CTest test executable. Any `[[test]]` table disables automatic test discovery (`tests/*`).

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `name` | string | yes | — | Test name (`^[a-z][a-z0-9_-]{0,63}$`), used by `mud test <name>`. CMake target `test_<name>`. | `name = "parse"` |
| `main` | string | yes | — | Relative path to the existing C or C++ test file. | `main = "tests/parse.cpp"` |
| `sources` | array of strings | no | `[]` | Extra [source patterns](#source-patterns) compiled into this test only. | `sources = ["tests/helpers/*.cpp"]` |

---

## `[cmake]` (optional)

Controls project CMake options, escape-hatch scripts, wrapped mode, and adoption of existing CMake projects.

| Key | Type | Default | Meaning | Example |
|---|---|---|---|---|
| `options` | table (string, boolean, or integer values) | `{}` | CMake cache variables (`-D<KEY>=<VALUE>`) for the project's configure. Booleans become `ON`/`OFF`. Without `root`, variables the generated build sets itself are errors: use `cpp` and `c` for the language standards, and target properties in `build.cmake` for the rest, such as GNU extensions (`set_target_properties(${MUD_TARGETS} PROPERTIES CXX_EXTENSIONS ON)`). | `options = { MYAPP_GPU = true }` |
| `script` | string | `"build.cmake"` if present | CMake file included at the end of the generated `CMakeLists.txt` (or deferred to the end of the top-level `CMakeLists.txt` in wrapped mode). Naming a missing file is an error. | `script = "cmake/extra.cmake"` |
| `root` | string | — | Wrapped mode: relative path to the project's top-level `CMakeLists.txt` (file name must be `CMakeLists.txt` and exist). | `root = "CMakeLists.txt"` |
| `conventions` | boolean | `false` | Wrapped mode only (`root` required): enable automatic target discovery from `src/`, `include/`, and `tests/`. | `conventions = true` |
| `from-machine` | array of strings | `[]` | Wrapped mode only: CMake package names still taken from the machine (case-sensitive; trailing `*` matches a prefix). `["*"]` leaves everything unisolated, as with no `mud.toml`. | `from-machine = ["OpenSSL", "Qt6*"]` |
| `pkg-config-from-machine` | array of strings | `[]` | Wrapped mode only: `pkg-config` module names still taken from the machine (supports trailing `*`). | `pkg-config-from-machine = ["openssl"]` |
| `variables-from-machine` | array of strings | `[]` | Wrapped mode only: result variable names of bare `find_library`/`find_path`/`find_file`/`find_program` calls allowed to search the machine. | `variables-from-machine = ["LIBMAD_INCLUDE_DIR"]` |
| `environment` | array of strings | `[]` | Wrapped mode only: user environment variables passed through to isolated configure/build (variables that steer CMake or the compiler are rejected). | `environment = ["XML_CATALOG_FILES"]` |
| `toolchain` | string | — | Wrapped mode only: project toolchain file chained inside `mud`'s toolchain (relative path or starting with `$env{NAME}`, such as vcpkg's or Conan's). | `toolchain = "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"` |

---

## `[dependencies]` and `[dev-dependencies]` (optional)

Entries in `[dependencies]` link into the library (`PUBLIC`/`INTERFACE`), every executable, and every test. Entries in `[dev-dependencies]` link into tests only. A package cannot appear in both.

### Source forms

Each entry is `<name> = "<version>"` or `<name> = { ... }`:

| Form / Key | Type | Meaning | Example |
|---|---|---|---|
| string shorthand | string | Index package at or above this version (`"*"` or 1–4 dot-separated numbers). | `fmt = "12"` |
| `version` | string | Same as string shorthand, inside a table alongside settings. Cannot combine with `git`, `url`, or `path`. | `curl = { version = "8.20", options = { CURL_ENABLE_SSL = true } }` |
| `git` | string | Git repository URL. Uses default branch if none of `tag`, `branch`, `rev` is given. | `mylib = { git = "https://example.com/mylib.git" }` |
| `tag` | string | Git tag (requires `git`; at most one of `tag`, `branch`, `rev`). | `mylib = { git = "https://example.com/mylib.git", tag = "v1.2" }` |
| `branch` | string | Git branch (requires `git`). | `other = { git = "https://example.com/other.git", branch = "main" }` |
| `rev` | string | Exact 40-character hex git commit (requires `git`). | `exact = { git = "https://example.com/exact.git", rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90" }` |
| `url` | string | Archive URL (`.tar.gz`, `.tgz`, `.tar.xz`, `.tar.bz2`, `.tar`, `.zip`). Requires `sha256`. | `arch = { url = "https://example.com/arch-1.0.tar.gz", sha256 = "3fd5fff0..." }` |
| `sha256` | string | Exact 64-character hex SHA-256 of the archive (requires `url`). | `sha256 = "3fd5fff0b150e9bd8b88c19fed2a07bf70df19394c19aa003f13f55ab5389179"` |
| `path` | string | Folder on this machine, relative to this `mud.toml`, using `/`. Not allowed inside per-system tables. | `near = { path = "../near" }` |

### Per-dependency settings

Valid with any source form. When a package is also in the index, tables (`options`, `aliases`, `find-variables`, `vendor`) merge key by key (`mud.toml` wins), while scalar and array settings replace the index's value.

| Key | Type | Meaning | Example |
|---|---|---|---|
| `options` | table (string, boolean, integer, or `{ unset = true }`) | CMake cache variables for configuring this dependency. `{ unset = true }` removes a default/index/top-level option. Reserved `mud` variables are rejected. | `options = { PNG_FRAMEWORK = false }` |
| `targets` | array of strings | Exported CMake targets to link instead of the default target rule. Changing `targets` rebuilds nothing. | `targets = ["absl::strings", "absl::flat_hash_map"]` |
| `cpp` | integer | Build this dependency with a different C++ standard (`11`–`26`) than `package.cpp`. | `cpp = 17` |
| `subdir` | string | Subfolder holding `CMakeLists.txt` (or recipe root), relative to source root. | `subdir = "build/cmake"` |
| `find` | array of strings | Additional `find_package` names that refer to this dependency. | `find = ["glfw3"]` |
| `module-only` | array of strings | Names answered by CMake's Find module instead of a config file. Each must match package name or `find`. | `module-only = ["ZLIB"]` |
| `components` | array of strings | Components passed to `find_package` when required to expose targets. | `components = ["System", "Window"]` |
| `deps` | array of strings | Packages a CMake dependency needs that cannot be discovered from `find_package`. Built first. (For `sources`/`commands`, put `deps` inside the recipe table.) | `deps = ["openblas"]` |
| `aliases` | table (string values) | Extra target names (`alias = "exported::target"`) exposed for both `find_package` and `FetchContent`. | `aliases = { zlibstatic = "ZLIB::ZLIB" }` |
| `find-variables` | table (string, boolean, or integer) | CMake variables set before looking up this package. | `find-variables = { ZLIB_USE_STATIC_LIBS = true }` |
| `vendor` | table of tables | Pinned sources for un-installable `FetchContent` helpers (`{ git, rev }` or `{ url, sha256 }`). | `vendor = { imgui = { git = "https://github.com/ocornut/imgui", rev = "4f1c2ab3..." } }` |
| `submodules` | `true` or array of strings | Git submodules fetched with a `git` source: listed paths or `true` (all recursively). Default: none. | `submodules = ["third_party/grpc-proto"]` |
| `trim` | boolean | Default `true`: switches off a CMake dependency's shared build, `-Werror`, and its own tests, examples, benchmarks, docs, fuzzers, and CLI tools. Set `false` to keep them. | `trim = false` |
| `build` | string | Build backend: `"cmake"` (default), `"sources"`, `"autotools"`, `"meson"`, or `"commands"`. | `build = "sources"` |
| `sources` | table | Recipe required when `build = "sources"`. Replaces the index's table whole. | See below |
| `commands` | table | Recipe required when `build = "commands"`; optional with `"autotools"` and `"meson"`. Replaces the index's table whole. | See below |
| `linux`, `macos`, `windows` | table | Per-OS settings layered over the entry on that OS only. Accepts all settings above except source keys and `find`. Setting `build` replaces the top-level backend on that OS. | `[dependencies.mylib.windows]` |

### `[dependencies.<name>.sources]`

Required when `build = "sources"` (an error otherwise). Builds a static (or header-only) library exported as `<name>::<name>`.

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `files` | array of strings | yes | — | Globs of C/C++ files to compile (`[]` for header-only). Every glob must match at least one file. | `files = ["sqlite3.c"]` |
| `include` | array of strings | no | `["include"]`, or `["."]` without that folder | Public include folders. | `include = ["."]` |
| `headers` | array of strings | no | all headers under `include` | Globs of headers (`.h`, `.hh`, `.hpp`, `.hxx`, `.inl`, `.ipp`, or extensionless headers starting with `#` after comments). Each must lie under an `include` folder. | `headers = ["sqlite3.h", "sqlite3ext.h"]` |
| `defines` | array of strings | no | `[]` | Public compile definitions (`NAME` or `NAME=VALUE`). | `defines = ["SQLITE_ENABLE_FTS5"]` |
| `links` | array of strings | no | `[]` | System libraries users link. On Linux `m`, `pthread`, and `dl` are always linked. | `links = ["ws2_32"]` |
| `deps` | array of strings | no | `[]` | Other packages (by `mud` name) built first and linked publicly. | `deps = ["imgui"]` |

- Platform subtables `[dependencies.<name>.sources.linux]`, `.macos`, and `.windows` append to `files`, `defines`, and `links` on that OS.
- Additional libraries from the same source tree go in `[dependencies.<name>.sources.libraries.<Name>]`, accepting `files`, optional `include`, `headers`, `defines`, and `links`. Each links the main library publicly, exports `<name>::<Name>`, and causes `.pc` files to be installed.

### `[dependencies.<name>.commands]`

Required when `build = "commands"`; with `build = "autotools"` or `"meson"` it is optional and holds what differs from their standard commands (an error with any other `build`). Cannot combine with `options`, `vendor`, or top-level `deps`. On Windows, commands run in Visual Studio's environment with no shell and install directly into `{prefix}` (`{destdir}` is empty).

| Key | Type | Required | Default | Meaning | Example |
|---|---|---|---|---|---|
| `tools` | array of strings | no | `[]` | Programs looked up by name and allowed as command executables. | `tools = ["perl", "make"]` |
| `deps` | array of strings | no | `[]` | Other packages (by `mud` name) built first and exposed via `PKG_CONFIG_LIBDIR` and `{deps.<name>}`. | `deps = ["zlib"]` |
| `args` | array of strings | no | `[]` | `autotools` and `meson` only: arguments added to the configure command. | `args = ["--disable-curl"]` |
| `configure` | array of string arrays | no | `[]` | Commands run in `{build}` to configure (no shell). | `configure = [["perl", "{source}/Configure", "--prefix={prefix}", "no-shared"]]` |
| `build` | array of string arrays | with `commands` | — | Commands run in `{build}` to compile (no shell). | `build = [["make", "-j{jobs}"]]` |
| `install` | array of string arrays | with `commands` | — | Commands run in `{build}` to install (staged via `DESTDIR` on macOS/Linux; into `{prefix}` on Windows). | `install = [["make", "install_sw", "DESTDIR={destdir}"]]` |

Each command's first argument must appear in `tools` or start with `{source}/` or `{build}/`. Placeholders: `{prefix}`, `{destdir}`, `{source}`, `{build}`, `{jobs}`, `{cc}`, `{cxx}`, `{cflags}`, `{cxxflags}`, `{ldflags}`, `{deps.<name>}`, and `{{` / `}}`.

---

## `[overrides]` (optional)

Steers a transitive package pulled in by another dependency without making it a direct dependency of your project.

- Accepts the exact same keys, source forms (including `path`), and per-system tables as `[dependencies]`.
- A package cannot appear in both `[overrides]` and `[dependencies]` / `[dev-dependencies]`.
- Never links the package directly into your targets; builds nothing unless needed (unused overrides print a warning).
- Only the root project's `[overrides]` applies.

```toml
[overrides]
openssl = "3.5.4"
zlib    = { git = "https://github.com/me/zlib", rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90" }
curl    = { options = { CURL_USE_LIBSSH2 = false } }
```

---

## `[workspace]` (optional)

Makes this folder the root of a [workspace](workspaces.md): several packages built as one.

| Key | Type | Meaning | Example |
|---|---|---|---|
| `members` | array of strings | Required. Folders below this one, each with its own `mud.toml`. `*` stands for one part of a path or a piece of it. | `members = ["greet", "apps/*"]` |
| `exclude` | array of strings | Folders that `members` matches and that are not members. | `exclude = ["apps/old"]` |

With `[package]` beside it the root is a member too. Without it, only `[workspace]` and `[overrides]` may be in the file.

---

## Reserved keys (not supported yet)

Rejected with `"is not supported yet"`:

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
