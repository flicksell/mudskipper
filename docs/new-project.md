# A new project

This guide shows how a project built from `mud.toml` is laid out, and how to give it more programs, tests, compiler settings and CMake code of your own. [Getting started](getting-started.md) creates a first one step by step.

## Create it

| To make | Run |
|---|---|
| An application in a new folder | `mud new hello` |
| A library with a test in a new folder | `mud new calc --lib` |
| Either one in the current folder | `mud init`, `mud init --lib` |

`mud init` takes the package name from the folder and leaves files that exist alone. A name starts with a lower-case letter and goes on with lower-case letters, digits, `_` and `-`; when the folder has another kind of name, give one with `mud init --name my-app`.

You can run `mud` anywhere inside the project. It uses the nearest `mud.toml` above the current folder.

## Where files go

With no more than `[package]` in `mud.toml`, the files on disk decide what is built:

| On disk | What it makes |
|---|---|
| `src/main.cpp` | A program named after the package |
| `src/bin/<name>.cpp` | A program called `<name>` |
| Every other source file under `src/` | The library, named after the package |
| `include/` | The library's public headers |
| `tests/<name>.cpp` | A test called `<name>` |

- Source files end in `.cpp`, `.cc`, `.cxx`, `.c++` (C++) or `.c` (C), in lower case. Files and folders whose names start with `.` are skipped.
- Only direct children of `src/bin/` and `tests/` are programs and tests. `src/tools/main.cpp` is a library source.
- `include/` without any library source makes a header-only library.
- The library links everything in `[dependencies]`. Programs and tests link the library and `[dependencies]`; tests also link `[dev-dependencies]`.
- You can include headers from `include/` and `src/` everywhere in the package. Projects that use your library see `include/` only.
- Two programs, or two tests, need names that differ in more than upper and lower case.

Add or delete a file and run `mud build`; nothing has to be listed.

## Several programs

Put each program in `src/bin/`, and pick one with `--bin`:

```mud
$ mud run
error: package `calc` has several executables
  help: choose one with `--bin <name>`: one, two
$ mud run --bin one
```

`mud build` builds all of them, into `.mud/build/dev/bin/`.

## Tests

A test is a program that returns 0 when it passes. Run all of them with `mud test`, or some by name with `mud test add parse`. Each one runs with the project's root as its current folder, so it can open its data files by relative path.

A test library belongs in `[dev-dependencies]`, which only tests link:

```mud
$ mud add doctest --dev
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding doctest 2.5.3 to dev-dependencies
```

Each file in `tests/` is a program of its own and needs a `main`. The test libraries bring one:

| Library | How a test gets its `main` |
|---|---|
| `catch2`, `googletest` | Nothing to do: a `main` of your own, when there is one, takes the place of theirs |
| `doctest` | `#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN` before the `#include`, in each file |
| `googletest` with mocks | `googletest = { version = "1.18.0", targets = ["GTest::gmock_main"] }` in `mud.toml` |

A failing test prints its output, and `mud test` exits with 1. On Windows too, a failed `assert` or an exception that nothing catches ends the test, or the program of `mud run`, with its message, and opens no window.

## Language standard and warnings

```toml
[package]
name = "game"
version = "0.1.0"
cpp = 23
c = 17

[build]
warnings = "all"
warnings-as-errors = true
defines = ["GAME_TRACE=1"]
```

