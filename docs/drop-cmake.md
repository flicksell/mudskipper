# Drop your CMake files, if you ever want to

You don't have to. A CMake project [builds with `mud` as it is](adopting.md), and can stay so for ever. This page is for when you'd rather have one short `mud.toml`.

`mud init --pure` writes that file for you, as `mud.pure.toml`. Your CMake files still work, so you can build both ways until you're satisfied.

## 1. Let `mud` write a first version

In the folder of your `CMakeLists.txt`:

```mud
$ mud init --pure
 Configuring viewer (dev) as CMake does on this machine
    Creating mud.pure.toml for `viewer`: a library, 1 program, 1 test, 1 dependency
    Creating build.pure.cmake, with what mud.pure.toml has no key for
$ mud build --pure
```

`mud` asks CMake what it builds, and writes that down:

| File | Holds |
|---|---|
| `mud.pure.toml` | Your programs, tests, library and dependencies |
| `build.pure.cmake` | What `mud.toml` has no key for. Some of it is CMake code that works, and the rest are comments with your original lines |

It changes none of your files. `mud build` still builds from your CMake files, and `mud build --pure` from the new ones. `mud run` and `mud test` take `--pure` too.

## 2. See what is different

A project can compile and pass its tests although a definition or a file is missing. `mud compare` shows it:

```mud
$ mud compare
`viewer`: the CMake build defines `USE_SSL`, the mud.pure.toml build does not
1 difference in the dev build on macos
```

It compares the source files, definitions, include folders, language versions, flags, libraries and tests, and compiles nothing. Edit the two files until it says:

```mud
$ mud compare
No difference in the dev build on macos: 1 program, 4 source files, 2 tests
```

Also run `mud compare --release`, and then `mud test --pure`.

## 3. Go through what is left in `build.pure.cmake`

| You find | What to do |
|---|---|
| A command that makes a file | Write it again below the comment. [`build.cmake`](build-cmake.md#generate-a-source-file) shows how |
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
