# Existing CMake projects and adopting `mud`

Run `mud build` in a folder that has a `CMakeLists.txt` and no `mud.toml`. `mud` builds the project as CMake does on your machine — using the libraries, programs, and environment you already have — changes no file outside `.mud/`, and tells you what the build took from the machine.

You can move over in stages and stop at any stage:

1. **No `mud.toml`:** `mud build`, `mud run`, `mud test`, `mud status`, and `mud clean`. Nothing on the machine is withheld.
2. **Move one library at a time:** `mud add <name>` moves that library into `mud`'s store and leaves the rest to the machine.
3. **Isolate:** `mud init` records only the machine packages found today in `[cmake] from-machine` and isolates everything else; `mud init --isolated` leaves nothing to the machine.

The specification is in [contracts/wrapped.md](contracts/wrapped.md), [contracts/interception.md](contracts/interception.md), and [contracts/toolchain.md](contracts/toolchain.md).

## What is reproducible in each state

| State | From `mud`'s store (pinned in `mud.lock`) | From this machine |
|---|---|---|
| No `mud.toml` | `FetchContent` declarations `mud` builds (pinned in `.mud/mud.lock`; to share the pins, copy it to `mud.lock` beside `CMakeLists.txt` and commit that) | Everything else |
| `from-machine = ["*"]` (`mud add`) | `[dependencies]` and `FetchContent` declarations | Everything else |
| `from-machine = ["ZLIB", ...]` (`mud init`) | `[dependencies]` and `FetchContent` declarations | The listed packages, compiler, and platform |
| No `from-machine` (`mud init --isolated`, `mud new`) | Every library | The compiler and platform only |

In the first two states, a build that succeeds on your machine may fail or link a different version on another machine, just like plain CMake. `mud build` ends with which build ran: `Finished dev in 0.82s, not isolated`, `isolated but for 1`, or `isolated`.

## Moving one library at a time

Take a CMake project `cmakeapp` that calls `find_package(ZLIB REQUIRED)` on a machine that has zlib installed.

**1. `mud build` with no `mud.toml`.** Nothing to write first:

```mud
$ mud build
 Configuring cmakeapp (dev) as CMake does on this machine
    Building cmakeapp (dev)
[1/2] Building CXX object main.cpp.o
[2/2] Linking CXX executable cmakeapp
       Using 1 package from this machine: mud status lists it, mud init records it
    Finished dev in 0.82s, not isolated
```

**2. `mud status`** lists what came from the machine and how to move each package to `mud`:

```mud
$ mud status
Package  From                                                                                     To move it to mud
ZLIB     this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr, not isolated  mud add zlib
```

**3. `mud add <name>`** moves one library without editing `CMakeLists.txt`. If no `mud.toml` exists yet, `mud add` creates one with `from-machine = ["*"]` so everything else still builds, and moves `.mud/mud.lock` to `mud.lock` if present:

```mud
$ mud add fmt
    Creating mud.toml for `my-app` (named after `My.App`)
      Adding fmt 12.2.1 to dependencies
```

The generated `mud.toml`:

```toml
[package]
name = "my-app"
version = "0.1.0"

[cmake]
root = "CMakeLists.txt"
# What [dependencies] does not name still comes from this machine, as CMake finds it:
# `mud status` lists it. Names in place of "*" isolate the build from all others.
from-machine = ["*"]

[dependencies]
fmt = "12.2.1"
```

When `mud.toml` already lists `from-machine = ["fmt"]`, `mud add fmt` removes `fmt` from `from-machine` automatically:

```mud
$ mud add fmt
      Adding fmt 12.2.1 to dependencies
    Removing fmt from [cmake] from-machine: fmt answers it now
```

Commit `mud.toml` and `mud.lock`, never `.mud/`: `mud` stops at a `.mud/` that git tracks. Repeat `mud add` for the next library whenever you want.

It does not matter how the project looks a library up: `find_package`, `pkg_check_modules`, `find_library`, `find_path`, and a plain `#include` with a library linked by name all get the store's copy first. `mud status` then shows it as `mud store 1.4, isolated`. When a project names the machine's file in a way nothing can redirect, the build says so, and `mud status` shows it:

```text
warning: `zlib` is in mud.toml, but the project still takes it from this machine through its own find of `MY_ZLIB`
```

**When a library does not fit,** the build stops and says which one and how to go back:

```text
error: configuring `app` failed
  help: `libusb` cannot come from mud, which builds static libraries, while this project needs it as a shared one: `mud remove libusb` undoes the add
```

`mud remove <name>` takes it from this machine again (its name goes back into `from-machine` when `mud add` took it out), and the project builds as before. Move the next one instead.

**A package you install later** is not noticed by itself: after `brew install` or `apt install` of an optional library the project did not find, run `mud clean` and build again. A changed `CMAKE_PREFIX_PATH`, `PKG_CONFIG_PATH`, `CFLAGS` or `PATH` is noticed.

**4. Close the door.** Replace `"*"` with only the machine package names you still need (`from-machine = ["OpenSSL"]`), or remove `from-machine` when none remain. From then on, any package not in `[dependencies]`, `from-machine`, or the platform is an error that says how to add it.

## Isolating right away: `mud init` and `mud init --isolated`

`mud init` in a folder with `CMakeLists.txt` configures the project once as it builds today, records every machine package it used in `from-machine` / `pkg-config-from-machine` / `variables-from-machine` (plus `[cmake] toolchain` and `environment` when needed), and prints a table of where each package came from:

```mud
$ mud init
   Observing the configure of `cmakeapp` on this machine
    Creating mud.toml for `cmakeapp`
Package  From                                                                       To move it to mud
ZLIB     this machine: /Library/Developer/CommandLineTools/SDKs/MacOSX27.3.sdk/usr  mud add zlib
```

The resulting `mud.toml`:

```toml
[package]
name = "cmakeapp"
version = "0.1.0"

[cmake]
root = "CMakeLists.txt"
# What the project found on this machine at `mud init`, and takes from it still. All
# else is isolated. `mud status` lists them; `mud add <name>` moves one to mud.
from-machine = ["ZLIB"]
```

Then `mud build` isolates everything except `ZLIB` and reports `Finished dev in 0.60s, isolated but for 1`.

Run `mud init --isolated` when you want no machine packages allowed at all. It writes only `[package]` and `[cmake] root = "CMakeLists.txt"` without observing the machine:

```mud
$ mud init --isolated
    Creating mud.toml for `cmakeapp`
$ mud build
 Configuring cmakeapp v0.1.0 (dev)
error: `cmakeapp` requires the CMake package `ZLIB`, which is in the index
  help: add it with: mud add zlib, or leave it to this machine with `from-machine = ["ZLIB"]` under [cmake]
```

What `mud init` decides:

- **Packages outside the project** (`/usr`, Homebrew, `CMAKE_PREFIX_PATH`, vcpkg, Conan) go into `from-machine` (or `pkg-config-from-machine` for `pkg_check_modules` and `cmake_pkg_config()`).
- **Direct `find_library` / `find_path` / `find_file` / `find_program`** calls outside any `find_package` that find something only outside `mud`'s search go into `variables-from-machine` by their result variable.
- **Packages inside the project** (vendored code or project Find modules) stay untouched and are not listed.
- **Platform packages** (`Threads`, `OpenGL`, `Vulkan`, macOS SDK frameworks, Linux base system libraries) are always allowed and not listed.
- **`FetchContent` declarations** are handled by `mud` directly and not listed.
- **Project toolchain file** goes into `[cmake] toolchain` (from `CMakePresets.json`, `CMAKE_TOOLCHAIN_FILE`, `VCPKG_ROOT` with `vcpkg.json`, or `build/conan_toolchain.cmake`).
- **When a list is not enough** (unhashed configure downloads, `FetchContent` fallback, a declared library that the project patches, a toolchain file, compiler or search path set before `project()`, or plain CMake works only when open), `mud init` writes `from-machine = ["*"]` and a `Note` with the reason.
- **When plain CMake also fails**, `mud init` shows CMake's error and writes nothing.

`mud init` also writes `.gitignore` and `AGENTS.md` (unless already present or `--no-agents` / `MUD_NO_AGENTS` is set). It never overwrites an existing `mud.toml`.

