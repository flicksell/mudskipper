# A new project

This page shows where the files of a project go, and what you can set in `mud.toml`. If you haven't made a project yet, start with [Getting started](getting-started.md).

| To make | Run |
|---|---|
| A program, in a new folder | `mud new hello` |
| A library with a test, in a new folder | `mud new calc --lib` |
| Either one in the folder you are in | `mud init`, `mud init --lib` |

A name has lower-case letters, digits, `_` and `-`. If your folder is called something else, name the project yourself: `mud init --name my-app`.

`mud new` also writes an `AGENTS.md`, a short note on how the project is built. Leave it out with `--no-agents`.

## Where files go

You don't list your files anywhere. `mud` looks at the folders:

| File | Becomes |
|---|---|
| `src/main.cpp` | The program, named after the project |
| `src/bin/<name>.cpp` | One more program, called `<name>` |
| `tests/<name>.cpp` | A test, called `<name>` |
| Everything else in `src/` | Your library: the code that your programs and tests share |
| `include/` | The library's public headers |

Your programs and tests are linked with your library and with everything in `[dependencies]`. They can include headers from both `include/` and `src/`. Another project that uses your library sees only `include/`.

C++ files end in `.cpp`, `.cc`, `.cxx` or `.c++`, and C files in `.c`. Objective-C, assembly and Windows resource files [work too](manifest.md#source-files). Put them beside the others, and `mud` compiles them on the systems that use them.

## Several programs

Put each one in `src/bin/`, and choose with `--bin`:

```mud
$ mud run
error: package `calc` has several executables
  help: choose one with `--bin <name>`: one, two
$ mud run --bin one
```

`mud build` builds all of them.

To pass arguments to your program, put them after `--`: `mud run -- --port 8080`.

## Tests

A test is a program that returns 0 when it passes. `mud test` runs them all, and `mud test add parse` only the two with these names. Tests run in the project's folder, so they can open files by a path like `tests/data/a.txt`.

You can use a test library. `--dev` adds it for your tests only:

```mud
$ mud add doctest --dev
    Updating index from https://github.com/flicksell/mudskipper-index (main)
      Adding doctest 2.5.3 to dev-dependencies
```

Each test file still needs a `main`. Most test libraries bring one, and [their pages](../index/libraries/) say how to get it.

## C++ version and warnings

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

You get C++20 if you leave `cpp` out. The settings in `[build]` are for your own code, not for the libraries you use. The [`mud.toml` reference](manifest.md#build) lists the compiler flags behind them.

For any other flag, use `flags`. Compilers have different ones, so say which system it is for:

```toml
[build.unix]
flags = ["-fno-rtti"]

[build.windows]
flags = ["/GR-"]
```

`unix` is every system but Windows. [One project for Windows, macOS and Linux](cross-platform.md) shows what else can differ.

## Your own folder names

If your folders have other names, list the parts of the project in `mud.toml`:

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

Once you list one program, `mud` stops looking for others in `src/`, so list them all. The same is true for tests.

## Dev and release

`mud build` makes a dev build, for while you work. `mud build --release` makes the one you give to others.

| | Dev | Release |
|---|---|---|
| Your code | Not optimised, with debug information | Optimised |
| Libraries | Optimised | Optimised |
| `assert` | On | Off |
| Where it is | `.mud/build/dev/bin/` | `.mud/build/release/bin/` |

Libraries are compiled once for each of the two, so your first release build takes longer.

To take your program or library to another machine, use [`mud install`](ship.md), which collects everything it needs.

Your debugger steps over the code of a library. To [step into it](library-settings.md#debug-a-library), or to have a library [in dev builds only](library-settings.md#only-in-dev-builds), see the settings for libraries.

## Custom CMake: `build.cmake`

When `mud.toml` has no setting for what you need, put a file called `build.cmake` beside it. It is plain CMake, and it runs with your project's targets. This one turns on the address sanitizer for a program called `hello`:

```cmake
if(NOT MSVC)
  target_compile_options(bin_hello PRIVATE -fsanitize=address)
  target_link_options(bin_hello PRIVATE -fsanitize=address)
endif()
```

You can generate code, call another tool or set any flag. [`build.cmake`](build-cmake.md) shows how.

## What to commit

Commit `mud.toml`, `mud.lock` and your sources. Leave out `.mud/` and `compile_commands.json`, which `mud` makes again; the `.gitignore` from `mud new` does that for you. `mud clean` deletes both.
