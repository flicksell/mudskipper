# Dependency interception

Status: Implemented (M1).

Designed from the spike in [`spikes/interception/REPORT.md`](../../spikes/interception/REPORT.md), which ran an earlier draft of this contract against 35 real libraries on one macOS machine. A rule the spike ran is stated as fact. A rule it did not run says **to be proven in milestone 1**, and the last section collects those.

## Purpose

Let a CMake library work from a git URL with no recipe, by learning what it depends on from its own configure step. Every dependency lookup is answered by a package `mud` built or by an explicit decision, never by whatever is installed on the machine.

## Terms

- **Package**: a library under its `mud` name (`libpng`).
- **CMake package name**: what a `find_package` call says (`PNG`).
- **Entry**: one build of one package in the store ([store.md](store.md)).
- **Settings**: the per-package fields of [manifest.md](manifest.md) and [index.md](index.md): `options`, `targets`, `subdir`, `find`, `module-only`, `components`, `aliases`, `find-variables`, `vendor`, `cpp`.
- **Root names**: the names in `[dependencies]` of the root manifest. `[dev-dependencies]` are not root names.
- **Closure** of a package: the package, everything it was built against, and so on down.

## The hook

A CMake file, `src/intercept/mud-hook.cmake`, embedded in `mud`. `mud` writes it to `<home>/hook/mud-hook-<id>.cmake` (`<id>` is the first 16 characters of the SHA-256 of its bytes) and passes it to **every configure it runs**, for dependencies, for probes and for the project, through `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`. It registers a dependency provider for `find_package` and `FetchContent_MakeAvailable`.

