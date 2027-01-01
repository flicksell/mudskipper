# Wrapped mode

Status: Implemented (M2), on macOS, Linux and Windows.

Wrapped mode drives a project that has its own `CMakeLists.txt`, unchanged. The project's file stays the true root: everything in it behaves as before. `mud` adds its toolchain file, its dependency hook, and one generated file that is included right after the project's first `project()` call. A project can adopt `mud` in stages and stop at any of them:

1. No manifest: `mud build`, `run`, `test` and `clean` build the project as CMake builds it on this machine ("Open and isolated builds", below).
2. A manifest with `[cmake] root`: options and dependencies; the project's CMake is untouched.
3. Some targets in `mud.toml`, linking targets still defined in CMake, and the reverse.
4. Mostly `mud.toml`, with leftover CMake in `build.cmake`.

The step to a project with no CMake files is in [pure.md](pure.md).

Everything not stated here is as in native mode ([generated-cmake.md](generated-cmake.md), [toolchain.md](toolchain.md), [cli.md](cli.md)).

## Choosing the mode

`mud` looks for `mud.toml` from the starting folder (the current folder, or `-C`) upwards ([cli.md](cli.md), "The project's folder"). Then the first row that applies:

| Found | Mode | Project root |
|---|---|---|
| `mud.toml` with `cmake.root` | Wrapped, with a manifest | The folder of `mud.toml` |
| `mud.toml` without `cmake.root`, and a file `CMakeLists.txt` beside it | Error, exit 2 (below) | |
| `mud.toml` without `cmake.root` | Native, unchanged | The folder of `mud.toml` |
| No `mud.toml`, and a file `CMakeLists.txt` in the starting folder | Wrapped, without a manifest | The starting folder |
| Neither | The usual "no `mud.toml` found" error, exit 2 | |

- Without a manifest only the starting folder is looked at: run `mud` in the folder of the project's top-level `CMakeLists.txt`. When neither is found, the help mentions `mud init`, `mud new <name>`, and running in a folder with a `CMakeLists.txt`.
- Without a manifest, `mud init` writes a wrapped manifest (`[package]` with the name of [cli.md](cli.md), `mud init`: `--name`, else the `project()` name or the folder name, made into a valid package name when neither is one, `version = "0.1.0"` and no `cpp`, so that the project keeps its own C++ standard; `[cmake] root = "CMakeLists.txt"`) and `.gitignore`, with no starter source files. Before writing it, `mud init` observes the project's configure and adds what reproduces today's build ("Adoption" below).
- Without a manifest, `mud add` creates the same wrapped manifest, adds the dependency, and prints a `Creating` status line for `mud.toml` before `Adding`. It also moves `.mud/mud.lock` ("FetchContent declarations" below) to `mud.lock`. `remove` and `update` still need `mud.toml` and give the usual error.
- The mixed case is an error and not a silent choice, because either guess builds something other than what the user may expect. Message: `` `CMakeLists.txt` is beside mud.toml, which has no `cmake.root` ``. Help: ``add `root = "CMakeLists.txt"` under [cmake] to build it in wrapped mode, or remove CMakeLists.txt to build from mud.toml alone``.

### Without a manifest

The project behaves as a manifest with only `[package]`, `[cmake] root = "CMakeLists.txt"` and `from-machine = ["*"]` ("Open and isolated builds", below), except:

- Its name, in status lines and messages, is the project root's folder name; it has no version. The title of status lines is `<name> (<profile>)`.
- `cpp` is 20, the manifest's default, for the dependencies' profile. The project's toolchain file sets no `CMAKE_CXX_STANDARD`, as with a manifest that has no `package.cpp` (below).
- No dependencies but those its CMake declares with `FetchContent` ("FetchContent declarations" below), no targets of `mud`'s, and no `build.cmake`: a file of that name belongs to the project.
- Nothing is written outside `.mud/`, whose `.gitignore` keeps git from seeing it: `compile_commands.json` stays in `.mud/build/<profile>`.
- The project's own toolchain file is used when `mud init` would find one ("What `mud init` writes").

## Open and isolated builds

A project's own CMake is built in one of two ways:

| | Open | Isolated |
|---|---|---|
| When | No `mud.toml`, or `from-machine = ["*"]` | Any other `mud.toml` |
| What `[dependencies]` names | From the store, pinned | From the store, pinned |
| Everything else | As CMake finds it on this machine | Not found, unless the platform's, or listed in `from-machine` and its kin ("Adoption") |

The promise of an open build: **what plain CMake builds on this machine, `mud build` builds.** So `mud` withholds nothing from it:

- **Lookups.** Every `find_package`, `find_library`, `find_path`, `find_file`, `find_program` and `pkg_check_modules` is CMake's own, in the project's own scope, with every folder CMake searches by itself. The hook answers the names of `[dependencies]` and of declared libraries, and logs the rest ([interception.md](interception.md), "An open configure").
- **Environment.** The user's, whole: `PATH`, `CC`, `CXX`, `CFLAGS`, `CMAKE_PREFIX_PATH`, `PKG_CONFIG_PATH` and anything else ([toolchain.md](toolchain.md), "The environment of an open build"). No toolchain file of `mud`'s: the project's own, or none. No configure preset is applied, and the toolchain file of one counts as the project's only through a variable the user set (`$env{VCPKG_ROOT}/...`).
- **Downloads.** `file(DOWNLOAD)`, `ExternalProject`, `FetchContent_Populate`, git and any script reach the network. `mud` neither pins nor checks them.
- **`FetchContent_MakeAvailable`** (CPM.cmake too, which calls it). `mud` builds what the project declares through the store and pins it, as in an isolated build ("FetchContent declarations"), and where that does not work leaves it to `FetchContent`: when a declared library builds neither in the store nor with the project, when the first build, or a configure other than one a build has already gone through with for the same libraries and settings, fails with `mud`'s copies in it (else what was edited since is at fault), or when the project compiles with another compiler or version than `mud` builds libraries with. Then all declared libraries of that profile are `FetchContent`'s, and the configure runs again. ``Using FetchContent for the libraries the project declares, as CMake does: mud's copies do not fit (<why>)`` says so once; `state.json` remembers it, until `mud clean`. The lockfile keeps every pin it had before that build: another profile may use it, and a committed `mud.lock` is the project's. A project with its own toolchain file, whose settings the store's builds would not have, starts there.
- **Checks.** Of "Checks before configuring" only the one for a CMake older than the project's `cmake_minimum_required`, and none of "The toolchain and hook checks": a project may look for packages before `project()`, or set its own toolchain file.

What stays `mud`'s: its CMake and Ninja, the build type (`Debug`, or `Release` with `--release`), the build folder, `CMAKE_POLICY_VERSION_MINIMUM=3.5` when the user sets none, and, when the user names no compiler, the one [toolchain.md](toolchain.md) detects, which is the one CMake finds first. The generator is always Ninja: a project that only builds with Make (it calls `$(MAKE)`, or has two rules for one output) or only with Visual Studio's solutions fails with it, with `mud` as with `cmake -G Ninja`.

**One configure.** What each lookup found is read afterwards from what CMake itself records: its list of packages found, its cache, and its configure log for the `find_*` calls (CMake 4.1 and newer, which `mud`'s own is; with an older one named by `MUD_CMAKE` those calls are not listed). The commands of files that contain the word `DOWNLOAD` are traced, for the `file(DOWNLOAD)` calls that give no hash. No second configure observes anything.

**Configured again.** An edit of a CMake file configures the project again, as with plain CMake. So does a new value of a variable of the environment that says where the machine's packages are, where the build takes any from it (an open build, or one with entries in `from-machine` or its kin): `PATH`, CMake's and pkg-config's search variables, and those that end in `ROOT`, `DIR` or `_HOME`, but for `TMPDIR`, `TEMPDIR` and `ZDOTDIR`. CMake then looks again for what it had not found, and keeps what it had, as when plain CMake is run again. The variables CMake reads only for a new build folder start an open one afresh: `CC`, `CXX`, the compilers' and the linker's flags (`CFLAGS`, `CXXFLAGS`, `LDFLAGS` and their kin), the compiler launchers, `SDKROOT`, `MACOSX_DEPLOYMENT_TARGET` and `CMAKE_OSX_ARCHITECTURES`. Nothing tells `mud` that a package has been installed since, or that another variable a CMake file reads has changed: `mud clean`, or an edit of a CMake file, has CMake look again.

Most edits are noticed by Ninja, which runs the configure itself. What it found is read as after a configure of `mud`'s. `mud` configures once more itself when Ninja's configure failed, to say why as after any other ("Lookups answered not found") or to give it a download it may have (what CMake says is not shown a second time when nothing in it is new), and in an open build when a file came to contain the word `DOWNLOAD` since `mud`'s last configure, for the trace. When a file that was traced then was edited, `mud` configures in Ninja's place, before the build, so that the project is configured once.

**What it costs.** An edit is waited for many times a day, so what `mud` adds to a configure and a build does not grow with the project where that can be helped: the folders of the project are gone through once before a configure and once after it, whatever the number of lookups, the index is read once, and a build with nothing to do goes through no folder.

**What is said.** Of a project with its own CMake, `Finished` ends with which build it was, after a `Using` line for one that may take something from the machine. That line, and the warnings about packages of `[dependencies]` the project did not take, come with a configure and not again until the next one, `mud`'s or one Ninja ran (`seen` in `.mud/state.json`: the time and size of `build.ninja` and of the hook's request log); the end of `Finished` is that of the last configure every time (`machine_unused` there); `mud status` always has them:

| Build | Lines |
|---|---|
| Open, something from the machine | ``Using <N> packages from this machine: mud status lists them, mud init records them`` (with a `mud.toml`: `mud status lists them`; `it` for one), then ``Finished <profile> in <time>, not isolated`` |
| Open, with `file(DOWNLOAD)`s that have no hash | The same, with `and <N> files its configure downloads, with no hash` after `from this machine`; or that alone |
| Open, nothing | ``Using no library from this machine: to keep it so, run `mud init --isolated` `` (with a `mud.toml`: ``to keep it so, delete `from-machine = ["*"]` from mud.toml``; no such line when `FetchContent` itself fetched a declared library, which an isolated build does not let it do), then `Finished <profile> in <time>, no library from this machine` |
| Isolated, with entries in `from-machine` or its kin | ``Using <N> package(s) from this machine, not isolated: see mud status``, then `Finished <profile> in <time>, isolated but for <N>` |
| Isolated | `Finished <profile> in <time>, isolated` |

`<N>` counts packages, each once: those with a file from outside the project and outside `mud`'s store ("Where a package comes from"); not the platform's packages and tools, which an isolated build finds too.

