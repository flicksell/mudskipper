# Adding a library not in the index

When a library is not in the index, add it by git URL, archive URL, or local `path`. With automatic trimming of tests, examples, docs, and tools enabled, 51% to 56% of CMake libraries tried bare build with no settings at all ([notes/recipe-size.md](notes/recipe-size.md)); the rest need a few options, a target name, or a short recipe when the library has no CMake build.

## Case 1: A CMake library that needs nothing

Add it with `--git` (and `--tag`, `--branch`, or `--rev`):

```mud
$ mud new case1
    Creating application `case1`
$ cd case1
$ mud add tinymath --git https://example.com/tinymath.git --tag v1.0.0
      Adding tinymath v1.0.0 to dependencies
```

`mud.toml` gets one line:

```toml
[dependencies]
tinymath = { git = "https://example.com/tinymath.git", tag = "v1.0.0" }
```

Include its header and run `mud run`. If the library installs a static library and exports a single target (`tinymath::tinymath`), `mud` links it automatically.

## Case 2: A CMake library that needs `options` and `targets`

`mud` automatically switches off a dependency's tests, examples, benchmarks, docs, fuzzers, and CLI tools (`mud build -v` shows which on its `Trimming` line). Libraries can still enable optional features that require unindexed packages, ignore `BUILD_SHARED_LIBS=OFF`, or export multiple targets with no obvious default. Work through each error in turn:

**1. Turn off an unwanted optional feature** when configure fails:

```toml
[dependencies]
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_WITH_ICU = false } }
```

Inspect `~/.mud/src/<name>-*/CMakeLists.txt` or the log file named in `help` to find option names.

**2. Turn off the library's own shared-build option** if it installs a shared library:

```text
error: `sharedlib` installs a shared library: lib/libsharedlib.dylib
  help: set the library's own option that switches its shared build off, in `options`; dependencies are static
```

```toml
[dependencies]
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_WITH_ICU = false, GREETER_SHARED = false } }
```

**3. Pick targets** if the library exports several targets and none matches `<name>::<name>`:

```text
error: `multitgt` has no default target to link; it exports multitgt::alpha, multitgt::beta
  help: choose in mud.toml: multitgt = { ..., targets = ["multitgt::alpha"] }, or, as the library's author, in its own mud-package.toml: targets = ["multitgt::alpha"]
```

```toml
[dependencies]
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_WITH_ICU = false, GREETER_SHARED = false }, targets = ["greeter::greeter_core"] }
```

Changing `targets` does not rebuild the dependency in the store.

### Other CMake settings

- `subdir = "build/cmake"` when `CMakeLists.txt` lives in a subfolder.
- `find = ["OtherName"]` when another dependency looks up this library under a different `find_package` name.
- `submodules = ["third_party/foo"]` (or `true`) when the repository requires git submodules.
- `cpp = 17` when the library needs a different C++ standard than `package.cpp`.
- `aliases = { "Foo::Foo" = "foo::foo" }` for extra target names (exposed for both `find_package` and `FetchContent`).
- `[dependencies.<name>.windows]` (or `.linux` / `.macos`) for OS-specific options, with `{ unset = true }` to drop a top-level or index option on that OS.
- `trim = false` to keep tests/tools/docs that automatic trimming switches off (or set one option explicitly in `options` to keep just that option).

Old Find-module variables (`${FOO_INCLUDE_DIRS}`, `${FOO_LIBRARIES}`) need no setting: `mud` fills any missing standard variables from the library's exported targets.

## Case 3: A library with no build system (`sources`)

Some C and C++ libraries ship plain source and header files with no `CMakeLists.txt` (`sqlite3`, `stb`, `imgui`, `lua`, `inih`). Adding one without a recipe stops before configure:

```text
error: `nocmakelib` has no CMakeLists.txt
  help: set `subdir` to the folder that holds it; a library without a CMake build needs a `build` recipe, in mud.toml or in the library's own mud-package.toml
```

Describe it with `build = "sources"` and `[dependencies.<name>.sources]`:

```toml
[dependencies.cdict]
git = "https://example.com/cdict.git"
tag = "v1.0.0"
build = "sources"

[dependencies.cdict.sources]
files = ["cdict.c"]
include = ["."]
headers = ["cdict.h"]
```

`mud` generates a small `CMakeLists.txt`, builds a static library (or an `INTERFACE` target when `files = []` for header-only libraries), installs the library and headers, and exports `<name>::<name>`. `sources` works on macOS, Linux, and Windows.

Keys inside `[dependencies.<name>.sources]`:

| Key | Required | Meaning |
|---|---|---|
| `files` | yes | Globs (`*`, `?`, `**`) of C/C++ files to compile (`[]` for header-only). Every glob must match at least one file. |
| `include` | no | Public include folders relative to source root (or `subdir`). Default: `include`, or the source root when there is no such folder. |
| `headers` | no | Globs of headers to install. Default: all headers under `include` — `.h`, `.hh`, `.hpp`, `.hxx`, `.inl`, `.ipp`, plus extensionless files that start (after comments) with a preprocessor directive (`armadillo`, `Eigen/Dense`). Every header must lie under an `include` folder and keeps its relative path beneath the deepest matching `include` folder. |
| `defines` | no | Public compile definitions (`["SQLITE_ENABLE_FTS5"]`). |
| `links` | no | System libraries users link (`["ws2_32"]`). On Linux `m`, `pthread`, and `dl` are always linked: do not list them. |
| `deps` | no | Other packages (by `mud` name) built first and linked publicly (`["imgui"]`). |

Add platform-specific `files`, `defines`, or `links` in `.linux`, `.macos`, or `.windows`:

```toml
[dependencies.sqlite3]
url = "https://sqlite.org/2026/sqlite-amalgamation-3550000.zip"
sha256 = "c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782"
build = "sources"

[dependencies.sqlite3.sources]
files = ["sqlite3.c"]
headers = ["sqlite3.h", "sqlite3ext.h"]

[dependencies.sqlite3.sources.macos]
defines = ["SQLITE_ENABLE_LOCKING_STYLE=0"]
```

**Multiple libraries from one source (`sources.libraries`):** when one source tree builds more than one library (such as `inih`, which installs `libinih` and `libINIReader`), add `[dependencies.<name>.sources.libraries.<Name>]` tables (each with `files`, optional `include`, `headers`, `defines`, `links`). Each extra library links the main library publicly, exports `<name>::<Name>`, and causes `mud` to install `.pc` files for all of them. The main library stays the default target; select another with `targets = ["inih::INIReader"]`.

**Building against another library (`sources.deps`):**

```toml
[dependencies.implot]
git = "https://github.com/epezent/implot"
tag = "v1.1"
build = "sources"

[dependencies.implot.sources]
files = ["implot*.cpp"]
include = ["."]
deps = ["imgui"]
```

## CMake libraries that need an explicit dependency (`deps`)

Usually `mud` discovers transitive dependencies from a CMake library's `find_package` calls. When a library instead uses `find_library` by file name or silently skips features if another package's tool is absent, list the package in `deps`:

```toml
[dependencies.armadillo]
url = "https://example.com/armadillo-15.8.1.tar.xz"
sha256 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
options = { STATIC_LIB = true, OPENBLAS_PROVIDES_LAPACK = true }
deps = ["openblas"]
```

`openblas` is built first and placed on the library's search prefix. `deps` is for CMake entries only; `sources` and `commands` take `deps` inside their own tables.

## Split libraries and CMake-module packages

- **Libraries released in parts:** when one ecosystem ships separate repositories that install into one logical package (such as `qt` and `qtsvg`), add each repository as its own dependency and list the CMake package names it provides in `find`:

```toml
[dependencies]
qt = "6"

[dependencies.qtsvg]
git = "https://github.com/qt/qtsvg"
tag = "v6.12.1"
find = ["Qt6Svg", "Qt6SvgWidgets"]
targets = ["Qt6::Svg"]
```

When a part is missing in a wrapped build, `mud` reports which package to add:

```text
     Missing `Qt6Svg` (find_package): mud add qtsvg
```

- **CMake-module-only packages:** a package that installs only `.cmake` files (such as `extra-cmake-modules`) needs only its `find` name; no library target is required.

## Case 4: Libraries with a configure script or a Meson build (`autotools`, `meson`)

One line is a whole recipe. `mud` runs the usual commands for a static build with its own prefix, compiler, and flags:

```toml
build = "autotools"
```

Say only what differs, in a `commands` table: `args` for the configure command, `tools` for further programs the build needs, `deps` for packages it is built against. From `registry/libmicrohttpd.toml` and `registry/cairo.toml`:

```toml
build = "autotools"

[commands]
args = ["--disable-examples", "--disable-tools", "--disable-curl", "--enable-https=no"]
```

```toml
build = "meson"

[commands]
deps = ["pixman", "freetype", "fontconfig", "libpng", "zlib"]
args = ["--prefer-static", "-Dfreetype=enabled", "-Dfontconfig=enabled", "-Dpng=enabled", "-Dzlib=enabled"]
```

Do not write `--disable-shared`, `--enable-static`, `--with-pic`, `--disable-docs`, `--disable-nls`, or `--prefix`: they are given already. With Meson every optional feature is off until an argument enables it. A `build` or `install` of your own replaces that step. `autotools` needs a Unix shell, so the library needs another recipe for Windows, or `systems = ["linux", "macos"]` in an index entry.

## Case 5: Libraries with their own build script (`commands`)

When a library uses a `Makefile` or a configure script of its own (such as OpenSSL or LuaJIT), use `build = "commands"`.

Example from `registry/openssl.toml` (Unix top level plus Windows subtable):