## How commands behave with no `mud.toml`

- **Starting folder only:** without a `mud.toml`, `mud` does not walk upward looking for `CMakeLists.txt`. Run it in the folder holding the top-level `CMakeLists.txt`.
- **Nothing outside `.mud/`:** `mud` creates no `mud.toml` and no `mud.lock`, and writes `.mud/.gitignore`, keeping `git status` clean. `compile_commands.json` stays in `.mud/build/dev/` (with a `mud.toml`, it is copied to the project root).
- **Your full environment:** `PATH`, `CC`, `CXX`, `CXXFLAGS`, `CMAKE_PREFIX_PATH`, `PKG_CONFIG_PATH`, `VCPKG_ROOT`, and everything else reach configure, build, and tests. On Windows, `mud` locates Visual Studio automatically, so any terminal works.
- **Project toolchain files:** `CMAKE_TOOLCHAIN_FILE`, vcpkg's toolchain (when `VCPKG_ROOT` is set and `vcpkg.json` or a preset uses it, unless `CMakeLists.txt` chooses a vcpkg of its own), or Conan's toolchain are used automatically. Configure presets are not applied, matching plain `cmake -S . -B build`.
- **Always Ninja, always `mud`'s CMake:** `mud` configures with `-G Ninja` and `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`. Projects that require Make or Visual Studio solution generators fail as they do with `cmake -G Ninja`. Point `MUD_CMAKE` at another `cmake` if needed.
- **Build types:** `Debug` by default, `Release` with `--release`. `mud` does not override the project's C++ standard unless `mud.toml` sets `package.cpp`.
- **Downloads:** in an open build, `file(DOWNLOAD)` goes through; `mud` counts unhashed downloads in its summary line.
- **Executables and tests:** `mud run` reads CMake's File API for `EXECUTABLE` targets, skips CTest test executables unless every executable is a test, and runs the single remaining target (or `--bin <target-or-filename>`, building `EXCLUDE_FROM_ALL` targets on demand). `mud test` runs CTest in `.mud/build/<profile>/` using each test's working directory from `add_test`.
- **`build.cmake` ignored:** without a `mud.toml`, any existing `build.cmake` belongs to the project and is not included by `mud`.

## vcpkg and Conan

Projects using vcpkg manifest mode or Conan keep working while you move libraries over.

With `VCPKG_ROOT` set and a `vcpkg.json`, `mud init` writes:

```toml
[cmake]
root = "CMakeLists.txt"
toolchain = "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
from-machine = ["fmt", "nlohmann_json"]
```

`mud build` chains vcpkg's toolchain file inside its own so vcpkg installs what `vcpkg.json` lists during configure. Running `mud add fmt` moves `fmt` alone into `mud`'s store while `nlohmann_json` stays on vcpkg.

With Conan, run `conan install . --output-folder=build --build=missing -s build_type=Debug` (or `Release` for `--release`), then `mud init` finds `build/conan_toolchain.cmake`.

What your toolchain file sets wins over `mud`'s, except the compiler (which must be `mud`'s; a toolchain file setting a different compiler is an error naming the line) and search restrictions (lifted only for `from-machine`). A project with a chained toolchain file is not configured offline so vcpkg can download during configure; its `mud` dependencies still build offline.

## Vendored code

A library kept in the project tree (git submodule or copied folder) and built with `add_subdirectory` works untouched. `mud status` lists each subfolder with its own `project()` call and the matching index name if one exists. To replace one:

1. Run `mud add <package>`.
2. Replace `add_subdirectory(third_party/<lib>)` in `CMakeLists.txt` with `find_package(<Name> REQUIRED)` and link the imported target.
3. Delete the vendored folder.

## `FetchContent` declarations

When a project calls `FetchContent_Declare` followed by `FetchContent_MakeAvailable` (or uses CPM.cmake 0.40+ with CMake 3.30.3+), `mud` intercepts the declaration, builds the declared source into the store, pins it in `mud.lock` (or `.mud/mud.lock` without `mud.toml`) with `declared = true`, and answers `FetchContent_MakeAvailable` from the store — no `mud.toml` required.

