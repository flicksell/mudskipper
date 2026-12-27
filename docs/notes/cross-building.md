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
| The command line | `mud build --toolchain cmake/arm64.cmake`, as `cmake --toolchain`, over the key | Next |
| Configure presets | `mud` applies none. A preset that names a toolchain file counts only when that file is a package manager's, as before | Not planned |

With the key alone a project has one target at a time, and changing it starts the build folder afresh. `--toolchain` is for a project with several: each file then has its own build folder, `.mud/build/<profile>-<name of the file>`. The libraries need nothing for that: their entries stand side by side already.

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

## Host tools for target libraries

Some libraries run a program they have just built: protobuf's `protoc` in its own tests and in every library that has `.proto` files, Qt's `moc`, LLVM's `llvm-tblgen`. Built for the target, it does not start.

Today: when the toolchain file sets `CMAKE_CROSSCOMPILING_EMULATOR`, CMake runs such a program through it, and it works, slowly for a large one. Otherwise the build stops, and the error says that the library runs a program it built, for which system, and what can be done.

What it will be:

- **The host build is the library's ordinary entry**, of the same version, built with this machine's compiler. It has the key it always had, so a machine that builds for itself too has it already.
- **An index entry says that it needs it** by naming it: `{host}` in the value of an option stands for the prefix of that entry. The option is given in a table that applies when building for another system: `[cross] options = { QT_HOST_PATH = "{host}" }` for Qt, `LLVM_NATIVE_TOOL_DIR = "{host}/bin"` for LLVM. These are the libraries' own options, which is why no list of tools is needed.
- **A user of the library gets the host's programs.** `protobuf::protoc` is an executable target of the package. In a build for another system, the hook gives each executable target of a store entry the file that the target of that name has in the host entry. A project's `add_custom_command(COMMAND protobuf::protoc ...)` then works unchanged.
- The host entry's key is in the target entry's key.

## Recipes that can never cross-build as written

A library with a `commands` recipe has a build system of its own, which no toolchain file reaches. 26 libraries of the index have one on Linux and macOS, among them openssl, ffmpeg, icu, glib, libpq, ncurses and luajit. All are refused before they are fetched. (`spirv-tools` and `mariadb-connector-c` have a `commands` recipe that runs CMake alone. It reads the toolchain file from its environment, so they are not refused.) What each kind needs:

| Kind | Needs |
|---|---|
| Autoconf (gmp, icu, libffi, libpq, ncurses, readline and most others) | `--host=<triple>`, `CC` with the target's flags. icu also `--with-cross-build`, a host build |
| Meson (cairo, glib, libepoxy, libsixel, pixman) | A cross file, which `mud` can write from what it knows of the target |
| Scripts of their own (openssl, ffmpeg, liburing, luajit) | Their names for each target (`linux-aarch64`, `--arch`, `HOST_CC`), which only the recipe can know |

So a recipe needs placeholders (`{host-triple}`, `{target-triple}`, `{meson-cross-file}`, and `{cflags}` with the target's), and a table for the last kind. `sources` recipes are built with a `CMakeLists.txt` of `mud`'s, and work.

## What is said

```
       Using the toolchain file `cmake/arm64.cmake`, for Linux arm64
    Finished dev for Linux arm64 in 2.31s, isolated
```

The system is CMake's name for it and the processor is the one the compiler says it compiles for: Emscripten's file calls its processor `x86`. `mud status` begins with the first line while the last build was for a target. `mud run` starts the program through `CMAKE_CROSSCOMPILING_EMULATOR` when the file sets it, as CTest does for `mud test`; without one it tries, and when the system cannot start it says what the program is for and where it is.

## What the first step covers

| | |
|---|---|
| Works, proven on GitHub's machines | Linux x86-64 to Linux arm64 with Debian's cross compiler, run under `qemu-aarch64`; Emscripten, run under Node; a file that names this machine's system |
| Works, tried on a Mac | macOS arm64 to x86-64 |
| Should work, not tried | The NDK, iOS, bare metal, Conan's file for another system |
| Refused, with an error that says so | `mud` running on Windows; recipes that run a build system of their own; vcpkg's file when it also names a target, since it replaces `find_package` for whoever reads it; a workspace |
| Stops with an explanation | A library that runs a program it built, without an emulator |

On Windows, Visual Studio's environment is set up for one target (`vcvarsall.bat x64`), so a file for ARM64 needs another one, and a console's toolset yet another. That is why it is refused and not guessed.

## Next, in this order

1. **`--toolchain`, with a build folder for each file**, and Windows as the machine that builds: with a toolchain file no Visual Studio environment, or `vcvarsall.bat x64_arm64` when the file's compiler is `cl`. A game for a console is built on Windows.
2. **Host tools**, as above, with protobuf and Qt as the first two.
3. **`commands` recipes**: Autoconf and Meson from what is known of the target, then openssl and ffmpeg by table.
