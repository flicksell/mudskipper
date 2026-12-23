# Existing CMake projects

Run `mud build` in a project that has a `CMakeLists.txt` and no `mud.toml`, and `mud` builds it as CMake does on this machine: with the libraries, programs and environment you have today. If plain CMake builds the project here, `mud build` should too. It changes no file of the project, and says what the build took from the machine.

You can go on from there in stages, and stop at any stage:

1. **No `mud.toml`:** `mud build`, `mud run`, `mud test` and `mud clean`. Nothing of the machine is withheld.
2. **`mud add <name>`**, one library at a time: that library then comes from `mud`'s store, the rest still from the machine.
3. **A `mud.toml` that names what still comes from the machine, or nothing:** the build is isolated from everything else.

[Adopting mud in an existing project](adopting.md) walks through the stages. The rules are in [contracts/wrapped.md](contracts/wrapped.md) ("Open and isolated builds").

## What is reproducible

| State | From `mud`'s store, pinned in `mud.lock` | From this machine |
|---|---|---|
| No `mud.toml` | What the project declares with `FetchContent` and `mud` builds; the pins stay in `.mud/mud.lock`; to share them, copy it to `mud.lock` beside `CMakeLists.txt` and commit that | Everything else |
| `from-machine = ["*"]` (what `mud add` writes) | `[dependencies]`, and those declarations | Everything else |
| `from-machine = ["OpenSSL", ...]` (what `mud init` writes) | `[dependencies]`, and those declarations | The packages listed, the compiler and the platform |
| No `from-machine` (`mud init --isolated`, `mud new`) | Every library | The compiler and the platform |

In the first two states a build that works here may fail on another machine, or use another version there, exactly as with plain CMake. `mud build` ends with which build it was: `Finished dev in 3.58s, not isolated`, `isolated but for 3`, or `isolated`.

## What works with no `mud.toml`

Run `mud build`, `mud run`, `mud test`, or `mud clean` from the folder containing the project's top-level `CMakeLists.txt`:

```mud
$ mud build
 Configuring wordcount (dev) as CMake does on this machine
    Building wordcount (dev)
[1/4] Building CXX object CMakeFiles/test_wordcount.dir/test.cpp.o
[2/4] Linking CXX executable test_wordcount
[3/4] Building CXX object CMakeFiles/wordcount.dir/main.cpp.o
[4/4] Linking CXX executable wordcount
       Using nothing from this machine but its platform: mud init --isolated keeps it so
    Finished dev in 0.91s, not isolated
$ printf 'one two three\n' | mud run
    Building wordcount (dev)
ninja: no work to do.
    Finished dev in 0.02s
     Running .mud/build/dev/wordcount
3
$ mud test
    Building wordcount (dev)
ninja: no work to do.
    Finished dev in 0.02s
     Testing 1 test
Test project .../wordcount/.mud/build/dev
    Start 1: basic
1/1 Test #1: basic ............................   Passed    0.25 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.26 sec
$ mud clean
    Removing .mud/build
    Removing .mud/gen
    Removing .mud/state.json
    Removing .mud/toolchain
```

How each command behaves without a manifest:

