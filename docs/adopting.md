# Adopting mud in an existing project

You have a CMake project that builds today with libraries from your system's package manager, vcpkg, Conan, submodules and `FetchContent`. `mud build` builds it as it is. From there you move one library at a time to `mud`, and the project builds after each step.

See also [Existing CMake projects](existing-cmake.md), which says what is reproducible in each state. The rules are in [contracts/wrapped.md](contracts/wrapped.md) ("Open and isolated builds", "Adoption"), [contracts/interception.md](contracts/interception.md) ("Left to the machine") and [contracts/toolchain.md](contracts/toolchain.md) ("A chained toolchain file").

## Five minutes

The project here, `feedreader`, calls `find_package(ZLIB REQUIRED)` and `find_package(OpenSSL REQUIRED)`; both are installed on this Mac.

**1. `mud build`.** Nothing to write first. What CMake finds on the machine is used:

```
$ mud build
 Configuring feedreader (dev) as CMake does on this machine
    Building feedreader (dev)
[1/2] Building CXX object CMakeFiles/feedreader.dir/main.cpp.o
[2/2] Linking CXX executable feedreader
       Using 2 packages from this machine: mud status lists them, mud init records them
    Finished dev in 3.58s, not isolated
```

`not isolated` is exact: this build is as reproducible as plain CMake's, no more. Nothing is written outside `.mud/`.

**2. `mud status`** says what those are, and how each moves to `mud`:

```
$ mud status
Package  From                                                              To move it to mud
ZLIB     this machine: .../SDKs/MacOSX27.3.sdk/usr, not isolated           mud add zlib
OpenSSL  this machine: /opt/homebrew/Cellar/openssl@4/4.1.0, not isolated  mud add openssl
```

**3. `mud add zlib`** moves one library. It writes a `mud.toml` that names it and leaves the rest to the machine, so the project still builds:

```
$ mud add zlib
    Creating mud.toml for `feedreader`
      Adding zlib 1.4 to dependencies
$ mud build
    Fetching zlib 1.4
   Resolving zlib 1.4
    Building zlib 1.4
 Configuring feedreader v0.1.0 (dev) as CMake does on this machine
    Building feedreader v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/feedreader.dir/main.cpp.o
[2/2] Linking CXX executable feedreader
       Using 1 package from this machine: mud status lists it
    Finished dev in 4.64s, not isolated
```

```toml
[cmake]
root = "CMakeLists.txt"
# What [dependencies] does not name still comes from this machine, as CMake finds it:
# `mud status` lists it. Names in place of "*" isolate the build from all others.
from-machine = ["*"]

[dependencies]
zlib = "1.4"
```

zlib is now built from source at a pinned version into `mud`'s store, with your compiler, and the project's `find_package(ZLIB)` gets it. The project's CMake files are unchanged. `mud.toml` and `mud.lock` are to be committed.

It does not matter how the project looks the library up: `find_package`, `pkg_check_modules` and `find_library` all get the store's copy first. When a project names the machine's file in a way nothing can redirect, the build says so, and `mud status` shows it:

```
warning: `zlib` is in mud.toml, but the project still takes it from this machine through its own find of `MY_ZLIB`
```

**4. Again, for the next library,** whenever you like. `mud status` lists what is left.

**5. Close the door.** Replace `"*"` by the names that are left, `from-machine = ["OpenSSL"]`, or delete the line when none is. The build then sees nothing of the machine but what is listed, its compiler and its platform; `mud build` ends with `isolated but for 1`, or `isolated`. A library someone adds to the project's CMake later is then an error that says how to add it, instead of whatever a machine has.

## Isolating at once: `mud init`

`mud init` goes straight to step 5: it writes the names itself. Take mosquitto 2.1.4, an MQTT broker. Its CMake needs OpenSSL, cJSON, argon2, SQLite, libedit and, for its tests, GTest and CUnit. On Ubuntu 24.04, with what its README lists installed:

```
sudo apt-get install pkgconf libssl-dev libcjson-dev libsqlite3-dev libgmock-dev xsltproc \
  docbook-xsl libedit-dev libargon2-dev libmicrohttpd-dev libcunit1-dev
git clone --depth 1 --branch v2.1.4 https://github.com/eclipse-mosquitto/mosquitto
cd mosquitto
```

`mud init` configures the project once, the way it builds today, and watches every `find_package` and `pkg_check_modules`. This is its output on a GitHub Actions runner (4 seconds):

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
# What the project found on this machine at `mud init`, and takes from it still. All
# else is isolated. `mud status` lists them; `mud add <name>` moves one to mud.
from-machine = ["CUnit", "GTest", "LineEditing", "OpenSSL", "SQLite3", "argon2", "cJSON"]
pkg-config-from-machine = ["cunit", "openssl", "sqlite3"]
```

Nothing else is added to the project but `.gitignore`.

`mud build` builds all 797 steps, and says once that something still comes from the machine:

```
$ mud build
 Configuring mosquitto v0.1.0 (dev)
    Building mosquitto v0.1.0 (dev)
       Using 10 packages from this machine, not isolated: see mud status
    Finished dev in 58.46s, isolated but for 10
