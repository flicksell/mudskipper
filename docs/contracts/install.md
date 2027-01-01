# Installing what was built

Status: Implemented, the first step. `mud install --prefix <folder>` puts the programs of a project, or its library with what others need to use it, into a folder: a system's, a package's, or one of its own. It has no key of its own in `mud.toml`; what `files` and `gui` of a `[[bin]]` ([manifest.md](manifest.md)) say holds here too.

```
$ mud install --prefix /opt/greet
```

`driver/install.cpp` runs it, by `cmake -P` on the `cmake_install.cmake` of each folder that is installed. The rules are CMake's own `install()` commands, in a file that `gen/install.cpp` writes and that only this command switches on.

## 1. The command, and what goes where

```
mud install --prefix <folder> [--profile <name>] [-p <member>]... [-j <n>] [--toolchain <file>]
```

- **`--prefix` has no default.** Without it the command is a usage error, exit 2: nothing is written outside the project unless its place was named. A relative one is from the current folder.
- It builds first, as `mud build` does.

| What | Where |
|---|---|
| Programs | `bin/` |
| Their `files` | Beside them: `bin/` |
| A program with `gui`, on macOS | `<name>.app`, whole, at the top of the prefix |
| The library | `lib/`; a DLL in `bin/`, with its import library in `lib/` |
| Public headers | `include/`, as they are below each public include folder |
| The CMake package | `lib/cmake/<name>/` |
| The `.pc` file | `lib/pkgconfig/<name>.pc` |
| Shared libraries of the store that a program, or the project's shared library, loads | `lib/<name>/`; on Windows `bin/` |
| Licence files | `share/licenses/<name>/` |

- **`lib`, never `lib64`** or `lib/<processor>`: the same on every system, and searched by CMake everywhere.
- **Tests are not installed.**
- **A static library without public headers, in a package with programs, is not installed**, nor a CMake package or a `.pc` file of it: it is the code in `src/` that the programs share, and they have it inside.
- **Headers** are every file below a public include folder, one that is filled in ([manifest.md](manifest.md), "Files to fill in") as the build wrote it and without its template, but hidden ones and sources that are compiled (`.c`, `.cc`, `.cpp`, `.cxx`, `.c++`, `.m`, `.mm`). Where the folder is the project's own (`include = ["."]`), only files that end as a header does (`.h`, `.hh`, `.hpp`, `.hxx`, `.h++`, `.inl`, `.ipp`, `.tpp`, `.inc`), outside `tests/` and hidden folders; an earlier install into the project's folder would be among them, so the prefix belongs outside it. A link is installed as the file it leads to. A header that `build.cmake` generates is for `build.cmake` to install.
- **Licence files** are the files at the project's root (the member's, in a workspace) whose names start with `LICENSE`, `LICENCE`, `COPYING`, `COPYRIGHT`, `NOTICE` or `UNLICENSE`, in either case, but for sources and headers. Those of the libraries inside a program are not collected.
- **Files beside a program** are the same as after a build, the project's own and not what a program has changed beside itself. They go into `bin/` and not into `share/`, so that the program finds them as it does in the build. In a prefix that many programs share (`/usr/local`), a folder `bin/assets` is in everybody's way: such a program belongs in a prefix of its own, or installs its files with `install()` and knows where they are.
- **A bundle** is installed as it was built, with what is in it, and goes to the top of the prefix, where CMake's projects have theirs: `--prefix /Applications` puts it where applications are. It is whole in itself, so that it can be dragged somewhere else: the shared libraries that it loads, of the store and of the project, are in its `Contents/Frameworks` (3, below).

Example, a program: `bin/hello`, `share/licenses/hello/LICENSE`.

## 2. The library, for builds without `mud`

A project that builds with CMake writes

```cmake
find_package(greet 1.2 REQUIRED)
target_link_libraries(app PRIVATE greet::greet)
```

and one that does not asks `pkg-config --cflags --libs greet`.

**The CMake package** is `<name>Config.cmake`, `<name>ConfigVersion.cmake`, `<name>Targets.cmake` and a `<name>Targets-<build type>.cmake` for each profile installed. The targets are CMake's export of the library as it was built, so what `build.cmake` set on it for its users (definitions, options, a `SOVERSION`) is there. The library gives its users its language standard, as a member and a dependency do ([generated-cmake.md](generated-cmake.md)). Compatible is a version with the same first number, or the same first two while the first is 0.

