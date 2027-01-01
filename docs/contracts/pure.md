# From a CMake project to none

Status: Implemented.

A project can be at three stops: its own CMake files, unchanged ([wrapped.md](wrapped.md)); the same with its libraries moved to `mud`; no CMake files. This is about the step from the second to the third, or from the first. Nobody has to take it. What it is measured against is the study in [no-cmake.md](../notes/no-cmake.md).

```
mud init --pure      writes mud.pure.toml and build.pure.cmake from what CMake says
mud build --pure     builds from them; `run` and `test` take --pure too
mud compare          says what differs between the two builds
```

The user's page is [drop-cmake.md](../drop-cmake.md).

## The two descriptions side by side

| File | What it is | Becomes, at the end |
|---|---|---|
| `mud.pure.toml` | A `mud.toml` without `[cmake] root`. No key is new | `mud.toml` |
| `build.pure.cmake` | Its `build.cmake` | `build.cmake` |

- Without `--pure`, every command does what it did: `mud` reads neither file. With it, `mud build`, `run` and `test` read these two in place of `mud.toml` and `build.cmake`, and take no notice of `CMakeLists.txt`.
- **Why a second name** and not a switch in `mud.toml`: targets in the `mud.toml` of a CMake project are added to that project's build ([wrapped.md](wrapped.md), "Targets"), so one file cannot say both.
- **A build of its own.** `--pure` works in `.mud/pure/`, which is laid out as `.mud/` is. It never touches the other build, `mud.lock` or `compile_commands.json`. Its lockfile is `.mud/pure/mud.lock`, which starts as a copy of the project's, so that both builds have the same versions.
- **The libraries are the same too.** Where `mud.toml` names no `cpp`, the libraries of the CMake build are compiled as C++20, whatever standard its own code has. `--pure` uses the standard of that build for them and not the `cpp` of `mud.pure.toml`, so nothing is built twice while both stand side by side. After the last step they follow `cpp`, as in any project.
- **The last step is the user's**: rename the two files and delete the CMake files. `mud` deletes and renames nothing.
- Not in a workspace, and not with `--toolchain`.

## `mud compare`

```
mud compare [--release]
```

Configures both builds, compiles nothing of the project (libraries that are not in the store yet are built), and prints one line for each difference on standard output, then their number. Exit code 0 without a difference, 1 with any.

Each build is read from what CMake itself reports: its File API reply (`codemodel-v2`), `CTestTestfile.cmake`, and the generated headers in the build folder. `driver/description.hpp` reads it, `driver/compare.hpp` compares two of them and reads nothing.

"The same" is meant to be useful, not exact:

| Compared | How |
|---|---|
| Programs | By the name of the file, without regard to case. One that only one build makes is one difference |
| Source files | For each program what it is made of, with the libraries of the project that it links. So several libraries may become one, and a file may move from a program into the library. A file compiled by one build alone is a difference, and so is one compiled as C in one and as C++ in the other. Behind a unity build its real sources are read |
| Generated sources and headers | By name. The text of a header made by the configure is compared as well, without comments; the first line that differs is shown |
| Definitions | For each file, both ways. Not those that come with a library from outside the project, nor one that a program has only because it links all of the project's libraries now that they are one |
| Include folders of the project | Only one that the CMake build has and the other lacks, where it is enough that `#include "x.h"` looks in it. `mud` adds `src/` and `include/` by itself, and a folder too many is seldom a fault, except when it holds a header that is called as one of the system's (`src/getopt.h`): that is said |
| Language standard | The number. Where the project names none, a newer one than its compiler's own is no difference |
| The compiler's extensions | For C, where `-std=c11` hides functions that `-std=gnu11` has. Not for C++, where nearly every CMake project has them on without asking |
| Other compiler flags | Both ways, less those that do not change what code means: warnings, `-O`, debug information, `-fPIC`, the SDK and architecture, and what `mud` passes to Visual C++ by itself |
| Linked libraries, linker flags | Only those that the CMake build has and the other lacks. Not the flags of `CMAKE_C_FLAGS` that say nothing to the linker, which CMake gives it too (`-std=c89`, `-fvisibility=hidden`). By the library's name, or by its package: `ssl` of the machine is the same as the store's |
| Tests | By name, or by program and arguments: a test that is missing, other arguments, another folder of the project to start in. A file of the project is the same by its whole path and from where the test starts |

One line names the program or library, and the files where not all of them differ:

```
`viewer`: the CMake build defines `USE_SSL`, the mud.pure.toml build does not
`image`, in src/scale.cpp: the CMake build passes `-mavx2`, the mud.pure.toml build does not
2 differences in the dev build on macos
```

Without any, with the number of programs that are no tests:

```
No difference in the dev build on macos: 1 program, 5 source files, 2 tests
```

It says so for one system and one profile. The other systems have other branches of the CMake files, so a project that builds on several runs it on each.

A library in the project's tree that `mud.pure.toml` takes from `[dependencies]` is not compared file by file.

## `mud init --pure`