Why an open build that took nothing has an ending of its own: `not isolated` reads as a failure to a user who has just moved the last library, and `isolated` would promise what does not hold. Such a build still had the user's environment and the network, and the next one takes a library that is installed meanwhile. `isolated` is said only of a build that cannot.

**What is reproducible.** Of an open build: what `[dependencies]` names and what `mud` builds of the project's declarations are pinned in `mud.lock` (without a manifest `.mud/mud.lock`, which is this machine's; copied to `mud.lock` and committed, it pins a clone too, as far as [lockfile.md](lockfile.md), "What an entry may do", lets it). The rest is what this machine has today, and another machine may build something else or nothing. Of an isolated build: everything but the platform, the compiler and what the `*-from-machine` keys list.

**Moving over.** The first `mud add <name>` in a project with no `mud.toml` writes one with `from-machine = ["*"]` and that library, so the project still builds, with one library from the store. Each further `mud add` moves one more; `mud status` lists what is left. Replacing `"*"` by the names that are left (or by nothing) isolates the build from everything else. `mud init` writes the names at once.

### Every lookup of a dependency reaches the store

Once a library is in `[dependencies]`, each way a project can look it up is answered with the store's copy before the machine's:

| Lookup | How |
|---|---|
| `find_package`, config or module mode, and a project's own Find module of that name | The hook answers it ([interception.md](interception.md)) |
| `pkg_check_modules`, `pkg_search_module`, `cmake_pkg_config`, a call of the `pkg-config` program | The store's `.pc` folders come first in pkg-config's search path. For a library that installs no `.pc` file `mud` makes one (below) |
| `find_library`, `find_path`, `find_file`, in the project's files or in a Find module of another name | The dependencies' folders are searched first ([interception.md](interception.md), "An open configure") |
| Nothing: `#include <foo.h>` and a library linked by its name (`foo` or `-lfoo`, which is also what `${FOO_LIBRARIES}` of `pkg_check_modules` holds) | The `include` and `lib` folders of `[dependencies]` and `[dev-dependencies]` come before the compiler's and the linker's own: after every `project()` call `mud-targets.cmake` puts them as `-isystem` at the front of `CMAKE_<LANG>_FLAGS` for C, C++, Objective-C and Objective-C++, and as `-L` at the front of `CMAKE_EXE_LINKER_FLAGS`, `CMAKE_SHARED_LINKER_FLAGS` and `CMAKE_MODULE_LINKER_FLAGS`. Not through `CFLAGS`: CMake leaves a folder that the compiler had when CMake examined it out of the targets' own include folders, which would put the machine's first. A header of the library that includes another (`<readline/rltypedefs.h>` in `readline.h`) then gets its own and not the machine's, whichever folder the project names. An isolated build has the same: its compiler and linker still search the platform, and the macOS SDK has a zlib, a sqlite3 and a curl |

A copy that the project brings along is not replaced: when it has set `<Name>_LIBRARY` or `<Name>_INCLUDE_DIR` to a target it makes, or to a folder of its own or of its build, and then looks `<Name>` up with a Find module (ITK, for the GDCM in its tree), an open build leaves the lookup to CMake. And a `find_library`, `find_path` or `find_file` call whose `HINTS` or `PATHS` name a folder of the project's own finds what is there before the store's copy: an installed `version.h` does not take the place of the project's.

**A library only the store needs.** `mud add foo` moves `foo` alone, and the store may hold a `bar` that only `foo` was built against. A `bar` the project names itself, in a link without a lookup, stays the machine's, as CMake finds it. But what `foo`'s package gives the project may name `bar` too, as `bar` or `-lbar`, and the linker would then take the machine's, or none. So in what `mud` gives the project for `foo`:

- a library named without a folder in the link interface of a target of the store's, or in `<Name>_LIBRARIES`, `<Name>_LIBRARY` and `<Name>_LIBS` of its config file, is named by its file when the entry or one it was built against has it ([interception.md](interception.md), "Libraries linked by name"). What the project's own Find module makes is left as it is;
- a `.pc` file can give a library only as `-l<name>`: that is all `${FOO_LIBRARIES}` of `pkg_check_modules` keeps of it. When a CMake file of the project mentions pkg-config, a store `.pc` file that names a library of an entry outside `[dependencies]` and `[dev-dependencies]` is copied into `.mud/pc/<profile>/`, with that library as `-lmud-<package>-<name>`: a copy of it under that name in `.mud/pc/<profile>/lib`, which the linker searches with the dependencies' folders. No library of the machine has such a name. It is a copy, which shares the blocks of the store's file where the file system can, and not a link: no link may be in `.mud/`, whoever made it ([generated-cmake.md](generated-cmake.md), "The `.mud` folder"), and what is done to a file of the project must not be done to the store's. The files `mud` makes itself (below) name them so too.

**What a static library needs.** The machine's copy of a library is mostly a shared one, with what it needs inside; the store's is static, and what it calls has to be linked too: another library of the store, `setupapi.lib` of Windows, a framework of macOS. The store's CMake target says so, and a project that links the file `find_library` gave, or whose own Find module makes a target of that file, never sees it. So `mud` adds it: a target of the project's that links the file of a store library, by its path in `target_link_libraries` or as the location of a target its Find module made, also links the store's target that has the file, for linking alone (`$<LINK_ONLY:...>`: no include folder or definition comes with it). A Find module's targets get it when the lookup ends, the project's own at the end of the configure, in open and isolated builds. The same targets get the definitions that the library's `.pc` files ask of a static library's users in `Cflags.private` (`LIBARCHIVE_STATIC`, `XML_STATIC`), without which a header made for Windows takes the functions from a DLL; so do the targets that a Find module of CMake's makes of a store library. Such a module may know nothing of what a static library needs (FindLibArchive names neither bzip2 nor lz4): its targets also link the libraries the entry was built against.

**A folder with the headers of many libraries.** Homebrew's `include`, and vcpkg's for a project or a machine, hold every library's headers. A project that gives such a folder to a target for one library (`include_directories(${OPENSSL_INCLUDE_DIR})`) would find there, before the store's, the headers of a library that has moved, and compile with one version and link another; the headers of a DLL ask for names that the store's static library does not have (`__imp_deflate`). So at the end of an open configure with dependencies `mud` looks at the include folders of each target, its own and those of what it links. That goes for the packages which a folder of the project looks up for itself too: CMake shows their targets in that folder alone, so the hook notes them when it ends. When one lies outside the project (or in a `vcpkg_installed` folder of its build) and has an entry of the same name as one in a dependency's `include`, the target gets that dependency's `include` folder first, and the other as a system folder, which the compiler searches after it. Not a target that links this machine's copy of the dependency: it needs that copy's headers, and the check below reports it. The folder is given as `<prefix>/include/.`: so written it is no sign that the project uses the library, which the headers read then tell. The same for the headers in a folder of a dependency's `include` that the target is given (`freetype2`, whose headers vcpkg has beside all others). So does a library that only a dependency was built against (the zlib of a libpng that has moved), for a target that links it.

The same folder is given for one library and used for others: dhewm3 finds OpenAL's `AL/al.h` in the folder it was given for curl. When curl has moved, a target that uses a dependency gets, as a system folder after all others, the `include` beside each library file that the project links from this machine, unless it is the project's own or also holds a C library's headers (`stdio.h`).

What no search can redirect stays the machine's: a path written out, a `find_*` call with `NO_DEFAULT_PATH`, and a bare name in a project that sets those variables anew after `project()`, or in a language it enables later. The check below reports those.

### pkg-config modules of a library that installs none

When a CMake file of the project mentions pkg-config, `mud` writes a `.pc` file for each store library of the build that installs none, into `.mud/pc/<profile>/`, which comes before the store's own `.pc` folders in the search path of open and isolated builds alike. The machine needs no pkg-config for them: where it has none, the project gets `mud`'s own ([interception.md](interception.md), "What the hook cannot see"), also in an open build that names a dependency, unless the user's `PKG_CONFIG` names one.

- **Its names.** Those the table of what entries install has for the library ([index.md](index.md)); and its name with and without `lib`, each plain and followed by `<major>`, `-<major>`, `<major>.<minor>`, `-<major>.<minor>` and `<major><minor>`: `enet` gives `enet` and `libenet`, Lua 5.4 `lua`, `lua5.4`, `lua-5.4`, `lua54` and so on. A name that a store library's own `.pc` file has is left to that.
- **Its contents.** What CMake compiles and links a program with that links the library's targets: a small project that does so is configured once with the build's compiler, and its `build.ninja` read. `Cflags` holds the include folders and definitions; `Libs` the folders and names of the library and of everything it needs, in link order. `Version` is the entry's, or 0 when it has none.
- It is made again only when a store entry, the compiler or CMake changes. For a library whose targets CMake cannot configure there is no file, and a warning says so.

### What a library's own `.pc` file calls private

A `.pc` file written for a library that can be shared puts what only the users of the static one link into `Requires.private` and `Libs.private`, which pkg-config gives only when it is asked with `--static`; projects do not ask so. The store's libraries are static: fluidsynth's `Requires.private: alsa` is what every program that links it needs. So when a CMake file of the project mentions pkg-config, a store `.pc` file with either field is copied into `.mud/pc/<profile>/` with both added to `Requires` and `Libs`, in open and isolated builds. What stays out of them:

- a module that nothing provided when the entry was built (`unresolved_requires`, [store.md](store.md)): pkg-config would then find the library no more. It stays in `Requires.private`;
- a flag that holds a `;` or a generator expression, which a library wrote there from a CMake list: no linker takes it.

A framework is one word in every `.pc` file that `mud` writes (`-Wl,-framework,Security`), also when the library's own file has it as two: a project that links `${FOO_LDFLAGS}` gives CMake a list, and it takes the second word for a library (weechat's `-lSystemConfiguration`).

The copy's folder is searched before the store's: in an isolated build too, whose `PKG_CONFIG_PATH` names the build's `.pc` folders in that order, since `FindPkgConfig` puts the folders of `CMAKE_PREFIX_PATH` before `PKG_CONFIG_LIBDIR`. The entry in the store is as the library installed it. A dependency's build that asks pkg-config reads it there, and gets what is private with `--static` only.

### Where a package comes from

The count of the `Using` line, `mud status` and the check of the dependencies all follow one rule: **the path of what was found or linked decides, not the command that found it.** A file inside a store entry of the build is the store's. One inside the project or inside the build folder of this build is the project's. Everything else is the machine's: `/usr`, Homebrew, vcpkg's and Conan's folders, wherever they are, and a build folder of another build.