**Its own dependencies are found where the user of the package has them.** The config calls `find_dependency(<name>)` for each library that the project's `[dependencies]` name and that the library's target still links after `build.cmake`. No path, no version (the versions it was built with are in a comment), and no `CONFIG`: a distribution may have a library only by CMake's own Find module. What those need in turn is for their own packages to say, so the targets of the rest of the closure, which the library links in `mud`'s build, are not in the export.

| The dependency | In the config | In the `.pc` file |
|---|---|---|
| Installs a CMake package | `find_dependency` of it, with the components linked | The module it installs, in `Requires`; without one, `-l<library>` |
| Installs a `.pc` file and no CMake package (`mud` wrote one, or it has a `commands` recipe) | `pkg_check_modules`, and its target made from that when the user's build has none | The module |
| Has neither: `mud` builds it from its sources, or wrote its package | Its CMake package when the user has one; else `find_path` and `find_library`, by a header and the library's name | `-l<library>`, or nothing when it is headers only |
| Is taken from this machine (`from-machine = true`) | `find_dependency` of the package that was found, `pkg_check_modules` of its modules, or the names in `libs`. The export links the real targets, not `mud::<name>` | Its `pkg-config` modules, or `-l<name>`; else a warning |
| Is prebuilt (`path` with `libs`) | Nothing, and a warning: nobody else can find it | Nothing |
| Another `mud` project | `find_dependency` of it: it is installed the same way | Its name |
| A package of the platform that `links` names, or `build.cmake` (`Threads::Threads`, `OpenGL::GL`) | `find_dependency` of the part before the `::`, when a package of that name was found | `-pthread` for `Threads::Threads`; else a warning |
| A bare name or a flag (`m`, `ws2_32`, `-framework Cocoa`) | As it is | `-l<name>`, or as it is; a framework as `-Wl,-framework,Cocoa` |

A dependency that is not there leaves the package not found, with a message that names it. A library links everything in `[dependencies]` for its users too, since `mud` cannot know which of it the headers use. One whose headers use none of it says so in `build.cmake`, and the package then asks for nothing. For a static library that works only for libraries of headers alone:

```cmake
set_property(TARGET ${MUD_LIB} PROPERTY INTERFACE_LINK_LIBRARIES "")
```

**Static and shared.** `[lib] type` decides. The `.pc` file of a static library has what it links in `Requires` and `Libs`, because nobody passes `--static` for a library that has no shared form; that of a shared one in `Requires.private`, for the headers alone. On macOS a shared library is named `@rpath/lib<name>.dylib`, so a program linked with pkg-config needs a run path; CMake sets one itself.

**Debug and release.** Both can be installed into one prefix, and with Visual C++ a user needs both. The library of a `dev` install has a `d` at the end of its name (`DEBUG_POSTFIX`, unless `build.cmake` or `CMAKE_DEBUG_POSTFIX` in `[cmake] options` sets another), and its `.pc` file is `<name>d.pc`. CMake chooses by the build type.

**A library that `build.cmake` adds** and that the project's own links is part of what users link, and CMake stops with `is not in any export set` until it is installed too. The export set is `<name>Targets`:

```cmake
install(TARGETS helper EXPORT greetTargets ARCHIVE DESTINATION lib)
```

## 3. Libraries of the store

A static library is inside the program. A shared one (`options = { BUILD_SHARED_LIBS = true }`) is copied, or the program would start on this machine only:

```
  Installing lib/viewer/libfmt.so.12.2.1: a shared library, loaded from there
```