In an open build (`from-machine = ["*"]` or no `mud.toml`), if a declared library fails to build or does not fit the project, `mud` falls back once to plain `FetchContent` for that project and says so (`Using FetchContent for the libraries the project declares, as CMake does: mud's copies do not fit (...)`). A project with its own toolchain file starts there. `mud clean` resets the fallback.

Precedence for a `FetchContent` declaration:

1. An entry in `[dependencies]` or `[dev-dependencies]` (by URL or declared name) wins.
2. An entry in `[overrides]` wins without making it a direct dependency.
3. If the declared URL matches an index entry, `mud` uses the declared tag/commit/archive with the index entry's build settings.
4. If the declared name matches an index entry but the URL differs, the declared source wins without index settings.
5. Otherwise, `mud` builds it as a plain CMake library from the declared source.

### Built with the project (`in-tree`)

Some declared libraries are built inside the project's own build instead of the store, while `mud` still fetches and pins the source offline (via `FETCHCONTENT_SOURCE_DIR_<NAME>`):

- The library has no `CMakeLists.txt` (for example `imgui` or `implot` fetched only for their source files).
- The store cannot hold it (it installs nothing, installs a shared library, or installs no usable CMake package).
- `mud` cannot build it on its own (for example it needs cache variables set by the project before the call, or a build tool the machine lacks).
- Your `CMakeLists.txt` modifies its targets as non-imported targets (for example `target_compile_options(gtest PRIVATE -w)`).

`mud` reports the reason once and records `in-tree = true` in `mud.lock`:

```mud
$ mud run
 Configuring fcapp v0.1.0 (dev)
       Using fclib v1.0.0, declared at CMakeLists.txt:4
    Fetching fclib v1.0.0
   Resolving fclib v1.0.0
    Building fclib v1.0.0
       Using fclib v1.0.0 in the project's build (it installs nothing)
 Configuring fcapp v0.1.0 (dev)
    Building fcapp v0.1.0 (dev)
[1/4] Building CXX object _deps/fclib-build/lib.cpp.o
[2/4] Linking CXX static library _deps/fclib-build/libfclib.a
[3/4] Building CXX object main.cpp.o
[4/4] Linking CXX executable fcapp
    Finished dev in 1.42s, isolated
     Running .mud/build/dev/fcapp
42
```

`mud status` shows `FetchContent, built with the project`, and `mud tree` marks it `(FetchContent, built with the project)`. Entries listed directly in `mud.toml` are always built in the store.

### `FetchContent_Populate` and other details