- **Starting folder only:** without a `mud.toml`, `mud` does not walk upward looking for `CMakeLists.txt`. Run it in the folder holding the top-level `CMakeLists.txt`.
- **Nothing outside `.mud/`:** `mud` creates no `mud.toml` and no `mud.lock`, and `.mud/` holds a `.gitignore` of its own, so `git status` stays clean. For an editor, `compile_commands.json` is in `.mud/build/dev/`; with a `mud.toml` it is copied to the project's folder.
- **Your environment, whole:** `PATH`, `CC`, `CXX`, `CXXFLAGS`, `CMAKE_PREFIX_PATH`, `PKG_CONFIG_PATH`, `VCPKG_ROOT` and everything else reach the configure, the build and the tests. The compiler is the one `CC` and `CXX` name, else the one CMake finds first; on Windows `mud` finds Visual Studio itself, so any prompt will do.
- **The project's own toolchain file is used:** the one `CMAKE_TOOLCHAIN_FILE` names, vcpkg's when `VCPKG_ROOT` is set and the project has a `vcpkg.json` or a preset that uses it, or Conan's (see [Adopting mud](adopting.md#vcpkg-and-conan)). Without one, there is none. No configure preset is applied, as with a plain `cmake -S . -B build`.
- **Always Ninja, always `mud`'s CMake:** `mud` configures with `-G Ninja`. A project that builds only with Make or only with Visual Studio's solutions fails with it, as it does with `cmake -G Ninja`. Name another CMake with `MUD_CMAKE`.
- **`Debug` by default:** `CMAKE_BUILD_TYPE` is `Debug`, or `Release` with `--release`; plain CMake leaves it empty.
- **Downloads go through:** the configure may use the network, as with CMake. `mud` counts the `file(DOWNLOAD)` calls that give no hash, because nothing checks what those give: `Using 2 packages from this machine and 1 file its configure downloads, with no hash`.
- **Compiler standard untouched:** `mud` does not force `CMAKE_CXX_STANDARD` on the project; the project's `CMakeLists.txt` keeps its own C++ standard.
- **Old CMake minimums:** `mud` passes `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`, so older projects still configure under CMake 4.
- **Executable selection in `mud run`:** `mud` reads CMake's File API reply for `EXECUTABLE` targets and ignores executables registered as CTest tests (unless every executable is a test). If one remains, `mud run` runs it; if several remain, pass `--bin <target-or-filename>`. Targets marked `EXCLUDE_FROM_ALL` are built on demand when selected with `--bin`.
- **Tests in `mud test`:** runs CTest in `.mud/build/<profile>/` over the project's tests, using each test's own working directory from `add_test`.
- **`build.cmake` ignored:** without a manifest, any file named `build.cmake` belongs to the project and is not included by `mud`.

## What `FetchContent` declarations do

If the project's own CMake calls `FetchContent_Declare` followed by `FetchContent_MakeAvailable` (or uses CPM.cmake 0.40+ with CMake 3.30.3+), `mud` intercepts the declaration, builds the declared git tag/commit or archive through the shared store (`~/.mud/store/`), and answers `FetchContent_MakeAvailable` from the store — with no `mud.toml` required.