`cpp` is 20 unless you set it. `[build]` applies to the code of this package only, not to the libraries it uses and not to projects that use it. To give a definition to the users of your library, use `[lib] defines`. The flags behind each `warnings` value are in the [manifest reference](manifest.md#build).

## Your own folder names

When your folders are called something else, describe the targets in `mud.toml`:

```toml
[package]
name = "calc"
version = "0.1.0"
cpp = 20

[lib]
sources = ["core/**/*.cpp"]
include = ["headers"]

[[bin]]
name = "calc-cli"
main = "apps/cli.cpp"

[[test]]
name = "arith"
main = "checks/arith.cpp"
```

Each kind of table replaces the automatic search for its own kind: with one `[[bin]]`, only the programs you list are built, while tests are still found in `tests/` until there is a `[[test]]`. The file of a `[[bin]]` or `[[test]]` never becomes part of the library, even when a pattern in `[lib] sources` matches it.

## Dev and release

| | `mud build` | `mud build --release` |
|---|---|---|
| Your code | No optimisation, debug information | Optimised |
| Libraries | Optimised | Optimised |
| `assert`, in your code and in libraries | On | Off |
| Folder | `.mud/build/dev/` | `.mud/build/release/` |

With MSVC, code for the debug runtime and code for the release runtime cannot be linked together, so there a library is always built for the same runtime as your own code. In a debug build that is the debug runtime, whose containers (`std::vector`, `std::map`) check every access: a library that uses them a lot is slower than in a release build, though it is optimised.

On every system the two are separate builds of each library, side by side in the [store](how-it-works.md#the-store), the folder in which `mud` keeps what it has built. So the first `mud build --release` builds the libraries once more, and after that you can go from one to the other without waiting.

Libraries have no debug information: it makes a large one several times larger on disk, and most people never look inside. A debugger steps over their functions. To step into them, ask for libraries that are built as your own code is, with debug information and without optimisation; every library is then built once more:

```toml
[build]
debug-dependencies = true
```

A library that only one of the two should have, such as a profiler, gets [`profiles = ["dev"]`](dependencies.md#only-in-dev-builds) in its entry.

## Custom CMake: `build.cmake`

For what `mud.toml` has no key for, such as generated sources, sanitizers or platform flags, write a `build.cmake` beside `mud.toml`. `mud` includes it at the end of the CMake file it generates, when all targets exist. This one belongs to a program called `tool`: it writes the version of the package into a copy of `src/version.cpp.in`, and turns a sanitizer on in the `dev` profile:

```cmake
configure_file("${MUD_PROJECT_DIR}/src/version.cpp.in" "${CMAKE_BINARY_DIR}/version.cpp" @ONLY)
target_sources(bin_tool PRIVATE "${CMAKE_BINARY_DIR}/version.cpp")

if(MUD_PROFILE STREQUAL "dev" AND NOT MSVC)
  foreach(target IN LISTS MUD_BINS MUD_TESTS)
    target_compile_options(${target} PRIVATE -fsanitize=undefined)
    target_link_options(${target} PRIVATE -fsanitize=undefined)
  endforeach()
endif()
```

Fedora keeps the libraries behind `-fsanitize` apart from the compiler: when the linker cannot find `libasan` or `libubsan`, run `sudo dnf install libasan libubsan`. GCC on a system with musl may have none, as on Void Linux.

The targets have fixed names:

| Kind | CMake target | File |
|---|---|---|
| Library | `<package>`, also `<package>::<package>` | `lib<package>.a`, or `<package>.lib` on Windows |
| Program | `bin_<name>` | `<name>` |
| Test | `test_<name>` | `test_<name>` |

and these variables are set:

| Variable | Value |
|---|---|
| `MUD_PROJECT_DIR` | The folder of `mud.toml` |
| `MUD_PACKAGE_NAME`, `MUD_PACKAGE_VERSION` | From `[package]` |
| `MUD_PROFILE` | `dev` or `release` |
| `MUD_LIB` | The library target, or empty |
| `MUD_BINS`, `MUD_TESTS` | Lists of the program and test targets |
| `MUD_TARGETS` | All of the above |
| `MUD_DEP_TARGETS` | What every target links from `[dependencies]`. Set only when there are dependencies |
| `MUD_DEV_DEP_TARGETS` | What tests link besides. Set only when there are dependencies |
| `MUD_AS_DEPENDENCY` | `TRUE` when another project builds this package as its dependency. There are no programs or tests then |

A header-only library is an `INTERFACE` target, which takes no `PRIVATE` settings: use `MUD_BINS` and `MUD_TESTS` as above rather than `MUD_TARGETS`. The [generated-source](../examples/generated-source/) example runs a script during the build.

### Programs that come with a library

Some libraries bring a program that generates code: `protobuf` has `protoc`, `glslang` a compiler for shaders. `mud` builds it with the library, and its CMake target is a command you can run during the build. Here `tool` has `glslang` in its `[dependencies]` and a shader in `shaders/mesh.vert`:

```cmake
add_custom_command(
  OUTPUT "${CMAKE_BINARY_DIR}/mesh.vert.h"
  COMMAND glslang::glslang-standalone --quiet --target-env vulkan1.3 --vn mesh_vert
          -o "${CMAKE_BINARY_DIR}/mesh.vert.h" "${MUD_PROJECT_DIR}/shaders/mesh.vert"
  DEPENDS "${MUD_PROJECT_DIR}/shaders/mesh.vert"
  VERBATIM
)
target_sources(bin_tool PRIVATE "${CMAKE_BINARY_DIR}/mesh.vert.h")
target_include_directories(bin_tool PRIVATE "${CMAKE_BINARY_DIR}")
```

The name of the target is in the library's CMake files. After the first build, `grep -r "add_executable(" ~/.mud/store/glslang-*/lib/cmake` prints it. On Windows the store is `%LOCALAPPDATA%\mud\store`. The [engine-start](../examples/engine-start/) example compiles a folder of shaders this way, and [protobuf-messages](../examples/protobuf-messages/) runs `protoc`.

### What `build.cmake` can do

It is ordinary CMake, run at the end, so it can do what CMake can: more targets, generated sources, another language, `install()` rules, commands that run while the project is built. A library needs none of it, not even one that is [installed on your machine or prebuilt](dependencies.md#a-library-that-is-already-on-your-machine): write it in `mud.toml`.

The build is isolated, so what `build.cmake` looks up on your machine is not found until `mud.toml` says that it may be:

```toml
[cmake]
from-machine = ["Doxygen", "CUDAToolkit"]   # find_package
variables-from-machine = ["NVCC"]           # find_program(NVCC nvcc), find_library, find_path
pkg-config-from-machine = ["gtk4"]          # pkg_check_modules
environment = ["BUILD_NUMBER"]              # $ENV{BUILD_NUMBER}
```

Or take the whole project out of isolation:

```toml
[cmake]
from-machine = ["*"]
```

Then nothing is held back from `build.cmake`: it finds what CMake finds, with your own environment and the network. That includes `ExternalProject` and downloads. Your `[dependencies]` still come from `mud`. Each build says `not isolated` at its end.

What it cannot change, since it runs last:

- Ninja does the building, and there are two kinds of build, debug and release.
- The compiler is chosen before: with `CC` and `CXX`, or `[cmake] toolchain`.
- It reaches your own code. How a library is built is said in its entry in `mud.toml`.

A project that needs even that can have a `CMakeLists.txt` of its own and still take its libraries from `mud`: [Existing CMake projects](adopting.md).

### Settings for `build.cmake`

To give `build.cmake` a setting from `mud.toml`, use `[cmake] options`:

```toml
[cmake]
options = { LARGE_PLANET_KM = 25000 }
```

## Install what you built

```mud
$ mud install --prefix /opt/hello
 Configuring hello v0.1.0 (release)
    Building hello v0.1.0 (release)
[1/2] Building CXX object src/main.cpp.o
[2/2] Linking CXX executable bin/hello
    Finished release in 1.32s, isolated
  Installing `hello` in /opt/hello
  Installing bin/hello
  Installing share/licenses/ (1 file)
```

`mud install` builds the `release` profile and puts the result into the folder you name. Nobody needs `mud` to use what is there, and you can move the folder or copy it to another machine with the same system.

| What | Where in the folder |
|---|---|
| Programs | `bin/` |
| The library | `lib/`; on Windows a DLL is in `bin/` |
| Its headers, those in `include/` | `include/` |
| What CMake and pkg-config need to find it | `lib/cmake/<name>/`, `lib/pkgconfig/` |
| `LICENSE`, `COPYING`, `NOTICE` and the like from the project's folder | `share/licenses/<name>/` |

A [shared library](dependencies.md#use-a-shared-library) that `mud` built for a program goes along, and the program finds it there. A library that you take [from your machine](dependencies.md#a-library-that-is-already-on-your-machine) is not copied, and `mud install` says so. Tests are not installed.

To install more, use CMake's own `install()` in `build.cmake`. These run after `mud`'s:

```cmake
install(DIRECTORY "${MUD_PROJECT_DIR}/assets" DESTINATION share/hello)
```

### A library for people who do not use `mud`

An installed library is an ordinary CMake package:

```cmake
find_package(calc 0.1 REQUIRED)
target_link_libraries(app PRIVATE calc::calc)
```

They configure with `-DCMAKE_PREFIX_PATH=<the folder>`. Without CMake, `pkg-config --cflags --libs calc` gives the flags when `PKG_CONFIG_PATH` has the folder's `lib/pkgconfig`.

- **Libraries that yours uses** are not in the folder. The package looks for them on the user's machine, and says which one is missing.
- **Debug and release** fit into one folder: run `mud install` twice, once with `--profile dev`. The debug library has a `d` at the end of its name. With Visual C++ your users need both.
- **A library that `build.cmake` adds** and yours links has to be installed with it: `install(TARGETS helper EXPORT calcTargets ARCHIVE DESTINATION lib)`.

### Make a package from it

Set `DESTDIR` to write everything below another folder, as the tools for Linux packages expect: `DESTDIR=stage mud install --prefix /usr`. To install into a folder that only an administrator may write to, do that and copy the result, instead of running `mud` as root.

There is no command to uninstall. The files are listed in `.mud/build/release/install_manifest.txt`; a folder of its own can simply be deleted.

## Version control

Commit `mud.toml`, `mud.lock` and your sources. Do not commit `.mud/`: `mud` refuses to use one that git tracks. `mud clean` deletes it, with `compile_commands.json`; the libraries in the store stay.

## Editor setup

Every build writes `compile_commands.json` at the project's root, for the profile that was built last. Run `mud build` once after cloning, after `mud add` and after adding a file, so that the editor finds the libraries' headers.

| Editor | What to do |
|---|---|
| clangd: VS Code with the clangd extension, Neovim, Helix, Zed, Emacs | Nothing: it reads the file from there |
| VS Code with Microsoft's C/C++ extension | Name the file in `.vscode/settings.json`, as below |
| CLion | Open `compile_commands.json` as a project |
| Visual Studio | It does not read this file, and `mud` makes no solution for it. To debug, open the program in `.mud/build/dev/bin/` with *File > Open > Project/Solution* |

```json
{ "C_Cpp.default.compileCommands": "${workspaceFolder}/compile_commands.json" }
```

An existing CMake project can be opened as one in Visual Studio and CLion, but they run CMake without `mud`: a library that you have moved with `mud add` is not found there. Open `compile_commands.json` in its place, and build with `mud build`.

## Shell completion

| Shell | Add to its start-up file |
|---|---|
| bash | `eval "$(mud completions bash)"` |
| zsh | `source <(mud completions zsh)`, after `compinit` |
| fish | `mud completions fish \| source` |
| PowerShell | `mud completions powershell \| Out-String \| Invoke-Expression` |