- **Variables set before `FetchContent_MakeAvailable`:** for a store-built library, variables set in your `CMakeLists.txt` before the call do not reach it; put them in `mud.toml` under `options = { ... }`.
- **`SOURCE_SUBDIR` and `PATCH_COMMAND`:** `SOURCE_SUBDIR` is honoured (a folder with no `CMakeLists.txt` fetches source only); `GIT_SUBMODULES` applies when built with the project (for store builds, set `submodules` in `mud.toml`).
- **`FetchContent_Populate(<name>)` in isolated builds:** `mud` fetches and pins the declared source and passes `FETCHCONTENT_SOURCE_DIR_<NAME>` so older projects and pre-0.40 CPM.cmake work offline (including CPM's `DOWNLOAD_ONLY` packages via `CPM_<name>_SOURCE`). `ExternalProject` stays blocked offline.
- **Cleanup:** `mud clean` keeps `.mud/mud.lock` so pinned declarations stay pinned. Removing a `FetchContent_Declare` drops its `declared = true` entry after the next completed configure.

## Downloads during an isolated configure

In an open build (`from-machine = ["*"]` or no `mud.toml`), configure downloads run normally. An isolated configure runs offline:

- **With a hash (`EXPECTED_HASH` or `EXPECTED_MD5`), into the build folder:** `mud` downloads the file once into `~/.mud/downloads/`, checks the hash, and places it where the configure asked. This makes `CPM.cmake`'s `get_cpm.cmake` work offline and reproducibly.
- **Without a hash**, or outside the build folder: `mud` stops the download. If the configure fails because of it, the error names the URL and `file:line`:

```text
error: configuring `dl` failed, and mud stopped a download it made: https://example.com/file.txt, at CMakeLists.txt:3
  help: configures run offline, and mud fetches a download itself only when the project gives its hash (EXPECTED_HASH), which this one does not: look for an option of `dl` that uses an installed copy of what it downloads, or turns that off, and set it in [cmake] options in mud.toml, and add the library it uses with mud add
```

Look for a CMake option that disables the download or uses an installed library (set it in `[cmake] options`), then `mud add` that library. Downloads the configure only probes and continues without are not blamed.

## `Missing` lines after a failed configure or build

In an open build, if CMake cannot find a required library on your machine and the index has it, `mud` suggests `mud add`:

```mud
$ mud build
 Configuring miss-open (dev) as CMake does on this machine
error: `miss-open` requires the CMake package `spdlog`, which CMake does not find on this machine
  help: install it, or take it from the index: mud add spdlog
```

In an isolated build, an optional lookup for a library that is not a dependency is answered "not found". If configure or compile/link then fails, `mud` prints `Missing` lines naming each lookup the index or a `[cmake]` line could satisfy, likely cause first:

```mud
$ mud build
 Configuring missopt v0.1.0 (dev)
...
CMake Error at CMakeLists.txt:5 (message):
  OpenSSL is needed

     Missing `OpenSSL` (find_package, optional): mud add openssl
error: configuring `missopt` failed
  help: mud answered `OpenSSL` "not found": mud add openssl
```

After a failed build (compile or link), `mud` inspects the missing headers or libraries reported by the compiler or linker and lists only the lookups whose index entries install those files (matched via `registry/installs.txt`). Nothing is added automatically.

## Old Find-module variables and target aliases

Projects written for older CMake read `${CURL_INCLUDE_DIR}` or `${ZLIB_LIBRARIES}` instead of linking targets. When `mud` answers `find_package(<Name>)` from the store, it fills any standard Find-module variables the package left unset (`_FOUND`, `_INCLUDE_DIR`, `_INCLUDE_DIRS`, `_LIBRARY`, `_LIBRARIES`, `_VERSION_STRING`, and upper-case forms) from the package's targets without overwriting variables already set.

For target names a library's own config does not export (such as `jsoncpp_lib` when the static build exports `jsoncpp_static`), index `aliases` handle them: names with `::` are defined immediately by `find_package`; plain names are resolved at the end of configure only when the project does not define a target of that name itself.

## Hand-written `[cmake]` settings and limits

When you write `mud.toml` yourself (or edit what `mud init` wrote):

- `from-machine`: CMake package names as `find_package` spells them (case-sensitive). Trailing `*` matches a prefix (`Qt6*` covers all Qt 6 modules). `"*"` alone means an open build (not isolated, full environment and network). Listing an exact package already in `[dependencies]` is an error; a pattern covering a dependency is fine (the store answers first).
- `pkg-config-from-machine`: `pkg-config` module names left to the machine (supports `*`).
- `variables-from-machine`: result variable names of direct `find_library`, `find_path`, `find_file`, or `find_program` calls outside `find_package`. After `mud add <name>` such a call finds the store's copy first; take its variables out of this list then, because `mud status` and the `Finished` line count every name in it as taken from the machine.
- `environment`: user environment variables passed through to isolated builds (for example `environment = ["XML_CATALOG_FILES"]` for `xsltproc` catalogs). Variables that affect what CMake or the compiler finds are rejected.
- `options`: CMake cache variables (`-DKEY=VALUE`) for the project's configure.
- `root`: relative path to the top-level `CMakeLists.txt` (including subfolders such as `"build/CMakeLists.txt"`).
- `conventions`: off (`false`) by default in wrapped mode so existing folders do not create duplicate targets. Set `conventions = true` or add `[lib]` / `[[bin]]` / `[[test]]` to mix `mud.toml` targets with existing CMake targets (`build.cmake` is deferred to the end of configure so it sees both).

Limits of an isolated build with a list (none of these apply in an open build):

- A listed package is searched normally, so its prefix is visible to that lookup; everything else stays isolated.
- Build tools (`bison`, `flex`, `perl`, `git`) on Linux and macOS see `/usr/bin` and `/bin` unless listed in `from-machine` or `variables-from-machine`. `pkg-config` reads only the store's `.pc` files (and the platform's on Linux); list the modules that stay on the machine in `pkg-config-from-machine`.
- A `FetchContent` store dependency builds offline and never sees the project's `from-machine` list.
- `mud init` observes only the machine it runs on; missing packages on another machine are reported when built there.