With no `mud.toml`, or with `from-machine = ["*"]`, plain `FetchContent` is what `mud` falls back to: when a declared library does not build in the store or with the project, or the project does not configure or build with `mud`'s copies, `mud` configures again and leaves every declaration to CMake. It says so once: ``Using FetchContent for the libraries the project declares, as CMake does: mud's copies do not fit (configuring `ix-base` failed)``. A project with a toolchain file of its own (vcpkg's, say) starts there. What `FetchContent` then fetches is what the project's files name, and is not in the lockfile. `mud clean` makes `mud` try again.

Suppose `CMakeLists.txt` contains:

```cmake
include(FetchContent)
FetchContent_Declare(
  tinymath
  GIT_REPOSITORY https://example.com/tinymath.git
  GIT_TAG v1.0.0
)
FetchContent_MakeAvailable(tinymath)
```

Running `mud run` logs the declaration, builds it into the store, and pins it in `.mud/mud.lock` (or `mud.lock` when `mud.toml` exists) with `declared = true`:

```mud
$ mud run
 Configuring fcproj (dev) as CMake does on this machine
       Using tinymath v1.0.0, declared at CMakeLists.txt:4
 Configuring fcproj (dev) as CMake does on this machine
    Building fcproj (dev)
[1/2] Building CXX object CMakeFiles/fcproj.dir/main.cpp.o
[2/2] Linking CXX executable fcproj
       Using nothing from this machine but its platform: mud init --isolated keeps it so
    Finished dev in 1.73s, not isolated
     Running .mud/build/dev/fcproj
81
```

How `mud` picks source and settings for a `FetchContent` declaration:

- If `mud.toml` lists that library in `[dependencies]` or `[dev-dependencies]`, by its URL or by the declared name, `mud.toml` wins (source and settings).
- If `mud.toml` lists it in `[overrides]`, the override wins without making it a direct dependency.
- If the declared URL matches an entry in the built-in index, `mud` uses the **declared** tag/commit/archive with the **index entry's** build settings.
- If the declared name is that of an index library but the URL is another (textadept declares `lua` from lua.org), the declaration wins: the project was written against that source, so `mud` builds it from there, without the index entry's settings, in that library's place.
- Otherwise, `mud` builds it as a plain CMake library from the declared source.

### Built with the project

Some declared libraries are built inside your project's build, as plain `FetchContent` builds them, instead of in the store. `mud` still fetches the source, pins it in the lockfile and builds offline; it hands that source to `FetchContent` (as `FETCHCONTENT_SOURCE_DIR_<NAME>`), and `FetchContent` adds it as a subdirectory. That happens when:

- **It has no CMake build of its own.** Box2D's samples declare `implot` and `imgui`, which have no `CMakeLists.txt`, and compile their files themselves: the project gets `<name>_SOURCE_DIR`, `<name>_BINARY_DIR` and `<name>_POPULATED`, and no targets. The same holds for an index library that `mud` would otherwise build from a recipe, such as `imgui` or `lua`.
- **The store cannot hold it**: it builds a shared library (the store holds static ones), or it has no install rules or installs no CMake package. `mud` says so once: `Using uvwasi 1a2b3c4d5e in the project's build (it installs a shared library)`.
- **`mud` cannot build it on its own**, often because it needs a setting your CMake makes before the call: flameshot's qhotkey looks up Qt 5 unless the project chose Qt 6. `mud` says what failed, once, and goes on with your project's build.
- **Your CMake changes its targets as your own**, which `mud`'s imported targets do not allow: `target_compile_options(gtest PRIVATE -w)` after `FetchContent_MakeAvailable(googletest)` would fail with `target_compile_options may only set INTERFACE properties on INTERFACE targets`. `mud` reads that error, builds googletest with your project and configures again: ``Using googletest v1.16.0 in the project's build (CMakeLists.txt:105 changes its target `gmock`)``.

Then the library behaves exactly as with `FetchContent`: its targets are ordinary targets, the variables you set before the call reach it, and it is shared or static as your build makes it. Its own `find_package` calls are your project's, so one that the store does not answer prints a `Missing` line with the `mud add` that answers it. The cost is build time: it is built in each project's build folder, for each profile and again after `mud clean`, where a store entry is built once per machine; and the store's leak checks do not cover it, as they do not cover your own code. The choice is recorded in the lockfile entry (`in-tree = true`), so the next build goes straight to it, and `mud tree` marks the library `(FetchContent, built with the project)`.

The store is tried first, because the index entry's settings (which switch off a library's tests, examples or a desktop backend) are often what makes it build in `mud`'s isolated configure, and a store entry is shared by every project. A library listed in `mud.toml` is always built in the store with the settings given there.

`mud clean` keeps `.mud/mud.lock` so pinned declarations are not lost. If you remove the `FetchContent_Declare` from your CMake files, the next completed configure removes its `declared = true` entry from the lockfile.

### Differences from plain `FetchContent`

For a library built in the store:

- **Variables set before `FetchContent_MakeAvailable` do not reach the library.** Because the library is built as an isolated store entry, cache variables set in your `CMakeLists.txt` before the call (such as `set(BUILD_GMOCK OFF)`) do not apply to it. To pass options to that library, list it in `mud.toml` with `options = { ... }`.
- **`SOURCE_SUBDIR` says where the library's `CMakeLists.txt` is**, as for `FetchContent`; one with none there (`SOURCE_SUBDIR _no_build_`) makes `mud` only fetch the source. `GIT_SUBMODULES` is not read for a library built in the store (use `submodules` in `mud.toml`); one built with your project gets the submodules it asks for. Of the submodules the index lists for a library, a declaration of another version gets only those its commit has.
- **Its targets are imported**, so your CMake can link them and set `INTERFACE` properties on them; anything more builds the library with your project (above).

For every library of an isolated build (in an open one CMake does both of these itself, unpinned):

- **`FetchContent_Populate(<name>)` gets the source its declaration names**, pinned in the lockfile like any declaration, through CMake's own `FETCHCONTENT_SOURCE_DIR_<NAME>`: `<name>_SOURCE_DIR`, `<name>_BINARY_DIR` and `<name>_POPULATED` are set, and nothing is built from it. This covers old projects and CPM.cmake before 0.40, in the project and in a dependency. The first configure after a change finds the call and stops; `mud` fetches the source and configures again. A `FetchContent_Populate` that names its source in the call itself, with no declaration, is answered when CPM.cmake made it (a `DOWNLOAD_ONLY` package), through CPM's `CPM_<name>_SOURCE`; any other is not, and the error names it.
- **`ExternalProject` stays blocked** by the offline build environment.