- **In a folder of the project's own**, `lib/<name>/`, as distributions do for private libraries. In `lib/` it would take the place of the system's copy, or of another project's.
- **All of those in the closure of `[dependencies]`**, those of the members it uses among them, needed or not: nothing in a build says what a program loads while it runs. With the links beside each (`libfmt.so.12`), which only `-v` lists.
- **Run paths.** Programs get `$ORIGIN/../lib/<name>`, and `$ORIGIN/../lib` when the project's own library is shared; the project's library gets `$ORIGIN/<name>`; a copy gets `$ORIGIN` in the place of the store's folders. On macOS the same with `@loader_path`, and names that are a path into the store become `@rpath/<file>`.
- **On Windows** they go into `bin/`, beside the programs.
- **Of a bundle** they go into its `Contents/Frameworks`, with the shared libraries of the project and of the members it uses. Its run path is `@loader_path/../Frameworks` alone. They go to `lib/<name>/` as well only when another program, or the project's shared library, loads them.
- **Not for a static library without programs**: its users bring their own.
- A library that finds files by its own place (Qt's plug-ins) is copied without them.

**Libraries of the machine are not copied** (`from-machine = true`, [manifest.md](manifest.md), "Libraries that `mud` does not build"): they are the system's to provide. A line names each that is not the platform's, unless only static archives of it were linked, which are inside, or it is a library that Apple's SDK has a stub of, which every Mac has:

```
     Leaving openssl out: it is this machine's (/opt/homebrew/lib), and has to be installed wherever this is used
```

Nothing is said of what `build.cmake` finds there itself. **Shared libraries among prebuilt files** (`path` with `libs`) are copied as those of the store are.

## 4. The profile

`release`, unless `--profile dev`. `mud build` followed by `mud install` therefore builds the project a second time, in the other profile. The build folder is that of `mud build --release`. The install rules are configured only for this command (`MUD_INSTALL`), so that a project whose library cannot be exported still builds; going from one command to the other configures again and compiles nothing.

## 5. What `build.cmake` can add

CMake's `install()` commands in `build.cmake` are honoured, with destinations relative to the prefix:

```cmake
install(DIRECTORY "${MUD_PROJECT_DIR}/assets" DESTINATION share/greet)
```

The generated rules run first, then the project's, in the order written: a file that both install is the project's, and an `install(CODE ...)` that signs a bundle finds it finished. But a program with `gui` whose `MACOSX_BUNDLE` `build.cmake` turns off is known for a plain one only at the end, and is installed last, into `bin/`. What `build.cmake` changes on a target (its name, its properties) counts for the generated rules, which are worked out at the end of the configure.

**A project with its own `CMakeLists.txt`** has its own rules: `mud install` builds it and runs those, and adds nothing. A program of it that loads a shared library of the store keeps no run path to it; a warning says so. Without a rule it is an error, as is a `mud.toml` project with nothing but tests.

**A workspace.** At its root every member is installed, in a member's folder that one; `-p` chooses. Of a member that is only used by those, the library is installed when it is a shared one, or when one of them installs a library, whose package looks it up.

## 6. `DESTDIR`, moving, and taking away

- **`DESTDIR`** is CMake's: with it in the environment, everything is written below `$DESTDIR<prefix>`, and nothing that is installed names it.
- **The tree can be moved.** No installed file names the build folder, the store or the prefix: the CMake package and the `.pc` file go by their own place, and run paths are relative. `tests/e2e/test_install.py` searches every installed file. What a compiler puts into its output is the exception: `__FILE__` in the project's own code, the debug information of a `dev` install, and with Visual C++ the path of each object file, which is in a static library and not in a program linked with it.
- **No command to uninstall.** The list of what was written is `.mud/build/<profile>/install_manifest.txt`, one absolute path in each line, as CMake writes it. A prefix of its own is deleted as a folder; in a shared one, a package manager is what keeps such lists, and `DESTDIR` is what it needs.
- **What an earlier install left** is taken away by the next one of the same project, or the same members, in the same profile into the same place: a file that it put there, that this one does not have, and that is as it was put there (its size and its time). One that somebody has changed stays, and so does one that other members of the workspace put there. The folders that this leaves empty go too. What was installed is written down in `.mud/build/<profile>/mud-installed/`, so after `mud clean` the next install knows of none. `-v` names each file.

## 7. Not now

`mud package` would first make **an archive**, `<name>-<version>-<system>-<processor>.tar.gz` (`.zip` on Windows). It is this command with an empty prefix below `.mud/`, and the tree packed: it needs that the tree can be moved (6) and that programs bring their libraries (3), which hold here. A `.deb` needs `DESTDIR` with `--prefix /usr`, and a list of what the platform must have. An installer, and a bundle that others can open without a warning, need a signature.

## Files

| File | Contents |
|---|---|
| `.mud/gen/<profile>/mud-install.cmake` | Data about the package (its public folders, its direct dependencies, the shared libraries to copy), then the rules, `src/gen/mud-install.cmake`, the same for every package. In a workspace `member-<name>-install.cmake`. The one generated file with absolute paths: those of the libraries to copy |
| `.mud/build/<profile>/mud-install/` (below `member-<name>/` in a workspace) | The config and `.pc` files before they are installed, and `warnings.txt`, what the rules have to say to the user |

The generated `CMakeLists.txt` includes the first before `build.cmake`, `if(MUD_INSTALL)`.

## What it prints

After the lines of the build, one line for the prefix, with the members that were chosen in a workspace, one for each file, or for each folder of `include/`, `lib/cmake/`, `share/` and `bin/` with the number of files, one for a bundle, and the libraries that were copied with why. `-v` lists every file.

| Error | Exit |
|---|---|
| No `--prefix` | 2 |
| The prefix, or a folder below it, cannot be written: with CMake's words, and that `DESTDIR` gives a tree to copy as an administrator | 1 |
| Nothing to install | 1 |
