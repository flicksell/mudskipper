# Adding a library not in the index

When a library is not in the built-in index, you add it by git URL or archive URL. Roughly half of CMake libraries work with no settings at all; the rest need a few options, a target name, or a short recipe when the library has no CMake build.

This tutorial walks through three worked cases and then `commands` recipes.

---

## Case 1: A CMake library that needs nothing

Start with a git URL and a tag (or `--branch` / `--rev`):

```mud
$ mud new case1
    Creating application `case1`
$ cd case1
$ mud add tinymath --git https://example.com/tinymath.git --tag v1.0.0
      Adding tinymath v1.0.0 to dependencies
```

`mud add` adds one line to `mud.toml` and pins the commit in `mud.lock`:

```toml
[dependencies]
tinymath = { git = "https://example.com/tinymath.git", tag = "v1.0.0" }
```

Include its header in `src/main.cpp`:

```cpp
#include <iostream>
#include <tinymath/math.hpp>

int main() {
  std::cout << tinymath::square(7) << "\n";
  return 0;
}
```

Run `mud run`:

```mud
$ mud run
    Fetching tinymath v1.0.0
   Resolving tinymath v1.0.0
    Building tinymath v1.0.0
 Configuring case1 v0.1.0 (dev)
    Building case1 v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_case1.dir/.../case1/src/main.cpp.o
[2/2] Linking CXX executable bin/case1
    Finished dev in 2.73s
     Running .mud/build/dev/bin/case1
49
```

Because `tinymath` installs a static library and exports one library target (`tinymath::tinymath`), `mud` chooses that target automatically and links it into your project.

---

## Case 2: A CMake library that needs `options` and `targets`

`mud` already switches off a library's own tests, examples, docs and tools when it has options for them ([Dependencies](dependencies.md)). Many CMake libraries still have features that look for something that is not there, their own flags that ignore `BUILD_SHARED_LIBS=OFF`, or several exported targets so `mud` cannot guess which one to link. Walk through the errors one at a time.

### Step 1: Add the library and try `mud build`

```mud
$ mud new case2
    Creating application `case2`
$ cd case2
$ mud add greeter --git https://example.com/greeter.git --tag v1.0.0
      Adding greeter v1.0.0 to dependencies
$ mud build
    Fetching greeter v1.0.0
   Resolving greeter v1.0.0
...
CMake Error at CMakeLists.txt:7 (message):
  GREETER_WITH_ICU requires ICU, which is not installed

error: configuring `greeter` failed
  help: see ~/.mud/build/greeter-83f5185a54bf6203.log
```

The CMake output shows that `GREETER_WITH_ICU` is on by default. If you need to inspect more options, open the library's `CMakeLists.txt` in `~/.mud/src/` or read the log file named in `help`.

### Step 2: Turn off the unwanted feature

Add `options = { GREETER_WITH_ICU = false }` in `mud.toml` and build again:

```toml
[dependencies]
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_WITH_ICU = false } }
```

```mud
$ mud build
   Resolving greeter v1.0.0
    Building greeter v1.0.0
error: `greeter` installs a shared library: lib/libgreeter_core.dylib
  help: set the library's own option that switches its shared build off, in `options`; dependencies are static
```

`greeter` defines its own `GREETER_SHARED` option instead of obeying `BUILD_SHARED_LIBS=OFF`.

### Step 3: Turn off the shared build

Add `GREETER_SHARED = false` to `options` and build again:

```toml
[dependencies]
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_WITH_ICU = false, GREETER_SHARED = false } }
```

```mud
$ mud build
   Resolving greeter v1.0.0
    Building greeter v1.0.0
error: `greeter` has no default target to link; it exports greeter::greeter_core, greeter::greeter_shout
  help: choose in mud.toml: greeter = { ..., targets = ["greeter::greeter_core"] }
```

The library built and installed into `~/.mud/store/`, but it exports two library targets and neither is named `greeter::greeter`.

### Step 4: Name the target and run

Add `targets = ["greeter::greeter_core"]` in `mud.toml`:

```toml
[dependencies]
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_WITH_ICU = false, GREETER_SHARED = false }, targets = ["greeter::greeter_core"] }
```

Write `src/main.cpp`:

```cpp
#include <greeter/core.hpp>
#include <iostream>

int main() {
  std::cout << greeter::hello("mud") << "\n";
  return 0;
}
```