- **One package, one row.** Lookups are one package when they are answered by the same store entry, when the index gives them the same package (`find_package(OpenSSL)`, module `openssl`, `OPENSSL_SSL_LIBRARY`), or else when their names are the same but for case and the endings of result variables (`FOO_LIBRARY`, `FOO_INCLUDE_DIR`). Files from two places are named in the one row.
- **What a library's own package looks up is the library's**, not the project's, and is no row and in no count: a `find_package` nested in its config file, and a pkg-config module that file, a Find module of the package or CMake's own Find module for it asks for (fluidsynth's asks for `dbus-1` and `libpipewire-0.3`, `FindSQLite3` for `sqlite3`, as a hint). FindPkgConfig's cache entries do not say who asked, so the hook notes the modules that are new when a config file of the store, or such a module, has been read, as `<prefix>=<module>=<package>` in the cache variable `MUD_LIBRARY_MODULES`, which lasts as long as those entries. A module that the project asks for too, under a prefix of its own, is the project's.
- **Did the project take it?** After every build with `[dependencies]`, `mud` looks for each in what the last configure found, in what `build.ninja` compiles and links with, and in Ninja's log of the headers read. The lookup of all dependencies that `mud` adds to the configure itself does not count. A part of a split library that the project names as a component does ([interception.md](interception.md), "A library split over several packages"): with `find_package(Qt6 COMPONENTS LinguistTools)` it uses `qttools`, though no target links it.

| Found | Said |
|---|---|
| Only files of the store entry | Nothing: it worked. `mud status`: `mud store <version>, isolated`, with `: its headers, the build links no library of it` when the entry has a library and no link of the build names one, or `: found, the build uses no header or library of it` when nothing is compiled with its headers either (a package looked up for its programs, as Qt's `qttools`) |
| None of the store entry, and the machine's | ``warning: `enet` is in mud.toml, but the project still takes it from this machine through pkg-config module `libenet` `` |
| Both | The same with `also` for `still` |
| Neither | ``warning: `enet` is in mud.toml, but nothing in the project's build uses it``. Not for `[dev-dependencies]` |

The machine's copy is recognised by what found it (a package, module or variable of that name) and by the link: a library file outside the store and the project, or a `-l<name>`, with the name of a library in the entry. The build goes on: it is a working build, with the machine's copy.

A package that stays on the machine may have been made for the machine's copy of a library that has moved: the machine's SDL2_mixer says it needs the shared SDL2, and the store's is static. CMake then refuses to link both ("The INTERFACE_SDL2_SHARED property of ... does not agree"), and the help names the package to move as well. So with one that calls functions of its own copy, as a static protobuf does of abseil, whose names hold its version: when a build fails after an add, what it says names a package of this machine, and that package's CMake files are made for the machine's copy of what was added, the help says `` `protobuf` of this machine was made for this machine's `abseil`, and may not go with mud's: mud add protobuf ``.

**A module of the project's that looks for nothing.** A lookup that a `Find<Name>.cmake` of the project answers, whose text has no `find_library`, `find_path`, `find_file`, `find_program`, pkg-config, `include` or `execute_process` call, found nothing on the machine. What it asks `find_package` or `FetchContent` for is looked up and counted under its own name (vcpkg-tool's `FindLibCURL.cmake`). A project that builds a library itself has such a module for its own `find_package(<Name>)` calls (fineftp-server). The module's own name is not counted.

### Packages that move together

Some libraries cannot move alone, and `mud add` takes along what has to move with the ones it is given, in one step. It reads the last configure of the project (`.mud/build/dev`, else `release`), so it knows only what a build has looked up; without one it adds what it is given. Two things come along:

| The last configure shows | Example | Said |
|---|---|---|
| a `find_package` of an added package with a component that is a CMake package of its own (`<Name><Component>`) of another library of the index | `Qt6` with `Svg`, which is `Qt6Svg`, of `qtsvg` | ``Adding qtsvg 6.12.0 to dependencies: the project asks `Qt6` for `Svg` `` |
| a CMake package of this machine whose name starts with that of an added one, which another library of the index has, and whose CMake files are made for this machine's copy: they link its targets (`Qt6::Core`), or set `INTERFACE_<Name>_...`, a property that all it is linked with must agree on | `SDL2_mixer`, with `INTERFACE_SDL2_SHARED`; the store's SDL2 is static, and CMake refuses the two in one program | ``Adding sdl2_mixer 2.8.2 to dependencies: this machine's `SDL2_mixer` is made for its own `SDL2` `` |

Not one that is a dependency already, nor one that the index does not build on this system. Not in a workspace. `mud remove` of the library that was asked for removes what came along too, and an error's way back (below) names that library alone. `.mud/moved.json` has the record.

Libraries that only link one another do not move together: a libpng of this machine goes on with this machine's zlib when zlib has moved.

### A version that cannot fit, at the add

`mud add <name>` with no version stops before it changes anything when the last configure shows that the library cannot serve the project: a `find_package` of the project's own that this machine answered asks for a version whose first number the index's newest does not have, and the version file of the machine's package compares that number (`PACKAGE_FIND_VERSION_MAJOR`: what CMake writes for `SameMajorVersion` and `SameMinorVersion`). SFML 3 and all it is built against took nine minutes to build before CMake refused it to a project that asks for SFML 2.

| The index | Said |
|---|---|
| has no such version | ``the project asks CMake for `SFML` 2, and the index has no version 2 of `sfml` ``; help: ``it can stay on this machine, and other libraries still move to mud; `mud add sfml@3.1.0` adds 3.1.0 all the same`` |
| has an older one that is | ``the project asks CMake for `fmt` 11, which `fmt` 12.2.1 is not``; help: `mud add fmt@11.2.0` |

When a Find module of the project's own answered the lookup, as SimpleNES' `FindSFML.cmake`, nothing says what it takes. The add goes through, with ``warning: the project asks CMake for `SFML` 2, and mud has sfml 3.1.0: whether its own FindSFML.cmake takes that shows only when all is built; `mud remove sfml` undoes the add``.

A package whose version file takes any newer version, or a Find module of CMake's, is for the build to judge.

### When a library that was moved does not fit

A project that built must not be left unable to build with no word of why. The store's copy can differ from the machine's in what it installs, where, and in being static. So **an error of a build after an add always names the way back.** Whatever failed (a dependency's build, the configure, the build), the error's help ends with one of these, after what it says otherwise:

| Known | Said |
|---|---|
| The output wants a shared library where the store has a static one (`"libusb-1.0.a" is not a .so shared library`: SDL3 loads libusb at run time; with Visual C++ also a `boost_x.lib` that the linker does not find, where the entry has `libboost_x.lib`: the names Boost's headers give the DLL and the static library) | `` this project needs `libusb` as a shared library: set `options = { BUILD_SHARED_LIBS = true }` on it in mud.toml, or `mud remove libusb` undoes the add `` |
| The same, of a library that `mud` builds only as a static one (`static_only` in its metadata, [store.md](store.md)): the option would be refused | `` this project needs `libbar` as a shared library, and mud can build it only as a static one: `mud remove libbar` undoes the add `` |
| The last build of this profile that worked did not have the library | `` the last build that worked was without `libusb`: `mud remove libusb` undoes the add `` |
| No such build is known, and the failure points at one library | `` `libusb` from mud is the likely cause: `mud remove libusb` undoes the add `` |
| No such build is known, and it points at none | `` `libusb` comes from mud, not from this machine; if that is the cause, `mud remove libusb` undoes the add ``, or the same with every library that may be meant and `mud remove <name>` |

- **Which library.** Of those in `[dependencies]` and `[dev-dependencies]`, only what was added since the last build that worked: `.mud/state.json` has the names that build had. When nothing was added since, nothing is said: the cause is elsewhere.
- **Pointing at one.** The error names the package; or the output, less its warnings and the commands it shows, names a file of its entry or one of its library files; or the compiler did not find a header that the entry has in some folder. A file of an entry it was built against points at it too.
- **What came along** with another library ("Packages that move together") goes back with it: that one is named.
- **The rest stays moved.** The way back is about the one library; the others of `[dependencies]` go on coming from the store.
- **Without a last build**, only an open build says this: one with every library from `mud` may never have built, and there is no machine to go back to.

`mud remove` then builds the project as before the add, also when the add took the library off `from-machine`: it is put back ([cli.md](cli.md), `mud remove`).

## Manifest

Two keys in `[cmake]` ([manifest.md](manifest.md)):

| Key | Type | Meaning |
|---|---|---|
| `root` | string | The project's top-level `CMakeLists.txt`, a path as every manifest path. Its folder is the CMake source folder. Its file name must be `CMakeLists.txt` |
| `conventions` | boolean, default `false` | Apply the layout conventions in wrapped mode. Only with `root` |

Errors, exit 2:

| Situation | Message |
|---|---|
| `root` whose file name is not `CMakeLists.txt` | ``mud.toml:<line>: `cmake.root` must name a file called CMakeLists.txt: `<path>` `` |
| `conventions` without `root` | ``mud.toml:<line>: `cmake.conventions` needs `cmake.root` `` |
| `root` names no file | ``the file named by `cmake.root` does not exist: `<path>` `` |

Everything else in the manifest means what it means in native mode. `[cmake].options` are passed as `-D` on the project's configure. `[dependencies]` are fetched, built and pinned as usual, and the project's own `find_package` calls for them are answered from the store by the hook, so the project's CMake needs no change and whatever it used before (a submodule, a system package) can be removed by its owner. A `FetchContent` declaration needs no line in `mud.toml` at all ("FetchContent declarations" below); a line for the same library takes its place.

### Targets

- **Without `conventions = true`, nothing is discovered**: only `[lib]`, `[[bin]]` and `[[test]]` tables make targets, so a project's existing `src/`, `include/` and `tests/` folders are never turned into targets by surprise. `[lib]` then has no default sources and no default include folder: `[lib].sources` and `[lib].include` say what it has, and a `[lib]` with neither is a header-only library with no include folder.
- **With `conventions = true`**, the layout conventions of [manifest.md](manifest.md) apply exactly as in native mode.
- A wrapped project with no targets of `mud`'s is valid: `mud.toml` then holds only options and dependencies.
- Names, kinds and what links what are the target model of [manifest.md](manifest.md): library `<pkg>` with alias `<pkg>::<pkg>`, executables `bin_<name>`, tests `test_<name>`.
- A `mud.toml` target links a target of the project's CMake, and the reverse, with `target_link_libraries`, in `build.cmake` or in the project's CMake. `mud`'s targets exist from the first `project()` call on, before the project's own; a target name that is not defined yet may be linked, because CMake resolves names at generate time. A name used by both is CMake's own error.

## Generated files

```
.mud/gen/mud-targets.cmake   always, in wrapped mode
.mud/gen/mud-deps.cmake      when the manifest has dependencies, as in native mode
.mud/toolchain/<profile>-first.cmake   in an open build with dependencies
```

There is no `.mud/gen/CMakeLists.txt`. `gen` stays a pure function; the rules for generated text in [generated-cmake.md](generated-cmake.md) (header line, no absolute paths, quoting, order) apply.

### `mud-targets.cmake`

Included through `CMAKE_PROJECT_INCLUDE`, which CMake includes at the end of every `project()` call. In an open build with dependencies that variable names `<profile>-first.cmake` instead, which the driver writes: the lines that put the dependencies' folders first in the compiler's and the linker's flags ("Where a package comes from"), which run after every `project()` call, and then the `include` of this file. They name store paths, which differ between the profiles: in a shared file they would configure the project again at every step from `dev` to `release` and back. In this file, in this order:

1. Header line.
2. A guard: `return()` unless `PROJECT_IS_TOP_LEVEL`, and `return()` when the global property `MUD_WRAPPED_INCLUDED` is set; then it is set. The rest therefore runs once, after the first `project()` call of the top-level `CMakeLists.txt`.
3. `MUD_PROJECT_DIR`, computed as in native mode.
4. The toolchain and hook checks (below).
5. `MUD_PACKAGE_NAME` and `MUD_PACKAGE_VERSION`.
6. `enable_language(CXX)` when a target of `mud`'s has a C++ source, or any source and the manifest has dependencies ([generated-cmake.md](generated-cmake.md), rule 6), `enable_language(C)` when one has a C source.
7. `include("${CMAKE_CURRENT_LIST_DIR}/mud-deps.cmake")` when the manifest has dependencies. The project has not asked for these packages, so no variable named `CMAKE_*` that they set reaches it: SDL2_mixer's config file leaves `CMAKE_FIND_PACKAGE_PREFER_CONFIG` on, and then no Find module of the project's own would run (julius'). What such a variable says of where the package's files are is not lost for the packages that need it: the folders it adds to `CMAKE_MODULE_PATH` are on the path whenever the package, or one built against it, is loaded ([interception.md](interception.md), "From the store", step 2). The project's own lookup of the package has all of its effects.
8. The targets, exactly as in native mode (library, executables, tests).
9. `enable_testing()` and the `add_test` lines, when there are tests.
10. `MUD_LIB`, `MUD_BINS`, `MUD_TESTS`, `MUD_TARGETS`.
11. When there are targets: the `[build]` settings loop of native mode, which also sets on each target, as target properties, the language standard (`CXX_STANDARD`, `CXX_STANDARD_REQUIRED ON`, `CXX_EXTENSIONS OFF`, and the `C_*` three when `package.c` is set) and the output folders of native mode (`${CMAKE_BINARY_DIR}/bin` for programs, `${CMAKE_BINARY_DIR}/lib` for libraries), so that `bin_<name>`, whose file is called `<name>`, cannot collide with a target of the project called `<name>`.
12. When the escape-hatch script exists: `cmake_language(DEFER CALL include "${MUD_PROJECT_DIR}/<script>")`, so that it runs at the end of the project's top-level `CMakeLists.txt` and sees the project's targets as well as `mud`'s.

What native mode sets for the whole project is **not** set: no `CMAKE_CXX_STANDARD`, no `CMAKE_*_OUTPUT_DIRECTORY`, no `CMAKE_CXX_SCAN_FOR_MODULES`. The project's own settings are left as they are.

The toolchain file of a wrapped project sets the `CMAKE_CXX_STANDARD` default of [toolchain.md](toolchain.md) only when the manifest names `package.cpp`. Otherwise the project compiles with the standard its own CMake asks for, or the compiler's default: a default of 20 would change how an existing project compiles (jsonnet's C++17 tests stop compiling). Dependencies are built with `package.cpp`, 20 when it is not named, as in native mode.

The variables of [generated-cmake.md](generated-cmake.md), "Variables available to `build.cmake`", are set in the top-level directory, so the project's CMake can use them after its first `project()` call too.

### The toolchain and hook checks

A project that replaces `mud`'s toolchain file or disables its dependency hook loses the compiler, the search restrictions, the ABI match, and dependency interception. The generated file checks both, in an isolated build:

1. It compares `CMAKE_TOOLCHAIN_FILE` with `${MUD_PROJECT_DIR}/.mud/toolchain/${MUD_PROFILE}.cmake` (in a build with `--toolchain` the one in `.mud/targets/<name>/`), both with symbolic links resolved.
2. It verifies that `mud`'s dependency hook ran (checking the marker the hook sets).

When either check fails it writes the error to `.mud/build/<profile>/mud-error.txt` (the message on the first line, the help on the second) and stops with `message(FATAL_ERROR)`. `mud` deletes that file before each configure and before each build (in case Ninja re-runs CMake during the build step); when a configure or build fails and the file exists, the error is that file's, exit 2. A build whose re-run of CMake rebuilt the cache around another toolchain file fails with the first error below even when it compiled (CMake can find a compiler and Ninja without `mud`'s toolchain file, as on Windows from the MSVC environment):

- toolchain replaced — message: ``the project replaced mud's toolchain file with `<path>` ``; help: ``remove the line that sets CMAKE_TOOLCHAIN_FILE, or guard it with `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`: mud's toolchain file chooses the compiler and where packages are found``
- hook disabled or replaced — message: `the project disabled or replaced mud's dependency hook`; help: `remove any line that changes CMAKE_PROJECT_TOP_LEVEL_INCLUDES before project(): mud uses it to supply dependencies`

## Checks before configuring

For an isolated build; an open one has none of them.

`mud` reads the top-level `CMakeLists.txt` before the first configure and whenever it changes. It reads commands, skipping comments, quoted and bracket arguments, and the bodies of `function` and `macro`. `block()` is unconditional and is not treated as a conditional block.

The checks exist because the hook and the toolchain file are loaded by the first `project()` call that runs: what runs before it escapes both. A `project()` call inside an `if`, `foreach` or `while` block still loads them when it runs (SkyEmu calls `project()` only in the two branches of an `if`). So **before `project()`** means: before a `project()` call outside any block, or before the end of an `if` block whose every branch, with an `else`, calls `project()` (or ends such an inner block); inside a branch, also before that branch's own `project()` call. A loop may run no times, so a `project()` call in one ends nothing outside it. Each check below fails with exit 2 unless stated, before anything is fetched or configured. `<file>` is the root's path relative to the project root (quoted in back-ticks, as [cli.md](cli.md) requires messages not to start with a capital letter).

| Check | Message | Help |
|---|---|---|
| No `project()` call in the file, outside `function` and `macro` bodies | `` `<file>` has no project() call `` | ``mud adds its targets after the first project() call of the top-level CMakeLists.txt: call project() there`` |
| Before `project()`, outside any `if`, `foreach` or `while` block: `set(CMAKE_TOOLCHAIN_FILE ...)` (or `unset` at any depth) | `` `<file>:<line>` sets CMAKE_TOOLCHAIN_FILE before project(), which would replace mud's toolchain file `` | The toolchain check's help |
| The same for a compiler variable (`CMAKE_C_COMPILER`, `CMAKE_CXX_COMPILER`, `CMAKE_OBJC_COMPILER`, `CMAKE_OBJCXX_COMPILER`) | `` `<file>:<line>` sets <variable> before project(), which would replace mud's compiler `` | ``remove the line: mud chooses the compiler, and the CC and CXX environment variables choose another`` |
| Before `project()`: `set`/`unset` of `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_PROJECT_INCLUDE` or `CMAKE_PROJECT_INCLUDE_BEFORE` | `` `<file>:<line>` sets <variable> before project(), which would disable mud's hook or target integration `` | ``remove the line: mud uses <variable> to supply dependencies and targets`` |
| Before `project()`: `set`/`unset` of a search-restriction variable (`CMAKE_IGNORE_*`, `CMAKE_SYSTEM_IGNORE_*`, `CMAKE_FIND_USE_*`, `CMAKE_FIND_ROOT_PATH*`, `CMAKE_FIND_FRAMEWORK`, `CMAKE_PREFIX_PATH`) | `` `<file>:<line>` sets <variable> before project(), which would override mud's search restrictions `` | ``remove the line, or move it after project(): mud sets search restrictions in its toolchain file`` |
| Before `project()`: `find_package`, `find_library`, `find_path`, `find_file` or `find_program`, except those below | `` `<file>:<line>` calls <command>() before project(), before mud's toolchain and hook are loaded `` | ``move the <command>() call after the first project() call``; for a `REQUIRED` `find_package`, followed by ``: there mud answers it; before it, only an optional lookup is let through, as not found`` |
| Before `project()`: `FetchContent_MakeAvailable` or `FetchContent_Populate` | `` `<file>:<line>` calls <command>() before project(), before mud's dependency hook is loaded `` | ``move the <command>() call after the first project() call`` |
| The first `cmake_minimum_required(VERSION <min>[...<max>])` asks for a `<min>` newer than `mud`'s CMake. Exit 1 | `` `<file>` requires CMake <min> or newer, and mud's CMake is <version> `` | ``set MUD_CMAKE to a newer cmake`` |

Lookups before `project()` that are let through. The reason for the check is that nothing of `mud`'s is loaded there, so no lookup can be answered from the store; these escape nothing:

- `find_package` of a name on the tool allowlist ([interception.md](interception.md), "Allowlists"; compared exactly), which is passed to CMake's own search after `project()` too: upx looks `Git` up first, OpenRCT2 `CCache`, so that `project()` can put the compiler cache in front of the compiler.
- `find_program` whose names are all compiler caches (`ccache`, `sccache`): a cache changes no output.
- Any other `find_package` without `REQUIRED` among its arguments, of a name made of letters, digits, `_`, `.`, `+` and `-` (not a variable): it is answered "not found". `mud` passes `-DCMAKE_DISABLE_FIND_PACKAGE_<Name>=ON` on the configure, so that CMake skips the lookup there, and the hook sets `CMAKE_DISABLE_FIND_PACKAGE_<Name>` to `FALSE` in the top-level directory when it loads, so that every later lookup of the name is answered as any other ([interception.md](interception.md)). The variable is tracked as a `[cmake].options` entry is, so it is unset (`-U`) once the lookup is gone; one that `[cmake].options` sets itself is left to it. Before each configure, `mud` warns, once per name: ``` `<file>:<line>` looks `<Name>` up before project(), where mud cannot answer it: there it is not found ```.

A conditional `set` of `CMAKE_TOOLCHAIN_FILE` or a compiler variable is left to the configure-time check, which sees what really happened: `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)` around it, as vcpkg users write, is fine because `mud`'s is always defined.

## Configure command

An isolated build's (an open one's is below): as in [toolchain.md](toolchain.md), "Configure command", with `[cmake].options` passed before `mud`'s own `-D` arguments (as a second defence behind manifest validation) and with these settings:

```
<cmake> -S <folder of cmake.root> -B .mud/build/<profile> -G Ninja
        -D<each [cmake].options entry>
        ... every argument of native mode (toolchain, hook, Python, CPM_USE_LOCAL_PACKAGES=ON, FETCHCONTENT_FULLY_DISCONNECTED=ON) ...
        -DCMAKE_PROJECT_INCLUDE=.mud/gen/mud-targets.cmake
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5
        --no-warn-unused-cli
```

- An open build is configured with the project's options, `mud`'s generator, Ninja and build type, the hook, the project's own toolchain file if any, and `CMAKE_PROJECT_INCLUDE` when there is a manifest; none of the rest.
- `CMAKE_POLICY_VERSION_MINIMUM` is there for the reason it is on dependency configures: many projects declare a minimum that CMake 4 has dropped. It changes nothing for a project that declares 3.5 or newer.
- Before configuring, `mud` writes an empty file `.mud/build/<profile>/.cmake/api/v1/query/client-mud/codemodel-v2`, its CMake File API query. A build directory whose reply is missing is configured again. As for every path `mud` writes in `.mud/`, a symbolic link on the way to it is an error ([generated-cmake.md](generated-cmake.md), "No links").
- A build directory configured for another source folder (switching between native and wrapped, or changing `root`) is started afresh, as after a move.
- The input hash of [generated-cmake.md](generated-cmake.md), "Regeneration", also covers the bytes of the top-level `CMakeLists.txt` (in addition to the CMake path and version and Ninja's path). Changes to the project's other CMake files are noticed by CMake itself, which re-runs its configure during the build; `mud` refreshes the root `compile_commands.json` after the build as well.
- When a project configure fails because a required `find_package` lookup was not provided, or a `FetchContent_MakeAvailable` with no declared URL that no dependency answers by name, `mud` reads the hook's request log and replaces CMake's output with a one-line error (exit 1): when the name maps to a library in the index, the error names it and gives `mud add <name>`; when it maps to nothing, the error says so and suggests `mud add <name> --git <url>`. A `FetchContent_MakeAvailable` whose declaration names a source is a dependency in its own right: "FetchContent declarations" below.

## FetchContent declarations

A `FetchContent_Declare` in the project's own CMake (the top-level `CMakeLists.txt`, what it includes and its subdirectories, or `build.cmake` in native mode) declares a dependency with its source and version. `mud` builds what it declares through the store, with every rule of [interception.md](interception.md) and [store.md](store.md), or, where the store's copy cannot stand in for the library, in the project's own build as `FetchContent` builds it ("Built with the project", below), and creates or edits no file of the project's: no `mud.toml` line is needed. A `FetchContent` request inside a dependency's own build is not the project's declaration and is answered as [interception.md](interception.md) says.

**Which package.** For a `FetchContent_MakeAvailable(<name>)` that no dependency answers, by its declared URL (`GIT_REPOSITORY`, else the first `URL`):

| The URL is | Package | Source | Settings |
|---|---|---|---|
| that of a dependency in `mud.toml` (`[dependencies]` or `[dev-dependencies]`) | That dependency: `mud.toml` wins, and the declared ref is ignored | `mud.toml`'s | `mud.toml`'s |
| that of a package in `mud.toml`'s `[overrides]`, or a declared name that `[overrides]` has | The overridden package, which the declaration makes needed: it is built, and answers the request, without becoming a dependency | The override's, else the index entry's | The override's over the index entry's |
| anything else, with a `<name>` that a dependency in `mud.toml` has (its name or a CMake package name) | That dependency, which answers the request: `mud.toml` says how the package is built | `mud.toml`'s | `mud.toml`'s |
| that of an index package | The index package | The declared repository at the declared `GIT_TAG`, or the declared archive; not the index's version | The index entry's |
| anything else, with a `<name>` that is an index package's name or one of its CMake package names | That package, in the index entry's place: the project was written against the source it declares (textadept declares `lua` from lua.org) | The declared one | None: a plain CMake library |
| anything else | `<name>` in lower case | The same | None: a plain CMake library |

So the precedence is that of every other package ([index.md](index.md), "How a manifest entry and an index entry combine"): `mud.toml` (a dependency, then an override), then the project's declaration, then the index. A `mud.toml` entry that takes the place of a declaration by name, not by URL, answers to the declared URL too, so that the request reaches it.

**A path of this machine.** `URL` may be an absolute path (`${CMAKE_SOURCE_DIR}/third_party/bar`). An archive is taken as its `file://` URL is: pinned by its SHA-256 and built through the store. A folder has nothing to pin or to fetch, so it is built with the project, from where it is and not from a copy as `FetchContent` makes one: its files are the project's own files to the build, which compiles an edited one again. Its lockfile entry names it relative to the project (`path+third_party/bar`) and has `in-tree = true`.

A declaration without a URL is no package to pin. When no dependency answers its name, an open build leaves it to `FetchContent`, whatever it says (`SOURCE_DIR` alone, `DOWNLOAD_COMMAND`); an isolated build leaves it one with a `SOURCE_DIR` inside the project, whose files are the project's own as those of an `add_subdirectory` are, and stops at any other with the error of a missing dependency ("Configure command"). Errors (exit 1), naming the file and line of the declaration: a `<name>` that is not a package name (the help gives `mud add <another name> --git <url>`); one package declared twice with different sources; a source that cannot be pinned or fetched (the help names the declaration and `mud.toml`).

**Built with the project.** A declared package (not one `mud.toml` names, by URL or by name) is built in the project's own build, as `FetchContent` builds it, from the source `mud` fetched and pinned, instead of in the store:

1. when its `URL` is a folder (above), or it has no CMake build of its own: its source has no `CMakeLists.txt` in its `subdir`, or its settings build it with a `sources` or `commands` recipe, and it is not a `mud` project. Box2D's samples declare `implot` and `imgui` and compile their files themselves. The index entry's `systems` do not apply to such a package, which the store builds nowhere: textadept compiles libtermkey's files itself on Windows, where the index builds none;
2. when the store refuses its entry for what it installs, which in the project's build does not matter: a shared library (wasm3's uvwasi, flameshot's kdsingleapplication on Windows), no CMake package or none that loads, a package without targets, or nothing at all. The status line is `Using <label> in the project's build (it installs a shared library)`;
3. when `mud` cannot build it on its own: its configure, build or install fails, or it requires a package or fetches a source that nothing answers, or a tool the machine lacks. The settings the project gives before the call do not reach a store build: flameshot's qhotkey looks up Qt 5 unless the project chose Qt 6. ``Using <label> in the project's build (mud cannot build it on its own: it requires the CMake package `Qt5`)``. What is wrong with the library itself then stops the project's build instead. Not when the failure is another package's, when the source cannot be pinned or fetched, or when a leak check refused the entry;
4. in an open build, when it requires a package that is neither in `[dependencies]` nor declared: the project takes that package from the machine, so the library must too, and `mud` builds no second copy of it (flameshot's kdsingleapplication and Qt). ``Using <label> in the project's build (it requires `qt`, which comes from this machine)``;
5. when the project's configure fails because it changes one of the targets the store's answer made as only a target it builds itself can be changed: a `PRIVATE` or `PUBLIC` setting (`target_compile_options(gtest PRIVATE ...)`: rhubarb on googletest, spdlog on `fmt` in shadPS4), a `target_link_libraries` without `INTERFACE`, or `install(TARGETS)`. `mud` reads CMake's errors (`... may only set INTERFACE properties on INTERFACE targets`, `... library can only be used with the INTERFACE keyword of target_link_libraries`, `Cannot specify ... for imported target "<target>"`, `install TARGETS given target "<target>" which does not exist`); the target is the one the error names, else the first argument of the call at the error's file and line when it is a plain word. When the answer to a declaration made that target (one of its imported targets, the short name `x` of one named `ns::x`, or one of its `aliases`), that package is built in the project's build and the project is configured again: ``Using <label> in the project's build (<file>:<line> changes its target `<target>`)``. A configure that fails so on a target of a package `mud.toml` names fails as before. This is looked for before anything else that could explain the failure (a required lookup, a stopped download, the `Missing` lines), because building the library here can make those moot, and also when Ninja runs the configure again during a build.
6. when the project uses a target the library makes only with the project's settings, so that the store's build does not have it: the index switches mimalloc's shared library off, and Serial Studio switches it on, sets options on the target `mimalloc` and links it. Of the errors CMake prints about a target that does not exist (`Cannot specify compile options for target "<target>" which is not built by this project`, `No target "<target>"`, `Objects of target "<target>" referenced but no such target exists`, `The dependency target ... does not exist`, `links to: <target> but the target was not found`, and those of `set_target_properties`, `get_target_property`, an `ALIAS` and `install(TARGETS)`), and of the plain names a configure that went through left to the linker (`-lmimalloc` in `build.ninja`), each name that a declared library's own CMake files spell out in an `add_library` or `add_executable` is such a target. ``Using <label> in the project's build (<file>:<line> uses its target `<target>`, which it has only with the project's settings)``, or `the project links its target` for a plain name.
7. when the project's build does not find a header that the library installs in another folder than its own build has it in: QSimpleUpdater's `include/QSimpleUpdater.h` is installed as `include/QSimpleUpdater/QSimpleUpdater.h`, and NotepadNext includes `QSimpleUpdater.h`. The header is one under the entry's `include` whose path ends with the name the compiler prints; the source has a file of that name, and none at the path it is installed at. ``Using <label> in the project's build (it installs `QSimpleUpdater.h` in another folder than its own build has it in)``;
8. when its declaration has a `PATCH_COMMAND` (CPM.cmake's `PATCHES` become one): the store's copy would not be the library the project asks for. ``Using <label> in the project's build (its declaration patches it: fix.patch)``, with the names of the patch files the command names, else the command.

Otherwise the store's copy stands in: it is built once per machine and shared by every project, and the leak checks hold for it. The store is tried first because what an index entry says (the options that switch a library's tests, examples, shared build or a desktop backend off) is what makes a library build in `mud`'s isolated configure, and a declared library is usually one the index has. A case of 2 to 7 costs one store build, or one configure, once: the choice is recorded in the declaration's lockfile entry (`in-tree = true`, [lockfile.md](lockfile.md)) and stands until the declaration names another source; `mud update` keeps it.

Such a package is still pinned, fetched into the store's sources and recorded in the lockfile like any declaration, but no store entry is made and nothing is installed. The hook leaves its request to `FetchContent` with `FETCHCONTENT_SOURCE_DIR_<NAME>` set to the source folder, so that nothing is downloaded, and `FetchContent` does what it does without `mud`: it populates the library, and adds it as a subdirectory when it has a `CMakeLists.txt` (with the declaration's `SOURCE_SUBDIR`, `EXCLUDE_FROM_ALL` and `SYSTEM`). The request is logged as answered from the store by that package. What that means:

- Its targets are ordinary targets of the project's build; the variables and cache entries the project sets before the call reach it; it is a shared or static library as the project builds it.
- Its own lookups are the project's: a `find_package` goes through the hook as any of the project's does (from the store for a package of the build; else "not found", with the `Missing` lines of "Lookups answered not found"), where a store build would have found its dependencies in the index by itself. Its own `FetchContent` declarations, `FetchContent_Populate` calls and downloads are the project's (`mud` reads its CMake files for them with the project's own).
- The leak checks of [interception.md](interception.md) do not run on it, as on the project's own code.
- The index entry's settings are not used (`options`, `subdir`, `targets`, `aliases`): the declaration's are. The submodules fetched are those `FetchContent` would clone: all, recursively, or those the declaration's `GIT_SUBMODULES` lists (none for `GIT_SUBMODULES ""`).
- A `PATCH_COMMAND` is run by `FetchContent` itself, as declared (with `COMMAND` between several commands, and by a shell where `FetchContent` uses one), on a copy of the source in `_deps/<name>-patched/` of the build folder, which `<name>_SOURCE_DIR` then names. The copy is made anew when the source, the command or a file the command names changed. As `mud` keeps no history of a source, the copy of one declared with `GIT_REPOSITORY` is made a repository with the source as its one commit, so that `git reset --hard` or `git am` works in it. On Windows the command finds its programs where the project's `find_program` does ([toolchain.md](toolchain.md), "Programs on Windows"). A command that fails stops the configure with its output.
- It is built in each project's build folder, once per profile, and again after `mud clean`.
- The project sees `<name>_POPULATED` true, `<name>_SOURCE_DIR` the source folder in the store (read-only) and `<name>_BINARY_DIR` `FetchContent`'s own (`${FETCHCONTENT_BASE_DIR}/<name>-build`, or the declared `BINARY_DIR`), which exists, empty for a library without a CMake build. `mud tree` marks it `(FetchContent, built with the project)` and `mud status` says `FetchContent, built with the project`.

**What the declaration says besides its source.** `SOURCE_SUBDIR` is the package's `subdir`, in place of the index entry's: the folder FetchContent adds, where the library's `CMakeLists.txt` is. One with none (`SOURCE_SUBDIR _no_build_`, the usual way to have `FetchContent_MakeAvailable` download without building: slang's Boost.Regex) makes the package one that is only populated, as above. A `SOURCE_SUBDIR` that leads outside the source is an error; one that is a variable in the project's files and not in the configure's request is not read. The index entry's `submodules` were written for the index's version: of them, a declared package gets those its commit has, and a listed path the declared commit does not have is left out (Box2D declares nativefiledialog-extended at `v1.3.0`, older than the submodule the entry lists).

**FetchContent_Populate.** A `FetchContent_Populate(<name>)` of declared content (old projects, CPM.cmake before 0.40, devilutionX's own `FetchContent_MakeAvailableExcludeFromAll`) wants the source only. Its declaration is a package of its own, `<project>-<name>` ([interception.md](interception.md), "Downloads during a configure"), whatever the table above would make of it, so that it takes the place of no package the build needs built; it is only fetched, whatever its source holds, a git repository with all its submodules, recursively, as FetchContent clones one (its `GIT_SUBMODULES` is not read; devilutionX compiles libzt's sources from its submodules), and recorded with `populate = "<name>"`; each configure of `mud`'s passes `-DFETCHCONTENT_SOURCE_DIR_<NAME>=<source folder>`, and CMake's populate takes that folder: `<name>_SOURCE_DIR` is the source folder in the store (read-only), `<name>_BINARY_DIR` the declared `BINARY_DIR` or `_deps/<name>-build`, `<name>_POPULATED` true, and what the project then does with the source (`add_subdirectory` of it, `include()` of a file of it) is its own. The hook does not see the call: `mud` finds it from CMake's trace after the configure fails, or after it succeeds with CMake's warning that the populate found no source ([interception.md](interception.md), "Downloads during a configure"), and configures again. A recorded entry is used from the first configure when a `FetchContent_Declare` of the project's files writes its source; otherwise once a configure has made it again. The entry is kept while a configure of `mud`'s passes its folder. `FetchContent_Populate(<name> URL ... )` with the source in the call and no declaration is answered only when CPM.cmake made it (a `DOWNLOAD_ONLY` package, or one for CPM's source cache), through CPM's own `CPM_<name>_SOURCE`, which each configure also gets; any other is named in the error.

**Pinning.** A `GIT_TAG` of 40 hexadecimal characters is a commit. Any other `GIT_TAG` is looked up once with `git ls-remote`, without the `origin/` of a remote-qualified branch (`origin/main`, as CMake's documentation writes one): a tag of that name, else a branch; none at all is the remote's default branch. A tag or branch is resolved to a commit when it is first pinned, and that commit is used until `mud update`, or until the declaration names another URL or `GIT_TAG`. An archive with `URL_HASH SHA256=<hash>` is pinned by that hash. Without one it is downloaded once and pinned by the SHA-256 of what was downloaded, which every later fetch is verified against. With a hash of another algorithm CMake checks (`MD5`, `SHA1`, `SHA224`, `SHA384`, `SHA512`, `SHA3_224`, `SHA3_256`, `SHA3_384`, `SHA3_512`; `URL_MD5` is `MD5`), the download is first checked against it, by CMake's `file(<algorithm>)`, and a mismatch is an error; it is then pinned by its SHA-256, and the lockfile records the declared hash (`url-hash`), so that the declaration is still the one pinned at the next configure. A `URL_HASH` of any other algorithm, or whose hash is not hexadecimal of the algorithm's length, is an error.

**Where it is recorded.** Once its package is built, a declaration is recorded in the lockfile ([lockfile.md](lockfile.md)), in an entry marked `declared = true` whose source string keeps the ref as declared (`?tag=v1.17.0`, `?branch=main`, `?rev=<commit>`). With `mud.toml` that is `mud.lock`; without one it is the `mud.lock` beside the project's `CMakeLists.txt` when the project has one, else `.mud/mud.lock`, in the same format: `mud` never makes a `mud.lock` or `mud.toml` in a project that has no manifest. The one case where a lockfile appears there is a `.mud/mud.lock` that git tracks, which is moved ([generated-cmake.md](generated-cmake.md), "The `.mud` folder"). A declared entry does not put the lockfile out of step with `mud.toml`, and `mud remove` does not touch it. After a build whose last configure, `mud`'s own or one Ninja ran during the build, went to the end, every declared entry is deleted that no `FetchContent` request of that configure was answered with, whose source URL no request it left to `FetchContent` declares, and which no `FetchContent_Declare` in the project's CMake files (every `CMakeLists.txt` and `.cmake` file outside `.mud/`, `.git/` and build folders) still names as its `GIT_REPOSITORY` or `URL`. The last test keeps the entry of a declaration that sits behind a `find_package` fallback (`find_package(GTest)`, then `FetchContent` only when it is not found): once the package is built, the store answers the `find_package` and the configure never reaches the declaration. A declaration that could not be built is not recorded. `mud clean` keeps `.mud/mud.lock`, as it keeps `mud.lock`.

**How.** The hook cannot build anything during a configure. In the project's configure only, a request with a declared URL that no entry answers, or that an entry built for another declaration of the same package, or for one without its `PATCH_COMMAND`, would answer, is logged with its URL, `GIT_TAG` and `URL_HASH` and stands in as populated by an empty folder, so that the configure goes on and logs the declarations after it in the same pass; at the end of the top-level directory the configure stops. `mud` reads the log, pins each declaration, prints one status line per package, `Using <label>, declared at <file>:<line>` (the file relative to the project root, found by reading the project's CMake files), builds it like any dependency, tells the hook about it, and configures again. The hook is told about every declaration the build has taken so far, not only those of the last configure: a project that declares from a function of its own (CPM.cmake's `CPMAddPackage`) spells no source out in its files, so the lockfile's record of such a declaration is used only once a configure has made it, in this build or, as the request log in `.mud/` says, the last one here; and a configure that stops at a later declaration has not made the earlier ones again (userver's configure reaches its declarations over several passes). A declaration the configure stops at again after it was built is an error, which says why the hook did not take it (no package of the build has its URL; the entry was built for another URL, `GIT_TAG` or hash) and, when the index has the package, ends with `mud add <name>`. When Ninja re-runs the configure during the build and it stops at a new declaration, `mud` does the same and builds again.

**What the project sees.** After `FetchContent_MakeAvailable(<name>)` of a package built with the project, what `FetchContent` gives (above). Of one from the store: the entry's targets, imported `GLOBAL`, with a short alias `x` for each `ns::x` that does not exist (`gtest`, `gtest_main` and `GTest::gtest` for googletest) and the index entry's `aliases`; `<name>_POPULATED` true, `<name>_SOURCE_DIR` the entry's source folder in the store, `<name>_BINARY_DIR` the entry's install prefix ([interception.md](interception.md), "Answering `FetchContent_MakeAvailable`").

**Known differences from FetchContent**, for a library the store answers (one built with the project has only those its list above gives).

- Variables and cache entries the project sets before the call (`set(BUILD_GMOCK OFF)`, `set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)`) do not reach the library's build, and `mud` says nothing about them unless the project's configure then fails on one of the library's targets (above): the library is built as a store entry, with the default options of [interception.md](interception.md) and the index entry's `options`. A library listed in `mud.toml` takes the `options` given there.
- `SOURCE_SUBDIR` is the package's `subdir` (above). `GIT_SUBMODULES` and the declaration's other details are not used; `submodules` in `mud.toml` is.
- The library is not built inside the project: the project links what it installs, as imported targets. One without install rules, or whose install has no CMake package `mud` can use or generate ([interception.md](interception.md), "Target discovery"), is built with the project instead (above).
- `FetchContent_Populate` of declared content is handed its source (above); `ExternalProject` is unchanged ("Offline configure and isolation").

### Offline configure and isolation

Project configures in native mode and isolated ones in wrapped mode run with the same download-blocking settings as dependency configures ([interception.md](interception.md)):

- **Protected from:** `find_package` and `FetchContent_MakeAvailable` (including CPM.cmake via `CPM_USE_LOCAL_PACKAGES=ON`) are intercepted by the dependency hook; `FetchContent_Populate` is stopped by `FETCHCONTENT_FULLY_DISCONNECTED=ON` and handed the source `mud` pinned for its declaration; `file(DOWNLOAD)`, `ExternalProject`, and network `git` clones are stopped by the offline environment (`HTTP_PROXY`, `HTTPS_PROXY`, `ALL_PROXY` and lower-case equivalents set to `http://mud-offline.invalid:99999`, `GIT_ALLOW_PROTOCOL=file`, `GIT_CEILING_DIRECTORIES=<home>`), except that a `file(DOWNLOAD)` with a hash into the build folder is fetched by `mud` and given to the configure, and a failed configure names the downloads it stopped ([interception.md](interception.md), "Downloads during a configure"); CMake search commands and the compiler are narrowed by the toolchain search restrictions and the clean build environment; and pre-`project()` static and configure-time checks block wrapped escapes before `project()`.
- **Not protected from:** the three dependency leak checks of [interception.md](interception.md) (cache check, header check, and installed-files check) do **not** run on the project itself and stay out of scope; the offline environment is not a network sandbox (a script or tool that ignores proxy and git settings and opens a socket directly is not stopped); Linux bare `find_library` / `-l` platform-root limits are the same as in [interception.md](interception.md); and vendored `add_subdirectory` sources inside the project tree are part of the project itself.

## Adoption

What is not moved to `mud` yet keeps coming from where it came from before, by name and visibly; every dependency moved to `mud` is as isolated as in any other project. A project that uses none of the keys below is built exactly as before them. The walk-through is [docs/adopting.md](../adopting.md).

### Keys

In `[cmake]`. Without `root` they are for `build.cmake` ([generated-cmake.md](generated-cmake.md), "What `build.cmake` may do"), and mean the same:

| Key | Type | Meaning |
|---|---|---|
| `from-machine` | array of strings | CMake package names whose `find_package` goes to CMake's own search on this machine, with the lookups nested in it ([interception.md](interception.md), "Left to the machine"). A name may end in `*`, standing for any ending (`Qt6*`). `"*"` alone makes the build an open one ("Open and isolated builds") |
| `pkg-config-from-machine` | array of strings | pkg-config modules the project's `pkg_check_modules` and `pkg_search_module` find on this machine, with the modules they require. A name may end in `*`; `*` alone is not accepted |
| `variables-from-machine` | array of strings | Result variables (`LIBMAD_INCLUDE_DIR`) of the project's own `find_library`, `find_path`, `find_file` and `find_program` calls outside any `find_package`: when `mud`'s search leaves one not found, it searches again as CMake does without `mud` ([interception.md](interception.md), "Left to the machine"). A name may end in `*`; `*` alone is not accepted |
| `environment` | array of strings | The user's environment variables that a program the project's build runs reads (`XML_CATALOG_FILES`, which xsltproc reads for docbook): passed, with the user's value, to the project's configure and build, not to a dependency's; a change of value configures again. A name that changes what CMake, pkg-config or the compiler finds is refused (`PATH`, `CC`, `CXX`, the `*FLAGS`, `INCLUDE`, `LIB`, `LIBPATH`, `SDKROOT`, `MACOSX_DEPLOYMENT_TARGET`, and those that start with `CMAKE_`, `PKG_CONFIG`, `MUD_`, `LD_`, `DYLD_` or end in `_ROOT`, `_DIR`, `_PATH`), with the help to leave the package that needs it to the machine. Empty by default: the build environment stays the clean one of toolchain.md |
| `toolchain` | string | The project's own toolchain file, chained from `mud`'s ([toolchain.md](toolchain.md), "A chained toolchain file"), or included in those of its libraries too when it names a target ("A toolchain file that names a target" there). Allowed without `root`: a path inside the project, an absolute path, or `$env{NAME}` followed by nothing or `/` and a path. No other `$`, no `\`, no `$<` |

Why a trailing `*` and nothing more: Qt, Boost and KDE packages come in families whose members the project's CMake names one by one, and a list of forty Qt modules helps nobody. A pattern anywhere else would make it hard to see what one entry covers. `from-machine = ["*"]` turns isolation off, and every build says so (`Finished ..., not isolated`); it is what a project with no `mud.toml` has, written down, so that adding one library changes one library. `mud init` writes the names instead.

Errors, exit 2, before anything is fetched:

| Situation | Message | Help |
|---|---|---|
| `*` alone in `pkg-config-from-machine` or `variables-from-machine` | ``mud.toml:<line>: `cmake.pkg-config-from-machine` cannot be `*` alone: that would leave every module to the machine`` | ``list the names: `mud init` writes the list of what the project finds on the machine`` |
| A name that is not a CMake package name, with an optional trailing `*` | ``mud.toml:<line>: `cmake.from-machine` has an invalid CMake package name `<name>` `` | |
| A name listed twice | ``mud.toml:<line>: `cmake.from-machine` lists `<name>` twice`` | |
| A `from-machine` entry without `*` that is, ignoring case, the name or a `find` name of an entry of `[dependencies]`, `[dev-dependencies]` or `[overrides]`, or (found when building) a `find` name the index gives a dependency | ``mud.toml:<line>: `<name>` is in both [cmake] from-machine and [<table>] (as `<dependency>`)`` | ``remove it from `from-machine`: the dependency answers it now`` |
| A `toolchain` value of another form | ``mud.toml:<line>: `cmake.toolchain` <what is wrong>: `<value>` `` | ``name the file inside the project, by an absolute path, or as `$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake` `` |
| `toolchain` names `$env{NAME}` and `NAME` is not set | ``the file named by `cmake.toolchain` names `$env{NAME}`, which is not set`` | |
| `toolchain` names no file | ``the file named by `cmake.toolchain` does not exist: `<path>` `` | |
| A package left to the machine, listed or in an open build, that it does not have, looked up `REQUIRED` | ``` `<project>` requires the CMake package `<Name>`, which CMake does not find on this machine ``` (exit 1) | ``install it, or take it from the index: mud add <package>`` (when the index has it), else ``install it, as the project's instructions say`` |

### What `mud init` writes

In a folder with a `CMakeLists.txt` and no `mud.toml`, `mud init` runs one **observing configure** of the project, into `.mud/observe`, and removes it afterwards (and `.mud/` itself when it was not there before), so that `mud init` adds only `mud.toml` and `.gitignore`:

- `Observing the configure of `<name>` on this machine` is printed first; with `-v` the command too.
- `-D <name>=<value>` ([cli.md](cli.md)) gives the project's own CMake an option, here and, as `options` under `[cmake]`, in every build.
- Every `find_package` is left to the machine (as `from-machine` would), the hook's Linux `find_library` judgement is off, pkg-config is the user's (their program, `PKG_CONFIG_PATH` and `PKG_CONFIG_LIBDIR`), and a `FetchContent` declaration that no store entry answers is fetched by `FetchContent` as without `mud` (no offline variables). CPM.cmake is not asked to look for packages on the machine first, as a build asks it to: what it downloads without `mud` it downloads here, so that a package of that name on the machine is not listed (tracy and Homebrew's zstd, whose targets have other names). The project's own toolchain file is chained when one is found: the first of a configure preset of `CMakePresets.json` that names one (`toolchainFile`, or `CMAKE_TOOLCHAIN_FILE` in `cacheVariables`; `${sourceDir}/` and `$penv{}` are understood), the `CMAKE_TOOLCHAIN_FILE` environment variable, vcpkg's (`$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake`) when there is a `vcpkg.json` and `VCPKG_ROOT` is set (not `VCPKG_INSTALLATION_ROOT`, which CI images set whether or not the project uses vcpkg; and not when the top-level `CMakeLists.txt` sets `CMAKE_TOOLCHAIN_FILE` to the `vcpkg.cmake` of a vcpkg of its own and nowhere to that of `VCPKG_ROOT`, which every Visual Studio prompt sets), and `conan_toolchain.cmake` in `build/`, `build/generators`, `build/Release/generators` or `build/Debug/generators`. A `Using the toolchain file ...` line names it.
- `from-machine` lists, sorted, each package the project's own CMake found (not a lookup nested in another, nor one of a `FetchContent` source's) that is outside the project, or inside it in a build folder (one with a `CMakeCache.txt` or `conan_toolchain.cmake`, a `vcpkg_installed` folder, `.mud/`). A package found elsewhere inside the project is the project's own: the hook lets its own Find module or config file answer it (`library`), so it is not listed. `variables-from-machine` lists each result variable of the project's own `find_library`, `find_path`, `find_file` or `find_program` (outside any `find_package`, not in CMake's own modules, not `CMAKE_*` or FindPkgConfig's `pkgcfg_lib_*`, and only names of letters, digits and `_`) that `mud`'s search left not found and the machine's search found (on Linux, the hook's judgement of `/usr` stays on for those calls, so a library it refuses there is listed). `pkg-config-from-machine` lists each module a `pkg_check_modules` or `pkg_search_module` found, and each module a `cmake_pkg_config(IMPORT|EXTRACT|POPULATE <module>)` of the project's CMake files names (read from the files, outside `.mud`, `.git` and folders with a `CMakeCache.txt`; CMake's command leaves no trace) that the user's pkg-config has. `environment` lists `XML_CATALOG_FILES` and `SGML_CATALOG_FILES` when the user has them set.
- The modules a `pkg_check_modules` or `pkg_search_module` found are read from FindPkgConfig's `<prefix>_MODULE_NAME` cache entries. A comment above them says where they came from. `toolchain` names the file found. A build tool of the tool allowlist is listed only when the user's `PATH` found it outside `/usr/bin`, `/bin`, `/usr/sbin` and `/sbin` (on Windows, only when it is a program of MSYS2 or Cygwin, whose folders the restricted search there leaves out of the user's `PATH`, [toolchain.md](toolchain.md), "Search restrictions", and never the Python interpreter `mud` chooses; never `PkgConfig`), or when the lookup asked for a component besides `Interpreter` (Python's `Development.Embed` is a library): elsewhere `mud`'s build finds the same one. Platform packages (the system allowlist) and `FetchContent` declarations are not listed: the first are allowed, the second are built by `mud` from the declared source as usual.
- With what an isolated build cannot do for the project, as far as `mud` knows, `from-machine = ["*"]` is written instead of names, after ``Note everything stays this machine's: <why>``: when an open build recorded `file(DOWNLOAD)`s without a hash, or left the declared libraries to `FetchContent`; when the checks of an isolated build would refuse it ("Checks before configuring"), or its own CMake chooses a toolchain file, also one that gives way to `mud`'s (endless-sky's vcpkg: with `mud`'s in its place the project configures as another build). To know, `mud` runs plain CMake up to the first `project()` call, when the top-level file names `CMAKE_TOOLCHAIN_FILE`; and when the observing configure fails and plain CMake's does not.
- `mud init --isolated` writes a manifest that lists nothing, and observes nothing: the build is isolated from the machine, and its errors name what it lacks.
- After the `Creating` line, a table on stdout, one row per package: `Package`, `From` (`this machine: <prefix>`, `vcpkg`, `Conan: <folder>`, `a build folder: <folder>`, `the project: <folder>`, `pkg-config: <prefix>`, `the platform`, `FetchContent: <url>`, `vendored: <folder>`, `not found here, and not required`), and `To move it to mud` (`mud add <package>` when the index has it, else `not in the index: mud add <name> --git <url>`).
- When the observing configure fails, `mud init` writes nothing, shows CMake's output from its first `CMake Error` (else its last 40 lines), and runs plain CMake (the environment of an open build, which is the user's, no hook, `mud`'s compiler and Ninja, the chained toolchain file if any) to say whose failure it is: ``` `<name>` does not configure on this machine, with mud or without ``` (help: install what it is missing, then run `mud init` again). Exit 1.

The result builds with `mud build` and nothing else, on the machine `mud init` ran on.

### Lookups answered not found

A lookup that is optional, or that is not a `find_package` at all, gets "not found" without an error; the project then may stop with a message of its own that names nothing to add. After every configure of the project `mud` gathers the lookups it answered "not found", and after an open one those CMake did not find (from CMake's records, "Open and isolated builds"; what is said is then ``CMake does not find `<name>` on this machine`` instead of ``mud answered `<name>` "not found"``, with `mud add` when the index has it, else to install it as the project's instructions say):

| Kind | From |
|---|---|
| `find_package` (optional or required) not nested in another lookup, or nested in one by a file of the project's source (its own `Find<Name>.cmake` around CMake's, as RPCS3's `FindZLIB.cmake` is; required when the lookup it is nested in, of the same name, is) | the hook's log |
| `find_library`, `find_path`, `find_file`, `find_program` of the project's own files, outside any lookup, not `CMAKE_*` or `pkgcfg_lib_*` | the hook, which defines those commands in the project's configure on every system and records each call that ends not found, with the names it looked for (`missing.txt`) |
| `pkg_check_modules`, `pkg_search_module`, `cmake_pkg_config()` | CMake's output, which `mud` keeps (`configure-output.txt` in the hook folder); a `QUIET` one prints nothing and is not seen |
| `check_include_file`, `check_include_files`, `check_include_file_cxx` of the project's own files | CMake's configure log, `CMakeFiles/CMakeConfigureLog.yaml` |
| Variables that CMake's error says are used and set to `NOTFOUND`, of a package not listed by another row: the name before the variable's ending is matched as a library's (`FREETYPE_LIBRARY`: `freetype`). A `find_package(freetype REQUIRED)` that CMake's `FindFreetype` lets through, since it says `Freetype_FOUND`, ends so (OpenRCT2) | CMake's output |

Each is matched to the index: a package name by its CMake name (`find`); a pkg-config module by the table of what versions install ([index.md](index.md), "What versions install": `ncursesw` gives `ncurses`, `libavcodec` gives `ffmpeg`), and a header or file name by its first folder, when that has a package's name (`openssl/ssl.h` gives `openssl`), else by that table's include names (its first folder, or the name itself), when one entry alone has it; otherwise a module, header or file name by itself, without its folder and extension, without a version after a `-` and a trailing `+`, and with or without `lib` (`pcre2.h` gives `pcre2`; `gtk+-3.0` gives `gtk`), and a header in a folder by that folder too. One the build already has is left out, and so is one the index does not have, unless CMake's error names it. Each is then said with what to do: ``mud add <package>``, else the [cmake] line that leaves it to the machine (`from-machine`, `pkg-config-from-machine`, `variables-from-machine`; nothing for a header). A `find_program`, and a `find_package` of a tool ([interception.md](interception.md), "Allowlists"), the index never answers: it is said with what installs the program there (on Linux and macOS with the line for a copy outside `/usr/bin` and `/bin`; on Windows, whose search reads the user's `PATH`, the install alone), and the error's help starts `` `<name>` (<kind>) found nothing `` instead of ``mud answered `<name>` "not found"`` (TDLib's `gperf`: ``sudo apt install gperf; if this machine has it outside /usr/bin and /bin, add `variables-from-machine = ["GPERF_EXECUTABLE"]` under [cmake]``). The order puts the likely cause first: those CMake's error output names (case ignored, names of three characters or more), then the required ones, then the rest; in each group those the index answers first, and otherwise in the order the configure made them (of `pkg_search_module(tinfo ncursesw)`, `ncursesw`).

- A part of a library that the store's copy lacks and another package provides ([interception.md](interception.md), "A library split over several packages") counts among them, under the name of its own package: with `qt` alone, `find_package(Qt6 REQUIRED COMPONENTS Widgets Svg)` gives ``Missing `Qt6Svg` (find_package): mud add qtsvg``, and the error's help is the same `mud add`.
- When the configure fails and nothing else explains it, `mud` shows CMake's output, then one status line per lookup, ``Missing `<name>` (<kind>[ of <first name looked for>][, optional]): <what to do>``, and the error ``configuring `<name>` failed`` with the help ``mud answered `<name>` "not found": <what to do>`` for the first (in an open build: ``CMake does not find `<name>` on this machine: <what to do>``, and only when the first is required or CMake's error names it). When something else explains the failure (a required lookup, a stopped download: [interception.md](interception.md), "Downloads during a configure"), that is the error, and the lines are still shown before it, less the lookup the error itself names (a tool by its program: `` needs `doxygen` `` names `Doxygen`). `mud build` does not run the observing configure by itself: it would write the project's files, and a configure that takes a minute twice. In an open build that worked before, or whose error points at a library that was moved to `mud`, an optional lookup is shown only when CMake's error names it: it finds nothing on this machine with or without the add (SDL's liburing, when libusb is what stopped it). An error names a lookup when its name, or a name it looked for, stands there as a word.
- When the configure passes and the build fails, `mud` reads the headers and libraries the failed commands could not find: the compiler's ``fatal error: <header>: No such file or directory`` (GCC), ``fatal error: '<header>' file not found`` (Clang) and ``Cannot open include file: '<header>'`` (MSVC), and the linker's ``cannot find -l<name>``, ``unable to find library -l<name>``, ``library '<name>' not found``, ``library not found for -l<name>`` and ``cannot open file '<name>.lib'``. The lookups of the last configure that could explain one are those whose package installs it (matched as above) or that looked for it by name; they are shown as `Missing` lines after the build's output, in the order the output names their files, and the error ``building `<name>` failed`` has the help ``mud answered `<name>` "not found": <what to do>`` for the first. A build that names no such file, or none a lookup explains, shows none (thrift's TLS sources, which need `openssl/ssl.h`, after its optional `find_package(OpenSSL)`: ``Missing `OpenSSL` (find_package, optional): mud add openssl``).
- When the build fails for a header or library of a package that was built without libraries of the platform this machine lacks ([interception.md](interception.md), "What the platform lacks"), the help adds: `` `qt` was built without what needs `xcb-cursor`, which this machine does not have: install the development packages of those it needs ``.
- When the build fails, on macOS, and the command that failed ran `/usr/bin/bison`, the help says that it is the Xcode command line tools' bison 2.3 and how to use Homebrew's instead (thrift passes bison 3's `--file-prefix-map`), after the help of the first `Missing` line when there is one.
- `mud status` lists the same lookups of the last configure, `not found: <kind>`, with what to do.
- `mud init`'s observing configure, where everything is left to the machine, lists what the machine lacks too, with `mud add` when the index has it.
- Nothing is ever added to the build by itself: turning an optional feature on changes what is built.

### Vendored code

Code the project keeps in its tree (a submodule or a copied folder built with `add_subdirectory`) is part of the project: `mud` builds it untouched, and its own `find_package` calls are the project's. `mud status` lists each folder with its own `project()` call that the File API reply names, and the index's name for it when the index has one. Moving one to `mud`: `mud add <package>`, then change the project's CMake to `find_package` it instead of `add_subdirectory` (the hook answers it from the store), and remove the folder.

### Status

What `mud build` says of it is in "Open and isolated builds". `mud status` ([cli.md](cli.md)) lists every dependency and where it comes from.

## Commands

**`mud build`** configures when needed, builds every target of the default `all`, and, with a manifest, copies `compile_commands.json` to the project root, as in native mode.

With MSVC, the runtime library the project's compile commands use (`/MD`, `/MT` and their debug variants, however the project chose it) is read from that file after each configure, and the dependencies are built for it ([toolchain.md](toolchain.md), "MSVC runtime library"). On macOS the same is done for the deployment target and the architectures ("macOS target" there).

**`mud run`** builds, then runs one executable of the project, `mud`'s or the project's own:

- The executables are read from the File API reply: every target of type `EXECUTABLE`, each with its target name and its file.
- Without `--bin`, the choice is among those whose file is not the program of a CTest test (test programs and `mud.toml` tests are not what `run` means), or among all of them when that leaves none. With one, it runs; with several, or none, it is the usual usage error of [cli.md](cli.md) (exit 2), whose help lists the target names of that choice, sorted.
- `--bin <name>` picks any executable, a test's program included, by target name, else by file name. An unknown name is the usual usage error, whose help lists every executable.
- These errors are found after building, because the targets are known only then.
- An executable the default build skipped (`EXCLUDE_FROM_ALL`) is built before it is run.
- The program runs from the user's current folder, as in native mode; `Running` names its path relative to the project root.

**`mud test`** builds, then runs CTest in the build directory as in native mode. The tests are what CTest lists: the project's and those of `mud.toml`. Names are matched exactly against them, after building; an unknown name is the usual usage error. With no tests at all it prints `Testing no tests` and exits 0. The project's tests run in the folder their `add_test` gives; `mud`'s in the project root.

**`mud tree`** works without a manifest too, showing the packages of the project's `FetchContent` declarations ([cli.md](cli.md), `mud tree`).

**`mud clean`** works without a manifest too: it empties `.mud/`, keeping `.mud/mud.lock` and `.mud/.gitignore`, and removes the root `compile_commands.json`, as in native mode.
