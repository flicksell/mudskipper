# mud documentation

`mud` builds C and C++ projects and the libraries they use. It builds every library from source, pins it in `mud.lock`, and keeps the result in a store that all your projects share.

`mud` does not replace CMake: it runs it. An existing CMake project keeps its `CMakeLists.txt` as its build, and `mud` supplies the libraries.

This page lists every page of the documentation.

## Where to start

| You want to | Read |
|---|---|
| Install `mud` and build something | [Getting started](getting-started.md) |
| Build a CMake project you already have | [Existing CMake projects](adopting.md) |
| See complete projects | [Examples](examples.md) |
| Know what `mud` does not do | [Limits](limits.md) |

## Guides

Each guide does one job from start to end.

- [A new project](new-project.md): programs, libraries and tests, where files go, warnings, custom CMake, editor setup.
- [Existing CMake projects](adopting.md): build one unchanged, move one library at a time, go back.
- [Dependencies](dependencies.md): find, add, configure, update and remove libraries.
- [Libraries outside the index](adding-libraries.md): from git, an archive or a folder; recipes; `mud-package.toml`.
- [Workspaces](workspaces.md): several packages of one repository in one build.
- [Cross-platform settings](cross-platform.md): one project for macOS, Linux and Windows.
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

`mud help <topic>` prints a short form of the reference without a network: `manifest`, `dependencies`, `existing-cmake`, `recipes`, `errors`, `platforms`.

## Background

- [How it works](how-it-works.md): the store, isolation, how CMake lookups are answered, and what `mud` generates.
- [For contributors](for-contributors.md): the specification, tests and notes of `mud` itself.
