# Errors in CMake projects

What to do when a project with a `CMakeLists.txt` doesn't build with `mud`. For other problems, see [Troubleshooting](troubleshooting.md).

## Libraries

### A required package is missing

```text
error: `viewer` requires the CMake package `ZLIB`, which is in the index
  help: add it with: mud add zlib, or leave it to this machine with `from-machine = ["ZLIB"]` under [cmake]
```

```text
error: `miss` requires the CMake package `spdlog`, which CMake does not find on this machine
  help: install it, or take it from the index: mud add spdlog
```

Run the `mud add` command in `help`. If `mud` doesn't know the library, [add it from its source](adding-libraries.md), or turn the feature off in `[cmake] options`.

### `Missing` lines

```text
     Missing `OpenSSL` (find_package, optional): mud add openssl
error: configuring `opt` failed
  help: mud answered `OpenSSL` "not found": mud add openssl
```

Your project says that it can do without this library, but it failed without it. Add it with the command in `help`.

### It fails after `mud add`

The copy that `mud` built is another version than the one on your machine, or your project expects a shared library.

- To go back, run `mud remove <name>`.
- If you need another version, name it: `mud add fmt@11.2.0`.
- If you need a shared library, [ask for one](dependencies.md#use-a-shared-library).
- If CMake says that a `_SHARED` property doesn't agree, another library on your machine uses this one. Move that library to `mud` as well.
- If `help` says that another library `was made for this machine's` copy, run the `mud add` it names. The two have to come from the same place.
- If `help` says that your project links a target which the library from `mud` `does not have`, that part was left out of it. Leave the library on your machine.

### `mud add` refuses a version

```text
error: the project asks CMake for `SFML` 2, and the index has no version 2 of `sfml`
  help: it can stay on this machine, and other libraries still move to mud; `mud add sfml@3.1.0` adds 3.1.0 all the same
```

Your `find_package` names a version that `mud` can't give you, and nothing was changed. Leave the library on your machine, or change your code for the newer version first. If it is only a warning, build and see: your project's own CMake code decides.

## Your CMake files

### A download was stopped

```text
error: configuring `dl` failed, and mud stopped a download it made: https://example.com/file.txt, at CMakeLists.txt:3
```

An isolated build has no network while CMake configures. [Projects that download files](cmake-projects.md#projects-that-download-files) shows what to do. If your project can't do without the download, set `from-machine = ["*"]` under `[cmake]`.

### Something before `project()`

```text
error: `CMakeLists.txt:2` calls find_package() before project(), before mud's toolchain and hook are loaded
```

Move the line below `project()`. Do this for lines that set the compiler or the toolchain file, too. If your project sets its own toolchain file, put it inside `if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`.

### CMake is too old for the project

The message is ``error: `CMakeLists.txt` requires CMake <version> or newer, and mud's CMake is <version>``. Install that version, and set `MUD_CMAKE` to its path.
