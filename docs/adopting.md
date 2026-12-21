# Adopting mud in an existing project

You have a CMake project that builds today with libraries from your system's package manager, vcpkg, Conan, submodules and `FetchContent`. You want to build it with `mud` without moving everything at once. This page is the path: what is not moved yet keeps coming from where it came from before, by name, and every library you move to `mud` is as isolated as in a project that started with `mud`.

See also [Existing CMake projects](existing-cmake.md). The rules are in [contracts/wrapped.md](contracts/wrapped.md) ("Adoption"), [contracts/interception.md](contracts/interception.md) ("Left to the machine") and [contracts/toolchain.md](contracts/toolchain.md) ("A chained toolchain file").

## Five minutes

Take mosquitto 2.1.4, an MQTT broker. Its CMake needs OpenSSL, cJSON, argon2, SQLite, libedit and, for its tests, GTest and CUnit. On Ubuntu 24.04, install what its README lists, as you would to build it without `mud`:

```
sudo apt-get install pkgconf libssl-dev libcjson-dev libsqlite3-dev libgmock-dev xsltproc \
  docbook-xsl libedit-dev libargon2-dev libmicrohttpd-dev libcunit1-dev
git clone --depth 1 --branch v2.1.4 https://github.com/eclipse-mosquitto/mosquitto
cd mosquitto
```

**1. `mud init`.** It configures the project once, the way it builds today, and watches every `find_package` and `pkg_check_modules`. This is its output on a GitHub Actions runner (4 seconds):

```
$ mud init
   Observing the configure of `mosquitto` on this machine
    Creating mud.toml for `mosquitto`
Package      From                To move it to mud
cJSON        this machine: /usr  mud add cjson
argon2       this machine: /usr  mud add argon2
LineEditing  this machine: /usr  not in the index: mud add <name> --git <url>
Threads      the platform
OpenSSL      this machine: /usr  mud add openssl
SQLite3      this machine: /usr  mud add sqlite3
GTest        this machine: /usr  mud add googletest
CUnit        this machine: /usr  not in the index: mud add <name> --git <url>
cunit        pkg-config: /usr    not in the index: mud add <name> --git <url>
openssl      pkg-config: /usr    mud add openssl
sqlite3      pkg-config: /usr    mud add sqlite3
```

and writes `mud.toml`:

```toml
[package]
name = "mosquitto"
version = "0.1.0"

[cmake]
root = "CMakeLists.txt"
# Found on this machine by `mud init`, which builds them as before. `mud status`
# lists them; `mud add <name>` moves one to mud.
from-machine = ["CUnit", "GTest", "LineEditing", "OpenSSL", "SQLite3", "argon2", "cJSON"]
pkg-config-from-machine = ["cunit", "openssl", "sqlite3"]
```

Nothing else is added to the project but `.gitignore`.

**2. `mud build`.** It builds all 797 steps, and says once that something still comes from the machine:

```
$ mud build
 Configuring mosquitto v0.1.0 (dev)
    Building mosquitto v0.1.0 (dev)
       Using 10 packages from this machine, not isolated: see mud status
    Finished dev in 58.46s
```

**3. Move one library.** `mud add` puts it in `[dependencies]` and takes it off the list in one step; the next build takes it from mud's store, built with mud's compiler and settings, and the machine's copy is no longer visible to that lookup:

```
$ mud add cjson
      Adding cjson 1.7.19 to dependencies
    Removing cJSON from [cmake] from-machine: cjson answers it now
$ mud build
       Using 9 packages from this machine, not isolated: see mud status
    Finished dev in 58.51s
```

**4. See where everything comes from.**

```
$ mud status
Package      From                              To move it to mud
cjson        mud store 1.7.19, isolated
OpenSSL      this machine: /usr, not isolated  mud add openssl
...
```

That is the whole path: `mud init`, `mud build`, then `mud add <name>` for one library at a time, whenever you like. The end state is a `mud.toml` with an empty `from-machine` (delete the key), every library in `[dependencies]`, and a build that sees nothing of the machine but its compiler and platform.

## What `mud init` decides

- **The project's own `find_library` and `find_path`** calls that find something only outside `mud`'s search go into `variables-from-machine`, by their result variable.
- **Packages found outside the project** (`/usr`, Homebrew, a prefix on `CMAKE_PREFIX_PATH`, vcpkg's or Conan's folders) go into `from-machine`. A `pkg-config` module found by `pkg_check_modules` goes into `pkg-config-from-machine`.
- **Packages found inside the project** (a Find module of the project that finds a vendored copy) are the project's own and are not listed: `mud` lets the project's own Find module or config file answer them.
- **`FetchContent` declarations** are not listed. `mud` builds each from the declared source into its store, isolated, exactly as without adoption. `mud status` shows them.
- **Platform packages** (Threads, OpenGL, the SDK's frameworks; on Linux the base system libraries) are allowed anyway and are not listed.
- **The project's own toolchain file** goes into `toolchain`: one named by a configure preset in `CMakePresets.json`, the `CMAKE_TOOLCHAIN_FILE` environment variable, vcpkg's when the project has a `vcpkg.json` and `VCPKG_ROOT` is set, or a `conan_toolchain.cmake` under `build/`.
- **When the project does not configure.** `mud init` writes nothing. It then runs plain CMake on the same machine and says whose failure it is: the project's (something is not installed; CMake's output is shown) or `mud`'s.