## Downloads during an isolated configure

With no `mud.toml`, or with `from-machine = ["*"]`, the configure downloads what it likes. An isolated configure runs offline, so that the build is reproducible. A `file(DOWNLOAD)` that the project's CMake makes itself is stopped, and so is one in a dependency's configure.

- **With a hash** (`EXPECTED_HASH`, or `EXPECTED_MD5`), into the build folder: `mud` fetches the file once into `~/.mud/downloads/`, checks it against the hash, and puts it where the configure asked for it; CMake then finds it with that hash and does not download it. This is how projects fetch `CPM.cmake` (CPM's `get_cpm.cmake`), so CPM itself works, and the packages it adds reach `FetchContent_MakeAvailable`, which `mud` answers. The hash is in the project's own files, so the build stays reproducible.
- **Without a hash**, or to a folder outside the build folder: when the configure fails because of it, the error names the URL and the file and line that asked: ``configuring `ogre` failed, and mud stopped a download it made: https://github.com/zeux/pugixml/releases/download/v1.15/pugixml-1.15.tar.gz, at CMake/Dependencies.cmake:118``. `mud` cannot check what such a download gives, and CMake downloads it again at every configure, so no setting lets it through in an isolated build. Look for the project's option that uses an installed copy instead (Ogre has `OGRE_BUILD_DEPENDENCIES`), set it under `[cmake] options`, and `mud add` the libraries it then looks up. A download the project only tries and goes on without (arrayfire's check that it is online) is not blamed for a failure that comes later; the `Missing` lines say what is missing instead.

## Variables of CMake's old Find modules

A project written for CMake's Find modules reads variables rather than linking targets: `include_directories(${CURL_INCLUDE_DIR})`, `target_link_libraries(app ${ZLIB_LIBRARIES})`. When `mud` answers `find_package(<Name>)` from the store, it sets those the package's own files left out (`<Name>_FOUND`, `_INCLUDE_DIR`, `_INCLUDE_DIRS`, `_LIBRARY`, `_LIBRARIES`, `_VERSION_STRING`, and the upper-case `<NAME>_` forms where CMake's own module uses them), from the package's targets, so linking the variable carries the include folders and definitions with it. A variable the package's files or the project already set is never changed.

Some projects link a library by a name its installed package does not define: drogon links `jsoncpp_lib`, the name of jsoncpp's shared build, where the store's static copy is `jsoncpp_static`. An index entry's `aliases` say what such a name means. A name with `::` (`PThreads4W::PThreads4W`) is defined by the `find_package` answer, as the library's own package would define it. A plain one (`jsoncpp_lib`, `sodium`, `zlib`) is never made a target, because your project may have a target of that name itself (azerothcore makes its own `zlib` after `find_package(ZLIB)`): at the end of the configure, a link to that name reaches the library's target unless your project has a target called so, which then stays the one linked.

## Libraries the machine does not have

You need not install a library the project asks for: when the index has it, `mud add` supplies it. For example, in a CMake project named `My.App` that calls `find_package(fmt REQUIRED)`, on a machine without fmt:

```mud
$ mud build
 Configuring My.App (dev) as CMake does on this machine
error: `My.App` requires the CMake package `fmt`, which CMake does not find on this machine
  help: install it, or take it from the index: mud add fmt
```

Running `mud add fmt` in that folder creates a `mud.toml` (normalizing `My.App` to `my-app` and moving `.mud/mud.lock` to `mud.lock` if present) and adds `fmt`, without editing `CMakeLists.txt`:

```mud
$ mud add fmt
    Creating mud.toml for `my-app` (named after `My.App`)
      Adding fmt 12.2.1 to dependencies
$ mud run
 Configuring my-app v0.1.0 (dev) as CMake does on this machine
    Building my-app v0.1.0 (dev)
[1/2] Building CXX object CMakeFiles/myapp.dir/main.cpp.o
[2/2] Linking CXX executable myapp
       Using nothing from this machine but its platform: without `from-machine = ["*"]` it stays so
    Finished dev in 0.82s, not isolated
     Running .mud/build/dev/myapp
wrapped ok
```

The `mud.toml` it created:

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

Nothing else comes from the machine here, so the `from-machine` line can go, and the build is isolated: from then on a library that is neither in `[dependencies]` nor the platform's is not found, on any machine.

An optional lookup of a library that is missing gives no error of its own, and the project may then stop with a message of its own (arrayfire's `FFTW not found`) or a compile error (thrift's `openssl/ssl.h: No such file or directory`). `mud` then lists the lookups that found nothing and that the index could answer, the likely cause first, and the help names the first. In an isolated build of thrift:

```mud
$ mud build
 Configuring thrift v0.1.0 (dev)
    Building thrift v0.1.0 (dev)
...
lib/cpp/src/thrift/transport/TSSLSocket.h:27:10: fatal error: openssl/ssl.h: No such file or directory
ninja: build stopped: subcommand failed.
     Missing `OpenSSL` (find_package, optional): mud add openssl
error: building `thrift` failed
  help: mud answered `OpenSSL` "not found": mud add openssl
```

After a configure that failed, every such lookup is listed; after a build that failed, those whose headers or libraries the failed commands could not find. A pkg-config module or a header is matched to the index entry that installs it (`pkg_check_modules(... ncursesw)` gives `mud add ncurses`), and a lookup in the project's own Find module that wraps CMake's is listed as the lookup it wraps. Nothing is added by itself.

You also want a `mud.toml` when you need:

- **CMake cache options** for the project: `[cmake] options = { MY_FEATURE = true }`.
- **A top-level `CMakeLists.txt` in a subfolder:** `[cmake] root = "build/CMakeLists.txt"`.
- **Dependency settings or `[overrides]`:** custom `options`, `subdir`, `submodules`, or `targets` on a library.
- **Working from subdirectories:** once `mud.toml` exists, `mud` walks upward to find the project root from any subdirectory.
- **`mud remove` and `mud update`:** both require a `mud.toml`.

### Mixing `mud.toml` targets with existing CMake targets

In wrapped mode, automatic target discovery (`src/`, `include/`, `tests/`) is **off** by default (`[cmake] conventions = false`) so existing folders never create duplicate targets by surprise.

- To define targets in `mud.toml`, add explicit `[lib]`, `[[bin]]`, or `[[test]]` tables, or set `conventions = true` under `[cmake]`.
- `mud`'s targets exist immediately after the project's first `project()` call, and can link the project's own CMake targets (and vice versa) via `target_link_libraries`.
- `build.cmake` (or `[cmake] script`), when present alongside `mud.toml`, is deferred to the end of the top-level `CMakeLists.txt` (`cmake_language(DEFER CALL ...)`) so it sees both sets of targets.

## Errors you may meet in wrapped mode

In an isolated build, `mud` checks the top-level `CMakeLists.txt` before configuring, and checks `CMAKE_TOOLCHAIN_FILE` and the dependency hook right after `project()`. With no `mud.toml`, or with `from-machine = ["*"]`, only the CMake version, a package CMake does not find, and the project's own failures below are errors.

| Error | Exit | Meaning and fix |
|---|---|---|
| `` `CMakeLists.txt` is beside mud.toml, which has no `cmake.root` `` | `2` | `mud` refuses to guess between native and wrapped mode. Add `root = "CMakeLists.txt"` under `[cmake]` for wrapped mode, or delete `CMakeLists.txt` for native mode. |
| `` `CMakeLists.txt` has no project() call `` | `2` | The top-level `CMakeLists.txt` has no `project()` call outside functions/macros. Run `mud` from the top-level folder (not a subdirectory), or add a `project()` call. |
| `` `CMakeLists.txt:<line>` sets CMAKE_TOOLCHAIN_FILE before project(), which would replace mud's toolchain file `` | `2` | Unconditional `set(CMAKE_TOOLCHAIN_FILE ...)` before `project()` overrides `mud`'s compiler and search restrictions. Remove it or guard it with `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`. |
| `the project replaced mud's toolchain file with <path>` | `2` | A conditional block or included file changed `CMAKE_TOOLCHAIN_FILE` before `project()`. Guard it with `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`. |
| `` `CMakeLists.txt:<line>` sets CMAKE_CXX_COMPILER before project(), which would replace mud's compiler `` | `2` | Same for `CMAKE_C_COMPILER`, `CMAKE_OBJC_COMPILER`, `CMAKE_OBJCXX_COMPILER`. Remove the line and select compilers with `CC` and `CXX`. |
| `` `CMakeLists.txt:<line>` sets CMAKE_PROJECT_TOP_LEVEL_INCLUDES before project(), which would disable mud's hook or target integration `` | `2` | Same for `CMAKE_PROJECT_INCLUDE` and `CMAKE_PROJECT_INCLUDE_BEFORE`, or configure-time `the project disabled or replaced mud's dependency hook`. Remove the line that overwrites the variable. |
| `` `CMakeLists.txt:<line>` sets CMAKE_PREFIX_PATH before project(), which would override mud's search restrictions `` | `2` | Same for `CMAKE_IGNORE_*`, `CMAKE_SYSTEM_IGNORE_*`, `CMAKE_FIND_USE_*`, `CMAKE_FIND_ROOT_PATH*`, and `CMAKE_FIND_FRAMEWORK`. Remove the line or move it after `project()`. |
| `` `CMakeLists.txt:<line>` calls find_package() before project(), before mud's toolchain and hook are loaded `` | `2` | A `REQUIRED` `find_package` before `project()`, where `mud` cannot answer it yet; same for `find_library`, `find_path`, `find_file`, `find_program`, `FetchContent_MakeAvailable`, and `FetchContent_Populate`. Tools are let through (`find_package(Git)`, `find_package(CCache)`, `find_program(... ccache)`), and so is an optional `find_package`, answered "not found" with a warning. Move the call after `project()`. |
| `` warning: `CMakeLists.txt:<line>` looks `<Pkg>` up before project(), where mud cannot answer it: there it is not found `` | `0` | An optional `find_package` before `project()`. It is not found there; after `project()` the same name is answered as usual. Move it after `project()` to have it answered from the store. |
| `` configuring `<proj>` failed, and mud stopped a download it made: <url>, at <file>:<line> `` | `1` | The configure downloads something itself, with no hash `mud` can check, and fails because of it (see "Downloads during the configure"). Set the project's option that uses an installed copy, and `mud add` that library. |
| `` configuring `<proj>` failed `` or `` building `<proj>` failed ``, after `` Missing `<Pkg>` (...): mud add <name> `` lines | `1` | An optional lookup `mud` answered "not found" is the likely cause (see "When `mud add` or `mud.toml` is needed"). Run the `mud add` the help names, or turn the feature off in `[cmake] options`. |
| `` `CMakeLists.txt` requires CMake <min> or newer, and mud's CMake is <version> `` | `1` | The project's `cmake_minimum_required` is newer than `mud`'s CMake. Point `MUD_CMAKE` at a newer `cmake`. |
| `` `<proj>` requires the CMake package `<Pkg>`, which CMake does not find on this machine `` | `1` | The build is not isolated, and the library is not installed. Install it as the project says, or run the `mud add` in `help`. |
| `` `<proj>` requires the CMake package `<Pkg>`, which is in the index `` | `1` | Third-party library needed by `find_package`. Run the suggested `mud add <name>`. |
| `` `<proj>` requires `<Pkg>`, and the index builds `<pkg>` on windows only `` | `1` | The library exists on some systems only ([index](contributing-to-index.md), `systems`): pthreads4w is Windows' pthreads. Look it up only on those systems (`if(WIN32)`), or switch off what needs it. Naming it in `mud.toml` is fine: elsewhere it is left out. |
| `` `<proj>` requires the CMake package `<Pkg>`, which is neither a dependency nor in the index `` | `1` | Third-party library not in the index. Add it with `mud add <name> --git <url>`, or turn off the feature in `[cmake] options`. |
| `` `<proj>` requires `<Pkg>`, a system package that is not installed `` | `1` | Allowlisted platform package (such as `X11` or `Wayland` on Linux) is missing. Run the install command printed in `help`, or disable the feature. |
| `` `<proj>` needs `<program>`, which is not installed `` | `1` | Allowlisted build tool (`flex`, `bison`, `pkg-config`, `perl`, `git`) is missing. Install it using the command printed in `help`. |
| `` `<pkg>` is declared twice with different sources `` | `1` | Two `FetchContent_Declare` calls declare the same package with different URLs or refs. Align them, or pin the package once in `mud.toml`. |