Configures the CMake build, as `mud compare` does, and writes the two files, `build.pure.cmake` only when it has something to hold. It reads the same description, and the CMake files for what one configure cannot show. With a CMake before 4.2 (`MUD_CMAKE`), whose reply does not say what a target links, that too is read from the files. It is an error when there is no `CMakeLists.txt`, when `mud.pure.toml` exists, and in a workspace.

It promises a draft, not a build: `mud compare` says what is missing.

### `mud.pure.toml`

| Part | From |
|---|---|
| `[package]` | The name in `mud.toml`, else of `project()`. The version of `project()`, else of `mud.toml`; missing parts are 0. `cpp`, `c`: the highest standard of any target. A project that names none gets its compiler's own for `cpp`, but at least 17, and no `c` |
| `[lib]` | All libraries of the project together. `include`: the folders that users of a library get. `type = "shared"` when it has no static one. A project without a library has `sources = []` when `src/` holds files that nothing compiles: they would be one |
| `[[bin]]`, `[[test]]` | Each program. It is a test when CTest runs it without arguments, or when its tests are found by GoogleTest's or Catch2's CMake function |
| `gui` | `add_executable(x WIN32 MACOSX_BUNDLE ...)`. With `WIN32` alone, a line in `build.pure.cmake` |
| `include`, `private-include` | The other include folders of the project that a program, a test or the library alone has. `src/` only when a file of the project has `#include <x.h>` for a header in it |
| `sources` | A pattern for a folder, or for a folder and those in it, when every source file that matches belongs to the target or is named for another one; else a pattern by how names begin or end (`src/*_test.cc`) when it takes in three files or more; else the files. A pattern may match other files as well, up to one for every four that belong to the target: an entry with `!` leaves each out |
| One table for several programs | Programs, or tests, that are alike but for their file, and are named after it, share a table: `main = "tests/*.cpp"` |
| The name of a test | The one it has in CTest, in lower case, so that `mud test <name>` goes on working; that of its program where the program holds many cases. `mud compare` knows the program by its test |
| How a test is run | `folder`, and `args` for a program that is for testing (its name or its folder says so) and that one test starts. Any other test with arguments, or that is a script, has `script`. A program of the project is `{bin.<name>}`, a file of the project is named from where the test starts |
| No line: templates | `configure_file(src/version.h.in version.h)` is what `mud` does by itself ([manifest.md](manifest.md), "Files to fill in"), when the names in the template are those that it knows, the file that the CMake build made has just that text, and every target that includes it would find it. Else it stays in `build.pure.cmake`: with `project(x VERSION 1.2)`, `@PROJECT_VERSION@` is `1.2` there and would be `1.2.0` |
| `[cmake] options` | The variables with which the project sets a property of all its targets: link-time optimisation, visibility, `CMAKE_POSITION_INDEPENDENT_CODE`, `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS` |
| Definitions, links, flags | In `[build]` when every target has it, else in the table of the targets that do. A definition or a flag that only a library has, and not its users, goes to `build.pure.cmake`: `[lib] defines` would give it to them |
| Libraries | The tables of `mud.toml` word for word. Of the others, those that the index has by version, those that the project declares with `FetchContent` by their source, one in the tree with a `project()` of its own by `path`, and what is left `from-machine`. In `[dev-dependencies]` when only tests link it |
| `links` | What the project links by name, and `Threads`, `OpenGL`, `OpenMP`, `X11` |
| `[lib.windows]` and its kin | See below |

Warnings are not carried over: `mud` has its own.

### Other systems

One configure sees one system. What the CMake files say of the others is read from their text: the conditions around a command (`if(WIN32)`, `APPLE`, `UNIX`, `MSVC`, `CMAKE_SYSTEM_NAME`, with `NOT`, `AND`, `OR`, `else`) are worked out for Windows, macOS and Linux.

- What this system compiles, defines or links inside such a condition goes into the table for the systems it holds on.
- A source file, a definition or a library that only another system has goes into that system's table, below a comment that names the line it was read from and says that this system could not check it.
- An option has the value it has here. A condition that depends on anything else, such as the answer of a check (`if(WIN32 AND HAVE_ASIO)`), is not decided: what it holds for other systems is named in `build.pure.cmake`, and what it gives this one goes into this system's table alone where the same condition rules another out.

### `build.pure.cmake`

CMake that runs, where the meaning is certain:

- definitions, flags and another language standard of one target, and of single files;
- properties of a test, such as its environment or a time limit; and a test that names something else in the build folder, or a file by a path from there;
- another `configure_file()` whose paths are plain, with the values its template asks for where they are known (never `CMAKE_BUILD_TYPE`, which is the profile's), and `generate_export_header()`;
- with Visual C++, which looks in `src/` for `#include <x.h>` too: `src/` taken off the include folders again, when a header in it would hide one of the system.

Everything else is a comment with the original lines and where they are: other generated files and custom commands, checks, options with their values, install rules for what `mud install` does not take along, files that an option left out. `mud` translates none of it.