```

`mud add` puts a library in `[dependencies]` and takes it off the list in one step; the next build takes it from mud's store, built with mud's compiler and settings, and the machine's copy is no longer visible to that lookup:

```
$ mud add cjson
      Adding cjson 1.7.19 to dependencies
    Removing cJSON from [cmake] from-machine: cjson answers it now
$ mud build
       Using 9 packages from this machine, not isolated: see mud status
    Finished dev in 58.51s, isolated but for 9
$ mud status
Package      From                              To move it to mud
cjson        mud store 1.7.19, isolated
OpenSSL      this machine: /usr, not isolated  mud add openssl
...
```

Which to use: `mud build` and `mud add` change nothing about the libraries you have not moved, new ones included. `mud init` fixes the list of what may come from the machine today, so that nothing else slips in; a program or variable the project needs and `mud init` did not see then has to be listed by hand ("Limits"). `mud init --isolated` lists nothing: every library has to come from `mud`.

## What `mud init` decides

- **The project's own `find_library` and `find_path`** calls that find something only outside `mud`'s search go into `variables-from-machine`, by their result variable.
- **Packages found outside the project** (`/usr`, Homebrew, a prefix on `CMAKE_PREFIX_PATH`, vcpkg's or Conan's folders) go into `from-machine`. A `pkg-config` module found by `pkg_check_modules` goes into `pkg-config-from-machine`.
- **Packages found inside the project** (a Find module of the project that finds a vendored copy) are the project's own and are not listed: `mud` lets the project's own Find module or config file answer them.
- **`FetchContent` declarations** are not listed. `mud` builds each from the declared source into its store, isolated, exactly as without adoption. `mud status` shows them.
- **Platform packages** (Threads, OpenGL, the SDK's frameworks; on Linux the base system libraries) are allowed anyway and are not listed.
- **The project's own toolchain file** goes into `toolchain`: one named by a configure preset in `CMakePresets.json`, the `CMAKE_TOOLCHAIN_FILE` environment variable, vcpkg's when the project has a `vcpkg.json` and `VCPKG_ROOT` is set, or a `conan_toolchain.cmake` under `build/`.
- **When the names would not be enough.** Where the project builds here only with nothing withheld (its configure downloads files that no hash checks, `mud`'s copies of its `FetchContent` libraries do not fit it, or it configures with plain CMake and not with a list), `mud init` writes `from-machine = ["*"]` and a `Note` with the reason.
- **When the project does not configure.** `mud init` runs plain CMake on the same machine too. When that fails as well (something is not installed), it shows CMake's output and writes nothing.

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

`from-machine` takes CMake package names as `find_package` spells them (case counts), and a name may end in `*` to stand for any ending: `Qt6*` covers `Qt6`, `Qt6Core`, `Qt6Widgets` and every other Qt 6 module. `*` alone stands for everything: the build is not isolated, and gets your environment and the network as well, as with no `mud.toml`. A name that is also a dependency (or one of its `find` names) is an error; a pattern that covers a dependency is fine, the store answers it first.

## Limits

These are limits of an isolated build with a list. With `from-machine = ["*"]`, or no `mud.toml`, none of them applies: the project gets your `PATH`, environment and network, and only what `[dependencies]` names is `mud`'s.

- A listed package is searched as without `mud`: whatever its prefix holds is visible to that lookup, and the flags it adds reach every target that links it. Isolation applies to everything else.
- A `find_library`, `find_path`, `find_file` or `find_program` call the project makes directly, outside any `find_package`, is scoped by its result variable: `mud init` lists in `variables-from-machine` each one that `mud`'s search does not find and the machine's does (endless-sky's `LIBMAD_INCLUDE_DIR`). The library such a call finds reaches the build as a bare path, so `mud add` cannot take its place until the project's CMake uses `find_package` for it.
- CMake's own `cmake_pkg_config()` command (CMake 3.31 and later, used by endless-sky) leaves no trace in the configure; `mud init` finds the modules it imports by reading the project's CMake files, and lists those this machine's pkg-config has.
- Build tools (bison, flex, perl, git) are searched with your `PATH` only when listed: `mud init` lists one when your `PATH` finds it outside `/usr/bin` and `/bin`. pkg-config itself is always `mud`'s; list modules in `pkg-config-from-machine`.
- A program the build runs gets `mud`'s clean environment, not yours, except the variables `[cmake] environment` names: `environment = ["XML_CATALOG_FILES"]` lets xsltproc find Homebrew's docbook for mosquitto's man pages. `mud init` writes that line when the variable is set; any variable that changes what CMake or the compiler finds is refused there.
- A `FetchContent` or CPM source is built by `mud` as a separate package, offline; its own `find_package` calls do not see the project's `from-machine` list, and one that downloads during its own configure (PPQSort fetches `CPM.cmake`) fails.
- The observation runs on one machine. A package another developer's machine lacks is reported when they build, with the name of the package and how to move it to `mud`.
- `mud init` does not touch an existing `mud.toml`; to observe again, move it away first.
