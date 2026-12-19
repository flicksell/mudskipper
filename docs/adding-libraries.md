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

Many CMake libraries have their own flags that ignore `BUILD_TESTING=OFF` or `BUILD_SHARED_LIBS=OFF`, or export multiple targets so `mud` cannot guess which one to link. Walk through the errors one at a time.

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
  GREETER_EXAMPLES requires an example runner not included here

error: configuring `greeter` failed
  help: see ~/.mud/build/greeter-83f5185a54bf6203.log
```

The CMake output shows that `GREETER_EXAMPLES` is on by default. If you need to inspect more options, open the library's `CMakeLists.txt` in `~/.mud/src/` or read the log file named in `help`.

### Step 2: Turn off the unwanted option

Add `options = { GREETER_EXAMPLES = false }` in `mud.toml` and build again:

```toml
[dependencies]
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_EXAMPLES = false } }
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
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_EXAMPLES = false, GREETER_SHARED = false } }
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
greeter = { git = "https://example.com/greeter.git", tag = "v1.0.0", options = { GREETER_EXAMPLES = false, GREETER_SHARED = false }, targets = ["greeter::greeter_core"] }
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

`sources` builds libraries with no dependencies of their own, and works on macOS, Linux, and Windows.

---

## Libraries with their own build script (`commands`)

When a library has an autotools `./configure`, a `Makefile`, or a Perl configure script (such as OpenSSL or libsodium) and cannot be compiled with a simple `sources` list, use `build = "commands"`.

> Note: `commands` runs on macOS and Linux only. On Windows it is refused with an error.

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
