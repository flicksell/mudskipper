# Do anything else, with `build.cmake`

When `mud.toml` has no setting for what you need, put a file called `build.cmake` beside it. It is plain CMake: whatever CMake can do, your project can do.

`mud` runs the file after it has set up your programs, tests and library, so you can change all of them.

## Set a flag

This turns on the address sanitizer for a program called `hello`:

```cmake
if(NOT MSVC)
  target_compile_options(bin_hello PRIVATE -fsanitize=address)
  target_link_options(bin_hello PRIVATE -fsanitize=address)
endif()
```

A program called `hello` is the CMake target `bin_hello`. [Names you can use](#names-you-can-use) has the others.

A flag that only the compiler needs can go into [`flags` in `mud.toml`](new-project.md#c-version-and-warnings) instead.

This flag is for one file and one kind of processor:

```cmake
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64" AND NOT MSVC)
  set_source_files_properties("${MUD_PROJECT_DIR}/src/crc_sse42.cpp" PROPERTIES COMPILE_OPTIONS -msse4.2)
endif()
```

## Generate a source file

You don't need this for the version or the commit: `mud` [fills them in by itself](new-project.md#the-version-in-your-code). A file with `#cmakedefine` needs a check first. This one is for the program `tool`:

```cmake
include(CheckSymbolExists)
check_symbol_exists(poll poll.h HAVE_POLL)
configure_file("${MUD_PROJECT_DIR}/src/config.h.in" "${CMAKE_CURRENT_BINARY_DIR}/checked/config.h")
target_include_directories(bin_tool PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/checked")
```

In `src/config.h.in`, `#cmakedefine HAVE_POLL` becomes `#define HAVE_POLL` where the system has `poll()`. `mud` leaves every `.in` file alone that `build.cmake` names.

Write such files into `CMAKE_CURRENT_BINARY_DIR`, as here. In a [workspace](workspaces.md), each member has its own, while `CMAKE_BINARY_DIR` is the same for all.

To run a script or a program during the build, use CMake's `add_custom_command`. The [generated-source](../examples/generated-source/) example does. In a workspace, it can be [another member's program](workspaces.md#run-one-members-program-while-you-build-another).

Some libraries come with a program that generates code, such as a shader compiler. `mud` builds it with the library, and you can run it from `add_custom_command` by its target name. The library's page in the [index](../index/libraries/) has the lines to copy.

## Precompile headers

For the library of the project `render`:

```cmake
target_precompile_headers(render PRIVATE <string> <vector>)
```

## Use a C++20 module

`mud` doesn't pick up `.cppm` and `.ixx` files by itself. Add them here, for a program called `tool`:

```cmake
set_target_properties(bin_tool PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_sources(bin_tool PRIVATE FILE_SET CXX_MODULES BASE_DIRS "${MUD_PROJECT_DIR}" FILES "${MUD_PROJECT_DIR}/src/shapes.cppm")
```

You need Visual Studio 2022, or GCC 14 on Linux. It doesn't work with Apple's compiler.

## Change the Mac application

With [`gui = true`](manifest.md#a-program-with-windows), a program `Game` is an application on macOS. CMake's `MACOSX_BUNDLE_` properties change what it says about itself:

```cmake
set_target_properties(bin_Game PROPERTIES
  MACOSX_BUNDLE_BUNDLE_NAME "My Great Game"
  MACOSX_BUNDLE_GUI_IDENTIFIER "com.example.great-game"
  MACOSX_BUNDLE_COPYRIGHT "© 2027 Example")
```

For anything else, such as the kinds of file it opens, write an `Info.plist` of your own:

```cmake
set_target_properties(bin_Game PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${MUD_PROJECT_DIR}/art/Info.plist")
```

Other systems ignore these lines.

## Files that `mud` compiles already

You don't have to add a file from `src/`, not even an Objective-C or a resource file: `mud` [compiles it by itself](manifest.md#source-files). If you do, it is compiled once, and `mud` tells you which line you can remove:

```
warning: build.cmake adds `src/window.mm`, which mud compiles without it: remove that from build.cmake
```

Apple's frameworks go into [`links` in `mud.toml`](cross-platform.md#libraries-of-the-system). Write them there before you remove the line.

## Install more files

`install()` commands run with [`mud install`](ship.md), after `mud` has installed your program or library.

If you add a library here and link yours with it, others need it as well. For a target `helper` in the project `calc`:

```cmake
install(TARGETS helper EXPORT calcTargets ARCHIVE DESTINATION lib)
```

## Pass a setting from `mud.toml`

```toml
[cmake]
options = { LARGE_PLANET_KM = 25000 }
```

`build.cmake` can read it as `${LARGE_PLANET_KM}`.

## Look something up on your machine

You don't need this for a library. One that is [already on your machine](from-machine.md) goes into `mud.toml`, too.

If `build.cmake` looks for something else, name it in `mud.toml`. Otherwise it isn't found, so that your project doesn't come to depend on it by accident:

```toml
[cmake]
from-machine = ["CUDAToolkit"]              # find_package
variables-from-machine = ["NVCC"]           # find_program(NVCC nvcc), find_library, find_path
pkg-config-from-machine = ["gtk4"]          # pkg_check_modules
environment = ["BUILD_NUMBER"]              # $ENV{BUILD_NUMBER}
```

Ordinary tools, such as git or Doxygen, are found without this. On Linux and macOS, that is every program in `/usr/bin`; on Windows, every one on your `PATH`.

To open everything at once:

```toml
[cmake]
from-machine = ["*"]
```

`build.cmake` then finds whatever CMake finds, sees all your environment variables and can download. Your libraries still come from `mud`. If the build used a library from your machine, its last line says `not isolated`: another machine may give another result.

## What stays fixed

`build.cmake` runs last, so three things are settled before it:

| Fixed | Where you choose it |
|---|---|
| The compiler | [`CC` and `CXX`](compilers.md#choose-a-compiler), or [`toolchain`](cross-compile.md) |
| How a library is built | [Its entry in `mud.toml`](library-settings.md) |
| Ninja, and the two builds, dev and release | Nowhere: they are always the same |

If you need more than that, your project can have a [`CMakeLists.txt` of its own](adopting.md) and still get its libraries from `mud`.

## Names you can use

Your project's parts have these target names:

| Part | CMake target |
|---|---|
| The program `<name>` | `bin_<name>` |
| The test `<name>` | `test_<name>` |
| The library | The project's name |

These variables are set:

| Variable | Value |
|---|---|
| `MUD_PROJECT_DIR` | The folder of `mud.toml` |
| `MUD_PACKAGE_NAME`, `MUD_PACKAGE_VERSION` | From `[package]` |
| `MUD_PROFILE` | `dev` or `release` |
| `MUD_BINS`, `MUD_TESTS` | All programs, all tests |
| `MUD_LIB` | The library, or empty |
| `MUD_TARGETS` | All of these |
| `MUD_DEP_TARGETS`, `MUD_DEV_DEP_TARGETS` | What comes from `[dependencies]` and `[dev-dependencies]`. Not set when there are none |
| `MUD_AS_DEPENDENCY` | `TRUE` when another project builds this one as a library. There are no programs or tests then |

To change every program and test at once, loop over them:

```cmake
foreach(target IN LISTS MUD_BINS MUD_TESTS)
  target_compile_definitions(${target} PRIVATE GAME_NAME="game")
endforeach()
```

A library that has only headers is an `INTERFACE` target in CMake and accepts no `PRIVATE` settings.