Run `mud run`:

```mud
$ mud run
 Configuring case2 v0.1.0 (dev)
    Building case2 v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_case2.dir/.../case2/src/main.cpp.o
[2/2] Linking CXX executable bin/case2
    Finished dev in 0.67s
     Running .mud/build/dev/bin/case2
Hello, mud!
```

Notice that `greeter` was not rebuilt in step 4: `targets` changes how your project links the store entry, not what is built into it.

### Other CMake settings you might need

- `subdir = "build/cmake"` if `CMakeLists.txt` is in a subfolder (`error: <name> has no CMakeLists.txt`).
- `find = ["OtherName"]` if another dependency looks this library up under a different `find_package` name.
- `submodules = ["third_party/foo"]` (or `true`) if the repository uses git submodules.
- `cpp = 17` if the library does not compile under your project's `package.cpp`.
- `aliases = { "Foo::Foo" = "foo::foo" }` if projects link the library under a target name its own build does not export. The alias is there however the library is reached, by `find_package` or by `FetchContent`.

A project that reads the variables of CMake's old Find modules (`${FOO_INCLUDE_DIRS}`, `${FOO_LIBRARIES}`) needs nothing: when `mud` answers `find_package(Foo)` it sets those the library's own files leave out, from its linked targets.

---

## Case 3: A library with no build system (`sources`)

Some C and C++ libraries ship plain source and header files with no `CMakeLists.txt` (for example `sqlite3`, `stb`, `imgui`, `lua`, `inih`, or `cdict`).

If you add such a library with `mud add --git` and run `mud build`, `mud` stops before configuring:

```mud
$ mud new case3
    Creating application `case3`
$ cd case3
$ mud add cdict --git https://example.com/cdict.git --tag v1.0.0
      Adding cdict v1.0.0 to dependencies
$ mud build
    Fetching cdict v1.0.0
error: `cdict` has no CMakeLists.txt
  help: set `subdir` to the folder that holds it; a library without a CMake build cannot be a dependency yet
```

Give `mud` a `sources` recipe by setting `build = "sources"` and a `[dependencies.<name>.sources]` table:

```toml
[package]
name = "case3"
version = "0.1.0"
cpp = 20

[dependencies.cdict]
git = "https://example.com/cdict.git"
tag = "v1.0.0"
build = "sources"

[dependencies.cdict.sources]
files = ["cdict.c"]
include = ["."]
headers = ["cdict.h"]
```

Write `src/main.cpp`:

```cpp
#include <cdict.h>
#include <iostream>

int main() {
  std::cout << cdict_hash("mud") << "\n";
  return 0;
}
```

Run `mud run`:

```mud
$ mud run
   Resolving cdict v1.0.0
    Building cdict v1.0.0
 Configuring case3 v0.1.0 (dev)
    Building case3 v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_case3.dir/.../case3/src/main.cpp.o
[2/2] Linking CXX executable bin/case3
    Finished dev in 1.78s
     Running .mud/build/dev/bin/case3
193499659
```

### How `sources` works

`mud` generates a small `CMakeLists.txt` from the recipe, compiles the matched files into a static library (or an `INTERFACE` target when `files = []` for header-only libraries such as `stb`), installs the headers and library, and exports target `<name>::<name>`.

Keys inside `[dependencies.<name>.sources]`:

- `files`: globs of source files to compile (`*`, `?`, `**`). Empty `[]` makes a header-only library. Every glob must match at least one file, so a typo is caught immediately.
- `include`: public include directories relative to the source root (or `subdir`). At least one is required.
- `headers`: optional globs of headers (`.h`, `.hh`, `.hpp`, `.hxx`, `.inl`, `.ipp`) to install. Default: every header under `include`. Every matched header must lie under an `include` folder and keeps its relative path beneath the deepest matching `include` folder.
- `defines`: optional public compile definitions (`["SQLITE_ENABLE_FTS5"]`).
- `links`: optional system libraries users link (`["m", "dl", "pthread"]`).
- `deps`: optional packages the library is built against, by `mud` name (`["imgui"]`). Each is built first; its headers and targets are there when the files compile, and the library links it, so a project that links `<name>::<name>` gets it too.

For platform-specific files, defines, or system libraries, add `[dependencies.<name>.sources.linux]`, `.macos`, or `.windows` (these accept `files`, `defines`, and `links` only):