Run `mud init` in the environment you build in: the same installed packages, and the same `CMAKE_PREFIX_PATH`, `VCPKG_ROOT` or `*_ROOT` variables. `mud build` reads those variables again, for the listed lookups only.

## vcpkg and Conan

A project on vcpkg's manifest mode keeps it. With `VCPKG_ROOT` set and a `vcpkg.json` in the project, `mud init` writes

```toml
[cmake]
root = "CMakeLists.txt"
toolchain = "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
from-machine = ["fmt", "nlohmann_json"]
```

and `mud build` runs vcpkg's toolchain file inside its own, so vcpkg installs what `vcpkg.json` lists during the configure, as it does without `mud`. `mud add fmt` then moves fmt alone: the store answers `find_package(fmt)` first, and `nlohmann_json` still comes from vcpkg. The same works with Conan: run `conan install . --output-folder=build --build=missing -s build_type=Debug` as before (`build_type=Release` for `mud build --release`), then `mud init` finds `build/conan_toolchain.cmake`.

What the project's toolchain file sets wins over `mud`'s, with two exceptions: the compiler, which must be `mud`'s (a file that sets another stops the configure with a message saying which line to remove), and the search restrictions, which `mud` sets after it. Packages the package manager provides reach the project only through `from-machine`. A project with a toolchain file of its own is not configured offline, because vcpkg downloads during the configure.

## Vendored code

A library the project keeps in its tree (a git submodule, a copied folder) and builds with `add_subdirectory` works untouched: it is part of the project. `mud status` lists each such folder that has its own `project()` call, with the index's name for it when the index has one. To convert one:

1. `mud add <package>`.
2. In the project's CMake, replace `add_subdirectory(third_party/<lib>)` with `find_package(<Name> REQUIRED)` and link the package's imported target (`fmt::fmt` rather than `fmt`, for example). The hook answers the lookup from the store.
3. Remove the folder (and the submodule entry).

## Hand-written entries

`from-machine` takes CMake package names as `find_package` spells them (case counts), and a name may end in `*` to stand for any ending: `Qt6*` covers `Qt6`, `Qt6Core`, `Qt6Widgets` and every other Qt 6 module. `*` alone is refused: it would turn isolation off without saying what for. A name that is also a dependency (or one of its `find` names) is an error; a pattern that covers a dependency is fine, the store answers it first.

## Limits

- A listed package is searched as without `mud`: whatever its prefix holds is visible to that lookup, and the flags it adds reach every target that links it. Isolation applies to everything else.
- A `find_library`, `find_path`, `find_file` or `find_program` call the project makes directly, outside any `find_package`, is scoped by its result variable: `mud init` lists in `variables-from-machine` each one that `mud`'s search does not find and the machine's does (endless-sky's `LIBMAD_INCLUDE_DIR`). The library such a call finds reaches the build as a bare path, so `mud add` cannot take its place until the project's CMake uses `find_package` for it.
- CMake's own `cmake_pkg_config()` command (CMake 3.31 and later, used by endless-sky) leaves no trace in the configure; `mud init` finds the modules it imports by reading the project's CMake files, and lists those this machine's pkg-config has.
- Build tools (bison, flex, perl, git) are searched with your `PATH` only when listed: `mud init` lists one when your `PATH` finds it outside `/usr/bin` and `/bin`. pkg-config itself is always `mud`'s; list modules in `pkg-config-from-machine`.
- A program the build runs gets `mud`'s clean environment, not yours, except the variables `[cmake] environment` names: `environment = ["XML_CATALOG_FILES"]` lets xsltproc find Homebrew's docbook for mosquitto's man pages. `mud init` writes that line when the variable is set; any variable that changes what CMake or the compiler finds is refused there.
- A `FetchContent` or CPM source is built by `mud` as a separate package, offline; its own `find_package` calls do not see the project's `from-machine` list, and one that downloads during its own configure (PPQSort fetches `CPM.cmake`) fails.
- `FetchContent_Populate` called directly (the old form) is not intercepted and cannot download in `mud`'s offline configure.
- The observation runs on one machine. A package another developer's machine lacks is reported when they build, with the name of the package and how to move it to `mud`.
- `mud init` does not touch an existing `mud.toml`; to observe again, move it away first.
