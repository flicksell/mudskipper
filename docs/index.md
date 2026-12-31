# mud documentation

`mud` is a build and package tool for C and C++. You name a library, and `mud` fetches its source, builds it with your compiler and has it ready to include. It runs CMake underneath, so it works in a new project and in the CMake project you already have.

## Start from where you are

| You have | Read | What you will do |
|---|---|---|
| Nothing yet | [Getting started](getting-started.md) | Install `mud`, create a project, add a library and a test |
| A project that builds with CMake | [Existing CMake projects](adopting.md) | Build it with no file changed, move one library to `mud`, and move it back |
| A library you want to use | [Library index](../index/libraries/) | See which systems it works on and what to type |
| Doubts | [Limits](limits.md) | See what `mud` does not do, before you spend time on it |

## Five words you will meet

| Word | Meaning |
|---|---|
| `mud.toml` | The file that describes a project and lists its libraries. A CMake project needs none until you add the first library |
| `mud.lock` | The exact source of each library, written by `mud`. Commit it, and everyone builds the same source |
| Store | The folder in which `mud` keeps the libraries it has built, once for all projects on the machine |
| Index | The list of libraries that `mud add` knows by name |
| Isolated | What `mud` calls a build that can take no library from the machine. Elsewhere this is called hermetic; [How it works](how-it-works.md#isolation) says what it covers and what it does not |

## Before you try it

- It is a preview. What a project or a command means may still change between versions; the [changelog](../CHANGELOG.md) says how.
- The first build of a library takes as long as compiling it: seconds for fmt, half an hour for Qt. After that, all your projects reuse it.
- Libraries are static, unless you [ask for a shared one](dependencies.md#use-a-shared-library). `mud` offers no prebuilt binaries, but can use [what is on your machine](dependencies.md#a-library-that-is-already-on-your-machine).

## Guides

Each guide does one job from start to end.

- [A new project](new-project.md): programs, libraries and tests, where files go, warnings, custom CMake, editor setup.
- [Existing CMake projects](adopting.md): build one unchanged, move one library at a time, go back.
- [Dependencies](dependencies.md): find, add, configure, update and remove libraries.
- [Libraries outside the index](adding-libraries.md): from git, an archive or a folder; recipes; `mud-package.toml`.
- [Workspaces](workspaces.md): several packages of one repository in one build.
- [Cross-platform settings](cross-platform.md): one project for macOS, Linux and Windows, and building for another system, such as Android or WebAssembly.
- [Continuous integration](continuous-integration.md): a GitHub Actions workflow.
- [Troubleshooting](troubleshooting.md): error messages, their causes and fixes.

## Reference

- [Manifest (`mud.toml`)](manifest.md): every table and key.
- [Commands](commands.md): every command and flag, output and exit codes.
- [Library index](../index/libraries/): the libraries `mud add` knows by name, and the systems each one works on.
- [Environment variables](environment.md)
- [Lockfile (`mud.lock`)](lockfile.md)
- [Adding libraries to the index](contributing-to-index.md): write a recipe for the index.
- [Supported systems](platforms.md): what `mud` needs and does on each system.
- [Supported compilers](compilers.md)
- [Limits](limits.md)

`mud help <topic>` prints a short form of the reference without a network: `manifest`, `dependencies`, `existing-cmake`, `from-machine`, `recipes`, `errors`, `platforms`.

## Background

- [How it works](how-it-works.md): the store, isolation, how CMake lookups are answered, and what `mud` generates.
- [For contributors](for-contributors.md): the specification, tests and notes of `mud` itself.