```toml
[dependencies.sqlite3]
url = "https://sqlite.org/2026/sqlite-amalgamation-3550000.zip"
sha256 = "c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782"
build = "sources"

[dependencies.sqlite3.sources]
files = ["sqlite3.c"]
include = ["."]
headers = ["sqlite3.h", "sqlite3ext.h"]

[dependencies.sqlite3.sources.linux]
links = ["m", "dl", "pthread"]
```

A source that ships more than one library names the others in `[dependencies.<name>.sources.libraries.<Name>]` tables, each with its own `files`, `include`, `headers`, `defines` and `links`. Each is a static library `lib<Name>` that links the main one, exported as `<name>::<Name>`; the main library stays the default target, so a project that wants another names it in `targets`:

```toml
[dependencies.inih]
version = "63"
targets = ["inih::INIReader"]
```

A library that needs another names it in `deps`. implot and imguizmo are a few source files that include `imgui.h`:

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

`sources` works on macOS, Linux, and Windows.

---

## A CMake library that misses a dependency without saying so (`deps`)

`mud` learns what a CMake library needs from its `find_package` calls. Some libraries look for a file instead, or quietly leave a part out when a program is not there. Name the package in `deps`:

```toml
[dependencies.armadillo]
url = "https://example.com/armadillo-15.8.1.tar.xz"
sha256 = "<64 hexadecimal characters>"
options = { STATIC_LIB = true, OPENBLAS_PROVIDES_LAPACK = true }
deps = ["openblas"]
```

`openblas` is built first, and the library's own `find_library(... openblas)` finds it. Most libraries do not need this: try without it.

---

## A library released in parts

Some libraries install as one and are released as several: Qt's `Qt6::Svg` is in qtsvg, not in qtbase. Each release is a dependency of its own, and `find` says which CMake packages it installs:

```toml
[dependencies]
qt = "6"

[dependencies.qtsvg]
git = "https://github.com/qt/qtsvg"
tag = "v6.12.1"
find = ["Qt6Svg", "Qt6SvgWidgets"]
targets = ["Qt6::Svg"]
```

That is all: `find_package(Qt6 COMPONENTS Core Svg)` then finds both. When a part is missing, `mud` names the package to add, if the index has it:

```mud
     Missing `Qt6Svg` (find_package): mud add qtsvg
```

---

## A package of CMake modules

A package that installs only CMake files, such as KDE's extra-cmake-modules, needs nothing special: its `find` name is enough, and there is no target to choose.

---

## Libraries with their own build script (`commands`)

When a library has an autotools `./configure`, a `Makefile`, or a Perl configure script (such as OpenSSL or libsodium) and cannot be compiled with a simple `sources` list, use `build = "commands"`.

> Note: on Windows the commands run in Visual Studio's environment with no shell, so a recipe written for `sh` and `make` needs one for Windows in a `windows` table (OpenSSL's runs `perl Configure VC-WIN64A ...` and `nmake`; LuaJIT's runs its `msvcbuild.bat` with `cmd`). There the install writes straight into `{prefix}` and `{destdir}` is empty. The `windows` table may instead give another way to build: a `sources` list (lpeg), or `build = "cmake"` for a library whose CMake build is for Windows (hwloc). A library with no build for Visual C++ at all gets `systems = ["linux", "macos"]`, so that Windows says it is not built there.

Example for a small Makefile library (`tinyc`):

```toml
[dependencies.tinyc]
git = "https://example.com/tinyc.git"
tag = "v1.0.0"
build = "commands"

[dependencies.tinyc.commands]
tools = ["make"]
build = [["make", "-f", "{source}/Makefile", "SRCDIR={source}", "-j{jobs}"]]
install = [["make", "-f", "{source}/Makefile", "SRCDIR={source}", "PREFIX={prefix}", "DESTDIR={destdir}", "install"]]
```

```mud
$ mud run
    Fetching tinyc v1.0.0
    Building tinyc v1.0.0
 Configuring case4 v0.1.0 (dev)
    Building case4 v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/bin_case4.dir/.../case4/src/main.cpp.o
[2/2] Linking CXX executable bin/case4
    Finished dev in 7.08s
     Running .mud/build/dev/bin/case4
42
```

