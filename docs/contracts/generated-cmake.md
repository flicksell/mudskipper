# Generated CMake

Status: Implemented (M1, native mode). Wrapped mode, where the project's own `CMakeLists.txt` is the root and `mud` generates `.mud/gen/mud-targets.cmake` instead of `.mud/gen/CMakeLists.txt`, is specified in [wrapped.md](wrapped.md). A workspace, where one root builds several packages, is specified in [workspace.md](workspace.md), "The generated build".

`gen` turns a `Package`, and a description of what its dependencies export, into the text of these files. It is a pure function: same input, same bytes. It reads no files and runs no processes.

## Files in the project

```
.mud/
  .gitignore                `*`: git leaves the folder alone whatever the project's own says
  gen/CMakeLists.txt        the root CMake file, generated (native mode)
  gen/mud-targets.cmake     the file included after the project's project() (wrapped mode)
  gen/mud-deps.cmake        find_package calls and link targets; only with dependencies
  gen/mud-sources.cmake     what compiles once a source that build.cmake adds too; only with a build.cmake
  gen/mud-commit.cmake      what fills in the commit, in each build; only with a file that has it
  gen/mud-Info.plist.in     the Info.plist of a bundle; only with a program that has `gui`
  gen/mud-machine.cmake     what mud-deps.cmake calls for libraries mud does not build; only with some
  gen/<profile>/            those files for one profile, when a dependency has `profiles`, and the
                            rules of `mud install` (install.md)
  gen/member-<name>/        a member's part of a workspace (workspace.md)
  toolchain/<profile>.cmake the toolchain file (see toolchain.md)
  build/<profile>/          CMake's build directory. <profile> is "dev" or "release"
  build/<profile>/.mud-hook/  what the dependency hook reads and writes (see interception.md)
  state.json                input hash, used to skip regeneration
  moved.json                what each `mud add` took off from-machine (see cli.md, `mud remove`)
  lock                      the project lock (see store.md), and the id of this .mud (below)
  machine-pc/               copies of the machine's .pc files (see interception.md)
  pc/<profile>/             the .pc files mud writes for dependencies that install none, or whose
                            own a project cannot use as they are, and in lib/ copies of the
                            libraries these name (see wrapped.md, "Every lookup of a dependency
                            reaches the store" and the two sections after it)
  targets/<name>/           a build with `--toolchain`: gen/, toolchain/, build/, pc/ and state.json
                            of its own, and toolchain.txt, which says whose it is. <name> is the
                            file's name without its last ending, and `-2` and so on for another
                            file of that name
  host/                     a build for this machine of the project's programs that a build for
                            another system runs (see toolchain.md, "Programs that run on this
                            machine"): gen/, toolchain/, build/, pc/ and state.json of its own
  last-target               the <name> of the last build, when it had one
  src/<profile>/            as root: copies of the sources built with the project (see store.md)
  mud.lock                  wrapped mode without a manifest: the lockfile, when the project's
                            CMake declares dependencies with FetchContent (see wrapped.md)
compile_commands.json       copied from the profile that was built last, and removed when that
                            build compiles nothing; not without a mud.toml
mud.lock                    written when the project has dependencies, or declares them with
                            FetchContent (see lockfile.md, wrapped.md)
```

Nothing else is written in the project, apart from the edits `mud add` and `mud remove` make to `mud.toml`.

### The `.mud` folder

A cloned or unpacked project controls what is in its folder, and could bring a `.mud/` whose files decide what a build runs, or whose links lead `mud` out of the project. So: **`mud` uses a `.mud/` only when it made it, on this machine and for this folder, and what is in it is a cache, never an input.** `util/project_dir.hpp` is the one place that sees to it, before any command reads or writes there:

- **How `mud` knows its own.** When it makes `.mud/` it writes a random id into `.mud/lock`, and the same id into `<home>/projects/`, in a file named after the project's path ([store.md](store.md)). A project cannot know the id, so nothing it brings passes. Another home, a copy of the project and a project that was moved do not pass either: what was built there is built again, as after any change of path.
- **What does not pass is not used.** What `mud` makes itself (the entries above, of the right kind) is removed, links in it with it and never followed, and made again; a status line says so. That is also what happens once to a `.mud/` of a `mud` from before the id. When `.mud/` holds anything else, it may be somebody's: all of it is moved to `.mud.old/` (`.mud.old-2/` and so on when that exists), and a warning names what was found. `lock`, `.gitignore` and `mud.lock` stay where they are.
- **What git tracks there is refused**, exit 1, naming a file, with the help `git rm -r --cached .mud`: a `git pull` writes into a `.mud/` that passes. Git is asked as [store.md](store.md), "Running git", says. A project that git does not track, or a machine without git, has no such files.
- **`mud.lock` is the exception.** A project without `mud.toml` has its lockfile there ([wrapped.md](wrapped.md)). It is read like every lockfile, which is trusted nowhere ([lockfile.md](lockfile.md), "What an entry may do"). One that git tracks is moved beside the project's `CMakeLists.txt`, where a project brings a lockfile, with a status line; it is then committed there.
- **No links.** `mud` makes none there, and no entry of `.mud/` may be a symbolic link, or on Windows a junction, however it is called, but for what a build makes in its own folder: below `build/<profile>/`, `mud` looks at `.mud-hook/` and `.cmake/` only. A link is an error, exit 1, that names it and where it points; `mud` neither follows it nor removes it. `mud clean` removes such links (the link, never what it points at) along with the rest of `.mud/`.
- **Commands that only read** (`status`, `tree`) take a `.mud/` that does not pass for a missing one, and change nothing.

**Limit.** What a tool other than git writes into a `.mud/` that `mud` made is not told from `mud`'s own: an archive unpacked over a project that was built is one. `mud` cannot tell without reading every file at each build, and what it would find is no more than the project's own CMake and sources, which a build runs, can do. After unpacking an archive you did not make over a built project, run `mud clean` before anything else; the user documentation says so (troubleshooting.md).

