# mud documentation

`mud` builds C and C++ projects from a short `mud.toml`, without CMake files for you to write. New here? [Getting started](getting-started.md) takes a few minutes.

## Learn it

- [Getting started](getting-started.md): install `mud`, make a project, add a library and a test
- [A new project](new-project.md): where files go, several programs, warnings, release builds
- [Add libraries](dependencies.md): find a library, add it, update it, remove it
- [Examples](examples.md): small complete projects to copy from

## Do one thing

- [Use a library that `mud` doesn't know](adding-libraries.md)
- [Use a library that is already on your machine](from-machine.md)
- [Change how a library is built](library-settings.md)
- [Do what `mud.toml` can't, with `build.cmake`](build-cmake.md)
- [Give your program or library to others](ship.md)
- [Set up your editor](editors.md)
- [Keep several packages in one repository](workspaces.md)
- [Use different settings on Windows, macOS and Linux](cross-platform.md)
- [Build for Android, the web or another processor](cross-compile.md)
- [Build and test on GitHub Actions](continuous-integration.md)
- [Make your own library easy to add](library-authors.md)

## You have a CMake project

- [Build a CMake project with `mud`](adopting.md): with no file changed, then one library at a time
- [Drop your CMake files, if you ever want to](drop-cmake.md)
- [FetchContent, vcpkg and other cases](cmake-projects.md)

## Something went wrong

- [Troubleshooting](troubleshooting.md): find your error message and what to do
- [Limits](limits.md): what `mud` can't do yet

## Look it up

- [Library index](../index/libraries/): every library you can add by name, and the systems it works on
- [`mud.toml`](manifest.md): every setting
- [Recipes](recipes.md): the settings for a library without a CMake build
- [Commands](commands.md): every command and flag
- [Environment variables](environment.md)
- [`mud.lock`](lockfile.md)
- [Supported systems](platforms.md) and [compilers](compilers.md)
- [Install, upgrade and uninstall](install.md)

## Behind the scenes

- [How it works](how-it-works.md): where libraries are kept, and what `isolated` means
- [Add a library to the index](contributing-to-index.md)
- [Work on `mud` itself](for-contributors.md)
