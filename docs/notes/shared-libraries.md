# Libraries built as shared ones

How `mud` builds a library as a shared one (`.so`, `.dylib`, `.dll`), why it is done this way, what the first step covers and what is left. The rules are in the contracts: [interception.md](../contracts/interception.md) ("Shared libraries"), [store.md](../contracts/store.md), [wrapped.md](../contracts/wrapped.md).

Static stays the default. A static library gives a program that starts anywhere and needs nothing arranged. A shared one is for those who need it: a library loaded while the program runs (SDL3 loads libusb), a licence that asks for it (LGPL: Qt, libusb, FFmpeg), a library that several programs or plug-ins of one application must have one copy of.

## How a user asks

With the word CMake has for it, on the library:

```toml
[dependencies]
fmt = { version = "12.2.1", options = { BUILD_SHARED_LIBS = true } }
```

There is no new key. `options` are CMake cache variables, `BUILD_SHARED_LIBS=OFF` is a documented default that `options` may change, and an entry that changed it was refused until now, so nothing that worked means something else. The option is an option in every other way as well: a system table may hold it (`[dependencies.fmt.linux]`), `[overrides]` may, `mud.toml` wins over the index.

`mud` reads it as "the shared one, however this library spells that". So:

- The options a library names for its own linkage (`ZLIB_BUILD_SHARED`, `ZSTD_BUILD_STATIC`) are switched the other way round by trimming: `SHARED` on, `STATIC` off.
- `<Name>_USE_STATIC_LIBS`, which CMake's Find modules read, is turned off where the index has it on (zlib).
- A library that installs no shared library all the same is an error. A user who asks for one for its licence must not get a static one without a word.

**The whole build at once** is not offered. `BUILD_SHARED_LIBS` in `[cmake] options` stays what it is in CMake: how the project's own libraries are built. One switch for every library would ask for shared builds that nobody has built yet, of hundreds of libraries, to save a line for each of the few that need it.

**What an index entry says.** Of a library that is only ever shared: the same option in its `options`. Of one that is never shared: nothing. Asking for it ends in the error above, which is the truth about that version, where a mark in the index could be out of date.

## The key

Nothing new. `BUILD_SHARED_LIBS=ON` is in `options`, the library's own switches are in `trimmed`, and a package built against the library has its key in `deps`. A static build passes what it passed before and has the key it had: the store is not built again, and `mud_abi` stays.

## Finding the library when the program starts

A built program must start from `mud run`, from `mud test`, from a debugger and by hand from the build folder. So what it needs is arranged in the build folder, never in an environment that only `mud run` sets.

**Linux and macOS: a run path into the store.** The alternative is a copy beside the program.

