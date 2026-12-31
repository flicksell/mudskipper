# Build backends: libraries without a CMake build

Status: Implemented (M2), on macOS, Linux and Windows.

A dependency is built by its own CMake build ([store.md](store.md), "Building an entry"). Fourteen of the fifty most-used libraries have none: sqlite3, stb and imgui are source files to compile; OpenSSL, libsodium and autotools libraries have their own configure scripts. The `build` setting says which of three ways an entry is built. Everything after the build (staging, the checks that apply, target discovery, the package `mud` writes from `.pc` files, the metadata) is the same for all three.

## The setting

| Key | Type | Meaning |
|---|---|---|
| `build` | string | `"cmake"` (the default), `"sources"`, `"autotools"`, `"meson"` or `"commands"` |
| `sources` | table | The recipe for `build = "sources"`. Required with it, an error without it |
| `commands` | table | The recipe for `build = "commands"`. Required with it, an error without it. With `"autotools"` and `"meson"`, optional: what differs from their recipe |

They are settings like the others ([index.md](index.md), [manifest.md](manifest.md)): an index file, a manifest entry and a library's own `mud-package.toml` take the same keys, and a higher layer that sets one of them replaces the lower one's whole (the tables are not merged key by key). The same holds for an entry's system tables ([index.md](index.md), "Settings by system"): `[windows]` may set `build` and its recipe, which replace the top level's on Windows, so a library can be built with CMake on two systems and from a recipe on the third; a `build` set there also drops the top level's recipe for another way of building, so the reverse (a recipe on two systems, CMake on the third) can be said too ([index.md](index.md), "Settings by system"). A recipe in a library's own file is how its author makes a library without a CMake build usable with `mud add <name> --git <url>` alone; a `commands` recipe from there follows the rules below unchanged, its build is announced as coming from that file, and `MUD_NO_PACKAGE_COMMANDS` refuses it ([index.md](index.md), "The library's own file", "Trust"). `subdir`, when set, is the folder the recipe works in: globs are relative to it and `{source}` names it.

With `build = "commands"`, `vendor` is an error, and so are `options` but `BUILD_SHARED_LIBS`: there is no CMake configure for them to reach. That one asks for a shared library, whatever builds it ("Shared libraries", below). It is for `mud.toml` and a library's own file: in an index entry it is an error as well, because mud 0.1.1 does not read an index that has it ([index.md](index.md), "How the format grows"). The rules above are checked when the index loads, on the entry as it is on each of the three systems, and again on the settings a manifest entry lays over it (exit 2), and on a library's own file when it is read and again once combined (exit 1: found by fetching).

## `deps`

`deps` at the top level of the settings names the packages a library's **CMake build** needs, by `mud` name. Most libraries need no such list: the discovery loop learns what a configure requires from its lookups ([interception.md](interception.md)). It is for what a lookup cannot say: armadillo finds OpenBLAS with `find_library`, which names a file and no package; Qt Quick is left out, without an error, when qtshadertools' program is not there.

```toml
deps = ["openblas"]
```

It has the meaning `deps` has in a recipe: each package is built first and is in the dependency set from the start, so its prefix is searched, its programs and packages are found, and the build key is taken with it. Nothing is linked for the library: its own CMake does that with what it finds. The list replaces a lower layer's; a system table's replaces the top level's on that system. A recipe has its own list (`sources.deps`, `commands.deps`), so `deps` beside `build = "sources"` or `"commands"` is an error, and a layer that sets such a `build` drops a lower layer's `deps`.

## `sources`

```toml
build = "sources"

[sources]
files = ["sqlite3.c"]                  # globs of the files to compile. Empty: a header-only library
include = ["."]                        # public include folders. Default: `include`, or "." without one
headers = ["sqlite3.h", "sqlite3ext.h"] # globs of the headers to install. Default: every header under `include`
defines = ["SQLITE_ENABLE_FTS5"]       # public compile definitions, NAME or NAME=VALUE
links = []                             # system libraries its users link: `m`, `dl`, `ws2_32`
deps = []                              # packages it is built against and links, by mud name

[sources.linux]                        # optional, also `macos`, `windows` and, not in the index, `unix`: added there
links = ["m", "dl", "pthread"]         # `files`, `defines` and `links` only

[sources.libraries.INIReader]          # optional: one more library of the same source, below
files = ["cpp/INIReader.cpp"]
include = ["cpp"]
headers = ["cpp/INIReader.h"]
```