- The hook file sets its own policy version, so the lookups it makes behave the same inside a library that declares an old minimum.
- The provider is a function, so that its arguments arrive exactly as written. A macro's arguments are substituted as text and read again, so a backslash in one (`PATHS $ENV{SOME_SDK}` expanding to `C:\Users\...`) starts an escape sequence, unless the calling project sets `CMP0219` (CMake 4.4), which is read where the provider is called and so is not the hook's to set. Inside the hook the arguments travel as a list of encoded items (`%`, `\`, `;`, `[`, `]` and `$` as `%XX`, the empty string as a lone `%`), and the search CMake runs gets each one back exactly, as a bracket argument of `cmake_language(EVAL CODE)`.
- `find_package` results are variables in the caller's scope, so the provider records the variables of its own scope before the lookup and, after it, copies back to the caller every variable the lookup set or changed and unsets every one it unset. A variable whose value is now its cache entry's is unset in the caller instead, so that the caller reads the cache entry as it would have. The provider's own variables (`_mud_*`, `ARGC`, `ARGV*`, `ARGN`, `CMAKE_CURRENT_FUNCTION*`) are never copied. Functions, macros and targets a Find module or config file defines are not scoped and need nothing. One difference remains: a `set(... PARENT_SCOPE)` at the top level of a Find module or config file sets the caller's scope rather than the one above it. Recording and comparing the variables costs about 8 ms per lookup in a scope of 2,000 variables.
- It needs CMake 3.28 or newer, like the generated project.

### What the hook is told

Before each configure `mud` writes, into the folder named by `-DMUD_HOOK_DIR=<folder>`:

- every package this configure may be answered from, dependencies first. For each: its CMake package names (when a `find` name differs from the package name only in case, the `find` spelling takes precedence, because CMake file names are case-sensitive on Linux); for each name the folder of its config file, if it has a usable one, and whether the name is Module-only; for a name whose package loads only with components, those components; the install prefix; `mud`'s source folder for it; the CMake package names of its closure, dependencies first; the normalised URLs that mean it, each with the tag prefix that tells it apart where index packages share it ([index.md](index.md), "Shared repositories"); the targets a project that depends on it links ("Default targets", below); its `aliases`; its `find-variables`; for a package built for a `FetchContent` declaration of the project ([wrapped.md](wrapped.md), "FetchContent declarations"), the URL, `GIT_TAG` and archive hash of that declaration, and whether it is built with the project (it has no store entry, and then no names and no prefix);
- whether this is the project's own configure, and there the CMake package names its top-level `CMakeLists.txt` looks up, optionally, before `project()` ([wrapped.md](wrapped.md), "Checks before configuring"): `mud` passes `CMAKE_DISABLE_FIND_PACKAGE_<Name>=ON` for each so that they are not found there, and the hook, which loads at that `project()`, sets each `CMAKE_DISABLE_FIND_PACKAGE_<Name>` to `FALSE` in the top-level directory, so that the rest of the configure looks them up as any other;
- the system allowlist and the tool allowlist.

The hook is not told the root names. Which optional lookups to satisfy is decided by `mud` between configures.

The hook state file is rewritten only when its content changes, so CMake does not re-run an unchanged configure because of its timestamp; any request log left by an earlier configure in that folder is removed. The files are written and read by the `intercept` module only. Their format is that module's decision; the types in `src/intercept/intercept.hpp` are the interface.

### What the hook reports

A request log in the same folder: one record per lookup, in order. **The log is rewritten after every lookup**, because a configure that teaches `mud` something usually ends in an error. The hook writes an empty log when it is loaded. Each record holds: `find_package` or `FetchContent`; the name as written; whether it was `REQUIRED`, or made required by `CMAKE_REQUIRE_FIND_PACKAGE_<Name>`, as CMake treats it (an index entry's `options` use it to make a lookup of a dependency it needs required: minizip-ng looks zlib up `QUIET`) (every `FetchContent` request is); `QUIET`; the mode (default, Config, Module); the version asked for; the required components (those after `COMPONENTS` or `REQUIRED`, one item per argument as written); for `FetchContent`, the declared URL, whether it is a git repository, the declared `GIT_TAG` (without the `origin/` of a remote-qualified branch), `URL_HASH`, `SOURCE_SUBDIR` and `GIT_SUBMODULES`, and the package that answered it from the store; the file that asked (for `FetchContent`, the `CMakeLists.txt` of the directory that asked: the provider cannot see an included file); how it was answered; whether the library saw it found; the imported targets the answer created, with those of nested lookups taken out, so that each target belongs to one lookup; and `reason`, explaining why a lookup was rejected (or empty).

## Answering `find_package(<Name> ...)`

The first row that applies:

| Case | Answer | Logged as |
|---|---|---|
| `<Name>` is a name of a known package, compared without regard to case | From the store, as described below | `store`, or `store-rejected` |
| `<Name>` is on the system allowlist, compared without regard to case | Passed to CMake's own search with `BYPASS_PROVIDER`, unconfined even when nested in a store entry. A library spells a platform package its own way when it ships its own Find module (SFML's installed config looks up `udev` as `UDev`, with its `FindUDev.cmake`); without a Find module of the caller's spelling on `CMAKE_MODULE_PATH` or in CMake's, the allowlist's spelling is searched for and its results are copied to the caller's, so a file system that ignores case does not decide the answer | `system` |
| The project's own configure only: `<Name>` matches an entry of `[cmake] from-machine`, or the lookup is nested in one that did (below, **Left to the machine**), and is not `PkgConfig` | Passed to CMake's own search, as without `mud` | `machine` |
| `<Name>` is on the tool allowlist, compared exactly | The same (`PythonInterp` runs with policy `CMP0148` set to `OLD`) | `tool` |
| The library itself answers `<Name>`: a `Find<Name>.cmake` (exact case) on `CMAKE_MODULE_PATH` inside `CMAKE_SOURCE_DIR` when not Config-only, or a matching config file in a folder inside `CMAKE_SOURCE_DIR` or `CMAKE_BINARY_DIR` (outside `CMAKE_FIND_PACKAGE_REDIRECTS_DIR`, both as given and with links resolved) named by `<Name>_DIR`, `CMAKE_PREFIX_PATH`, `PATHS` or `HINTS` when not Module-only. While a store entry's package is being loaded (below, **Nested in a store entry**), the entry's trees count as the library's too | Passed to CMake's own search with `BYPASS_PROVIDER`, adding `MODULE` for a Find module (which runs once: CMake goes on with its own search after a provider that leaves `<Name>_FOUND` not true, so the hook then puts a folder of its own first on `CMAKE_MODULE_PATH` (and `CMAKE_FIND_PACKAGE_PREFER_CONFIG` off), whose `Find<Name>.cmake` only puts both back. The lookup ends as the module left it, as without a provider: a `REQUIRED` lookup fails only when the module fails it, and is then logged found), or `CONFIG NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH PATHS <folders>` for its own config file (writing "not found" stubs if the config lookup does not find it) | `library` |
| Anything else | Not found, as described below | `not-found` |

Outside the hook, a `library` record is read as `system` when `found` is true and as `not-found` when `found` is false.

**Nested in a store entry.** A lookup made while a store entry's package is being loaded, from its config file or from a Find module or config file that loading reached, is the entry's business when the entry installed what answers it:

- a `Find<Name>.cmake` on `CMAKE_MODULE_PATH` inside the entry's prefix (drogon's `FindUUID.cmake`), searched confined to the entry's prefix and its dependencies' prefixes;
- a config file inside the entry's prefix or the prefix of a package it was built against, in a folder the lookup names as above or one of those prefixes itself, searched as CMake searches a prefix. Qt's `FindWrapZLIB.cmake` looks up `Qt6BundledZLIB`, a config package Qt installs beside it that cannot be loaded on its own (target discovery records it in `broken_configs`, so it is not one of the entry's packages). The search stays confined, `CONFIG NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH PATHS <folders>` reaches no folder outside those prefixes, and the imported targets it creates are checked as in step 7 below; a target outside them makes the lookup not found, with the reason.

Both are logged `library`. Once the entry is loaded the same names are answered as any other: a config package the probe could not load alone is never offered to a lookup of the project or a library of its own.

**From the store.** The hook:

1. looks `Threads` up once per directory before loading a store package, when `Threads` is on the system allowlist, `Threads::Threads` does not exist yet, and `C` or `CXX` is an enabled language (installed config files of static libraries such as `harfbuzz` and `lcms2` link `Threads::Threads` without calling `find_package(Threads)`);
2. loads the packages of the entry's closure, dependencies first, once per directory, asking a package that loads only with components for all of its components. Installed config files of static libraries often name targets of their dependencies without looking them up (`SDL3_image` names `SDL3::Headers`; freetype names `ZLIB::ZLIB`). Not when a Find module on the library's `CMAKE_MODULE_PATH` answers the lookup: it makes its targets from the files it finds and may define a dependency's target itself (SFML's `FindVorbis` defines `Ogg::ogg`), which a config file loaded first would already have defined. The confined search still reaches the dependencies' prefixes, and a later lookup of a dependency is answered as any other;
3. sets the entry's `find-variables`;
4. sets `<Name>_ROOT` to the entry's prefix and, when the entry has a usable config file for that name, `<Name>_DIR` to its folder, under both the caller's spelling and the entry's own spelling. `<Name>_DIR` alone is not enough: a Find module that ships with CMake ignores it;
5. confines CMake's search to the entry's prefix and its dependencies' prefixes by saving `CMAKE_FIND_ROOT_PATH`, `CMAKE_FIND_ROOT_PATH_MODE_{INCLUDE,LIBRARY,PACKAGE}` and `CMAKE_FIND_LIBRARY_SUFFIXES`, setting `CMAKE_FIND_ROOT_PATH` to those prefixes and all three modes to `ONLY`, and restoring the saved values after the lookup (and temporarily for any nested non-store lookup). With MSVC's library names (`CMAKE_STATIC_LIBRARY_SUFFIX` is `.lib`) it adds `_static.lib`, `d.lib` and `_staticd.lib` to the suffixes: a library that also builds a DLL often names its static library `<name>_static.lib`, as the DLL's import library takes `<name>.lib` (zstd), and its Debug build, which the dev profile builds on Windows, `<name>d.lib` (hiredis). The store holds one static build of each library, so a Find module's `find_library(... <name>)`, written for every system, finds it (ccache's `FindZstd` and `FindHiredis`);
6. repeats the lookup with the original arguments (with `HINTS` and `PATHS` removed, and with `NO_CMAKE_ENVIRONMENT_PATH`, `NO_SYSTEM_ENVIRONMENT_PATH`, `NO_CMAKE_PACKAGE_REGISTRY`, `NO_CMAKE_SYSTEM_PATH` and `NO_CMAKE_SYSTEM_PACKAGE_REGISTRY` added on config-only searches) and `BYPASS_PROVIDER`. The command is CMake's own: `_find_package` where the project or its toolchain file has put another in the place of `find_package` (vcpkg), which has already run by then. When the name is Module-only, `CONFIG` and `NO_MODULE` are removed from the arguments and `MODULE` is added. Because names match ignoring case while file names are case-sensitive, a Find-module search uses the entry's own spelling unless a Find module with the caller's spelling exists, copying `<lookup>_*` results back to `<Name>_*` in the caller's scope; a config-only search whose caller spelling differs from the entry's adds `NAMES <entry spelling> <caller spelling>` when neither `NAMES` nor `CONFIGS` is present;
7. checks every imported target the lookup created: every absolute path in `IMPORTED_LOCATION`, `IMPORTED_IMPLIB` (including per-configuration variants), `INTERFACE_INCLUDE_DIRECTORIES` and `INTERFACE_SYSTEM_INCLUDE_DIRECTORIES` (ignoring generator expressions) must lie under the entry's prefix or its dependencies' prefixes (as given or with symbolic links resolved). If any path lies outside them, the hook marks the lookup not found, sets `<Name>_FOUND` and `<NAME>_FOUND` to `FALSE`, records the reason (`the store's copy of <pkg> does not provide <Name>: <target> uses <path>, which is outside the store`), writes "not found" stubs, logs `store-rejected`, and refuses further lookups of that name with the same reason;
8. when the lookup is answered from the store, gives the entry's `aliases` whose target exists. An alias with `::` in its name, which is what a package's own config file would define, is defined when no target has its name, as part of what the lookup created, in the same way as the short names of `FetchContent` below but visible where the target they name is: a target the lookup loaded without `GLOBAL` is seen in its directory, and so is the alias. `find_package(PThreads4W)` gets `PThreads4W::PThreads4W`. An alias without `::` (`sodium`, `zlib`, `jsoncpp_lib`) is never defined, because the project may give a target of its own that name, before the lookup or after it (azerothcore makes `zlib` after `find_package(ZLIB)`), and a target, once made, cannot be taken back. Instead, at the end of the top-level directory, when every target of the configure exists, each link of a target the configure built (its `LINK_LIBRARIES` and `INTERFACE_LINK_LIBRARIES`, the name alone or in `$<LINK_ONLY:...>`) that names the alias is replaced by the target the alias names, when no target visible there has the name and the target named is: it is `GLOBAL`, or the link is in the directory of a lookup that loaded it or below. So `find_package(sodium)` and a link of `sodium` reach `libsodium::libsodium`, drogon's link of `jsoncpp_lib` reaches `jsoncpp_static`, and a project's own `zlib` stays its own. A name used otherwise (`if(TARGET sodium)`, `$<TARGET_FILE:sodium>`) is not given. Not for mud's own lookups, those the hook makes in step 2 and those of the `mud-deps.cmake` that loads a project's dependencies before its own CMake runs ([generated-cmake.md](generated-cmake.md)): their aliases (`zlib`, `png`) are names a project may give targets of its own, and the project's own lookup makes them where it asks. Target discovery is told the entry without its aliases, so they are never taken for targets it exports;
9. then defines a short name, as in `FetchContent` below, for each plain name that the link interface of a target the lookup created uses, that is not a target, and that is `x` of a loaded store target `ns::x` or one of the entries' `aliases`, other than the target that links the name. A library that took a store package through `FetchContent` and linked its short name installs a package that links that name. A library's own Find module answered from the store makes targets of its own, which count among the lookup's: curl's `FindZstd` makes `CURL::zstd`, which links the plain `zstd` it found, and `zstd` standing for `CURL::zstd` would be a cycle that curl's own walk of its link graph never leaves;
10. then sets the **result variables** of CMake's old Find modules that the answer left unset (below), unless a Find module of the library's own answered: that module sets what the library reads. Nor for mud's own lookups (step 8), which would set them before the project's own Find module runs: FindPNG keeps a `PNG_LIBRARY` it finds set.

**Result variables.** Many projects read the variables CMake's Find modules set rather than link targets: `${CURL_INCLUDE_DIRS}`, `${ZLIB_LIBRARIES}`, `${PNG_INCLUDE_DIR}`. An answer from a library's config file sets few of them (curl's `CURLConfig.cmake` sets `CURL_INCLUDE_DIRS` but not `CURL_INCLUDE_DIR`), and CMake's `FindCURL`, `FindTIFF` and `FindGTest` return as soon as the config file is found. After a lookup of `<Name>` answered from the store, for the caller's spelling `<Name>`, and also for `<NAME>` in upper case when CMake ships a `Find<Name>.cmake` that uses `<NAME>_INCLUDE_DIR…` or `<NAME>_LIBRARIES` (`FREETYPE_LIBRARIES` for `Freetype`, `GTEST_INCLUDE_DIRS` for `GTest`), the hook sets each of these that is not defined, as a variable or a cache entry, in the caller's scope:

| Variable | Value |
|---|---|
| `<Name>_FOUND` | `TRUE` |
| `<Name>_INCLUDE_DIRS` | the include folders of the entry's linked targets and of the targets they link, in order, without generator expressions |
| `<Name>_INCLUDE_DIR` | the first of those |
| `<Name>_LIBRARIES`, `<Name>_LIBRARY` | the entry's linked targets ("Default targets"), so that linking the variable links the targets and carries their usage requirements |
| `<Name>_VERSION_STRING`, and `<NAME>_VERSION` for the upper-case spelling | `${<Name>_VERSION}`, when the lookup set it |

A variable the package's own files set, or that was defined before the lookup, is never replaced: these are only what the answer left out. The variables a Find module of CMake's sets when it answers itself (`FindZLIB` for the Module-only `ZLIB`, `FindPNG`, `FindJPEG`, `FindOpenSSL`) are its own and stay as it set them. What the rule leaves unset is in [docs/notes/wrapped-projects.md](../notes/wrapped-projects.md), "Find-module variables"; a constant one an entry needs can be given with `find-variables`, which are set before the lookup and so never replace what the package's files set.

A `<Name>_INCLUDE_DIR(S)`, `_LIBRARY`, `_LIBRARIES`, `_LIBRARY_RELEASE` or `_LIBRARY_DEBUG` (also in upper case), cached or not, that names a file outside the entry's folders is dropped before a Find module answers from the store: vcpkg's `find_package` fills `ZLIB_INCLUDE_DIR` and `ZLIB_LIBRARY` with its own files first. In an open configure one that names the project's own copy makes the lookup the project's instead ([wrapped.md](wrapped.md), "Every lookup of a dependency reaches the store").

When the lookup does not find the package (a version or a component the store's copy does not satisfy), the hook answers "not found" as below, setting `<Name>_NOT_FOUND_MESSAGE` to ``mud: the store's copy of <pkg> does not satisfy find_package(<Name> <args>)``, and logs `store-rejected` with that reason. It never lets the built-in search go on to the machine.

**Not found.** The hook writes `<Name>Config.cmake` and `<Name>ConfigVersion.cmake` into `CMAKE_FIND_PACKAGE_REDIRECTS_DIR` and returns. The config file sets `<Name>_FOUND` to `FALSE` and `<Name>_NOT_FOUND_MESSAGE` to ``mud: package <Name> is not a dependency of this build`` (or the `store-rejected` message above); the version file accepts any version. CMake looks in that folder first in every mode and stops there, so a `REQUIRED` lookup fails with that message and an optional one goes on without the package. When the call has `NAMES a b`, one pair of files is written per name; when it has `CONFIGS`, files are written for those config file names.

A `<Name>_DIR` left in the cache by an earlier lookup (one nested in a lookup left to the machine, say) is pointed at the redirects folder, and a `<Name>_FOUND` left true in the caller's scope is set to `FALSE`: CMake reads both before the redirects folder, and would take either for the answer.

`CMAKE_DISABLE_FIND_PACKAGE_<Name>` must not be used. Set inside a provider it has no effect on the lookup in progress, which then finds the machine's copy.

CMake empties the redirects folder at the start of every configure, so no stub outlives the configure that wrote it.

Before it answers a name from the store or the machine, the hook removes from that folder what would end the search there: its own stubs of an earlier refusal of the name, and `<name in lower case>-config.cmake` with its version file, which CPM.cmake writes before it fetches a package (and FetchContent for `OVERRIDE_FIND_PACKAGE`), naming the subdirectory it is about to add. The hook's answer takes that subdirectory's place, and the file defines no target: left there, userver's CPM declaration of re2, answered from the store, made no `re2::re2`.

**What the library sees found.** A lookup counts as found, as with CMake, when `<Name>_FOUND` or `<NAME>_FOUND` is true. The hook sets `<Name>_FOUND` to true afterwards only when the lookup left it undefined (a Find module that sets `<NAME>_FOUND` alone). One the lookup set false stays false, as CMake leaves it: userver's `Findre2.cmake` has `find_package_handle_standard_args` set both, then turns `re2_FOUND` off when the version is too old, and goes on to its own copy when it reads it off.

### Left to the machine

Adoption ([manifest.md](manifest.md), `[cmake] from-machine`; [docs/adopting.md](../adopting.md)): a project that does not take every package from `mud` yet names the CMake packages that still come from the machine. The hook is told the list (`MUD_MACHINE`), the user's values of the environment variables such lookups read (`MUD_MACHINE_ENV`, `MUD_MACHINE_ENV_VALUE_<name>`), and the machine's `pkg-config` (`MUD_MACHINE_PKG_CONFIG`). A dependency's configure is never told any of it.

- **Which lookups.** A `find_package(<Name>)` of the project whose `<Name>` matches an entry exactly (case counts) or, for an entry that ends in `*`, begins with what comes before the `*`. A store answer comes first: a name a dependency answers is never left to the machine, so a pattern may cover one. A lookup nested in one left to the machine (a config file's `find_dependency`, a Find module's own `find_package`) is left to the machine too, unless a store entry answers it; the innermost enclosing lookup that is the store's or the machine's decides.
- **What the lookup sees.** For the lookup and everything nested in it, the search restrictions of [toolchain.md](toolchain.md) are lifted (`CMAKE_IGNORE_PREFIX_PATH`, `CMAKE_IGNORE_PATH`, `CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH`, `CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH` and both package registries are unset), the user's environment is put back (`PATH`, `CMAKE_PREFIX_PATH`, `CMAKE_FRAMEWORK_PATH`, `CMAKE_APPBUNDLE_PATH`, `CMAKE_INCLUDE_PATH`, `CMAKE_LIBRARY_PATH`, `CMAKE_PROGRAM_PATH`, `PKG_CONFIG`, `PKG_CONFIG_PATH`, `PKG_CONFIG_LIBDIR`, `PKG_CONFIG_SYSROOT_DIR`, and every variable whose name ends in `ROOT`, `DIR` or `_HOME`, not `MUD_*`; a variable the user does not have is unset), `PKG_CONFIG_EXECUTABLE` names the machine's `pkg-config`, and on Linux `find_library`, `find_path` and `find_file` do not judge what they find. Everything is restored when the lookup returns, so the next lookup of the project is as isolated as before.
- **The answer.** The lookup ends as CMake's own search leaves it. A build tool on the tool allowlist that is listed is searched this way too, so a listed `BISON` is the one on the user's `PATH`; `PkgConfig` never is (its program is `mud`'s; `pkg-config-from-machine` lists modules). When a Find module did the search and left `<Name>_FOUND` not true, a module of the hook's that only puts `CMAKE_MODULE_PATH` back ends CMake's own search, as for `library` above, so the lookup ends as the module left it: a module that sets no `<Name>_FOUND` at all (weechat's `FindGettext.cmake`) counts as found, as without `mud`. Otherwise, when it is not found, the hook writes "not found" stubs whose message is ``mud: package <Name> is in [cmake] from-machine, and CMake's search did not find it on this machine``. The log records `machine`, whether it was found and, when found, `where`: the package's `<Name>_DIR`, else the first file or folder of its imported targets or result variables.
- **pkg-config.** `[cmake] pkg-config-from-machine` names pkg-config modules (the same `*` rule). Before the configure `mud` copies the machine's `.pc` file of each into `.mud/machine-pc`, with those they require (in `Requires` and `Requires.private`, a line ending in `\` continued on the next), transitively, from the folders the user's pkg-config searches (`PKG_CONFIG_PATH`, then `PKG_CONFIG_LIBDIR` or the default path of the `pkg-config` on the user's `PATH`); `${pcfiledir}` in a copy becomes the original's folder. That folder goes last on `PKG_CONFIG_LIBDIR`, after the store's. On Linux the `-l` names and the first folder below an include folder of their `-I` count as the platform's for the hook's `find_library` and `find_path` judgement.
- **The project's own finds.** `[cmake] variables-from-machine` (`MUD_MACHINE_VARIABLES`) names result variables of `find_library`, `find_path`, `find_file` and `find_program`. While it is not empty the hook defines those commands (on Linux it already defines the first three, to judge what they find under `/usr`). A call made outside any lookup, from a file that is not one of CMake's own modules, for a variable that does not start with `CMAKE_` or `pkgcfg_lib_` (FindPkgConfig's own, for the modules of `pkg-config-from-machine`), runs as before: restricted, and judged on Linux. When that leaves a listed variable not found, it runs again with the search restrictions unset in that command's scope only, the user's environment in place (as above) and no judgement. In mud init's observing configure every variable is listed, and each found only by the second search is recorded with what it found (`machine-variables.txt` in the hook folder).
- **What this cannot scope.** A `find_library`, `find_path` or `find_program` call of the project outside any `find_package` whose variable is not listed stays under the search restrictions; so does a `pkg_check_modules` for a module not on the list, and CMake's own `cmake_pkg_config()`, which `mud init` does not see. The flags a package left to the machine adds (its include folders, its libraries) reach every target that links it, as without `mud`; its headers may name other headers of the same prefix. A lookup that a listed package answers from a prefix also holding other libraries makes those visible to that lookup only.

### An open configure

An open build of a project ([wrapped.md](wrapped.md), "Open and isolated builds") is configured with the same hook, told `MUD_OPEN`:

- A `find_package` whose name no known package has, and that is not nested in a store entry's loading, is written to the request log as `machine` and the provider returns at once. CMake then makes its own search in the caller's scope, as with no provider: nothing is copied between scopes, no stub is written, and arguments are not read again.
- A name the store holds (a dependency's, or a declared library's) is answered as in any configure.
- `<Name>_ROOT` and the search variables are not changed, and nothing is judged.
- Without a dependency the `find_*` commands are not replaced. With one, `find_library`, `find_path` and `find_file` first search `lib` or `include` of the store entries the build has (`MUD_STORE_PREFIXES`) for the call's names, with its `PATH_SUFFIXES`, and only then run as written. `CMAKE_PREFIX_PATH` names the entries too, but CMake looks for the first of several `NAMES` everywhere before the second, and a project may set that variable itself. A call with `NO_DEFAULT_PATH` names the only folders it wants and runs as written alone, as do those for CMake's own `CMAKE_*` variables; `find_program` is never replaced.
- The provider cannot see what CMake's search found, so the hook writes `found.txt` when a lookup or the configure ends: the global property `PACKAGES_FOUND`, and a last line `.` when the top-level `CMakeLists.txt` has come to its end. From it, `CMakeCache.txt` (`<Name>_DIR`, `FIND_PACKAGE_MESSAGE_DETAILS_<Name>`) and the `find-v1` events of `CMakeConfigureLog.yaml` `mud` completes the log: whether each lookup found its package, and where. A required lookup that no error of CMake's names counts as found, though it is on no list: a module may never set `<Name>_FOUND` (FreeRDP's `Findlibusb-1.0.cmake`), and CMake goes on after it.
- CMake takes a `<Name>_FOUND` that is `TRUE`, `ON`, `YES`, `Y` or `1` for the provider's answer and does not search. When an earlier lookup left one, the hook gives the caller's variable the value `found before`: CMake searches again, and `if(<Name>_FOUND)` is still true for a module that returns early on it or keeps it in the cache. A module that does not touch the variable on the second lookup leaves the package on `PACKAGES_NOT_FOUND`, which `feature_summary` prints; nothing else reads it.
- A `FetchContent_MakeAvailable` is answered as in an isolated configure, until the project's declared libraries are left to `FetchContent`: the hook is then told to log and leave them, as in `mud init`'s observing configure.

A dependency's configure is never an open one.

## Find modules included by name

`include(Find<Name>)` loads a Find module without `find_package`, so the provider never sees it: harfbuzz loads FreeType so when `HB_HAVE_FREETYPE` is on. When it is loaded in a dependency's configure (or a probe's), the hook appends a folder of its own, `<hook folder>/modules`, to `CMAKE_MODULE_PATH`; CMake reads its own modules only after every folder of the path, so the folder stands in front of them wherever it is. It is appended, not put first, because a library may hand its list on in one argument (`-DCMAKE_MODULE_PATH=${CMAKE_MODULE_PATH}` in an `ExternalProject`'s `CMAKE_ARGS`, which split it at `;`, so that the sub-build takes the first folder only). In the project's own configure the hook leaves `CMAKE_MODULE_PATH` as the project sets it, because the project's CMake reads the variable: stlink sets it to one folder and includes `${CMAKE_MODULE_PATH}/get_version.cmake`, and ioquake3 forwards it as above. There an `include(Find<Name>)` reads the module CMake finds, under the toolchain's search restrictions, and is not answered from the store; a `find_package` still goes through the provider. In a dependency, an `include(Find<Name>)` of a Find module the library itself has in a folder it put on the path before `project()` reads that module directly. It holds a `Find<Name>.cmake` for every Find module of the CMake that runs, except the helpers CMake ships under such names (`FindPackageHandleStandardArgs`, `FindPackageMessage`, `Findosg_functions`), and for every CMake package name the hook is told of, except the modules a policy removes (`FindBoost` by `CMP0167`, `FindCUDA` by `CMP0146`, `FindPythonInterp` and `FindPythonLibs` by `CMP0148`). Under the policies of a search, which for one the hook hands to CMake are the hook's own, CMake skips such a module of its own and looks for a config file; a file in the folder would be read instead, and would read CMake's module, which then stops with an error (i2pd's `find_package(Boost COMPONENTS ...)`). An `include()` of one of them reads CMake's module under the includer's policies: `FindBoost` looks Boost's config file up through the provider first, and `FindPythonInterp` takes the pinned interpreter. Each of the others:

- reached by `include(Find<Name>)`, looks `<Name>` up with `find_package(<Name>)` through the provider, with the version, `EXACT`, `QUIET`, `REQUIRED` and components that `<Name>_FIND_*` ask for when the includer set them. The lookup is answered and logged as any other, with the including file as the file that asked: from the store, by CMake's own module for an allowlisted name, or "not found";
- reached by a search the hook itself handed to CMake (`BYPASS_PROVIDER`) for the same name, reads the module CMake would have read without the folder: the first `Find<Name>.cmake` on the rest of `CMAKE_MODULE_PATH`, else CMake's own.

The hook never counts its own folder as holding a Find module of the library's or of CMake's.

A name that means nothing in the build is refused, not left to CMake's module: that module would search the machine within the toolchain's search restrictions, which on Linux reach `/usr`, and `mud` would not learn that the library wants the package. Refused and logged, the lookup reaches the discovery loop like an optional `find_package`: harfbuzz's first configure refuses `Freetype` and stops with its own error, and the loop promotes the lookup and adds `freetype` (step 4 below).

Known limits: a library that replaces `CMAKE_MODULE_PATH` (`set(CMAKE_MODULE_PATH <folder>)` rather than `list(APPEND ...)`) drops the folder for the rest of that scope, and an `include(Find<Name>)` there loads the module as it would without the hook. Under `CMP0017`, CMake's own modules include others by name from CMake's own folder; the only ones they include so are the helpers above, which the folder leaves alone.

## Answering `FetchContent_MakeAvailable(<name>)`

1. **The declared URL** (`GIT_REPOSITORY`, else the first `URL`) is normalised ([index.md](index.md), "URL normalisation") and looked up among the known packages' URLs. Where index packages share the URL, the `GIT_TAG`'s prefix, or for a commit the request's name, says which ([index.md](index.md), "Shared repositories"). The request's name is used instead **only when the request declares no URL**. A URL that matches nothing is never answered by name: that would substitute a different project (cpr declares zlib-ng under the name `zlib`).
2. **Known package:** the hook
   - looks `Threads` up with `GLOBAL` (under the same rule as `find_package`), then loads the packages of the entry's closure and the entry itself with `GLOBAL`, confined to the entry's prefix and its dependencies' prefixes, because `FetchContent` targets are visible everywhere and imported targets are not;
   - looks each of the entry's names up in Config mode first where it has a config file, then in default mode, asking a name that loads only with components for all of them. The library's own target names exist only in its config file (`PNG::png_static`, `freetype`);
   - checks the created targets against the entry's prefix and its dependencies' prefixes as in `find_package`; a target with a path outside them is logged as `store-rejected` with the reason and stops the configure with `message(FATAL_ERROR)`;
   - marks any earlier non-global store targets in the directory global, adds a short name `x` for every imported target `ns::x` this created when no target `x` exists (a subdirectory build defines both names, an installed package only the long one), and adds the entry's `aliases` the same way, every one (a `find_package` answer gives them too, above, but defines only those with `::`). A short name is not an `ALIAS`, because a project may set properties on the targets `FetchContent` gave it (slang does on `fmt-header-only`): it is an `INTERFACE IMPORTED GLOBAL` library that links the long name, or for an executable an `IMPORTED GLOBAL` executable with the same `IMPORTED_LOCATION`, so that `$<TARGET_FILE:x>` works;
   - calls `FetchContent_SetPopulated` with `SOURCE_DIR` set to `mud`'s source folder for the package, so that `${<name>_SOURCE_DIR}` still leads to its files, and `BINARY_DIR` set to the entry's install prefix.
   Logged as `store`. In the project's own configure, an entry built for a `FetchContent` declaration of the project does not answer a request that declares another URL, another `GIT_TAG`, or an archive hash other than the entry's: that request is a new declaration, handled as in step 3.

   A package of a declaration built with the project ([wrapped.md](wrapped.md), "FetchContent declarations", "Built with the project") loads nothing: the hook logs `store`, makes the folder `FetchContent` would give as `BINARY_DIR` (the declared one, else `${FETCHCONTENT_BASE_DIR}/<name in lower case>-build`), sets `FETCHCONTENT_SOURCE_DIR_<NAME>` (`<NAME>` in upper case) to `mud`'s source folder in the scope of the `FetchContent_MakeAvailable` call, and returns without calling `FetchContent_SetPopulated`. `FetchContent` then populates the library from that folder, downloading nothing, and adds it as a subdirectory when it has a `CMakeLists.txt`, as it does without `mud`. `FetchContent` keeps the variable in the cache, where it would stop the next configure's request from reaching the hook; the hook removes the entries it caused, while they still name the folder it gave, when it is loaded, before any request. A `FetchContent_Populate` of the project gets the same variable on the command line instead ("Downloads during a configure"), because no provider sees that call.
3. **Anything else:** logged as `not-found`, and the configure is stopped with `message(FATAL_ERROR)`. If the hook simply returned, CMake would download. In the project's own configure, a request with a declared URL is instead logged with its declared source, set populated with an empty folder under the hook folder, and the configure goes on; at the end of the top-level directory it is stopped with `message(FATAL_ERROR)`, so that every declaration of the pass is logged ([wrapped.md](wrapped.md), "FetchContent declarations").

**Vendored requests.** Some requests are not installable packages (box2d's samples fetch imgui). A package's `vendor` setting names such requests and pins a source for each. `mud` fetches those sources before the package's first configure and passes `-DFETCHCONTENT_SOURCE_DIR_<NAME>=<source folder>` for each (`<NAME>` in upper case). CMake then uses that folder and does not consult the hook for that name; the library builds its own copy from a source `mud` pinned. *To be proven in milestone 1: the spike reached the same state by setting the variable from inside the hook.*

## Allowlists

**System**: packages that are part of the platform and are never built by `mud`.

- All platforms: `Threads`, `OpenGL`, `OpenMP`, `Iconv`, `Intl`, `Backtrace`, `Vulkan`.
- `Vulkan` is searched as a lookup left to the machine is (below, **Left to the machine**: the search restrictions lifted, the user's environment in place, `VULKAN_SDK` among it), in every configure, a dependency's too, and logged `system`. Its loader is the graphics driver's on Linux and the Vulkan SDK's on Windows and macOS (MoltenVK), which the SDK's installer names with `VULKAN_SDK`: the restricted search finds neither there. Its headers come from the store when the build has `vulkan-headers`, whose prefix is on `CMAKE_PREFIX_PATH`, which CMake searches before `VULKAN_SDK`; else from the machine. On Linux the loader's `.pc` file, library and headers (`vulkan`, `vk_video`) count as the platform's. When a required lookup of it fails, the help is the distribution's package on Linux (`libvulkan-dev`) and the Vulkan SDK elsewhere. Not `from-machine` by default, because it is a platform package like `OpenGL`: nothing of it is ever built by `mud`, and `mud init` and `mud status` call it the platform's.
- Linux: `X11`, `Wayland`, `ALSA`, `PulseAudio`, `PipeWire`, `EGL`, `GLX`, `udev`, `DBus1`, `xkbcommon`.
- macOS: `Curses`, `Cups`, `GLUT`, `OpenCL`, `BLAS`, `LAPACK`: libraries of the SDK that the index does not build (`BLAS` and `LAPACK` are its `Accelerate.framework`, which the leak checks count as the platform's like everything under the SDK; on Linux OpenBLAS would be an index package). The SDK also has zlib, bzip2, libxml2, libxslt, sqlite3, curl, expat and libedit; those that the index builds (zlib, libxml2, sqlite3, curl, expat) must come from the store and are not on the list, nor are the ones that link them (libxslt) or that the index may build later (bzip2). libedit has no Find module in CMake.

**Tools**: "packages" that are programs or helper modules, not libraries. A program the build runs brings no library into it, so each is answered from the machine's programs, as a bare `find_program` is: `/usr/bin` and `/bin` on macOS and Linux, the user's `PATH` and Visual Studio's on Windows ([toolchain.md](toolchain.md), "Search restrictions"). They are:

- every Find module CMake ships that finds programs and no library, read from the modules themselves (each calls `find_program` and no `find_library`, `find_package` or pkg-config): `BISON`, `CVS`, `Cygwin`, `Doxygen`, `EnvModules`, `FLEX`, `GCCXML`, `Gettext`, `Git`, `Gnuplot`, `Hg`, `Icotool`, `Java`, `LATEX`, `Msys`, `Patch`, `Perl`, `PkgConfig`, `SelfPackers`, `SWIG`, `Squish`, `Subversion`, `Tclsh`, `UnixCommands`, `Wget`, `Wish`, and `PythonInterp` when an interpreter was chosen (below). `FLEX` also finds `libfl`, which few scanners link, and `PkgConfig` finds libraries only for `pkg_check_modules`; the `find_path` calls of `LATEX`, `SWIG` and `Squish` look for their programs' own folders. A unit test lists the modules that are not tools and fails on a module of the CMake that built it that is in neither list, so a CMake release that adds one is classified before it ships;
- the compiler caches `CCache`, `ccache` and `sccache` (the names projects give their own Find modules for them; OpenRCT2 looks `CCache` up before `project()`, and a cache changes no output);
- `Python3` and `Python`, when an interpreter was chosen (below).

Refusing these breaks configures outright: libzmq calls `pkg_check_modules` after an optional `find_package(PkgConfig)`; webview's documentation, on by default, needs `Doxygen`, and Cataclysm-DDA's translations `Gettext`. Because the hook's own policy version removes `FindPythonInterp` (`CMP0148`), a pass-through lookup for `PythonInterp` sets `CMP0148` to `OLD` around the search so libraries asking for the deprecated module still get it.

**Tools in a dependency's build.** A dependency's entry is shared, and its key does not hold what the machine has installed. So there an optional lookup of a tool that only makes extras (documentation, bindings, translations, repository tools) is "not found", whatever the machine has, and the library's own Find module for that name does not run either: a library that builds more when it finds Doxygen builds the same everywhere. A `REQUIRED` lookup is answered: the library cannot be built without it, so the entry is the same wherever it builds. An entry asks for a tool by switching on the option that requires it, or, for a lookup that is only optional, with `options = { CMAKE_REQUIRE_FIND_PACKAGE_Doxygen = true }`; both are in the key. Tool by tool:

| Tool | Optional lookup in a dependency | Why |
|---|---|---|
| `Doxygen`, `LATEX` | not found | Documentation only. Trimming switches off the options named for docs, but a lookup without an option remains |
| `SWIG`, `Java` | not found | Bindings for other languages, which nothing in a C or C++ project links |
| `Gettext`, and every other module of the list above that the next rows do not name | not found | Translations, plots, archives and other repositories' tools: extras too, and refused before they were tools |
| `Git` | answered | Libraries run it to print a version or to apply a patch. `mud` itself needs it, so it is on nearly every machine, and it can tell a dependency nothing: its source has no `.git`, and `GIT_CEILING_DIRECTORIES` stops the search for one above it, so `git describe` fails the same everywhere and the library takes its fallback |
| `Perl` | answered | It generates code (OpenSSL's assembler, tables) as well as manuals. macOS has it, and so does the base of most Linux distributions. On Windows an optional lookup sees Visual Studio's folders and the places `FindPerl` knows, not the user's `PATH` |
| `FLEX`, `BISON` | answered | They generate the parser that goes into the library. On Windows as `Perl` |
| `PkgConfig`, Python, the compiler caches | answered | The first finds only what the closure has, the second is the interpreter `mud` chose, the third changes no output |

The project's own configure is not limited so: what it builds is not shared.

A Find module of the library's own that finds programs only is answered as the library's own module is (`library`, above) and logged `tool`: one that calls `find_program` and none of `find_library`, `find_path`, `find_file`, `find_package`, `find_dependency`, `pkg_check_modules` and `pkg_search_module`, its comments left out (Dolphin's `FindPowerShell.cmake`, azerothcore's `FindGit.cmake`).

When a tool is `REQUIRED` and not found, the error is `` `<name>` needs `<program>`, which is not installed `` (the module's program: `msgfmt` for `Gettext`, `svn` for `Subversion`; for a library's own module its name in lower case), and the help is what installs it on that system: the distribution's package on Linux (`apt`, `dnf` or `pacman`; `gettext` for `msgfmt`); on macOS the Xcode command line tools for the programs they put in `/usr/bin` (`bison`, `flex`, `gperf`, `git`, `perl`, `patch`, `m4`, `make`), else `brew install <formula>` with the `from-machine` line that lets Homebrew's copy in; on Windows `winget` or `choco` (WinFlexBison for `flex` and `bison`, whose `win_flex` and `win_bison` CMake's modules look for; `NASM.NASM`, `choco install gperf`, `mlocati.GetText`, `Git.Git`, Strawberry Perl, Doxygen), else `winget search` and `choco search`. For a dependency the help never names a `[cmake]` line, which does not reach its build: for a tool that the Xcode command line tools do not have it is to switch off what needs it with `options`. An optional tool that is not found is listed with the lookups answered not found ([wrapped.md](wrapped.md)), with the same help.

`FindPython` does not obey the search restrictions, so Python is pinned and not searched for: `mud` chooses an interpreter ([toolchain.md](toolchain.md), "Build environment") and passes its path, with `/` separators, as `Python3_EXECUTABLE`, `Python_EXECUTABLE` and `PYTHON_EXECUTABLE`, which `FindPython3`, `FindPython` and `FindPythonInterp` take as given, before `project()` too. When there is none, the three Python names are not on the tool allowlist and are answered "not found".

Only `Threads` and `OpenGL` were met in the spike. The Linux list is untested.

When an allowlisted system package is `REQUIRED` and missing on Linux, the error's help line is the `apt`, `dnf` or `pacman` command that installs it. *To be proven on Linux.*

## Configure command for a dependency

```
<cmake> -S <source folder>/<subdir> -B <home>/build/<name>-<key16> -G Ninja
        -DCMAKE_MAKE_PROGRAM=<ninja>
        -DCMAKE_TOOLCHAIN_FILE=<home>/toolchain/<text hash16>.cmake
        -DCMAKE_BUILD_TYPE=<the dependency build type of toolchain.md>
        -DCMAKE_INSTALL_PREFIX=<home>/store/<name>-<key16>
        -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=<hook file>
        -DMUD_HOOK_DIR=<home>/build/<name>-<key16>.hook
        -DCMAKE_PREFIX_PATH=<prefix>;<prefix>...
        -DFETCHCONTENT_SOURCE_DIR_<NAME>=<folder>      one per `vendor` entry
        --no-warn-unused-cli
        -D<option>=<value> ...                          the options and the trimmed ones, sorted by name
```

- `CMAKE_PREFIX_PATH` holds the prefixes of **everything the package was built against, transitively**, dependencies first. It is on the command line because it differs per package; the toolchain file is per profile. It is left out when there are none.
- The options are the defaults below with the package's `options` laid over them, then the options trimming switched ("Trimming", below). All of them are part of the build key.

| Default option | Value | Why |
|---|---|---|
| `BUILD_SHARED_LIBS` | `OFF` | Dependencies are static |
| `BUILD_TESTING` | `OFF` | Every dependency is configured as a top-level project, so its tests would be on |
| `CMAKE_INSTALL_INCLUDEDIR` | `include` | One header layout on every distribution |
| `CMAKE_INSTALL_LIBDIR` | `lib` | One layout on every distribution |
| `CMAKE_POLICY_VERSION_MINIMUM` | `3.5` | gflags, libzmq and libsndfile declare a minimum that CMake 4 has dropped. It changes nothing for a library that declares 3.5 or newer |
| `CPM_USE_LOCAL_PACKAGES` | `ON` | Sends CPM.cmake through `find_package` and then `FetchContent_MakeAvailable`, both of which the hook sees |
| `FETCHCONTENT_FULLY_DISCONNECTED` | `ON` | Stops `FetchContent_Populate` from downloading |
| `Python3_EXECUTABLE`, `Python_EXECUTABLE`, `PYTHON_EXECUTABLE` | the chosen interpreter | Only when there is one. The project's configure gets the same three |

A package's `options` may override any default. They may not name a variable from the command above (`CMAKE_INSTALL_PREFIX`, `CMAKE_TOOLCHAIN_FILE`, `CMAKE_BUILD_TYPE`, `CMAKE_PREFIX_PATH`, `CMAKE_PROJECT_TOP_LEVEL_INCLUDES`, `CMAKE_MAKE_PROGRAM`, `MUD_HOOK_DIR`) or one starting with `FETCHCONTENT_SOURCE_DIR_`: that is a manifest error (exit 2).

`CPM_LOCAL_PACKAGES_ONLY` is not set. The spike did not run it, and by CPM's documentation it makes a missing package an error before `FetchContent_MakeAvailable` is reached, which would lose the declared URL the hook maps by.

### Trimming

A library configured as a top-level project builds its own tests, examples, benchmarks, docs and command-line tools, each behind an option it names in its own way: `FMT_TEST`, `GLFW_BUILD_TESTS`, `SPDLOG_BUILD_EXAMPLE`, `JSON_BuildTests`, `tiff-tools`, `EVENT__DISABLE_TESTS`. `BUILD_TESTING=OFF` reaches only some of them. They are nothing a consumer links, they cost build time, and they are where many builds without settings fail: a test framework or a tool's library that is not there, a program that picks something up from the machine ([notes/recipe-size.md](../notes/recipe-size.md)). So after each configure pass `mud` reads the dependency's `CMakeCache.txt` and switches those options off, knowing nothing about the library.

**The rule.** A cache entry is switched when all of these hold:

- Its type is `BOOL`, it has a helpstring other than CMake's `No help, variable specified on the command line.`, and it is not advanced (`<name>-ADVANCED:INTERNAL=1`): an option the library declared for its users.
- It is not on the command line: neither a default above nor one of the package's `options`. **An option the manifest or the index sets always wins**, whatever its value.
- Its first word is not `CMAKE`, `FETCHCONTENT` or `CPM`.
- The **last word** of its name is one of the table below. A name is split into words at every character that is not an ASCII letter or digit, before an upper-case letter that follows a lower-case one, and before an upper-case letter that starts a capitalised word after an acronym (`JSONBuildTests` is `JSON Build Tests`); words are compared in upper case, and `MAN PAGES` counts as one word.

  | Kind | Words |
  |---|---|
  | Tests | `TEST` `TESTS` `TESTING` `UNITTEST` `UNITTESTS` `REGRESS` |
  | Examples | `EXAMPLE` `EXAMPLES` `SAMPLE` `SAMPLES` `DEMO` `DEMOS` |
  | Benchmarks | `BENCH` `BENCHMARK` `BENCHMARKS` `BENCHMARKING` |
  | Docs | `DOC` `DOCS` `DOCUMENTATION` `MANPAGES` |
  | Fuzzers | `FUZZ` `FUZZING` `FUZZER` `FUZZERS` |
  | Tools | `TOOLS` `UTILS` `PROGRAMS` `APPS` `CLI` |

- For a tools word, the helpstring does not contain `librar`, `generat`, `compiler`, `codegen` or `plugin`, in any case: such a tool may be a library (`ENABLE_CJSON_UTILS`, "the cJSON_Utils library") or something a consumer's build runs.
- Its value is not already the one the rule gives.

**Polarity.** The value is `OFF`, unless the word before the last is `DISABLE`, `NO`, `SKIP` or `WITHOUT`, or is `BUILD` or `INSTALL` after one of them: then it is `ON` (`EVENT__DISABLE_TESTS=ON`, `SKIP_BUILD_TESTS=ON`). A name with one of those words anywhere else (`PARSE_CATCH_TESTS_NO_HIDDEN_TESTS`) is unclear and left alone.

**Why the last word.** It names what the option builds. An option whose name goes on past such a word builds something a consumer uses: `SDL_TEST_LIBRARY` (the SDL3_test library), `ABSL_BUILD_TEST_HELPERS`, `OPENEXR_TEST_LIBRARIES`, `QT_BUILD_TOOLS_BY_DEFAULT` (moc, rcc and uic). Install and package options end in other words (`FMT_INSTALL`, `INSTALL_GTEST`, `JSONCPP_WITH_CMAKE_PACKAGE`). Code generators are named for themselves and are not touched (`protobuf_BUILD_PROTOC_BINARIES`, `FLATBUFFERS_BUILD_FLATC`, `gRPC_BUILD_CODEGEN`, `XZ_TOOL_XZ`); one named with a tools word is kept by its helpstring (`LLVM_BUILD_TOOLS`, "just generate build targets"). `EXTRAS` and `CONTRIB` are not in the table: Catch2's extras are CMake scripts its users include, and yaml-cpp's contrib is library code.

**When.** In the discovery loop, right after each configure and before the request log is read: when the rule finds an option to switch, it joins the package's **trimmed set**, and the pass is dropped, because its lookups were made with the tests and tools on, and the loop starts again in a fresh folder under the new key. The set only grows, so this ends. It is kept across passes that add a dependency.

**Seen as.** One status line, when the loop ends with a set that is not empty ([cli.md](cli.md)):

```
    Trimming libpng 1.6.59: PNG_TESTS=OFF, PNG_TOOLS=OFF
```

**Turning it off.** `trim = false` on the package's manifest entry or index entry ([manifest.md](manifest.md), [index.md](index.md)); the manifest's wins. To keep one switched part, set its option in `options` (`"tiff-tools" = true`). A `sources` build has none of the library's options and a `commands` build no configure: neither is trimmed.

**In the key.** The trimmed set is the `trimmed` member of the build key ([store.md](store.md), "Build key"), on the configure command line with the options. It is not in `options`, because like `deps` it is found by configuring: it is recorded with the dependency set ("Recorded resolutions"), whose file is named by everything else in the key plus the fact that trimming is on, so a record written without trimming is never used with it. The set follows from the source and from what is already in the key, so the same library built the same way gets the same set and the same key on every machine. A package with nothing to trim, or with `trim = false`, has the key it had before trimming existed: it is the same build.

**Alternatives that were not taken.**

- *A fixed list of common spellings, passed to every dependency* (`-DBUILD_EXAMPLES=OFF -DBUILD_DOCS=OFF ...`): it reaches only unprefixed names, while most libraries prefix theirs (`GLFW_BUILD_TESTS`, `FMT_TEST`, `tiff-tests`), and each name would be in the key of every library whether it has the option or not. A list long enough to matter is per-library knowledge.
- *CMake itself*: its unused-variable warnings (`--warn-unused-cli`) say which `-D` names a project ignored, not which options it has, and `--fresh` only drops the cache. The cache is CMake's only list of a project's options, with their types, helpstrings and advanced marks; `cmake -LH` prints the same, so reading the file saves a process.
- *Matching the word anywhere in the name*: switches the SDL3_test library and Qt's build tools off.

**Cost.** One more configure, in a fresh folder, for a package with something to trim. The build that follows is smaller.

*Measured in [notes/recipe-size.md](../notes/recipe-size.md), part (e).*

### Environment

Every dependency configure, build and install runs in the build environment of [toolchain.md](toolchain.md), plus:

| Variable | Value |
|---|---|
| `PKG_CONFIG_LIBDIR` | The folders that hold `.pc` files in the entries of the closure, joined with `:`; on Linux, always ending with the generated system `.pc` folder described below. With no folder at all, `<home>/pkgconfig/empty` |
| `PKG_CONFIG` | macOS only: `<home>/pkgconfig/bin/pkg-config`, mud's own pkg-config (below). CMake's `FindPkgConfig` takes it as the program |
| `HTTP_PROXY`, `HTTPS_PROXY`, `ALL_PROXY` and the same in lower case | `http://mud-offline.invalid:9`, a name that never resolves (`.invalid` is reserved): a download fails at once with curl's "couldn't resolve proxy", which ExternalProject's download step does not retry, where one that cannot connect is retried with waits of up to a minute |
| `GIT_ALLOW_PROTOCOL` | `file` |
| `GIT_CEILING_DIRECTORIES` | `<home>` |

The proxy and git variables keep a dependency's build off the network: `file(DOWNLOAD)`, `ExternalProject` and a nested `git clone` fail where they would have fetched something `mud` cannot pin. This is not a sandbox. A build script that opens a connection itself is not stopped. A download with a hash is given to the configure instead (below). *To be proven in milestone 1: the spike ran the proxy against `FetchContent_Populate` only.*

`PKG_CONFIG_PATH` is not in the build environment at all.

### Downloads during a configure

The same holds for the project's own configure ([wrapped.md](wrapped.md), "Offline configure and isolation"). The hook does not see a `file(DOWNLOAD)`: CMake has no provider for it, and replacing the `file` command would change how every other `file()` call returns its results. So `mud` looks only after a configure has failed, and only when nothing else explains the failure (the toolchain and hook checks, a pending declaration, a change to a declared library's target that builds it with the project ([wrapped.md](wrapped.md), "Built with the project"), a required lookup, in that order; for a dependency, also the private copy of a source that the build writes into):

1. When no CMake file of the source, or for the project also of the sources built or populated in its build (a `CMakeLists.txt` or `.cmake` file, outside `.git`, `.mud` and CMake build folders) has the word `DOWNLOAD` or calls `FetchContent_Populate`, nothing is done.
2. Otherwise the same configure is run again in the same build folder with CMake's trace (`--trace-expand --trace-format=json-v1 --trace-redirect=<build folder>/mud-trace.json`), which is read and deleted. It lists every `file(DOWNLOAD)` with its arguments expanded and the file and line that made it, and every `FetchContent_Populate`, with the URL, `GIT_TAG`, `URL_HASH` and `SOURCE_SUBDIR` of the first `FetchContent_Declare` of its name (or of the call itself, in the form that names its source) and, as the place that asked, the innermost call on its way in a file of the source outside the build folder (for CPM.cmake before 0.40, the `CPMAddPackage` line). A `file(DOWNLOAD)` of a `file://` URL works offline and is left out; a `FetchContent_Populate` of one is not, as `FETCHCONTENT_FULLY_DISCONNECTED` populates nothing. The configure is also traced after it succeeded when its output has CMake's warning that a populate found no source (`FETCHCONTENT_FULLY_DISCONNECTED is set to true, which requires the source directory`), which is only a warning unless policy `CMP0170` is `NEW`.
3. A `file(DOWNLOAD)` that gives a hash CMake checks (`EXPECTED_HASH <algorithm>=<hash>` with an algorithm that `URL_HASH` may name, [wrapped.md](wrapped.md), "FetchContent declarations", or `EXPECTED_MD5`) and whose destination is an absolute path inside the build folder is **given**: `mud` downloads it once into `<home>/downloads/<algorithm in lower case>-<hash>` (status line `Downloading <url>`), checks it against the hash (SHA-256 itself, any other algorithm with CMake's `file(<algorithm>)`; a mismatch is an error and nothing is kept), and copies it to the destination. CMake skips a download whose destination exists with the expected hash, so the next configure goes on. The hash is in the library's or project's own files, whose source is pinned, so what is given is exactly what the configure would have downloaded, on every machine; `<home>/downloads` only saves fetching it again. This is how CPM.cmake is fetched (`get_cpm.cmake` gives a SHA-256), after which CPM's packages reach `FetchContent_MakeAvailable` (CPM 0.40 or newer with CMake 3.30.3 or newer), which the hook answers.
4. A `FetchContent_Populate(<name>)` of declared content that was not handed a folder yet is **answered**, as `FetchContent` itself is answered for a library with no CMake build ([wrapped.md](wrapped.md), "FetchContent declarations"): its source is pinned as a declaration's is, fetched into the store's sources (a git repository with all its submodules, recursively, as FetchContent clones it; `GIT_SUBMODULES` is not read), recorded in the lockfile with `populate = "<name>"`, never built, and the next configure gets `-DFETCHCONTENT_SOURCE_DIR_<NAME>=<source folder>` (`<NAME>` the name in upper case). That is CMake's own way of handing a populate a folder: it then downloads nothing and sets, in the caller's scope, `<name>_SOURCE_DIR` to the folder, `<name>_BINARY_DIR` to the declared `BINARY_DIR` or `${FETCHCONTENT_BASE_DIR}/<name>-build` (named, not made) and `<name>_POPULATED` true, and records the content as populated. Whoever populates, it is a package of its own, `<who>-<name>` in lower case with every character a package name cannot hold made `-`, which takes the place of no package the build may need built (devilutionX populates libpng, which SDL2_image looks up). In the project's configure `<who>` is the project: the package is announced with `Using`, recorded `declared` and kept in the lockfile while a configure of `mud`'s gives it its folder. In a dependency's configure (PPQSort, through its CPM.cmake 0.38, populates `PackageProject.cmake`, as `ppqsort-packageproject-cmake`) it is a package the dependency is built against, announced as ``Using <label>, which `<dependency>` populates at <file>:<line>``, recorded without `declared` like any package the discovery loop finds, and taken from the lockfile the next time. The form that names its source in the call itself (`FetchContent_Populate(<name> URL ... SOURCE_DIR ...)`, no declaration) downloads whatever `FETCHCONTENT_FULLY_DISCONNECTED` says, and CMake has no way to hand it a folder; it is answered only when it was made on the way of a `CPMAddPackage` call, as CPM.cmake 0.40 and newer populate a `DOWNLOAD_ONLY` package or one for its source cache (tracy's imgui): CPM takes `CPM_<name>_SOURCE` (the name as CPM gives it) in place of fetching, so every configure that gets `FETCHCONTENT_SOURCE_DIR_<NAME>` for a populated package gets `-DCPM_<name>_SOURCE=<source folder>` too, and the place named is the `CPMAddPackage` call. Any other direct populate is not answered, and is named in the error.
5. When any download was given or any populate answered, the configure is run again: for a dependency, a new pass of the discovery loop, in which the downloads given so far are copied into the pass's build folder (it changes with the dependency set) before it configures; for the project, the same configure. A download given before is not given again. Each pass gives at least one download or ends, so this ends.
6. Otherwise, when the trace has a download that was stopped and that the failure follows from, the error is ``configuring `<name>` failed, and mud stopped a download it made: <url>, at <file>:<line>`` (for a `FetchContent_Populate`, ``` `<populated name>` with FetchContent_Populate from <url> ```), with `, and <n> more` when there were others, after CMake's own output. The help says why `mud` could not give it (no hash; a hash it cannot check; a destination outside the build folder; a `FetchContent_Populate` that names its source in the call, or names none) and what to do: an option of the library or the project that uses an installed copy, in the dependency's `options` or the project's `[cmake] options` with `mud add`; for a dependency's `FetchContent_Populate`, a `vendor` entry. Exit 1.

A download without a hash is never let through, with or without a setting: `mud` could not check what it gives, and CMake downloads it again at every configure, so a build would depend on what a server returns on the day. `ExternalProject` downloads at build time, in a step of its own, and is not looked at.

## What the hook cannot see

| Route | Answer |
|---|---|
| `pkg-config` (`pkg_check_modules`) | `PKG_CONFIG_LIBDIR` as above. On Linux `/usr/bin/pkg-config` is reachable, and the route is open for the closure and for the system `.pc` folder only. On macOS no `pkg-config` is reachable once the search restrictions are on, so `mud` provides its own: `<home>/pkgconfig/bin/pkg-config`, a symbolic link to the `mud` program, refreshed before each configure, which acts as pkg-config when it is run under that name, and which `PKG_CONFIG` names. It reads `.pc` files only from the folders of `PKG_CONFIG_PATH` (which `FindPkgConfig` sets from `CMAKE_PREFIX_PATH`, the store prefixes) and then `PKG_CONFIG_LIBDIR`, and has no folders of its own, so a module the closure does not provide is not found, whatever the machine has. It answers to version 0.29.2 and covers what `FindPkgConfig` and hand-written calls use: `--modversion`, `--exists`, `--cflags` and `--libs` with their `-only-` forms, `--static`, `--variable`, `--define-variable`, version constraints and the `--*-version` checks, `--print-requires`, `--print-variables`, `--list-all`, and the error options |
| CPM.cmake | `CPM_USE_LOCAL_PACKAGES=ON`. Works when CPM reaches `FetchContent_MakeAvailable` (CMake 3.30.3 or newer and CPM 0.40 or newer; ran with CMake 4.1 and CPM 0.42). Older combinations call `FetchContent_Populate`, which is handed its source ("Downloads during a configure") |
| `FetchContent_Populate`, `file(DOWNLOAD)`, `ExternalProject`, a nested `cmake` or `git` process | Not interceptable. A download is stopped by `FETCHCONTENT_FULLY_DISCONNECTED` and by the environment above. A `file(DOWNLOAD)` with a hash is given to the configure, a `FetchContent_Populate` of declared content is handed its pinned source, and a failed configure names what was stopped ("Downloads during a configure"); the fix is an option of the library or a `vendor` entry. A nested CMake build of the library's own source works: it gets the generator, Ninja and the toolchain file from the build environment ([toolchain.md](toolchain.md), "Build environment"), and the leak checks read its cache and its dependency log, but its `find_package` calls do not reach the hook |
| Bare `find_library`, `find_path`, `find_program`, `check_include_file` | Not interceptable. Narrowed by the search restrictions and the build environment (a `find_program` searches `/usr/bin` and `/bin` on macOS and Linux, Visual Studio's and the user's `PATH` on Windows); caught by the leak checks, which record a program as a tool used. On Linux, where the platform root `/usr` holds every installed package, the hook replaces `find_library`, `find_path` and `find_file`: each passes its arguments to CMake's own command exactly as written, each as a bracket argument whose closing bracket it does not contain, so no argument is ever run as code, and a result under a platform root that is not the platform's is turned into "not found" |
| Vendored `add_subdirectory` copies | Not interceptable, and not a leak: the copy comes from the pinned source |

**The system `.pc` folder** (Linux only): `<home>/pkgconfig/system/`, refreshed before configures with symbolic links to the machine's `.pc` files (from `pkg-config --variable pc_path pkg-config`, or standard `/usr`, `/lib` and `/lib64` `pkgconfig` folders, excluding `/usr/local`) for the Linux system allowlist packages (`OpenGL`, `GLX`, `EGL`, `X11`, `Wayland`, `ALSA`, `PulseAudio`, `PipeWire`, `udev`, `DBus1`, `xkbcommon`) and transitively every `.pc` file those name in `Requires:` and `Requires.private:`, and nothing else.

## Search restrictions

Set in the toolchain file, for every configure. The list is in [toolchain.md](toolchain.md), "Search restrictions". Together with the build environment they are what stops CMake's own `find_*` commands and the compiler from reaching Homebrew, `/usr/local` and frameworks outside the SDK. The spike ran every one of them on macOS; it ran the environment rules one variable at a time, not through a whole sweep.

## The discovery loop

Run by `mud`, outside CMake, for each package `D` it needs. `D`'s **dependency set** starts empty.

1. If there is a valid recorded resolution for `D` (below), take its dependency set and make sure each package in it is built. If `D`'s entry for that set exists, stop: `D` is built.
2. Configure `D` in an empty build folder, under the build key of its current dependency set and trimmed set ([store.md](store.md)), with the hook told about the closure of that set. If trimming finds an option to switch ("Trimming", above), add it to the trimmed set and go back to step 2 without reading the request log.
3. Read the request log. Look at every lookup that was not answered from the store, the system or a tool, mapping its name or URL to a package with the name map ([index.md](index.md)). A lookup that maps to `D` itself, or to a package already in the dependency set, is skipped.

   | Lookup | Action |
   |---|---|
   | Required, maps to a package | Add the package to the dependency set |
   | Optional, maps to a package that is a root name | Add it, so that `D` is built against it |
   | Optional, anything else | Leave it not found. Record the name in the entry's metadata |
   | Required, maps to nothing | Stop with an error that names the lookup and shows how to declare it or switch it off |
4. If the configure failed, step 3 added nothing, and no required lookup failed (`!found`): **promote** the last optional lookup that was refused, maps to a package, does not form a cycle, and is named by the configure's errors: the text of its `CMake Error` messages on stderr, each up to the next warning, contains the lookup's name or its package's, ignoring case. Add that package and print a warning that says this is a guess. (cpr looks curl up without `REQUIRED` and then stops with its own error, `Curl not found on this system`.) An error that names none of them is not one a dependency fixes (Boost 1.89's own `source_group` error with CMake 4.5 names none of the five libraries Boost looks up optionally), and the configure failure is the error at once. A failed configure that printed no `CMake Error` promotes the last such lookup, as before. If there is none to promote, the configure failure is the error.
5. If anything was added: make sure each added package is built (this loop, recursively), then go back to step 2.
6. Otherwise the configure succeeded and the dependency set is final. Record the resolution. If the entry for the final key exists, use it; otherwise build, check and install `D` ([store.md](store.md), "Building an entry").

An entry that exists under the key of a dependency set that is **not yet known to be final** proves nothing: it was built for a project whose root manifest did not name what this one names. Only step 6, or a valid recorded resolution, may stop the loop at an existing entry.

Each pass adds at least one package or trimmed option, or ends, and there are finitely many of both, so the loop ends.

- **One pass per missing required dependency.** A required lookup stops the configure, so the next one is not seen until the first is built. In the spike: 29 configurations took 1 pass, 8 took 2, 2 took 3, 1 took 5.
- **A pass is usually under a second, but not always.** Libraries with many feature checks take 10 to 40 seconds a pass (SDL3, curl, libsndfile). Every pass uses a fresh build folder, because the key changes with the dependency set and because a configure that reuses the cache of a failed one is not the configure a clean machine would run.
- **Why optional lookups see only root names.** The root manifest is known before anything is built, so the result does not depend on the order in which packages build, and a library does not quietly pull in every optional extra it knows how to use. The cost: a package that is in the graph only because another package requires it is not offered to optional lookups. `mud` prints a warning that names both dependencies and the package to add to `[dependencies]` when that happens; this warning is decided once the whole graph is resolved, so it does not depend on resolution order.
- **A package a transitive lookup maps to** takes its source and settings from the root manifest when the manifest names it, otherwise from the index.
- **A required lookup the store's copy did not satisfy** (`store-rejected`) is an error that names the version and required components asked for. `mud` holds one version of each package.
- **After a substituted `FetchContent` request**, when target discovery finds no package or only broken ones, the error says that the library needs its "use the installed copy" option. cpr and cpp-lazy install differently when their dependency is not bundled.

### Recorded resolutions

The dependency set a loop ends with is recorded under `<home>/resolved/`, filed by everything in the build key except the dependencies and the trimmed set (and by whether trimming is on), together with the trimmed set and every lookup the loop saw and how it was decided. With a valid record, step 1 finds the entry without configuring anything.

A record is reused only when, under the current name map and root names, every lookup it lists maps to the same package and every optional lookup would get the same answer. So the same library resolves to different dependency sets, and different entries, in two projects whose root manifests differ on a package it optionally uses. That is intended.

The file format belongs to the `deps` module.

### Cycles

*To be proven in milestone 1: no cycle was run.*

When resolving `A` leads to `B` and `B` looks `A` up:

- a required lookup is an error that names the cycle;
- an optional lookup is left not found. `B` is built without `A`, `A` is then built against `B`, and a warning says so. Root dependencies are resolved in name order, so which package is entered first depends on nothing but the manifest. A resolution that was cut this way is not recorded.

## Leak checks

Three checks on every dependency build. A leak fails the build of `D`; the message names what was picked up and where, and its help says to declare the package as a dependency or to switch the feature off with an option.

**Roots.** *Allowed*: the store, `<home>/src`, `D`'s build and hook folders, the toolchain file, the hook file, the `cmake` and `ninja` executables `mud` runs, and the compiler's own folders (which never include `/usr`, `/lib`, `/lib32`, `/lib64`, any ignored prefix, or any platform root). *Platform*: the SDK on macOS; `/usr`, `/lib`, `/lib32` and `/lib64` on Linux, without the ignored prefixes; the Windows SDK, `SystemRoot` and the other folders of MSVC's `INCLUDE`, `LIB` and `LIBPATH` on Windows. Both lists come from [toolchain.md](toolchain.md). A path under an ignored prefix is allowed only when covered by a more specific allowed root inside that prefix; otherwise it is a leak.

1. **Cache check**, after the final configure. For every entry of `CMakeCache.txt` of type `FILEPATH` or `PATH`, other than those that say where the build writes (`CMAKE_INSTALL_PREFIX`, `CMAKE_STAGING_PREFIX` and the `CMAKE_INSTALL_<dir>DIR` folders: a nested build that sets no prefix holds CMake's default, `/usr/local` or `C:/Program Files/<project>`, which it takes nothing from; a file installed outside the prefix is the install's to refuse), and every `;`-separated value of it that is an absolute path that exists:

   | The path is | Result |
   |---|---|
   | under an allowed root | nothing |
   | a device, a character or block file (curl 7 caches `/dev/urandom` as `RANDOM_FILE`) | nothing: it is the kernel's, the same on every machine, and nothing installed |
   | an executable regular file that is not a library (files inside a `*.framework/` bundle, filenames containing `.so.`, and filenames ending in `.a`, `.so`, `.dylib`, `.tbd`, `.lib` or `.dll` with trailing numeric version suffixes ignored — checked on both the path and its resolved symlink target — count as libraries) | recorded in the metadata as a tool used. Tools are a reproducibility question, not a link-time one |
   | under a platform root | recorded in the metadata as a system path |
   | anything else | **leak** |
2. **Header check**, after the build. Every header in Ninja's dependency log (`ninja -t deps`) — with relative paths resolved against `D`'s build folder — must be under an allowed or platform root. This sees what the compiler found by itself, which is in no cache entry.

   A CMake build that `D`'s build started by itself (`ExternalProject`) is configured during the build, after the cache check. Every folder under `D`'s build folder that holds a `CMakeCache.txt` is such a build, except those under a `CMakeFiles` folder: those are CMake's own check projects (`check_language`, `try_compile` in `CMakeScratch` or `CMakeTmp`), which give the configure that ran them only their result, and that result is in its own cache. A project-mode `try_compile` with a binary folder of its own is read, and holds nothing but its defaults. Each such build: after the build, its cache gets the cache check and, when it is a Ninja build, its dependency log the header check, with relative paths resolved against its own folder.
3. **Installed-files check**, after the install. In every `.cmake`, `.pc` and `.cps` file under the prefix, every absolute path that exists on the machine must be under an allowed or platform root. This catches a leaked path that the library exports to its users. The places a `.cmake` file searches (the arguments of `find_*` calls, and `set()` values used only there) are not read, and neither is a file installed as an unchanged copy of a file of the same name in the library's source folder: sources never change once unpacked, so such a file holds what the library's authors wrote, the same on every machine (Qt installs its build helpers this way, with `/usr/local/` as a default install prefix, `/tmp` as a scratch folder and `/usr/libexec/PlistBuddy` as a tool). *To be proven in milestone 1: the spike searched every text file, which also matches documentation.* On Linux a `.pc` file's `-l` flags must also each name a library of the entry, of a package it was built against, or of the platform.

   A flag of a `.pc` file (in `Cflags`, `Libs` or `Libs.private`) that holds a `;` is a CMake list the library wrote where pkg-config wants words: assimp writes `-loptimized;<zlib>;debug;<zlib>` from FindZLIB's result. pkg-config passes it on as one word, which no compiler or linker takes, so it names no library and is **not a leak**, on any machine: the `-l` rule above skips it. The absolute paths in it are checked like every other path of the file. It is reported once, when the entry is built, as a warning: `` `assimp`: assimp.pc has `-loptimized;…`, a CMake list that pkg-config passes on as one word; a project that reads it with pkg-config gets a flag no compiler or linker takes ``.

   A module that a `.pc` file names in `Requires` or `Requires.private` and that no `.pc` file of the entry, of a package it was built against, or of the system `.pc` folder provides is **not a leak**, on any machine: nothing of the machine went into the build, and `mud`'s pkg-config answers consumers from the store only, so it cannot lead them to the machine either. Whether the machine has a `.pc` file of that name is not looked at, so a minimal and a loaded machine give the same answer. It is recorded in the entry's metadata (`unresolved_requires`) and reported once, when the entry is built, as a warning: `` `grpc`: grpc++.pc requires `openssl`, which nothing in this build provides `` (gRPC writes `openssl` into its `.pc` files whatever its SSL provider is, and builds its own BoringSSL).

In the spike's sweeps there was nothing to catch; in its deliberate experiments with the restrictions off, the cache check caught every pickup from Homebrew.

**Known limits.**

- Pickup from the platform is recorded, not refused. On macOS that is the SDK, whose version is part of the profile, so two machines with the same profile agree. **On Linux it is `/usr`, where every installed development package lives, so a bare `find_library` or `check_include_file` can find a library on one machine and not on another, and the build still passes.** The recorded system paths are the evidence: the Linux corpus run compares a minimal machine with one that has the libraries installed, and decides whether a list of permitted base libraries has to replace "all of `/usr`".
- Cache entries of type `INTERNAL`, `STRING` or untyped are not looked at.
- A path its authors wrote into a file the library installs unchanged is not refused, even one its users then read (a hand-written config file that names `/usr/local/lib/libfoo.a`).
- Tools are recorded, not pinned, apart from Python.

## Target discovery

After `D` is installed in its final place:

1. Find every `*Config.cmake`, `*-config.cmake` and `.cps` file under the prefix (version files and configuration-specific `*@*.cps` files are ignored). The name before the suffix is a CMake package name of `D`. Names that `D`'s settings mark Module-only, or that are already owned by a dependency of `D`, are left out.
2. Run one **probe**: a generated project, configured with the hook, that calls `find_package(<name> CONFIG QUIET)` for each. The hook reports the imported targets each lookup created, nested lookups taken out. For each target the probe records CMake's `TYPE`, its location/include paths, and any namespaced `A::B` it links that is not defined (trying `find_package(A QUIET)` first when `A` is on the system allowlist).
3. ALIAS targets are not in `IMPORTED_TARGETS` and cannot be listed (`SDL3::SDL3` is one). The probe therefore intercepts `add_library(... ALIAS ...)` and `add_executable(... ALIAS ...)`, scans installed `.cmake` files for target and `ns::target` names, and also tests, with `if(TARGET)`, the names `<X>::<X>` and `<X>` for every `<X>` among `D`'s package name, its `find` names and the names from step 1, each as written, in lower case and in upper case. An alias belongs to the package that owns the target it names.
4. If the probe fails, each package is probed alone and the ones that stop with an error are recorded in `broken_configs` with the reason. One broken config file does not hide the others (zlib built static-only installs one). Packages that load cleanly are also checked for unusable targets:
   - a lookup rejected by the hook because a target points outside the store, or a target whose existing location or include path lies outside `D`'s prefix and its dependencies' prefixes, is recorded in `broken_configs` with the reason;
   - a target with an absolute include folder or library file that does not exist, or that links an undefined `A::B` target (or an unavailable platform package's target), moves its package into `broken_configs` with the reason **and** its `targets`. Those targets still take part in the default-target rule so a broken default target does not silently fall through to another; trying to link one fails with that reason.
5. **Components.** A config package that stops the probe or is not found when looked up alone may need components: SFML's config file stops with an error unless `find_package` names some. Its components are the package's `components` setting when set, else those its config file's folder names: every `<Name><Component>Targets.cmake`, and the same ending in `StaticTargets.cmake`, `SharedTargets.cmake`, `-targets.cmake`, `-static-targets.cmake` or `-shared-targets.cmake` (the longest ending that matches is removed; a `-` or `_` left in front of the component is dropped; `SFMLWindowStaticTargets.cmake` gives `Window`). With any, one more probe looks the package up once per component (`find_package(<Name> CONFIG QUIET COMPONENTS <Component>)`), and once more for each in a directory of its own, where nothing an earlier lookup created is visible. A target belongs to the component whose lookup alone created it, and of several such, to the one that created the fewest of the package's targets (`SFML::System` belongs to `System`, though `Window` loads it too); an alias belongs to the component of the target it names. When that probe fails, each component is probed alone and the probe is run again with those that loaded. When it finds the package with targets, the package replaces its `broken_configs` record. A package that loads without components is never looked up with any.
6. `D`'s own name and its `find` names that no config file answered are probed in Module mode (`find_package(<name> MODULE QUIET)`): those are served by a Find module that ships with CMake (`ZLIB`, `JPEG`). When a `find` name differs from the package name only in case, the `find` spelling takes precedence, because Find-module file names (`FindZLIB.cmake`) are case-sensitive on Linux.
7. If any shared library is found under the prefix, `D` is rejected: dependencies are static. Shared libraries are files named `*.dylib`, `*.so`, `*.so.*` or `*.dll`, and folders named `*.framework` (symbolic links are not listed). The help says to set the library's own option that switches its shared build off.
8. **Generated packages.** If `broken_configs` is empty and no discovered package defines any target (either `D` installed no CMake package at all, or every config package it installed exports no target), `mud` writes a CMake package itself at `<prefix>/lib/cmake/mud-generated/<find>Config.cmake` (where `<find>` is `D`'s package name, or `<name>-mud` if an installed package already used that name) and runs the probe again:
   - when the entry installs `.pc` files (`from = "pkg-config"`): one target `<name>::<pc-stem>` per `.pc` file, translating its `Cflags`, `Libs`, `Libs.private`, `Requires` and `Requires.private` (linking local `.pc` targets or dependencies in `D`'s closure through `find_dependency`);
   - else when it installs header files under `include/` and no static libraries (`from = "headers"`): one `INTERFACE IMPORTED` target `<name>::<name>` with `include`;
   - else when it installs header files under `include/` and exactly one static library (`from = "library"`): one `STATIC IMPORTED` target `<name>::<name>` with `include` and that static library;
   - otherwise `D` is rejected with an error reporting how many headers and static libraries it installed and that it has no `.pc` file.
   If no usable package (and no broken package with targets) remains after probing, `D` is rejected ("installs no CMake package" or "installs no usable CMake package"). When a probe lookup asked for Python's development files (a `Development` component of `FindPython` or `FindPython3`, or `PythonLibs`), the error says so: `mud` builds no Python, and the chosen interpreter's headers and library are outside the store, which a store answer may not reach (pybind11's `pybind11::python_headers`). Where the machine has no such files, or no interpreter was chosen, the lookup fails instead; the error is the same.
9. The result goes into the entry's metadata (including `generated` when step 7 wrote a package).

Boost took one probe of 0.7 seconds for 172 packages.

## Default targets

Which of a package's exported targets are linked, in order:

1. Its `targets` setting, when set. A name that the entry does not export is an error that lists what it does export.
2. If the entry exports exactly one library target, that one. Executables and aliases are not counted.
3. A target named `<X>::<X>`, else `<X>`, compared without regard to case, where `<X>` is the package name, else each of its `find` names in order. Not "any CMake package in the prefix": a prefix can hold several (protobuf installs `utf8_range`, Boost an umbrella), and the spike's two silently wrong picks came from that.
4. Otherwise none.

Rules 2 to 4 give the entry's *default targets* (`default_targets` in `inspect`), stored in its metadata. `inspect` also provides `select_targets` for rule 1 (returning the explicitly named targets after checking them against what the entry exports, or falling back to `default_targets` when `targets` is empty); rule 1 is applied when the package is used, so changing `targets` rebuilds nothing.

A **root or dev dependency** that ends with no target is an error that lists its exported library targets (up to 20, then a count) and shows the `targets = [...]` line to add. Any other package with no target is linked through whatever depends on it.

In the spike the rule chose correctly for 27 of 35 libraries. abseil, zstd, protobuf and boost need `targets`; so do libzmq and libjpeg-turbo for a static link. *To be proven in milestone 1: rule 3 as worded here was checked against the spike's recorded target lists, not run.*

## What the project links

The generated project links the default targets of its dependencies **and of their whole closure**, not only of what the manifest names. An installed static library does not reliably carry its own dependencies (`SDL3_image::SDL3_image-static` names only `SDL3::Headers`). The details are in [generated-cmake.md](generated-cmake.md), "`mud-deps.cmake`".

## Proven and not proven

Everything above ran on one macOS arm64 machine with CMake 4.1.2 and Apple clang, unless marked. Milestone 1 has to prove, with the tests named in [testing.md](testing.md):

| What | How |
|---|---|
| **Linux, all of it.** The hook, the restrictions, the build environment, the checks | The whole test suite and the corpus run on Linux |
| On Linux the compiler searches `/usr/local/include` and `/usr/local/lib` by itself, and no flag like the macOS SDK root removes them | The header check sees the headers. A library linked from `/usr/local/lib` by a bare `-l` is not detected: a known gap |
| The leak checks on Linux, where `/usr` plays the part of the SDK | Corpus run on two machines, as described under "Leak checks" |
| `mud`'s pinned CMake, `RelWithDebInfo`, the root project's C++ standard, commit pinning, locks | Corpus run through `mud` itself |
| The build environment through a whole sweep (the spike inherited the user's environment, less `PKG_CONFIG_PATH`) | Corpus run; a test that sets `CPATH`, `LIBRARY_PATH`, `CMAKE_PREFIX_PATH` and `<Name>_ROOT` to a decoy |
| `FETCHCONTENT_FULLY_DISCONNECTED` and the offline environment in every dependency configure | Corpus run; fixture libraries that call `FetchContent_Populate` and `file(DOWNLOAD)` |
| `CMAKE_POLICY_VERSION_MINIMUM` for all libraries through a full build (configure only in the spike) | Corpus run |
| Staging installs with `DESTDIR` (one library in the spike) | Corpus run |
| Python pinning, `NAMES`, the `store-rejected` path, vendoring by command line, cycles, the shared-library rejection, the installed-files check on `.cmake` and `.pc` only, default-target rule 3 | Hook tests and fixture libraries, one each |
| The Linux system allowlist, the system `.pc` folder, the install-command help | Linux only |
| More than one missing required dependency per pass | Not attempted in milestone 1 |