A file `mud` writes in the project (`compile_commands.json`, `mud.toml`, `mud.lock`, and everything in `.mud/` but `lock`) is written as a new file and renamed into place. A symbolic link where it goes is replaced by the file, never written through. `mud new` and `mud init` refuse to write a starter file through a folder of the project that is a link (`src`, `include`, `tests`).

## Rules for the generated text

1. First line: `# Generated by mud. Do not edit: changes are overwritten. Edit mud.toml or build.cmake.`
2. `cmake_minimum_required(VERSION 3.28)`.
3. No absolute paths, timestamps, user names or host names, but for the shared libraries that `mud install` copies (install.md). The project directory is computed at configure time:
   `get_filename_component(MUD_PROJECT_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)`, with one more `/..` in `host/gen` and two in `targets/<name>/gen`.
   Every source and include path is written as `"${MUD_PROJECT_DIR}/<relative path>"` with `/` separators.
4. Deterministic order: library, then executables sorted by name, then tests sorted by name. Sources sorted by path.
5. Every path and every free-form value from the manifest (defines, the script path, output names, the package version) is quoted and escaped for CMake. Package, target and test names are written bare: they are restricted to letters, digits and `_ . + -`, which need no quoting.
6. `LANGUAGES` lists `CXX` when any target has a C++ source, the package has no sources, it has dependencies or it has an escape-hatch script, and `C` when any target has a C source or there is a script. With both, the order is `CXX C`. Objective-C++ counts as C++, and Objective-C and `.S` as C. Those languages of their own follow the `project()` as `enable_language(OBJC)`, `(OBJCXX)` and `(ASM)`, the first two with the C and C++ way to link a library whole, which CMake does not know for them, and for `.asm`, inside `if(MSVC)`, as `ASM_MASM` or, when the compiler is for ARM64, `ASM_MARMASM`. In a workspace they are in the root's file. A dependency may be written in C++ whatever the package is, and CMake links the C++ runtime only where the language is enabled; a script may add sources of either language.
7. Escaping, in every CMake file `mud` writes, is that of `util/cmake_text.hpp`: `\`, `"` and `$` are backslash-escaped; newline, carriage return and tab become `\n`, `\r`, `\t`. A `;` is escaped as `\;` where the value lands in a CMake list (sources, include directories, defines) and left alone in `include()`. Inside a generator expression a `>` is `$<ANGLE-R>`. A path in `install()` is escaped twice, because CMake writes it as it is into `cmake_install.cmake`.
8. A definition that holds a `#` is written with `target_compile_options` as `"-D<definition>"`, with the same scope, because CMake drops it from `target_compile_definitions`. `cl` has two rules of its own, which generator expressions on the compiler that uses the definition meet: it reads `%%` as `%` and refuses a single one, so each `%` is written twice for it; and it makes the first `#` of a definition a `=`, one in the value too, so a definition with a `#` is written `-DNAME#VALUE` for it. What no compiler can be given (`$<`, `$(NAME)`, a line break, a `\` at the end) is an error where the definition is read ([manifest.md](manifest.md)).

## Structure of `CMakeLists.txt`

In this order:

1. Header comment, `cmake_minimum_required`, policy `CMP0156` set to `NEW` when known (`if(POLICY CMP0156)`), `MUD_PROJECT_DIR`.
2. `project(<pkg> VERSION <version without prerelease> LANGUAGES ...)`.
3. `MUD_PACKAGE_NAME` and `MUD_PACKAGE_VERSION` (the full version, prerelease included). Then settings: `CMAKE_CXX_STANDARD` from `package.cpp`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`, `CMAKE_CXX_SCAN_FOR_MODULES OFF`; the first three for C when `package.c` is set. Module scanning is off because it needs `clang-scan-deps`, which a plain Clang install lacks; it comes back when modules are supported.
4. Output directories: executables in `${CMAKE_BINARY_DIR}/bin`, libraries in `${CMAKE_BINARY_DIR}/lib`. A `[cmake] options` entry of a name this file sets (3, 4, 8 and the variables below) would be hidden by it, and is an error ([manifest.md](manifest.md)).
5. `include("${CMAKE_CURRENT_LIST_DIR}/mud-deps.cmake")` when the package has dependencies in either table. Then, below the comment `# links`, `find_package(<name> REQUIRED)` for each platform package that a `links` names ([manifest.md](manifest.md), "System libraries"), once each and sorted. In a workspace these too are in the root's file, because a target of a lookup is known only in the folder of the lookup and below it.
6. The files that are filled in ([below](#files-that-are-filled-in)), when there are any, and the function `_mud_own_headers`, which gives a target `src/`, and a test `tests/`, for `#include "x.h"` alone: `-iquote` for the files of a C, C++ or Objective-C compiler, and an ordinary include directory for what else reads headers (an assembler, `rc`) and with Visual C++ and `clang-cl`, which have no such flag. A project that includes its own headers with `<x.h>` has ordinary include directories in place of it ([manifest.md](manifest.md), "Include directories"). Then the library, executables and tests, per the target model in [manifest.md](manifest.md). When the package has dependencies: the library links `${MUD_DEP_TARGETS}` (`PUBLIC`, or `INTERFACE` when header-only); every executable links `${MUD_DEP_TARGETS}` `PRIVATE`; every test links `${MUD_DEP_TARGETS}` and `${MUD_DEV_DEP_TARGETS}` `PRIVATE`. `[lib] links` come after them, `PUBLIC` or `INTERFACE`; a program's and a test's own `defines` and `links` are `PRIVATE`.
7. `enable_testing()`, when there are tests or an escape-hatch script, which may add some, and one `add_test(NAME <name> COMMAND test_<name> [<args>] WORKING_DIRECTORY "${MUD_PROJECT_DIR}[/<folder>]")` per test. Then one per `script`, sorted by name, whose command is its words: a file of the project by its whole path, `{bin.<name>}` as `$<TARGET_FILE:bin_<name>>`, or as `bin_<name>` where it is all of the first word, so that CMake puts the emulator of a build for another system before it.
8. `MUD_LIB`, `MUD_BINS`, `MUD_TESTS` and `MUD_TARGETS`. An empty one is written as `""`.
9. `if(MUD_INSTALL)`, the `include` of `"${CMAKE_CURRENT_LIST_DIR}/${MUD_PROFILE}/mud-install.cmake"`, the install rules ([install.md](install.md)). `-DMUD_INSTALL=ON` is on the configure command line for `mud install` alone, and `OFF` for every other command; the file is written for that command too. Not in the form for a package built as a dependency.
10. `include("${MUD_PROJECT_DIR}/<script>")` when the escape-hatch script exists, between the two calls of ["Sources that `build.cmake` adds too"](#sources-that-buildcmake-adds-too).
11. When there are programs or tests, a function `_mud_no_window` and its call, for Visual C++ and `clang-cl` in the `dev` profile. It adds the object of a source of `mud`'s own, `mud-no-window.cpp` (`.c` in a package without C++), to each. The debug runtime of Visual C++ tells of a failed `assert()` and of an exception that nothing catches in a window that waits for an answer; with that source it writes to the standard error output, and the program ends with the status a release build has (0xC0000409), by which `mud run` and `mud test` say what ended it. A handler for `SIGABRT` or a report mode that the program sets itself comes after it and counts. The source is compiled in a target of its own for each (`bin_<name>-no-window`), without the include folders, definitions and options of the project: a header of its own may be called `io.h` or `signal.h`. It is made after the script, and has the runtime library that the program has by then.
12. On Windows, when the project's path has a letter beyond ASCII, `OBJECT_NAME` of each source in the project's folder, its path from there (known to CMake from 4.2 on). CMake names the object of a source outside its own folder by the whole path. A link command that is too long for a command line goes into a file, which CMake writes in UTF-8 and the linker of Visual C++ reads in the machine's code page, so it found no such object (`LNK1104`). Not in the form for a package built as a dependency. A library in a store below such a folder still has its whole path in that file: `MUD_HOME` is then to name another folder ([troubleshooting.md](../troubleshooting.md)).

A package without dependencies gets no `mud-deps.cmake`, no `include` of it and none of those link lines: its generated text is what milestone 0 wrote.

### A program with windows

What `gui = true` of a `[[bin]]` ([manifest.md](manifest.md)) writes, for the version 0.1.0 of `game`:

```cmake
set_target_properties(bin_game PROPERTIES
  WIN32_EXECUTABLE ON
  MACOSX_BUNDLE ON
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_LIST_DIR}/mud-Info.plist.in"
  MACOSX_BUNDLE_BUNDLE_NAME "game"
  MACOSX_BUNDLE_GUI_IDENTIFIER "local.game"
  MACOSX_BUNDLE_BUNDLE_VERSION "0.1.0"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "0.1.0"
  MACOSX_BUNDLE_ICON_FILE "game.icns")
if(MSVC OR "${CMAKE_CXX_SIMULATE_ID}${CMAKE_C_SIMULATE_ID}" MATCHES "MSVC")
  target_link_options(bin_game PRIVATE "LINKER:/ENTRY:mainCRTStartup")
endif()
```

- **The entry point.** For a program without a console the linker of Visual C++ starts the C runtime at `WinMainCRTStartup`, which calls `WinMain`. `mainCRTStartup` prepares the runtime in the same way and calls `main`. Which one a program needs is read from its sources, and those of the package's library, outside comments and strings: with a `WinMain`, `wWinMain` or `_tWinMain` there is no such option and the linker chooses; with a `wmain` it is `wmainCRTStartup`. A library of another package that brings the `WinMain` has to have a `main` too, as those of SDL do; else `build.cmake` gives the program `/ENTRY:WinMainCRTStartup`. MinGW's runtime calls a `main` by itself.
- **`mud-Info.plist.in`** has the keys of CMake's own template, filled in from the same properties, and `NSHighResolutionCapable`: without it macOS blurs the windows of a program in a bundle on a screen with more pixels.

**Where programs are.** `mud` asks for the File API's `codemodel-v2` in every build folder and reads from it where each program is: for `mud run`, for `files`, and for a project with its own CMake files as before. A build folder without the reply, as of an older `mud`, is configured again once.

**`files`** are in no generated file but that of `mud install`. `mud` copies them after Ninja (`driver/beside.cpp`), and keeps in `build/<profile>/mud-files.json` what it copied from where, with the size and time that it had.

## `mud-deps.cmake`

How dependencies reach the project. Two things have to arrive: where each package is installed, and which targets to link.

**Where.** Store prefixes are absolute, differ per machine and differ between `dev` and `release`, so they are **not** in any generated file. The project is configured with the dependency hook ([interception.md](interception.md)); `driver` tells the hook, through `.mud/build/<profile>/.mud-hook/`, about every package of the dependency graph. `mud-deps.cmake` only names packages, and the hook answers each `find_package` from the store. The prefixes are also on the configure command line as `CMAKE_PREFIX_PATH` ([toolchain.md](toolchain.md)).

**Which targets.** `gen` receives, besides the `Package`:

| Field | Contents |
|---|---|
| `finds` | The CMake packages to look up, in order: for each, its name, whether it is looked up in Module mode, and the components to ask for |
| `targets` | The targets every target of the project links |
| `dev_targets` | The targets only tests link, in addition |

`driver` fills these from the dependency graph:

- A package's **link targets** are its `targets` setting, else its default targets ([interception.md](interception.md), "Default targets").
- `targets` is the link targets of every package in the **closure** of `[dependencies]`: the dependencies themselves and everything they were built against, all the way down. An installed static library does not reliably carry its own dependencies, so naming only what the manifest names fails at generate or link time (`SDL3_image` alone: "target not found", then undefined SDL symbols).
- `dev_targets` is the same for the closure of `[dev-dependencies]`, without what is already in `targets`.
- Both lists are in **link order**: a package comes before the packages it was built against; packages with no such relation are in name order. A static link needs that order where the exported targets do not state it.
- `finds` has one entry for every CMake package that owns a target in either list, **dependencies first**, in Config or Module mode as the entry's metadata says ([store.md](store.md)). For a package that loads only with components ([interception.md](interception.md), "Target discovery"), its components are those of its targets in either list, sorted, and the lookup ends with `COMPONENTS` and them: `find_package("SFML" CONFIG REQUIRED COMPONENTS "System" "Window")`.

The file:

```cmake
# Generated by mud. Do not edit: changes are overwritten. Edit mud.toml or build.cmake.
find_package("ZLIB" MODULE REQUIRED)
find_package("PNG" CONFIG REQUIRED)
find_package("fmt" CONFIG REQUIRED)
find_package("Catch2" CONFIG REQUIRED)
set(MUD_DEP_TARGETS "PNG::PNG" "fmt::fmt" "ZLIB::ZLIB")
set(MUD_DEV_DEP_TARGETS "Catch2::Catch2")
```

- Package and target names come from files a library installed, so they are quoted and escaped like any free-form value (rules 5 and 7).
- An empty list is written as `""`.
- **When a dependency has `profiles`** ([manifest.md](manifest.md), "Dependencies of some profiles"), what is looked up and linked differs by profile, and `.mud/gen` is shared by both. The file is then written as `gen/<profile>/mud-deps.cmake`, and included as `"${CMAKE_CURRENT_LIST_DIR}/${MUD_PROFILE}/mud-deps.cmake"`, so that no build changes what the other profile was configured from. In a workspace, what a member links is in `gen/<profile>/member-<name>.cmake`. The other generated files are the same for every profile: a package whose dependencies are all left out still has the `include`, the link lines and both lists, which are empty.
- Every imported target of every package looked up here is visible to `build.cmake`, which can link one that is not a default: `target_link_libraries(test_x PRIVATE GTest::gmock)`. Of a package looked up with components, only the targets those components bring are; a target of another component is named in the dependency's `targets`.
- A `find_package` in `build.cmake` for anything outside the dependency graph and the allowlists is answered "not found", as it would be inside a library, unless mud.toml leaves it to the machine ("What `build.cmake` may do", below).

*To be re-proven on Linux in milestone 1:* link order. The spike linked through the macOS linker, which does not care.

### Libraries that `mud` does not build

For an entry that is `from-machine` or prebuilt ([manifest.md](manifest.md), "Libraries that `mud` does not build") `mud-deps.cmake` includes `mud-machine.cmake`, which is the same text in every project, and calls one of its commands. Each makes the target `mud::<name>`, which is in the two lists after the store's:

```cmake
include("${CMAKE_CURRENT_LIST_DIR}/mud-machine.cmake")
mud_machine_package("openssl" FIND "OpenSSL" "openssl" "OPENSSL" "Openssl" MODULES "openssl" KNOWN "OpenSSL::SSL" "OpenSSL::Crypto")
mud_machine_modules("gtk" "gtk4")
mud_machine_libraries("sockets" "ws2_32")
mud_prebuilt("fmod" INCLUDE "include" LIBS "lib/libfmod.so")
```

- `mud_machine_package` is a macro that calls `find_package` for each name of `FIND` in turn, where the file is included, so that the variables the package sets are there for `build.cmake`. It then looks for the modules of `MODULES`, and chooses the targets.
- The folder of a prebuilt library is absolute and differs between machines, so it is not in the file: the configure passes `-DMUD_PREBUILT_<name>=<folder>`.
- For the lookups the hook is told what `[cmake] from-machine`, `pkg-config-from-machine` and `variables-from-machine` would tell it ([interception.md](interception.md), "Left to the machine"): the names of `FIND`, the modules, and the variables `MUD_FOUND_*`, in which the libraries are found.
- What was found is written to `machine.txt` in the hook folder, a line for each library: its name, whether it is the platform's, its version and its files. What was not found, or gives no target to link, is written to `machine-error.txt`, and the configure stops; `mud` makes its error of that.
- The files found are in `.mud/state.json` with what each was: where its links lead, its size and its time. When one is changed or gone, the project is configured again from an empty cache.

## Files that are filled in

For each template of the package ([manifest.md](manifest.md), "Files to fill in"), before the targets, inside a `block()` so that no variable of it is seen by `build.cmake`:

```cmake
# Files that mud fills in.
block()
  set(PROJECT_VERSION "0.1.0")
  configure_file("${MUD_PROJECT_DIR}/src/version.h.in" "${CMAKE_CURRENT_BINARY_DIR}/filled/src/version.h" @ONLY)
endblock()
```

- There is a `set()` for each name that the templates have and that stands for something of `[package]`, and for no other. The values of `[cmake] options` are in the cache. A `CMAKE_` variable that is not defined stops the configure. Without `@ONLY` when the file has such a name as `${NAME}`.
- `configure_file` has the configure run again when the template changes, and leaves the file alone when its text is the same.
- **What no template makes any more** is removed from `filled/` by each configure: code that includes the old name does not find it, as it would not in a new checkout.
- **The commit** is filled in by the build. The configure writes `filled/src/version.h.in` with everything else filled in, and a custom command runs `mud-commit.cmake`, which writes the file without `.in` when its text is another. It finds the `.git` of the project's folder or of one above it, also of a worktree and of a submodule, and reads `HEAD`, the branch and `packed-refs`. Only a repository of the `reftable` format, which git alone reads, has it run `git rev-parse`, which starts no program that the repository names. Its depfile names the files it has read, and for a branch that is packed the nearest folder in which the next commit makes its file. So Ninja runs it after a commit, a checkout or a `git gc`, and a build with none of these runs nothing and says nothing. Outside git the depfile names the project's folder, so that a `git init` is noticed.
- Every target of the package depends on that command (`mud_commit_<pkg>`), so nothing is compiled before.
- A package built as a dependency has `unknown` for the commit, filled in by the configure, and no such command.

What of the package comes from the text of its files (the names in its templates, which tests include a source of the library, and whether it has `<x.h>` for a header of its own) is in the hash of ["Regeneration"](#regeneration).

## Sources that `build.cmake` adds too

A file that a target has from `mud.toml` or its folder may also be named in `build.cmake`. It is then compiled once, and the build goes on. `gen/mud-sources.cmake` sees to it: `_mud_note_sources()` keeps what each target has before the script, and `_mud_keep_one()` looks at what the script added.

- **Added to the same target**: CMake itself compiles it once.
- **Of a kind that mud 0.1.1 did not compile** (`.m`, `.mm`, `.S`, `.asm`, `.rc`, `.manifest`), added to any target: the script's stays, and `mud`'s own targets give the file up. The documents of 0.1.1 said to add such a file to the program, with its frameworks, and a test, which links the library whole, would now lack those. A library left without a file gets an empty one. A program or test whose only file it was is not built, for the script makes that program itself.
- **C and C++ in another target** is as it always was: compiled in both.
- **What is said**, once for each configure, `mud`'s or Ninja's: ``warning: build.cmake adds `src/window.mm`, which mud compiles without it: remove that from build.cmake``. A member's begins with its name. The functions leave the files in `mud-sources-twice.txt` in the folder of the package's build.
- A target that the script makes in a folder of its own (`add_subdirectory()`) is not looked at. Nor is anything in the form for a package built as a dependency.

## Variables available to `build.cmake`

| Variable | Value |
|---|---|
| `MUD_PROJECT_DIR` | Absolute path of the folder containing `mud.toml` |
| `MUD_PACKAGE_NAME`, `MUD_PACKAGE_VERSION` | From `[package]` |
| `MUD_PROFILE` | `dev` or `release` (passed on the configure command line) |
| `MUD_LIB` | The library target, or empty |
| `MUD_BINS` | List of executable targets |
| `MUD_TESTS` | List of test targets |
| `MUD_TARGETS` | All of the above in one list |
| `MUD_DEP_TARGETS` | The dependency targets every target links. Defined only with dependencies |
| `MUD_DEV_DEP_TARGETS` | The dependency targets only tests link. Defined only with dependencies |
| `MUD_AS_DEPENDENCY` | `TRUE` when the package is built as another project's dependency (below); not defined otherwise. Its executables and tests do not exist then, so a script that changes one guards that part with `if(NOT MUD_AS_DEPENDENCY)` |

## What `build.cmake` may do

`build.cmake` is the escape hatch: ordinary CMake, run at the end of the generated file. What an isolated build keeps from it, and what gives it back:

| In `build.cmake` | Isolated | Given back by |
|---|---|---|
| `find_package` of a package that is no dependency | Not found | Its name in `[cmake] from-machine` |
| `pkg_check_modules` of such a module | Not found | Its name in `pkg-config-from-machine` |
| `find_library`, `find_path`, `find_file`, `find_program` | The platform's only | The variable's name in `variables-from-machine` |
| `$ENV{NAME}`, and the environment of what the build runs | `mud`'s own few variables | `NAME` in `environment`, but for those that say where things are found |
| A program that a command runs by its name | Those of `/usr/bin` and `/bin`; on Windows the user's `PATH` | `find_program` with its variable listed, and the path it gives |
| `FetchContent` | Built by `mud`, pinned | nothing to give back |
| `ExternalProject`, `file(DOWNLOAD)` without a hash | No network | `from-machine = ["*"]` |

**`from-machine = ["*"]` gives all of it back**: the build is then an open one ([wrapped.md](wrapped.md), "Open and isolated builds"), configured and built in the user's own environment, with CMake's own search and the network. `[dependencies]` still come from the store. `Finished` ends with `not isolated`.

`install()` rules, `add_custom_command`, more targets, `enable_language` and `add_subdirectory` work in both. What no setting changes, because the file runs after `project()` and the targets: the generator is Ninja; the build types are `Debug` and `Release`; the compiler is chosen before it (`CC` and `CXX`, or `[cmake] toolchain`); and it reaches the project's targets, never how a library of the store is built, which its entry in `mud.toml` says. A project that needs more than that writes its own `CMakeLists.txt` and names it in `[cmake] root`.

In a workspace, which is configured once, the lists of all members count together, and `"*"` in one opens the whole build.

## `[build]` settings

Applied as `PRIVATE` to every target in `MUD_TARGETS` that compiles something. They are private to the package: a header-only library compiles nothing, so it gets none of them, and they are never passed on to packages that use the library. `[lib].defines` is the way to give users of a library a definition.

`[build]`'s `flags`, `defines` and `links` are written in the same loop as the warnings, the flags after them. Warnings and flags are given to C, C++ and Objective-C files only (`$<COMPILE_LANGUAGE:...>`): `rc` and `ml64` refuse them.

| Setting | GCC, Clang, Apple Clang | MSVC, clang-cl |
|---|---|---|
| `warnings = "none"` | `-w` | `/w` |
| `warnings = "default"` | `-Wall -Wextra` | `/W3` |
| `warnings = "all"` | `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` | `/W4` |
| `warnings-as-errors = true` | `-Werror` | `/WX` |

The choice between the two columns is made in CMake with `CMAKE_CXX_COMPILER_FRONTEND_VARIANT` (`CMAKE_C_COMPILER_FRONTEND_VARIANT` in a package with only C sources), so the generated file is identical for every compiler.

### Visual C++

What other compilers do without being told, the loop tells `cl` and `clang-cl`, inside `if(MSVC)`. Many of the sixty projects of a study ([no-cmake.md](../notes/no-cmake.md)) set each by hand:

| | Projects | What it changes | A project that wants the old way writes |
|---|---:|---|---|
| `/utf-8`, C and C++ | 19 | Sources are read, and strings written, as UTF-8 and not in the code page of the machine that compiles. So the same source is the same program on a Japanese Windows | `[build.windows] flags = ["/source-charset:.1252", "/execution-charset:.1252"]`, with the code page of its files |
| `/Zc:__cplusplus`, C++ with `cl` | 13 | `__cplusplus` says the standard in use and not `199711L`. (`clang-cl` always did) | `flags = ["/Zc:__cplusplus-"]` |
| `_CRT_SECURE_NO_WARNINGS`, C and C++ | 31 | No warning that `fopen` and `strcpy` of the C standard are deprecated | `flags = ["/U_CRT_SECURE_NO_WARNINGS"]` |

- Each is left out when the project's `flags` or `[build] defines` say something about it, so that no two contradict each other.
- The definition has no value, as in the `#define _CRT_SECURE_NO_WARNINGS` that sources have: a second definition of the same text is no warning.
- `NOMINMAX` (16 projects) is not among them: it takes macros away that code may use.
- **They are for the package's own code.** No library that is built by its CMake files or by a recipe gets them, and no build key of one changes. A dependency that is a `mud` project is built as it is in its own project ([manifest.md](manifest.md), "A mud project as a dependency"), so it has them; its generated files are in its key as ever.

## Example

For a package `game` version `0.1.0`, `cpp = 23`, with `include/`, `src/world.cpp`, `src/main.cpp`, `tests/world.cpp`, no dependencies and a `build.cmake`:

```cmake
# Generated by mud. Do not edit: changes are overwritten. Edit mud.toml or build.cmake.
cmake_minimum_required(VERSION 3.28)
if(POLICY CMP0156)
  cmake_policy(SET CMP0156 NEW)
endif()
get_filename_component(MUD_PROJECT_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
project(game VERSION 0.1.0 LANGUAGES CXX)

set(MUD_PACKAGE_NAME "game")
set(MUD_PACKAGE_VERSION "0.1.0")
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Folders that #include "x.h" looks in, and <x.h>, a library's or the system's, does not.
function(_mud_own_headers target)
  foreach(folder IN LISTS ARGN)
    if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" OR
       CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
      target_include_directories(${target} PRIVATE "${folder}")
    else()
      string(REPLACE ">" "$<ANGLE-R>" folder "${folder}")
      set(compiled "$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>")
      target_compile_options(${target} PRIVATE "$<${compiled}:-iquote${folder}>")
      target_include_directories(${target} PRIVATE "$<$<NOT:${compiled}>:${folder}>")
    endif()
  endforeach()
endfunction()

add_library(game STATIC
  "${MUD_PROJECT_DIR}/src/world.cpp"
)
add_library(game::game ALIAS game)
target_include_directories(game
  PUBLIC "${MUD_PROJECT_DIR}/include"
)
_mud_own_headers(game "${MUD_PROJECT_DIR}/src")

add_executable(bin_game
  "${MUD_PROJECT_DIR}/src/main.cpp"
)
set_target_properties(bin_game PROPERTIES OUTPUT_NAME "game")
_mud_own_headers(bin_game "${MUD_PROJECT_DIR}/src")
target_link_libraries(bin_game PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,game>")

add_executable(test_world
  "${MUD_PROJECT_DIR}/tests/world.cpp"
)
_mud_own_headers(test_world "${MUD_PROJECT_DIR}/src" "${MUD_PROJECT_DIR}/tests")
target_link_libraries(test_world PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,game>")

enable_testing()
add_test(NAME world COMMAND test_world WORKING_DIRECTORY "${MUD_PROJECT_DIR}")

set(MUD_LIB game)
set(MUD_BINS bin_game)
set(MUD_TESTS test_world)
set(MUD_TARGETS game bin_game test_world)
# [build] warnings = "default"
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  set(_mud_warnings /W3)
else()
  set(_mud_warnings -Wall -Wextra)
endif()
foreach(_mud_target IN LISTS MUD_TARGETS)
  target_compile_options(${_mud_target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:${_mud_warnings}>")
  if(MSVC)
    target_compile_options(${_mud_target} PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8> $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/Zc:__cplusplus>)
    target_compile_definitions(${_mud_target} PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:_CRT_SECURE_NO_WARNINGS=>)
  endif()
endforeach()

if(MUD_INSTALL)
  include("${CMAKE_CURRENT_LIST_DIR}/${MUD_PROFILE}/mud-install.cmake")
endif()

include("${MUD_PROJECT_DIR}/build.cmake")

# In a dev build with Visual C++: a program that aborts says so and ends, and opens no window
# that waits.
function(_mud_no_window)
  if(NOT MSVC OR NOT MUD_PROFILE STREQUAL "dev")
    return()
  endif()
  file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/mud-no-window.cpp" CONTENT [=[
#include <crtdbg.h>
#include <intrin.h>
#include <io.h>
#include <signal.h>
static void __cdecl mud_aborted(int signal_number) {
  (void)signal_number;
  _write(2, "\n", 1); // after `abort() has been called`, which does not end its line
  __fastfail(7); // FAST_FAIL_FATAL_APP_EXIT, as abort() does in release
}
static int __cdecl mud_no_window(void) {
  _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
  _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
  signal(SIGABRT, mud_aborted);
  return 0;
}
#pragma section(".CRT$XIU", long, read)
__declspec(allocate(".CRT$XIU")) int(__cdecl* mud_no_window_first)(void) = mud_no_window;
]=] @ONLY)
  foreach(program IN LISTS MUD_BINS MUD_TESTS)
    set(own "${program}-no-window")
    add_library(${own} OBJECT "${CMAKE_CURRENT_BINARY_DIR}/mud-no-window.cpp")
    set_target_properties(${own} PROPERTIES INCLUDE_DIRECTORIES "" COMPILE_DEFINITIONS ""
      COMPILE_OPTIONS "")
    get_target_property(runtime ${program} MSVC_RUNTIME_LIBRARY)
    if(runtime)
      set_target_properties(${own} PROPERTIES MSVC_RUNTIME_LIBRARY "${runtime}")
    endif()
    target_sources(${program} PRIVATE "$<TARGET_OBJECTS:${own}>")
  endforeach()
endfunction()
_mud_no_window()

if(CMAKE_HOST_WIN32 AND MUD_PROJECT_DIR MATCHES "[^ -~]")
  # The linker cannot read every letter of this folder's path: objects are named without it.
  foreach(_mud_target IN LISTS MUD_TARGETS)
    get_target_property(_mud_sources ${_mud_target} SOURCES)
    foreach(_mud_source IN LISTS _mud_sources)
      cmake_path(IS_PREFIX MUD_PROJECT_DIR "${_mud_source}" _mud_own)
      cmake_path(IS_PREFIX CMAKE_BINARY_DIR "${_mud_source}" _mud_generated)
      if(_mud_own AND NOT _mud_generated)
        file(RELATIVE_PATH _mud_name "${MUD_PROJECT_DIR}" "${_mud_source}")
        set_source_files_properties("${_mud_source}" PROPERTIES OBJECT_NAME "${_mud_name}")
      endif()
    endforeach()
  endforeach()
endif()
```

The golden tests, not this example, are the byte-exact reference. If the two disagree on spacing, the golden tests win; if they disagree on meaning, this document wins.

## A package built as a dependency

When a project depends on a native `mud` project ([manifest.md](manifest.md), "A mud project as a dependency"), the dependency engine writes this form of its build into the entry's scratch folder `<home>/build/<name>-<key16>.src/` and configures that folder like any dependency's ([store.md](store.md), "Building an entry"). `gen::generate_installable` writes it from the package and the links of the library's own closure, as `driver` computes them for a project: `finds`, `targets`, no `dev_targets`.

| File | Contents |
|---|---|
| `CMakeLists.txt` | The native file above, with the differences below |
| `mud-deps.cmake` | As above, when the package has `[dependencies]` |
| `<name>-config.cmake` | `include(CMakeFindDependencyMacro)`, one `find_dependency("<find>" CONFIG|MODULE [COMPONENTS ...])` per entry of `finds` in the same order, then one `find_dependency(<name>)` per platform package that the library links, then `include("${CMAKE_CURRENT_LIST_DIR}/<name>-targets.cmake")` |

Differences from the native file:

1. `MUD_PROJECT_DIR` is not computed: the configure passes `-DMUD_PROJECT_DIR=<the package's folder>`, and the file stops with an error when it does not name a folder. It passes `-DMUD_PROFILE=<profile>` as a project's own does, with the profile of the project that uses the library; a wrapped `mud` project built as a dependency gets that too.
2. `set(MUD_AS_DEPENDENCY TRUE)` after `MUD_PACKAGE_VERSION`.
3. Only the library: no executables, no tests, no `enable_testing()`; `MUD_BINS` and `MUD_TESTS` are `""`; `[dev-dependencies]` are left out. A `shared` library is `STATIC`.
4. Public include folders are `"$<BUILD_INTERFACE:${MUD_PROJECT_DIR}/<folder>>"`, those with files that are filled in `"$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/filled/<folder>>"` too, which are installed after the others, followed by `"$<INSTALL_INTERFACE:include>"`.
5. After the library's link line: `target_compile_features(<name> PUBLIC|INTERFACE cxx_std_<cpp>)` when the library has C++ sources or none, and `c_std_<c>` as well when it has C sources and `package.c` is set. A user of the library is then compiled with at least its standard.
6. After the `[build]` loop and before the script:

```cmake
include(CMakePackageConfigHelpers)
install(TARGETS <name> EXPORT <name>-targets
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib
  RUNTIME DESTINATION bin
)
file(REAL_PATH "${MUD_PROJECT_DIR}/<folder>" _mud_include)   # these three per public include folder
string(REGEX REPLACE [==[([\"$])]==] [==[\\\1]==] _mud_include "${_mud_include}")
install(DIRECTORY "${_mud_include}/" DESTINATION include PATTERN ".*" EXCLUDE)
install(EXPORT <name>-targets NAMESPACE <name>:: DESTINATION lib/cmake/<name>)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/<name>-config-version.cmake"
  VERSION <version without prerelease> COMPATIBILITY AnyNewerVersion)
install(FILES
  "${CMAKE_CURRENT_LIST_DIR}/<name>-config.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/<name>-config-version.cmake"
  DESTINATION lib/cmake/<name>
)
```

CMake installs a symbolic link as a link, which leads nowhere from the store. So the engine puts what each link in a public include folder leads to in its place, a file or a folder with all below it, before the entry is checked; it does the same for a `sources` recipe ([backends.md](backends.md)). A link that leads out of the library's source folder is an error: a library is built from its own folder, and an edit elsewhere would not be noticed. The folder itself may be a link too: it is installed by its real path, escaped by rule 7.

The entry so installed is an ordinary CMake package: target discovery finds `<name>::<name>`, which the default-target rule chooses ([interception.md](interception.md)). Golden cases with an `expected-dependency/` folder pin these files; `tests/golden/prove.py` builds and installs each and links a consumer against what it installed.

## Regeneration

`driver` computes a hash of: the project folder's path, the manifest bytes, the lockfile bytes, the sorted list of discovered source paths, the library's public include directories, the names in the files that are filled in, which tests include a source of the library, whether a file has `<x.h>` for a header of the project, whether the script file exists, for `mud install` that it is one and the headers and licence files it installs, the profile name, the `mud` version, the running `mud` program's path, size and modification time (a rebuilt `mud` keeps its version and may write other files), the environment variables that choose the compiler and the index (`CC`, `CXX`, `DEVELOPER_DIR`, `MUD_REGISTRY`), in wrapped mode the variables of [wrapped.md](wrapped.md), "Configured again", the names and bytes of the files of the index in use (the `*.toml` files of `MUD_REGISTRY`'s folder, or the embedded ones; read, not parsed), the CMake executable's path and version, the Ninja executable's path, and `mud`'s home folder. It is stored in `.mud/state.json`, together with the store prefixes the build used, the DLLs among them, the fingerprint of each `path` dependency's folder, and what the dependencies took from the machine with its identity then (`machine`).

- Hash unchanged, the build directory has `build.ninja` (and a File API reply in wrapped mode), every one of those store entries still has its `.mud-meta.json`, and every `path` dependency's folder has the fingerprint recorded with them ([store.md](store.md), "Path sources"), and what the dependencies took from the machine is what it was ([store.md](store.md), "Libraries of the machine"): skip dependencies and generation and go straight to the build. No compiler is looked for: CMake keeps the one a build folder was configured with. On Windows the build runs in the environment of Visual Studio it was configured in, from `mud`'s copy ([toolchain.md](toolchain.md)), named in the state by profile (`msvc_environment`); without that copy, or with its toolset gone, the compiler is looked for as on a first build.
- Otherwise: make the dependencies exist ([cli.md](cli.md), "Dependencies in `build`, `run` and `test`"), which may rewrite the lockfile; compute the hash again from the new bytes; regenerate, writing each file only when its bytes differ, so an unchanged file does not trigger a CMake reconfigure. The profile is configured again when its completed-configure stamp, the SHA-256 of the configure command (which names the hook file by its content), the CMake version, the toolchain file's text, the generated files' text and those variables of the environment, differs from the one recorded.
- Before configuring, `driver` forgets both the profile's completed-configure stamp and its recorded store prefixes, and removes `CMakeCache.txt` from the build directory (leaving compiled object files intact) whenever the set of store entries behind the dependencies changes, the `.pc` files `mud` wrote for the project change (FindPkgConfig keeps what a module gave, with the paths of its libraries), an entry has gone from `from-machine`, `pkg-config-from-machine` or `variables-from-machine`, or there is no completed configure on record (whether or not the project has dependencies now), so CMake does not reuse cached paths from old store entries, from the machine or from an interrupted configure. A toolchain change, a moved project folder, or a removed `[cmake].options` entry that cannot be unset with `-U` resets the whole build directory instead.

- **A clock that was set back.** Ninja compares times. When the last build was made at a time that is still to come (`.ninja_log` is newer than a file written now, by more than 2 seconds), an edit made now looks older than what was built before it, and would be left out. The profile's build folder is then deleted, with a warning, and everything of the project is built again.
- **A build that fails while a store entry lacks a file** ([store.md](store.md), "After an interruption") resolves the dependencies again, which builds that entry, and goes on.

The whole of this runs under the project lock.

Because `mud` discovers source files itself, adding or removing a source file changes the hash and needs no manual step from the user.

## Project configure isolation

Every project configure (both native and wrapped mode, including `build.cmake`) runs with the dependency hook, the toolchain search restrictions, the clean build environment, `-DCPM_USE_LOCAL_PACKAGES=ON`, `-DFETCHCONTENT_FULLY_DISCONNECTED=ON`, and the offline environment of [interception.md](interception.md) (`HTTP_PROXY`, `HTTPS_PROXY`, `ALL_PROXY` and lower-case equivalents set to `http://mud-offline.invalid:99999`, `GIT_ALLOW_PROTOCOL=file`, `GIT_CEILING_DIRECTORIES=<home>`). `[cmake].options` are validated against `mud`'s reserved variables and passed before `mud`'s own `-D` arguments. A required `find_package` or `FetchContent_MakeAvailable` lookup that is not provided fails with the `mud add` diagnostic.

What a project's own configure is **not** protected from: the three dependency leak checks of [interception.md](interception.md) (cache check, header check, and installed-files check) do not run on the project itself and stay out of scope; the offline environment is not a network sandbox (a script or tool that opens a connection directly without using proxy or git settings is not stopped); and Linux bare `find_library` / `-l` platform-root limits are those of [interception.md](interception.md).

## Long object paths

The generated `CMakeLists.txt` lives in `.mud/gen/` while the sources live outside it, so CMake names each object file after the source's full absolute path. Object paths are therefore about twice as long as usual, which matters only on Windows and its 260-character limit. For a dependency, `mud` configures again with CMake's short names when CMake warns that a path is too long ([store.md](store.md), "Building an entry"). A project's own build keeps the long names: there CMake replaces the part of a name that would pass its limit (`CMAKE_OBJECT_PATH_MAX`, 250 characters) with a hash, and warns when the folder alone is too long.

**How long a project's path can be on Windows.** The longest path below a small project is not one `mud` names: it is CMake's check of the compiler, `\.mud\build\dev\CMakeFiles\CMakeScratch\TryCompile-<6>\CMakeFiles\cmTC_<5>.dir\testCXXCompiler.cxx.obj`, 107 characters, of which only `\.mud\build\dev` is `mud`'s. So a project's path can have 152 characters, and 148 with `--release`, whose folder has a longer name. A build with `--toolchain` is in `targets\<name>\` as well, and has that much less. The longest that has a name of `mud`'s in it, an object file of the project, has 94, so shorter names there would gain nothing. The user documentation says 145. `tests/first_hour/sessions.py`, part `paths`, finds the number on a machine.