- `[sources.linux]` adds to the recipe's lists on Linux; a `sources` table in the entry's `[linux]` table replaces the recipe whole there, `libraries` included, and has no parts of its own for a system. Both are applied when the entry is read: on Linux the recipe a build sees, and its key, are its lists with the Linux part added, and hold nothing of the macOS or Windows parts.

- **`include`** left out is the folder `include`, or the source folder (with `subdir`) when it has none.
- **`links`** has the words of a project's own `links`: a library by name, `-framework Cocoa`, or `Threads`, `OpenGL`, `OpenMP` and `X11` ([manifest.md](manifest.md), "System libraries"). The last four are looked up by the generated build, and again by the config file it installs. mud 0.1.1 and older take them for libraries of that name and refuse a framework. So an entry of the index may have neither yet.
- **On Linux** every `sources` recipe links `m`, `pthread` and `dl`, without saying so: they are parts of the C library that other systems have in one piece, so a recipe that lacks one fails on Linux only, and one that is not needed costs nothing.
- A glob is a path relative to the source folder with `/`; `*` and `?` stay within one folder and `**` stands for any number of folders. Hidden files are skipped. A glob that matches no file is an error that names it, so a typo cannot quietly drop a file. Paths with `..`, absolute paths and `$<` are errors.
- A header is one of `.h .hh .hpp .hxx .inl .ipp`, or a file without an extension that begins, after its comments, with a preprocessor directive (`armadillo`, `Eigen/Dense`), which a licence, a script or a makefile does not. Each installed header keeps its path relative to the deepest `include` folder that holds it; a header under no `include` folder is an error.
- **What `mud` writes**: `build/<name>-<key16>.src/CMakeLists.txt`. It lists every file the globs matched, sorted, by absolute path into `mud`'s source folder; it defines a `STATIC` library `<name>` (`INTERFACE` with no files; `SHARED` when it is asked for as a shared one, "Shared libraries" below) with the include folders, definitions and links `PUBLIC`, written and refused by the rules of [generated-cmake.md](generated-cmake.md); it installs the library to `lib`, the headers under `include` (what a symbolic link leads to, not the link), and an exported package `<name>` with the target `<name>::<name>` (`lib/cmake/<name>/<name>-config.cmake`, plus a version file when the entry has a version).
- **More libraries.** A library's own build may install more than one library from one source: inih installs `libinih` from `ini.c` and `libINIReader` from `cpp/INIReader.cpp`, and exiv2 looks for both by file name. Each table `[sources.libraries.<Name>]` is one more: it takes the keys `files`, `include`, `headers`, `defines` and `links` of the top level, with the same rules, except that `include` may be empty (it has its main library's); the platform tables apply to the main library only. `<Name>` matches `^[A-Za-z0-9_.+-]+$`; two names that differ only in case, or one that equals the entry's name ignoring case, are errors (they would be one file on a case-insensitive disk). Each becomes a `STATIC` library `<Name>` (`INTERFACE` with no files), installed as `lib<Name>.a` (`<Name>.lib` with MSVC) with its headers, that links the main library `PUBLIC`ly, and is exported in the same package as `<name>::<Name>`. The main library stays the default target ([interception.md](interception.md), "Default targets", rule 3); a project that uses another names it in `targets`. An entry with such a table also installs a `.pc` file for each library, `lib/pkgconfig/<name>.pc` for the main one and `lib/pkgconfig/<Name>.pc` with `Requires: <name>` for each other one (`Cflags` from the include folder and the definitions, `Libs: -L${libdir} -l<library>`, the `links` as `Libs.private`), because such libraries are often looked up with pkg-config by name. An entry without the table installs no `.pc` file, as before.
- **`deps`** names packages the library is built against, with the meaning `deps` has for `commands`: each is built first and is in the dependency set from the start, and the build key is taken with them. The CMakeLists.txt mud writes looks each up as a project of mud's does (`find_package(<name> CONFIG REQUIRED)`, or `MODULE` for a name answered by a Find module), so that their include folders and targets are there, and links their linked targets ([interception.md](interception.md), "Default targets") and those of their closure to the main library, `PUBLIC` (`INTERFACE` for a header-only one). Its installed config file looks them up again with `find_dependency` before it names their targets, so a project that links `<name>::<name>` gets them too. implot and imguizmo are built against imgui so: `deps = ["imgui"]`. A name that is not a package name is an error when the entry is read; one built on other systems only is an error on this one ([index.md](index.md), "Systems"). The discovery loop still runs, for what the library's sources do not say.
- That folder is the `-S` of the ordinary configure. Everything else is unchanged: the toolchain file, the hook, the default options, the discovery loop, the cache and header checks, the install step, target discovery. The folder is an allowed root of the leak checks and is deleted with the build folder.

