# Drop your CMake files, if you ever want to

You don't have to. A CMake project [builds with `mud` as it is](adopting.md), and can stay so for ever. This page is for when you'd rather have one short `mud.toml`.

`mud init --pure` writes that file for you, as `mud.pure.toml`. Your CMake files still work, so you can build both ways until you're satisfied.

The example is the [`viewer`](adopting.md), with zlib already [moved to `mud`](adopting.md#2-move-one-library). It has grown a little:

```cmake
cmake_minimum_required(VERSION 3.20)
project(viewer VERSION 1.0.0 LANGUAGES CXX)

find_package(ZLIB REQUIRED)
configure_file(version.h.in version.h)

add_library(image STATIC src/image.cpp src/scale.cpp)
target_include_directories(image PUBLIC include)
target_compile_definitions(image PRIVATE $<$<CONFIG:Debug>:IMAGE_CHECKS>)

add_executable(viewer main.cpp)
target_compile_definitions(viewer PRIVATE USE_SSL)
target_include_directories(viewer PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(viewer PRIVATE image ZLIB::ZLIB)

enable_testing()
add_test(NAME shows-version COMMAND viewer --version)
```

## 1. Let `mud` write a first version

In the folder of your `CMakeLists.txt`:

```mud
$ mud init --pure
    Creating mud.pure.toml: a library, 1 program, 1 test
    Creating build.pure.cmake: what mud.pure.toml has no key for
        Note your CMake files still build as before; `mud compare` says what is different
```

`mud` asks CMake what it builds, and writes that into `mud.pure.toml`:

```toml
[package]
name = "viewer"
version = "1.0.0"
cpp = 17

[lib]
sources = ["src/*.cpp"]
include = ["include"]

[[bin]]
name = "viewer"
main = "main.cpp"
defines = ["USE_SSL"]

[[test]]
name = "shows-version"
script = ["{bin.viewer}", "--version"]

[dependencies]
zlib = "1.4"
```

Your `version.h.in` needs no line: `mud` [fills it in](new-project.md#the-version-in-your-code) by itself.

What `mud.toml` has no key for goes into `build.pure.cmake`. Some of it is CMake code that works, such as the definition for debug builds here. The rest are comments with your original lines.

`mud build` still builds from your CMake files. `mud build --pure` builds from the new ones, and `mud run` and `mud test` take `--pure` too. If you add a library later, add it to both files.

## 2. See what is different

A project can compile and pass its tests although a definition or a file is missing. `mud compare` shows it. It compiles nothing of your project:

```mud
$ mud compare
 Configuring viewer v1.0.0 (dev) from mud.pure.toml
No difference in the dev build on macos: 1 program, 3 source files, 1 test
```

If you delete the line `defines = ["USE_SSL"]` from `mud.pure.toml`, it says:

```mud
$ mud compare
 Configuring viewer v1.0.0 (dev) from mud.pure.toml
`viewer`: the CMake build defines `USE_SSL`, the mud.pure.toml build does not
1 difference in the dev build on macos
```

It looks at source files, definitions, include folders, C and C++ versions, flags, libraries, generated headers and tests. On a build server, the exit code tells you the result: 0 when there is no difference, 1 when there is one. Edit the two files until nothing is left, and run `mud compare --release` as well. Then build and test:

```sh
mud test --pure
```

## 3. Go through what is left in `build.pure.cmake`

| You find | What to do |
|---|---|
| A command that makes a file | Write it again below the comment, with `${MUD_PROJECT_DIR}/` in front of your own files. [`build.cmake`](build-cmake.md#generate-a-source-file) shows how |
| Options | Decide on one value. An option that you still need goes into [`[cmake] options`](build-cmake.md#pass-a-setting-from-mudtoml) |
| Install rules | [`mud install`](ship.md) takes your programs, library and headers along. Keep the line for anything else |
| A check of the compiler or the system | Keep it, or use `__has_include` or `#ifdef` in your code |
| Something else | Delete the comment when you don't need it |

If there is nothing left, delete the file.

## 4. Do the same on your other systems

On one system, `mud` sees what that system builds. What it reads in your CMake files about the others goes into tables like [`[lib.windows]`](cross-platform.md#your-own-code), with a comment. If your project is for several systems, run `mud compare` on each.

## 5. Keep only the new files

This step is yours. When `mud compare` shows no difference:

1. Rename `mud.pure.toml` to `mud.toml`, and `build.pure.cmake` to `build.cmake`. They take the place of the old ones.
2. Delete your `CMakeLists.txt` files.
3. Run `mud build`, and commit `mud.lock` with the rest.

If you change your mind before that, delete `mud.pure.toml` and `build.pure.cmake`.

## When to keep your CMake files

- **Other projects use yours with CMake**, through `add_subdirectory` or `FetchContent`. They need your `CMakeLists.txt`.
- **Another program runs CMake**, such as Gradle for Android.
- **Your build is a program of its own**, with its own functions, plugins or compilers.

You can still [take your libraries from `mud`](adopting.md#2-move-one-library).
