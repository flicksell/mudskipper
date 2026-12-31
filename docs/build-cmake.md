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

## Link a library of the system

```cmake
if(WIN32)
  target_link_libraries(bin_tool PRIVATE ws2_32)
elseif(APPLE)
  target_link_libraries(bin_tool PRIVATE "-framework CoreFoundation")
endif()
```

## Generate a source file

This fills in a template and compiles the result into the program `tool`:

```cmake
configure_file("${MUD_PROJECT_DIR}/src/version.cpp.in" "${CMAKE_BINARY_DIR}/version.cpp" @ONLY)
target_sources(bin_tool PRIVATE "${CMAKE_BINARY_DIR}/version.cpp")
```

In `src/version.cpp.in`, `@MUD_PACKAGE_VERSION@` becomes the version from `mud.toml`.

To run a script or a program during the build, use CMake's `add_custom_command`. The [generated-source](../examples/generated-source/) example does.

Some libraries come with a program that generates code, such as a shader compiler. `mud` builds it with the library, and you can run it from `add_custom_command` by its target name. The library's page in the [index](../index/libraries/) has the lines to copy.

## Use Objective-C and Apple's frameworks

`mud` doesn't pick up `.m` and `.mm` files by itself. Add them here, for a program called `viewer`:

```cmake
enable_language(OBJCXX)
target_sources(bin_viewer PRIVATE "${MUD_PROJECT_DIR}/src/window.mm")
target_link_libraries(bin_viewer PRIVATE "-framework Cocoa" "-framework Metal")
```

## Pass a setting from `mud.toml`

```toml
[cmake]
options = { LARGE_PLANET_KM = 25000 }
```

`build.cmake` can read it as `${LARGE_PLANET_KM}`.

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