## `commands`

```toml
build = "commands"

[commands]
tools = ["perl", "make"]               # programs the commands need, by name
deps = []                              # packages it is built against, by mud name
configure = [["perl", "{source}/Configure", "--prefix={prefix}", "--libdir=lib", "no-shared"]]
build = [["make", "-j{jobs}"]]
install = [["make", "install_sw", "DESTDIR={destdir}"]]
```

### `autotools` and `meson`

Libraries with a configure script or a Meson build are all built with the same commands, so an entry says only what differs:

```toml
build = "autotools"

[commands]
args = ["--disable-curl", "--enable-https=no"]
```

`build = "autotools"` alone is a whole recipe (`libev`). It is read as `build = "commands"` with this recipe, and is the same build, with the same key, as an entry that writes it out:

| | `autotools` | `meson` |
|---|---|---|
| `tools` | `sh` `make` | `meson` `ninja` |
| `configure` | `sh {source}/configure --prefix={prefix} --libdir={prefix}/lib --disable-shared --enable-static --with-pic --disable-dependency-tracking --disable-doc --disable-docs --disable-nls` | `meson setup . {source} --prefix={prefix} --libdir=lib --buildtype=plain --default-library=static --wrap-mode=nodownload --auto-features=disabled` |
| `build` | `make -j{jobs}` | `meson compile -j {jobs}` |
| `install` | `make install DESTDIR={destdir}` | `meson install` |

- `args` is added to the end of the `configure` command. It needs one of the two builds and no `configure` beside it: an error otherwise.
- `tools` is added to the recipe's; `deps` is the entry's; `configure`, `build` or `install`, when given, replaces that step whole.
- A configure script that autoconf made passes over an option it does not have, with a warning, so the options above are given to every one.
- With Meson, a feature the library would look for by itself is off unless an argument turns it on (`-Dpng=enabled`): what is found does not depend on the machine.
- `[windows]` may set either as at the top level. `autotools` needs a Unix shell: on Windows such a library needs another recipe, or `systems`.

**Which recipe is one of these.** `mud` knows them by their command, so a `commands` recipe that writes it out is treated the same: a command of `configure` that begins `sh {source}/configure`, whose script was made by autoconf (it says `Generated by GNU Autoconf` near its top), or one that begins `meson setup`. FFmpeg's `configure` is a script of its own and is neither.

### Shared libraries

`BUILD_SHARED_LIBS` set to a true value in the package's `options` ([interception.md](interception.md), "Shared libraries") builds one of these as a shared library, on Linux and macOS. In the configure command `--disable-shared` and `--enable-static` become `--enable-shared` and `--disable-static`, and `--default-library=...` becomes `--default-library=shared`; the rest of the recipe is as it was. An install step of the recipe's own that installs the static library alone still does, and the entry is then refused for holding no shared one. Any other `commands` recipe is refused before it is built.

A `sources` recipe is built with `SHARED` in place of `STATIC` in the CMakeLists.txt that `mud` writes, each of its libraries, on every system; the hook and its run paths are those of a CMake build. Its `defines` are those of the static build all the same: a library whose header or sources read another define when it is shared needs one that the recipe has no word for yet. On Windows a library exports what its sources mark, what a `.def` file among `files` lists (a static build passes over it; when it has a `LIBRARY` line the DLL gets that name, which the import library asks for), or with `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS` in `options` every function.

**Run paths.** `LDFLAGS` has `-Wl,-rpath,<folder>` for the folder of every shared library in the closure, and for the entry's own `lib` when it is a shared one: what `CMAKE_INSTALL_RPATH` is for a CMake build. A static library built against a shared one gets them too, for the programs of its build.

### For another system