| | Run path into the store | Copy beside the program |
|---|---|---|
| CMake does it already | Yes, for a library linked by its target or file | No |
| Links (`libz.so` → `libz.so.1` → `libz.so.1.3.1`) | As installed | Copied or made again |
| A library found by its place (Qt's plug-ins) | Works | Breaks |
| macOS signatures | Untouched | Untouched, unless a name is rewritten |
| Needs the store | Yes, as the build does | No |

The store does not move, and an entry is not deleted by `mud`, so the run path is as good as the build folder itself. CMake adds it only for a library that it knows a target links. It does not for `-lz`, for what pkg-config gives, or for a library that is only loaded while the program runs. So the hook adds the `lib` folder of every shared entry of the build to every target, at the end of the configure, whatever the project set before.

- **Libraries of the store need one too.** On Linux a program's `RUNPATH` does not reach what its libraries load, and CMake removes the build's run path at install. So a library that is built as a shared one, or against one, installs with the folders of the shared entries and its own as its run path.
- **macOS.** CMake gives a library the install name `@rpath/libfmt.12.dylib`, and the program the run path. A library that chose an absolute install name was configured for its final place in the store, so that one is right as well. `mud` rewrites nothing after the build, so no signature is broken. CMake's install edits the run path with `install_name_tool`, which signs the file again.

**Windows: DLLs beside the program.** There is no run path. Windows looks in the program's folder, then on `PATH`. `$<TARGET_RUNTIME_DLLS>` is CMake's tool, and three things are wrong with it here: it misses a library behind a Find module (`UNKNOWN`, as zlib's), and one that is loaded with `LoadLibrary`; and in a project's own CMake there would have to be a command on each program, which CMake takes only in the folder that made the target. So `mud` copies the DLLs of the build's shared entries into each folder that holds a program of the build, after the build, when they differ. While the build itself runs, their folders are first on `PATH`, for programs that the build runs (`gtest_discover_tests`, a generator).

Every DLL of the build goes beside every program, needed or not. That is more files than necessary, and no guess about what a program loads.

## Leaving the machine

*Since then there is `mud install` ([install.md](../contracts/install.md)), which copies the libraries and sets the run paths. What follows is what was so before.*

Nothing is promised, as for a static build: `mud` has no install or packaging command. What a user has to know is more, though. A program with a shared library is not one file any more.

- **Windows:** the folder of the program holds its DLLs, so copying the folder is enough, with the MSVC runtime as before.
- **Linux and macOS:** the program names a folder of this machine's store. The library has to be copied along, and the run path set (`patchelf --set-rpath '$ORIGIN'`, `install_name_tool -rpath <old> @executable_path`, then `codesign`). A CMake project with install rules has CMake's own tools: `install(TARGETS ... RUNTIME_DEPENDENCY_SET)` and `INSTALL_RPATH`.

A command that collects a program and its libraries is worth having once people ship with this. It is not part of this work.

## Defines and visibility

A header often reads another define when the library is shared: `FMT_SHARED`, `ZLIB_DLL`, `FOO_STATIC`. Without it a program on Windows does not link, or takes the address of the import table for a variable.

- **A CMake build** carries it on its targets (`INTERFACE_COMPILE_DEFINITIONS`), and what installs with the shared build is the shared build's. `mud` adds nothing.
- **CMake's Find modules** do not: `ZLIB::ZLIB` has no `ZLIB_DLL`. Functions link all the same. A library that exports variables needs the define from the user.
- **A `sources` recipe** would have to say it, separately for the build of the library and for its users. That is the part that needs new words in the index.
- **A library with no export marks** makes a DLL that exports nothing, and then no import library. CMake's answer is `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS`, which `options` can set. `mud` does not set it by itself: it exports functions only, and hides from the user that the library's authors never meant a DLL.

## One kind per library in a build

As with versions. Two packages that want the same third one get the same entry, which is shared if the project says so. Two copies in one program, one inside a shared library and one in the program, would be two sets of its variables.

A library that is itself a `mud` project may ask for a shared one in its `mud.toml`. When another disagrees, it is the error there is for differing settings, and `[overrides]` settles it.

**What stays possible:** a shared library built against a static one has that one inside, and a program that links both has two copies. It is what CMake, vcpkg and Conan do too. It is harmless for most libraries and wrong for one that keeps state (a logger's registry, an allocator). The way out is to ask for the inner one as shared as well.

## The MSVC runtime

A DLL and its users must share one runtime, or memory that one allocates cannot be freed by the other. Every dependency is already built for the runtime of the project ([toolchain.md](../contracts/toolchain.md)), `/MD` or `/MDd` by default, so they agree. With the static runtime (`msvc-runtime = "static"`, `/MT`) each DLL would have a runtime of its own: a shared library is refused there.

## Isolation

For a static library it is enough to judge what its package tells users to link. A shared library is linked already, and what it needs is written in the file, where its users do not see it: `libfoo.so` that took the machine's `libpng` works here and nowhere else. So on Linux `mud` reads what each installed shared library asks the loader for (`DT_NEEDED`). Each name must be the entry's, a dependency's or the platform's; anything else is a leak like any other. The file is read by `mud`, so the check needs no `readelf`.

On macOS and Windows a linker does not search the machine's folders by itself, and what a configure finds is judged by the cache check. Reading `LC_LOAD_DYLIB` and import tables there would be a second line of defence, not the first.

## An existing CMake project that expects the shared one

Moving a library with `mud add` gives the static one. When the project needs it shared, the build stops, and the help now has the way forward beside the way back:

```
help: this project needs `libusb` as a shared library: set `options = { BUILD_SHARED_LIBS = true }` on it in mud.toml, or `mud remove libusb` undoes the add
```

`mud` does not switch by itself. The words of an error are a sign, not proof, and the choice changes what the user ships.

## The first step

Built and tested on Linux, macOS and Windows:

- a library with a CMake build of its own, asked for with `BUILD_SHARED_LIBS`, in a `mud.toml` project and in an existing CMake project, open or isolated;
- the program running through `mud run`, `mud test`, and by hand;
- a library linked by target, through a Find module, by name, and one that is only loaded at run time;
- a shared library built against another shared one;
- the move that stopped: a project that insists on a shared file gets it.

Refused, each with an error that says so: a library built by commands of its own, one that is a `mud` project, the static MSVC runtime, and a library that installs no shared library though asked to.

## `autotools` and `meson`

By the same word, on Linux and macOS: `--enable-shared --disable-static`, and `--default-library=shared`. The real libusb is one.

- **Run paths.** The hook is not in such a build, so `LDFLAGS` has the folders. libtool and Meson give a library the install name of its final place in the store, so a program on macOS finds it with or without a run path.
- **The key** has `BUILD_SHARED_LIBS` in `options`, which is empty for any other recipe.
- **A version in the name.** `libusb-1.0.dylib` is the library, and `libusb-1.0.0.dylib` the file behind it; `libfoo.1.dylib` is the one behind `libfoo.dylib`. Which is which is read from the files beside it, not from the name.
- **Install steps of a recipe's own** may install the static library alone (readline, jemalloc, libpq). The error is then the one for a library that installs none.
- **Windows** is left out: the index builds nearly all of these another way there.

## `sources` recipes

On every system. The CMakeLists.txt that `mud` writes says `SHARED`, and everything after that is a CMake build's. What a library's own build would add is what it exports on Windows. libusb lists its functions in a `.def` file, which CMake takes among the sources and which also says that the DLL is `libusb-1.0.dll`; its header needs no define of the user's. Others mark functions with a define of the shared build, which has no word in a recipe: for those there is `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS` in `options`, which does for functions and not for variables.

## The advice of an error

The help of a build that needs a shared library names the option only where it is not refused; for the rest it says that `mud` can build only the static one.

## Next, in this order

1. **Words for the defines of a `sources` recipe** when it is shared: those of the library's build (`FOO_BUILD_DLL`) and those of its users (`FOO_DLL`).
2. **`mud` libraries**: `[lib] type = "shared"` kept when a user asks for it. Needs a word on exports on Windows.
3. **Targets named by the index.** An entry whose `targets` name the static target (`GLEW::glew_s`) needs `targets` in `mud.toml` today. The entry could give both.
4. **Qt.** Shared Qt is the case most people mean. Its plug-ins are found by place, which the run path keeps working; it is several entries, all of which must be shared; it can only be built on GitHub.
5. **The same reading on macOS and Windows** of what an installed library asks for.
6. **Collecting a program for another machine.**