```toml
build = "commands"

[commands]
tools = ["perl", "make"]
configure = [[
  "perl", "{source}/Configure", "--prefix={prefix}", "--openssldir={prefix}/ssl", "--libdir=lib",
  "no-shared", "no-module", "no-apps", "no-tests", "no-docs",
]]
build = [["make", "-j{jobs}", "build_libs"]]
install = [["make", "install_dev", "DESTDIR={destdir}"]]

[windows]
build = "commands"

[windows.commands]
tools = ["perl", "nmake"]
configure = [[
  "perl", "{source}/Configure", "VC-WIN64A", "--prefix={prefix}", "--openssldir={prefix}/ssl", "--libdir=lib",
  "no-shared", "no-module", "no-apps", "no-tests", "no-docs", "no-asm", "no-makedepend",
]]
build = [["nmake", "build_libs"]]
install = [["nmake", "install_dev"]]
```

### Rules for `commands`

- **No shell:** `configure`, `build`, and `install` are arrays of argument arrays (`[["cmd", "arg1", ...]]`). Each command's first word must be listed in `tools` or start with `{source}/` or `{build}/`.
- **Required fields:** `build` and `install` are required; `configure`, `tools`, and `deps` are optional. `options` and `vendor` cannot be combined with `commands`.
- **Environment:** commands run in the empty `{build}` folder with `CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS`, `PKG_CONFIG_LIBDIR` (over `deps`), and offline variables set, `CPPFLAGS` with the include folders of `deps` on macOS and Linux, and `SDKROOT` and `MACOSX_DEPLOYMENT_TARGET` on macOS. On macOS and Linux, `install` runs with `DESTDIR=<staging folder>`.
- **On Windows:** commands run in Visual Studio's environment with no shell (`nmake`, `cl`, `lib` from Visual Studio, plus tools found on `PATH` such as Strawberry Perl, skipping MSYS2/Cygwin). Install writes directly into `{prefix}` (`{destdir}` is empty). A recipe written for `sh` and `make` needs a `[dependencies.<name>.windows]` table with a Windows `commands` recipe, a `sources` recipe, or `build = "cmake"` if the library has a Windows CMake build.
- **Placeholders:**

| Placeholder | Expands to |
|---|---|
| `{prefix}` | Final install prefix (`~/.mud/store/<name>-<key16>`) |
| `{destdir}` | Staging folder for `install` on macOS/Linux (empty on Windows) |
| `{source}` | Source folder (including `subdir` if set) |
| `{build}` | Empty scratch build folder |
| `{jobs}` | Value of `-j`, or CPU count |
| `{cc}`, `{cxx}` | Absolute compiler paths for the current profile |
| `{cflags}`, `{cxxflags}`, `{ldflags}` | Profile compiler and linker flags |
| `{deps.<name>}` | Store prefix of a package listed in `deps` |

Use `{{` and `}}` for literal braces. After install, `mud` runs the shared-library check and target discovery; if the library installed no CMake config files, `mud` generates one from `.pc` files, headers alone, or headers plus one static library.

## If you maintain the library: `mud-package.toml`

As a library author, commit a `mud-package.toml` in your repository root (or inside `subdir` in a multi-library repo) so users can run `mud add yourlib --git <url>` without writing options, targets, or recipes themselves:

```toml
# mud-package.toml
name = "greeter"
version = "1.2.0"
options = { GREETER_SHARED = false }
targets = ["greeter::core"]
```

Or with a recipe:

```toml
build = "sources"

[sources]
files = ["cdict.c"]
include = ["."]

[sources.linux]
links = ["m"]
```

- Accepts the same settings as a `[dependencies]` entry (except `cpp`), including `[linux]`, `[macos]`, and `[windows]` subtables, `deps`, `sources`, and `commands`.
- Cannot set source keys (`git`, `url`, `rev`, `tag`, `sha256`, `path`), `repositories`, `subdir`, or `submodules`.
- Narrower safety rules: `find-variables` cannot steer CMake lookups (`CMAKE_*`, `PKG_CONFIG*`, `*_DIR`, `*_ROOT`, `*_FOUND`, `*_LIBRARY`, `*_INCLUDE*`), and `vendor` sources must be remote URLs (never local paths or `file://`).
- Layer order: `mud-package.toml` is lowest; an index entry overrides it; the user's `mud.toml` or `[overrides]` wins over both.
- Read from the pinned commit in `mud.lock`, so updates happen only when a user runs `mud update`.
- When `mud-package.toml` supplies a `commands` recipe, `mud` announces ``Using the `commands` recipe of `<name>`'s own mud-package.toml``. Users who set `MUD_NO_PACKAGE_COMMANDS=1` refuse `commands` recipes from `mud-package.toml`, and those your `mud.toml` gives for your library's dependencies (they can still write their own recipe in `mud.toml`).

Test a `mud-package.toml` locally with `mud add yourlib --path /path/to/yourlib` or `--git file:///path/to/yourlib --branch main`, then `mud build`.