When the project's toolchain file names a target ([toolchain.md](toolchain.md), "A toolchain file that names a target"), `autotools` and `meson` recipes are aimed at it with what CMake resolved from that file. The user writes nothing more. `mud` reads it in the project it configures for the target anyway: what CMake writes on the command line of a compile and of a link, its flags for each build type, and the binary tools it found beside the compiler.

| Variable | Value |
|---|---|
| `CC`, `CXX` | The target's compiler **with** what CMake gives it for every file: the target triple, the sysroot, the processor, and the file's own flags. In the compiler and not in `CFLAGS`, because a script preprocesses without `CFLAGS`, and libtool leaves out of them what it does not know |
| `CFLAGS`, `CXXFLAGS` | CMake's flags for the build type, which the file may set, without `-g`, and in `dev` without `-DNDEBUG`, as elsewhere; `-fPIC` where the system has shared libraries; the flag of the C++ standard ("Flags" below) unless the file chooses one |
| `LDFLAGS` | The folders of the packages, as elsewhere, and CMake's linker flags for a program, or for a shared library when it is one |
| `AR`, `RANLIB`, `NM`, `STRIP`, `OBJCOPY`, `OBJDUMP`, `READELF`, `LD` | The tools CMake found |
| `CC_FOR_BUILD`, `BUILD_CC`, `CXX_FOR_BUILD` | `mud`'s own compiler, for the programs that the build makes and runs itself. Not set when this machine has none |

- **A configure script** gets `--host=<triple>`, which is what the C compiler says it compiles for (`-dumpmachine`), and `--build=<triple>` of `mud`'s own compiler. `--build` is left out when the two are the same (a sysroot for this machine's own system) or this machine has no compiler: the script then finds out by itself whether the target's programs run.
- **Meson** gets `--cross-file` with the same compilers, tools and flags, `mud`'s pkg-config, the system, processor and byte order, and `exe_wrapper` when the toolchain file names an emulator.
- **A target whose programs run here**, this machine's system and processor without a sysroot, gets the variables alone: that is a file that only chooses a compiler.
- **Programs that a configure runs.** Built for another system, they do not start. A script made by autoconf then uses a guess that its authors wrote down, as in every build for another system. Where there is none it stops with `cannot run test program while cross compiling`. When the toolchain file sets `CMAKE_CROSSCOMPILING_EMULATOR`, the script is run once more: each `conftest` program starts through the emulator, and `--build` is left out. Without an emulator that is an error whose help says to set one. Meson uses the emulator from the start.
- **Programs that the build runs** are its own to make with `CC_FOR_BUILD`. One that is made for the target instead stops the build, and the help says that this library's build system cannot build for another system (icu asks for a build for this machine beside it).
- **One processor.** `CMAKE_OSX_ARCHITECTURES` with several is refused.
- **In the key**, `generated.target`: the SHA-256 of all of the above, but the folders of the packages, whose keys are there.

A recipe whose only tools are `cmake` and `ninja` needs none of this: CMake reads the toolchain file from its environment. Every other recipe is refused.

### The commands