## Errors in wrapped mode

In an isolated build, `mud` checks the top-level `CMakeLists.txt` before configure and verifies `CMAKE_TOOLCHAIN_FILE` and the dependency hook right after `project()`. In an open build, only the CMake version, missing packages, and the project's own errors apply.

| Error | Exit | Meaning and fix |
|---|---|---|
| `` `CMakeLists.txt` is beside mud.toml, which has no `cmake.root` `` | `2` | Add `root = "CMakeLists.txt"` under `[cmake]`, or delete `CMakeLists.txt` for native mode. |
| `` `CMakeLists.txt` has no project() call `` | `2` | Run `mud` from the top-level folder, or add a `project()` call. |
| `` `CMakeLists.txt:<line>` sets CMAKE_TOOLCHAIN_FILE before project()... `` | `2` | Remove it or guard with `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`. Same for `the project replaced mud's toolchain file with <path>`. |
| `` `CMakeLists.txt:<line>` sets CMAKE_CXX_COMPILER before project()... `` | `2` | Remove the line (same for `C`, `OBJC`, `OBJCXX`) and choose compilers with `CC` and `CXX`. |
| `` `CMakeLists.txt:<line>` sets CMAKE_PROJECT_TOP_LEVEL_INCLUDES before project()... `` | `2` | Remove overwrites of `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_PROJECT_INCLUDE`, or `CMAKE_PROJECT_INCLUDE_BEFORE`. |
| `` `CMakeLists.txt:<line>` sets CMAKE_PREFIX_PATH before project()... `` | `2` | Remove or move after `project()` (same for `CMAKE_IGNORE_*`, `CMAKE_SYSTEM_IGNORE_*`, `CMAKE_FIND_USE_*`, `CMAKE_FIND_ROOT_PATH*`, `CMAKE_FIND_FRAMEWORK`). |
| `` `CMakeLists.txt:<line>` calls find_package() before project()... `` | `2` | Move `REQUIRED` `find_package`, `find_library`, `find_path`, `find_file`, `find_program`, or `FetchContent_*` after `project()`. Tools (`Git`, `CCache`) and optional `find_package` (with a warning) are let through. |
| `` configuring `<proj>` failed, and mud stopped a download it made: <url>, at <file>:<line> `` | `1` | Unhashed download stopped in isolated configure. Turn it off in `[cmake] options` and `mud add` the library. |
| `` `CMakeLists.txt` requires CMake <min> or newer, and mud's CMake is <version> `` | `1` | Point `MUD_CMAKE` at a newer `cmake`. |
| `` `<proj>` requires the CMake package `<Pkg>`, which CMake does not find on this machine `` | `1` | Open build: install it or run the `mud add` shown in `help`. |
| `` `<proj>` requires the CMake package `<Pkg>`, which is in the index `` | `1` | Isolated build: run `mud add <name>`, or list `<Pkg>` in `[cmake] from-machine`. |
| `` `<proj>` requires `<Pkg>`, and the index builds `<pkg>` on <os> only `` | `1` | Guard the lookup by platform (`if(WIN32)`) or turn off the feature on other systems. |
| `` `<proj>` requires the CMake package `<Pkg>`, which is neither a dependency nor in the index `` | `1` | Run `mud add <name> --git <url>`, list in `from-machine`, or disable the feature in `[cmake] options`. |
| `` `<proj>` requires `<Pkg>`, a system package that is not installed `` | `1` | Install the allowlisted platform package using the command in `help`. |
| `` `<proj>` needs `<program>`, which is not installed `` | `1` | Install the build tool using the command in `help`. |
| `` `<pkg>` is declared twice with different sources `` | `1` | Align the two `FetchContent_Declare` calls or pin the package in `mud.toml`. |
