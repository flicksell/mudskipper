# Changelog

What changed for people who use `mud`, by version. The versions are [releases](https://github.com/flicksell/mudskipper/releases); until 1.0, a new second number may change what a project or a command means, and says so here.

## Unreleased

Fixed:

- **A project went on building with a file that is no longer made.** After `src/version.h.in` was renamed or deleted, the `version.h` made from it stayed, and the build failed only on another machine.
- **`mud install` into the same folder again** deletes the files that your project no longer has, unless you changed them there. An old picture, or a header you had deleted, was given to people with the rest ([how](docs/ship.md)).
- `script = ["./check.sh"]` in a `[[test]]` starts a script that is beside `mud.toml`. It said that there is no such file.
- **Windows:** `script = ["python3", "tests/spec.py"]` runs with the Python you have installed. Nothing there is called `python3` but a stand-in that points to the Microsoft Store.
- When a script's program is not on your `PATH`, the error says so.
- When a header of your own is not found, the error says what to write: the line for `mud.toml`, the folder in front of its name, or the command that adds the other package of the workspace.
- A header of a test library that only your tests include is added with `mud add <name> --dev`, as the error now says. Without `--dev`, everyone who uses your library would need it.
- A name that isn't known in a file to fill in, such as `@VERSION@`, is told the right one.
- A key under the wrong table, such as `gui` in `[package]`, or under another name, such as `exclude`, is told where it goes. `[bin.mac]` was taken for `main`.
- `mud test -v` shows what each test prints.
- When a file that a pattern in `main` matches has no `main()`, the error names the pattern.
- **Windows:** when a header in `src/` takes the place of the system's with the same name, the error says so.
- `mud init --pure` writes a library of this machine into `libs` by the name of its file. It wrote `ternkit-1` for `libTernKit-1.2.a`, which names no file.
- `mud compare` names a library whole (`lua5.4`, it said `lua5`), and takes one library under two spellings for the same.
- Errors that had no help in some wordings of CMake, `curl`, Clang, Visual C++ and Windows now have it, such as a missing library or target, missing certificates and a folder that may not be written.

## 0.1.2

- **From a CMake project to one without CMake files**, if you ever want to. `mud init --pure` writes a first `mud.pure.toml` from what CMake builds, `mud build --pure` builds from it, and `mud compare` lists what is different. Your CMake files go on working until you delete them ([how](docs/drop-cmake.md)).
- **Files that your program opens**: `files = ["assets"]` in a `[[bin]]` puts them beside it after each build, copies them again when you edit them, and `mud install` takes them along ([how](docs/new-project.md#files-your-program-opens)).
- **A program with windows**: `gui = true` in a `[[bin]]`. No console opens on Windows, with the `main()` you have, and on macOS you get an application, with an icon if `files` has one. `mud run` starts it and `mud install` installs it ([how](docs/manifest.md#a-program-with-windows)).
- The `name` of a `[[bin]]` or a `[[test]]` may have capitals.
- `mud run` starts a program to which `build.cmake` has given another name or folder. It said `No such file or directory`.

Fixed:

- **Windows:** a dev build stopped with errors in `mud-no-window.cpp`, a file of `mud`'s own, when the project had a header called `io.h` or `signal.h`.
- `find_library` and its kin with `REQUIRED`, whose variable `variables-from-machine` lists, stopped the configure before the machine was searched.
- **A library could be built with a header of the machine** after the folder of `mud` (`~/.mud`, or `MUD_HOME`) was moved: its `.pc` files named the old place. The folder can now be moved ([how](docs/how-it-works.md#move-the-folder)).
- **On a network that puts its own certificates in place of the servers'**, the error and `mud doctor` say what to set, for `curl` and for `git`, or what to install on Windows. `mud doctor` said that github.com does not answer, or that all was well when only `curl` could reach it.
- A private archive is fetched with the login in `~/.netrc`. It could not be fetched at all.
- When a server answers 401, 403 or 429, when a proxy asks for a password, or when git's connection breaks off, the error says what to do. `mud doctor` gives the reason why github.com does not answer. A failure of git over ssh says what ssh said, such as `Permission denied (publickey)`.
- When a library asks `pkg-config` for a library that its entry does not name, the error gives the `deps` line to add.
- `mud` no longer warns that a project takes SQLite and others from this machine too when only CMake's own search module asked `pkg-config` for a hint.
- When the commit in `mud.lock` is gone, the error names `mud update <name>`. It used to say that a part of `mud.lock` should be deleted.
- `mud doctor` prints what takes the space in `mud`'s folder.
- An existing CMake project with libraries of `mud` is not configured again each time you go from `mud build` to `mud build --release` or back.
- After `sudo mud build`, the error about libraries that belong to another user gives the command that makes them yours. In a folder that several people share, it says that each needs one of their own, and `mud doctor` finds both.
- **Linux:** a program that cannot be started from a disk that lets no program run (`noexec`) gets an error that says so.
- **Linux:** with `MUD_HOME` on a disk that lets no program run (`noexec`), the error says so. It said that the archive of CMake holds no program.
- **macOS:** a debug build with `moltenvk` stopped at the first call of Vulkan with `Cereal Archive definitions incomplete`, now that libraries keep their assertions, and a release build was told of 16 descriptor sets where there are 8. MoltenVK was built with another version of SPIRV-Cross than its own. A project that has it in `mud.lock` needs `mud update moltenvk`.
- **macOS:** a project on an exFAT disk builds without a warning about files in `.mud/` that are not `mud`'s. With `MUD_HOME` on such a disk nothing could be built, and CMake reported a parse error; now an error says so.
- **macOS:** adding a toolchain file no longer says that another version of the same compiler is used.
- **Windows: a second user, or a new session, with the same `MUD_HOME`** got a compiler that could compile nothing, because it was given the first one's folder for temporary files.
- **Windows behind a proxy that replaces certificates:** downloads failed with `CRYPT_E_NO_REVOCATION_CHECK` though the browser and git worked.
- **A damaged cache or store:** an entry that had lost its own list of files was taken for whole, and a CMake or Ninja that was cut short was not downloaded again. A library that the linker calls corrupt is named, with the folder to delete.
- **Windows: a project or a `MUD_HOME` on a network share** without a drive letter is an error that says how to give it one. It ended in a long report that the compiler is broken.
- A `MUD_HOME` with quotes in it, with a `~` or with `%LOCALAPPDATA%` as written is an error. `mud` made a folder of that name in each project.
- A server that stops sending while git fetches is given up on after one minute, not three.
- `mud add` in a folder that its workspace does not list says to add it to `members`. `mud update <name>@<version>` for a library from git says what to change in `mud.toml`.
- The lines `-- Configuring done` and `-- Generating done` no longer appear in a build that CMake configures again by itself.
- When `mud` takes Meson or `gperf` from the index and this machine cannot build or run that one, the error is about the machine's own again, with how to install it, and says why the index's is no use.
- When a project needs a library as a shared one and `mud` can build it only as a static one, the error says so. It named an option that was then refused.
- **Compilers that know C++20 by its working name only**, such as the GCC 9 of Ubuntu 20.04, build libraries with a configure script or a Meson build, such as `libev`, in a C++20 project. They were given `-std=c++20`, which they refuse.
- **Windows:** a library may use the DIA SDK that comes with Visual Studio. It was refused as one that takes something from the machine.
- When a library needs Python and this machine has none, the error says how to install it. It said that `Python3` is neither a dependency nor in the index.
- **Windows: a larger project in a folder with a letter outside ASCII** did not link (`LNK1104`), nor did a small one in a folder such as `R&D é`. For a user whose own name has such a letter, larger projects with libraries need `MUD_HOME` set to another folder ([Troubleshooting](docs/troubleshooting.md#lnk1104-for-a-library-that-is-there)).
- An error in `mud.lock` names the file from the current folder, as one in `mud.toml` does.
- **Moving a library to `mud` in an existing CMake project**, most of all on Windows with vcpkg:
  - What a static library needs is linked with it, also when the project finds the library by its file name or with a Find module: `setupapi.lib` for SDL2, a framework on macOS, the libraries it was built against.
  - The headers of a library that has moved are used, not those that vcpkg or Homebrew has for the same library in one folder with all others. The link failed with `unresolved external symbol __imp_...`. The headers of the libraries that stay are still found there.
  - OpenSSL moves when vcpkg provides it, and when `OPENSSL_ROOT_DIR` is set.
  - `libtiff` can be used together with `libjpeg-turbo`.
  - `mud add` says at once when the project asks CMake for a version that the index does not have. It took until all was built.
  - The error of a build that fails names the target, the variable or the other library that is the reason.
- The documents were followed step by step on Linux, macOS and Windows, and corrected where something else happened.
- A test or a program that does not link because it has no `main` gets an error that says so, and where doctest has one ([Tests](docs/new-project.md#tests)). Tests written with GoogleTest have one without a word in `mud.toml`; a project that has `googletest` already gets it with `mud update googletest`.
- **`mud update` keeps the versions of the libraries that your libraries bring.** It took them out of `mud.lock`, and the next build chose again. Now they move as the others do, one that nothing needs any more is taken out with a line that says so, and with nothing new it says `mud.lock is up to date`.
- **A new version of a vendor's SDK, unpacked over the last one, could go unnoticed:** the program kept what it had from the old header, or the old library, when the new files were older than the last build. The same could happen after the system's package manager updated a library that the project takes from the machine. Your code is compiled again now.
- **Windows: `mud run` and `mud test` find the DLLs** of a library that is taken from this machine, such as OpenSSL in `C:\Program Files`. The program ended with "a DLL that was not found".
- `mud install` no longer puts the code that only your programs share, in `src/` without public headers, into the folder as a library with a CMake package.
- `mud install` says how to go on when a folder cannot be made without an administrator. With `-p` it names the member, not `workspace`, and it no longer says that `mud` built a shared library that came as a compiled file. With `DESTDIR` on Windows it names the place without the drive. For `--release` the error says that this is what it does already.
- When the release build lacks a header of compiled files with `profiles = ["dev"]`, the error says so, as it does for other libraries.
- A name in `targets` that a CMake package does not have is named in the error.
- **Linux:** a program was linked again in every build when compiled files that it uses are in a folder with a space in its name.
- `mud add <name>` warns when the library is there in some builds only. In a workspace it takes the settings that another member has for the library. It was refused, because the two entries differed.
- After `mud remove zlib` on a system with a `zlib.h` of its own only the link failed, and nothing said why. The error now says which library to add.
- `mud status` lists the system libraries that `links` names, and `mud compare` counts a test as a test, and not as a program too.
- `mud update` says that `mud.toml` has a library from elsewhere when it takes one out of `mud.lock` for that. It said that nothing needs it any more.
- When a source file for Windows is compiled on another system, or the reverse, the error says where to name it in `mud.toml`. `[lib.win32]` and the like are told how the four tables are called.
- `mud compare` and `mud init --pure` no longer name a header twice, once with `{cmake_ninja_workdir}` in front, when the build makes it at the top of its folder.
- `mud search http` lists the libraries for HTTP. It listed the whole index, because every address has `https` in it. `mud search http server` finds what has both words, and is no longer an error.

New:

- **The version and the commit in your code**, without a `build.cmake`: `src/version.h.in` with `@PROJECT_VERSION@` and `@GIT_COMMIT@` in it is filled in, and your code includes `version.h` ([The version in your code](docs/new-project.md#the-version-in-your-code)). The templates of a CMake project work as they are.
- **Tests with arguments, in a folder, or that are scripts:** `args`, `folder` and `script` in `[[test]]`. In a script, `{bin.calc}` is your program `calc`. `main = "checks/*.cpp"` is a test for each file, and the same works for `[[bin]]` ([Tests](docs/new-project.md#tests)).
- **Files left out of a pattern:** `sources = ["src/**/*.cpp", "!src/**/*_bench.cpp"]`.
- **Header folders for one part of a project:** `include` in `[[bin]]` and `[[test]]`, and `private-include` in `[lib]` for what only the library itself needs.
- **`mud install --prefix <folder>`** puts what you built where others can use it: programs in `bin`, with the shared libraries that `mud` built for them, or a library with its headers, a CMake package for `find_package` and a `.pc` file for pkg-config. Nobody needs `mud` to use the result ([Give your program or library to others](docs/ship.md)).
- **A library that is already on your machine** can be used without a line of CMake: installed (`openssl = { from-machine = true }`, a CMake package, a pkg-config module, or a library by its name) or as prebuilt files (`path` with `libs`), with different files for each system and for the debug build. `mud add <name> --from-machine` writes the entry. It is the exception: `mud` counts such libraries at the end of each build and gives the command that has it build one instead ([A library that is already on your machine](docs/from-machine.md)). `mud` 0.1.1 refuses these keys.
- **`build.cmake` can look things up on your machine** when `mud.toml` says so: `from-machine`, `pkg-config-from-machine`, `variables-from-machine` and `environment` work without a `CMakeLists.txt`, and `from-machine = ["*"]` holds nothing back from it ([`build.cmake`](docs/build-cmake.md#look-something-up-on-your-machine)).
- **A library for some builds only.** `profiles = ["dev"]` in its entry, or `mud add tracy --profile dev`, keeps a profiler, validation layers or a debug overlay out of `mud build --release`: not fetched, not built, not linked ([Only in dev builds](docs/library-settings.md#only-in-dev-builds)). Older versions of `mud` refuse a `mud.toml` with the key.
- **What only one system needs.** `[lib.windows]`, `[build.macos]`, `[bin.linux]` and `[test.unix]` hold the files, definitions and system libraries of that system ([how](docs/cross-platform.md#your-own-code)). `unix` is every system but Windows, also in the settings of a library. Older versions of `mud` refuse these tables, and the keys of the next three.
- **`links` names libraries of the system**: `links = ["ws2_32"]`, `["-framework Cocoa"]`, `["OpenGL"]` ([Libraries of the system](docs/cross-platform.md#libraries-of-the-system)). A `sources` recipe takes the same words.
- **`flags` in `[build]`** gives your own code compiler flags, and `[[bin]]` and `[[test]]` take `defines` ([C++ version and warnings](docs/new-project.md#c-version-and-warnings)).
- **A library on some systems only.** `systems = ["linux"]` in its entry, or `mud add backward-cpp --system linux` ([how](docs/cross-platform.md#a-library-on-one-system-only)).
- **Objective-C, assembly and Windows resource files** are compiled like any source file, on the systems that use them ([Source files](docs/manifest.md#source-files)). When your `build.cmake` adds such a file already, it is compiled once, and a warning says which line you can remove.
- **Shared libraries from recipes.** `options = { BUILD_SHARED_LIBS = true }` works for a library with a `sources` recipe too and, on Linux and macOS, for one with an `autotools` or `meson` recipe, such as `libusb` ([Use a shared library](docs/dependencies.md#use-a-shared-library)).
- **Libraries with a configure script or a Meson build are built for another system** with the same toolchain file as the rest, such as `libffi`, `libusb` and `ncurses` ([Build for another system](docs/cross-compile.md)). They were refused. Those with a build system all their own, such as `openssl`, still are.

Changed:

- **A `src/signal.h` no longer takes the place of the system's `<signal.h>`**, except with Visual C++ and `clang-cl`: `#include <x.h>` does not look in `src/`. A project that writes `<...>` for its own headers builds as before, and a warning names the first such line ([What `#include` finds](docs/manifest.md#what-include-finds)).
- A test may include one of the library's source files, to reach its `static` functions. Each symbol was there twice.
- **Windows: your own code is compiled with `/utf-8` and `/Zc:__cplusplus`, and without warnings about `fopen` and `strcpy`.** Libraries are not. The [reference](docs/manifest.md#build) says how to undo each.
- **Windows: the libraries of a debug build are optimised**, as they were on Linux and macOS. In a debug build a physics step with Jolt takes a twelfth of the time, and packing a texture with KTX a sixteenth ([Debug and release](docs/new-project.md#dev-and-release)). The first debug build takes longer: twice as long for these two.
- **Linux and macOS: the checks inside libraries (`assert`) are on in a debug build**, as they are in your own code and on Windows. Before, a library whose header gives a class more members in a debug build disagreed with the program about that class.
- **`debug-dependencies = true` builds libraries without optimisation** on Linux and macOS too, so that a debugger goes through them line by line.
- **Every library is built once more** after the upgrade: the first `dev` and the first `release` build of a project say so.
- The documentation lists [switches of CMake](docs/manifest.md#cmake) that you can set in `mud.toml`, such as link-time optimisation.
- The documentation says how to upgrade and uninstall `mud`, and what stays behind.

New in the documentation: [Behind a proxy](docs/troubleshooting-libraries.md#behind-a-proxy), [a damaged cache](docs/continuous-integration.md#when-the-cache-is-damaged), and [the setup for VS Code's C/C++ extension and Visual Studio](docs/editors.md).

## 0.1.1

Fixed:

- **Windows: `mud` ended without a word** when the name of the user or of a folder had a letter outside ASCII, such as `José`. Colours and such letters are shown as they are in every console.
- **Alpine and NixOS** need no `MUD_CMAKE` and `MUD_NINJA` any more: where the CMake and Ninja that `mud` downloads cannot run, it uses the system's. On Alpine install `ninja-build`, which goes together with `meson`.
- **On Nix**, libraries built with CMake are no longer refused for the headers of glibc, and a new `nix-shell` does not configure an existing project again.
- **An interrupted build left a wrong result** in some cases: after Ctrl-C, a `mud` that was killed, a full disk, a clock that was set back, or files deleted from `mud`'s folder. The next run goes on from there, and makes again what was damaged, with a warning.
- **The version that `[overrides]` names** is the one that is built, also in a workspace and when `mud.lock` had a higher one. A pin with a letter or a pre-release in its version, such as `1.1.1w`, is kept when the index no longer has it. `mud update <name>` works for a library that only other libraries need.
- **macOS: older releases and both processors.** Libraries are built for the deployment target and the architectures of the project. An isolated build no longer replaces the project's deployment target with this Mac's ([Supported systems](docs/cross-compile.md#older-macs-and-both-kinds-of-mac)).
- An isolated CMake project that uses a library of `mud.toml` without `find_package` gets the library's own header. On macOS it got the SDK's, of another version, for zlib and others.
- An updated compiler or SDK is noticed by the next build, which says why it builds the libraries again.
- **Moving a library with `mud add`** in an existing CMake project left some projects that did not build, or that built with the header of the machine's copy. The store's headers now come first, what has to move together moves in one `mud add` and goes back in one `mud remove`, and a library that is given with only a plain name is linked by it.
- **Windows: Ctrl-C ends a build** also while a step pays no heed to it.
- **Windows: a test that does not find a DLL** of an existing CMake project fails at once in `mud test`. Windows opened a window that waited for an answer.
- **Projects that use CPM.cmake** are configured once after an edit of a CMake file, not twice.
- **A zip archive with a symbolic link** is unpacked. GitHub's zip archives of many repositories have one, and `mud` refused them.
- **A download from a server that sends nothing more** ends after a minute, with what to do. It waited for ever.
- **Windows: a file in use, or a path that is too long**, is named in the error, with what to do.
- **A merge conflict in `mud.lock`** is an error that says how to resolve it without losing the pins. It used to say that the file should be deleted.
- `mud.lock` keeps the line ends that git gave it on Windows.
- **Less waiting in large CMake projects.** After an edit of a `CMakeLists.txt`, and in `mud status`, `mud` went through the project's folders again for each library the project looks up: up to 25 seconds in ITK on Windows, now about one. A project that downloads files in its configure is no longer configured twice after an edit.
- **What to install** is said for openSUSE and Alpine too, in every error and in `mud doctor`; the documents have [a command for each distribution](docs/platforms.md#install-what-is-missing). A missing Meson is the distribution's package first. When a library's build fails that needs packages of the system, the error names them where the index knows them.
- A per-user folder that cannot be written is an error that names `MUD_HOME`, and `mud doctor` finds it before the first build. A machine without certificates is told to install `ca-certificates`.
- `mud doctor` and the error about a missing compiler say what is wrong when Apple's developer tools are installed and do not answer.
- A build that fails because an Objective-C file in `src/` is not compiled names the file.
- `mud add fmt nlohmann-json` adds `nlohmann-json` when `fmt` is in `mud.toml` already, and says that `fmt` stays and at which version. It used to stop and add neither. When all are there already, it says so, changes nothing and succeeds.
- `mud add fmt@11.2.0`, when another version of `fmt` is there, now says all that has to be done: change the version in `mud.toml`, then run `mud update fmt@11.2.0`. With the first alone, `mud.lock` kept the higher version.
- `mud add ZLIB`, with a name as `find_package` writes it, says that the library is called `zlib`.
- `fmt = 12` in `mud.toml` is still an error, and says that a version is written in quotes.
- The documentation says how long the path of a project can be on Windows: under 145 characters, also where Windows is set to allow longer ones.
- An isolated build that does not find Python's development files says to add `from-machine = ["Python"]`. It used to say that the machine does not have them, also when it did.
- `mud clean` says so when there is nothing to remove.
- A toolchain file that sets another compiler was refused; the libraries are now built with that compiler.
- **macOS:** a project that asks for a macOS release or for processors that one of its libraries cannot be built for builds again once you change that. `mud` kept building the libraries for the old choice, until `mud clean`.
- **macOS:** two source files of a target whose names differ only in case, on a disk that tells them apart, are an error that names them. CMake compiled one of them and left the other out without a word.
- **Linux:** another compiler first on your `PATH`, as after `scl enable gcc-toolset-14 bash`, is used by the next build. A project that was built before kept the old one without a word.
- Installing Python, or choosing another one, no longer builds every library again, only those that use it.
- A per-user folder with a space in its path, beside a folder of the name up to the space (`ann lee` beside `ann`), no longer has libraries refused for the other folder.
- `mud status` says `not built` for a library that was added and has not been built.
- On Amazon Linux 2 the commands that install something use `yum`.
- An error for a missing header names the library to add when GCC speaks another language than English, too.
- Libraries build on systems with a glibc older than 2.28, such as Amazon Linux 2, where `mud` refused one of the system's own headers.
- A project folder that cannot be written, a disk that fills up while a tool is unpacked, a `src/Main.cpp`, and `CC="ccache gcc"` in an isolated build now get an error that says what to do.
- `mud doctor` no longer calls GCC 8 and 9 too old for C++20.
- **A failed `assert` or an exception that nothing catches no longer stops `mud test` and `mud run` on Windows** at a window that waits for an answer, which nobody sees on a build server. The program ends and its message is shown.
- **A build on Windows ends with the reason when another program holds one of its files**, such as a virus scanner. With `build.ninja` held it went on for minutes, and with others it said only that building had failed.
- A project works in a folder whose name has a `&` or a `^` on Windows, such as `R&D`. A `;`, which CMake cannot have in a path, is an error that says so.
- `mud run` says so when your program crashes: `was ended by SIGSEGV (segmentation fault)`, or on Windows `was ended by an access violation (0xC0000005)`. It ended without a word. On Windows `mud test` says it of each test.
- `mud doctor` no longer calls a working MinGW a fault. Without Visual Studio and with a `g++` on `PATH`, the error says how to use that one. With `clang++` and no Visual Studio, it says that this is missing.
- A `cpp` that the compiler does not have is said to be the reason, also in a project with libraries.
- A CMake project whose own `Find<Name>.cmake` declares the library with `FetchContent` gets it from `mud`'s store, and `mud add` moves it over. It failed with targets that exist already. `mud status` no longer says of such a module, or of one that only asks for other packages, that it comes from this machine.
- When a configure fails for another reason than the declared libraries, `mud` no longer says that its copies of them do not fit. When a project turns away the version of the store and then fails, the error says which it asked for.
- `mud list` suggests `mud status`, `mud uninstall` suggests `mud remove`, and `mud add json` says how to see all libraries of that kind. `mud update` no longer says that it removes a library which the next build pins again.

New:

- **Building for another system** with a CMake toolchain file, on Linux, macOS and Windows: every library is built with the file that `[cmake] toolchain` names, and kept apart from builds for other systems ([Build for another system](docs/cross-compile.md)). Among them Android, WebAssembly and, from Windows on x64, Windows on ARM.
- `mud build --toolchain <file>`, and the same for `run` and `test`, builds for another system without a change to `mud.toml`, in a folder of its own.
- A library that runs a program while it is built for another system gets one that is built for this machine. With a file for this machine's own system, such as one that names another compiler, the library's program runs as it was built with that file.
- So does a project that runs its own programs while it is built, such as a code generator or a shader compiler: `mud` builds those for this machine as well, and the project needs no change ([Programs your build runs](docs/cross-compile.md#programs-that-your-build-runs)).
- `[cmake] toolchain` works in a project without a `CMakeLists.txt` too.
- A library with a `PATCH_COMMAND`, or CPM's `PATCHES`, is built from a patched copy of its pinned source. It was left to CMake, or in an isolated build not patched.
- `mud init -D <name>=<value>` keeps an option of the project's CMake in `mud.toml`.
- **Shared libraries.** `options = { BUILD_SHARED_LIBS = true }` on a library builds it as a `.so`, `.dylib` or `.dll`, and the program that uses it starts from `mud run`, from tests and by hand ([Use a shared library](docs/dependencies.md#use-a-shared-library)). For libraries with a CMake build of their own.

Changed:

- **Every library is built once more** after the upgrade: the first `dev` and the first `release` build of a project say so. The old builds stay in the store until you delete them.
- **`mud update` stops before a release that may break your code**, such as fmt 12 after fmt 11, and prints the command that takes it. 0.1.0 took the newest version there was. `mud add` does the same for a library that the project has already ([Breaking releases](docs/dependencies.md#breaking-releases)).
- A version in `mud.toml` no longer means one beyond such a release: `"1.4"` is never met by 2.0. When two libraries, or you and a library, ask for versions on both sides of one, the build stops and says who asks for what. A `mud.lock` that pins a version keeps it.
- **An older `mud` keeps up with the library index.** It passes over what a newer index says that it does not know, where 0.1.0 refused the whole index. When it needs to be newer to read the index, it goes on with the copy it has and says once how to update `mud`. An error about a library that the copy does not have says so too.
- `BUILD_SHARED_LIBS = true` among a library's `options` gives a shared library. It used to build a static one, or end in an error.
- A version under `[overrides]` that had no effect has one now: the next build may take another version of that library, and change `mud.lock`.
- On macOS, the libraries of a project that sets a deployment target or architectures are built once more, for those.
- A library of which only pre-releases are left is an error until `mud.toml` names one of them. The newest of them used to be taken.
- For those who use an index of their own: symbolic links in an index are refused, and one that is fetched from a server can name no source on this machine ([the rules](docs/contracts/index.md#what-an-index-may-make-mud-do)).

## 0.1.0

The first version, a preview.

What it does:

- **New projects.** `mud new`, `mud build`, `mud run` and `mud test` build a C or C++ project from a short `mud.toml`. `mud` runs CMake and Ninja and brings both.
- **Libraries by name.** `mud add fmt` takes a library from an [index](https://github.com/flicksell/mudskipper-index) of 381, pins its commit in `mud.lock`, builds it from source with your compiler and keeps it for all your projects. Libraries also come from git, an archive or a folder.
- **Existing CMake projects.** `mud build` builds one with no file changed. `mud add` moves one library at a time from the machine to `mud`, and `mud remove` moves it back.
- **Isolated builds.** A project built from `mud.toml` takes no library from the machine, and every build says at its end whether it did.
- **Workspaces**, tests, continuous integration, and completions for bash, zsh, fish and PowerShell.
- Linux (x86-64, arm64), macOS (Apple Silicon, Intel) and Windows (x86-64), with GCC, Clang, Apple Clang and MSVC.

What it does not do, in short ([Limits](docs/limits.md) has all of it):

- no prebuilt libraries, and no shared ones: each is built from source once, as a static library;
- one version of a library in a build, and no upper limits on versions. `mud update` takes the newest version, also across a major release, and says so;
- no cross-compilation, C++20 modules in a `mud.toml` project, CMake presets, or generators other than Ninja;
- no command to install or package a program;
- no sandbox: building a library runs its build scripts as your user;
- on NixOS isolated builds do not work, and on Alpine it needs the system's own CMake and Ninja.