`configure`, `build` and `install` are lists of commands, each a list of arguments: no shell is involved, and an argument that a placeholder expands to spaces stays one argument. `build` and `install` are required; `configure` may be empty. Each command's first word must be one of `tools`, or a path that starts with `{source}/` or `{build}/` (the library's own script). What follows `{source}/` or `{build}/` is a relative path with `/` and no `..`, `\`, placeholder or leading `/`; checked with the other settings. When the command runs, the expanded path is resolved, symbolic links followed, and must be inside the library's source folder (the whole fetched source, not only `subdir`) or its build folder: a link in the source to another program is an error that names the program, and nothing runs.

### Placeholders

| Placeholder | Value |
|---|---|
| `{prefix}` | The entry's final install prefix, `store/<name>-<key16>` |
| `{destdir}` | The staging folder the install goes to, for a build that sets `DESTDIR` in its own Makefile and so ignores the environment's (OpenSSL): `make install DESTDIR={destdir}`. Empty on Windows, where the install goes straight into `{prefix}` |
| `{source}` | The source folder (with `subdir`) |
| `{build}` | The empty build folder, `build/<name>-<key16>`. Every command runs in it |
| `{jobs}` | `-j` when given, else the number of processors |
| `{cc}`, `{cxx}` | The profile's compilers, absolute |
| `{cflags}`, `{cxxflags}`, `{ldflags}` | The profile's flags, below |
| `{deps.<name>}` | The prefix of a package in `deps` |

`{{` and `}}` are a literal `{` and `}`. Any other `{…}`, `{deps.<name>}` for a name not in `deps`, or an unmatched brace is an error when the index loads.

**Paths on Windows.** `{prefix}`, `{source}`, `{build}`, `{destdir}`, `{cc}`, `{cxx}` and `{deps.<name>}` are written with `/`, as is every path on the command lines `mud` gives CMake: a path a command is given may end up in CMake code or a C string, where a `\` starts an escape (`-DX={deps.spirv-headers}` failed with "Invalid character escape"), and Windows programs read both. The exception is a command whose first word is `cmd`, or a batch file (`{source}/build.bat`), which `cmd` runs: there they are written with `\`, because `cmd`'s own commands (`copy`, `md`) and `xcopy` take a `/` for the start of an option. What the recipe itself writes after a placeholder is left as it is, and so are `CC`, `CXX` and the search paths in the environment, which are in Windows' own form.

**Flags** (GNU-style compilers): the build type's flags ([toolchain.md](toolchain.md), "User-facing profiles": `-O2` in `dev`, `-g` with `debug-dependencies`, `-O3 -DNDEBUG` in `release`), `-fPIC`, the sanitizers, on macOS `-isysroot <SDK>` and `-mmacosx-version-min=<target>`; `{cxxflags}` adds the flag of the C++ standard. `{ldflags}` holds the `lib` folders of the packages the recipe is built against, first, so that a library linked by its name (`-lz`) is the store's ([interception.md](interception.md), "Libraries linked by name"), then the sanitizers and the macOS flags. The rest is a function of the profile, so the profile key covers it, and `deps` in the key covers the folders.

**Flags** (`cl` and `clang-cl`): the build type's flags (`/O2 /Ob2` in `dev`, `/Z7 /Ob0 /Od /RTC1` with `debug-dependencies`, `/O2 /Ob2 /DNDEBUG` in `release`; `/Z7` in place of CMake's `/Zi` so that the debug information is in each object, and so in the library, and compiles that run at the same time share no PDB file); the profile's runtime library ([toolchain.md](toolchain.md), "MSVC runtime library": `/MDd`, `/MD`, `/MTd` or `/MT`); the sanitizers as `/fsanitize=`. `{cxxflags}` adds `/EHsc` and the flag of the C++ standard. `{ldflags}` is empty.

**The flag of a C++ standard** is the one CMake has for that compiler and its version (`CMAKE_CXX20_STANDARD_COMPILE_OPTION` and its like), as a CMake build gets it: `-std=c++2a` for C++20 with GCC 9, which does not know `-std=c++20`; `-std:c++latest` for C++23 with a `cl` that has no flag for it. `mud` spells none itself: it has CMake's own modules say it, in a script of a few milliseconds, once in a run for each standard. For a standard newer than all that CMake has a flag for with that compiler it is the newest one, as `CMAKE_CXX_STANDARD` has it, and there is none where the compiler needs none (`cl` for C++11). It is a function of the compiler, `cpp` and the version of CMake, which are all in the profile.

- **A library in C gets it too**, in `CXXFLAGS` and `{cxxflags}`, which only a C++ compiler reads. A recipe does not say what language a library is in, and a configure script of one in C may try the C++ compiler all the same (libev's does).
- **C has no such flag.** `CFLAGS` and `{cflags}` name no standard, since `package.c` is the project's own and no dependency is built with it: the library's build chooses, or the compiler's default stands.

### Running

1. Each name in `tools` is looked for in the build environment's `PATH`, then in the user's `PATH`. A tool that is not found is an error (`` `openssl` needs `perl`, which is not installed ``) whose help is the platform's install command; on macOS that is `brew install <tool>` or the Xcode command line tools, since a copy in a Homebrew folder on the user's `PATH` is found. **Meson** has a least version when the library's own `meson.build` gives one (`meson_version : '>= 1.4.0'`): an older one is passed over for a newer one in any folder of the two `PATH`s, and with none the error gives both versions (`` `glib` needs `meson` 1.4.0 or newer, and /usr/bin/meson is 1.3.2 ``). Its help on Linux is the distribution's own package when no Meson is installed, with `pipx install meson` for the case that this is older, and `pipx` alone when an older one is. No key says it, because the source does: of the index's Meson libraries glib asks for 1.4.0 and fontconfig, on Windows, for 1.11.0, and the others for no more than the 1.3.2 of Ubuntu 24.04. **A tool this machine lacks, or has only in a version that is too old, comes from the index** when that has a package of the tool's name that is built on this system, at the least version needed: ``Using gperf 3.3 from the index, which building `fontconfig` needs: this machine has none``. It is built like any package, `mud.lock` pins it, and its program is `bin/<tool>` of its entry. **It is a help and never a reason to fail.** It is used when it is built and `<tool> --version` ends with 0 in the build environment, at the least version needed, which is asked in each build: the Python that runs it may be gone. Otherwise the library's build goes on as if the index had no such package: the error is the one about the machine's own tool, with its help, and says after it why the index's was no use, with the first line of what failed (`` `pixman` needs `meson` 1.3.0 or newer, and /usr/bin/meson is 0.63.3; the index's `meson` cannot be used here: Meson works correctly only with python 3.10+ ``). It is no dependency of the library: nothing of it is searched or linked. Each tool is linked into `build/<name>-<key16>.tools/`, which is put first on `PATH`. That folder is how the user's `PATH` is let in, and all it lets in: the commands see the tools the recipe names, at the paths found here, and nothing else from the user's `PATH`.

   On Windows the build environment's `PATH` is Visual Studio's ([toolchain.md](toolchain.md), "Build environment"), which holds `nmake`, `cl` and `lib`; a name is found as `<name>.exe` (or `.com`), and a program of MSYS2 or Cygwin is passed over (its folder, or the `usr\bin` beside it, holds `msys-2.0.dll` or `cygwin1.dll`: Git for Windows' `usr\bin` and its `bin\sh.exe`), because it reads paths its own way, which a Visual C++ build does not expect (OpenSSL's Windows notes ask for a native Perl such as Strawberry Perl, and Git's MSYS Perl is often first on `PATH`); when only such a program is found, the error's help names it. The folder holds no links there: Windows makes links only with a privilege, and a program loads its DLLs from its own folder, which a link is not in. For each tool that Visual Studio's `PATH` does not hold it has a `<tool>.bat` instead, which starts the tool at the path found here (kept in the environment variable `MUD_TOOL_<tool>`, so that a path in any alphabet survives `cmd`), so a build that runs a tool by bare name finds it: Meson looks for `gperf`, `flex` and Python scripts' interpreters that way. A command that starts with a tool runs it at the path found here, without the `.bat`. As elsewhere nothing else of the user's `PATH` is let in. `python3` is the chosen Python ([toolchain.md](toolchain.md), "Build environment"), because Python's installer makes no `python3.exe`, and `cmake` and `ninja` are the ones `mud` runs when `PATH` has neither. The help for `perl` is `winget install StrawberryPerl.StrawberryPerl`, for `nasm` `winget install NASM.NASM` (or `choco install nasm`), for `flex` and `bison` WinFlexBison, for `nmake` Visual Studio's C++ tools, and for `sh`, `make` and the autotools that the recipe is not one for Windows and needs a `windows` table of its own; on macOS `brew install <formula>`, with the Xcode command line tools as well for the programs they ship ([interception.md](interception.md), "Allowlists"). `mud doctor` reports Perl on Windows ([cli.md](cli.md), `mud doctor`).
2. Each package in `deps` is built first (`deps` is the dependency set: there is no discovery loop). The build key is taken with it.
3. The commands run in order in the build folder, in the build environment of [interception.md](interception.md) (offline variables, `PKG_CONFIG_LIBDIR` over the closure; `PKG_CONFIG`, which names `mud`'s own pkg-config, also `pkg-config` by its bare name but on Windows), plus `CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS` set to the values above. On macOS and Linux `CPPFLAGS` holds `-I<prefix>/include` of each package in `deps`, and on macOS `SDKROOT` and `MACOSX_DEPLOYMENT_TARGET` name the profile's, for what a script compiles without `CFLAGS`: its preprocessor, and the programs its build runs. The `install` commands also get `DESTDIR=<staging folder>`, so the library is configured for its final prefix and staged as in [store.md](store.md), steps 7 and 8. Output goes to the log. An install that wrote into the final prefix instead of the staging folder is an error whose help names `{destdir}`; what it wrote is removed. A command that exits non-zero is the error (`` building `openssl` failed: `make -j8` exited with 2 ``), with the log in its help.

   On Windows, as for a CMake build there, the install goes straight into the final prefix: `DESTDIR` is not set and `{destdir}` is empty, so a recipe that passes `DESTDIR={destdir}` passes it empty. An install that put nothing there is an error (`` `<name>` installs nothing ``); what a failed command left in the prefix is removed. A file the install writes outside the prefix is not noticed: there is no install manifest to read. Each argument is passed as it is, quoted for the program's own command line as `CommandLineToArgvW` reads it, so a path with spaces stays one argument; the paths placeholders give start with a drive. No shell is started: a recipe that needs `cmd` names it in `tools`.
4. From the installed-files check on, as for any entry: the shared-library check, target discovery, and, when the install holds no CMake package with targets, the package `mud` writes from `.pc` files, headers and one static library ([interception.md](interception.md), "Target discovery").

There is no cache check and no header check: no CMake cache and no Ninja log exist. The search restrictions do not apply. What the commands pick up from `/usr` (Linux) or the base system is not seen; on macOS the flags keep the compiler inside the SDK.

## Build key

[store.md](store.md), "Build key", has the whole object. Of a recipe it holds:

- The recipe as written, every key of it, as it is on the system it is built on (`settings.sources`, `settings.commands`): placeholders are not expanded, so the key holds no path of this machine. What they expand to is covered by the profile, the source, and `deps`. A recipe's part for that system is already added to its lists, so changing another system's part does not change the key.
- For `sources`, the text of the `CMakeLists.txt` `mud` writes (`generated`). It names the targets of each package in `deps` that are linked, which that package's own key does not say, and the entry's version.
- For `commands` asked for as a shared library, `BUILD_SHARED_LIBS` in `options`; for another system, `generated.target` ("For another system", above). No other build has either.
- For `commands`, each tool by its resolved path and the hash of its file (`tools`). A different `perl` is a different entry.
- The packages in `deps`, by their build keys, as for any entry.
- `options`, for `sources`, which passes them to its configure.

`tools_used` in the metadata lists the tools of `commands`, each `{ "entry": "<name>", "path": "<resolved path>" }`.

## Offline

Nothing is downloaded during a build: the commands run with the offline environment, and every input is a pinned source fetched before the build. A script that opens a connection by itself is not stopped, as for CMake builds.

## Known limits

- On Windows a `commands` recipe runs only the programs it names, without `sh`: a recipe written for Unix (`sh {source}/configure`, `make`) needs a `windows` table with one for Windows. In the index, `openssl` has one (Perl and `nmake`), `luajit` runs its own `msvcbuild.bat` through `cmd`, and `libsodium` compiles the files of its Visual Studio project with `cl` through `cmd`; `libpq`, `glib`, `cairo` and `fontconfig` run Meson, `libffi`, `tre` and `proxy-libintl` run `cl` through `cmd`, `check` builds one target of its CMake build; `libusb` and `libmicrohttpd` use a `sources` recipe there, and `hwloc` its CMake build. Entries with no build for Visual C++ say `systems = ["linux", "macos"]`.
- `{cflags}` is one argument, as every placeholder is. A recipe that calls `cl` itself passes the flags through `cmd`, which reads its command line itself (libsodium). `cmd` leaves `%NAME%` as it is written when the variable is empty, as `LDFLAGS` is there: set such a variable, do not add to it.
- `nmake` builds one file at a time. OpenSSL's makefile compiles each object with its own `cl` call, so `/MP` (or `CL=/MP`) does not help either; only `jom`, which `mud` does not provide, would build it in parallel.
- The programs a script calls from the base system (`sed`, `awk`, `sh` through a `#!`) are neither listed nor in the key, like the tools a CMake build finds ([store.md](store.md), "Known gaps").
- **A home with a space in its path.** A `configure` made with automake refuses a source or build folder with a space, with or without dependencies, and behind a link without one the build fails all the same: libgpg-error's makefiles write the prefix into the compiler's flags without quotes, and readline's into its install commands. The prefix cannot be such a link itself: it is compiled into libraries, and a link outside the home, in `/tmp` say, would not last and could be made by somebody else. So these recipes need a `MUD_HOME` without a space, and the error of a failed command says so when the home has one. Meson's and CMake's builds, and `sources` recipes, take a space.
- A `sources` recipe's `deps` are linked whole: it cannot link one target of a dependency and not another.