Real-world example from `registry/openssl.toml`:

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
```

### Rules for `commands`

- **No shell:** `configure`, `build`, and `install` are arrays of argument arrays (`[["cmd", "arg1", ...]]`). Each command's first argument must be listed in `tools` or start with `{source}/` or `{build}/`.
- **Required fields:** `build` and `install` are required; `configure`, `tools`, and `deps` are optional. `options` and `vendor` cannot be used with `commands`.
- **Build environment:** commands run in the empty `{build}` folder with `CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS`, `PKG_CONFIG_LIBDIR` (over `deps`), and offline proxy/git variables set. `install` commands also receive `DESTDIR=<staging folder>`.
- **Placeholders:**

| Placeholder | Expands to |
|---|---|
| `{prefix}` | Final install prefix (`~/.mud/store/<name>-<key16>`) |
| `{destdir}` | Staging folder for `install` (needed when a Makefile overrides `DESTDIR` from the environment) |
| `{source}` | Unpacked source folder (including `subdir` if set) |
| `{build}` | Empty scratch build folder |
| `{jobs}` | Value of `-j`, or CPU count |
| `{cc}`, `{cxx}` | Absolute compiler paths for the current profile |
| `{cflags}`, `{cxxflags}`, `{ldflags}` | Profile compiler and linker flags |
| `{deps.<name>}` | Store prefix of a package listed in `deps` |

Use `{{` and `}}` for literal braces.

- **Staging and target discovery:** configure for `--prefix={prefix}` and install into `DESTDIR`. After staging, `mud` runs the same shared-library check and target discovery as for CMake builds. If the library installed no CMake config files, `mud` generates a CMake package automatically from its `.pc` files (`lib/pkgconfig/*.pc`), headers alone, or headers plus one static library.
- **Dependencies:** `commands` does not run the CMake discovery loop; list any dependencies the library needs in `deps = [...]`.

---

## If you maintain the library: `mud-package.toml`

Everything above is written by the library's users, in each of their `mud.toml` files. As the library's author you can write it once, in the library's own repository, so that `mud add yourlib --git <url>` works with nothing else written and without an entry in the built-in index. Commit a `mud-package.toml` at the root of the repository:

```toml
# mud-package.toml, in the library's repository
name = "greeter"                     # optional, for the reader
version = "1.2.0"                    # optional, for the reader
options = { GREETER_SHARED = false }
targets = ["greeter::core"]
```

or, for a library with no CMake build, its recipe:

```toml
build = "sources"

[sources]
files = ["cdict.c"]
include = ["."]

[sources.linux]
links = ["m"]
```

- It takes the same settings as a `[dependencies]` entry (except `cpp`), including `[linux]`, `[macos]` and `[windows]` tables and a whole `sources` or `commands` recipe.
- It cannot say where the source is (`git`, `url`, `rev`, `tag`, `sha256`), nor `repositories`, `subdir` or `submodules`: those are needed before the file can be read. Your users set them in `mud.toml`. In a repository that holds several libraries, the file goes in the library's folder, which users name with `subdir`.
- Two settings are narrower than in `mud.toml`, because the file comes from someone else's repository: `find-variables` may not steer a lookup (no `CMAKE_*`, `PKG_CONFIG*`, `*_DIR`, `*_ROOT`, `*_FOUND`, `*_LIBRARY`, `*_INCLUDE*` and the like), and `vendor` sources must be on a host, never a local path or `file://` URL. A user's `mud.toml` can still set them.
- Its settings are the lowest layer: the built-in index's entry of that name is laid over them, and the user's `mud.toml` entry (or `[overrides]` entry) over both, key by key. So users can always change what your file says without editing it, and an index entry can correct it.
- It is read from the commit `mud.lock` pins, never from a branch tip, so a changed file reaches a project when that project moves its pin (`mud update`). Its settings are part of the build key, as if `mud.toml` had set them.
- A `commands` recipe from it runs on the user's machine, as any library's build scripts do, with the same rules as an index recipe. `mud` prints ``Using the `commands` recipe of `greeter`'s own mud-package.toml`` before building it, and a user who sets `MUD_NO_PACKAGE_COMMANDS=1` refuses such recipes (a recipe of their own in `mud.toml` replaces yours).

To check the file, add the library to a scratch project from your repository and build it: `mud add greeter --git file:///path/to/greeter --branch main`, then `mud build`. Commit first: `mud` builds what the branch points at. The errors about targets and missing builds name `mud-package.toml` as the place an author puts the fix.

