# Building for another system

How `mud` builds for a system other than the one it runs on: what is decided, what works today, and what is left. The rules in force are in the contracts, first of all [toolchain.md](../contracts/toolchain.md), "A toolchain file that names a target".

## The question

People do not ask a build tool for "Android" or "a console". They have a **CMake toolchain file**: the NDK's, Emscripten's, one of a console vendor under a private agreement, ten lines of their own for a cross compiler. `cmake --toolchain <file>` is all that plain CMake needs, and it must be all that `mud` needs. `mud` therefore knows no platform by name. It has one rule:

**What the project is configured with, its libraries are built with.** They are kept apart in the store from builds for any other target, and the project finds them as it finds any other.

A private SDK gets no code in `mud`, and nobody has to tell us that they have one.

## What a user does

| Where | How | State |
|---|---|---|
| `mud.toml` | `[cmake] toolchain = "cmake/arm64.cmake"`, the key that already exists: a path, or `$env{NAME}/...` for an SDK outside the project. In every project, with a `CMakeLists.txt` of its own or not | Works |
| A CMake project without `mud.toml` | `CMAKE_TOOLCHAIN_FILE` in the environment, which CMake itself reads. `mud init` writes it into `mud.toml` | Works |
| What a toolchain file is told with `-D` (`ANDROID_ABI`) | `[cmake] options`, as for the project | Works |
| The command line | `mud build --toolchain cmake/arm64.cmake`, as `cmake --toolchain`, over the key; `run` and `test` too | Works |
| Configure presets | `mud` applies none. A preset that names a toolchain file counts only when that file is a package manager's, as before | Not planned |

With the key alone a project has one target at a time, and changing it starts the build folder afresh. `--toolchain` is for a project with several: each file then has a folder of its own, `.mud/targets/<name of the file>/`, with all that `.mud` holds for a build: the build folder, the generated files, the toolchain file and the state. A build folder alone, which was the first plan, would not have been enough: the generated files differ where the index builds a library on one system only, and the state says what the last build read, so each switch would have configured again. As it is, a switch costs what a build with nothing to do costs. The libraries need nothing for that: their entries stand side by side already.

## Which toolchain files name a target

A toolchain file may also be a package manager's (vcpkg's, Conan's), which says where the project's packages are and nothing about the target. Handing that one to the libraries would undo their isolation. The file's name does not decide; what it does decides. `mud` has CMake read it and looks at what it set:

| The file sets | Then |
|---|---|
| `CMAKE_SYSTEM_NAME`, which is CMake's own sign of a cross build | It names a target |
| `CMAKE_C_COMPILER` or `CMAKE_CXX_COMPILER`, other than the compiler `mud` found | It names a target, though perhaps this system |
| `CMAKE_OSX_ARCHITECTURES`, other than this machine's | It names a target |
| None of these | It is the project's alone, as before |

Flags alone do not make a target: flags reach the project's code and not its libraries, with a toolchain file as without. In a file that names a target they are part of what the target is (`-mcpu`, `-mfloat-abi`), so there they reach both.

The second row used to be an error (`the toolchain file ... sets the compiler to ...`), since the libraries would have been built with another compiler than the project.

## What the target is, and the build key

A file's text does not say what it means: it reads variables, includes others, and leaves CMake to find the rest. So `mud` configures a small project with it, once for each build that has something to do, and takes CMake's answers after its compiler checks. In the key, as `target` in the profile:

| Fact | From | Why |
|---|---|---|
| System, processor, system version when the file sets it | CMake | |
| Pointer size, library architecture, target triple, architectures of macOS | CMake | Two ABIs of one processor |
| The SHA-256 of the toolchain file and of every file it includes, but CMake's own | CMake's list of the files it read | An edit that no other row shows |
| Compile and link flags, as evaluated | CMake | They may hold what the file computed |
| `CMAKE_SYSROOT`, `CMAKE_OSX_SYSROOT`: the path | CMake | Two SDKs beside each other |
| Variables of the environment the files mention (`$ENV{NAME}`), with their values | The files' text | An SDK is named so |
| `[cmake] options` the files mention | The files' text | `ANDROID_ABI` |
| What each compiler prints for `--version` | The compiler | `emcc` is a script: its bytes and its Clang's version can stay when Emscripten changes |

The profile's own fields for the compilers (id, version, predefined macros, SHA-256 of the file) are filled for the target's compilers, by CMake's id and with the target's flags. `os` and `arch` stay those of the machine that built the entry.

A build with no such file has no `target` member, so **its keys are what they were**.

Not in the key: the paths of the files and the compilers, as everywhere. A sysroot that is updated in place under the same path is noticed by the predefined macros (the C library's version) and by the files a library's configure found in it, which are in `machine` with their hashes; not by a header it only includes. That is a known gap. So is a library whose build starts another build system by itself (`ExternalProject` with a `configure` script): nothing tells that one of the target, and its objects are for this machine. The link then fails; a check of each installed archive's processor would say so earlier.

## How a library's build gets it

A library is configured with a toolchain file of `mud`'s that includes the user's. In order: `mud`'s defaults (position-independent code, flags without debug information), the user's file, then what `mud` must have the last word on.

| | |
|---|---|
| **Must reach it** | Everything the file sets that says what the target is: system, compilers, flags, sysroot, `CMAKE_FIND_ROOT_PATH` and its modes, `CMAKE_MODULE_PATH` (the vendor's `Platform/*.cmake`), `CMAKE_TRY_COMPILE_TARGET_TYPE`, the emulator |
| **Must not** | Where the project's packages are and where it installs: `CMAKE_PREFIX_PATH`, `CMAKE_INCLUDE_PATH`, `CMAKE_LIBRARY_PATH`, `CMAKE_FRAMEWORK_PATH`, `CMAKE_INSTALL_PREFIX`, `CMAKE_STAGING_PREFIX`; and `CMAKE_BUILD_TYPE` and `BUILD_SHARED_LIBS`, which are the profile's |
| **Stays `mud`'s** | The search restrictions, the C++ standard when the file sets none, the optimisation of the build type |

- A compiler named without a folder (`aarch64-linux-gnu-g++`) is looked for once, on the user's `PATH`, and written out: a library's build has a fixed `PATH`.
- The environment of a library's build stays the fixed one, with the variables of the table above. A vendor's SDK is nearly always found through one.
- The emulator is written out too, as CMake found it: Emscripten's file looks for Node, which a fixed `PATH` hides.
- On a Mac, `CMAKE_OSX_ARCHITECTURES` and its kin become cache entries. A file that sets them as ordinary variables works for a new project and silently not for a library that asks for a CMake older than 3.21, which would be compiled for the wrong processor.
- A file that sets `CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY` makes CMake look below the sysroot alone. The store's folders are added to `CMAKE_FIND_ROOT_PATH`, which is how CMake lets a prefix be found in such a build.
- `[cmake] environment` stays the project's.

## Isolation when the machine is another system

It gets simpler. The machine's `/usr` is of no use to the target, so the platform is what the toolchain says it is: the sysroot, `CMAKE_FIND_ROOT_PATH` and the folders the compiler searches by itself. That is the rule of the SDK on macOS: all of it is the platform's, and what lies elsewhere is a leak. The list of Linux libraries, made for a `/usr` where the platform and any installed package share folders, does not apply, nor do the machine's `.pc` files.

When the target is this machine's own system and processor and there is no sysroot (a file that only names a compiler), `/usr` is the target's too, and every rule stays as it is.

Settings of a library by system (`[linux]`, `[windows]`, `systems`) are read for the target's system. One that has no table, such as Emscripten, gets the settings at the top, and a library whose entry lists `systems` is left out, as it is on a system it is not built on.

## Windows as the machine that builds

There a compiler needs an environment, and `mud` captures Visual Studio's for its own. It is set up for one processor, and forcing it onto the NDK's Clang or a console's compiler would give those the headers and libraries of Windows. So the file is read twice: first for what it names, then in the environment that goes with it. The table is in [toolchain.md](../contracts/toolchain.md), "A toolchain file that names a target". In short: `cl` and `clang-cl`, and Windows without a compiler, get `vcvarsall.bat` for the processor in `CMAKE_SYSTEM_PROCESSOR`; every other compiler gets none of it, but the user's `PATH`, since `emcc` is started by a Python that only `PATH` knows.

**Windows on ARM needs no setting of its own.** Plain CMake with Ninja has no switch for it either: one opens the prompt for `x64_arm64`. The two lines `CMAKE_SYSTEM_NAME Windows` and `CMAKE_SYSTEM_PROCESSOR ARM64` are how CMake itself has a cross build written down, so that is what a user writes, and `mud` does what the prompt does. A file with the second line alone names no target: CMake sets the processor of this machine over it.

A console's SDK is of the same two kinds: a Clang of the vendor's with a sysroot (as the NDK), or `cl` with other libraries, which the toolchain file adds (as Windows on ARM). Variables that only the compiler reads are the one thing nothing tells `mud`: they must be mentioned in the file, as `$ENV{NAME}`.

## Programs that run on this machine

Some libraries run a program they have just built: protobuf's `protoc` in every library that has `.proto` files, Qt's `moc`, LLVM's `llvm-tblgen`. Built for the target, it does not start.

**What such a build runs is read from its own commands.** After each configure, `ninja -t commands` lists them, and a program of a dependency or of the build itself is in plain sight there. Nothing has to be declared, and nothing is built for this machine that is not run: `curl` installs a program too, which no build needs.

- **A program of a dependency** comes from the dependency's ordinary entry for this machine, of the same version. It has the key it always had, so a machine that builds for itself too has it already. The hook gives the imported executable the file of that entry, and a project's `add_custom_command(COMMAND protobuf::protoc ...)` works unchanged. The key of that entry is in the key of a library that was built with it.
- **A program of the library's own build** is mostly not installed, so no entry has it. The library is configured for this machine and those programs alone are built. CMake writes the bare name of a target into the commands of a build for another system, so that one on `PATH` can stand in for it, and the path when the project asks for `$<TARGET_FILE:...>`. `mud` puts its own in the place of both, in the `build.ninja` of that build, which is thrown away with it. An emulator in the toolchain file goes first where CMake writes it, which is before the name of a target and not before its path.

- **A program of the project's own** is found in the same way, and the project is built for this machine too, in `.mud/host/`: only the programs that are run, and what they need. This is what CMake projects do by hand, with a second build whose programs the first imports. It cannot be told from the first build which libraries such a program needs, so the second configure asks for all of the project's: each is then built for both systems. The folder is one for all targets. It is not `.mud` itself, which is the target's when `[cmake] toolchain` names the file.

What this does not reach:

| | |
|---|---|
| A library that runs a program while it is **configured** | The commands do not show it |
| One that has an option for the folder of such programs and builds nothing else: `QT_HOST_PATH` of Qt, `LLVM_NATIVE_TOOL_DIR` of LLVM | Needs a key in the index: `{host}` in the value of an option, for the prefix of the entry for this machine, in a table that applies when building for another system. Not built: no library that works without it needs it |

## Recipes

A library with a `commands` recipe has a build system of its own, which no toolchain file reaches. 26 libraries of the index have one on Linux and macOS. What each kind gets:

| Kind | How |
|---|---|
| Autoconf (gmp, libffi, libusb, libsodium, ncurses, readline and most others) | `--host`, and in the environment the compiler with the target's flags, the binary tools and a compiler for this machine |
| Meson (cairo, glib, libepoxy, libsixel, pixman) | A cross file that `mud` writes |
| CMake (`spirv-tools`, `mariadb-connector-c`) | The toolchain file, from the environment |
| Scripts of their own (openssl, ffmpeg, liburing, luajit) | Refused before they are fetched. Each has its own names for a target, which only the recipe can know |

The rules are in [backends.md](../contracts/backends.md), "For another system". Why it is done so:

- **The flags are read from commands that CMake writes**, not put together from variables. The small project that asks CMake about the target has three targets of its own; `compile_commands.json` and `build.ninja` then hold what CMake would run, with the triple, the sysroot, `-arch`, a GCC toolchain and `add_compile_options` in their places. A list of variables would always miss one.
- **They go with the compiler**, in `CC`. A configure script preprocesses with `$CC -E` and no `CFLAGS`; libtool drops `--target` and `--sysroot` when it links a shared library.
- **The triple is the compiler's own** (`-dumpmachine`), so nobody writes it. `arm64` becomes `aarch64` for Apple, and `x86_64` becomes `i686` under `-m32`, because many a `config.sub` knows no other.
- **The guess first, the emulator second.** Every distribution builds with the guesses of a configure script, and its library's authors tested them. With an emulator from the start a script would believe that it builds for this machine, and the build would then start programs that are not wrapped. So the emulator is for the script that has no guess. It is a script in the place of the compiler, because autoconf has no word for an emulator.
- **What is not reached:** icu, which asks for the folder of a build for this machine (`--with-cross-build`); a makefile that runs a program it built with `$(CC)`.

**OpenSSL** needs a target of its own list (`linux-aarch64`, `android-arm64`, `linux-generic32`, `darwin64-arm64-cc`), given to `Configure` in place of the guess it makes from `uname`. It takes `CC`, `AR`, `RANLIB` and `CFLAGS` from the environment as they are here, and runs only Perl while it builds. So what is missing is the name. A recipe cannot say it today: that needs a table in the index from `mud`'s names of a target to the library's.

## What is said

```
       Using the toolchain file `cmake/arm64.cmake`, for Linux arm64
    Finished dev for Linux arm64 in 2.31s, isolated
```

The system is CMake's name for it and the processor is the one the compiler says it compiles for: Emscripten's file calls its processor `x86`. `mud status` begins with the first line while the last build was for a target. `mud run` starts the program through `CMAKE_CROSSCOMPILING_EMULATOR` when the file sets it, as CTest does for `mud test`; without one it tries, and when the system cannot start it says what the program is for and where it is.

## What is covered

| | |
|---|---|
| Works, proven on GitHub's machines (`cross.yml`, started by hand; protobuf, which takes 18 minutes, when asked) | From Linux x86-64: Linux arm64 with Debian's cross compiler, run under `qemu-aarch64`, with protobuf and a program that uses its messages; Android arm64 with the NDK; Emscripten, run under Node. From Windows x64: Android arm64; Emscripten, run under Node; Windows arm64 with `cl` and with `clang-cl`. A file that names this machine's system. A project whose build runs its own programs, one of them with fmt: for Linux arm64 (its result run), for Android, for Windows arm64 |
| Recipes, proven by the same workflow from Linux x86-64 | For Linux arm64, run under `qemu-aarch64`: gmp, libexif, libffi, libsodium, libusb, ncurses and pixman in one program, libusb and pixman as shared libraries too; libev and readline, built. For Android arm64, linked: libffi, libusb and pixman; libsodium, built |
| Works, tried on a Mac | macOS arm64 to x86-64 |
| Should work, not tried | iOS, bare metal, Conan's file for another system, MinGW from Linux or Windows |
| Refused, with an error that says so | Recipes that run a build system that is neither autoconf's nor Meson; vcpkg's file when it also names a target, since it replaces `find_package` for whoever reads it; `[cmake] toolchain` in a member of a workspace (`--toolchain` works there) |
| Stops with an explanation | A library or a project that runs a program it built, on a machine without a compiler of its own and without an emulator |

## Next, in this order

1. **openssl, then ffmpeg and luajit**, by a table of the target's names.
2. **The key for Qt and LLVM**, as above.
3. **For a console**: a trial with a real SDK, by someone who has one. What to look at first: the variables its compiler reads, `try_run` in libraries, which CMake cannot answer without a console, and libraries that need its system's name in the index's settings.
